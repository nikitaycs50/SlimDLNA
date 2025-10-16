#include "scanner.h"
#include "utils.h"
#include <iostream>
#include <algorithm>
#include <dirent.h>
#include <sys/stat.h>
#include <cstring>

extern "C" {
#include <libavformat/avformat.h>
#include <libavcodec/avcodec.h>
#include <libavutil/avutil.h>
}

VideoScanner::VideoScanner() {
    // Initialize FFmpeg (required for older versions, no-op in newer versions)
    #if LIBAVFORMAT_VERSION_INT < AV_VERSION_INT(58, 9, 100)
    av_register_all();
    #endif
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
    std::transform(ext.begin(), ext.end(), ext.begin(), ::tolower);
    
    // Common video extensions
    const char* video_exts[] = {"mp4", "mkv", "avi", "mov", "wmv", "flv", "webm", "m4v", "mpg", "mpeg"};
    
    for (const char* video_ext : video_exts) {
        if (ext == video_ext) {
            return true;
        }
    }
    
    return false;
}

bool VideoScanner::extractMetadata(VideoFile& video) const {
    AVFormatContext* fmt_ctx = nullptr;
    
    // Open video file
    if (avformat_open_input(&fmt_ctx, video.path.c_str(), nullptr, nullptr) < 0) {
        std::cerr << "Could not open file: " << video.path << std::endl;
        return false;
    }
    
    // Retrieve stream information
    if (avformat_find_stream_info(fmt_ctx, nullptr) < 0) {
        std::cerr << "Could not find stream info: " << video.path << std::endl;
        avformat_close_input(&fmt_ctx);
        return false;
    }
    
    // Get duration (in microseconds, convert to milliseconds)
    if (fmt_ctx->duration != AV_NOPTS_VALUE) {
        video.duration_ms = fmt_ctx->duration / 1000;
    }
    
    // Get bitrate
    video.bitrate = fmt_ctx->bit_rate;
    
    // Find video stream and extract video-specific metadata
    for (unsigned int i = 0; i < fmt_ctx->nb_streams; i++) {
        AVStream* stream = fmt_ctx->streams[i];
        AVCodecParameters* codecpar = stream->codecpar;
        
        if (codecpar->codec_type == AVMEDIA_TYPE_VIDEO) {
            // Get video dimensions
            video.width = codecpar->width;
            video.height = codecpar->height;
            
            // Get codec name
            const AVCodec* codec = avcodec_find_decoder(codecpar->codec_id);
            if (codec) {
                video.codec = codec->name;
            }
            
            break; // Use first video stream
        }
    }
    
    // Close the format context
    avformat_close_input(&fmt_ctx);
    
    return true;
}

void VideoScanner::scanDirectory(const std::string& path, std::vector<VideoFile>& videos) const {
    DIR* dir = opendir(path.c_str());
    if (!dir) {
        std::cerr << "Cannot open directory: " << path << std::endl;
        return;
    }
    
    struct dirent* entry;
    while ((entry = readdir(dir)) != nullptr) {
        // Skip . and ..
        if (strcmp(entry->d_name, ".") == 0 || strcmp(entry->d_name, "..") == 0) {
            continue;
        }
        
        std::string full_path = path + "/" + entry->d_name;
        
        struct stat st;
        if (stat(full_path.c_str(), &st) != 0) {
            continue;
        }
        
        // Recursively scan subdirectories
        if (S_ISDIR(st.st_mode)) {
            scanDirectory(full_path, videos);
        }
        // Check if it's a video file
        else if (S_ISREG(st.st_mode) && isVideoFile(entry->d_name)) {
            VideoFile video;
            video.path = full_path;
            video.filename = entry->d_name;
            video.size = st.st_size;
            video.mtime = st.st_mtime;
            
            // Extract metadata using FFmpeg
            if (extractMetadata(video)) {
                videos.push_back(video);
                std::cout << utils::colors::GREY << "  • " << video.filename 
                         << " (" << utils::formatFileSize(video.size) << ", "
                         << video.width << "x" << video.height << ")" << utils::colors::RESET << std::endl;
            }
        }
    }
    
    closedir(dir);
}

MediaLibrary VideoScanner::scan(const std::string& directory) {
    std::cout << utils::colors::GREY << "  Scanning: " << directory << utils::colors::RESET << std::endl;
    
    std::vector<VideoFile> videos;
    scanDirectory(directory, videos);
    
    std::cout << utils::colors::GREY << "  Total found: " << videos.size() << " video files" << utils::colors::RESET << std::endl;
    
    // Sort by modification time (most recent first)
    std::sort(videos.begin(), videos.end(), 
        [](const VideoFile& a, const VideoFile& b) {
            return a.mtime > b.mtime;
        });
    
    // Limit to 100 most recent files
    if (videos.size() > 100) {
        videos.resize(100);
        std::cout << utils::colors::YELLOW << "  ⚠ Limited to 100 most recently modified files" << utils::colors::RESET << std::endl;
    }
    
    // Create media library
    MediaLibrary library;
    for (const auto& video : videos) {
        library.addVideo(video);
    }
    
    return library;
}

