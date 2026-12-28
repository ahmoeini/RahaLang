#include "platform.hpp"

#include <cerrno>
#include <chrono>
#include <cstdlib>
#include <fcntl.h>
#include <map>
#include <string>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <thread>
#include <unistd.h>

namespace raha {
namespace platform {

namespace {


bool isValidUtf8Bytes(const std::string& text) {
    const unsigned char* p = reinterpret_cast<const unsigned char*>(text.data());
    const std::size_t n = text.size();
    std::size_t i = 0;
    while (i < n) {
        unsigned char c = p[i];
        if (c == 0) return false;
        if (c < 0x80) {
            ++i;
        } else if ((c & 0xE0) == 0xC0) {
            if (i + 1 >= n || (p[i + 1] & 0xC0) != 0x80) return false;
            unsigned int cp = ((c & 0x1F) << 6) | (p[i + 1] & 0x3F);
            if (cp < 0x80) return false;
            i += 2;
        } else if ((c & 0xF0) == 0xE0) {
            if (i + 2 >= n || (p[i + 1] & 0xC0) != 0x80 ||
                (p[i + 2] & 0xC0) != 0x80) return false;
            unsigned int cp = ((c & 0x0F) << 12) | ((p[i + 1] & 0x3F) << 6) |
                              (p[i + 2] & 0x3F);
            if (cp < 0x800 || (cp >= 0xD800 && cp <= 0xDFFF)) return false;
            i += 3;
        } else if ((c & 0xF8) == 0xF0) {
            if (i + 3 >= n || (p[i + 1] & 0xC0) != 0x80 ||
                (p[i + 2] & 0xC0) != 0x80 || (p[i + 3] & 0xC0) != 0x80) return false;
            unsigned int cp = ((c & 0x07) << 18) | ((p[i + 1] & 0x3F) << 12) |
                              ((p[i + 2] & 0x3F) << 6) | (p[i + 3] & 0x3F);
            if (cp < 0x10000 || cp > 0x10FFFF) return false;
            i += 4;
        } else {
            return false;
        }
    }
    return true;
}

SysResult failResult(SystemStatus status) { return SysResult{-1, status}; }
TextResult failText(SystemStatus status) { return TextResult{{}, status}; }

struct FileEntry {
    int fd = -1;
    std::string path;
};

std::map<long long, FileEntry>& fileTable() {
    static std::map<long long, FileEntry> table;
    return table;
}

long long nextFileHandle = 1;

std::map<long long, pid_t>& processTable() {
    static std::map<long long, pid_t> table;
    return table;
}

long long nextProcessHandle = 1;

bool launchShell(const std::string& command, pid_t& pidOut) {
    pid_t pid = fork();
    if (pid < 0) return false;
    if (pid == 0) {
        execl("/bin/sh", "sh", "-c", command.c_str(), static_cast<char*>(nullptr));
        _exit(127);
    }
    pidOut = pid;
    return true;
}

}  // namespace

void initializeConsole() {}

bool isValidOsText(const std::string& text) {
    return isValidUtf8Bytes(text);
}

const char* systemStatusName(SystemStatus status) {
    switch (status) {
        case SystemStatus::Ok: return "ok";
        case SystemStatus::InvalidArgument: return "invalid argument";
        case SystemStatus::InvalidHandle: return "invalid handle";
        case SystemStatus::NotFound: return "not found";
        case SystemStatus::PermissionDenied: return "permission denied";
        case SystemStatus::IoError: return "I/O error";
        case SystemStatus::Unsupported: return "unsupported";
    }
    return "unknown";
}

SysResult sysOpen(const std::string& path, const std::string& mode) {
    if (path.empty() || !isValidOsText(path)) return failResult(SystemStatus::InvalidArgument);
    if (mode != "r" && mode != "w" && mode != "a") {
        return failResult(SystemStatus::InvalidArgument);
    }
    int flags = 0;
    if (mode == "r") {
        flags = O_RDONLY;
    } else if (mode == "w") {
        flags = O_WRONLY | O_CREAT | O_TRUNC;
    } else {
        flags = O_WRONLY | O_CREAT | O_APPEND;
    }
    int fd = ::open(path.c_str(), flags, 0666);
    if (fd < 0) {
        if (errno == ENOENT) return failResult(SystemStatus::NotFound);
        if (errno == EACCES || errno == EPERM) return failResult(SystemStatus::PermissionDenied);
        return failResult(SystemStatus::IoError);
    }
    long long id = nextFileHandle++;
    FileEntry entry;
    entry.fd = fd;
    entry.path = path;
    fileTable()[id] = entry;
    return SysResult{id, SystemStatus::Ok};
}

TextResult sysRead(long long handleId, unsigned long long size) {
    if (size > kMaxReadSize) return failText(SystemStatus::InvalidArgument);
    auto it = fileTable().find(handleId);
    if (it == fileTable().end()) return failText(SystemStatus::InvalidHandle);
    if (size == 0) return TextResult{{}, SystemStatus::Ok};
    std::string data(static_cast<std::size_t>(size), '\0');
    std::size_t total = 0;
    while (total < data.size()) {
        ssize_t got = ::read(it->second.fd, &data[total], data.size() - total);
        if (got < 0) {
            if (errno == EINTR) continue;
            return failText(SystemStatus::IoError);
        }
        if (got == 0) break;
        total += static_cast<std::size_t>(got);
    }
    data.resize(total);
    return TextResult{data, SystemStatus::Ok};
}

SysResult sysWrite(long long handleId, const std::string& data) {
    auto it = fileTable().find(handleId);
    if (it == fileTable().end()) return failResult(SystemStatus::InvalidHandle);
    std::size_t total = 0;
    while (total < data.size()) {
        ssize_t written = ::write(it->second.fd, data.data() + total, data.size() - total);
        if (written < 0) {
            if (errno == EINTR) continue;
            return failResult(SystemStatus::IoError);
        }
        total += static_cast<std::size_t>(written);
    }
    return SysResult{static_cast<long long>(data.size()), SystemStatus::Ok};
}

SysResult sysClose(long long handleId) {
    auto it = fileTable().find(handleId);
    if (it == fileTable().end()) return failResult(SystemStatus::InvalidHandle);
    int fd = it->second.fd;
    fileTable().erase(it);
    if (::close(fd) != 0) return failResult(SystemStatus::IoError);
    return SysResult{0, SystemStatus::Ok};
}

SysResult sysFileExists(const std::string& path) {
    if (path.empty() || !isValidOsText(path)) return failResult(SystemStatus::InvalidArgument);
    struct stat st;
    if (::stat(path.c_str(), &st) == 0) return SysResult{1, SystemStatus::Ok};
    if (errno == ENOENT) return SysResult{0, SystemStatus::Ok};
    if (errno == EACCES || errno == EPERM) return failResult(SystemStatus::PermissionDenied);
    return failResult(SystemStatus::IoError);
}

SysResult sysFileSize(const std::string& path) {
    if (path.empty() || !isValidOsText(path)) return failResult(SystemStatus::InvalidArgument);
    struct stat st;
    if (::stat(path.c_str(), &st) != 0) {
        if (errno == ENOENT) return failResult(SystemStatus::NotFound);
        if (errno == EACCES || errno == EPERM) return failResult(SystemStatus::PermissionDenied);
        return failResult(SystemStatus::IoError);
    }
    if (!S_ISREG(st.st_mode)) return failResult(SystemStatus::InvalidArgument);
    return SysResult{static_cast<long long>(st.st_size), SystemStatus::Ok};
}

SysResult sysExec(const std::string& command) {
    if (command.empty() || !isValidOsText(command)) {
        return failResult(SystemStatus::InvalidArgument);
    }
    pid_t pid = 0;
    if (!launchShell(command, pid)) return failResult(SystemStatus::IoError);
    int status = 0;
    while (waitpid(pid, &status, 0) < 0) {
        if (errno == EINTR) continue;
        return failResult(SystemStatus::IoError);
    }
    if (WIFEXITED(status)) return SysResult{WEXITSTATUS(status), SystemStatus::Ok};
    if (WIFSIGNALED(status)) return SysResult{128 + WTERMSIG(status), SystemStatus::Ok};
    return SysResult{-1, SystemStatus::Ok};
}

SysResult sysSpawn(const std::string& command) {
    if (command.empty() || !isValidOsText(command)) {
        return failResult(SystemStatus::InvalidArgument);
    }
    pid_t pid = 0;
    if (!launchShell(command, pid)) return failResult(SystemStatus::IoError);
    long long id = nextProcessHandle++;
    processTable()[id] = pid;
    return SysResult{id, SystemStatus::Ok};
}

SysResult sysWait(long long handleId) {
    auto it = processTable().find(handleId);
    if (it == processTable().end()) return failResult(SystemStatus::InvalidHandle);
    pid_t pid = it->second;
    int status = 0;
    while (waitpid(pid, &status, 0) < 0) {
        if (errno == EINTR) continue;
        processTable().erase(it);
        return failResult(SystemStatus::IoError);
    }
    processTable().erase(it);
    if (WIFEXITED(status)) return SysResult{WEXITSTATUS(status), SystemStatus::Ok};
    if (WIFSIGNALED(status)) return SysResult{128 + WTERMSIG(status), SystemStatus::Ok};
    return SysResult{-1, SystemStatus::Ok};
}

SysResult sysTime() {
    auto now = std::chrono::system_clock::now();
    auto seconds = std::chrono::duration_cast<std::chrono::seconds>(now.time_since_epoch()).count();
    return SysResult{static_cast<long long>(seconds), SystemStatus::Ok};
}

SysResult sysSleep(long long milliseconds) {
    if (milliseconds < 0 || milliseconds > 2147483647LL) {
        return failResult(SystemStatus::InvalidArgument);
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(milliseconds));
    return SysResult{0, SystemStatus::Ok};
}

TextResult sysGetEnv(const std::string& name) {
    if (name.empty() || !isValidOsText(name) || name.find('=') != std::string::npos) {
        return failText(SystemStatus::InvalidArgument);
    }
    const char* value = std::getenv(name.c_str());
    if (value == nullptr) return TextResult{{}, SystemStatus::Ok};
    return TextResult{std::string(value), SystemStatus::Ok};
}

SysResult sysSetEnv(const std::string& name, const std::string& value) {
    if (name.empty() || !isValidOsText(name) || name.find('=') != std::string::npos ||
        !isValidOsText(value)) {
        return failResult(SystemStatus::InvalidArgument);
    }
    if (::setenv(name.c_str(), value.c_str(), 1) != 0) {
        return failResult(SystemStatus::IoError);
    }
    return SysResult{0, SystemStatus::Ok};
}

// GUI is currently implemented only by the Win32 platform backend.
SysResult sysCreateWindow(const std::string&, long long, long long) {
    return failResult(SystemStatus::Unsupported);
}
SysResult sysShowWindow(long long) { return failResult(SystemStatus::Unsupported); }
SysResult sysDestroyWindow(long long) { return failResult(SystemStatus::Unsupported); }
SysResult sysPollEvent(long long, long long) { return failResult(SystemStatus::Unsupported); }
SysResult sysWindowShouldClose(long long) { return failResult(SystemStatus::Unsupported); }
SysResult sysEventKey(long long) { return failResult(SystemStatus::Unsupported); }
SysResult sysEventX(long long) { return failResult(SystemStatus::Unsupported); }
SysResult sysEventY(long long) { return failResult(SystemStatus::Unsupported); }
SysResult sysEventButton(long long) { return failResult(SystemStatus::Unsupported); }
SysResult sysEventWidth(long long) { return failResult(SystemStatus::Unsupported); }
SysResult sysEventHeight(long long) { return failResult(SystemStatus::Unsupported); }
SysResult sysBeginFrame(long long) { return failResult(SystemStatus::Unsupported); }
SysResult sysClear(long long, long long) { return failResult(SystemStatus::Unsupported); }
SysResult sysFillRect(long long, long long, long long, long long, long long, long long) {
    return failResult(SystemStatus::Unsupported);
}
SysResult sysDrawText(long long, long long, long long, const std::string&, long long, long long) {
    return failResult(SystemStatus::Unsupported);
}
SysResult sysEndFrame(long long) { return failResult(SystemStatus::Unsupported); }

}  // namespace platform
}  // namespace raha
