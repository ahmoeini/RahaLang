#include "platform.hpp"

#include <arpa/inet.h>
#include <cerrno>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <filesystem>
#include <dlfcn.h>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <termios.h>
#include <map>
#include <string>
#include <sys/stat.h>
#include <sys/wait.h>
#include <thread>
#include <unistd.h>

#ifdef RAHA_PLATFORM_HAVE_X11
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/keysym.h>
#include <sys/select.h>
#endif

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
        case SystemStatus::Timeout: return "timeout";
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

SysResult sysMkdir(const std::string& path) {
    if (path.empty() || !isValidOsText(path)) return failResult(SystemStatus::InvalidArgument);
    std::error_code ec;
    std::filesystem::create_directories(std::filesystem::path(path), ec);
    if (ec) return failResult(SystemStatus::IoError);
    std::error_code statusEc;
    if (!std::filesystem::is_directory(std::filesystem::path(path), statusEc)) {
        return failResult(SystemStatus::IoError);
    }
    return SysResult{0, SystemStatus::Ok};
}

SysResult sysRemove(const std::string& path) {
    if (path.empty() || !isValidOsText(path)) return failResult(SystemStatus::InvalidArgument);
    std::error_code ec;
    std::uintmax_t removed = std::filesystem::remove_all(std::filesystem::path(path), ec);
    if (ec) return failResult(SystemStatus::IoError);
    return SysResult{static_cast<long long>(removed), SystemStatus::Ok};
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

#ifdef RAHA_PLATFORM_HAVE_X11

namespace {

struct GuiEvent {
    long long type = 0;
    long long key = 0;
    long long x = 0;
    long long y = 0;
    long long button = 0;
    long long width = 0;
    long long height = 0;
};

struct WindowEntry {
    ::Window xwindow = 0;
    int width = 0;
    int height = 0;
    bool shouldClose = false;

    Pixmap backbuffer = 0;
    GC gc = nullptr;
    std::map<int, XFontSet> fontSets;
    std::deque<GuiEvent> events;
    GuiEvent lastEvent;
};

std::map<long long, WindowEntry>& windowTable() {
    static std::map<long long, WindowEntry> table;
    return table;
}

std::map<::Window, long long>& windowIdTable() {
    static std::map<::Window, long long> table;
    return table;
}

long long nextWindowHandle = 1;
Display* guiDisplayPtr = nullptr;
bool guiDisplayOpened = false;

Display* guiDisplay() {
    if (!guiDisplayOpened) {
        guiDisplayOpened = true;
        guiDisplayPtr = XOpenDisplay(nullptr);
    }
    return guiDisplayPtr;
}

Atom wmDeleteAtom() {
    static Atom atom = None;
    if (atom == None && guiDisplay() != nullptr) {
        atom = XInternAtom(guiDisplay(), "WM_DELETE_WINDOW", False);
    }
    return atom;
}

WindowEntry* windowEntryFor(long long handle) {
    auto& table = windowTable();
    auto it = table.find(handle);
    if (it == table.end()) return nullptr;
    return &it->second;
}

WindowEntry* windowEntryForXWindow(::Window xwindow) {
    auto& ids = windowIdTable();
    auto idIt = ids.find(xwindow);
    if (idIt == ids.end()) return nullptr;
    return windowEntryFor(idIt->second);
}

void releaseBackbuffer(Display* display, WindowEntry& entry) {
    if (entry.gc != nullptr) {
        XFreeGC(display, entry.gc);
        entry.gc = nullptr;
    }
    if (entry.backbuffer != 0) {
        XFreePixmap(display, entry.backbuffer);
        entry.backbuffer = 0;
    }
}

bool createBackbuffer(Display* display, WindowEntry& entry, int width, int height) {
    releaseBackbuffer(display, entry);
    if (entry.xwindow == 0 || width <= 0 || height <= 0) return false;
    int screen = DefaultScreen(display);
    entry.backbuffer =
        XCreatePixmap(display, entry.xwindow, static_cast<unsigned int>(width),
                      static_cast<unsigned int>(height),
                      static_cast<unsigned int>(DefaultDepth(display, screen)));
    if (entry.backbuffer == 0) return false;
    entry.gc = XCreateGC(display, entry.backbuffer, 0, nullptr);
    if (entry.gc == nullptr) {
        XFreePixmap(display, entry.backbuffer);
        entry.backbuffer = 0;
        return false;
    }
    return true;
}

unsigned long allocateColor(Display* display, long long color) {
    int screen = DefaultScreen(display);
    XColor xcolor;
    unsigned long c = static_cast<unsigned long>(color) & 0xFFFFFFUL;
    xcolor.red = static_cast<unsigned short>(((c >> 16) & 0xFF) * 257);
    xcolor.green = static_cast<unsigned short>(((c >> 8) & 0xFF) * 257);
    xcolor.blue = static_cast<unsigned short>((c & 0xFF) * 257);
    xcolor.flags = DoRed | DoGreen | DoBlue;
    if (XAllocColor(display, DefaultColormap(display, screen), &xcolor) != 0) {
        return xcolor.pixel;
    }
    return BlackPixel(display, screen);
}

XFontSet fontSetFor(Display* display, WindowEntry& entry, int size) {
    auto it = entry.fontSets.find(size);
    if (it != entry.fontSets.end()) return it->second;

    std::string pattern = "-misc-fixed-*-*-*-*-*-" + std::to_string(size * 10) + "-*-*-*-*-*-*";
    char** missingList = nullptr;
    int missingCount = 0;
    char* defaultString = nullptr;
    XFontSet fontSet =
        XCreateFontSet(display, pattern.c_str(), &missingList, &missingCount, &defaultString);
    if (missingList != nullptr) XFreeStringList(missingList);
    if (fontSet == nullptr) {
        missingList = nullptr;
        missingCount = 0;
        defaultString = nullptr;
        fontSet = XCreateFontSet(display, "fixed", &missingList, &missingCount, &defaultString);
        if (missingList != nullptr) XFreeStringList(missingList);
    }
    entry.fontSets[size] = fontSet;
    return fontSet;
}

void pushEvent(WindowEntry& entry, const GuiEvent& event) { entry.events.push_back(event); }

bool popEvent(WindowEntry& entry, long long& typeOut) {
    if (entry.events.empty()) return false;
    entry.lastEvent = entry.events.front();
    entry.events.pop_front();
    typeOut = entry.lastEvent.type;
    return true;
}

void pushQuitEvent(WindowEntry& entry) {
    GuiEvent event;
    event.type = kGuiEventQuit;
    pushEvent(entry, event);
}

void processXEvent(Display* display, XEvent& event) {
    if (event.type == ClientMessage) {
        if (event.xclient.data.l[0] == static_cast<long>(wmDeleteAtom())) {
            WindowEntry* entry = windowEntryForXWindow(event.xclient.window);
            if (entry != nullptr) {
                entry->shouldClose = true;
                pushQuitEvent(*entry);
            }
        }
        return;
    }
    if (event.type == DestroyNotify) {
        WindowEntry* entry = windowEntryForXWindow(event.xdestroywindow.window);
        if (entry != nullptr) {
            windowIdTable().erase(event.xdestroywindow.window);
            entry->xwindow = 0;
            if (!entry->shouldClose) {
                entry->shouldClose = true;
                pushQuitEvent(*entry);
            }
        }
        return;
    }

    WindowEntry* entry = windowEntryForXWindow(event.xany.window);
    if (entry == nullptr) return;

    switch (event.type) {
        case ConfigureNotify: {
            int width = event.xconfigure.width;
            int height = event.xconfigure.height;
            if (width > 0 && height > 0 && (width != entry->width || height != entry->height)) {
                bool hadBuffer = entry->backbuffer != 0;
                entry->width = width;
                entry->height = height;
                if (hadBuffer) {
                    createBackbuffer(display, *entry, width, height);
                    GuiEvent guiEvent;
                    guiEvent.type = kGuiEventResize;
                    guiEvent.width = width;
                    guiEvent.height = height;
                    pushEvent(*entry, guiEvent);
                }
            }
            break;
        }
        case Expose:
            if (entry->xwindow != 0 && entry->backbuffer != 0 && entry->gc != nullptr) {
                XCopyArea(display, entry->backbuffer, entry->xwindow, entry->gc, 0, 0,
                          static_cast<unsigned int>(entry->width),
                          static_cast<unsigned int>(entry->height), 0, 0);
                XFlush(display);
            }
            break;
        case KeyPress:
        case KeyRelease: {
            GuiEvent guiEvent;
            guiEvent.type = event.type == KeyPress ? kGuiEventKeyDown : kGuiEventKeyUp;
            KeySym sym = XLookupKeysym(&event.xkey, 0);
            guiEvent.key = static_cast<long long>(sym);
            pushEvent(*entry, guiEvent);
            break;
        }
        case ButtonPress:
        case ButtonRelease: {
            GuiEvent guiEvent;
            guiEvent.type = event.type == ButtonPress ? kGuiEventMouseDown : kGuiEventMouseUp;
            guiEvent.button = static_cast<long long>(event.xbutton.button);
            guiEvent.x = event.xbutton.x;
            guiEvent.y = event.xbutton.y;
            pushEvent(*entry, guiEvent);
            break;
        }
        case MotionNotify: {
            GuiEvent guiEvent;
            guiEvent.type = kGuiEventMouseMove;
            guiEvent.x = event.xmotion.x;
            guiEvent.y = event.xmotion.y;
            pushEvent(*entry, guiEvent);
            break;
        }
        default:
            break;
    }
}

void pumpPendingEvents(Display* display) {
    while (XPending(display) > 0) {
        XEvent event;
        XNextEvent(display, &event);
        processXEvent(display, event);
    }
}

}  // namespace

SysResult sysCreateWindow(const std::string& title, long long width, long long height) {
    if (!isValidOsText(title) || width < 1 || width > 10000 || height < 1 || height > 10000) {
        return failResult(SystemStatus::InvalidArgument);
    }
    Display* display = guiDisplay();
    if (display == nullptr) return failResult(SystemStatus::IoError);

    int screen = DefaultScreen(display);
    ::Window xwindow =
        XCreateSimpleWindow(display, RootWindow(display, screen), 0, 0,
                            static_cast<unsigned int>(width), static_cast<unsigned int>(height),
                            0, BlackPixel(display, screen), WhitePixel(display, screen));
    if (xwindow == 0) return failResult(SystemStatus::IoError);

    XStoreName(display, xwindow, title.c_str());
    Atom utf8 = XInternAtom(display, "UTF8_STRING", True);
    if (utf8 != None) {
        XChangeProperty(display, xwindow, XInternAtom(display, "_NET_WM_NAME", False), utf8, 8,
                        PropModeReplace, reinterpret_cast<const unsigned char*>(title.data()),
                        static_cast<int>(title.size()));
    }
    Atom wmDelete = wmDeleteAtom();
    if (wmDelete != None) XSetWMProtocols(display, xwindow, &wmDelete, 1);
    XSelectInput(display, xwindow,
                 ExposureMask | KeyPressMask | KeyReleaseMask | ButtonPressMask |
                     ButtonReleaseMask | PointerMotionMask | StructureNotifyMask);

    long long handle = nextWindowHandle++;
    WindowEntry entry;
    entry.xwindow = xwindow;
    entry.width = static_cast<int>(width);
    entry.height = static_cast<int>(height);
    if (!createBackbuffer(display, entry, entry.width, entry.height)) {
        XDestroyWindow(display, xwindow);
        XFlush(display);
        return failResult(SystemStatus::IoError);
    }
    windowTable()[handle] = entry;
    windowIdTable()[xwindow] = handle;
    XFlush(display);
    return SysResult{handle, SystemStatus::Ok};
}

SysResult sysShowWindow(long long window) {
    Display* display = guiDisplay();
    WindowEntry* entry = windowEntryFor(window);
    if (display == nullptr || entry == nullptr || entry->xwindow == 0) {
        return failResult(SystemStatus::InvalidHandle);
    }
    XMapWindow(display, entry->xwindow);
    XFlush(display);
    return SysResult{0, SystemStatus::Ok};
}

SysResult sysDestroyWindow(long long window) {
    Display* display = guiDisplay();
    WindowEntry* entry = windowEntryFor(window);
    if (entry == nullptr) return failResult(SystemStatus::InvalidHandle);
    if (display != nullptr) {
        for (auto& fontEntry : entry->fontSets) {
            if (fontEntry.second != nullptr) XFreeFontSet(display, fontEntry.second);
        }
        entry->fontSets.clear();
        releaseBackbuffer(display, *entry);
        if (entry->xwindow != 0) {
            windowIdTable().erase(entry->xwindow);
            XDestroyWindow(display, entry->xwindow);
            XFlush(display);
        }
    }
    windowTable().erase(window);
    return SysResult{0, SystemStatus::Ok};
}

SysResult sysPollEvent(long long window, long long timeoutMs) {
    WindowEntry* entry = windowEntryFor(window);
    if (entry == nullptr) return failResult(SystemStatus::InvalidHandle);
    if (timeoutMs < 0 || timeoutMs > 2147483647LL) {
        return failResult(SystemStatus::InvalidArgument);
    }
    Display* display = guiDisplay();
    if (display == nullptr) return failResult(SystemStatus::IoError);

    long long type = kGuiEventNone;
    if (popEvent(*entry, type)) return SysResult{type, SystemStatus::Ok};

    if (timeoutMs == 0) {
        pumpPendingEvents(display);
        if (popEvent(*entry, type)) return SysResult{type, SystemStatus::Ok};
        return SysResult{kGuiEventNone, SystemStatus::Ok};
    }

    auto deadline = std::chrono::steady_clock::now() +
                    std::chrono::milliseconds(static_cast<long long>(timeoutMs));
    int connection = ConnectionNumber(display);
    while (true) {
        pumpPendingEvents(display);
        if (popEvent(*entry, type)) return SysResult{type, SystemStatus::Ok};
        auto now = std::chrono::steady_clock::now();
        if (now >= deadline) break;
        auto remaining = std::chrono::duration_cast<std::chrono::milliseconds>(deadline - now);
        long long waitMs = remaining.count();
        if (waitMs < 0) waitMs = 0;
        fd_set fds;
        FD_ZERO(&fds);
        FD_SET(connection, &fds);
        struct timeval tv;
        tv.tv_sec = static_cast<long>(waitMs / 1000);
        tv.tv_usec = static_cast<long>((waitMs % 1000) * 1000);
        int ready = select(connection + 1, &fds, nullptr, nullptr, &tv);
        if (ready < 0 && errno != EINTR) break;
        if (ready > 0) pumpPendingEvents(display);
    }
    if (popEvent(*entry, type)) return SysResult{type, SystemStatus::Ok};
    return SysResult{kGuiEventNone, SystemStatus::Ok};
}

SysResult sysWindowShouldClose(long long window) {
    WindowEntry* entry = windowEntryFor(window);
    if (entry == nullptr) return failResult(SystemStatus::InvalidHandle);
    return SysResult{entry->shouldClose || entry->xwindow == 0 ? 1 : 0, SystemStatus::Ok};
}

SysResult sysEventKey(long long window) {
    WindowEntry* entry = windowEntryFor(window);
    if (entry == nullptr) return failResult(SystemStatus::InvalidHandle);
    return SysResult{entry->lastEvent.key, SystemStatus::Ok};
}

SysResult sysEventX(long long window) {
    WindowEntry* entry = windowEntryFor(window);
    if (entry == nullptr) return failResult(SystemStatus::InvalidHandle);
    return SysResult{entry->lastEvent.x, SystemStatus::Ok};
}

SysResult sysEventY(long long window) {
    WindowEntry* entry = windowEntryFor(window);
    if (entry == nullptr) return failResult(SystemStatus::InvalidHandle);
    return SysResult{entry->lastEvent.y, SystemStatus::Ok};
}

SysResult sysEventButton(long long window) {
    WindowEntry* entry = windowEntryFor(window);
    if (entry == nullptr) return failResult(SystemStatus::InvalidHandle);
    return SysResult{entry->lastEvent.button, SystemStatus::Ok};
}

SysResult sysEventWidth(long long window) {
    WindowEntry* entry = windowEntryFor(window);
    if (entry == nullptr) return failResult(SystemStatus::InvalidHandle);
    return SysResult{entry->lastEvent.width, SystemStatus::Ok};
}

SysResult sysEventHeight(long long window) {
    WindowEntry* entry = windowEntryFor(window);
    if (entry == nullptr) return failResult(SystemStatus::InvalidHandle);
    return SysResult{entry->lastEvent.height, SystemStatus::Ok};
}

SysResult sysBeginFrame(long long window) {
    WindowEntry* entry = windowEntryFor(window);
    if (entry == nullptr) return failResult(SystemStatus::InvalidHandle);
    return SysResult{0, SystemStatus::Ok};
}

SysResult sysClear(long long window, long long color) {
    Display* display = guiDisplay();
    WindowEntry* entry = windowEntryFor(window);
    if (entry == nullptr) return failResult(SystemStatus::InvalidHandle);
    if (color < 0 || color > 0xFFFFFFLL) return failResult(SystemStatus::InvalidArgument);
    if (display == nullptr || entry->backbuffer == 0 || entry->gc == nullptr) {
        return failResult(SystemStatus::IoError);
    }
    XSetForeground(display, entry->gc, allocateColor(display, color));
    XFillRectangle(display, entry->backbuffer, entry->gc, 0, 0,
                   static_cast<unsigned int>(entry->width),
                   static_cast<unsigned int>(entry->height));
    return SysResult{0, SystemStatus::Ok};
}

SysResult sysFillRect(long long window, long long x, long long y, long long width,
                      long long height, long long color) {
    Display* display = guiDisplay();
    WindowEntry* entry = windowEntryFor(window);
    if (entry == nullptr) return failResult(SystemStatus::InvalidHandle);
    if (color < 0 || color > 0xFFFFFFLL || width < 0 || height < 0) {
        return failResult(SystemStatus::InvalidArgument);
    }
    if (display == nullptr || entry->backbuffer == 0 || entry->gc == nullptr) {
        return failResult(SystemStatus::IoError);
    }
    XSetForeground(display, entry->gc, allocateColor(display, color));
    XFillRectangle(display, entry->backbuffer, entry->gc, static_cast<int>(x),
                   static_cast<int>(y), static_cast<unsigned int>(width),
                   static_cast<unsigned int>(height));
    return SysResult{0, SystemStatus::Ok};
}

SysResult sysDrawText(long long window, long long x, long long y, const std::string& text,
                      long long size, long long color) {
    Display* display = guiDisplay();
    WindowEntry* entry = windowEntryFor(window);
    if (entry == nullptr) return failResult(SystemStatus::InvalidHandle);
    if (!isValidOsText(text) || size < 1 || size > 1000 || color < 0 || color > 0xFFFFFFLL) {
        return failResult(SystemStatus::InvalidArgument);
    }
    if (display == nullptr || entry->backbuffer == 0 || entry->gc == nullptr) {
        return failResult(SystemStatus::IoError);
    }
    if (text.empty()) return SysResult{0, SystemStatus::Ok};

    XFontSet fontSet = fontSetFor(display, *entry, static_cast<int>(size));
    XSetForeground(display, entry->gc, allocateColor(display, color));
    if (fontSet != nullptr) {
        int baselineY = static_cast<int>(y);
        XFontSetExtents* extents = XExtentsOfFontSet(fontSet);
        if (extents != nullptr) {
            baselineY -= extents->max_logical_extent.y;
        }
        Xutf8DrawString(display, entry->backbuffer, fontSet, entry->gc, static_cast<int>(x),
                        baselineY, text.data(), static_cast<int>(text.size()));
    } else {
        XDrawString(display, entry->backbuffer, entry->gc, static_cast<int>(x),
                    static_cast<int>(y), text.data(), static_cast<int>(text.size()));
    }
    return SysResult{0, SystemStatus::Ok};
}

SysResult sysEndFrame(long long window) {
    Display* display = guiDisplay();
    WindowEntry* entry = windowEntryFor(window);
    if (entry == nullptr) return failResult(SystemStatus::InvalidHandle);
    if (display == nullptr || entry->xwindow == 0 || entry->backbuffer == 0 ||
        entry->gc == nullptr) {
        return failResult(SystemStatus::IoError);
    }
    XCopyArea(display, entry->backbuffer, entry->xwindow, entry->gc, 0, 0,
              static_cast<unsigned int>(entry->width),
              static_cast<unsigned int>(entry->height), 0, 0);
    XFlush(display);
    return SysResult{0, SystemStatus::Ok};
}

#else

// No X11 development libraries were found at configure time.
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

#endif

namespace {

struct LibSymbolEntry {
    long long library = 0;
    void* address = nullptr;
};

std::map<long long, void*>& libraryHandles() {
    static std::map<long long, void*> handles;
    return handles;
}

std::map<long long, LibSymbolEntry>& librarySymbols() {
    static std::map<long long, LibSymbolEntry> symbols;
    return symbols;
}

long long nextLibraryId() {
    static long long next = 1;
    return next++;
}

long long nextSymbolId() {
    static long long next = 1;
    return next++;
}

}  // namespace

SysResult sysLibOpen(const std::string& path) {
    if (path.empty() || !isValidOsText(path)) {
        return failResult(SystemStatus::InvalidArgument);
    }
    void* handle = dlopen(path.c_str(), RTLD_NOW | RTLD_LOCAL);
    if (handle == nullptr) {
        return failResult(SystemStatus::NotFound);
    }
    long long id = nextLibraryId();
    libraryHandles()[id] = handle;
    return SysResult{id, SystemStatus::Ok};
}

SysResult sysLibSymbol(long long library, const std::string& name) {
    auto it = libraryHandles().find(library);
    if (it == libraryHandles().end()) {
        return failResult(SystemStatus::InvalidHandle);
    }
    if (name.empty() || !isValidOsText(name)) {
        return failResult(SystemStatus::InvalidArgument);
    }
    dlerror();
    void* address = dlsym(it->second, name.c_str());
    if (address == nullptr && dlerror() != nullptr) {
        return failResult(SystemStatus::NotFound);
    }
    if (address == nullptr) {
        return failResult(SystemStatus::NotFound);
    }
    long long id = nextSymbolId();
    librarySymbols()[id] = LibSymbolEntry{library, address};
    return SysResult{id, SystemStatus::Ok};
}

SysResult sysLibCallInt(long long symbol, const int* args, int argCount) {
    auto it = librarySymbols().find(symbol);
    if (it == librarySymbols().end()) {
        return failResult(SystemStatus::InvalidHandle);
    }
    if (argCount < 0 || argCount > 6 || (argCount > 0 && args == nullptr)) {
        return failResult(SystemStatus::InvalidArgument);
    }
    int values[6] = {0, 0, 0, 0, 0, 0};
    for (int i = 0; i < argCount; ++i) values[i] = args[i];
    using IntFn = int (*)(int, int, int, int, int, int);
    IntFn fn = nullptr;
    static_assert(sizeof(fn) == sizeof(void*), "unexpected function pointer size");
    std::memcpy(&fn, &it->second.address, sizeof(fn));
    int result = fn(values[0], values[1], values[2], values[3], values[4], values[5]);
    return SysResult{static_cast<long long>(result), SystemStatus::Ok};
}

SysResult sysLibClose(long long library) {
    auto it = libraryHandles().find(library);
    if (it == libraryHandles().end()) {
        return failResult(SystemStatus::InvalidHandle);
    }
    for (auto symIt = librarySymbols().begin(); symIt != librarySymbols().end();) {
        if (symIt->second.library == library) {
            symIt = librarySymbols().erase(symIt);
        } else {
            ++symIt;
        }
    }
    dlclose(it->second);
    libraryHandles().erase(it);
    return SysResult{0, SystemStatus::Ok};
}

namespace {

struct NetSocketEntry {
    int fd = -1;
    bool udp = false;
    std::string lastPeerIp;
    long long lastPeerPort = 0;
};

std::map<long long, NetSocketEntry>& netSocketTable() {
    static std::map<long long, NetSocketEntry> table;
    return table;
}

long long nextNetSocketHandle = 1;

long long addNetSocket(int fd, bool udp) {
    long long handle = nextNetSocketHandle++;
    NetSocketEntry entry;
    entry.fd = fd;
    entry.udp = udp;
    netSocketTable()[handle] = entry;
    return handle;
}

NetSocketEntry* findNetSocket(long long handle) {
    auto it = netSocketTable().find(handle);
    if (it == netSocketTable().end()) return nullptr;
    return &it->second;
}

bool makeNonBlocking(int fd) {
    int flags = fcntl(fd, F_GETFL, 0);
    if (flags < 0) return false;
    return fcntl(fd, F_SETFL, flags | O_NONBLOCK) == 0;
}

bool remainingTimeout(long long timeoutMs, std::chrono::steady_clock::time_point start,
                      long long& remaining) {
    if (timeoutMs < 0) {
        remaining = -1;
        return true;
    }
    long long elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
                            std::chrono::steady_clock::now() - start)
                            .count();
    if (elapsed > timeoutMs) return false;
    remaining = timeoutMs - elapsed;
    return true;
}

// Returns a bitmask (1 read, 2 write, 4 error), 0 on timeout, -1 on error.
int waitSocket(int fd, long long timeoutMs, bool wantRead, bool wantWrite) {
    using Clock = std::chrono::steady_clock;
    auto start = Clock::now();
    for (;;) {
        long long remaining = -1;
        if (!remainingTimeout(timeoutMs, start, remaining)) return 0;
        pollfd pfd;
        pfd.fd = fd;
        pfd.events = 0;
        if (wantRead) pfd.events |= POLLIN;
        if (wantWrite) pfd.events |= POLLOUT;
        pfd.revents = 0;
        int pollTimeout = -1;
        if (remaining >= 0) {
            pollTimeout = remaining > 0x7FFFFFFFLL ? 0x7FFFFFFF : static_cast<int>(remaining);
        }
        int rc = ::poll(&pfd, 1, pollTimeout);
        if (rc < 0) {
            if (errno == EINTR) continue;
            return -1;
        }
        if (rc == 0) return 0;
        int mask = 0;
        if (wantRead && (pfd.revents & (POLLIN | POLLHUP))) mask |= 1;
        if (wantWrite && (pfd.revents & POLLOUT)) mask |= 2;
        if (pfd.revents & (POLLERR | POLLNVAL)) mask |= 4;
        if (mask == 0) return -1;
        return mask;
    }
}

struct AddrList {
    addrinfo* head = nullptr;
    ~AddrList() {
        if (head != nullptr) freeaddrinfo(head);
    }
};

bool resolveHost(const std::string& host, long long port, int socktype, bool passive,
                 AddrList& out) {
    addrinfo hints;
    std::memset(&hints, 0, sizeof(hints));
    hints.ai_socktype = socktype;
    hints.ai_family = (host.empty() && passive) ? AF_INET : AF_UNSPEC;
    hints.ai_flags = passive ? AI_PASSIVE : 0;
    std::string service = std::to_string(port);
    addrinfo* result = nullptr;
    int rc = getaddrinfo(host.empty() ? nullptr : host.c_str(), service.c_str(), &hints,
                         &result);
    if (rc != 0 || result == nullptr) return false;
    out.head = result;
    return true;
}

std::string addressToIp(const sockaddr* address) {
    socklen_t length = address->sa_family == AF_INET ? sizeof(sockaddr_in)
                                                     : sizeof(sockaddr_in6);
    char buffer[NI_MAXHOST];
    if (getnameinfo(address, length, buffer, sizeof(buffer), nullptr, 0, NI_NUMERICHOST) != 0) {
        return {};
    }
    return std::string(buffer);
}

long long portFromAddress(const sockaddr* address) {
    if (address->sa_family == AF_INET) {
        const auto* in = reinterpret_cast<const sockaddr_in*>(address);
        return ntohs(in->sin_port);
    }
    if (address->sa_family == AF_INET6) {
        const auto* in6 = reinterpret_cast<const sockaddr_in6*>(address);
        return ntohs(in6->sin6_port);
    }
    return 0;
}

}  // namespace

