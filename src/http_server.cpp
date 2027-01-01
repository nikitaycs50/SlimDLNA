#include "http_server.h"
#include "device.h"
#include "icon_data.h"
#include "transcoder.h"
#include "utils.h"
#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <iostream>
#include <memory>
#include <sstream>
#include <thread>
#include <arpa/inet.h>
#include <fcntl.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <unistd.h>

namespace {

const char* const XML_TYPE = "text/xml; charset=\"utf-8\"";
const size_t MAX_BODY_SIZE = 1024 * 1024;       // SOAP requests are a few hundred bytes
const unsigned int IDLE_TIMEOUT = 120;          // Seconds
const unsigned int STREAM_TIMEOUT = 2 * 3600;   // A paused TV stops reading but stays connected
const int SUBSCRIPTION_SECONDS = 1800;

// Data collected for one request while it is being received
struct RequestState {
    std::string body;
};

using Headers = std::initializer_list<std::pair<const char*, std::string>>;

std::string header(struct MHD_Connection* connection, const char* name) {
    const char* value = MHD_lookup_connection_value(connection, MHD_HEADER_KIND, name);
    return value ? value : "";
}

// Add the common headers, send the response and release it
MHD_Result queue(struct MHD_Connection* connection, int status, struct MHD_Response* response, Headers headers) {
    if (!response) return MHD_NO;
    MHD_add_response_header(response, "Server", utils::getServerString().c_str());
    for (const auto& h : headers) {
        MHD_add_response_header(response, h.first, h.second.c_str());
    }
    MHD_Result result = MHD_queue_response(connection, status, response);
    MHD_destroy_response(response);
    return result;
}

// libmicrohttpd leaves out the body for HEAD requests by itself
MHD_Result sendText(struct MHD_Connection* connection, int status, const std::string& body, const char* type,
                    Headers headers = {}) {
    struct MHD_Response* response =
        MHD_create_response_from_buffer(body.length(), (void*)body.data(), MHD_RESPMEM_MUST_COPY);
    if (response) MHD_add_response_header(response, "Content-Type", type);
    return queue(connection, status, response, headers);
}

MHD_Result sendSoap(struct MHD_Connection* connection, const soap::Reply& reply) {
    if (utils::verboseLevel >= 3) {
        utils::Log() << utils::colors::BLUE << "  📤 SOAP response (" << reply.status << "): " << utils::colors::GREY
                  << reply.body << utils::colors::RESET << std::endl;
    }
    return sendText(connection, reply.status, reply.body, XML_TYPE, {{"EXT", ""}});
}

std::string clientIP(struct MHD_Connection* connection) {
    const union MHD_ConnectionInfo* info = MHD_get_connection_info(connection, MHD_CONNECTION_INFO_CLIENT_ADDRESS);
    char ip[INET_ADDRSTRLEN] = "unknown";
    if (info && info->client_addr && info->client_addr->sa_family == AF_INET) {
        inet_ntop(AF_INET, &((struct sockaddr_in*)info->client_addr)->sin_addr, ip, sizeof(ip));
    }
    return ip;
}

enum class Range { None, Valid, Unsatisfiable };

// Parse "bytes=first-last", "bytes=first-" and "bytes=-suffix_length"
Range parseRange(const std::string& value, uint64_t size, uint64_t& first, uint64_t& last) {
    first = 0;
    last = size > 0 ? size - 1 : 0;
    
    // Malformed ranges and lists of ranges are ignored, as HTTP allows
    if (value.compare(0, 6, "bytes=") != 0) return Range::None;
    std::string spec = utils::trim(value.substr(6));
    size_t dash = spec.find('-');
    if (dash == std::string::npos) return Range::None;
    std::string from = utils::trim(spec.substr(0, dash));
    std::string to = utils::trim(spec.substr(dash + 1));
    
    uint64_t number = 0;
    if (from.empty()) {
        if (!utils::parseUInt(to, number)) return Range::None;
        if (number == 0 || size == 0) return Range::Unsatisfiable;
        first = number >= size ? 0 : size - number;
        return Range::Valid;
    }
    
    if (!utils::parseUInt(from, number)) return Range::None;
    if (!to.empty()) {
        uint64_t end = 0;
        if (!utils::parseUInt(to, end) || end < number) return Range::None;
        last = std::min(last, end);
    }
    if (number >= size) return Range::Unsatisfiable;
    first = number;
    return Range::Valid;
}

// Parse a DLNA time: "123.45" or "0:02:03.45"
bool parseNptTime(const std::string& value, double& seconds) {
    int hours = 0, minutes = 0;
    double secs = 0;
    char extra;
    if (value.find(':') != std::string::npos) {
        if (sscanf(value.c_str(), "%d:%d:%lf%c", &hours, &minutes, &secs, &extra) != 3) return false;
    } else if (sscanf(value.c_str(), "%lf%c", &secs, &extra) != 1) {
        return false;
    }
    seconds = hours * 3600.0 + minutes * 60.0 + secs;
    return seconds >= 0 && seconds < 1e7; // Also rejects "nan" and "inf"
}

// Parse the DLNA header "npt=start-" or "npt=start-end"
bool parseTimeSeek(const std::string& value, double& start, double& end) {
    if (value.compare(0, 4, "npt=") != 0) return false;
    size_t dash = value.find('-');
    if (dash == std::string::npos || !parseNptTime(value.substr(4, dash - 4), start)) return false;
    std::string end_str = value.substr(dash + 1);
    end_str = utils::trim(end_str.substr(0, end_str.find('/')));
    end = 0;
    return end_str.empty() || (parseNptTime(end_str, end) && end > start);
}

std::string formatSeconds(double seconds) {
    char buffer[32];
    snprintf(buffer, sizeof(buffer), "%.3f", seconds);
    return buffer;
}

// Where the data of a response comes from. Its stream is active until the
// response is released
struct FileSource {
    int fd;
    uint64_t offset;
    std::shared_ptr<Stream> stream;
};

struct TranscodedSource {
    Transcoder transcoder;
    std::shared_ptr<Stream> stream;
};

ssize_t readFile(void* cls, uint64_t pos, char* buffer, size_t max) {
    auto* source = static_cast<FileSource*>(cls);
    ssize_t count;
    do {
        count = pread(source->fd, buffer, max, source->offset + pos);
    } while (count < 0 && errno == EINTR);
    if (count <= 0) return MHD_CONTENT_READER_END_WITH_ERROR; // The file was cut off or its disk removed
    source->stream->sent += count;
    return count;
}

void freeFile(void* cls) {
    auto* source = static_cast<FileSource*>(cls);
    close(source->fd);
    delete source;
}

ssize_t readTranscoded(void* cls, uint64_t /*pos*/, char* buffer, size_t max) {
    // The end must be reported explicitly: returning 0 means "try again" and
    // would keep the connection open forever at 100% CPU
    auto* source = static_cast<TranscodedSource*>(cls);
    ssize_t count = source->transcoder.read(buffer, max);
    if (count == 0) return MHD_CONTENT_READER_END_OF_STREAM;
    if (count < 0) return MHD_CONTENT_READER_END_WITH_ERROR;
    source->stream->sent += count;
    return count;
}

void freeTranscoded(void* cls) {
    delete static_cast<TranscodedSource*>(cls);
}

ssize_t readNothing(void*, uint64_t, char*, size_t) {
    return MHD_CONTENT_READER_END_OF_STREAM;
}

// Send an event to a subscriber. Runs in its own thread and must not
// use the HTTPServer object, which may be gone by then
void sendEvent(const std::string& ip, int port, const std::string& path, const std::string& sid,
               uint32_t sequence, const std::string& body) {
    usleep(100000); // Let the device process the SUBSCRIBE response first
    
    std::ostringstream request;
    request << "NOTIFY " << path << " HTTP/1.1\r\n"
            << "HOST: " << ip << ":" << port << "\r\n"
            << "CONTENT-TYPE: " << XML_TYPE << "\r\n"
            << "CONTENT-LENGTH: " << body.length() << "\r\n"
            << "NT: upnp:event\r\n"
            << "NTS: upnp:propchange\r\n"
            << "SID: " << sid << "\r\n"
            << "SEQ: " << sequence << "\r\n"
            << "CONNECTION: close\r\n\r\n"
            << body;
    std::string data = request.str();
    
    int sock = socket(AF_INET, SOCK_STREAM, 0);
    if (sock < 0) return;
    fcntl(sock, F_SETFD, FD_CLOEXEC);
    struct timeval timeout = {5, 0};
    setsockopt(sock, SOL_SOCKET, SO_SNDTIMEO, &timeout, sizeof(timeout));
    setsockopt(sock, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout));
    
