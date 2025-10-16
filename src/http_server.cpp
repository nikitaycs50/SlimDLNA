#include "http_server.h"
#include "device.h"
#include "utils.h"
#include "transcoder.h"
#include <iostream>
#include <fstream>
#include <cstring>
#include <sstream>
#include <arpa/inet.h>
#include <sys/socket.h>
#include <netdb.h>
#include <unistd.h>
#include <thread>

// Helper struct for POST data
struct PostData {
    std::string body;
};

HTTPServer::HTTPServer(int port, MediaLibrary* library, ContentDirectory* contentDir, const std::string& server_name, bool transcode)
    : port_(port), library_(library), contentDir_(contentDir), daemon_(nullptr), running_(false), server_name_(server_name), transcode_enabled_(transcode) {
    uuid_ = utils::generateUUID();
}

HTTPServer::~HTTPServer() {
    stop();
}

bool HTTPServer::start() {
    if (running_) {
        return true;
    }
    
    // Start MHD daemon (without MHD_USE_DEBUG to suppress benign socket errors)
    daemon_ = MHD_start_daemon(
        MHD_USE_SELECT_INTERNALLY,
        port_,
        nullptr, nullptr,
        &HTTPServer::handleRequest, this,
        MHD_OPTION_END
    );
    
    if (!daemon_) {
        std::cerr << utils::colors::RED << "✗ Failed to start HTTP server on port " << port_ << utils::colors::RESET << std::endl;
        return false;
    }
    
    running_ = true;
    std::cout << utils::colors::GREEN << "✓ HTTP server started on port " << port_ << utils::colors::RESET << std::endl;
    return true;
}

void HTTPServer::stop() {
    if (daemon_) {
        MHD_stop_daemon(daemon_);
        daemon_ = nullptr;
        running_ = false;
        std::cout << utils::colors::GREY << "  HTTP server stopped" << utils::colors::RESET << std::endl;
    }
}

bool HTTPServer::isRunning() const {
    return running_;
}

int HTTPServer::getPort() const {
    return port_;
}

const std::string& HTTPServer::getUUID() const {
    return uuid_;
}