SysResult sysNetTcpConnect(const std::string& host, long long port, long long timeoutMs) {
    if (host.empty() || !isValidOsText(host) || port < 1 || port > 65535 || timeoutMs < -1) {
        return failResult(SystemStatus::InvalidArgument);
    }
    AddrList list;
    if (!resolveHost(host, port, SOCK_STREAM, false, list)) {
        return failResult(SystemStatus::NotFound);
    }
    bool sawTimeout = false;
    for (addrinfo* ai = list.head; ai != nullptr; ai = ai->ai_next) {
        if (ai->ai_family != AF_INET && ai->ai_family != AF_INET6) continue;
        int fd = socket(ai->ai_family, ai->ai_socktype, ai->ai_protocol);
        if (fd < 0) continue;
        if (!makeNonBlocking(fd)) {
            ::close(fd);
            continue;
        }
        bool connected = ::connect(fd, ai->ai_addr, ai->ai_addrlen) == 0;
        if (!connected) {
            if (errno == EINPROGRESS || errno == EWOULDBLOCK) {
                using Clock = std::chrono::steady_clock;
                auto start = Clock::now();
                for (;;) {
                    long long remaining = -1;
                    if (!remainingTimeout(timeoutMs, start, remaining)) {
                        sawTimeout = true;
                        break;
                    }
                    int ready = waitSocket(fd, remaining, false, true);
                    if (ready < 0) break;
                    if (ready == 0) {
                        sawTimeout = true;
                        break;
                    }
                    int soError = 0;
                    socklen_t len = sizeof(soError);
                    if (getsockopt(fd, SOL_SOCKET, SO_ERROR, &soError, &len) != 0) break;
                    if (soError == 0) connected = true;
                    break;
                }
            }
        }
        if (connected) {
            long long handle = addNetSocket(fd, false);
            return SysResult{handle, SystemStatus::Ok};
        }
        ::close(fd);
    }
    return failResult(sawTimeout ? SystemStatus::Timeout : SystemStatus::IoError);
}

