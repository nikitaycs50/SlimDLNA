#ifndef SCANNER_H
#define SCANNER_H

#include "media.h"
#include <atomic>
#include <set>
#include <string>
#include <utility>
#include <vector>
#include <sys/types.h>

class VideoScanner {
public:
    VideoScanner();
    ~VideoScanner();
    
    // Scan directory recursively for video files
    // Returns the most recently modified video files, up to max_videos
    // Ends early when running becomes false
    MediaLibrary scan(const std::string& directory, size_t max_videos, const std::atomic<bool>& running);
    
private:
    // Check if file is a video based on extension
    bool isVideoFile(const std::string& filename) const;
    
    // Extract metadata from video file using FFmpeg
    bool extractMetadata(VideoFile& video) const;
    
    // Recursively list the video files in a directory (without metadata)
    void scanDirectory(const std::string& path, const std::string& folder, std::vector<VideoFile>& videos,
                       std::set<std::pair<dev_t, ino_t>>& visited) const;
};

#endif // SCANNER_H