MHD_Result HTTPServer::handleRequest(void* cls,
                                    struct MHD_Connection* connection,
                                    const char* url,
                                    const char* method,
                                    const char* /*version*/,
                                    const char* upload_data,
                                    size_t* upload_data_size,
                                    void** con_cls) {
    HTTPServer* server = static_cast<HTTPServer*>(cls);
    std::string url_str(url);
    std::string method_str(method);
    
    // Get client IP
    const union MHD_ConnectionInfo* conn_info = MHD_get_connection_info(connection, MHD_CONNECTION_INFO_CLIENT_ADDRESS);
    std::string client_ip = "unknown";
    if (conn_info && conn_info->client_addr) {
        char ip_str[INET_ADDRSTRLEN];
        struct sockaddr_in* addr = (struct sockaddr_in*)conn_info->client_addr;
        inet_ntop(AF_INET, &addr->sin_addr, ip_str, INET_ADDRSTRLEN);
        client_ip = ip_str;
    }
    
    // Only log requests in verbose mode
    if (utils::verboseLevel >= 2) {
        std::cout << utils::colors::GREY << "  " << method_str << " " << url_str 
                  << utils::colors::BLUE << " from " << client_ip << utils::colors::RESET << std::endl;
    }
    
    // Verbose: Print request headers
    if (utils::verboseLevel >= 3) {
        std::cout << utils::colors::BLUE << "  📋 Request headers:" << utils::colors::RESET << std::endl;
        const char* user_agent = MHD_lookup_connection_value(connection, MHD_HEADER_KIND, "User-Agent");
        if (user_agent) {
            std::cout << utils::colors::GREY << "    User-Agent: " << user_agent << utils::colors::RESET << std::endl;
        }
        const char* host = MHD_lookup_connection_value(connection, MHD_HEADER_KIND, "Host");
        if (host) {
            std::cout << utils::colors::GREY << "    Host: " << host << utils::colors::RESET << std::endl;
        }
        const char* content_type = MHD_lookup_connection_value(connection, MHD_HEADER_KIND, "Content-Type");
        if (content_type) {
            std::cout << utils::colors::GREY << "    Content-Type: " << content_type << utils::colors::RESET << std::endl;
        }
        const char* soap_action = MHD_lookup_connection_value(connection, MHD_HEADER_KIND, "SOAPACTION");
        if (soap_action) {
            std::cout << utils::colors::GREY << "    SOAPACTION: " << soap_action << utils::colors::RESET << std::endl;
        }
    }
    
    // Handle SUBSCRIBE requests for UPnP eventing
    if (method_str == "SUBSCRIBE") {
        if (url_str == "/event/ContentDirectory" || url_str == "/event/ConnectionManager") {
            const char* callback = MHD_lookup_connection_value(connection, MHD_HEADER_KIND, "CALLBACK");
            const char* nt = MHD_lookup_connection_value(connection, MHD_HEADER_KIND, "NT");
            const char* sid_header = MHD_lookup_connection_value(connection, MHD_HEADER_KIND, "SID");
            
            if (utils::verboseLevel >= 2) {
                std::cout << utils::colors::CYAN << "  → Event subscription for " << url_str << utils::colors::RESET << std::endl;
            }
            
            if (utils::verboseLevel >= 3) {
                if (callback) std::cout << utils::colors::GREY << "    CALLBACK: " << callback << utils::colors::RESET << std::endl;
                if (nt) std::cout << utils::colors::GREY << "    NT: " << nt << utils::colors::RESET << std::endl;
                if (sid_header) std::cout << utils::colors::GREY << "    SID: " << sid_header << utils::colors::RESET << std::endl;
            }
            
            // Check if it's a renewal (has SID) or new subscription (has CALLBACK)
            std::string sid;
            if (sid_header) {
                // Renewal
                sid = sid_header;
            } else {
                // New subscription - generate SID
                sid = "uuid:" + utils::generateUUID();
            }
            
            // Build SUBSCRIBE response
            struct MHD_Response* response = MHD_create_response_from_buffer(0, nullptr, MHD_RESPMEM_PERSISTENT);
            MHD_add_response_header(response, "SID", sid.c_str());
            MHD_add_response_header(response, "TIMEOUT", "Second-1800");
            MHD_add_response_header(response, "Server", "macOS/24.6.0 UPnP/1.0 SlimDLNA/1.0");
            
            if (utils::verboseLevel >= 3) {
                std::cout << utils::colors::GREEN << "  ✓ Subscription ID: " << sid << utils::colors::RESET << std::endl;
            }
            
            MHD_Result ret = MHD_queue_response(connection, 200, response);
            MHD_destroy_response(response);
            
            // Send initial event notification in a separate thread (non-blocking)
            if (callback) {
                std::string callback_str(callback);
                std::string sid_copy = sid;
                std::string service = (url_str == "/event/ContentDirectory") ? "ContentDirectory" : "ConnectionManager";
                HTTPServer* srv = server;
                
                std::thread([srv, callback_str, sid_copy, service]() {
                    // Small delay to ensure subscription response is received first
                    usleep(100000); // 100ms
                    srv->sendInitialEventNotification(callback_str, sid_copy, service);
                }).detach();
            }
            
            return ret;
        }
    }
    
    // Handle UNSUBSCRIBE requests
    if (method_str == "UNSUBSCRIBE") {
        if (url_str == "/event/ContentDirectory" || url_str == "/event/ConnectionManager") {
            if (utils::verboseLevel >= 2) {
                std::cout << utils::colors::GREY << "  → Event unsubscription" << utils::colors::RESET << std::endl;
            }
            
            struct MHD_Response* response = MHD_create_response_from_buffer(0, nullptr, MHD_RESPMEM_PERSISTENT);
            MHD_Result ret = MHD_queue_response(connection, 200, response);
            MHD_destroy_response(response);
            return ret;
        }
    }
    
    // Handle GET requests
    if (method_str == "GET") {
        if (url_str == "/description.xml") {
            return server->handleDescriptionRequest(connection);
        } else if (url_str == "/ContentDirectory.xml") {
            std::string xml = device::generateContentDirectoryDescription();
            
            // Verbose: Print XML content
            if (utils::verboseLevel >= 3) {
                std::cout << utils::colors::BLUE << "  📄 ContentDirectory Service XML:" << utils::colors::RESET << std::endl;
                std::cout << utils::colors::GREY << xml << utils::colors::RESET << std::endl;
            }
            
            struct MHD_Response* response = MHD_create_response_from_buffer(
                xml.length(), (void*)xml.c_str(), MHD_RESPMEM_MUST_COPY);
            MHD_add_response_header(response, "Content-Type", "text/xml; charset=\"utf-8\"");
            MHD_add_response_header(response, "Server", "macOS/24.6.0 UPnP/1.0 DLNADOC/1.50 SlimDLNA/1.0");
            MHD_Result ret = MHD_queue_response(connection, 200, response);
            MHD_destroy_response(response);
            return ret;
        } else if (url_str == "/ConnectionManager.xml") {
            std::string xml = device::generateConnectionManagerDescription();
            
            // Verbose: Print XML content
            if (utils::verboseLevel >= 3) {
                std::cout << utils::colors::BLUE << "  📄 ConnectionManager Service XML:" << utils::colors::RESET << std::endl;
                std::cout << utils::colors::GREY << xml << utils::colors::RESET << std::endl;
            }
            
            struct MHD_Response* response = MHD_create_response_from_buffer(
                xml.length(), (void*)xml.c_str(), MHD_RESPMEM_MUST_COPY);
            MHD_add_response_header(response, "Content-Type", "text/xml; charset=\"utf-8\"");
            MHD_add_response_header(response, "Server", "macOS/24.6.0 UPnP/1.0 DLNADOC/1.50 SlimDLNA/1.0");
            MHD_Result ret = MHD_queue_response(connection, 200, response);
            MHD_destroy_response(response);
            return ret;
        } else if (url_str.substr(0, 7) == "/video/") {
            std::string video_path = url_str.substr(7);
            return server->handleVideoRequest(connection, video_path);
        }
    }
    // Handle POST requests (UPnP control)
    else if (method_str == "POST") {
        // First call - setup
        if (*con_cls == nullptr) {
            PostData* post_data = new PostData();
            *con_cls = post_data;
            return MHD_YES;
        }
        
        PostData* post_data = static_cast<PostData*>(*con_cls);
        
        // Accumulate upload data
        if (*upload_data_size > 0) {
            post_data->body.append(upload_data, *upload_data_size);
            *upload_data_size = 0;
            
            if (utils::verboseLevel >= 3) {
                std::cout << utils::colors::BLUE << "  📥 Receiving POST data (" 
                         << post_data->body.length() << " bytes)" << utils::colors::RESET << std::endl;
            }
            
            return MHD_YES;
        }
        
        // All data received, process request
        const char* soap_action = MHD_lookup_connection_value(connection, MHD_HEADER_KIND, "SOAPACTION");
        std::string action = soap_action ? soap_action : "";
        
        if (utils::verboseLevel >= 3 && !post_data->body.empty()) {
            std::cout << utils::colors::BLUE << "  📦 Complete POST body (" 
                     << post_data->body.length() << " bytes):" << utils::colors::RESET << std::endl;
            std::cout << utils::colors::GREY << post_data->body << utils::colors::RESET << std::endl;
        }
        
        // Route to appropriate handler based on URL
        MHD_Result result;
        if (url_str == "/control/ContentDirectory") {
            if (utils::verboseLevel >= 2) {
                std::cout << utils::colors::CYAN << "  → ContentDirectory control" << utils::colors::RESET << std::endl;
            }
            result = server->handleControlRequest(connection, post_data->body);
        } else if (url_str == "/control/ConnectionManager") {
            if (utils::verboseLevel >= 2) {
                std::cout << utils::colors::CYAN << "  → ConnectionManager control" << utils::colors::RESET << std::endl;
            }
            result = server->handleConnectionManagerControl(connection, post_data->body);
        } else {
            std::cout << utils::colors::RED << "  ✗ Unknown POST endpoint: " << url_str << utils::colors::RESET << std::endl;
            const char* not_found = "Not Found";
            struct MHD_Response* response = MHD_create_response_from_buffer(
                strlen(not_found), (void*)not_found, MHD_RESPMEM_PERSISTENT);
            result = MHD_queue_response(connection, 404, response);
            MHD_destroy_response(response);
        }
        delete post_data;
        return result;
    }
    
    // 404 Not Found
    std::cout << utils::colors::RED << "  ✗ 404 Not Found: " << url_str << utils::colors::RESET << std::endl;
    const char* not_found = "Not Found";
    struct MHD_Response* response = MHD_create_response_from_buffer(
        strlen(not_found), (void*)not_found, MHD_RESPMEM_PERSISTENT);
    MHD_Result ret = MHD_queue_response(connection, 404, response);
    MHD_destroy_response(response);
    return ret;
}

