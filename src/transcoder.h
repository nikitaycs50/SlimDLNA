#ifndef TRANSCODER_H
#define TRANSCODER_H

#include "delivery.h"
#include "ffmpeg_process.h"
#include "media.h"
#include <atomic>
#include <string>
#include <vector>

// Converts one video for TV playback while it is being watched
class Transcoder {
public:
    // Approximate bitrate (bits/sec) of the converted stream
    static int64_t outputBitrate(const VideoFile& video, const Delivery& delivery);
    
    // Start converting at start_seconds. length_seconds <= 0 means until the end.
    // Waits for the first output, so false reliably means "cannot be converted".
    // Setting `stopping` ends the conversion.
    bool start(const VideoFile& video, const Delivery& delivery, double start_seconds, double length_seconds,
               const std::atomic<bool>& stopping);
    
    // Read converted data. Returns 0 at the end of the video, -1 on error or shutdown
    ssize_t read(char* buffer, size_t max);
    
private:
    FFmpegProcess process_;
    const std::atomic<bool>* stopping_ = nullptr;
    
    static std::vector<std::string> buildArguments(const VideoFile& video, const Delivery& delivery,
                                                   double start_seconds, double length_seconds);
};

#endif // TRANSCODER_H
