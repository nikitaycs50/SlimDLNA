#include "ffmpeg_process.h"
#include "utils.h"
#include <cerrno>
#include <chrono>
#include <cstdlib>
#include <sstream>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <spawn.h>
#include <sys/ioctl.h>
#include <sys/resource.h>
#include <sys/wait.h>
#include <unistd.h>

extern char** environ;

FFmpegProcess::~FFmpegProcess() {
    stop();
}

bool FFmpegProcess::isAvailable() {
    const char* path = getenv("PATH");
    std::istringstream directories(path ? path : "");
    std::string directory;
    while (std::getline(directories, directory, ':')) {
        if (access((directory + "/ffmpeg").c_str(), X_OK) == 0) return true;
    }
    return false;
}

bool FFmpegProcess::start(const std::vector<std::string>& arguments, bool background) {
    stop();
    
    // -nostdin: otherwise FFmpeg reads the keys typed in the server's terminal
    std::vector<std::string> args = {"ffmpeg", "-nostdin", "-hide_banner", "-loglevel", "error"};
    args.insert(args.end(), arguments.begin(), arguments.end());
    if (utils::verboseLevel >= 3) {
        std::ostringstream line;
        for (const auto& arg : args) line << " " << arg;
        utils::Log() << utils::colors::BLUE << "  Command:" << line.str() << utils::colors::RESET << std::endl;
    }
    
    int output[2], errors[2];
    if (pipe(output) != 0) return false;
    if (pipe(errors) != 0) {
        close(output[0]);
        close(output[1]);
        return false;
    }
    for (int fd : {output[0], output[1], errors[0], errors[1]}) fcntl(fd, F_SETFD, FD_CLOEXEC);
    fcntl(errors[0], F_SETFL, O_NONBLOCK);
    
    // FFmpeg is started without a shell, so any character is safe in file names
    posix_spawn_file_actions_t actions;
    posix_spawn_file_actions_init(&actions);
    posix_spawn_file_actions_addopen(&actions, STDIN_FILENO, "/dev/null", O_RDONLY, 0);
    posix_spawn_file_actions_adddup2(&actions, output[1], STDOUT_FILENO);
    posix_spawn_file_actions_adddup2(&actions, errors[1], STDERR_FILENO);
    
    posix_spawnattr_t attributes;
    posix_spawnattr_init(&attributes);
    sigset_t default_signals;
    sigemptyset(&default_signals);
    sigaddset(&default_signals, SIGPIPE); // The server ignores it, FFmpeg should not
    posix_spawnattr_setsigdefault(&attributes, &default_signals);
    short flags = POSIX_SPAWN_SETSIGDEF;
#ifdef POSIX_SPAWN_CLOEXEC_DEFAULT
    flags |= POSIX_SPAWN_CLOEXEC_DEFAULT; // Do not leak the server's sockets to FFmpeg
#endif
    posix_spawnattr_setflags(&attributes, flags);
    
    std::vector<char*> argv;
    for (auto& arg : args) argv.push_back(&arg[0]);
    argv.push_back(nullptr);
    
    int error = posix_spawnp(&pid_, "ffmpeg", &actions, &attributes, argv.data(), environ);
    posix_spawnattr_destroy(&attributes);
    posix_spawn_file_actions_destroy(&actions);
    close(output[1]);
    close(errors[1]);
    output_ = output[0];
    errors_ = errors[0];
    
    if (error != 0) {
        pid_ = -1;
        stop();
        return false;
    }
    if (background) setpriority(PRIO_PROCESS, pid_, 10);
    return true;
}

void FFmpegProcess::readErrors() {
    char buffer[1024];
    ssize_t count;
    while (errors_ >= 0 && (count = ::read(errors_, buffer, sizeof(buffer))) != 0) {
        if (count < 0) {
            if (errno == EINTR) continue;
            return; // Nothing more for now
        }
        error_line_.append(buffer, count);
        size_t end;
        while ((end = error_line_.find('\n')) != std::string::npos) {
            if (utils::verboseLevel >= 2) {
                utils::Log() << utils::colors::YELLOW << "  ffmpeg: " << error_line_.substr(0, end)
                             << utils::colors::RESET << std::endl;
            }
            error_line_.erase(0, end + 1);
        }
        if (error_line_.size() > 4096) error_line_.clear();
    }
    if (errors_ >= 0) {
        close(errors_);
        errors_ = -1;
    }
}

bool FFmpegProcess::waitForOutput(const std::atomic<bool>& stopping, int timeout_seconds) {
    auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(timeout_seconds);
    while (output_ >= 0 && !stopping) {
        // Wakes up regularly to notice a shutdown. poll ignores negative descriptors
        struct pollfd fds[2] = {{output_, POLLIN, 0}, {errors_, POLLIN, 0}};
        int ready = poll(fds, 2, 250);
        if (ready < 0 && errno != EINTR) return false;
        if (ready > 0 && fds[1].revents) readErrors();
        if (ready > 0 && fds[0].revents) return true;
        if (timeout_seconds > 0 && std::chrono::steady_clock::now() > deadline) return false;
    }
    return false;
}

int FFmpegProcess::available() const {
    int count = 0;
    return output_ >= 0 && ioctl(output_, FIONREAD, &count) == 0 ? count : 0;
}

ssize_t FFmpegProcess::read(char* buffer, size_t max) {
    ssize_t count;
    do {
        count = ::read(output_, buffer, max);
    } while (count < 0 && errno == EINTR);
    return count;
}

bool FFmpegProcess::succeeded() {
    if (pid_ <= 0) return false;
    int status = 0;
    pid_t result;
    while ((result = waitpid(pid_, &status, 0)) < 0 && errno == EINTR) {}
    pid_ = -1;
    readErrors();
    return result > 0 && WIFEXITED(status) && WEXITSTATUS(status) == 0;
}

void FFmpegProcess::stop() {
    if (pid_ > 0) {
        kill(pid_, SIGKILL); // Nothing to save, its output only goes to us
        while (waitpid(pid_, nullptr, 0) < 0 && errno == EINTR) {}
        pid_ = -1;
        readErrors();
    }
    for (int* fd : {&output_, &errors_}) {
        if (*fd >= 0) close(*fd);
        *fd = -1;
    }
    error_line_.clear();
}