    struct sockaddr_in address;
    memset(&address, 0, sizeof(address));
    address.sin_family = AF_INET;
    address.sin_port = htons(port);
    inet_pton(AF_INET, ip.c_str(), &address.sin_addr);
    
    bool sent = connect(sock, (struct sockaddr*)&address, sizeof(address)) == 0;
    for (size_t offset = 0; sent && offset < data.length();) {
        ssize_t count = send(sock, data.data() + offset, data.length() - offset, 0);
        sent = count > 0;
        if (sent) offset += count;
    }
    if (sent) {
        // Closing without reading the reply can reset the connection before the
        // device has processed the event
        char reply[512];
        recv(sock, reply, sizeof(reply), 0);
    }
    close(sock);
    
    if (utils::verboseLevel >= 2) {
        utils::Log() << (sent ? utils::colors::GREEN : utils::colors::RED)
                  << (sent ? "  ✓ Event sent to " : "  ✗ Could not send event to ") << ip << ":" << port
                  << utils::colors::RESET << std::endl;
    }
}

} // namespace

HTTPServer::HTTPServer(int port, ServerState& state, Thumbnails* thumbnails, const std::string& server_name)
    : port_(port), state_(state), thumbnails_(thumbnails), content_dir_(state), daemon_(nullptr), stopping_(false),
      // The port is only part of the identity when it is not the default one:
      // two servers on one computer must not look like the same device
      uuid_(utils::generateStableUUID(port == 8200 ? server_name : server_name + ":" + std::to_string(port))),
      server_name_(server_name) {}