MHD_Result HTTPServer::handleVideoRequest(struct MHD_Connection* connection, const std::string& path) {
    // URL decode the path to get the actual filename
    std::string decoded_path = utils::urlDecode(path);
    
    if (utils::verboseLevel >= 2) {
        std::cout << utils::colors::MAGENTA << "  🎬 Video request: " << decoded_path << utils::colors::RESET << std::endl;
    }
    
    // Find the video file by filename (compare with decoded path)
    const VideoFile* video = nullptr;
    for (size_t i = 0; i < library_->size(); ++i) {
        const VideoFile* v = library_->getVideoByIndex(i);
        if (v && v->filename == decoded_path) {
            video = v;
            if (utils::verboseLevel >= 3) {
                std::cout << utils::colors::GREEN << "  ✓ Found: " << v->filename 
                         << " (" << utils::formatFileSize(v->size) << ")" << utils::colors::RESET << std::endl;
            }
            break;
        }
    }
    
    if (!video) {
        std::cout << utils::colors::RED << "  ✗ Video not found: " << path << utils::colors::RESET << std::endl;
        const char* not_found = "Video not found";
        struct MHD_Response* response = MHD_create_response_from_buffer(
            strlen(not_found), (void*)not_found, MHD_RESPMEM_PERSISTENT);
        MHD_Result ret = MHD_queue_response(connection, 404, response);
        MHD_destroy_response(response);
        return ret;
    }
    
    // Get Range header
    const char* range_header = MHD_lookup_connection_value(connection, MHD_HEADER_KIND, "Range");
    
    if (utils::verboseLevel >= 3 && range_header) {
        std::cout << utils::colors::BLUE << "  📍 Range: " << range_header << utils::colors::RESET << std::endl;
    }
    
    return sendFileRange(connection, video, range_header);
}

