#include "web_server.h"
#include "icon_data.h"
#include "utils.h"
#include "version.h"
#include "web_data.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <sstream>
#include <arpa/inet.h>
#include <sys/socket.h>

#ifdef __linux__
#include <sys/random.h>
#endif

namespace {

const size_t MAX_BODY_SIZE = 1024;
const size_t MAX_LOG_LINES = 1000;   // In one answer
const size_t MAX_SESSIONS = 100;
const int MAX_WRONG_PINS = 5;
const int LOCK_SECONDS = 60;
const char* const COOKIE = "slimdlna";
const char* const JSON = "application/json";

void randomBytes(unsigned char* buffer, size_t size) {
#ifdef __linux__
    if (getrandom(buffer, size, 0) != static_cast<ssize_t>(size)) abort();
#else
    arc4random_buf(buffer, size);
#endif
}

std::string header(struct MHD_Connection* connection, const char* name) {
    const char* value = MHD_lookup_connection_value(connection, MHD_HEADER_KIND, name);
    return value ? value : "";
}

std::string argument(struct MHD_Connection* connection, const char* name) {
    const char* value = MHD_lookup_connection_value(connection, MHD_GET_ARGUMENT_KIND, name);
    return value ? value : "";
}

MHD_Result send(struct MHD_Connection* connection, int status, const std::string& body, const char* type,
                const std::string& cookie = "", const char* cache = "no-store") {
    struct MHD_Response* response =
        MHD_create_response_from_buffer(body.length(), (void*)body.data(), MHD_RESPMEM_MUST_COPY);
    if (!response) return MHD_NO;
    MHD_add_response_header(response, "Content-Type", type);
    MHD_add_response_header(response, "Cache-Control", cache);
    // File names and device names come from elsewhere. Even if one got into the
    // page as code, the browser would not run it
    MHD_add_response_header(response, "Content-Security-Policy",
                            "default-src 'none'; script-src 'self'; style-src 'self'; img-src 'self'; connect-src 'self'; "
                            "manifest-src 'self'; base-uri 'none'; form-action 'none'; frame-ancestors 'none'");
    MHD_add_response_header(response, "X-Content-Type-Options", "nosniff");
    MHD_add_response_header(response, "Referrer-Policy", "no-referrer");
    if (!cookie.empty()) MHD_add_response_header(response, "Set-Cookie", cookie.c_str());
    MHD_Result result = MHD_queue_response(connection, status, response);
    MHD_destroy_response(response);
    return result;
}

MHD_Result sendError(struct MHD_Connection* connection, int status, const char* message) {
    return send(connection, status, std::string("{\"error\":\"") + message + "\"}", JSON);
}

// Is the browser on the same computer? Then both ends of the connection have the
// same address, whether it uses localhost or the address in the network
bool isSameComputer(struct MHD_Connection* connection) {
    const union MHD_ConnectionInfo* info = MHD_get_connection_info(connection, MHD_CONNECTION_INFO_CONNECTION_FD);
    struct sockaddr_in local = {}, peer = {};
    socklen_t local_length = sizeof(local), peer_length = sizeof(peer);
    return info && getsockname(info->connect_fd, (struct sockaddr*)&local, &local_length) == 0 &&
           getpeername(info->connect_fd, (struct sockaddr*)&peer, &peer_length) == 0 &&
           local.sin_family == AF_INET && peer.sin_family == AF_INET && local.sin_addr.s_addr == peer.sin_addr.s_addr;
}

// Websites can point their own domain name at an address in the home network and
// then read from it (DNS rebinding). So only names that no website can have are accepted
bool isLocalName(std::string host) {
    host = utils::toLower(host.substr(0, host.find(':')));
    struct in_addr address;
    return host == "localhost" || inet_pton(AF_INET, host.c_str(), &address) == 1 ||
           (host.size() > 6 && host.compare(host.size() - 6, 6, ".local") == 0);
}

std::string quote(const std::string& text) {
    std::string result = "\"";
    for (char c : text) {
        if (c == '"' || c == '\\') {
            result += '\\';
            result += c;
        } else if (static_cast<unsigned char>(c) < 0x20) {
            char escaped[8];
            snprintf(escaped, sizeof(escaped), "\\u%04x", c);
            result += escaped;
        } else {
            result += c;
        }
    }
    return result + "\"";
}

// Writes "key":value pairs with commas between them
class Object {
public:
    Object& text(const char* key, const std::string& value) { return raw(key, quote(value)); }
    Object& number(const char* key, int64_t value) { return raw(key, std::to_string(value)); }
    Object& boolean(const char* key, bool value) { return raw(key, value ? "true" : "false"); }
    Object& raw(const char* key, const std::string& json) {
        json_ += (json_.empty() ? "\"" : ",\"") + std::string(key) + "\":" + json;
        return *this;
    }
    std::string str() const { return "{" + json_ + "}"; }
    
private:
    std::string json_;
};

std::string array(const std::vector<std::string>& items) {
    std::string result;
    for (const auto& item : items) result += (result.empty() ? "" : ",") + item;
    return "[" + result + "]";
}

const char* modeName(TranscodeMode mode) {
    return mode == TranscodeMode::Auto ? "auto" : mode == TranscodeMode::Always ? "always" : "never";
}

} // namespace