SysResult sysNetTcpListen(const std::string& host, long long port, long long backlog) {
    if (!isValidOsText(host) || port < 0 || port > 65535 || backlog < 1 || backlog > 1000) {
        return failResult(SystemStatus::InvalidArgument);
    }
    AddrList list;
    if (!resolveHost(host, port, SOCK_STREAM, true, list)) {
        return failResult(SystemStatus::NotFound);
    }
    for (addrinfo* ai = list.head; ai != nullptr; ai = ai->ai_next) {
        if (ai->ai_family != AF_INET && ai->ai_family != AF_INET6) continue;
        int fd = socket(ai->ai_family, ai->ai_socktype, ai->ai_protocol);
        if (fd < 0) continue;
        int yes = 1;
        setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof(yes));
        if (!makeNonBlocking(fd)) {
            ::close(fd);
            continue;
        }
        if (bind(fd, ai->ai_addr, ai->ai_addrlen) == 0 &&
            listen(fd, static_cast<int>(backlog)) == 0) {
            long long handle = addNetSocket(fd, false);
            return SysResult{handle, SystemStatus::Ok};
        }
        ::close(fd);
    }
    return failResult(SystemStatus::IoError);
}

SysResult sysNetTcpAccept(long long listener, long long timeoutMs) {
    if (timeoutMs < -1) return failResult(SystemStatus::InvalidArgument);
    NetSocketEntry* entry = findNetSocket(listener);
    if (entry == nullptr) return failResult(SystemStatus::InvalidHandle);
    if (entry->udp) return failResult(SystemStatus::InvalidArgument);
    using Clock = std::chrono::steady_clock;
    auto start = Clock::now();
    for (;;) {
        long long remaining = -1;
        if (!remainingTimeout(timeoutMs, start, remaining)) {
            return failResult(SystemStatus::Timeout);
        }
        int ready = waitSocket(entry->fd, remaining, true, false);
        if (ready < 0) return failResult(SystemStatus::IoError);
        if (ready == 0) return failResult(SystemStatus::Timeout);
        sockaddr_storage from;
        socklen_t fromLen = sizeof(from);
        int client = accept(entry->fd, reinterpret_cast<sockaddr*>(&from), &fromLen);
        if (client < 0) {
            if (errno == EINTR || errno == EWOULDBLOCK || errno == EAGAIN) continue;
            return failResult(SystemStatus::IoError);
        }
        if (!makeNonBlocking(client)) {
            ::close(client);
            return failResult(SystemStatus::IoError);
        }
        long long handle = addNetSocket(client, false);
        return SysResult{handle, SystemStatus::Ok};
    }
}