// Context for file streaming with range support
struct FileStreamContext {
    FILE* file;
    uint64_t offset;  // Start offset for range requests
    Transcoder* transcoder;  // Optional transcoder (nullptr for direct streaming)
};

// Callback for streaming file content
static ssize_t file_reader_callback(void* cls, uint64_t pos, char* buf, size_t max) {
    FileStreamContext* ctx = (FileStreamContext*)cls;
    
    // For transcoding, just read from pipe (no seeking)
    if (ctx->transcoder) {
        return fread(buf, 1, max, ctx->file);
    }
    
    // For direct streaming, seek to absolute position: offset + pos
    fseek(ctx->file, ctx->offset + pos, SEEK_SET);
    return fread(buf, 1, max, ctx->file);
}

// Callback to close file when done
static void file_free_callback(void* cls) {
    FileStreamContext* ctx = (FileStreamContext*)cls;
    if (ctx) {
        if (ctx->transcoder) {
            ctx->transcoder->stop();
            delete ctx->transcoder;
        } else if (ctx->file) {
            fclose(ctx->file);
        }
        delete ctx;
    }
}

MHD_Result HTTPServer::sendFileRange(struct MHD_Connection* connection,
                                    const VideoFile* video,
                                    const char* range_header) {
    uint64_t file_size = video->size;
    uint64_t start = 0;
    uint64_t end = file_size - 1;
    int status_code = 200;
    
    // Parse Range header if present
    if (range_header) {
        // Format: "bytes=start-end"
        if (strncmp(range_header, "bytes=", 6) == 0) {
            const char* range_spec = range_header + 6;
            char* dash = strchr((char*)range_spec, '-');
            if (dash) {
                std::string start_str(range_spec, dash - range_spec);
                std::string end_str(dash + 1);
                
                if (!start_str.empty()) {
                    start = std::stoull(start_str);
                }
                if (!end_str.empty()) {
                    end = std::stoull(end_str);
                }
                
                status_code = 206; // Partial Content
            }
        }
    }
    
    // Calculate content length
    uint64_t content_length = end - start + 1;
    FILE* file = nullptr;
    Transcoder* transcoder = nullptr;
    
    // Choose transcoding or direct streaming
    if (transcode_enabled_) {
        // Transcode for old TV compatibility
        transcoder = new Transcoder();
        file = transcoder->startTranscode(video, start);
        
        if (!file) {
            delete transcoder;
            const char* error = "Transcoding failed";
            struct MHD_Response* response = MHD_create_response_from_buffer(
                strlen(error), (void*)error, MHD_RESPMEM_PERSISTENT);
            MHD_Result ret = MHD_queue_response(connection, 500, response);
            MHD_destroy_response(response);
            return ret;
        }
        
        // For transcoding, content length is unknown (streaming)
        content_length = MHD_SIZE_UNKNOWN;
        status_code = 200;  // No range support when transcoding
        
    } else {
        // Direct streaming (no transcoding)
        file = fopen(video->path.c_str(), "rb");
        if (!file) {
            const char* error = "Cannot open file";
            struct MHD_Response* response = MHD_create_response_from_buffer(
                strlen(error), (void*)error, MHD_RESPMEM_PERSISTENT);
            MHD_Result ret = MHD_queue_response(connection, 500, response);
            MHD_destroy_response(response);
            return ret;
        }
    }
    
    // Create streaming context
    FileStreamContext* ctx = new FileStreamContext();
    ctx->file = file;
    ctx->offset = transcode_enabled_ ? 0 : start;  // Offset only for direct streaming
    ctx->transcoder = transcoder;  // Will be nullptr for direct streaming
    
    // Create response with callback (efficient for large files!)
    struct MHD_Response* response = MHD_create_response_from_callback(
        content_length,
        64 * 1024,  // 64KB buffer size for better performance
        &file_reader_callback,
        ctx,
        &file_free_callback
    );
    
    // Set headers with proper string management
    std::string mime_type = video->getMimeType();
    MHD_add_response_header(response, "Content-Type", mime_type.c_str());
    MHD_add_response_header(response, "Accept-Ranges", "bytes");
    
    if (status_code == 206) {
        std::string content_range = "bytes " + std::to_string(start) + "-" + std::to_string(end) + "/" + std::to_string(file_size);
        MHD_add_response_header(response, "Content-Range", content_range.c_str());
    }
    
    if (utils::verboseLevel >= 2) {
        if (transcode_enabled_) {
            std::cout << utils::colors::GREEN << "  ✓ Streaming (transcoded H.264)" << utils::colors::RESET << std::endl;
        } else {
            std::cout << utils::colors::GREEN << "  ✓ Streaming: " 
                      << utils::formatFileSize(content_length) 
                      << (status_code == 206 ? " (partial)" : " (full)")
                      << utils::colors::RESET << std::endl;
        }
    }
    
    MHD_Result ret = MHD_queue_response(connection, status_code, response);
    MHD_destroy_response(response);
    
    return ret;
}

