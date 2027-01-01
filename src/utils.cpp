#include "utils.h"
#include "version.h"
#include <deque>
#include <mutex>
#include <sstream>
#include <iomanip>
#include <cstdlib>
#include <ctime>
#include <unistd.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <sys/utsname.h>
#ifdef __APPLE__
#include <uuid/uuid.h>
#endif
#include <cstring>
#include <random>
#include <algorithm>
#include <cctype>
#include <utility>

namespace utils {

// Global verbose level (0=normal, 1=-v, 2=-vv, 3=-vvv)
std::atomic<int> verboseLevel{0};

namespace {

constexpr size_t MAX_LOG_LINES = 5000;
constexpr size_t MAX_LOG_LINE_LENGTH = 8192;

struct LogStorage {
    uint64_t count = 0; // Lines ever written
    std::mutex mutex;
    std::deque<std::string> lines;
    std::string unfinished; // Text after the last line break
    bool printing = true;
};

LogStorage& logStorage() {
    // Never destroyed, because threads may still log while the program exits
    static LogStorage& storage = *new LogStorage();
    return storage;
}

// Keep colors if wanted, but no other control sequences. The log contains text sent by
// devices, which could otherwise control the terminal
std::string removeControlCharacters(const std::string& text, bool keep_colors) {
    std::string result;
    result.reserve(text.size());
    for (size_t i = 0; i < text.size(); ++i) {
        unsigned char c = text[i];
        if (c == '\033' && i + 1 < text.size() && text[i + 1] == '[') {
            size_t end = text.find_first_not_of("0123456789;", i + 2);
            if (end != std::string::npos && text[end] == 'm') {
                if (keep_colors) result.append(text, i, end - i + 1);
                i = end;
                continue;
            }
        }
        if (c == '\t') result += "    ";
        else if (c == '\n') result += '\n';
        else if (c >= 0x20 && c != 0x7F) result += text[i];
        else if (c != '\r') result += '?';
    }
    return result;
}

} // namespace

bool supportsColor(FILE* stream) {
    const char* no_color = getenv("NO_COLOR");
    return isatty(fileno(stream)) && !(no_color && *no_color);
}

Log::~Log() {
    std::string text = removeControlCharacters(text_.str(), true);
    LogStorage& log = logStorage();
    std::lock_guard<std::mutex> lock(log.mutex);
    if (log.printing) {
        bool colors = supportsColor(&stream_ == &std::cerr ? stderr : stdout);
        stream_ << (colors ? text : removeControlCharacters(text, false)) << std::flush;
    }
    
    size_t start = 0;
    for (size_t end; (end = text.find('\n', start)) != std::string::npos; start = end + 1) {
        log.unfinished.append(text, start, end - start);
        if (log.unfinished.size() > MAX_LOG_LINE_LENGTH) log.unfinished.resize(MAX_LOG_LINE_LENGTH);
        log.lines.push_back(std::move(log.unfinished));
        log.unfinished.clear();
        ++log.count;
        if (log.lines.size() > MAX_LOG_LINES) log.lines.pop_front();
    }
    log.unfinished.append(text, start, std::string::npos);
}

void Log::setPrinting(bool printing) {
    std::lock_guard<std::mutex> lock(logStorage().mutex);
    logStorage().printing = printing;
}

std::vector<std::string> Log::lines() {
    std::lock_guard<std::mutex> lock(logStorage().mutex);
    return {logStorage().lines.begin(), logStorage().lines.end()};
}

void Log::clear() {
    std::lock_guard<std::mutex> lock(logStorage().mutex);
    logStorage().lines.clear();
}

Log::Part Log::linesFrom(uint64_t number, size_t max_lines) {
    LogStorage& log = logStorage();
    std::lock_guard<std::mutex> lock(log.mutex);
    Part part;
    part.next = log.count;
    part.first = log.count - log.lines.size();
    if (number > part.next) number = 0; // From before a restart
    size_t count = std::min<uint64_t>({part.next - std::max(number, part.first), max_lines});
    part.lines.assign(log.lines.end() - count, log.lines.end());
    return part;
}

std::string expandPath(const std::string& path) {
    // Only "~" and "~/..." refer to the current user's home directory
    if (path.empty() || path[0] != '~' || (path.size() > 1 && path[1] != '/')) {
        return path;
    }
    
    const char* home = getenv("HOME");
    if (!home) {
        return path;
    }
    
    return std::string(home) + path.substr(1);
}

std::string getLocalIP() {
    struct ifaddrs* ifaddr;
    std::string result = "127.0.0.1";
    
    if (getifaddrs(&ifaddr) == -1) {
        return result;
    }
    
    // Pick the interface TVs are most likely to be on. Taking simply the first
    // address breaks on machines with a VPN, Docker or a virtual machine bridge.
    int best_score = -1;
    for (struct ifaddrs* ifa = ifaddr; ifa != nullptr; ifa = ifa->ifa_next) {
        if (ifa->ifa_addr == nullptr || ifa->ifa_addr->sa_family != AF_INET) continue;
        if (!(ifa->ifa_flags & IFF_UP) || !(ifa->ifa_flags & IFF_RUNNING)) continue;
        if (ifa->ifa_flags & IFF_LOOPBACK) continue;
        
        struct sockaddr_in* addr = (struct sockaddr_in*)ifa->ifa_addr;
        uint32_t host = ntohl(addr->sin_addr.s_addr);
        if ((host >> 16) == 0xA9FE) continue; // 169.254.x.x link-local
        
        int score = 0;
        if (!(ifa->ifa_flags & IFF_POINTOPOINT)) score += 4; // not a VPN tunnel
        if (ifa->ifa_flags & IFF_MULTICAST) score += 2;      // SSDP needs multicast
        if (ifa->ifa_name[0] == 'e' || ifa->ifa_name[0] == 'w') score += 1; // en0, eth0, wlan0
        
        if (score > best_score) {
            char ip[INET_ADDRSTRLEN];
            inet_ntop(AF_INET, &addr->sin_addr, ip, INET_ADDRSTRLEN);
            result = ip;
            best_score = score;
        }
    }
    
    freeifaddrs(ifaddr);
    return result;
}

std::string getLocalIPFor(const struct sockaddr_in& peer, const std::string& fallback) {
    // Connecting a UDP socket sends nothing, it only makes the kernel choose a route
    int sock = socket(AF_INET, SOCK_DGRAM, 0);
    if (sock < 0) return fallback;
    
    std::string result = fallback;
    struct sockaddr_in local;
    socklen_t len = sizeof(local);
    if (connect(sock, (const struct sockaddr*)&peer, sizeof(peer)) == 0 &&
        getsockname(sock, (struct sockaddr*)&local, &len) == 0) {
        char ip[INET_ADDRSTRLEN];
        inet_ntop(AF_INET, &local.sin_addr, ip, INET_ADDRSTRLEN);
        result = ip;
    }
    close(sock);
    return result;
}

std::string getMimeType(const std::string& filename) {
    // Extract file extension
    size_t dot_pos = filename.find_last_of('.');
    if (dot_pos == std::string::npos) {
        return "application/octet-stream";
    }
    
    std::string ext = filename.substr(dot_pos + 1);
    ext = toLower(ext);
    
    // Common video MIME types
    if (ext == "mp4" || ext == "m4v") return "video/mp4";
    if (ext == "mkv") return "video/x-matroska";
    if (ext == "avi") return "video/x-msvideo";
    if (ext == "mov") return "video/quicktime";
    if (ext == "wmv") return "video/x-ms-wmv";
    if (ext == "flv") return "video/x-flv";
    if (ext == "webm") return "video/webm";
    if (ext == "mpg" || ext == "mpeg") return "video/mpeg";
    
    return "video/octet-stream";
}

std::string generateUUID() {
    std::random_device rd;
    std::mt19937 gen(rd());
    std::uniform_int_distribution<> dis(0, 15);
    
    const char* hex = "0123456789abcdef";
    std::string uuid = "xxxxxxxx-xxxx-4xxx-yxxx-xxxxxxxxxxxx";
    
    for (char& c : uuid) {
        if (c == 'x') {
            c = hex[dis(gen)];
        } else if (c == 'y') {
            c = hex[(dis(gen) & 0x3) | 0x8];
        }
    }
    
    return uuid;
}

uint64_t hash(const std::string& str, uint64_t start) {
    uint64_t value = start;
    for (unsigned char c : str) {
        value ^= c;
        value *= 1099511628211ULL;
    }
    return value;
}

std::string generateStableUUID(const std::string& name) {
    std::string seed = "SlimDLNA|" + name + "|";
#ifdef __APPLE__
    uuid_t host_id;
    struct timespec wait = {1, 0};
    if (gethostuuid(host_id, &wait) == 0) {
        seed.append(reinterpret_cast<const char*>(host_id), sizeof(host_id));
    }
#else
    char host[256] = {0};
    gethostname(host, sizeof(host) - 1);
    seed += host;
#endif
    
    // Two hashes with different start values give 128 bits
    const char* hex = "0123456789abcdef";
    std::string digits;
    for (uint64_t start : {14695981039346656037ULL, 1099511628211ULL * 31}) {
        uint64_t value = hash(seed, start);
        for (int shift = 60; shift >= 0; shift -= 4) {
            digits += hex[(value >> shift) & 0xF];
        }
    }
    digits[12] = '5';                                        // version
    digits[16] = hex[((digits[16] % 4) & 0x3) | 0x8];        // variant
    
    return digits.substr(0, 8) + "-" + digits.substr(8, 4) + "-" + digits.substr(12, 4) + "-" +
           digits.substr(16, 4) + "-" + digits.substr(20, 12);
}

// Length of the valid UTF-8 sequence at str[i], or 0 if it is not valid
static size_t utf8SequenceLength(const std::string& str, size_t i) {
    unsigned char c = str[i];
    size_t len = c < 0x80 ? 1 : (c >= 0xC2 && c <= 0xDF) ? 2 : (c & 0xF0) == 0xE0 ? 3 : (c >= 0xF0 && c <= 0xF4) ? 4 : 0;
    if (len == 0 || i + len > str.size()) return 0;
    for (size_t k = 1; k < len; ++k) {
        if (((unsigned char)str[i + k] & 0xC0) != 0x80) return 0;
    }
    return len;
}

std::string escapeXml(const std::string& str) {
    std::string result;
    result.reserve(str.size() + str.size() / 8);
    
    for (size_t i = 0; i < str.size();) {
        size_t len = utf8SequenceLength(str, i);
        if (len == 0) {
            // One invalid byte would make a TV reject the whole listing
            result += '?';
            ++i;
            continue;
        }
        if (len > 1) {
            result.append(str, i, len);
            i += len;
            continue;
        }
        char c = str[i++];
        switch (c) {
            case '&':  result += "&amp;"; break;
            case '<':  result += "&lt;"; break;
            case '>':  result += "&gt;"; break;
            case '"':  result += "&quot;"; break;
            case '\'': result += "&apos;"; break;
            case '\t': case '\n': case '\r': result += c; break;
            default:
                // Other control characters are not allowed in XML 1.0
                result += ((unsigned char)c < 0x20 || c == 0x7F) ? '?' : c;
                break;
        }
    }
    
    return result;
}

std::string unescapeXml(const std::string& str) {
    static const std::pair<const char*, char> entities[] = {
        {"&lt;", '<'}, {"&gt;", '>'}, {"&quot;", '"'}, {"&apos;", '\''}, {"&amp;", '&'}};
    
    std::string result;
    for (size_t i = 0; i < str.size();) {
        bool matched = false;
        if (str[i] == '&') {
            for (const auto& entity : entities) {
                size_t len = strlen(entity.first);
                if (str.compare(i, len, entity.first) == 0) {
                    result += entity.second;
                    i += len;
                    matched = true;
                    break;
                }
            }
        }
        if (!matched) result += str[i++];
    }
    return result;
}

std::string toLower(std::string str) {
    std::transform(str.begin(), str.end(), str.begin(), [](unsigned char c) { return std::tolower(c); });
    return str;
}

bool naturalLess(const std::string& a, const std::string& b) {
    auto isDigit = [](char c) { return c >= '0' && c <= '9'; };
    size_t i = 0, j = 0;
    while (i < a.size() && j < b.size()) {
        if (isDigit(a[i]) && isDigit(b[j])) {
            // Compare whole numbers: without leading zeros, the longer one is larger
            while (i < a.size() && a[i] == '0') ++i;
            while (j < b.size() && b[j] == '0') ++j;
            size_t end_a = i, end_b = j;
            while (end_a < a.size() && isDigit(a[end_a])) ++end_a;
            while (end_b < b.size() && isDigit(b[end_b])) ++end_b;
            if (end_a - i != end_b - j) return end_a - i < end_b - j;
            int order = a.compare(i, end_a - i, b, j, end_b - j);
            if (order != 0) return order < 0;
            i = end_a;
            j = end_b;
        } else {
            int x = std::tolower((unsigned char)a[i++]), y = std::tolower((unsigned char)b[j++]);
            if (x != y) return x < y;
        }
    }
    if (i < a.size() || j < b.size()) return j < b.size();
    return a < b; // Equal except for case or leading zeros, but the order must be stable
}

std::string trim(const std::string& str) {
    size_t first = str.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) return "";
    return str.substr(first, str.find_last_not_of(" \t\r\n") - first + 1);
}