SysResult sysNetTcpSend(long long handle, const std::string& data, long long timeoutMs) {
    if (timeoutMs < -1) return failResult(SystemStatus::InvalidArgument);
    NetSocketEntry* entry = findNetSocket(handle);
    if (entry == nullptr) return failResult(SystemStatus::InvalidHandle);
    if (entry->udp) return failResult(SystemStatus::InvalidArgument);
    if (data.empty()) return SysResult{0, SystemStatus::Ok};
    int sendFlags = 0;
#ifdef MSG_NOSIGNAL
    sendFlags = MSG_NOSIGNAL;
#endif
    using Clock = std::chrono::steady_clock;
    auto start = Clock::now();
    std::size_t total = 0;
    while (total < data.size()) {
        long long remaining = -1;
        if (!remainingTimeout(timeoutMs, start, remaining)) {
            return failResult(SystemStatus::Timeout);
        }
        int ready = waitSocket(entry->fd, remaining, false, true);
        if (ready < 0) return failResult(SystemStatus::IoError);
        if (ready == 0) return failResult(SystemStatus::Timeout);
        std::size_t chunk = data.size() - total;
        if (chunk > 0x7FFFFFFFULL) chunk = 0x7FFFFFFFULL;
        ssize_t sent = ::send(entry->fd, data.data() + total, chunk, sendFlags);
        if (sent < 0) {
            if (errno == EINTR || errno == EWOULDBLOCK || errno == EAGAIN) continue;
            return failResult(SystemStatus::IoError);
        }
        if (sent == 0) return failResult(SystemStatus::IoError);
        total += static_cast<std::size_t>(sent);
    }
    return SysResult{static_cast<long long>(total), SystemStatus::Ok};
}

