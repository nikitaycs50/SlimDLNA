#include "thumbnails.h"
#include "ffmpeg_process.h"
#include "utils.h"
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <unistd.h>

static constexpr int WORKER_COUNT = 2;
static constexpr int CREATE_TIMEOUT = 30; // Seconds
static constexpr int WAIT_TIMEOUT = 8;    // Seconds a TV has to wait at most

Thumbnails::~Thumbnails() {
    stop();
}

bool Thumbnails::start() {
    const char* cache = getenv("XDG_CACHE_HOME");
#ifdef __APPLE__
    directory_ = cache && *cache ? cache : utils::expandPath("~/Library/Caches");
#else
    directory_ = cache && *cache ? cache : utils::expandPath("~/.cache");
#endif
    directory_ += "/SlimDLNA";
    
    std::error_code error;
    std::filesystem::create_directories(directory_, error);
    if (access(directory_.c_str(), W_OK) != 0) {
        utils::Log(std::cerr) << utils::colors::YELLOW << "⚠ Cannot write to " << directory_ << ", previews are disabled"
                              << utils::colors::RESET << std::endl;
        return false;
    }
    
    stopping_ = false;
    for (int i = 0; i < WORKER_COUNT; ++i) {
        workers_.emplace_back(&Thumbnails::work, this);
    }
    return true;
}

void Thumbnails::stop() {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        stopping_ = true;
    }
    work_available_.notify_all();
    work_done_.notify_all();
    for (auto& worker : workers_) worker.join();
    workers_.clear();
}

std::string Thumbnails::key(const VideoFile& video) {
    char buffer[17];
    snprintf(buffer, sizeof(buffer), "%016llx", (unsigned long long)utils::hash(
        video.path + "|" + std::to_string(video.size) + "|" + std::to_string(video.mtime)));
    return buffer;
}

std::string Thumbnails::fileName(const std::string& key, bool small) const {
    return directory_ + "/" + key + (small ? "-small.jpg" : ".jpg");
}

void Thumbnails::setVideos(const MediaLibrary& library) {
    std::unordered_map<std::string, Entry> entries;
    std::deque<std::string> queue;
    for (const auto& video : library.getVideos()) {
        std::string name = key(video);
        Entry& entry = entries[name];
        entry.path = video.path;
        entry.duration_ms = video.duration_ms;
        std::error_code error;
        if (std::filesystem::file_size(fileName(name, false), error) > 0 && !error &&
            std::filesystem::file_size(fileName(name, true), error) > 0 && !error) {
            entry.status = Status::Ready;
        } else {
            queue.push_back(name);
        }
    }
    
    std::lock_guard<std::mutex> lock(mutex_);
    for (auto& entry : entries) {
        auto old = entries_.find(entry.first);
        if (old != entries_.end() && old->second.status == Status::Working) entry.second.status = Status::Working;
    }
    entries_ = std::move(entries);
    queue_ = std::move(queue);
    work_available_.notify_all();
}

std::string Thumbnails::get(const VideoFile& video, bool small) {
    std::string name = key(video);
    auto finished = [&] {
        auto it = entries_.find(name);
        return stopping_ || it == entries_.end() || it->second.status == Status::Ready ||
               it->second.status == Status::Failed;
    };
    
    std::unique_lock<std::mutex> lock(mutex_);
    if (!finished()) {
        queue_.push_front(name);
        work_available_.notify_one();
        work_done_.wait_for(lock, std::chrono::seconds(WAIT_TIMEOUT), finished);
    }
    auto it = entries_.find(name);
    return it != entries_.end() && it->second.status == Status::Ready ? fileName(name, small) : "";
}

Thumbnails::Status Thumbnails::status(const VideoFile& video) const {
    std::lock_guard<std::mutex> lock(mutex_);
    auto it = entries_.find(key(video));
    return it == entries_.end() ? Status::Waiting : it->second.status;
}

