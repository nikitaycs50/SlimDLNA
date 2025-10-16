#ifndef MEDIA_H
#define MEDIA_H

#include <string>
#include <cstdint>
#include <vector>
#include <memory>

// Represents a video file with metadata
class VideoFile {
public:
    std::string path;           // Full file path
    std::string filename;       // Base filename
    uint64_t size;              // File size in bytes
    int64_t mtime;              // Modification time (Unix timestamp)
    
    // FFmpeg extracted metadata
    int64_t duration_ms;        // Duration in milliseconds
    int width;                  // Video width
    int height;                 // Video height
    std::string codec;          // Video codec name
    int64_t bitrate;            // Bitrate in bits/sec
    
    VideoFile();
    
    // Generate unique object ID for DLNA
    std::string getObjectId() const;
    
    // Get MIME type
    std::string getMimeType() const;
    
    // Generate DIDL-Lite XML representation for this video
    std::string toDIDL(int objectId) const;
};

// Collection of video files
class MediaLibrary {
public:
    MediaLibrary();
    
    // Add a video file to the library
    void addVideo(const VideoFile& video);
    
    // Get all videos
    const std::vector<VideoFile>& getVideos() const;
    
    // Get video by index
    const VideoFile* getVideoByIndex(size_t index) const;
    
    // Get total count
    size_t size() const;
    
    // Clear all videos
    void clear();
    
    // Generate DIDL-Lite XML for all videos or a subset
    std::string generateBrowseResponse(int startIndex, int requestedCount, int& totalMatches) const;
    
private:
    std::vector<VideoFile> videos_;
};

#endif // MEDIA_H

