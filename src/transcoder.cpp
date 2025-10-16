#include "transcoder.h"
#include "utils.h"
#include <iostream>
#include <sstream>
#include <unistd.h>
#include <signal.h>
#include <sys/wait.h>

Transcoder::Transcoder() : pipe_(nullptr), active_(false) {}

Transcoder::~Transcoder() {
    stop();
}

std::string Transcoder::buildTranscodeCommand(const VideoFile* video, uint64_t start_bytes) {
    std::ostringstream cmd;
    
    // Build FFmpeg command optimized for 7-8 year old TVs
    // Suppress errors (broken pipe is normal when client seeks/disconnects)
    cmd << "ffmpeg -hide_banner -loglevel quiet";
    
    // Input file (with shell escaping)
    cmd << " -i \"" << video->path << "\"";
    
    // Seek if needed (for range requests)
    if (start_bytes > 0 && video->bitrate > 0) {
        // Convert bytes to seconds approximately
        double start_seconds = (double)start_bytes * 8.0 / (double)video->bitrate;
        cmd << " -ss " << (int)start_seconds;
    }
    
    // Video encoding - H.264 for maximum compatibility
    cmd << " -c:v libx264";
    cmd << " -preset veryfast";  // Fast encoding, decent quality
    cmd << " -profile:v main";   // Main profile (compatible with old TVs)
    cmd << " -level 4.0";        // Level 4.0 (supports 1080p)
    
    // Downscale 4K to 1080p for old TVs
    if (video->height > 1080) {
        cmd << " -vf scale=-2:1080";
    }
    
    // Target bitrate for old TVs (4-8 Mbps)
    if (video->height >= 1080) {
        cmd << " -b:v 6M -maxrate 8M -bufsize 12M";
    } else {
        cmd << " -b:v 3M -maxrate 4M -bufsize 6M";
    }
    
    // Audio encoding - AAC stereo (universal compatibility)
    cmd << " -c:a aac";
    cmd << " -b:a 192k";
    cmd << " -ac 2";  // Stereo
    cmd << " -ar 48000";  // 48kHz
    
    // Output format - MP4 for streaming
    cmd << " -f mp4";
    cmd << " -movflags +frag_keyframe+empty_moov+default_base_moof";  // Streaming-friendly MP4
    
    // Output to stdout
    cmd << " -";
    
    return cmd.str();
}

FILE* Transcoder::startTranscode(const VideoFile* video, uint64_t start_bytes) {
    if (active_) {
        stop();
    }
    
    last_command_ = buildTranscodeCommand(video, start_bytes);
    
    if (utils::verboseLevel >= 3) {
        std::cout << utils::colors::YELLOW << "  🔄 Starting transcode: " << video->filename << utils::colors::RESET << std::endl;
        std::cout << utils::colors::BLUE << "  Command: " << last_command_ << utils::colors::RESET << std::endl;
    }
    
    // Open pipe to FFmpeg process
    pipe_ = popen(last_command_.c_str(), "r");
    
    if (!pipe_) {
        std::cerr << utils::colors::RED << "  ✗ Failed to start FFmpeg transcoder" << utils::colors::RESET << std::endl;
        return nullptr;
    }
    
    active_ = true;
    
    return pipe_;
}

void Transcoder::stop() {
    if (pipe_) {
        pclose(pipe_);
        pipe_ = nullptr;
    }
    active_ = false;
}

bool Transcoder::isActive() const {
    return active_;
}

std::string Transcoder::getCommand() const {
    return last_command_;
}

