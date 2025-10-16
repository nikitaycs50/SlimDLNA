#ifndef TRANSCODER_H
#define TRANSCODER_H

#include "media.h"
#include <string>
#include <cstdio>

// FFmpeg-based video transcoder for maximum TV compatibility
class Transcoder {
public:
    Transcoder();
    ~Transcoder();
    
    // Start transcoding a video file
    // Returns FILE* pointer to read transcoded data from (pipe)
    // Returns nullptr on failure
    FILE* startTranscode(const VideoFile* video, uint64_t start_bytes = 0);
    
    // Stop transcoding process
    void stop();
    
    // Check if transcoding is active
    bool isActive() const;
    
    // Get transcoding command for logging
    std::string getCommand() const;
    
private:
    FILE* pipe_;
    bool active_;
    std::string last_command_;
    
    // Build FFmpeg command for old TV compatibility
    std::string buildTranscodeCommand(const VideoFile* video, uint64_t start_bytes);
};

#endif // TRANSCODER_H

