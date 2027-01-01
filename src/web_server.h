#ifndef WEB_SERVER_H
#define WEB_SERVER_H

#include "control.h"
#include <ctime>
#include <mutex>
#include <set>
#include <string>
#include <microhttpd.h>

// Control panel in the browser. Uses its own port, so that it can be switched
// off or blocked in a firewall without affecting TVs.
//
// Everybody in the network can look at it. Changes need the PIN, except on the
// computer that the server runs on.
class WebServer {
public:
    WebServer(int port, const Control& control);
    ~WebServer();
    
    // False if the port is in use
    bool start();
    void stop();
    
    // A random PIN with six digits
    static std::string createPin();
    
private:
    int port_;
    const Control& control_;
    struct MHD_Daemon* daemon_ = nullptr;
    
    std::mutex mutex_;
    std::set<std::string> sessions_; // Cookies of devices that have entered the PIN
    int wrong_pins_ = 0;
    time_t locked_until_ = 0;
    
    static MHD_Result onRequest(void* cls, struct MHD_Connection* connection, const char* url, const char* method,
                                const char* version, const char* upload_data, size_t* upload_data_size, void** con_cls);
    static void onCompleted(void* cls, struct MHD_Connection* connection, void** con_cls,
                            enum MHD_RequestTerminationCode reason);
    
    MHD_Result get(struct MHD_Connection* connection, const std::string& url);
    MHD_Result post(struct MHD_Connection* connection, const std::string& url, const std::string& body);
    MHD_Result login(struct MHD_Connection* connection, const std::string& pin);
    
    bool mayChange(struct MHD_Connection* connection);
    std::string statusJson(bool may_change) const;
    std::string videosJson() const;
    std::string logJson(uint64_t from) const;
};

#endif // WEB_SERVER_H