WebServer::WebServer(int port, const Control& control) : port_(port), control_(control) {}

WebServer::~WebServer() {
    stop();
}

std::string WebServer::createPin() {
    uint32_t number;
    do {
        randomBytes(reinterpret_cast<unsigned char*>(&number), sizeof(number));
    } while (number >= 4294000000u); // Otherwise some PINs would be more likely than others
    char pin[8];
    snprintf(pin, sizeof(pin), "%06u", number % 1000000);
    return pin;
}

bool WebServer::start() {
    // All answers are short and come from memory or small files, so one thread is enough
    daemon_ = MHD_start_daemon(MHD_USE_INTERNAL_POLLING_THREAD | MHD_USE_POLL, port_, nullptr, nullptr,
                               &WebServer::onRequest, this,
                               MHD_OPTION_NOTIFY_COMPLETED, &WebServer::onCompleted, this,
                               MHD_OPTION_CONNECTION_TIMEOUT, 30u,
                               MHD_OPTION_CONNECTION_LIMIT, 64u,
                               MHD_OPTION_END);
    return daemon_ != nullptr;
}

void WebServer::stop() {
    if (!daemon_) return;
    MHD_stop_daemon(daemon_);
    daemon_ = nullptr;
}

MHD_Result WebServer::onRequest(void* cls, struct MHD_Connection* connection, const char* url, const char* method,
                                const char* /*version*/, const char* upload_data, size_t* upload_data_size,
                                void** con_cls) {
    // See HTTPServer::onRequest. Requests are not logged: the page sends one every
    // second, and the log would only show itself
    if (*con_cls == nullptr) {
        *con_cls = new std::string();
        return MHD_YES;
    }
    std::string& body = *static_cast<std::string*>(*con_cls);
    if (*upload_data_size > 0) {
        if (body.length() + *upload_data_size > MAX_BODY_SIZE) return MHD_NO;
        body.append(upload_data, *upload_data_size);
        *upload_data_size = 0;
        return MHD_YES;
    }
    
    WebServer* server = static_cast<WebServer*>(cls);
    if (!isLocalName(header(connection, "Host"))) {
        return sendError(connection, 403, "Open this page with the IP address of the server");
    }
    if (strcmp(method, "GET") == 0 || strcmp(method, "HEAD") == 0) return server->get(connection, url);
    if (strcmp(method, "POST") == 0) return server->post(connection, url, body);
    return sendError(connection, 405, "Method not allowed");
}

void WebServer::onCompleted(void*, struct MHD_Connection*, void** con_cls, enum MHD_RequestTerminationCode) {
    delete static_cast<std::string*>(*con_cls);
    *con_cls = nullptr;
}

