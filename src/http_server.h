#ifndef HTTP_SERVER_H
#define HTTP_SERVER_H

#include "media.h"
#include "content_directory.h"
#include <string>
#include <memory>
#include <microhttpd.h>

class HTTPServer {
public:
    HTTPServer(int port, MediaLibrary* library, ContentDirectory* contentDir, const std::string& server_name = "SlimDLNA", bool transcode = true);
    ~HTTPServer();
    
    // Start the HTTP server
    bool start();
    
    // Stop the HTTP server
    void stop();
    
    // Check if server is running
    bool isRunning() const;
    
    // Get server port
    int getPort() const;
    
    // Get device UUID
    const std::string& getUUID() const;
    
private:
    int port_;
    MediaLibrary* library_;
    ContentDirectory* contentDir_;
    struct MHD_Daemon* daemon_;
    bool running_;
    std::string uuid_;
    std::string server_name_;
    bool transcode_enabled_;
    
    // Static callback for libmicrohttpd
    static MHD_Result handleRequest(void* cls,
                                   struct MHD_Connection* connection,
                                   const char* url,
                                   const char* method,
                                   const char* version,
                                   const char* upload_data,
                                   size_t* upload_data_size,
                                   void** con_cls);
    
    // Handle different request types
    MHD_Result handleVideoRequest(struct MHD_Connection* connection, const std::string& path);
    MHD_Result handleDescriptionRequest(struct MHD_Connection* connection);
    MHD_Result handleControlRequest(struct MHD_Connection* connection, const std::string& body);
    MHD_Result handleConnectionManagerControl(struct MHD_Connection* connection, const std::string& body);
    
    // Send file with range support
    MHD_Result sendFileRange(struct MHD_Connection* connection, 
                            const VideoFile* video,
                            const char* range_header);
    
    // Send initial event notification
    void sendInitialEventNotification(const std::string& callback_url, const std::string& sid, const std::string& service_type);
};

#endif // HTTP_SERVER_H

