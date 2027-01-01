#include "transcoder.h"

int64_t Transcoder::outputBitrate(const VideoFile& video, const Delivery& delivery) {
    if (delivery.copy_video && video.bitrate > 0) return video.bitrate;
    return delivery.height > 720 ? 6500000 : 3400000; // video + audio + container
}

std::vector<std::string> Transcoder::buildArguments(const VideoFile& video, const Delivery& delivery,
                                                    double start_seconds, double length_seconds) {
    std::vector<std::string> args;
    
    // Before -i, so FFmpeg jumps there instead of decoding everything up to it
    if (start_seconds > 0) {
        args.insert(args.end(), {"-ss", std::to_string(start_seconds)});
    }
    if (length_seconds > 0) {
        args.insert(args.end(), {"-t", std::to_string(length_seconds)});
    }
    
    args.insert(args.end(), {"-i", "file:" + video.path});
    
    // First real video stream (capital V skips cover art) and first audio stream
    args.insert(args.end(), {"-map", "0:V:0", "-map", "0:a:0?", "-sn", "-dn"});
    
    if (delivery.copy_video) {
        args.insert(args.end(), {"-c:v", "copy"});
    } else {
        std::string filters = video.interlaced ? "yadif," : "";
        filters += "scale=w='min(" + std::to_string(delivery::MAX_WIDTH) + ",iw)':h='min(" +
                   std::to_string(delivery::MAX_HEIGHT) +
                   ",ih)':force_original_aspect_ratio=decrease:force_divisible_by=2";
        
        // Level 4.0 allows 245760 macroblocks per second: 1080p30 or 720p60
        double fps = video.fps;
        double macroblocks = ((delivery.width + 15) / 16) * ((delivery.height + 15) / 16);
        while (fps > 30.5 && macroblocks * fps > 245760) fps /= 2;
        if (fps < video.fps) filters += ",fps=" + std::to_string(fps);
        
        bool hd = delivery.height > 720;
        args.insert(args.end(), {
            "-vf", filters,
            "-c:v", "libx264", "-preset", "veryfast",
            "-profile:v", "main", "-level", "4.0",
            "-pix_fmt", "yuv420p", // 10-bit sources (HDR, HEVC) fail without this
            "-g", "50",            // A keyframe every ~2 seconds for quick start
            "-b:v", hd ? "6M" : "3M", "-maxrate", hd ? "8M" : "4M", "-bufsize", hd ? "12M" : "6M"});
    }
    
    // AC-3 stereo: part of the broadcast standards, so TVs with a tuner decode it
    args.insert(args.end(), {"-c:a", "ac3", "-b:a", "192k", "-ac", "2", "-ar", "48000"});
    
    // MPEG-TS can be played while it is being produced. Fragmented MP4 (used
    // before) is not supported by older TVs.
    args.insert(args.end(), {"-f", "mpegts", "pipe:1"});
    return args;
}

bool Transcoder::start(const VideoFile& video, const Delivery& delivery, double start_seconds, double length_seconds,
                       const std::atomic<bool>& stopping) {
    stopping_ = &stopping;
    // Only report success once there is something to send
    return process_.start(buildArguments(video, delivery, start_seconds, length_seconds)) &&
           process_.waitForOutput(stopping) && process_.available() > 0;
}

ssize_t Transcoder::read(char* buffer, size_t max) {
    return process_.waitForOutput(*stopping_) ? process_.read(buffer, max) : -1;
}