HTTPServer::~HTTPServer() {
    stop();
}

bool HTTPServer::start() {
    if (daemon_) {
        return true;
    }
    
    // One thread per connection: TVs keep browsing and open several connections
    // while a video plays, and a transcode must not block any of them
    stopping_ = false;
    daemon_ = MHD_start_daemon(
        MHD_USE_INTERNAL_POLLING_THREAD | MHD_USE_THREAD_PER_CONNECTION | MHD_USE_POLL,
        port_,
        nullptr, nullptr,
        &HTTPServer::onRequest, this,
        MHD_OPTION_NOTIFY_COMPLETED, &HTTPServer::onCompleted, this,
        MHD_OPTION_CONNECTION_TIMEOUT, IDLE_TIMEOUT,
        MHD_OPTION_CONNECTION_LIMIT, 128u,
        MHD_OPTION_END
    );
    
    if (!daemon_) {
        utils::Log(std::cerr) << utils::colors::RED << "✗ Cannot listen on port " << port_
                  << " (is another media server running?)" << utils::colors::RESET << std::endl;
        return false;
    }
    
    utils::Log() << utils::colors::GREEN << "✓ HTTP server started on port " << port_ << utils::colors::RESET << std::endl;
    return true;
}

void HTTPServer::stop() {
    if (daemon_) {
        stopping_ = true; // Makes running transcodes finish
        MHD_stop_daemon(daemon_);
        daemon_ = nullptr;
        utils::Log() << utils::colors::GREY << "  HTTP server stopped" << utils::colors::RESET << std::endl;
    }
}

const std::string& HTTPServer::getUUID() const {
    return uuid_;
}

