#ifndef SCANNER_H
#define SCANNER_H

#include "media.h"
#include <string>

class VideoScanner {
public:
    VideoScanner();
    ~VideoScanner();
    
    // Scan directory recursively for video files
    // Returns up to 100 most recently modified video files
    MediaLibrary scan(const std::string& directory);
    
private:
    // Check if file is a video based on extension
    bool isVideoFile(const std::string& filename) const;
    
    // Extract metadata from video file using FFmpeg
    bool extractMetadata(VideoFile& video) const;
    
    // Recursively scan directory
    void scanDirectory(const std::string& path, std::vector<VideoFile>& videos) const;
};

#endif // SCANNER_H