MHD_Result HTTPServer::handleDescriptionRequest(struct MHD_Connection* connection) {
    std::string local_ip = utils::getLocalIP();
    std::string xml = device::generateDeviceDescription(local_ip, port_, uuid_, server_name_);
    
    // Verbose: Print XML content
    if (utils::verboseLevel >= 3) {
        std::cout << utils::colors::BLUE << "  📄 Device Description XML:" << utils::colors::RESET << std::endl;
        std::cout << utils::colors::GREY << xml << utils::colors::RESET << std::endl;
    }
    
    struct MHD_Response* response = MHD_create_response_from_buffer(
        xml.length(), (void*)xml.c_str(), MHD_RESPMEM_MUST_COPY);
    
    MHD_add_response_header(response, "Content-Type", "text/xml; charset=\"utf-8\"");
    MHD_add_response_header(response, "Server", "macOS/24.6.0 UPnP/1.0 DLNADOC/1.50 SlimDLNA/1.0");
    MHD_Result ret = MHD_queue_response(connection, 200, response);
    MHD_destroy_response(response);
    
    return ret;
}

MHD_Result HTTPServer::handleControlRequest(struct MHD_Connection* connection, const std::string& body) {
    // Get SOAP action from header
    const char* soap_action = MHD_lookup_connection_value(connection, MHD_HEADER_KIND, "SOAPACTION");
    std::string action = soap_action ? soap_action : "";
    
    // Handle ContentDirectory requests
    std::string response_xml = contentDir_->handleSOAPRequest(action, body);
    
    if (utils::verboseLevel >= 3) {
        std::cout << utils::colors::GREEN << "  ✓ Response size: " << response_xml.length() 
                  << " bytes" << utils::colors::RESET << std::endl;
    }
    
    struct MHD_Response* response = MHD_create_response_from_buffer(
        response_xml.length(), (void*)response_xml.c_str(), MHD_RESPMEM_MUST_COPY);
    
    MHD_add_response_header(response, "Content-Type", "text/xml; charset=\"utf-8\"");
    MHD_add_response_header(response, "Server", "macOS/24.6.0 UPnP/1.0 DLNADOC/1.50 SlimDLNA/1.0");
    MHD_add_response_header(response, "EXT", "");
    MHD_Result ret = MHD_queue_response(connection, 200, response);
    MHD_destroy_response(response);
    
    if (utils::verboseLevel >= 2) {
        std::cout << utils::colors::GREEN << "  ✓ SOAP response sent" << utils::colors::RESET << std::endl;
    }
    
    return ret;
}

