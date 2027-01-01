#ifndef THUMBNAILS_H
#define THUMBNAILS_H

#include "media.h"
#include <atomic>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

// Creates preview pictures of the videos in the background and keeps them in
// ~/Library/Caches/SlimDLNA, so each video is only processed once
class Thumbnails {
public:
    enum class Status { Waiting, Working, Ready, Failed };
    
    struct Progress {
        size_t total = 0;
        size_t ready = 0;
        size_t failed = 0;
    };
    
    ~Thumbnails();
    
    // Prepare the cache directory and start working. False if that is not possible
    bool start();
    void stop();
    
    // Set the videos that need pictures. Can be called again after a rescan
    void setVideos(const MediaLibrary& library);
    
    // Get the file name of a picture. If it does not exist yet, it is created
    // before all others, and this waits for it. Returns "" if there is none
    std::string get(const VideoFile& video, bool small);
    
    Status status(const VideoFile& video) const;
    Progress progress() const;
    
private:
    struct Entry {
        Status status = Status::Waiting;
        std::string path;
        int64_t duration_ms = 0;
    };
    
    std::string directory_;
    std::vector<std::thread> workers_;
    std::atomic<bool> stopping_{false};
    mutable std::mutex mutex_;
    std::condition_variable work_available_;
    std::condition_variable work_done_;
    std::unordered_map<std::string, Entry> entries_;
    std::deque<std::string> queue_; // Keys, may contain some that are already done
    
    // Name of the cached files. Changes when the video file changes
    static std::string key(const VideoFile& video);
    std::string fileName(const std::string& key, bool small) const;
    
    void work();
    bool create(const std::string& key, const Entry& entry);
};

#endif // THUMBNAILS_H
