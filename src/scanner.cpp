#include "scanner.h"
#include "utils.h"
#include <algorithm>
#include <dirent.h>
#include <sys/stat.h>
#include <cmath>

extern "C" {
#include <libavutil/log.h>
#include <libavformat/avformat.h>
#include <libavcodec/avcodec.h>
#include <libavutil/avutil.h>
#include <libavutil/display.h>
#include <libavutil/pixfmt.h>
}

VideoScanner::VideoScanner() {
    // Initialize FFmpeg (required for older versions, no-op in newer versions)
    #if LIBAVFORMAT_VERSION_INT < AV_VERSION_INT(58, 9, 100)
    av_register_all();
    #endif
    
    // Damaged files are reported by extractMetadata. FFmpeg's own messages are
    // mostly noise, and must not be written to the screen directly
    av_log_set_callback([](void* context, int level, const char* format, va_list arguments) {
        if (utils::verboseLevel < 3 || level > AV_LOG_WARNING) return;
        char line[1024];
        int prefix = 1;
        av_log_format_line(context, level, format, arguments, line, sizeof(line), &prefix);
        utils::Log() << utils::colors::GREY << "    " << utils::trim(line) << utils::colors::RESET << std::endl;
    });
}

VideoScanner::~VideoScanner() {}

bool VideoScanner::isVideoFile(const std::string& filename) const {
    // Extract file extension
    size_t dot_pos = filename.find_last_of('.');
    if (dot_pos == std::string::npos) {
        return false;
    }
    
    std::string ext = filename.substr(dot_pos + 1);
    // Convert to lowercase
    ext = utils::toLower(ext);
    
    // Common video extensions
    const char* video_exts[] = {"mp4", "mkv", "avi", "mov", "wmv", "flv", "webm", "m4v", "mpg", "mpeg"};
    
    for (const char* video_ext : video_exts) {
        if (ext == video_ext) {
            return true;
        }
    }
    
    return false;
}

// Does the video need a 90 degree turn to be displayed upright?
static bool isRotated(const AVStream* stream) {
    const uint8_t* matrix = nullptr;
#if LIBAVCODEC_VERSION_INT >= AV_VERSION_INT(60, 31, 102)
    const AVPacketSideData* side_data = av_packet_side_data_get(
        stream->codecpar->coded_side_data, stream->codecpar->nb_coded_side_data, AV_PKT_DATA_DISPLAYMATRIX);
    if (side_data) matrix = side_data->data;
#else
    matrix = av_stream_get_side_data(stream, AV_PKT_DATA_DISPLAYMATRIX, nullptr);
#endif
    if (!matrix) return false;
    double angle = std::fabs(av_display_rotation_get(reinterpret_cast<const int32_t*>(matrix)));
    return angle > 45 && angle < 135;
}

bool VideoScanner::extractMetadata(VideoFile& video) const {
    AVFormatContext* fmt_ctx = nullptr;
    
    // Open video file. The "file:" prefix keeps FFmpeg from treating a colon in
    // the name as a network protocol
    if (avformat_open_input(&fmt_ctx, ("file:" + video.path).c_str(), nullptr, nullptr) < 0) {
        utils::Log(std::cerr) << "Could not open file: " << video.path << std::endl;
        return false;
    }
    
    // Retrieve stream information
    if (avformat_find_stream_info(fmt_ctx, nullptr) < 0) {
        utils::Log(std::cerr) << "Could not find stream info: " << video.path << std::endl;
        avformat_close_input(&fmt_ctx);
        return false;
    }
    
    video.container = fmt_ctx->iformat->name;
    
    // Get duration (in microseconds, convert to milliseconds)
    if (fmt_ctx->duration != AV_NOPTS_VALUE) {
        video.duration_ms = fmt_ctx->duration / 1000;
    }
    
    // Get bitrate
    video.bitrate = fmt_ctx->bit_rate;
    
    // Use the first video stream that is not cover art, and the first audio stream
    // (the same choice that the transcoder makes)
    bool has_video = false;
    bool has_audio = false;
    for (unsigned int i = 0; i < fmt_ctx->nb_streams; i++) {
        AVStream* stream = fmt_ctx->streams[i];
        AVCodecParameters* codecpar = stream->codecpar;
        
        if (codecpar->codec_type == AVMEDIA_TYPE_VIDEO && !has_video &&
            !(stream->disposition & AV_DISPOSITION_ATTACHED_PIC)) {
            has_video = true;
            video.width = codecpar->width;
            video.height = codecpar->height;
            video.codec = avcodec_get_name(codecpar->codec_id);
            video.yuv420p8 = codecpar->format == AV_PIX_FMT_YUV420P || codecpar->format == AV_PIX_FMT_YUVJ420P;
            video.interlaced = codecpar->field_order != AV_FIELD_UNKNOWN && codecpar->field_order != AV_FIELD_PROGRESSIVE;
            video.rotated = isRotated(stream);
            if (stream->avg_frame_rate.den > 0) {
                video.fps = av_q2d(stream->avg_frame_rate);
            }
            if (codecpar->codec_id == AV_CODEC_ID_H264) {
                video.h264_profile = codecpar->profile & 0xFF; // Without the "constrained" flags
                video.h264_level = codecpar->level;
            }
        } else if (codecpar->codec_type == AVMEDIA_TYPE_AUDIO && !has_audio) {
            has_audio = true;
            video.audio_codec = avcodec_get_name(codecpar->codec_id);
#if LIBAVCODEC_VERSION_INT >= AV_VERSION_INT(59, 24, 100)
            video.audio_channels = codecpar->ch_layout.nb_channels;
#else
            video.audio_channels = codecpar->channels;
#endif
        }
    }
    
    // Close the format context
    avformat_close_input(&fmt_ctx);
    
    if (!has_video) {
        utils::Log(std::cerr) << "No video in file: " << video.path << std::endl;
    }
    return has_video;
}

