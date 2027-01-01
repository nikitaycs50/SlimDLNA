#ifndef HTTP_SERVER_H
#define HTTP_SERVER_H

#include "content_directory.h"
#include "delivery.h"
#include "media.h"
#include "server_state.h"
#include "soap.h"
#include "thumbnails.h"
#include <atomic>
#include <ctime>
#include <map>
#include <mutex>
#include <string>
#include <microhttpd.h>

class HTTPServer {
public:
    // thumbnails may be nullptr
    HTTPServer(int port, ServerState& state, Thumbnails* thumbnails, const std::string& server_name);
    ~HTTPServer();
    
    // Start the HTTP server
    bool start();
    
    // Stop the HTTP server
    void stop();
    
    // Tell subscribed devices that the list of videos has changed
    void notifyUpdate();
    
    // Get device UUID
    const std::string& getUUID() const;
    
private:
    int port_;
    ServerState& state_;
    Thumbnails* thumbnails_;
    ContentDirectory content_dir_;
    struct MHD_Daemon* daemon_;
    std::atomic<bool> stopping_;
    std::string uuid_;
    std::string server_name_;
    
    // Active event subscriptions by SID
    struct Subscription {
        std::string service;
        std::string ip;
        int port;
        std::string path;
        uint32_t sequence;
        time_t expires;
    };
    std::map<std::string, Subscription> subscriptions_;
    std::mutex subscriptions_mutex_;
    
    // Callbacks for libmicrohttpd
    static MHD_Result onRequest(void* cls, struct MHD_Connection* connection, const char* url, const char* method,
                                const char* version, const char* upload_data, size_t* upload_data_size, void** con_cls);
    static void onCompleted(void* cls, struct MHD_Connection* connection, void** con_cls,
                            enum MHD_RequestTerminationCode reason);
    
    // Handle a completely received request
    MHD_Result route(struct MHD_Connection* connection, const std::string& method, const std::string& url,
                     const std::string& body);
    
    MHD_Result handleVideo(struct MHD_Connection* connection, const std::string& name, bool head_only);
    MHD_Result handleThumbnail(struct MHD_Connection* connection, const std::string& name);
    MHD_Result sendFile(struct MHD_Connection* connection, const VideoFile& video, const Delivery& delivery);
    MHD_Result sendTranscoded(struct MHD_Connection* connection, const VideoFile& video, const Delivery& delivery,
                              bool head_only);
    MHD_Result handleSubscribe(struct MHD_Connection* connection, const std::string& service);
    MHD_Result handleUnsubscribe(struct MHD_Connection* connection);
    soap::Reply handleConnectionManager(const std::string& action) const;
    
    // Body of an event with the current values of a service
    std::string eventBody(const std::string& service) const;
    
    // Address the requesting device used to reach us, e.g. "http://192.168.1.2:8200"
    std::string baseUrl(struct MHD_Connection* connection) const;
};

#endif // HTTP_SERVER_H