Thumbnails::Progress Thumbnails::progress() const {
    std::lock_guard<std::mutex> lock(mutex_);
    Progress result;
    result.total = entries_.size();
    for (const auto& entry : entries_) {
        if (entry.second.status == Status::Ready) result.ready++;
        if (entry.second.status == Status::Failed) result.failed++;
    }
    return result;
}

void Thumbnails::work() {
    std::unique_lock<std::mutex> lock(mutex_);
    while (true) {
        work_available_.wait(lock, [this] { return stopping_ || !queue_.empty(); });
        if (stopping_) return;
        
        std::string name = queue_.front();
        queue_.pop_front();
        auto it = entries_.find(name);
        if (it == entries_.end() || it->second.status != Status::Waiting) continue;
        it->second.status = Status::Working;
        Entry entry = it->second;
        
        lock.unlock();
        bool ok = create(name, entry);
        if (!ok && !stopping_ && utils::verboseLevel >= 1) {
            utils::Log() << utils::colors::YELLOW << "  ⚠ No preview for " << entry.path << utils::colors::RESET << std::endl;
        }
        lock.lock();
        
        it = entries_.find(name); // May have been removed by a rescan
        if (it != entries_.end()) it->second.status = ok ? Status::Ready : Status::Failed;
        work_done_.notify_all();
    }
}

bool Thumbnails::create(const std::string& name, const Entry& entry) {
    // Write to temporary files, so that a cached picture is always complete
    std::string large = fileName(name, false), small = fileName(name, true);
    std::string suffix = "." + std::to_string(getpid()) + ".tmp";
    
    auto run = [&](double start_seconds, bool keyframes_only) {
        std::vector<std::string> args = {"-y", "-threads", "2"};
        // Only decoding complete frames makes this fast even for 4K videos
        if (keyframes_only) args.insert(args.end(), {"-skip_frame", "nokey", "-noaccurate_seek"});
        if (start_seconds > 0) args.insert(args.end(), {"-ss", std::to_string(start_seconds)});
        // "thumbnail" picks the most typical of a few pictures, which avoids
        // black ones. The first scale corrects non-square pixels (DVD).
        auto fit = [](const char* w, const char* h) {
            return std::string("scale=w='min(") + w + ",iw)':h='min(" + h +
                   ",ih)':force_original_aspect_ratio=decrease:force_divisible_by=2";
        };
        args.insert(args.end(), {
            "-i", "file:" + entry.path, "-filter_complex",
            "[0:V:0]thumbnail=3,scale=w='iw*sar':h=ih,setsar=1," + fit("640", "480") +
                ",format=yuvj420p,split[large][b];[b]" + fit("160", "160") + "[small]"});
        for (const auto& output : {std::make_pair("[large]", large), std::make_pair("[small]", small)}) {
            args.insert(args.end(), {"-map", output.first, "-frames:v", "1", "-c:v", "mjpeg", "-q:v", "4",
                                     "-f", "image2", "-update", "1", "file:" + output.second + suffix});
        }
        
        FFmpegProcess process;
        char buffer[256];
        if (!process.start(args, true)) return false;
        while (process.waitForOutput(stopping_, CREATE_TIMEOUT)) {
            if (process.read(buffer, sizeof(buffer)) <= 0) {
                std::error_code error;
                return process.succeeded() && std::filesystem::file_size(large + suffix, error) > 0 && !error &&
                       std::filesystem::file_size(small + suffix, error) > 0 && !error;
            }
        }
        return false;
    };
    
    // Not from the very beginning, which is often black or a logo. Some files
    // have no usable keyframes there, so fall back to simply the first pictures
    double start = std::min(entry.duration_ms / 1000.0 * 0.1, 300.0);
    bool ok = run(start, true) || (!stopping_ && run(0, false));
    
    std::error_code error;
    if (ok) {
        std::filesystem::rename(small + suffix, small, error);
        ok = !error;
        if (ok) std::filesystem::rename(large + suffix, large, error);
        ok = ok && !error;
    }
    std::filesystem::remove(small + suffix, error);
    std::filesystem::remove(large + suffix, error);
    return ok;
}