std::string HTTPServer::baseUrl(struct MHD_Connection* connection) const {
    std::string ip;
    const union MHD_ConnectionInfo* info = MHD_get_connection_info(connection, MHD_CONNECTION_INFO_CONNECTION_FD);
    struct sockaddr_in local;
    socklen_t len = sizeof(local);
    if (info && getsockname(info->connect_fd, (struct sockaddr*)&local, &len) == 0 && local.sin_family == AF_INET) {
        char buffer[INET_ADDRSTRLEN];
        inet_ntop(AF_INET, &local.sin_addr, buffer, sizeof(buffer));
        ip = buffer;
    } else {
        ip = utils::getLocalIP();
    }
    return "http://" + ip + ":" + std::to_string(port_);
}

MHD_Result HTTPServer::onRequest(void* cls, struct MHD_Connection* connection, const char* url, const char* method,
                                 const char* /*version*/, const char* upload_data, size_t* upload_data_size,
                                 void** con_cls) {
    // Called once when the headers have arrived, then for each piece of the
    // body, and finally with an empty piece when the request is complete
    if (*con_cls == nullptr) {
        *con_cls = new RequestState();
        MHD_set_connection_option(connection, MHD_CONNECTION_OPTION_TIMEOUT, IDLE_TIMEOUT);
        return MHD_YES;
    }
    RequestState* state = static_cast<RequestState*>(*con_cls);
    
    if (*upload_data_size > 0) {
        if (state->body.length() + *upload_data_size > MAX_BODY_SIZE) {
            return MHD_NO; // Closes the connection
        }
        state->body.append(upload_data, *upload_data_size);
        *upload_data_size = 0;
        return MHD_YES;
    }
    
    if (utils::verboseLevel >= 1) {
        utils::Log() << utils::colors::GREY << "  " << method << " " << url << utils::colors::BLUE << " from "
                  << clientIP(connection) << utils::colors::RESET << std::endl;
    }
    if (utils::verboseLevel >= 3) {
        MHD_get_connection_values(connection, MHD_HEADER_KIND,
            [](void*, enum MHD_ValueKind, const char* key, const char* value) -> MHD_Result {
                utils::Log() << utils::colors::GREY << "    " << key << ": " << (value ? value : "")
                          << utils::colors::RESET << std::endl;
                return MHD_YES;
            }, nullptr);
        if (!state->body.empty()) {
            utils::Log() << utils::colors::BLUE << "  📥 Request body: " << utils::colors::GREY << state->body
                      << utils::colors::RESET << std::endl;
        }
    }
    
    HTTPServer* server = static_cast<HTTPServer*>(cls);
    server->state_.sawDevice(clientIP(connection), header(connection, "User-Agent"));
    return server->route(connection, method, url, state->body);
}

void HTTPServer::onCompleted(void* /*cls*/, struct MHD_Connection* /*connection*/, void** con_cls,
                             enum MHD_RequestTerminationCode /*reason*/) {
    // Also called for aborted requests, so nothing leaks when a TV disconnects
    delete static_cast<RequestState*>(*con_cls);
    *con_cls = nullptr;
}

