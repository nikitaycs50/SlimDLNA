#ifndef UTILS_H
#define UTILS_H

#include <string>
#include <vector>

namespace utils {

// Global verbose logging level
extern int verboseLevel;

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

// Expand path with ~ to full home directory path
std::string expandPath(const std::string& path);

// Get local IP address for the primary network interface
std::string getLocalIP();

// Get MIME type for a file based on extension
std::string getMimeType(const std::string& filename);

// URL encode a string
std::string urlEncode(const std::string& str);

// URL decode a string
std::string urlDecode(const std::string& str);

// Generate a UUID string
std::string generateUUID();

// Escape XML special characters
std::string escapeXml(const std::string& str);

// Format file size in human-readable format
std::string formatFileSize(uint64_t size);

// Format duration in ISO 8601 format (e.g., "0:12:34.567")
std::string formatDuration(int64_t milliseconds);

// Get HTTP date format (RFC 1123)
std::string getHttpDate();

} // namespace utils

#endif // UTILS_H