void VideoScanner::scanDirectory(const std::string& path, const std::string& folder, std::vector<VideoFile>& videos,
                                 std::set<std::pair<dev_t, ino_t>>& visited) const {
    // Links can point back to a parent directory, which would never end
    struct stat dir_st;
    if (stat(path.c_str(), &dir_st) != 0 || !visited.insert({dir_st.st_dev, dir_st.st_ino}).second) {
        return;
    }
    
    DIR* dir = opendir(path.c_str());
    if (!dir) {
        utils::Log(std::cerr) << "Cannot open directory: " << path << std::endl;
        return;
    }
    
    struct dirent* entry;
    while ((entry = readdir(dir)) != nullptr) {
        // Skip ".", ".." and hidden files. macOS puts "._name.mp4" files that are
        // not videos on USB and network drives
        if (entry->d_name[0] == '.') {
            continue;
        }
        
        std::string full_path = path + (path.back() == '/' ? "" : "/") + entry->d_name;
        
        struct stat st;
        if (stat(full_path.c_str(), &st) != 0) {
            continue;
        }
        
        // Recursively scan subdirectories
        if (S_ISDIR(st.st_mode)) {
            scanDirectory(full_path, (folder.empty() ? "" : folder + "/") + entry->d_name, videos, visited);
        }
        // Check if it's a video file
        else if (S_ISREG(st.st_mode) && st.st_size > 0 && isVideoFile(entry->d_name)) {
            VideoFile video;
            video.path = full_path;
            video.filename = entry->d_name;
            video.folder = folder;
            video.size = st.st_size;
            video.mtime = st.st_mtime;
            videos.push_back(video);
        }
    }
    
    closedir(dir);
}

MediaLibrary VideoScanner::scan(const std::string& directory, size_t max_videos, const std::atomic<bool>& running) {
    utils::Log() << utils::colors::GREY << "  Scanning: " << directory << utils::colors::RESET << std::endl;
    
    std::vector<VideoFile> videos;
    std::set<std::pair<dev_t, ino_t>> visited;
    scanDirectory(directory, "", videos, visited);
    
    utils::Log() << utils::colors::GREY << "  Total found: " << videos.size() << " video files" << utils::colors::RESET << std::endl;
    
    // Sort by modification time (most recent first)
    std::sort(videos.begin(), videos.end(), 
        [](const VideoFile& a, const VideoFile& b) {
            return a.mtime != b.mtime ? a.mtime > b.mtime : a.path < b.path;
        });
    
    // Read metadata only until the library is full: opening every file of a
    // large collection would take minutes
    std::vector<VideoFile> selected;
    for (auto& video : videos) {
        if (!running) break;
        if (selected.size() >= max_videos) {
            utils::Log() << utils::colors::YELLOW << "  ⚠ Limited to " << max_videos << " most recently modified files (change with --max)"
                      << utils::colors::RESET << std::endl;
            break;
        }
        if (extractMetadata(video)) {
            selected.push_back(video);
            utils::Log() << utils::colors::GREY << "  • " << video.filename 
                      << " (" << utils::formatFileSize(video.size) << ", "
                      << video.width << "x" << video.height << ", " << video.codec << ")" << utils::colors::RESET << std::endl;
        }
    }
    
    return MediaLibrary(std::move(selected));
}