TextResult sysNetTcpRecv(long long handle, unsigned long long maxBytes, long long timeoutMs) {
    if (maxBytes == 0 || maxBytes > kMaxReadSize || timeoutMs < -1) {
        return failText(SystemStatus::InvalidArgument);
    }
    NetSocketEntry* entry = findNetSocket(handle);
    if (entry == nullptr) return failText(SystemStatus::InvalidHandle);
    if (entry->udp) return failText(SystemStatus::InvalidArgument);
    using Clock = std::chrono::steady_clock;
    auto start = Clock::now();
    for (;;) {
        long long remaining = -1;
        if (!remainingTimeout(timeoutMs, start, remaining)) {
            return failText(SystemStatus::Timeout);
        }
        int ready = waitSocket(entry->fd, remaining, true, false);
        if (ready < 0) return failText(SystemStatus::IoError);
        if (ready == 0) return failText(SystemStatus::Timeout);
        std::string data(static_cast<std::size_t>(maxBytes), '\0');
        ssize_t got = recv(entry->fd, &data[0], static_cast<std::size_t>(maxBytes), 0);
        if (got < 0) {
            if (errno == EINTR || errno == EWOULDBLOCK || errno == EAGAIN) continue;
            return failText(SystemStatus::IoError);
        }
        if (got == 0) return TextResult{{}, SystemStatus::Ok};
        data.resize(static_cast<std::size_t>(got));
        return TextResult{data, SystemStatus::Ok};
    }
}