MHD_Result HTTPServer::route(struct MHD_Connection* connection, const std::string& method, const std::string& url,
                             const std::string& body) {
    // HEAD matters: many older TVs check a video with HEAD before playing it
    if (method == "GET" || method == "HEAD") {
        if (url == "/" || url.empty()) {
            return sendText(connection, 200,
                "<html><head><title>SlimDLNA</title></head><body><h1>SlimDLNA Server</h1>"
                "<p>DLNA Media Server is running.</p></body></html>", "text/html");
        }
        if (url == "/description.xml") {
            return sendText(connection, 200,
                device::generateDeviceDescription(baseUrl(connection), uuid_, server_name_), XML_TYPE);
        }
        if (url == "/ContentDirectory.xml") {
            return sendText(connection, 200, device::generateContentDirectoryDescription(), XML_TYPE);
        }
        if (url == "/ConnectionManager.xml") {
            return sendText(connection, 200, device::generateConnectionManagerDescription(), XML_TYPE);
        }
        for (const auto& icon : icons::ALL) {
            if (url == icon.url) {
                struct MHD_Response* response =
                    MHD_create_response_from_buffer(icon.size, (void*)icon.data, MHD_RESPMEM_PERSISTENT);
                return queue(connection, 200, response,
                             {{"Content-Type", icon.mime_type}, {"Cache-Control", "max-age=86400"},
                              {"transferMode.dlna.org", "Interactive"}});
            }
        }
        if (url.compare(0, 7, "/thumb/") == 0) {
            return handleThumbnail(connection, url.substr(7));
        }
        if (url.compare(0, 7, "/video/") == 0) {
            return handleVideo(connection, url.substr(7), method == "HEAD");
        }
    } else if (method == "POST") {
        std::string action = soap::actionName(header(connection, "SOAPACTION"), body);
        if (utils::verboseLevel >= 1) {
            utils::Log() << utils::colors::CYAN << "  🔧 " << action << utils::colors::RESET << std::endl;
        }
        if (url == "/control/ContentDirectory") {
            return sendSoap(connection, content_dir_.handleAction(action, body, baseUrl(connection)));
        }
        if (url == "/control/ConnectionManager") {
            return sendSoap(connection, handleConnectionManager(action));
        }
    } else if (url == "/event/ContentDirectory" || url == "/event/ConnectionManager") {
        if (method == "SUBSCRIBE") {
            return handleSubscribe(connection, url.substr(7));
        }
        if (method == "UNSUBSCRIBE") {
            return handleUnsubscribe(connection);
        }
    }
    
    if (utils::verboseLevel >= 1) {
        utils::Log() << utils::colors::RED << "  ✗ Not found: " << method << " " << url << utils::colors::RESET << std::endl;
    }
    return sendText(connection, 404, "Not Found", "text/plain");
}

MHD_Result HTTPServer::handleVideo(struct MHD_Connection* connection, const std::string& name, bool head_only) {
    // The URL is "/video/<object id>.<extension>"
    uint64_t id = 0;
    auto library = state_.library(); // Keeps the video valid during a rescan
    const VideoFile* video = utils::parseUInt(name.substr(0, name.find('.')), id) ? library->getVideoById(id) : nullptr;
    if (!video) {
        return sendText(connection, 404, "Video not found", "text/plain");
    }
    
    Delivery delivery = delivery::plan(*video, state_.options());
    MHD_set_connection_option(connection, MHD_CONNECTION_OPTION_TIMEOUT, STREAM_TIMEOUT);
    
    return delivery.transcode ? sendTranscoded(connection, *video, delivery, head_only)
                              : sendFile(connection, *video, delivery);
}