MHD_Result WebServer::get(struct MHD_Connection* connection, const std::string& url) {
    for (const auto& file : web::ALL) {
        if (url == file.url) {
            return send(connection, 200, std::string(reinterpret_cast<const char*>(file.data), file.size), file.mime_type,
                        "", "no-cache");
        }
    }
    for (const auto& icon : icons::ALL) {
        if (url == icon.url) {
            return send(connection, 200, std::string(reinterpret_cast<const char*>(icon.data), icon.size), icon.mime_type,
                        "", "max-age=86400");
        }
    }
    if (url == "/api/status") return send(connection, 200, statusJson(mayChange(connection)), JSON);
    if (url == "/api/videos") return send(connection, 200, videosJson(), JSON);
    if (url == "/api/log") {
        uint64_t from = 0;
        utils::parseUInt(argument(connection, "from"), from);
        return send(connection, 200, logJson(from), JSON);
    }
    if (url.compare(0, 7, "/thumb/") == 0 && control_.thumbnails) {
        uint64_t id = 0;
        auto library = control_.state.library();
        const VideoFile* video = utils::parseUInt(url.substr(7), id) ? library->getVideoById(id) : nullptr;
        // Only pictures that exist: waiting for one would stop all other requests
        if (video && control_.thumbnails->status(*video) == Thumbnails::Status::Ready) {
            std::ifstream file(control_.thumbnails->get(*video, true), std::ios::binary);
            std::string data((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
            if (!data.empty()) return send(connection, 200, data, "image/jpeg", "", "max-age=3600");
        }
    }
    return sendError(connection, 404, "Not found");
}

bool WebServer::mayChange(struct MHD_Connection* connection) {
    if (isSameComputer(connection)) return true;
    const char* cookie = MHD_lookup_connection_value(connection, MHD_COOKIE_KIND, COOKIE);
    std::lock_guard<std::mutex> lock(mutex_);
    return cookie && sessions_.count(cookie) > 0;
}

MHD_Result WebServer::login(struct MHD_Connection* connection, const std::string& pin) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (time(nullptr) < locked_until_) {
        return sendError(connection, 429, "Too many wrong PINs. Wait a minute, then try again");
    }
    if (pin != control_.pin) {
        if (++wrong_pins_ >= MAX_WRONG_PINS) {
            wrong_pins_ = 0;
            locked_until_ = time(nullptr) + LOCK_SECONDS;
            utils::Log() << utils::colors::YELLOW << "⚠ Web interface: " << MAX_WRONG_PINS
                         << " wrong PINs, locked for a minute" << utils::colors::RESET << std::endl;
        }
        return sendError(connection, 403, "Wrong PIN. It is shown in the terminal where the server runs");
    }
    
    wrong_pins_ = 0;
    unsigned char bytes[16];
    randomBytes(bytes, sizeof(bytes));
    std::string session;
    char hex[3];
    for (unsigned char byte : bytes) {
        snprintf(hex, sizeof(hex), "%02x", byte);
        session += hex;
    }
    if (sessions_.size() >= MAX_SESSIONS) sessions_.clear();
    sessions_.insert(session);
    return send(connection, 200, "{}", JSON, std::string(COOKIE) + "=" + session + "; Path=/; HttpOnly; SameSite=Strict");
}

MHD_Result WebServer::post(struct MHD_Connection* connection, const std::string& url, const std::string& body) {
    // Other websites can send simple requests to this address, but browsers do
    // not let them add a header. Without this, any website could stop the server
    if (header(connection, "X-SlimDLNA").empty()) return sendError(connection, 403, "Header X-SlimDLNA is missing");
    
    if (url == "/api/login") return login(connection, body);
    if (!mayChange(connection)) return sendError(connection, 401, "Enter the PIN first");
    
    auto done = [connection] { return send(connection, 200, "{}", JSON); };
    if (url == "/api/level" && body.size() == 1 && body[0] >= '0' && body[0] <= '3') {
        utils::verboseLevel = body[0] - '0';
        return done();
    }
    if (url == "/api/convert" && (body == "auto" || body == "always" || body == "never")) {
        if (!control_.can_convert) return sendError(connection, 409, "Converting needs ffmpeg: brew install ffmpeg");
        control_.changeOptions([&body](DeliveryOptions& options) {
            options.transcode = body == "auto" ? TranscodeMode::Auto :
                                body == "always" ? TranscodeMode::Always : TranscodeMode::Never;
        });
        return done();
    }
    if (url == "/api/simple" && (body == "on" || body == "off")) {
        control_.changeOptions([&body](DeliveryOptions& options) { options.simple_mode = body == "on"; });
        return done();
    }
    if (url == "/api/folders" && (body == "on" || body == "off")) {
        control_.changeOptions([&body](DeliveryOptions& options) { options.folders = body == "on"; });
        return done();
    }
    if (url == "/api/rescan") {
        control_.rescan(); // Does nothing if one is already running
        return done();
    }
    if (url == "/api/log/clear") {
        utils::Log::clear();
        return done();
    }
    if (url == "/api/quit") {
        control_.quit();
        return done();
    }
    return sendError(connection, 404, "Unknown command or value");
}

std::string WebServer::statusJson(bool may_change) const {
    auto library = control_.state.library();
    DeliveryOptions options = control_.state.options();
    
    std::vector<std::string> streams;
    for (const auto& stream : control_.state.streams()) {
        streams.push_back(Object().number("id", stream->id).text("title", stream->title).text("client", stream->client)
                              .text("mode", stream->mode).number("sent", stream->sent).number("offset", stream->offset)
                              .number("size", stream->file_size)
                              .number("start", static_cast<int64_t>(stream->start_seconds)).str());
    }
    std::vector<std::string> devices;
    time_t now = time(nullptr);
    for (const auto& device : control_.state.devices()) {
        devices.push_back(Object().text("ip", device.ip).text("name", device.name)
                              .number("ago", now - device.last_seen).str());
        if (devices.size() == 10) break;
    }
    
    Object status;
    status.text("version", APP_VERSION).number("build", APP_BUILD_NUMBER).text("name", control_.name)
        .text("address", control_.address).text("path", control_.path).number("uptime", now - control_.started)
        .boolean("mayChange", may_change).boolean("canConvert", control_.can_convert)
        .boolean("scanning", control_.is_scanning())
        .number("videos", library->size())
        .number("folderCount", library->folderCount() > 0 ? library->folderCount() + 1 : 0)
        .number("update", control_.state.updateId())
        .text("convert", modeName(options.transcode)).boolean("simple", options.simple_mode)
        .boolean("folders", options.folders).number("level", utils::verboseLevel)
        .raw("streams", array(streams)).raw("devices", array(devices));
    if (control_.thumbnails) {
        auto progress = control_.thumbnails->progress();
        status.raw("previews", Object().number("total", progress.total).number("ready", progress.ready)
                                   .number("failed", progress.failed).str());
    }
    return status.str();
}

std::string WebServer::videosJson() const {
    auto library = control_.state.library();
    DeliveryOptions options = control_.state.options();
    std::vector<std::string> videos;
    for (const VideoFile* video : library->inDisplayOrder(options.folders)) {
        Delivery delivery = delivery::plan(*video, options);
        Object item;
        item.number("id", video->id).text("name", video->filename).text("folder", video->folder)
            .number("seconds", video->duration_ms / 1000).number("size", video->size).text("codec", video->codec)
            .number("width", video->width).number("height", video->height)
            .text("gets", !delivery.transcode ? "original" : delivery.copy_video ? "repackaged" : "converted");
        if (control_.thumbnails) {
            auto status = control_.thumbnails->status(*video);
            item.text("preview", status == Thumbnails::Status::Ready ? "ready" :
                                 status == Thumbnails::Status::Failed ? "failed" : "waiting");
        }
        videos.push_back(item.str());
    }
    return array(videos);
}

std::string WebServer::logJson(uint64_t from) const {
    utils::Log::Part part = utils::Log::linesFrom(from, MAX_LOG_LINES);
    std::vector<std::string> lines;
    for (const auto& line : part.lines) lines.push_back(quote(line));
    return Object().number("first", part.first).number("next", part.next).raw("lines", array(lines)).str();
}