SysResult sysNetTcpShutdown(long long handle) {
    NetSocketEntry* entry = findNetSocket(handle);
    if (entry == nullptr) return failResult(SystemStatus::InvalidHandle);
    if (entry->udp) return failResult(SystemStatus::InvalidArgument);
    if (shutdown(entry->fd, SHUT_WR) != 0) return failResult(SystemStatus::IoError);
    return SysResult{0, SystemStatus::Ok};
}

SysResult sysNetWait(long long handle, long long timeoutMs, long long mode) {
    if (timeoutMs < -1 || mode < 1 || mode > 3) {
        return failResult(SystemStatus::InvalidArgument);
    }
    NetSocketEntry* entry = findNetSocket(handle);
    if (entry == nullptr) return failResult(SystemStatus::InvalidHandle);
    int ready = waitSocket(entry->fd, timeoutMs, (mode & 1) != 0, (mode & 2) != 0);
    if (ready < 0) return failResult(SystemStatus::IoError);
    return SysResult{static_cast<long long>(ready), SystemStatus::Ok};
}

SysResult sysNetUdpBind(const std::string& host, long long port) {
    if (!isValidOsText(host) || port < 0 || port > 65535) {
        return failResult(SystemStatus::InvalidArgument);
    }
    AddrList list;
    if (!resolveHost(host, port, SOCK_DGRAM, true, list)) {
        return failResult(SystemStatus::NotFound);
    }
    for (addrinfo* ai = list.head; ai != nullptr; ai = ai->ai_next) {
        if (ai->ai_family != AF_INET && ai->ai_family != AF_INET6) continue;
        int fd = socket(ai->ai_family, ai->ai_socktype, ai->ai_protocol);
        if (fd < 0) continue;
        if (!makeNonBlocking(fd)) {
            ::close(fd);
            continue;
        }
        if (bind(fd, ai->ai_addr, ai->ai_addrlen) == 0) {
            long long handle = addNetSocket(fd, true);
            return SysResult{handle, SystemStatus::Ok};
        }
        ::close(fd);
    }
    return failResult(SystemStatus::IoError);
}