MHD_Result HTTPServer::sendFile(struct MHD_Connection* connection, const VideoFile& video, const Delivery& delivery) {
    // Per DLNA, a time seek on something that only supports byte ranges is refused
    if (!header(connection, "TimeSeekRange.dlna.org").empty() && header(connection, "Range").empty()) {
        return sendText(connection, 406, "Time-based seeking is not supported for this video", "text/plain");
    }
    
    int fd = open(video.path.c_str(), O_RDONLY | O_CLOEXEC);
    struct stat st;
    if (fd < 0 || fstat(fd, &st) != 0) {
        utils::Log(std::cerr) << utils::colors::RED << "  ✗ Cannot open " << video.path << ": " << strerror(errno)
                  << utils::colors::RESET << std::endl;
        if (fd >= 0) close(fd);
        return sendText(connection, 404, "Cannot open video", "text/plain");
    }
    
    // Use the current size, the file may have changed since the scan
    uint64_t size = st.st_size;
    uint64_t first, last;
    Range range = parseRange(header(connection, "Range"), size, first, last);
    if (range == Range::Unsatisfiable) {
        close(fd);
        return sendText(connection, 416, "Range Not Satisfiable", "text/plain",
                        {{"Content-Range", "bytes */" + std::to_string(size)}});
    }
    uint64_t length = size > 0 ? last - first + 1 : 0;
    
    auto* source = new FileSource{fd, first, state_.addStream(clientIP(connection), video.filename, "original")};
    source->stream->offset = first;
    source->stream->file_size = size;
    struct MHD_Response* response =
        MHD_create_response_from_callback(length, 256 * 1024, &readFile, source, &freeFile);
    if (!response) {
        freeFile(source);
        return MHD_NO;
    }
    if (range == Range::Valid) {
        MHD_add_response_header(response, "Content-Range",
            ("bytes " + std::to_string(first) + "-" + std::to_string(last) + "/" + std::to_string(size)).c_str());
    }
    if (!state_.options().simple_mode || !header(connection, "getcontentFeatures.dlna.org").empty()) {
        MHD_add_response_header(response, "contentFeatures.dlna.org", delivery.features.c_str());
    }
    
    if (utils::verboseLevel >= 1) {
        utils::Log() << utils::colors::GREEN << "  ▶ " << video.filename << " (original, "
                  << utils::formatFileSize(length) << (range == Range::Valid ? ", partial)" : ")")
                  << utils::colors::RESET << std::endl;
    }
    return queue(connection, range == Range::Valid ? 206 : 200, response,
                 {{"Content-Type", delivery.mime_type}, {"Accept-Ranges", "bytes"},
                  {"transferMode.dlna.org", "Streaming"}});
}

MHD_Result HTTPServer::sendTranscoded(struct MHD_Connection* connection, const VideoFile& video,
                                      const Delivery& delivery, bool head_only) {
    double duration = video.duration_ms / 1000.0;
    double start = 0;
    double end = 0;
    
    std::string time_seek = header(connection, "TimeSeekRange.dlna.org");
    if (!time_seek.empty()) {
        if (!parseTimeSeek(time_seek, start, end)) {
            return sendText(connection, 400, "Invalid time range", "text/plain");
        }
    } else {
        // Byte ranges are not offered here, but a TV that lost its connection may
        // still ask for one. Continue at about the right moment instead of
        // starting over.
        uint64_t first, last;
        if (parseRange(header(connection, "Range"), UINT64_MAX, first, last) == Range::Valid && last == UINT64_MAX - 1) {
            start = first * 8.0 / Transcoder::outputBitrate(video, delivery);
        }
    }
    if (start > 0 && duration > 0 && start >= duration) {
        return sendText(connection, 416, "Range Not Satisfiable", "text/plain");
    }
    
    struct MHD_Response* response;
    if (head_only) {
        // Same headers, without starting FFmpeg
        response = MHD_create_response_from_callback(MHD_SIZE_UNKNOWN, 1024, &readNothing, nullptr, nullptr);
    } else {
        std::unique_ptr<TranscodedSource> source(new TranscodedSource());
        source->stream = state_.addStream(clientIP(connection), video.filename,
                                          delivery.copy_video ? "repackaged" : "converted");
        source->stream->start_seconds = start;
        if (!source->transcoder.start(video, delivery, start, end > 0 ? end - start : 0, stopping_)) {
            if (!stopping_) {
                utils::Log(std::cerr) << utils::colors::RED << "  ✗ FFmpeg could not convert " << video.path
                          << " (run with -vv for details)" << utils::colors::RESET << std::endl;
            }
            return sendText(connection, 500, "Transcoding failed", "text/plain");
        }
        response = MHD_create_response_from_callback(MHD_SIZE_UNKNOWN, 64 * 1024, &readTranscoded, source.get(),
                                                     &freeTranscoded);
        if (response) source.release(); // Now owned by the response
    }
    if (!response) return MHD_NO;
    
    // Older TVs cannot play chunked responses. This makes the end of the stream
    // the end of the connection instead, as in HTTP/1.0.
    MHD_set_response_options(response, MHD_RF_HTTP_1_0_COMPATIBLE_STRICT, MHD_RO_END);
    
    if (!time_seek.empty() && duration > 0) {
        MHD_add_response_header(response, "TimeSeekRange.dlna.org",
            ("npt=" + formatSeconds(start) + "-" + formatSeconds(end > 0 ? std::min(end, duration) : duration) + "/" +
             formatSeconds(duration)).c_str());
    }
    if (!state_.options().simple_mode || !header(connection, "getcontentFeatures.dlna.org").empty()) {
        MHD_add_response_header(response, "contentFeatures.dlna.org", delivery.features.c_str());
    }
    
    if (utils::verboseLevel >= 1 && !head_only) {
        utils::Log() << utils::colors::GREEN << "  ▶ " << video.filename
                  << (delivery.copy_video ? " (repackaged, original picture)" : " (converted to H.264)")
                  << utils::colors::RESET << std::endl;
    }
    return queue(connection, 200, response,
                 {{"Content-Type", delivery.mime_type}, {"Accept-Ranges", "none"},
                  {"transferMode.dlna.org", "Streaming"}});
}

