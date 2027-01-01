#include "server_state.h"
#include <algorithm>

ServerState::ServerState(MediaLibrary library, const DeliveryOptions& options, bool thumbnails)
    : library_(std::make_shared<const MediaLibrary>(std::move(library))), options_(options), thumbnails_(thumbnails),
      update_id_(static_cast<uint32_t>(time(nullptr))) {}

void ServerState::increaseUpdateId() {
    // Based on the time, so that it also increases from one run to the next
    update_id_ = std::max(update_id_ + 1, static_cast<uint32_t>(time(nullptr)));
}

std::shared_ptr<const MediaLibrary> ServerState::library() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return library_;
}

void ServerState::setLibrary(MediaLibrary library) {
    auto replacement = std::make_shared<const MediaLibrary>(std::move(library));
    std::lock_guard<std::mutex> lock(mutex_);
    library_ = replacement;
    increaseUpdateId();
}

DeliveryOptions ServerState::options() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return options_;
}

void ServerState::changeOptions(const std::function<void(DeliveryOptions&)>& change) {
    std::lock_guard<std::mutex> lock(mutex_);
    change(options_);
    increaseUpdateId();
}

uint32_t ServerState::updateId() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return update_id_;
}

std::shared_ptr<Stream> ServerState::addStream(const std::string& client, const std::string& title,
                                               const std::string& mode) {
    auto stream = std::make_shared<Stream>();
    stream->client = client;
    stream->title = title;
    stream->mode = mode;
    stream->started = time(nullptr);
    
    std::lock_guard<std::mutex> lock(mutex_);
    stream->id = next_stream_id_++;
    streams_.erase(std::remove_if(streams_.begin(), streams_.end(), [](const auto& s) { return s.expired(); }),
                   streams_.end());
    streams_.push_back(stream);
    return stream;
}

std::vector<std::shared_ptr<const Stream>> ServerState::streams() {
    std::lock_guard<std::mutex> lock(mutex_);
    std::vector<std::shared_ptr<const Stream>> result;
    for (const auto& weak : streams_) {
        if (auto stream = weak.lock()) result.push_back(stream);
    }
    return result;
}

void ServerState::sawDevice(const std::string& ip, const std::string& user_agent) {
    // LG TVs send "... LGE_DLNA_SDK/1.6.0 [TV][LG]42LM620S/04.41.03 ..."
    std::string name = user_agent;
    size_t lg = user_agent.find("[TV][LG]");
    if (lg != std::string::npos) {
        name = "LG " + user_agent.substr(lg + 8, user_agent.find_first_of("/ ", lg + 8) - lg - 8);
    }
    
    std::lock_guard<std::mutex> lock(mutex_);
    if (devices_.size() >= 100 && devices_.count(ip) == 0) return;
    Device& device = devices_[ip];
    device.ip = ip;
    if (!name.empty()) device.name = name.substr(0, 200); // Some requests of a TV come without a name
    device.last_seen = time(nullptr);
    device.requests++;
}

std::vector<Device> ServerState::devices() const {
    std::vector<Device> result;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        for (const auto& entry : devices_) result.push_back(entry.second);
    }
    std::stable_sort(result.begin(), result.end(),
                     [](const Device& a, const Device& b) { return a.last_seen > b.last_seen; });
    return result;
}