MHD_Result HTTPServer::handleConnectionManagerControl(struct MHD_Connection* connection, const std::string& /*body*/) {
    // Get SOAP action from header
    const char* soap_action = MHD_lookup_connection_value(connection, MHD_HEADER_KIND, "SOAPACTION");
    std::string action = soap_action ? soap_action : "";
    
    if (utils::verboseLevel >= 3) {
        std::cout << utils::colors::BLUE << "  🔧 ConnectionManager SOAP: " << action << utils::colors::RESET << std::endl;
    }
    
    std::ostringstream response_xml;
    
    // Handle GetProtocolInfo - this is the most commonly called action
    if (action.find("GetProtocolInfo") != std::string::npos) {
        // List of supported protocols (what content formats we can serve)
        std::string protocol_info = 
            "http-get:*:video/mp4:*,"
            "http-get:*:video/x-matroska:*,"
            "http-get:*:video/x-msvideo:*,"
            "http-get:*:video/quicktime:*,"
            "http-get:*:video/x-ms-wmv:*,"
            "http-get:*:video/x-flv:*,"
            "http-get:*:video/webm:*,"
            "http-get:*:video/mpeg:*";
        
        response_xml << "<?xml version=\"1.0\"?>\n"
                    << "<s:Envelope xmlns:s=\"http://schemas.xmlsoap.org/soap/envelope/\" "
                    << "s:encodingStyle=\"http://schemas.xmlsoap.org/soap/encoding/\">\n"
                    << "  <s:Body>\n"
                    << "    <u:GetProtocolInfoResponse xmlns:u=\"urn:schemas-upnp-org:service:ConnectionManager:1\">\n"
                    << "      <Source>" << protocol_info << "</Source>\n"
                    << "      <Sink></Sink>\n"
                    << "    </u:GetProtocolInfoResponse>\n"
                    << "  </s:Body>\n"
                    << "</s:Envelope>";
    }
    // Handle GetCurrentConnectionIDs
    else if (action.find("GetCurrentConnectionIDs") != std::string::npos) {
        response_xml << "<?xml version=\"1.0\"?>\n"
                    << "<s:Envelope xmlns:s=\"http://schemas.xmlsoap.org/soap/envelope/\" "
                    << "s:encodingStyle=\"http://schemas.xmlsoap.org/soap/encoding/\">\n"
                    << "  <s:Body>\n"
                    << "    <u:GetCurrentConnectionIDsResponse xmlns:u=\"urn:schemas-upnp-org:service:ConnectionManager:1\">\n"
                    << "      <ConnectionIDs>0</ConnectionIDs>\n"
                    << "    </u:GetCurrentConnectionIDsResponse>\n"
                    << "  </s:Body>\n"
                    << "</s:Envelope>";
    }
    // Handle GetCurrentConnectionInfo
    else if (action.find("GetCurrentConnectionInfo") != std::string::npos) {
        response_xml << "<?xml version=\"1.0\"?>\n"
                    << "<s:Envelope xmlns:s=\"http://schemas.xmlsoap.org/soap/envelope/\" "
                    << "s:encodingStyle=\"http://schemas.xmlsoap.org/soap/encoding/\">\n"
                    << "  <s:Body>\n"
                    << "    <u:GetCurrentConnectionInfoResponse xmlns:u=\"urn:schemas-upnp-org:service:ConnectionManager:1\">\n"
                    << "      <RcsID>0</RcsID>\n"
                    << "      <AVTransportID>0</AVTransportID>\n"
                    << "      <ProtocolInfo></ProtocolInfo>\n"
                    << "      <PeerConnectionManager></PeerConnectionManager>\n"
                    << "      <PeerConnectionID>-1</PeerConnectionID>\n"
                    << "      <Direction>Output</Direction>\n"
                    << "      <Status>OK</Status>\n"
                    << "    </u:GetCurrentConnectionInfoResponse>\n"
                    << "  </s:Body>\n"
                    << "</s:Envelope>";
    }
    else {
        // Unknown action
        response_xml << "<?xml version=\"1.0\"?>\n"
                    << "<s:Envelope xmlns:s=\"http://schemas.xmlsoap.org/soap/envelope/\">\n"
                    << "  <s:Body>\n"
                    << "    <s:Fault>\n"
                    << "      <faultcode>s:Client</faultcode>\n"
                    << "      <faultstring>Invalid Action</faultstring>\n"
                    << "    </s:Fault>\n"
                    << "  </s:Body>\n"
                    << "</s:Envelope>";
    }
    
    std::string response_str = response_xml.str();
    
    if (utils::verboseLevel >= 3) {
        std::cout << utils::colors::BLUE << "  📤 ConnectionManager Response:" << utils::colors::RESET << std::endl;
        std::cout << utils::colors::GREY << response_str << utils::colors::RESET << std::endl;
    }
    
    struct MHD_Response* response = MHD_create_response_from_buffer(
        response_str.length(), (void*)response_str.c_str(), MHD_RESPMEM_MUST_COPY);
    
    MHD_add_response_header(response, "Content-Type", "text/xml; charset=\"utf-8\"");
    MHD_add_response_header(response, "Server", "macOS/24.6.0 UPnP/1.0 DLNADOC/1.50 SlimDLNA/1.0");
    MHD_add_response_header(response, "EXT", "");
    MHD_Result ret = MHD_queue_response(connection, 200, response);
    MHD_destroy_response(response);
    
    return ret;
}

