#ifndef TUI_H
#define TUI_H

#include "server_state.h"
#include "thumbnails.h"
#include <atomic>
#include <functional>
#include <map>
#include <string>
#include <vector>

// Control panel in the terminal: status, videos, log and keyboard commands
class Tui {
public:
    struct Info {
        std::string name;
        std::string address;                 // "http://192.168.1.2:8200"
        std::string path;                    // Scanned folder
        bool can_convert;                    // Is ffmpeg installed?
        std::function<void()> rescan;        // Starts a rescan in the background
        std::function<bool()> is_scanning;
        std::function<void()> on_change;     // Settings that affect the TV have changed
    };
    
    // thumbnails may be nullptr
    Tui(ServerState& state, Thumbnails* thumbnails, const Info& info);
    
    // Is this program running in an interactive terminal?
    static bool isPossible();
    
    // Show the control panel until the user quits or running becomes false
    void run(std::atomic<bool>& running);
    
private:
    enum class View { Status, Videos, Log, Help };
    
    ServerState& state_;
    Thumbnails* thumbnails_;
    Info info_;
    time_t started_;
    View view_ = View::Status;
    size_t videos_scroll_ = 0;
    size_t log_scroll_ = 0;      // Lines from the end, 0 follows the log
    size_t log_length_ = 0;      // To keep the position while new lines arrive
    bool log_wrap_ = false;
    int page_ = 10;              // Lines of the current view
    bool confirm_quit_ = false;
    std::string message_;        // Short feedback in the last line
    double message_until_ = 0;
    
    // For the transfer rate of each stream
    struct Rate {
        double time = 0;
        uint64_t sent = 0;
        double bytes_per_second = 0;
    };
    std::map<uint64_t, Rate> rates_;
    
    void handleKeys(const std::string& input, std::atomic<bool>& running);
    void handleKey(const std::string& key, std::atomic<bool>& running);
    void scroll(long lines);
    void showMessage(const std::string& text);
    
    std::string draw(int width, int height);
    std::vector<std::string> drawStatus(int width, int height);
    std::vector<std::string> drawVideos(int width, int height);
    std::vector<std::string> drawLog(int width, int height);
    std::vector<std::string> drawHelp() const;
};

#endif // TUI_H