SysResult sysNetUdpSend(long long handle, const std::string& host, long long port,
                        const std::string& data) {
    if (host.empty() || !isValidOsText(host) || port < 1 || port > 65535) {
        return failResult(SystemStatus::InvalidArgument);
    }
    NetSocketEntry* entry = findNetSocket(handle);
    if (entry == nullptr) return failResult(SystemStatus::InvalidHandle);
    if (!entry->udp) return failResult(SystemStatus::InvalidArgument);
    AddrList list;
    if (!resolveHost(host, port, SOCK_DGRAM, false, list)) {
        return failResult(SystemStatus::NotFound);
    }
    for (addrinfo* ai = list.head; ai != nullptr; ai = ai->ai_next) {
        if (ai->ai_family != AF_INET && ai->ai_family != AF_INET6) continue;
        ssize_t sent = sendto(entry->fd, data.data(), data.size(), 0, ai->ai_addr,
                              ai->ai_addrlen);
        if (sent >= 0) {
            return SysResult{static_cast<long long>(sent), SystemStatus::Ok};
        }
        if (errno == EWOULDBLOCK || errno == EAGAIN) {
            int ready = waitSocket(entry->fd, 5000, false, true);
            if (ready > 0) {
                sent = sendto(entry->fd, data.data(), data.size(), 0, ai->ai_addr,
                              ai->ai_addrlen);
                if (sent >= 0) {
                    return SysResult{static_cast<long long>(sent), SystemStatus::Ok};
                }
            }
        }
    }
    return failResult(SystemStatus::IoError);
}

TextResult sysNetUdpRecv(long long handle, unsigned long long maxBytes, long long timeoutMs) {
    if (maxBytes == 0 || maxBytes > kMaxReadSize || timeoutMs < -1) {
        return failText(SystemStatus::InvalidArgument);
    }
    NetSocketEntry* entry = findNetSocket(handle);
    if (entry == nullptr) return failText(SystemStatus::InvalidHandle);
    if (!entry->udp) return failText(SystemStatus::InvalidArgument);
    using Clock = std::chrono::steady_clock;
    auto start = Clock::now();
    for (;;) {
        long long remaining = -1;
        if (!remainingTimeout(timeoutMs, start, remaining)) {
            return failText(SystemStatus::Timeout);
        }
        int ready = waitSocket(entry->fd, remaining, true, false);
        if (ready < 0) return failText(SystemStatus::IoError);
        if (ready == 0) return failText(SystemStatus::Timeout);
        std::string data(static_cast<std::size_t>(maxBytes), '\0');
        sockaddr_storage from;
        socklen_t fromLen = sizeof(from);
        ssize_t got = recvfrom(entry->fd, &data[0], static_cast<std::size_t>(maxBytes), 0,
                               reinterpret_cast<sockaddr*>(&from), &fromLen);
        if (got < 0) {
            if (errno == EINTR || errno == EWOULDBLOCK || errno == EAGAIN) continue;
            return failText(SystemStatus::IoError);
        }
        if (got == 0) {
            data.clear();
        } else {
            data.resize(static_cast<std::size_t>(got));
        }
        entry->lastPeerIp = addressToIp(reinterpret_cast<const sockaddr*>(&from));
        entry->lastPeerPort = portFromAddress(reinterpret_cast<const sockaddr*>(&from));
        return TextResult{data, SystemStatus::Ok};
    }
}

TextResult sysNetLastPeerIp(long long handle) {
    NetSocketEntry* entry = findNetSocket(handle);
    if (entry == nullptr) return failText(SystemStatus::InvalidHandle);
    return TextResult{entry->lastPeerIp, SystemStatus::Ok};
}

SysResult sysNetLastPeerPort(long long handle) {
    NetSocketEntry* entry = findNetSocket(handle);
    if (entry == nullptr) return failResult(SystemStatus::InvalidHandle);
    return SysResult{entry->lastPeerPort, SystemStatus::Ok};
}

SysResult sysNetLocalPort(long long handle) {
    NetSocketEntry* entry = findNetSocket(handle);
    if (entry == nullptr) return failResult(SystemStatus::InvalidHandle);
    sockaddr_storage address;
    socklen_t length = sizeof(address);
    if (getsockname(entry->fd, reinterpret_cast<sockaddr*>(&address), &length) != 0) {
        return failResult(SystemStatus::IoError);
    }
    return SysResult{portFromAddress(reinterpret_cast<const sockaddr*>(&address)),
                     SystemStatus::Ok};
}

TextResult sysNetResolve(const std::string& host) {
    if (host.empty() || !isValidOsText(host)) return failText(SystemStatus::InvalidArgument);
    AddrList list;
    if (!resolveHost(host, 0, SOCK_STREAM, false, list)) {
        return failText(SystemStatus::NotFound);
    }
    for (addrinfo* ai = list.head; ai != nullptr; ai = ai->ai_next) {
        if (ai->ai_family != AF_INET && ai->ai_family != AF_INET6) continue;
        std::string ip = addressToIp(ai->ai_addr);
        if (!ip.empty()) return TextResult{ip, SystemStatus::Ok};
    }
    return failText(SystemStatus::NotFound);
}

SysResult sysNetClose(long long handle) {
    auto it = netSocketTable().find(handle);
    if (it == netSocketTable().end()) return failResult(SystemStatus::InvalidHandle);
    int fd = it->second.fd;
    netSocketTable().erase(it);
    if (fd >= 0) ::close(fd);
    return SysResult{0, SystemStatus::Ok};
}