bool parseUInt(const std::string& str, uint64_t& value) {
    if (str.empty()) return false;
    uint64_t result = 0;
    for (char c : str) {
        if (c < '0' || c > '9') return false;
        uint64_t digit = c - '0';
        if (result > (UINT64_MAX - digit) / 10) return false;
        result = result * 10 + digit;
    }
    value = result;
    return true;
}

std::string formatFileSize(uint64_t size) {
    const char* units[] = {"B", "KB", "MB", "GB", "TB"};
    int unit = 0;
    double dsize = static_cast<double>(size);
    
    while (dsize >= 1024.0 && unit < 4) {
        dsize /= 1024.0;
        unit++;
    }
    
    std::ostringstream oss;
    oss << std::fixed << std::setprecision(2) << dsize << " " << units[unit];
    return oss.str();
}

std::string formatDuration(int64_t milliseconds) {
    int64_t total_seconds = milliseconds / 1000;
    int hours = total_seconds / 3600;
    int minutes = (total_seconds % 3600) / 60;
    int seconds = total_seconds % 60;
    int ms = milliseconds % 1000;
    
    std::ostringstream oss;
    oss << hours << ":" 
        << std::setfill('0') << std::setw(2) << minutes << ":" 
        << std::setfill('0') << std::setw(2) << seconds << "."
        << std::setfill('0') << std::setw(3) << ms;
    
    return oss.str();
}

std::string formatTime(int64_t seconds) {
    char buffer[32];
    snprintf(buffer, sizeof(buffer), "%lld:%02d:%02d", (long long)(seconds / 3600), (int)(seconds / 60 % 60),
             (int)(seconds % 60));
    return buffer;
}

std::string getHttpDate() {
    time_t now = time(nullptr);
    struct tm gmt;
    gmtime_r(&now, &gmt);
    char buffer[128];
    strftime(buffer, sizeof(buffer), "%a, %d %b %Y %H:%M:%S GMT", &gmt);
    return std::string(buffer);
}

const std::string& getServerString() {
    static const std::string server = [] {
        struct utsname info;
        std::string os = uname(&info) == 0 ? std::string(info.sysname) + "/" + info.release : "Unix/1.0";
        return os + " UPnP/1.0 DLNADOC/1.50 SlimDLNA/" APP_VERSION;
    }();
    return server;
}

} // namespace utils
