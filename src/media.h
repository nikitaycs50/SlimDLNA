#ifndef MEDIA_H
#define MEDIA_H

#include <string>
#include <cstdint>
#include <unordered_map>
#include <vector>

struct DeliveryOptions;

// Represents a video file with metadata
class VideoFile {
public:
    uint32_t id = 0;             // UPnP object ID, assigned by MediaLibrary
    std::string path;            // Full file path
    std::string filename;        // Base filename
    std::string folder;          // Folder relative to the scanned one, e.g. "Series/Season 1"
    uint64_t size = 0;           // File size in bytes
    int64_t mtime = 0;           // Modification time (Unix timestamp)
    
    // FFmpeg extracted metadata
    std::string container;       // FFmpeg format name, e.g. "matroska,webm"
    int64_t duration_ms = 0;     // Duration in milliseconds
    int64_t bitrate = 0;         // Bitrate in bits/sec
    
    std::string codec;           // Video codec name, e.g. "h264"
    int width = 0;               // Video width
    int height = 0;              // Video height
    double fps = 0;              // Average frame rate
    int h264_profile = 0;        // 66 = Baseline, 77 = Main, 100 = High
    int h264_level = 0;          // 41 = level 4.1
    bool yuv420p8 = false;       // 8-bit 4:2:0, the only format older TVs decode
    bool rotated = false;        // Needs a 90 degree turn (phone videos)
    bool interlaced = false;
    
    std::string audio_codec;     // Audio codec name, empty when there is no audio
    int audio_channels = 0;
    
    // Get MIME type
    std::string getMimeType() const;
    
    // Generate DIDL-Lite XML representation for this video.
    // base_url is how the requesting device reaches us, e.g. "http://192.168.1.2:8200"
    std::string toDIDL(uint32_t parent_id, const std::string& base_url, const DeliveryOptions& options,
                       bool has_thumbnail) const;
};

// A folder that contains videos, directly or in its subfolders
struct Folder {
    uint32_t id = 0;             // UPnP object ID, 0 for the scanned folder itself
    uint32_t parent_id = 0;
    std::string name;
    std::string path;            // Relative to the scanned folder, "" for the folder itself
    std::vector<uint32_t> folders; // IDs of subfolders, sorted by name
    std::vector<uint32_t> videos;  // IDs of videos, sorted by name
};

// Collection of video files. Object IDs are derived from the path, so they stay
// the same after a rescan or restart. TVs cache pictures by address and may be in
// the middle of playing one of the videos.
class MediaLibrary {
public:
    // Build the library. The order of the videos is kept
    explicit MediaLibrary(std::vector<VideoFile> videos = {});
    
    // Get all videos
    // In the order the control panels show them: folder by folder, or newest first
    std::vector<const VideoFile*> inDisplayOrder(bool folders) const;
    
    const std::vector<VideoFile>& getVideos() const;
    
    // Get a video or folder by its object ID, or nullptr
    const VideoFile* getVideoById(uint64_t object_id) const;
    const Folder* getFolderById(uint64_t object_id) const;
    
    // Get the folder that a video is in
    const Folder& getFolderOf(const VideoFile& video) const;
    
    // Get total count
    size_t size() const;
    
    // Number of folders, without the scanned folder itself
    size_t folderCount() const;
    
private:
    std::vector<VideoFile> videos_;
    std::unordered_map<uint32_t, size_t> positions_;
    std::unordered_map<uint32_t, Folder> folders_;
    std::unordered_map<std::string, uint32_t> folder_ids_; // By relative path
    
    uint32_t createId(const std::string& text) const;
    uint32_t addFolder(const std::string& path); // With its parents. Returns the ID
};

#endif // MEDIA_H