MHD_Result HTTPServer::handleThumbnail(struct MHD_Connection* connection, const std::string& name) {
    // The URL is "/thumb/<object id>.jpg" or "/thumb/<object id>-small.jpg"
    uint64_t id = 0;
    auto library = state_.library();
    const VideoFile* video = utils::parseUInt(name.substr(0, name.find_first_of(".-")), id) ? library->getVideoById(id) : nullptr;
    if (!video) {
        return sendText(connection, 404, "Video not found", "text/plain");
    }
    
    bool small = name.find("-small") != std::string::npos;
    std::string path = thumbnails_ ? thumbnails_->get(*video, small) : "";
    int fd = path.empty() ? -1 : open(path.c_str(), O_RDONLY | O_CLOEXEC);
    struct stat st;
    if (fd >= 0 && fstat(fd, &st) == 0 && st.st_size > 0) {
        struct MHD_Response* response = MHD_create_response_from_fd64(st.st_size, fd); // Closes fd when done
        if (!response) close(fd);
        return queue(connection, 200, response,
                     {{"Content-Type", "image/jpeg"}, {"Cache-Control", "max-age=3600"},
                      {"contentFeatures.dlna.org", small ? "DLNA.ORG_PN=JPEG_TN" : "DLNA.ORG_PN=JPEG_SM"},
                      {"transferMode.dlna.org", "Interactive"}});
    }
    if (fd >= 0) close(fd);
    
    // No picture (yet): show the server icon, but do not let the TV remember it
    const auto& icon = icons::ALL[0];
    return queue(connection, 200, MHD_create_response_from_buffer(icon.size, (void*)icon.data, MHD_RESPMEM_PERSISTENT),
                 {{"Content-Type", icon.mime_type}, {"Cache-Control", "no-cache"}, {"transferMode.dlna.org", "Interactive"}});
}

soap::Reply HTTPServer::handleConnectionManager(const std::string& action) const {
    static const char* const SERVICE = "ConnectionManager";
    if (action == "GetProtocolInfo") {
        return soap::success(SERVICE, action,
            "<Source>" + utils::escapeXml(delivery::sourceProtocolInfo(state_.options())) + "</Source><Sink></Sink>");
    }
    if (action == "GetCurrentConnectionIDs") {
        return soap::success(SERVICE, action, "<ConnectionIDs>0</ConnectionIDs>");
    }
    if (action == "GetCurrentConnectionInfo") {
        return soap::success(SERVICE, action,
            "<RcsID>-1</RcsID><AVTransportID>-1</AVTransportID><ProtocolInfo></ProtocolInfo>"
            "<PeerConnectionManager></PeerConnectionManager><PeerConnectionID>-1</PeerConnectionID>"
            "<Direction>Output</Direction><Status>OK</Status>");
    }
    return soap::fault(401, "Invalid Action");
}