void HTTPServer::sendInitialEventNotification(const std::string& callback_url, const std::string& sid, const std::string& service_type) {
    // Parse callback URL to extract host and path
    // Format: <http://192.168.1.106:1752/path>
    std::string url = callback_url;
    
    // Remove angle brackets
    if (url.front() == '<') url = url.substr(1);
    if (url.back() == '>') url = url.substr(0, url.length() - 1);
    
    // Parse URL
    size_t proto_end = url.find("://");
    if (proto_end == std::string::npos) return;
    
    std::string rest = url.substr(proto_end + 3);
    size_t slash_pos = rest.find('/');
    
    std::string host_port = (slash_pos != std::string::npos) ? rest.substr(0, slash_pos) : rest;
    std::string path = (slash_pos != std::string::npos) ? rest.substr(slash_pos) : "/";
    
    // Split host:port
    std::string host;
    int port = 80;
    size_t colon_pos = host_port.find(':');
    if (colon_pos != std::string::npos) {
        host = host_port.substr(0, colon_pos);
        port = std::stoi(host_port.substr(colon_pos + 1));
    } else {
        host = host_port;
    }
    
    // Build event notification XML
    std::ostringstream event_xml;
    event_xml << "<?xml version=\"1.0\"?>\n"
              << "<e:propertyset xmlns:e=\"urn:schemas-upnp-org:event-1-0\">\n";
    
    if (service_type == "ContentDirectory") {
        event_xml << "  <e:property>\n"
                  << "    <SystemUpdateID>0</SystemUpdateID>\n"
                  << "  </e:property>\n";
    } else if (service_type == "ConnectionManager") {
        event_xml << "  <e:property>\n"
                  << "    <SourceProtocolInfo>http-get:*:video/mp4:*,http-get:*:video/x-matroska:*,http-get:*:video/x-msvideo:*,http-get:*:video/quicktime:*,http-get:*:video/x-ms-wmv:*,http-get:*:video/x-flv:*,http-get:*:video/webm:*,http-get:*:video/mpeg:*</SourceProtocolInfo>\n"
                  << "  </e:property>\n"
                  << "  <e:property>\n"
                  << "    <SinkProtocolInfo></SinkProtocolInfo>\n"
                  << "  </e:property>\n"
                  << "  <e:property>\n"
                  << "    <CurrentConnectionIDs>0</CurrentConnectionIDs>\n"
                  << "  </e:property>\n";
    }
    
    event_xml << "</e:propertyset>";
    
    std::string event_body = event_xml.str();
    
    // Build HTTP NOTIFY request
    std::ostringstream notify_request;
    notify_request << "NOTIFY " << path << " HTTP/1.1\r\n"
                   << "HOST: " << host << ":" << port << "\r\n"
                   << "CONTENT-TYPE: text/xml; charset=\"utf-8\"\r\n"
                   << "CONTENT-LENGTH: " << event_body.length() << "\r\n"
                   << "NT: upnp:event\r\n"
                   << "NTS: upnp:propchange\r\n"
                   << "SID: " << sid << "\r\n"
                   << "SEQ: 0\r\n"
                   << "\r\n"
                   << event_body;
    
    std::string request = notify_request.str();
    
    // Send HTTP request to callback URL
    int sock = socket(AF_INET, SOCK_STREAM, 0);
    if (sock < 0) {
        if (utils::verboseLevel >= 1) {
            std::cout << utils::colors::RED << "  ✗ Failed to create socket for event notification" << utils::colors::RESET << std::endl;
        }
        return;
    }
    
    struct hostent* server_host = gethostbyname(host.c_str());
    if (!server_host) {
        close(sock);
        if (utils::verboseLevel >= 1) {
            std::cout << utils::colors::RED << "  ✗ Failed to resolve host: " << host << utils::colors::RESET << std::endl;
        }
        return;
    }
    
    struct sockaddr_in serv_addr;
    memset(&serv_addr, 0, sizeof(serv_addr));
    serv_addr.sin_family = AF_INET;
    memcpy(&serv_addr.sin_addr.s_addr, server_host->h_addr, server_host->h_length);
    serv_addr.sin_port = htons(port);
    
    if (connect(sock, (struct sockaddr*)&serv_addr, sizeof(serv_addr)) < 0) {
        close(sock);
        if (utils::verboseLevel >= 1) {
            std::cout << utils::colors::RED << "  ✗ Failed to connect to " << host << ":" << port << utils::colors::RESET << std::endl;
        }
        return;
    }
    
    send(sock, request.c_str(), request.length(), 0);
    close(sock);
    
    if (utils::verboseLevel >= 2) {
        std::cout << utils::colors::GREEN << "  ✓ Initial event to " << host << ":" << port 
                  << " (" << service_type << ")" << utils::colors::RESET << std::endl;
    }
    
    if (utils::verboseLevel >= 3) {
        std::cout << utils::colors::BLUE << "  📤 Event NOTIFY:" << utils::colors::RESET << std::endl;
        std::cout << utils::colors::GREY << request << utils::colors::RESET << std::endl;
    }
}