namespace {

struct TerminalState {
    bool rawActive = false;
    bool atexitRegistered = false;
    termios savedModes;
};

TerminalState& terminalState() {
    static TerminalState state;
    return state;
}

bool writeAllFd(int fd, const char* data, std::size_t size, std::size_t& written) {
    written = 0;
    while (written < size) {
        ssize_t count = ::write(fd, data + written, size - written);
        if (count < 0) {
            if (errno == EINTR) continue;
            return false;
        }
        if (count == 0) return false;
        written += static_cast<std::size_t>(count);
    }
    return true;
}

void restoreTerminalAtExit() { sysTermRestore(); }

const char* const kTerminalRestoreSequence =
    "\x1b[0m\x1b[?1000l\x1b[?1006l\x1b[?2004l\x1b[?25h\x1b[?1049l";

}  // namespace

SysResult sysTermIsTty() {
    return SysResult{::isatty(STDIN_FILENO) && ::isatty(STDOUT_FILENO) ? 1LL : 0LL,
                     SystemStatus::Ok};
}

SysResult sysTermWidth() {
    winsize ws;
    std::memset(&ws, 0, sizeof(ws));
    if (::ioctl(STDOUT_FILENO, TIOCGWINSZ, &ws) == 0 && ws.ws_col > 0) {
        return SysResult{static_cast<long long>(ws.ws_col), SystemStatus::Ok};
    }
    std::memset(&ws, 0, sizeof(ws));
    if (::ioctl(STDIN_FILENO, TIOCGWINSZ, &ws) == 0 && ws.ws_col > 0) {
        return SysResult{static_cast<long long>(ws.ws_col), SystemStatus::Ok};
    }
    return SysResult{0, SystemStatus::Ok};
}

SysResult sysTermHeight() {
    winsize ws;
    std::memset(&ws, 0, sizeof(ws));
    if (::ioctl(STDOUT_FILENO, TIOCGWINSZ, &ws) == 0 && ws.ws_row > 0) {
        return SysResult{static_cast<long long>(ws.ws_row), SystemStatus::Ok};
    }
    std::memset(&ws, 0, sizeof(ws));
    if (::ioctl(STDIN_FILENO, TIOCGWINSZ, &ws) == 0 && ws.ws_row > 0) {
        return SysResult{static_cast<long long>(ws.ws_row), SystemStatus::Ok};
    }
    return SysResult{0, SystemStatus::Ok};
}

SysResult sysTermRawEnable() {
    TerminalState& state = terminalState();
    if (state.rawActive) return SysResult{0, SystemStatus::Ok};
    if (!::isatty(STDIN_FILENO)) {
        return SysResult{-1, SystemStatus::Unsupported};
    }
    if (::tcgetattr(STDIN_FILENO, &state.savedModes) != 0) {
        return SysResult{-1, SystemStatus::IoError};
    }
    termios raw = state.savedModes;
    raw.c_iflag &= ~static_cast<tcflag_t>(BRKINT | ICRNL | INPCK | ISTRIP | IXON);
    raw.c_oflag &= ~static_cast<tcflag_t>(OPOST);
    raw.c_cflag |= static_cast<tcflag_t>(CS8);
    raw.c_lflag &= ~static_cast<tcflag_t>(ECHO | ICANON | IEXTEN | ISIG);
    raw.c_cc[VMIN] = 0;
    raw.c_cc[VTIME] = 0;
    if (::tcsetattr(STDIN_FILENO, TCSAFLUSH, &raw) != 0) {
        return SysResult{-1, SystemStatus::IoError};
    }
    state.rawActive = true;
    if (!state.atexitRegistered) {
        state.atexitRegistered = true;
        std::atexit(restoreTerminalAtExit);
    }
    return SysResult{0, SystemStatus::Ok};
}

SysResult sysTermRawDisable() {
    TerminalState& state = terminalState();
    if (!state.rawActive) return SysResult{0, SystemStatus::Ok};
    if (::tcsetattr(STDIN_FILENO, TCSAFLUSH, &state.savedModes) != 0) {
        return SysResult{-1, SystemStatus::IoError};
    }
    state.rawActive = false;
    return SysResult{0, SystemStatus::Ok};
}

SysResult sysTermRestore() {
    TerminalState& state = terminalState();
    if (!state.rawActive) return SysResult{0, SystemStatus::Ok};
    if (::isatty(STDOUT_FILENO)) {
        std::size_t written = 0;
        writeAllFd(STDOUT_FILENO, kTerminalRestoreSequence,
                   std::strlen(kTerminalRestoreSequence), written);
    }
    return sysTermRawDisable();
}

TextResult sysTermRead(long long timeoutMs) {
    if (timeoutMs < -1 || timeoutMs > 3600000) {
        return failText(SystemStatus::InvalidArgument);
    }
    pollfd pfd;
    pfd.fd = STDIN_FILENO;
    pfd.events = POLLIN;
    pfd.revents = 0;
    int ready = 0;
    do {
        ready = ::poll(&pfd, 1, static_cast<int>(timeoutMs));
    } while (ready < 0 && errno == EINTR);
    if (ready == 0) return TextResult{"", SystemStatus::Ok};
    if (ready < 0) return failText(SystemStatus::IoError);
    if ((pfd.revents & (POLLIN | POLLHUP)) == 0) {
        if ((pfd.revents & POLLERR) != 0) return failText(SystemStatus::IoError);
        return TextResult{"", SystemStatus::Ok};
    }
    char buffer[4096];
    ssize_t count = 0;
    do {
        count = ::read(STDIN_FILENO, buffer, sizeof(buffer));
    } while (count < 0 && errno == EINTR);
    if (count < 0) {
        if (errno == EAGAIN || errno == EWOULDBLOCK) {
            return TextResult{"", SystemStatus::Ok};
        }
        return failText(SystemStatus::IoError);
    }
    if (count == 0) return TextResult{"", SystemStatus::Ok};
    return TextResult{std::string(buffer, static_cast<std::size_t>(count)),
                      SystemStatus::Ok};
}

SysResult sysTermWrite(const std::string& data) {
    if (!data.empty() && !isValidUtf8Bytes(data)) {
        return failResult(SystemStatus::InvalidArgument);
    }
    std::size_t written = 0;
    if (!data.empty() &&
        !writeAllFd(STDOUT_FILENO, data.data(), data.size(), written)) {
        return failResult(SystemStatus::IoError);
    }
    return SysResult{static_cast<long long>(written), SystemStatus::Ok};
}

}  // namespace platform
}  // namespace raha