std::string HTTPServer::eventBody(const std::string& service) const {
    std::string properties;
    auto add = [&properties](const char* name, const std::string& value) {
        properties += std::string("<e:property><") + name + ">" + utils::escapeXml(value) + "</" + name + "></e:property>";
    };
    if (service == "ContentDirectory") {
        add("SystemUpdateID", std::to_string(state_.updateId()));
    } else {
        add("SourceProtocolInfo", delivery::sourceProtocolInfo(state_.options()));
        add("SinkProtocolInfo", "");
        add("CurrentConnectionIDs", "0");
    }
    return "<?xml version=\"1.0\" encoding=\"utf-8\"?>\n"
           "<e:propertyset xmlns:e=\"urn:schemas-upnp-org:event-1-0\">" + properties + "</e:propertyset>";
}

MHD_Result HTTPServer::handleSubscribe(struct MHD_Connection* connection, const std::string& service) {
    std::string sid = header(connection, "SID");
    std::string callback = header(connection, "CALLBACK");
    time_t now = time(nullptr);
    
    if (sid.empty()) {
        // CALLBACK format: <http://192.168.1.106:1752/path>, possibly several.
        // Only the subscribing device itself is accepted as the target, otherwise
        // anyone could make this server send requests to other machines.
        std::string ip = clientIP(connection);
        size_t begin = callback.find("<http://" + ip);
        size_t end = begin == std::string::npos ? begin : callback.find('>', begin);
        if (end == std::string::npos) {
            return sendText(connection, 412, "Precondition Failed", "text/plain");
        }
        std::string rest = callback.substr(begin + 8 + ip.length(), end - begin - 8 - ip.length()); // ":port/path"
        size_t slash = rest.find('/');
        std::string path = slash == std::string::npos ? "/" : rest.substr(slash);
        rest = rest.substr(0, slash);
        uint64_t port = 80;
        bool valid = rest.empty() || (rest[0] == ':' && utils::parseUInt(rest.substr(1), port));
        if (!valid || port == 0 || port > 65535) {
            return sendText(connection, 412, "Precondition Failed", "text/plain");
        }
        
        sid = "uuid:" + utils::generateUUID();
        {
            std::lock_guard<std::mutex> lock(subscriptions_mutex_);
            for (auto it = subscriptions_.begin(); it != subscriptions_.end();) {
                it = it->second.expires < now ? subscriptions_.erase(it) : std::next(it);
            }
            subscriptions_[sid] = {service, ip, (int)port, path, 1, now + SUBSCRIPTION_SECONDS};
        }
        std::thread(sendEvent, ip, (int)port, path, sid, 0, eventBody(service)).detach();
    } else {
        // Renewal. An unknown SID (e.g. from before a restart) must be refused so
        // that the device subscribes again.
        std::lock_guard<std::mutex> lock(subscriptions_mutex_);
        auto it = subscriptions_.find(sid);
        if (it == subscriptions_.end() || it->second.expires < now) {
            return sendText(connection, 412, "Precondition Failed", "text/plain");
        }
        it->second.expires = now + SUBSCRIPTION_SECONDS;
    }
    
    return sendText(connection, 200, "", XML_TYPE,
                    {{"SID", sid}, {"TIMEOUT", "Second-" + std::to_string(SUBSCRIPTION_SECONDS)}});
}

MHD_Result HTTPServer::handleUnsubscribe(struct MHD_Connection* connection) {
    std::lock_guard<std::mutex> lock(subscriptions_mutex_);
    bool known = subscriptions_.erase(header(connection, "SID")) > 0;
    return sendText(connection, known ? 200 : 412, "", "text/plain");
}

void HTTPServer::notifyUpdate() {
    std::lock_guard<std::mutex> lock(subscriptions_mutex_);
    time_t now = time(nullptr);
    for (auto& entry : subscriptions_) {
        Subscription& s = entry.second;
        if (s.expires < now) continue;
        std::thread(sendEvent, s.ip, s.port, s.path, entry.first, s.sequence++, eventBody(s.service)).detach();
    }
}
