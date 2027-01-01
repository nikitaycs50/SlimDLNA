#ifndef UTILS_H
#define UTILS_H

#include <atomic>
#include <cstdint>
#include <cstdio>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>
#include <netinet/in.h>

namespace utils {

// Global verbose logging level, can be changed at any time
extern std::atomic<int> verboseLevel;

// ANSI Color codes for terminal output
namespace colors {
    constexpr const char* RESET = "\033[0m";
    constexpr const char* BOLD = "\033[1m";
    constexpr const char* GREY = "\033[90m";
    constexpr const char* WHITE = "\033[97m";
    constexpr const char* RED = "\033[91m";
    constexpr const char* GREEN = "\033[92m";
    constexpr const char* YELLOW = "\033[93m";
    constexpr const char* BLUE = "\033[94m";
    constexpr const char* MAGENTA = "\033[95m";
    constexpr const char* CYAN = "\033[96m";
}

// Should colors be used on this stream? Not in files and pipes, and not when the
// user has set NO_COLOR (https://no-color.org)
bool supportsColor(FILE* stream);

// Prints one complete message at a time. Requests are handled in parallel, and
// writing to std::cout directly would mix their lines:
//   utils::Log() << "text" << std::endl;
class Log {
public:
    explicit Log(std::ostream& stream = std::cout) : stream_(stream) {}
    ~Log();
    Log(const Log&) = delete;
    Log& operator=(const Log&) = delete;
    
    template <typename T>
    Log& operator<<(const T& value) {
        text_ << value;
        return *this;
    }
    Log& operator<<(std::ostream& (*manipulator)(std::ostream&)) { // std::endl
        text_ << manipulator;
        return *this;
    }
    
    // The terminal interface shows the log itself. While it is active, messages
    // are only kept in memory and not printed
    static void setPrinting(bool printing);
    
    // The most recent lines, oldest first
    static std::vector<std::string> lines();
    static void clear();
    
    // For readers that fetch the log piece by piece. Every line has a number that
    // never changes, also when older lines are deleted
    struct Part {
        uint64_t first = 0;             // Number of the oldest line that still exists
        uint64_t next = 0;              // Number that the next new line will get
        std::vector<std::string> lines; // The last ones before "next"
    };
    static Part linesFrom(uint64_t number, size_t max_lines);
    
private:
    std::ostream& stream_;
    std::ostringstream text_;
};

// Expand path with ~ to full home directory path
std::string expandPath(const std::string& path);

// Get local IP address for the primary network interface
std::string getLocalIP();

// Get the local IP address that a given device on the network can reach us on
std::string getLocalIPFor(const struct sockaddr_in& peer, const std::string& fallback);

// Get MIME type for a file based on extension
std::string getMimeType(const std::string& filename);

// Generate a random UUID string
std::string generateUUID();

// Generate a UUID that stays the same for this computer and the given text.
// TVs remember servers by UUID, so it must not change between restarts.
std::string generateStableUUID(const std::string& name);

// FNV-1a hash. For identifiers, not for security
uint64_t hash(const std::string& str, uint64_t start = 14695981039346656037ULL);

// Escape XML special characters and replace anything XML 1.0 does not allow
std::string escapeXml(const std::string& str);

// Decode the five predefined XML entities
std::string unescapeXml(const std::string& str);

// ASCII lowercase
std::string toLower(std::string str);

// Compare names like the Finder: ignores case, and "Part 2" comes before "Part 10"
bool naturalLess(const std::string& a, const std::string& b);

// Remove leading and trailing whitespace
std::string trim(const std::string& str);

// Parse an unsigned number. Returns false (never throws) on bad input or overflow
bool parseUInt(const std::string& str, uint64_t& value);

// Format file size in human-readable format
std::string formatFileSize(uint64_t size);

// Format duration in ISO 8601 format (e.g., "0:12:34.567")
std::string formatDuration(int64_t milliseconds);

// Format a time span as "0:12:34"
std::string formatTime(int64_t seconds);

// Get HTTP date format (RFC 1123)
std::string getHttpDate();

// Value of the HTTP and SSDP "Server" header
const std::string& getServerString();

} // namespace utils

#endif // UTILS_H

