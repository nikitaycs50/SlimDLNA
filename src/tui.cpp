#include "tui.h"
#include "utils.h"
#include "version.h"
#include <algorithm>
#include <chrono>
#include <clocale>
#include <cwchar>
#include <iomanip>
#include <sstream>
#include <poll.h>
#include <sys/ioctl.h>
#include <termios.h>
#include <unistd.h>

namespace {

const char* const RESET = "\033[0m";
const char* const BOLD = "\033[1m";
const char* const DIM = "\033[90m";
const char* const ACCENT = "\033[96m";
const char* const GOOD = "\033[92m";
const char* const WARN = "\033[93m";
const char* const BAR = "\033[97;44m";     // White on blue
const char* const SELECTED = "\033[30;106m"; // Black on cyan

double now() {
    return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

// Read the character or color sequence at text[i]. Returns its length in bytes
// and sets the number of columns it takes on the screen
size_t nextCharacter(const std::string& text, size_t i, int& columns) {
    columns = 0;
    if (text[i] == '\033') {
        size_t end = text.find('m', i);
        return end == std::string::npos ? text.size() - i : end - i + 1;
    }
    wchar_t character;
    mbstate_t state = {};
    size_t length = mbrtowc(&character, text.data() + i, text.size() - i, &state);
    if (length == 0 || length > text.size() - i) { // Not valid in this locale
        columns = 1;
        return 1;
    }
    columns = std::max(0, wcwidth(character));
    return length;
}

int displayWidth(const std::string& text) {
    int total = 0, columns;
    for (size_t i = 0; i < text.size(); i += nextCharacter(text, i, columns), total += columns) {}
    return total;
}

// Cut or fill a text to exactly the given number of columns. Colors are kept
std::string fit(const std::string& text, int width) {
    if (width <= 0) return "";
    int columns;
    if (displayWidth(text) <= width) return text + std::string(width - displayWidth(text), ' ');
    std::string result;
    int used = 0;
    for (size_t i = 0; i < text.size();) {
        size_t length = nextCharacter(text, i, columns);
        if (used + columns > width - 1) break;
        result.append(text, i, length);
        used += columns;
        i += length;
    }
    return result + "…" + std::string(width - 1 - used, ' ');
}

std::string right(const std::string& text, int width) {
    int used = displayWidth(text);
    return used >= width ? fit(text, width) : std::string(width - used, ' ') + text;
}

// Split a long line into pieces that fit on the screen
std::vector<std::string> wrap(const std::string& text, int width) {
    std::vector<std::string> result(1);
    std::string color;
    int used = 0, columns;
    for (size_t i = 0; i < text.size();) {
        size_t length = nextCharacter(text, i, columns);
        std::string part = text.substr(i, length);
        if (used + columns > width) {
            result.push_back(color);
            used = 0;
        }
        if (part[0] == '\033') color = part;
        result.back() += part;
        used += columns;
        i += length;
    }
    return result;
}

std::string agoText(time_t when) {
    long seconds = std::max(0L, static_cast<long>(time(nullptr) - when));
    if (seconds < 5) return "now";
    if (seconds < 60) return std::to_string(seconds) + " s ago";
    if (seconds < 3600) return std::to_string(seconds / 60) + " min ago";
    return std::to_string(seconds / 3600) + " h ago";
}

const char* transcodeText(TranscodeMode mode) {
    return mode == TranscodeMode::Auto ? "automatic" : mode == TranscodeMode::Always ? "always" : "never";
}

// Text from files and devices must not contain anything that controls the terminal
std::string clean(const std::string& text) {
    std::string result;
    for (char c : text) result += (unsigned char)c < 0x20 || c == 0x7F ? '?' : c;
    return result;
}

// Switches the terminal to direct key input and an empty second screen, and
// restores everything at the end
class TerminalMode {
public:
    TerminalMode() {
        tcgetattr(STDIN_FILENO, &original_);
        struct termios raw = original_;
        raw.c_lflag &= ~(ICANON | ECHO);
        raw.c_cc[VMIN] = 0;
        raw.c_cc[VTIME] = 0;
        raw.c_cc[VSUSP] = _POSIX_VDISABLE; // Ctrl+Z would stop the server, too
        tcsetattr(STDIN_FILENO, TCSAFLUSH, &raw);
        print("\033[?1049h\033[?25l");
    }
    ~TerminalMode() {
        print("\033[?25h\033[?1049l");
        tcsetattr(STDIN_FILENO, TCSAFLUSH, &original_);
    }
    static void print(const std::string& text) {
        for (size_t done = 0; done < text.size();) {
            ssize_t count = write(STDOUT_FILENO, text.data() + done, text.size() - done);
            if (count <= 0 && errno != EINTR) return;
            if (count > 0) done += count;
        }
    }
    
private:
    struct termios original_;
};

} // namespace

Tui::Tui(const Control& control) : control_(control), name_(clean(control.name)) {}

bool Tui::isPossible() {
    const char* terminal = getenv("TERM");
    return isatty(STDIN_FILENO) && isatty(STDOUT_FILENO) && terminal && std::string(terminal) != "dumb" &&
           tcgetpgrp(STDIN_FILENO) == getpgrp(); // Not started in the background
}

void Tui::run(std::atomic<bool>& running) {
    // Needed to know the width of characters
    if (!setlocale(LC_CTYPE, "") || MB_CUR_MAX == 1) {
        if (!setlocale(LC_CTYPE, "en_US.UTF-8")) setlocale(LC_CTYPE, "C.UTF-8");
    }
    
    utils::Log::setPrinting(false);
    {
        TerminalMode terminal;
        while (running) {
            struct winsize size = {};
            ioctl(STDOUT_FILENO, TIOCGWINSZ, &size);
            TerminalMode::print(draw(size.ws_col > 0 ? size.ws_col : 80, size.ws_row > 0 ? size.ws_row : 24));
            
            struct pollfd input = {STDIN_FILENO, POLLIN, 0};
            if (poll(&input, 1, 250) > 0) {
                char buffer[256];
                ssize_t count = read(STDIN_FILENO, buffer, sizeof(buffer));
                if (count <= 0) break; // The terminal was closed
                handleKeys(std::string(buffer, count), running);
            }
        }
    }
    utils::Log::setPrinting(true);
}

void Tui::handleKeys(const std::string& input, std::atomic<bool>& running) {
    for (size_t i = 0; i < input.size();) {
        size_t length = 1;
        if (input[i] == '\033' && i + 1 < input.size() && (input[i + 1] == '[' || input[i + 1] == 'O')) {
            // Special keys: ESC [ parameters letter
            length = 2;
            while (i + length < input.size() && !(input[i + length] >= '@' && input[i + length] <= '~')) ++length;
            length = std::min(length + 1, input.size() - i);
        }
        std::string key = input.substr(i, length);
        if (key.size() > 2 && key[1] == 'O') key[1] = '[';
        handleKey(key, running);
        i += length;
    }
}

void Tui::showMessage(const std::string& text) {
    message_ = text;
    message_until_ = now() + 4;
}

void Tui::scroll(long lines) {
    // draw() limits the positions to what exists
    size_t& position = view_ == View::Log ? log_scroll_ : videos_scroll_;
    if (view_ == View::Log) lines = -lines; // Counted from the end
    position = static_cast<size_t>(std::max(0L, static_cast<long>(position) + lines));
}

void Tui::handleKey(const std::string& key, std::atomic<bool>& running) {
    bool confirmed = confirm_quit_;
    confirm_quit_ = false;
    DeliveryOptions options;
    
    if (key == "1") view_ = View::Status;
    else if (key == "2") view_ = View::Videos;
    else if (key == "3") view_ = View::Log;
    else if (key == "?" || key == "h") view_ = view_ == View::Help ? View::Status : View::Help;
    else if (key == "\t" || key == "\033[C") view_ = static_cast<View>((static_cast<int>(view_) + 1) % 4);
    else if (key == "\033[Z" || key == "\033[D") view_ = static_cast<View>((static_cast<int>(view_) + 3) % 4);
    else if (key == "\033[A" || key == "k") scroll(-1);
    else if (key == "\033[B" || key == "j") scroll(1);
    else if (key == "\033[5~") scroll(-page_);
    else if (key == "\033[6~" || key == " ") scroll(page_);
    else if (key == "\033[H" || key == "g") scroll(-1000000);
    else if (key == "\033[F" || key == "G") scroll(1000000);
    else if (key == "v" || key == "V") {
        utils::verboseLevel = (utils::verboseLevel + (key == "v" ? 1 : 3)) % 4;
        static const char* const names[] = {"important messages only", "requests", "details", "everything, including full messages"};
        showMessage(std::string("Log level: ") + names[utils::verboseLevel]);
    } else if (key == "t") {
        if (!control_.can_convert) {
            showMessage("Converting needs ffmpeg: brew install ffmpeg");
            return;
        }
        control_.changeOptions([&options](DeliveryOptions& current) {
            current.transcode = current.transcode == TranscodeMode::Auto ? TranscodeMode::Always :
                                current.transcode == TranscodeMode::Always ? TranscodeMode::Never : TranscodeMode::Auto;
            options = current;
        });
        showMessage(std::string("Converting: ") + transcodeText(options.transcode) + ". Open the list on the TV again");
    } else if (key == "s") {
        control_.changeOptions([&options](DeliveryOptions& current) {
            current.simple_mode = !current.simple_mode;
            options = current;
        });
        showMessage(std::string("Simple mode ") + (options.simple_mode ? "on" : "off") + ". Open the list on the TV again");
    } else if (key == "f") {
        control_.changeOptions([&options](DeliveryOptions& current) {
            current.folders = !current.folders;
            options = current;
        });
        showMessage(std::string(options.folders ? "Showing your folders" : "Showing one list, newest first") +
                    ". Open the list on the TV again");
    } else if (key == "r") {
        if (control_.is_scanning()) {
            showMessage("Already scanning");
        } else {
            control_.rescan();
            showMessage("Looking for new videos...");
        }
    } else if (key == "w" && view_ == View::Log) {
        log_wrap_ = !log_wrap_;
        log_scroll_ = 0;
    } else if (key == "c" && view_ == View::Log) {
        utils::Log::clear();
        log_scroll_ = log_length_ = 0;
    } else if (key == "q" || key == "Q") {
        size_t watching = control_.state.streams().size();
        if (watching > 0 && !confirmed) {
            confirm_quit_ = true;
            showMessage(std::to_string(watching) + (watching == 1 ? " video is" : " videos are") +
                        " playing. Press q again to stop the server");
        } else {
            running = false;
        }
    }
}

std::string Tui::draw(int width, int height) {
    std::ostringstream out;
    // Update the screen in one step where the terminal supports it, else without flicker by overwriting
    out << "\033[?2026h\033[H";
    
    if (width < 40 || height < 10) {
        out << fit("The window is too small", width) << "\033[J\033[?2026l";
        return out.str();
    }
    
    std::string title = " ▶ SlimDLNA " APP_VERSION "  " + name_;
    std::string address = control_.address + "  up " + utils::formatTime(time(nullptr) - control_.started) + " ";
    if (displayWidth(title) + displayWidth(address) + 1 > width) address = control_.address + " ";
    if (displayWidth(title) + displayWidth(address) + 1 > width) title = " ▶ SlimDLNA";
    if (displayWidth(title) + displayWidth(address) + 1 > width) address = "";
    int left = width - displayWidth(address);
    out << BAR << BOLD << fit(title, left) << RESET << BAR << fit(address, width - left) << RESET << "\r\n";
    
    std::string tabs = " ";
    const char* const names[] = {" 1 Status ", " 2 Videos ", " 3 Log ", " ? Help "};
    for (int i = 0; i < 4; ++i) {
        tabs += std::string(static_cast<int>(view_) == i ? SELECTED : DIM) + names[i] + RESET + " ";
    }
    out << fit(tabs, width) << "\r\n" << std::string(width, ' ') << "\r\n";
    
    page_ = height - 5;
    std::vector<std::string> lines = view_ == View::Status ? drawStatus(width, page_) :
                                     view_ == View::Videos ? drawVideos(width, page_) :
                                     view_ == View::Log ? drawLog(width, page_) : drawHelp();
    lines.resize(page_);
    for (const auto& line : lines) out << fit(line, width) << RESET << "\r\n";
    
    out << DIM;
    for (int i = 0; i < width; ++i) out << "─";
    out << RESET << "\r\n";
    std::string footer;
    if (now() < message_until_) {
        footer = std::string(" ") + WARN + message_;
    } else {
        DeliveryOptions options = control_.state.options();
        auto item = [&footer](const char* key, const std::string& text) {
            footer += std::string(" ") + ACCENT + BOLD + key + RESET + " " + text + " ";
        };
        int level = utils::verboseLevel;
        item("v", "log " + (level == 0 ? std::string("quiet") : "-" + std::string(level, 'v')));
        item("t", std::string("convert ") + transcodeText(options.transcode));
        item("f", options.folders ? "folders" : "one list");
        item("s", options.simple_mode ? "simple on" : "simple off");
        item("r", control_.is_scanning() ? "scanning..." : "rescan");
        item("q", "quit");
    }
    out << fit(footer, width) << RESET << "\033[J\033[?2026l";
    return out.str();
}

std::vector<std::string> Tui::drawStatus(int width, int height) {
    std::vector<std::string> lines;
    auto library = control_.state.library();
    DeliveryOptions options = control_.state.options();
    auto row = [&lines](const char* label, const std::string& text) {
        lines.push_back(std::string("  ") + DIM + fit(label, 13) + RESET + text);
    };
    
    row("Server", std::string(GOOD) + "● running" + RESET + (control_.is_scanning() ? std::string(WARN) + "  scanning for videos..." : ""));
    row("Folder", clean(control_.path));
    row("Videos", std::to_string(library->size()) +
        (library->folderCount() > 0 ? " in " + std::to_string(library->folderCount() + 1) + " folders" : ""));
    if (control_.thumbnails) {
        auto progress = control_.thumbnails->progress();
        bool done = progress.ready + progress.failed >= progress.total;
        row("Previews", done ? std::to_string(progress.ready) + " ready" +
                                   (progress.failed > 0 ? ", " + std::to_string(progress.failed) + " not possible" : "")
                             : std::string(WARN) + "creating " + std::to_string(progress.ready + progress.failed) + " of " +
                                   std::to_string(progress.total));
    } else {
        row("Previews", "off");
    }
    row("Web", control_.web_address.empty() ? "off" :
        control_.web_address + DIM + "   PIN for other devices: " + RESET + control_.pin);
    row("Converting", options.transcode == TranscodeMode::Auto ? "automatic, only what older TVs cannot play" :
                      options.transcode == TranscodeMode::Always ? "every video" : "never");
    lines.push_back("");
    
    lines.push_back(std::string("  ") + BOLD + ACCENT + "Now playing");
    auto streams = control_.state.streams();
    std::map<uint64_t, Rate> rates;
    double current = now();
    for (const auto& stream : streams) {
        uint64_t sent = stream->sent;
        Rate rate = rates_.count(stream->id) ? rates_[stream->id] : Rate{current, sent, 0};
        if (current - rate.time >= 1) {
            rate = {current, sent, (sent - rate.sent) / (current - rate.time)};
        }
        rates[stream->id] = rate;
        
        std::string position = stream->file_size > 0
            ? std::to_string((stream->offset + sent) * 100 / stream->file_size) + "%"
            : stream->start_seconds > 0 ? "from " + utils::formatTime(static_cast<int64_t>(stream->start_seconds)) : "";
        std::ostringstream speed;
        speed << std::fixed << std::setprecision(1) << rate.bytes_per_second * 8 / 1e6 << " Mbit/s";
        std::string details = right(stream->mode, 11) + right(position, 13) + right(utils::formatFileSize(sent), 11) +
                              right(speed.str(), 14) + "  ";
        lines.push_back(std::string("  ") + GOOD + "▶ " + RESET + fit(clean(stream->title), width - 21 - displayWidth(details)) +
                        " " + DIM + fit(stream->client, 15) + RESET + details);
    }
    rates_ = rates;
    if (streams.empty()) lines.push_back(std::string("    ") + DIM + "Nothing. Choose \"" + name_ + "\" on your TV");
    lines.push_back("");
    
    lines.push_back(std::string("  ") + BOLD + ACCENT + "Devices");
    auto devices = control_.state.devices();
    for (size_t i = 0; i < devices.size() && i < 5; ++i) {
        lines.push_back("    " + fit(devices[i].ip, 17) + fit(clean(devices[i].name), width - 35) + " " + DIM +
                        right(agoText(devices[i].last_seen), 11));
    }
    if (devices.empty()) lines.push_back(std::string("    ") + DIM + "None yet");
    lines.push_back("");
    
    // Use the remaining space for the latest messages
    int space = height - static_cast<int>(lines.size()) - 1;
    if (space >= 2) {
        lines.push_back(std::string("  ") + BOLD + ACCENT + "Latest messages");
        auto log = utils::Log::lines();
        log.erase(std::remove_if(log.begin(), log.end(), [](const std::string& s) { return displayWidth(s) == 0; }), log.end());
        for (size_t i = log.size() > (size_t)space ? log.size() - space : 0; i < log.size(); ++i) lines.push_back("  " + log[i]);
    }
    return lines;
}

std::vector<std::string> Tui::drawVideos(int width, int height) {
    std::vector<std::string> lines;
    auto library = control_.state.library();
    DeliveryOptions options = control_.state.options();
    
    std::vector<const VideoFile*> videos = library->inDisplayOrder(options.folders);
    
    const int details = 47;
    lines.push_back(std::string("  ") + DIM + fit("Name", width - details - 2) + right("Length", 9) + right("Size", 11) +
                    "  " + fit("Codec", 11) + fit("TV gets", 12) + "  ");
    size_t visible = std::max(1, height - 2);
    videos_scroll_ = std::min(videos_scroll_, videos.size() > visible ? videos.size() - visible : 0);
    for (size_t i = videos_scroll_; i < videos.size() && i < videos_scroll_ + visible; ++i) {
        const VideoFile& video = *videos[i];
        Delivery delivery = delivery::plan(video, options);
        const char* mark = " ";
        if (control_.thumbnails) {
            auto status = control_.thumbnails->status(video);
            mark = status == Thumbnails::Status::Ready ? "\033[92m▣" : status == Thumbnails::Status::Failed ? "\033[91m×" : "\033[90m·";
        }
        std::string name = std::string(mark) + " " + RESET +
            (options.folders && !video.folder.empty() ? DIM + clean(video.folder) + "/" + RESET : "") + clean(video.filename);
        lines.push_back(fit(name, width - details) + right(utils::formatTime(video.duration_ms / 1000), 9) +
                        right(utils::formatFileSize(video.size), 11) + "  " + DIM + fit(video.codec, 11) + RESET +
                        (delivery.transcode ? (delivery.copy_video ? ACCENT : WARN) : GOOD) +
                        fit(delivery.transcode ? (delivery.copy_video ? "repackaged" : "converted") : "original", 12) + "  ");
    }
    lines.resize(height - 1);
    lines.push_back(std::string("  ") + DIM + (videos.empty() ? "No videos" :
        std::to_string(videos_scroll_ + 1) + "-" + std::to_string(std::min(videos.size(), videos_scroll_ + visible)) + " of " +
        std::to_string(videos.size()) + "   ↑ ↓ scroll" + (control_.thumbnails ? "   ▣ preview ready" : "")));
    return lines;
}

std::vector<std::string> Tui::drawLog(int width, int height) {
    std::vector<std::string> all = utils::Log::lines();
    if (log_wrap_) {
        std::vector<std::string> wrapped;
        for (const auto& line : all) {
            for (auto& part : wrap(line, width)) wrapped.push_back(std::move(part));
        }
        all = std::move(wrapped);
    }
    
    // Stay at the same lines while reading older messages
    if (log_scroll_ > 0 && all.size() > log_length_) log_scroll_ += all.size() - log_length_;
    log_length_ = all.size();
    size_t visible = std::max(1, height - 1);
    log_scroll_ = std::min(log_scroll_, all.size() > visible ? all.size() - visible : 0);
    
    size_t end = all.size() - log_scroll_;
    std::vector<std::string> lines(all.begin() + (end > visible ? end - visible : 0), all.begin() + end);
    lines.resize(height - 1);
    lines.push_back(std::string("  ") + (log_scroll_ > 0
        ? std::string(WARN) + std::to_string(log_scroll_) + " newer lines, press End to follow" + RESET + DIM
        : std::string(GOOD) + "● live" + RESET + DIM) +
        "   ↑ ↓ scroll   v detail   w " + (log_wrap_ ? "cut" : "wrap") + " long lines   c clear");
    return lines;
}

std::vector<std::string> Tui::drawHelp() const {
    std::vector<std::string> lines;
    auto heading = [&lines](const char* text) { lines.push_back(std::string("  ") + BOLD + ACCENT + text); };
    auto key = [&lines](const char* keys, const char* text) {
        lines.push_back(std::string("    ") + BOLD + fit(keys, 16) + RESET + text);
    };
    heading("Views");
    key("1 2 3  Tab", "Status, videos, log");
    key("↑ ↓  PgUp PgDn", "Scroll. Home and End jump to the start and end");
    lines.push_back("");
    heading("Server");
    key("t", "Convert videos: automatic, always or never. Try \"always\" if a video does not play");
    key("s", "Simple mode: leaves out DLNA profiles. Try it if a TV shows videos as unsupported");
    key("f", "Show your folders on the TV, or one list with the newest video first");
    key("r", "Look for new and deleted videos");
    key("q", "Stop the server and quit");
    lines.push_back("");
    heading("Log");
    key("v  V", "More detail, less detail");
    key("w", "Wrap or cut long lines");
    key("c", "Clear");
    lines.push_back("");
    lines.push_back(std::string("  ") + DIM + "© 2025-2027 NikitaY.com, SlimDLNA.com");
    return lines;
}
