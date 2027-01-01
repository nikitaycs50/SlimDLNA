#ifndef SERVER_STATE_H
#define SERVER_STATE_H

#include "delivery.h"
#include "media.h"
#include <atomic>
#include <cstdint>
#include <ctime>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

// A video that is being sent to a device right now
struct Stream {
    uint64_t id = 0;
    std::string client;                 // IP address
    std::string title;
    std::string mode;                   // "original", "repackaged" or "converted"
    time_t started = 0;
    double start_seconds = 0;           // Where playback began (converted videos)
    uint64_t offset = 0;                // Where playback began (original files)
    uint64_t file_size = 0;             // 0 when not known in advance
    std::atomic<uint64_t> sent{0};      // Bytes
};

// A device that has sent requests
struct Device {
    std::string ip;
    std::string name;
    time_t last_seen = 0;
    uint64_t requests = 0;
};

// Everything that can change while the server runs. Shared by the request
// threads and the control panels, so every method is thread-safe.
class ServerState {
public:
    ServerState(MediaLibrary library, const DeliveryOptions& options, bool thumbnails);
    
    // The current library. Stays valid for as long as the caller holds it, even
    // when a rescan replaces the library in the meantime
    std::shared_ptr<const MediaLibrary> library() const;
    void setLibrary(MediaLibrary library);
    
    DeliveryOptions options() const;
    // Two control panels can change different options at the same time
    void changeOptions(const std::function<void(DeliveryOptions&)>& change);
    
    // Do videos have preview pictures?
    bool hasThumbnails() const { return thumbnails_; }
    
    // Changes with the library and the options, so TVs know that a listing they
    // have cached is out of date
    uint32_t updateId() const;
    
    // Register a stream. It counts as active until the returned pointer is released
    std::shared_ptr<Stream> addStream(const std::string& client, const std::string& title, const std::string& mode);
    std::vector<std::shared_ptr<const Stream>> streams();
    
    void sawDevice(const std::string& ip, const std::string& user_agent);
    std::vector<Device> devices() const; // Most recent first
    
private:
    mutable std::mutex mutex_;
    std::shared_ptr<const MediaLibrary> library_;
    DeliveryOptions options_;
    const bool thumbnails_;
    uint32_t update_id_;
    uint64_t next_stream_id_ = 1;
    std::vector<std::weak_ptr<Stream>> streams_;
    std::map<std::string, Device> devices_;
    
    void increaseUpdateId(); // Needs mutex_
};

#endif // SERVER_STATE_H
