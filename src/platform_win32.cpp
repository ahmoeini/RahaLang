#include "platform.hpp"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>

#include <chrono>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <filesystem>
#include <map>
#include <mutex>
#include <string>
#include <vector>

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

bool utf8ToWide(const std::string& text, std::wstring& out) {
    if (text.empty()) {
        out.clear();
        return true;
    }
    int length = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(),
                                     static_cast<int>(text.size()), nullptr, 0);
    if (length <= 0) return false;
    out.resize(static_cast<std::size_t>(length));
    int written = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(),
                                      static_cast<int>(text.size()), &out[0], length);
    if (written != length) return false;
    return true;
}

bool wideToUtf8(const std::wstring& text, std::string& out) {
    if (text.empty()) {
        out.clear();
        return true;
    }
    int length = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, text.data(),
                                     static_cast<int>(text.size()), nullptr, 0, nullptr, nullptr);
    if (length <= 0) return false;
    out.resize(static_cast<std::size_t>(length));
    int written = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, text.data(),
                                      static_cast<int>(text.size()), &out[0], length, nullptr,
                                      nullptr);
    if (written != length) return false;
    return true;
}

SysResult failResult(SystemStatus status) { return SysResult{-1, status}; }
TextResult failText(SystemStatus status) { return TextResult{{}, status}; }

struct FileEntry {
    HANDLE handle = INVALID_HANDLE_VALUE;
    std::string path;
};

std::map<long long, FileEntry>& fileTable() {
    static std::map<long long, FileEntry> table;
    return table;
}

long long nextFileHandle = 1;

struct ProcessEntry {
    HANDLE process = nullptr;
    bool waited = false;
};

std::map<long long, ProcessEntry>& processTable() {
    static std::map<long long, ProcessEntry> table;
    return table;
}

long long nextProcessHandle = 1;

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
    HWND hwnd = nullptr;
    int width = 0;
    int height = 0;
    bool shouldClose = false;

    HDC memoryDC = nullptr;
    HBITMAP backbuffer = nullptr;
    HGDIOBJ oldBitmap = nullptr;

    std::map<int, HFONT> fonts;
    std::deque<GuiEvent> events;
    GuiEvent lastEvent;
};

std::map<long long, WindowEntry>& windowTable() {
    static std::map<long long, WindowEntry> table;
    return table;
}

long long nextWindowHandle = 1;
bool windowClassRegistered = false;

const wchar_t* const kWindowClassName = L"RahaWindowClass";

void releaseBackbuffer(WindowEntry& entry) {
    if (entry.memoryDC != nullptr && entry.oldBitmap != nullptr) {
        SelectObject(entry.memoryDC, entry.oldBitmap);
        entry.oldBitmap = nullptr;
    }
    if (entry.backbuffer != nullptr) {
        DeleteObject(entry.backbuffer);
        entry.backbuffer = nullptr;
    }
    if (entry.memoryDC != nullptr) {
        DeleteDC(entry.memoryDC);
        entry.memoryDC = nullptr;
    }
}

bool createBackbuffer(WindowEntry& entry, int width, int height) {
    releaseBackbuffer(entry);
    if (width <= 0 || height <= 0) return false;

    entry.memoryDC = CreateCompatibleDC(nullptr);
    if (entry.memoryDC == nullptr) return false;

    BITMAPINFO bmi;
    ZeroMemory(&bmi, sizeof(bmi));
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = width;
    bmi.bmiHeader.biHeight = -height;
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    void* bits = nullptr;
    entry.backbuffer =
        CreateDIBSection(entry.memoryDC, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (entry.backbuffer == nullptr) {
        DeleteDC(entry.memoryDC);
        entry.memoryDC = nullptr;
        return false;
    }
    entry.oldBitmap = SelectObject(entry.memoryDC, entry.backbuffer);
    if (entry.oldBitmap == nullptr || entry.oldBitmap == HGDI_ERROR) {
        entry.oldBitmap = nullptr;
        DeleteObject(entry.backbuffer);
        entry.backbuffer = nullptr;
        DeleteDC(entry.memoryDC);
        entry.memoryDC = nullptr;
        return false;
    }
    return true;
}

COLORREF toColorRef(long long color) {
    unsigned long long c = static_cast<unsigned long long>(color) & 0xFFFFFFULL;
    return RGB(static_cast<BYTE>((c >> 16) & 0xFF), static_cast<BYTE>((c >> 8) & 0xFF),
               static_cast<BYTE>(c & 0xFF));
}

WindowEntry* windowEntryFor(long long handle) {
    auto& table = windowTable();
    auto it = table.find(handle);
    if (it == table.end()) return nullptr;
    return &it->second;
}

WindowEntry* windowEntryForHwnd(HWND hwnd) {
    if (hwnd == nullptr) return nullptr;
    LONG_PTR handle = GetWindowLongPtrW(hwnd, GWLP_USERDATA);
    if (handle <= 0) return nullptr;
    WindowEntry* entry = windowEntryFor(static_cast<long long>(handle));
    if (entry == nullptr || entry->hwnd != hwnd) return nullptr;
    return entry;
}

void pushEvent(WindowEntry& entry, const GuiEvent& event) { entry.events.push_back(event); }

long long mouseCoordX(LPARAM lParam) { return static_cast<short>(LOWORD(lParam)); }
long long mouseCoordY(LPARAM lParam) { return static_cast<short>(HIWORD(lParam)); }

void pushMouseButtonEvent(WindowEntry& entry, long long type, int button, LPARAM lParam) {
    GuiEvent event;
    event.type = type;
    event.button = button;
    event.x = mouseCoordX(lParam);
    event.y = mouseCoordY(lParam);
    pushEvent(entry, event);
}

LRESULT CALLBACK windowProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (msg == WM_NCCREATE) {
        auto* create = reinterpret_cast<CREATESTRUCTW*>(lParam);
        LONG_PTR handle = reinterpret_cast<LONG_PTR>(create->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, handle);
        WindowEntry* entry = windowEntryFor(static_cast<long long>(handle));
        if (entry != nullptr) entry->hwnd = hwnd;
        return TRUE;
    }

    WindowEntry* entry = windowEntryForHwnd(hwnd);
    switch (msg) {
        case WM_CLOSE:
            if (entry != nullptr) {
                entry->shouldClose = true;
                GuiEvent event;
                event.type = kGuiEventQuit;
                pushEvent(*entry, event);
                ShowWindow(hwnd, SW_HIDE);
            }
            return 0;
        case WM_SIZE:
            if (entry != nullptr && wParam != SIZE_MINIMIZED) {
                int width = static_cast<int>(LOWORD(lParam));
                int height = static_cast<int>(HIWORD(lParam));
                if (width > 0 && height > 0) {
                    entry->width = width;
                    entry->height = height;
                    if (entry->memoryDC != nullptr) {
                        createBackbuffer(*entry, width, height);
                        GuiEvent event;
                        event.type = kGuiEventResize;
                        event.width = width;
                        event.height = height;
                        pushEvent(*entry, event);
                    }
                }
            }
            return 0;
        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC dc = BeginPaint(hwnd, &ps);
            if (entry != nullptr && entry->memoryDC != nullptr && entry->width > 0 &&
                entry->height > 0) {
                BitBlt(dc, 0, 0, entry->width, entry->height, entry->memoryDC, 0, 0, SRCCOPY);
            }
            EndPaint(hwnd, &ps);
            return 0;
        }
        case WM_KEYDOWN:
        case WM_KEYUP:
            if (entry != nullptr) {
                GuiEvent event;
                event.type = msg == WM_KEYDOWN ? kGuiEventKeyDown : kGuiEventKeyUp;
                event.key = static_cast<long long>(wParam);
                pushEvent(*entry, event);
            }
            return 0;
        case WM_MOUSEMOVE:
            if (entry != nullptr) {
                GuiEvent event;
                event.type = kGuiEventMouseMove;
                event.x = mouseCoordX(lParam);
                event.y = mouseCoordY(lParam);
                pushEvent(*entry, event);
            }
            return 0;
        case WM_LBUTTONDOWN:
            if (entry != nullptr) pushMouseButtonEvent(*entry, kGuiEventMouseDown, 1, lParam);
            return 0;
        case WM_RBUTTONDOWN:
            if (entry != nullptr) pushMouseButtonEvent(*entry, kGuiEventMouseDown, 2, lParam);
            return 0;
        case WM_MBUTTONDOWN:
            if (entry != nullptr) pushMouseButtonEvent(*entry, kGuiEventMouseDown, 3, lParam);
            return 0;
        case WM_LBUTTONUP:
            if (entry != nullptr) pushMouseButtonEvent(*entry, kGuiEventMouseUp, 1, lParam);
            return 0;
        case WM_RBUTTONUP:
            if (entry != nullptr) pushMouseButtonEvent(*entry, kGuiEventMouseUp, 2, lParam);
            return 0;
        case WM_MBUTTONUP:
            if (entry != nullptr) pushMouseButtonEvent(*entry, kGuiEventMouseUp, 3, lParam);
            return 0;
        case WM_DESTROY:
            if (entry != nullptr) {
                entry->hwnd = nullptr;
                if (!entry->shouldClose) {
                    entry->shouldClose = true;
                    GuiEvent event;
                    event.type = kGuiEventQuit;
                    pushEvent(*entry, event);
                }
            }
            return 0;
        default:
            break;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

bool ensureWindowClassRegistered() {
    if (windowClassRegistered) return true;
    WNDCLASSEXW wc;
    ZeroMemory(&wc, sizeof(wc));
    wc.cbSize = sizeof(wc);
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = windowProc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.hCursor = LoadCursorW(nullptr, reinterpret_cast<LPCWSTR>(IDC_ARROW));
    wc.hbrBackground = nullptr;
    wc.lpszClassName = kWindowClassName;
    if (RegisterClassExW(&wc) == 0) {
        DWORD err = GetLastError();
        if (err != ERROR_CLASS_ALREADY_EXISTS) return false;
    }
    windowClassRegistered = true;
    return true;
}

bool pumpOneMessage() {
    MSG msg;
    if (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE) == 0) return false;
    if (msg.message == WM_QUIT) return false;
    TranslateMessage(&msg);
    DispatchMessageW(&msg);
    return true;
}

bool popEvent(WindowEntry& entry, long long& typeOut) {
    if (entry.events.empty()) return false;
    entry.lastEvent = entry.events.front();
    entry.events.pop_front();
    typeOut = entry.lastEvent.type;
    return true;
}

bool createShellProcess(const std::string& command, PROCESS_INFORMATION& pi) {
    std::wstring wideCommand;
    if (!utf8ToWide(command, wideCommand)) return false;
    if (wideCommand.empty()) return false;

    std::wstring shell = L"cmd.exe";
    wchar_t comspec[MAX_PATH];
    DWORD got = GetEnvironmentVariableW(L"ComSpec", comspec, MAX_PATH);
    if (got > 0 && got < MAX_PATH) shell.assign(comspec, got);

    std::wstring commandLine = L"\"" + shell + L"\" /D /S /C \"" + wideCommand + L"\"";
    std::vector<wchar_t> mutableLine(commandLine.begin(), commandLine.end());
    mutableLine.push_back(L'\0');

    STARTUPINFOW si;
    ZeroMemory(&si, sizeof(si));
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
    si.hStdOutput = GetStdHandle(STD_OUTPUT_HANDLE);
    si.hStdError = GetStdHandle(STD_ERROR_HANDLE);

    ZeroMemory(&pi, sizeof(pi));
    BOOL created = CreateProcessW(
        nullptr, mutableLine.data(), nullptr, nullptr, TRUE,
        CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi);
    return created != 0;
}

}  // namespace

void initializeConsole() {
    SetConsoleOutputCP(CP_UTF8);
}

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
    std::wstring widePath;
    if (!utf8ToWide(path, widePath)) return failResult(SystemStatus::InvalidArgument);

    DWORD desired = 0;
    DWORD disposition = 0;
    if (mode == "r") {
        desired = GENERIC_READ;
        disposition = OPEN_EXISTING;
    } else if (mode == "w") {
        desired = GENERIC_WRITE;
        disposition = CREATE_ALWAYS;
    } else {
        desired = FILE_APPEND_DATA | FILE_WRITE_DATA;
        disposition = OPEN_ALWAYS;
    }

    HANDLE handle = CreateFileW(widePath.c_str(), desired, FILE_SHARE_READ | FILE_SHARE_WRITE,
                                nullptr, disposition, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (handle == INVALID_HANDLE_VALUE) {
        DWORD error = GetLastError();
        if (error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND) {
            return failResult(SystemStatus::NotFound);
        }
        if (error == ERROR_ACCESS_DENIED) return failResult(SystemStatus::PermissionDenied);
        return failResult(SystemStatus::IoError);
    }
    if (mode == "a") {
        LARGE_INTEGER zero;
        zero.QuadPart = 0;
        SetFilePointerEx(handle, zero, nullptr, FILE_END);
    }
    long long id = nextFileHandle++;
    FileEntry entry;
    entry.handle = handle;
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
    DWORD read = 0;
    DWORD remaining = static_cast<DWORD>(size);
    char* ptr = &data[0];
    std::size_t total = 0;
    while (remaining > 0) {
        if (!ReadFile(it->second.handle, ptr, remaining, &read, nullptr)) {
            DWORD error = GetLastError();
            if (error == ERROR_HANDLE_EOF) {
                data.resize(total);
                return TextResult{data, SystemStatus::Ok};
            }
            return failText(SystemStatus::IoError);
        }
        if (read == 0) break;
        total += read;
        ptr += read;
        remaining -= read;
    }
    data.resize(total);
    return TextResult{data, SystemStatus::Ok};
}

SysResult sysWrite(long long handleId, const std::string& data) {
    auto it = fileTable().find(handleId);
    if (it == fileTable().end()) return failResult(SystemStatus::InvalidHandle);
    const char* ptr = data.data();
    std::size_t remaining = data.size();
    while (remaining > 0) {
        DWORD chunk = remaining > 0x7FFFFFFFULL ? 0x7FFFFFFFUL
                                                : static_cast<DWORD>(remaining);
        DWORD written = 0;
        if (!WriteFile(it->second.handle, ptr, chunk, &written, nullptr)) {
            return failResult(SystemStatus::IoError);
        }
        ptr += written;
        remaining -= written;
        if (written == 0) return failResult(SystemStatus::IoError);
    }
    return SysResult{static_cast<long long>(data.size()), SystemStatus::Ok};
}

SysResult sysClose(long long handleId) {
    auto it = fileTable().find(handleId);
    if (it == fileTable().end()) return failResult(SystemStatus::InvalidHandle);
    BOOL closed = CloseHandle(it->second.handle);
    fileTable().erase(it);
    if (!closed) return failResult(SystemStatus::IoError);
    return SysResult{0, SystemStatus::Ok};
}

SysResult sysFileExists(const std::string& path) {
    if (path.empty() || !isValidOsText(path)) return failResult(SystemStatus::InvalidArgument);
    std::wstring widePath;
    if (!utf8ToWide(path, widePath)) return failResult(SystemStatus::InvalidArgument);
    DWORD attrs = GetFileAttributesW(widePath.c_str());
    return SysResult{attrs == INVALID_FILE_ATTRIBUTES ? 0LL : 1LL, SystemStatus::Ok};
}

SysResult sysFileSize(const std::string& path) {
    if (path.empty() || !isValidOsText(path)) return failResult(SystemStatus::InvalidArgument);
    std::wstring widePath;
    if (!utf8ToWide(path, widePath)) return failResult(SystemStatus::InvalidArgument);
    WIN32_FILE_ATTRIBUTE_DATA data;
    if (!GetFileAttributesExW(widePath.c_str(), GetFileExInfoStandard, &data)) {
        DWORD error = GetLastError();
        if (error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND) {
            return failResult(SystemStatus::NotFound);
        }
        if (error == ERROR_ACCESS_DENIED) return failResult(SystemStatus::PermissionDenied);
        return failResult(SystemStatus::IoError);
    }
    if (data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
        return failResult(SystemStatus::InvalidArgument);
    }
    ULARGE_INTEGER size;
    size.LowPart = data.nFileSizeLow;
    size.HighPart = data.nFileSizeHigh;
    return SysResult{static_cast<long long>(size.QuadPart), SystemStatus::Ok};
}

SysResult sysMkdir(const std::string& path) {
    if (path.empty() || !isValidOsText(path)) return failResult(SystemStatus::InvalidArgument);
    std::wstring widePath;
    if (!utf8ToWide(path, widePath)) return failResult(SystemStatus::InvalidArgument);
    std::error_code ec;
    std::filesystem::create_directories(std::filesystem::path(widePath), ec);
    if (ec) return failResult(SystemStatus::IoError);
    std::error_code statusEc;
    if (!std::filesystem::is_directory(std::filesystem::path(widePath), statusEc)) {
        return failResult(SystemStatus::IoError);
    }
    return SysResult{0, SystemStatus::Ok};
}

SysResult sysRemove(const std::string& path) {
    if (path.empty() || !isValidOsText(path)) return failResult(SystemStatus::InvalidArgument);
    std::wstring widePath;
    if (!utf8ToWide(path, widePath)) return failResult(SystemStatus::InvalidArgument);
    std::error_code ec;
    std::uintmax_t removed = std::filesystem::remove_all(std::filesystem::path(widePath), ec);
    if (ec) return failResult(SystemStatus::IoError);
    return SysResult{static_cast<long long>(removed), SystemStatus::Ok};
}

SysResult sysExec(const std::string& command) {
    if (command.empty() || !isValidOsText(command)) {
        return failResult(SystemStatus::InvalidArgument);
    }
    PROCESS_INFORMATION pi;
    if (!createShellProcess(command, pi)) return failResult(SystemStatus::IoError);
    WaitForSingleObject(pi.hProcess, INFINITE);
    DWORD code = static_cast<DWORD>(-1);
    if (!GetExitCodeProcess(pi.hProcess, &code)) code = static_cast<DWORD>(-1);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return SysResult{static_cast<long long>(code), SystemStatus::Ok};
}

SysResult sysSpawn(const std::string& command) {
    if (command.empty() || !isValidOsText(command)) {
        return failResult(SystemStatus::InvalidArgument);
    }
    PROCESS_INFORMATION pi;
    if (!createShellProcess(command, pi)) return failResult(SystemStatus::IoError);
    CloseHandle(pi.hThread);
    long long id = nextProcessHandle++;
    ProcessEntry entry;
    entry.process = pi.hProcess;
    processTable()[id] = entry;
    return SysResult{id, SystemStatus::Ok};
}

SysResult sysWait(long long handleId) {
    auto it = processTable().find(handleId);
    if (it == processTable().end()) return failResult(SystemStatus::InvalidHandle);
    WaitForSingleObject(it->second.process, INFINITE);
    DWORD code = static_cast<DWORD>(-1);
    if (!GetExitCodeProcess(it->second.process, &code)) code = static_cast<DWORD>(-1);
    CloseHandle(it->second.process);
    processTable().erase(it);
    return SysResult{static_cast<long long>(code), SystemStatus::Ok};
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
    Sleep(static_cast<DWORD>(milliseconds));
    return SysResult{0, SystemStatus::Ok};
}

TextResult sysGetEnv(const std::string& name) {
    if (name.empty() || !isValidOsText(name) || name.find('=') != std::string::npos) {
        return failText(SystemStatus::InvalidArgument);
    }
    std::wstring wideName;
    if (!utf8ToWide(name, wideName)) return failText(SystemStatus::InvalidArgument);
    DWORD needed = GetEnvironmentVariableW(wideName.c_str(), nullptr, 0);
    if (needed == 0) {
        if (GetLastError() == ERROR_ENVVAR_NOT_FOUND) {
            return TextResult{{}, SystemStatus::Ok};
        }
        return TextResult{{}, SystemStatus::Ok};
    }
    std::wstring wideValue(needed, L'\0');
    DWORD written = GetEnvironmentVariableW(wideName.c_str(), &wideValue[0], needed);
    if (written == 0) return TextResult{{}, SystemStatus::Ok};
    wideValue.resize(written);
    std::string value;
    if (!wideToUtf8(wideValue, value)) return failText(SystemStatus::IoError);
    return TextResult{value, SystemStatus::Ok};
}

SysResult sysSetEnv(const std::string& name, const std::string& value) {
    if (name.empty() || !isValidOsText(name) || name.find('=') != std::string::npos ||
        !isValidOsText(value)) {
        return failResult(SystemStatus::InvalidArgument);
    }
    std::wstring wideName;
    std::wstring wideValue;
    if (!utf8ToWide(name, wideName) || !utf8ToWide(value, wideValue)) {
        return failResult(SystemStatus::InvalidArgument);
    }
    if (!SetEnvironmentVariableW(wideName.c_str(), wideValue.c_str())) {
        return failResult(SystemStatus::IoError);
    }
    return SysResult{0, SystemStatus::Ok};
}

SysResult sysCreateWindow(const std::string& title, long long width, long long height) {
    if (!isValidOsText(title) || width < 1 || width > 10000 || height < 1 || height > 10000) {
        return failResult(SystemStatus::InvalidArgument);
    }
    std::wstring wideTitle;
    if (!utf8ToWide(title, wideTitle)) return failResult(SystemStatus::InvalidArgument);
    if (!ensureWindowClassRegistered()) return failResult(SystemStatus::IoError);

    long long handle = nextWindowHandle++;
    WindowEntry entry;
    entry.width = static_cast<int>(width);
    entry.height = static_cast<int>(height);
    windowTable()[handle] = entry;

    HWND hwnd = CreateWindowExW(
        0, kWindowClassName, wideTitle.c_str(), WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, CW_USEDEFAULT,
        static_cast<int>(width), static_cast<int>(height), nullptr, nullptr,
        GetModuleHandleW(nullptr), reinterpret_cast<LPVOID>(static_cast<LONG_PTR>(handle)));
    if (hwnd == nullptr) {
        windowTable().erase(handle);
        return failResult(SystemStatus::IoError);
    }

    WindowEntry* created = windowEntryFor(handle);
    if (created == nullptr) {
        DestroyWindow(hwnd);
        return failResult(SystemStatus::IoError);
    }
    created->hwnd = hwnd;
    RECT rect;
    if (GetClientRect(hwnd, &rect)) {
        int clientWidth = rect.right - rect.left;
        int clientHeight = rect.bottom - rect.top;
        if (clientWidth > 0 && clientHeight > 0) {
            created->width = clientWidth;
            created->height = clientHeight;
        }
    }
    if (!createBackbuffer(*created, created->width, created->height)) {
        DestroyWindow(hwnd);
        windowTable().erase(handle);
        return failResult(SystemStatus::IoError);
    }
    return SysResult{handle, SystemStatus::Ok};
}

SysResult sysShowWindow(long long window) {
    WindowEntry* entry = windowEntryFor(window);
    if (entry == nullptr || entry->hwnd == nullptr) {
        return failResult(SystemStatus::InvalidHandle);
    }
    ShowWindow(entry->hwnd, SW_SHOW);
    UpdateWindow(entry->hwnd);
    return SysResult{0, SystemStatus::Ok};
}

SysResult sysDestroyWindow(long long window) {
    WindowEntry* entry = windowEntryFor(window);
    if (entry == nullptr) return failResult(SystemStatus::InvalidHandle);
    HWND hwnd = entry->hwnd;
    for (auto& fontEntry : entry->fonts) {
        if (fontEntry.second != nullptr) DeleteObject(fontEntry.second);
    }
    entry->fonts.clear();
    releaseBackbuffer(*entry);
    if (hwnd != nullptr) DestroyWindow(hwnd);
    windowTable().erase(window);
    return SysResult{0, SystemStatus::Ok};
}

SysResult sysPollEvent(long long window, long long timeoutMs) {
    WindowEntry* entry = windowEntryFor(window);
    if (entry == nullptr) return failResult(SystemStatus::InvalidHandle);
    if (timeoutMs < 0 || timeoutMs > 2147483647LL) {
        return failResult(SystemStatus::InvalidArgument);
    }

    long long type = kGuiEventNone;
    if (popEvent(*entry, type)) return SysResult{type, SystemStatus::Ok};

    if (timeoutMs == 0) {
        while (pumpOneMessage()) {
            if (popEvent(*entry, type)) return SysResult{type, SystemStatus::Ok};
        }
    } else {
        auto deadline = std::chrono::steady_clock::now() +
                        std::chrono::milliseconds(static_cast<long long>(timeoutMs));
        while (true) {
            if (pumpOneMessage() && popEvent(*entry, type)) {
                return SysResult{type, SystemStatus::Ok};
            }
            if (std::chrono::steady_clock::now() >= deadline) break;
            Sleep(1);
        }
    }

    if (popEvent(*entry, type)) return SysResult{type, SystemStatus::Ok};
    return SysResult{kGuiEventNone, SystemStatus::Ok};
}

SysResult sysWindowShouldClose(long long window) {
    WindowEntry* entry = windowEntryFor(window);
    if (entry == nullptr) return failResult(SystemStatus::InvalidHandle);
    return SysResult{entry->shouldClose || entry->hwnd == nullptr ? 1 : 0, SystemStatus::Ok};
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
    WindowEntry* entry = windowEntryFor(window);
    if (entry == nullptr) return failResult(SystemStatus::InvalidHandle);
    if (color < 0 || color > 0xFFFFFFLL) return failResult(SystemStatus::InvalidArgument);
    if (entry->memoryDC == nullptr || entry->width <= 0 || entry->height <= 0) {
        return failResult(SystemStatus::IoError);
    }
    RECT rect;
    rect.left = 0;
    rect.top = 0;
    rect.right = entry->width;
    rect.bottom = entry->height;
    HBRUSH brush = CreateSolidBrush(toColorRef(color));
    if (brush == nullptr) return failResult(SystemStatus::IoError);
    FillRect(entry->memoryDC, &rect, brush);
    DeleteObject(brush);
    return SysResult{0, SystemStatus::Ok};
}

SysResult sysFillRect(long long window, long long x, long long y, long long width,
                      long long height, long long color) {
    WindowEntry* entry = windowEntryFor(window);
    if (entry == nullptr) return failResult(SystemStatus::InvalidHandle);
    if (color < 0 || color > 0xFFFFFFLL || width < 0 || height < 0) {
        return failResult(SystemStatus::InvalidArgument);
    }
    if (entry->memoryDC == nullptr) return failResult(SystemStatus::IoError);
    RECT rect;
    rect.left = static_cast<LONG>(x);
    rect.top = static_cast<LONG>(y);
    rect.right = static_cast<LONG>(x + width);
    rect.bottom = static_cast<LONG>(y + height);
    HBRUSH brush = CreateSolidBrush(toColorRef(color));
    if (brush == nullptr) return failResult(SystemStatus::IoError);
    FillRect(entry->memoryDC, &rect, brush);
    DeleteObject(brush);
    return SysResult{0, SystemStatus::Ok};
}

SysResult sysDrawText(long long window, long long x, long long y, const std::string& text,
                      long long size, long long color) {
    WindowEntry* entry = windowEntryFor(window);
    if (entry == nullptr) return failResult(SystemStatus::InvalidHandle);
    if (!isValidOsText(text) || size < 1 || size > 1000 || color < 0 || color > 0xFFFFFFLL) {
        return failResult(SystemStatus::InvalidArgument);
    }
    if (entry->memoryDC == nullptr) return failResult(SystemStatus::IoError);
    if (text.empty()) return SysResult{0, SystemStatus::Ok};

    std::wstring wideText;
    if (!utf8ToWide(text, wideText)) return failResult(SystemStatus::InvalidArgument);

    int fontKey = static_cast<int>(size);
    auto fontIt = entry->fonts.find(fontKey);
    HFONT font = nullptr;
    if (fontIt == entry->fonts.end()) {
        font = CreateFontW(-fontKey, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                           OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                           DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
        if (font == nullptr) return failResult(SystemStatus::IoError);
        entry->fonts[fontKey] = font;
    } else {
        font = fontIt->second;
    }

    HGDIOBJ oldFont = SelectObject(entry->memoryDC, font);
    int oldMode = SetBkMode(entry->memoryDC, TRANSPARENT);
    COLORREF oldColor = SetTextColor(entry->memoryDC, toColorRef(color));
    TextOutW(entry->memoryDC, static_cast<int>(x), static_cast<int>(y), wideText.c_str(),
             static_cast<int>(wideText.size()));
    SetTextColor(entry->memoryDC, oldColor);
    SetBkMode(entry->memoryDC, oldMode);
    if (oldFont != nullptr && oldFont != HGDI_ERROR) SelectObject(entry->memoryDC, oldFont);
    return SysResult{0, SystemStatus::Ok};
}

SysResult sysEndFrame(long long window) {
    WindowEntry* entry = windowEntryFor(window);
    if (entry == nullptr) return failResult(SystemStatus::InvalidHandle);
    if (entry->hwnd == nullptr || entry->memoryDC == nullptr) {
        return failResult(SystemStatus::IoError);
    }
    HDC dc = GetDC(entry->hwnd);
    if (dc == nullptr) return failResult(SystemStatus::IoError);
    BitBlt(dc, 0, 0, entry->width, entry->height, entry->memoryDC, 0, 0, SRCCOPY);
    ReleaseDC(entry->hwnd, dc);
    return SysResult{0, SystemStatus::Ok};
}

namespace {

struct LibSymbolEntry {
    long long library = 0;
    FARPROC address = nullptr;
};

std::map<long long, HMODULE>& libraryHandles() {
    static std::map<long long, HMODULE> handles;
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
    std::wstring widePath;
    if (!utf8ToWide(path, widePath)) {
        return failResult(SystemStatus::InvalidArgument);
    }
    HMODULE module = LoadLibraryW(widePath.c_str());
    if (module == nullptr) {
        return failResult(SystemStatus::NotFound);
    }
    long long handle = nextLibraryId();
    libraryHandles()[handle] = module;
    return SysResult{handle, SystemStatus::Ok};
}

SysResult sysLibSymbol(long long library, const std::string& name) {
    auto it = libraryHandles().find(library);
    if (it == libraryHandles().end()) {
        return failResult(SystemStatus::InvalidHandle);
    }
    if (name.empty() || !isValidOsText(name)) {
        return failResult(SystemStatus::InvalidArgument);
    }
    FARPROC address = GetProcAddress(it->second, name.c_str());
    if (address == nullptr) {
        return failResult(SystemStatus::NotFound);
    }
    long long handle = nextSymbolId();
    librarySymbols()[handle] = LibSymbolEntry{library, address};
    return SysResult{handle, SystemStatus::Ok};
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
    static_assert(sizeof(fn) == sizeof(FARPROC), "unexpected function pointer size");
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
    FreeLibrary(it->second);
    libraryHandles().erase(it);
    return SysResult{0, SystemStatus::Ok};
}

namespace {

bool ensureWinsock() {
    static std::once_flag flag;
    static bool ok = false;
    std::call_once(flag, []() {
        WSADATA data;
        ok = WSAStartup(MAKEWORD(2, 2), &data) == 0;
    });
    return ok;
}

struct NetSocketEntry {
    SOCKET sock = INVALID_SOCKET;
    bool udp = false;
    std::string lastPeerIp;
    long long lastPeerPort = 0;
};

std::map<long long, NetSocketEntry>& netSocketTable() {
    static std::map<long long, NetSocketEntry> table;
    return table;
}

long long nextNetSocketHandle = 1;

long long addNetSocket(SOCKET sock, bool udp) {
    long long handle = nextNetSocketHandle++;
    NetSocketEntry entry;
    entry.sock = sock;
    entry.udp = udp;
    netSocketTable()[handle] = entry;
    return handle;
}

NetSocketEntry* findNetSocket(long long handle) {
    auto it = netSocketTable().find(handle);
    if (it == netSocketTable().end()) return nullptr;
    return &it->second;
}

bool makeNonBlocking(SOCKET sock) {
    u_long mode = 1;
    return ioctlsocket(sock, FIONBIO, &mode) == 0;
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

// Returns a bitmask (1 read, 2 write, 4 exception), 0 on timeout, -1 on error.
int waitSocket(SOCKET sock, long long timeoutMs, bool wantRead, bool wantWrite) {
    using Clock = std::chrono::steady_clock;
    auto start = Clock::now();
    for (;;) {
        long long remaining = -1;
        if (!remainingTimeout(timeoutMs, start, remaining)) return 0;
        fd_set readSet;
        fd_set writeSet;
        fd_set exceptSet;
        FD_ZERO(&readSet);
        FD_ZERO(&writeSet);
        FD_ZERO(&exceptSet);
        if (wantRead) FD_SET(sock, &readSet);
        if (wantWrite) FD_SET(sock, &writeSet);
        FD_SET(sock, &exceptSet);
        timeval tv;
        timeval* tvp = nullptr;
        if (remaining >= 0) {
            tv.tv_sec = static_cast<long>(remaining / 1000);
            tv.tv_usec = static_cast<long>((remaining % 1000) * 1000);
            tvp = &tv;
        }
        int rc = select(0, wantRead ? &readSet : nullptr, wantWrite ? &writeSet : nullptr,
                        &exceptSet, tvp);
        if (rc == SOCKET_ERROR) {
            int error = WSAGetLastError();
            if (error == WSAEINTR) continue;
            return -1;
        }
        if (rc == 0) {
            if (timeoutMs == 0 || remaining == 0) return 0;
            continue;
        }
        int mask = 0;
        if (wantRead && FD_ISSET(sock, &readSet)) mask |= 1;
        if (wantWrite && FD_ISSET(sock, &writeSet)) mask |= 2;
        if (FD_ISSET(sock, &exceptSet)) mask |= 4;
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
    if (!ensureWinsock()) return failResult(SystemStatus::IoError);
    AddrList list;
    if (!resolveHost(host, port, SOCK_STREAM, false, list)) {
        return failResult(SystemStatus::NotFound);
    }
    bool sawTimeout = false;
    for (addrinfo* ai = list.head; ai != nullptr; ai = ai->ai_next) {
        if (ai->ai_family != AF_INET && ai->ai_family != AF_INET6) continue;
        SOCKET sock = socket(ai->ai_family, ai->ai_socktype, ai->ai_protocol);
        if (sock == INVALID_SOCKET) continue;
        if (!makeNonBlocking(sock)) {
            closesocket(sock);
            continue;
        }
        bool connected = connect(sock, ai->ai_addr, static_cast<int>(ai->ai_addrlen)) == 0;
        if (!connected) {
            int error = WSAGetLastError();
            if (error == WSAEWOULDBLOCK || error == WSAEINPROGRESS || error == WSAEALREADY) {
                using Clock = std::chrono::steady_clock;
                auto start = Clock::now();
                for (;;) {
                    long long remaining = -1;
                    if (!remainingTimeout(timeoutMs, start, remaining)) {
                        sawTimeout = true;
                        break;
                    }
                    int ready = waitSocket(sock, remaining, false, true);
                    if (ready < 0) break;
                    if (ready == 0) {
                        sawTimeout = true;
                        break;
                    }
                    int soError = 0;
                    int len = static_cast<int>(sizeof(soError));
                    if (getsockopt(sock, SOL_SOCKET, SO_ERROR, reinterpret_cast<char*>(&soError),
                                   &len) != 0) {
                        break;
                    }
                    if (soError == 0) connected = true;
                    break;
                }
            }
        }
        if (connected) {
            long long handle = addNetSocket(sock, false);
            return SysResult{handle, SystemStatus::Ok};
        }
        closesocket(sock);
    }
    return failResult(sawTimeout ? SystemStatus::Timeout : SystemStatus::IoError);
}

SysResult sysNetTcpListen(const std::string& host, long long port, long long backlog) {
    if (!isValidOsText(host) || port < 0 || port > 65535 || backlog < 1 || backlog > 1000) {
        return failResult(SystemStatus::InvalidArgument);
    }
    if (!ensureWinsock()) return failResult(SystemStatus::IoError);
    AddrList list;
    if (!resolveHost(host, port, SOCK_STREAM, true, list)) {
        return failResult(SystemStatus::NotFound);
    }
    for (addrinfo* ai = list.head; ai != nullptr; ai = ai->ai_next) {
        if (ai->ai_family != AF_INET && ai->ai_family != AF_INET6) continue;
        SOCKET sock = socket(ai->ai_family, ai->ai_socktype, ai->ai_protocol);
        if (sock == INVALID_SOCKET) continue;
        if (!makeNonBlocking(sock)) {
            closesocket(sock);
            continue;
        }
        if (bind(sock, ai->ai_addr, static_cast<int>(ai->ai_addrlen)) == 0 &&
            listen(sock, static_cast<int>(backlog)) == 0) {
            long long handle = addNetSocket(sock, false);
            return SysResult{handle, SystemStatus::Ok};
        }
        closesocket(sock);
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
        int ready = waitSocket(entry->sock, remaining, true, false);
        if (ready < 0) return failResult(SystemStatus::IoError);
        if (ready == 0) return failResult(SystemStatus::Timeout);
        sockaddr_storage from;
        int fromLen = static_cast<int>(sizeof(from));
        SOCKET client = accept(entry->sock, reinterpret_cast<sockaddr*>(&from), &fromLen);
        if (client == INVALID_SOCKET) {
            int error = WSAGetLastError();
            if (error == WSAEINTR) continue;
            if (error == WSAEWOULDBLOCK) continue;
            return failResult(SystemStatus::IoError);
        }
        if (!makeNonBlocking(client)) {
            closesocket(client);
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
    using Clock = std::chrono::steady_clock;
    auto start = Clock::now();
    std::size_t total = 0;
    while (total < data.size()) {
        long long remaining = -1;
        if (!remainingTimeout(timeoutMs, start, remaining)) {
            return failResult(SystemStatus::Timeout);
        }
        int ready = waitSocket(entry->sock, remaining, false, true);
        if (ready < 0) return failResult(SystemStatus::IoError);
        if (ready == 0) return failResult(SystemStatus::Timeout);
        std::size_t chunk = data.size() - total;
        if (chunk > 0x7FFFFFFFULL) chunk = 0x7FFFFFFFULL;
        int sent = send(entry->sock, data.data() + total, static_cast<int>(chunk), 0);
        if (sent == SOCKET_ERROR) {
            int error = WSAGetLastError();
            if (error == WSAEINTR || error == WSAEWOULDBLOCK) continue;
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
        int ready = waitSocket(entry->sock, remaining, true, false);
        if (ready < 0) return failText(SystemStatus::IoError);
        if (ready == 0) return failText(SystemStatus::Timeout);
        std::string data(static_cast<std::size_t>(maxBytes), '\0');
        int got = recv(entry->sock, &data[0], static_cast<int>(maxBytes), 0);
        if (got == SOCKET_ERROR) {
            int error = WSAGetLastError();
            if (error == WSAEINTR || error == WSAEWOULDBLOCK) continue;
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
    if (shutdown(entry->sock, SD_SEND) != 0) return failResult(SystemStatus::IoError);
    return SysResult{0, SystemStatus::Ok};
}

SysResult sysNetWait(long long handle, long long timeoutMs, long long mode) {
    if (timeoutMs < -1 || mode < 1 || mode > 3) {
        return failResult(SystemStatus::InvalidArgument);
    }
    NetSocketEntry* entry = findNetSocket(handle);
    if (entry == nullptr) return failResult(SystemStatus::InvalidHandle);
    int ready = waitSocket(entry->sock, timeoutMs, (mode & 1) != 0, (mode & 2) != 0);
    if (ready < 0) return failResult(SystemStatus::IoError);
    return SysResult{static_cast<long long>(ready), SystemStatus::Ok};
}

SysResult sysNetUdpBind(const std::string& host, long long port) {
    if (!isValidOsText(host) || port < 0 || port > 65535) {
        return failResult(SystemStatus::InvalidArgument);
    }
    if (!ensureWinsock()) return failResult(SystemStatus::IoError);
    AddrList list;
    if (!resolveHost(host, port, SOCK_DGRAM, true, list)) {
        return failResult(SystemStatus::NotFound);
    }
    for (addrinfo* ai = list.head; ai != nullptr; ai = ai->ai_next) {
        if (ai->ai_family != AF_INET && ai->ai_family != AF_INET6) continue;
        SOCKET sock = socket(ai->ai_family, ai->ai_socktype, ai->ai_protocol);
        if (sock == INVALID_SOCKET) continue;
        if (!makeNonBlocking(sock)) {
            closesocket(sock);
            continue;
        }
        if (bind(sock, ai->ai_addr, static_cast<int>(ai->ai_addrlen)) == 0) {
            long long handle = addNetSocket(sock, true);
            return SysResult{handle, SystemStatus::Ok};
        }
        closesocket(sock);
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
        int sent = sendto(entry->sock, data.data(), static_cast<int>(data.size()), 0,
                          ai->ai_addr, static_cast<int>(ai->ai_addrlen));
        if (sent != SOCKET_ERROR) {
            return SysResult{static_cast<long long>(sent), SystemStatus::Ok};
        }
        int error = WSAGetLastError();
        if (error == WSAEWOULDBLOCK) {
            int ready = waitSocket(entry->sock, 5000, false, true);
            if (ready > 0) {
                sent = sendto(entry->sock, data.data(), static_cast<int>(data.size()), 0,
                              ai->ai_addr, static_cast<int>(ai->ai_addrlen));
                if (sent != SOCKET_ERROR) {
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
        int ready = waitSocket(entry->sock, remaining, true, false);
        if (ready < 0) return failText(SystemStatus::IoError);
        if (ready == 0) return failText(SystemStatus::Timeout);
        std::string data(static_cast<std::size_t>(maxBytes), '\0');
        sockaddr_storage from;
        int fromLen = static_cast<int>(sizeof(from));
        int got = recvfrom(entry->sock, &data[0], static_cast<int>(maxBytes), 0,
                           reinterpret_cast<sockaddr*>(&from), &fromLen);
        if (got == SOCKET_ERROR) {
            int error = WSAGetLastError();
            if (error == WSAEINTR || error == WSAEWOULDBLOCK) continue;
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
    int length = static_cast<int>(sizeof(address));
    if (getsockname(entry->sock, reinterpret_cast<sockaddr*>(&address), &length) != 0) {
        return failResult(SystemStatus::IoError);
    }
    return SysResult{portFromAddress(reinterpret_cast<const sockaddr*>(&address)),
                     SystemStatus::Ok};
}

TextResult sysNetResolve(const std::string& host) {
    if (host.empty() || !isValidOsText(host)) return failText(SystemStatus::InvalidArgument);
    if (!ensureWinsock()) return failText(SystemStatus::IoError);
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
    SOCKET sock = it->second.sock;
    netSocketTable().erase(it);
    if (sock != INVALID_SOCKET) closesocket(sock);
    return SysResult{0, SystemStatus::Ok};
}

namespace {

struct TerminalState {
    bool rawActive = false;
    bool atexitRegistered = false;
    DWORD savedInputMode = 0;
    DWORD savedOutputMode = 0;
    bool savedOutputModeValid = false;
};

TerminalState& terminalState() {
    static TerminalState state;
    return state;
}

bool consoleHandle(HANDLE handle) {
    if (handle == nullptr || handle == INVALID_HANDLE_VALUE) return false;
    DWORD mode = 0;
    return GetConsoleMode(handle, &mode) != 0;
}

bool enableVtOutput(HANDLE handle) {
    if (!consoleHandle(handle)) return false;
    DWORD mode = 0;
    if (!GetConsoleMode(handle, &mode)) return false;
    if ((mode & ENABLE_VIRTUAL_TERMINAL_PROCESSING) != 0) return true;
    return SetConsoleMode(handle, mode | ENABLE_VIRTUAL_TERMINAL_PROCESSING) != 0;
}

bool writeAllHandle(HANDLE handle, const char* data, std::size_t size,
                    std::size_t& written) {
    written = 0;
    if (handle == nullptr || handle == INVALID_HANDLE_VALUE) return false;
    while (written < size) {
        const std::size_t remaining = size - written;
        const DWORD chunk = remaining > 0x7FFFFFFF
                                ? 0x7FFFFFFF
                                : static_cast<DWORD>(remaining);
        DWORD count = 0;
        if (!WriteFile(handle, data + written, chunk, &count, nullptr)) {
            DWORD error = GetLastError();
            if (error == ERROR_OPERATION_ABORTED) return false;
            return false;
        }
        if (count == 0) return false;
        written += count;
    }
    return true;
}

void restoreTerminalAtExit() { sysTermRestore(); }

const char* const kTerminalRestoreSequence =
    "\x1b[0m\x1b[?1000l\x1b[?1006l\x1b[?2004l\x1b[?25h\x1b[?1049l";

}  // namespace

SysResult sysTermIsTty() {
    HANDLE in = GetStdHandle(STD_INPUT_HANDLE);
    HANDLE out = GetStdHandle(STD_OUTPUT_HANDLE);
    return SysResult{consoleHandle(in) && consoleHandle(out) ? 1LL : 0LL,
                     SystemStatus::Ok};
}

SysResult sysTermWidth() {
    HANDLE out = GetStdHandle(STD_OUTPUT_HANDLE);
    CONSOLE_SCREEN_BUFFER_INFO info;
    if (out != nullptr && out != INVALID_HANDLE_VALUE &&
        GetConsoleScreenBufferInfo(out, &info)) {
        long long width = static_cast<long long>(info.srWindow.Right) -
                          static_cast<long long>(info.srWindow.Left) + 1;
        if (width > 0) return SysResult{width, SystemStatus::Ok};
    }
    HANDLE in = GetStdHandle(STD_INPUT_HANDLE);
    if (in != nullptr && in != INVALID_HANDLE_VALUE &&
        GetConsoleScreenBufferInfo(in, &info)) {
        long long width = static_cast<long long>(info.srWindow.Right) -
                          static_cast<long long>(info.srWindow.Left) + 1;
        if (width > 0) return SysResult{width, SystemStatus::Ok};
    }
    return SysResult{0, SystemStatus::Ok};
}

SysResult sysTermHeight() {
    HANDLE out = GetStdHandle(STD_OUTPUT_HANDLE);
    CONSOLE_SCREEN_BUFFER_INFO info;
    if (out != nullptr && out != INVALID_HANDLE_VALUE &&
        GetConsoleScreenBufferInfo(out, &info)) {
        long long height = static_cast<long long>(info.srWindow.Bottom) -
                           static_cast<long long>(info.srWindow.Top) + 1;
        if (height > 0) return SysResult{height, SystemStatus::Ok};
    }
    HANDLE in = GetStdHandle(STD_INPUT_HANDLE);
    if (in != nullptr && in != INVALID_HANDLE_VALUE &&
        GetConsoleScreenBufferInfo(in, &info)) {
        long long height = static_cast<long long>(info.srWindow.Bottom) -
                           static_cast<long long>(info.srWindow.Top) + 1;
        if (height > 0) return SysResult{height, SystemStatus::Ok};
    }
    return SysResult{0, SystemStatus::Ok};
}

SysResult sysTermRawEnable() {
    TerminalState& state = terminalState();
    if (state.rawActive) return SysResult{0, SystemStatus::Ok};

    HANDLE in = GetStdHandle(STD_INPUT_HANDLE);
    HANDLE out = GetStdHandle(STD_OUTPUT_HANDLE);
    if (!consoleHandle(in) || !consoleHandle(out)) {
        return SysResult{-1, SystemStatus::Unsupported};
    }

    DWORD inputMode = 0;
    DWORD outputMode = 0;
    if (!GetConsoleMode(in, &inputMode) || !GetConsoleMode(out, &outputMode)) {
        return SysResult{-1, SystemStatus::IoError};
    }

    DWORD rawInput = inputMode;
    rawInput &= ~static_cast<DWORD>(ENABLE_ECHO_INPUT | ENABLE_LINE_INPUT |
                                   ENABLE_PROCESSED_INPUT | ENABLE_QUICK_EDIT_MODE);
    rawInput |= ENABLE_EXTENDED_FLAGS;
    DWORD rawWithVt = rawInput | ENABLE_VIRTUAL_TERMINAL_INPUT;
    if (!SetConsoleMode(in, rawWithVt) && !SetConsoleMode(in, rawInput)) {
        return SysResult{-1, SystemStatus::IoError};
    }

    DWORD newOutput = outputMode | ENABLE_VIRTUAL_TERMINAL_PROCESSING;
    state.savedInputMode = inputMode;
    state.savedOutputMode = outputMode;
    state.savedOutputModeValid = true;
    SetConsoleMode(out, newOutput);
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
    HANDLE in = GetStdHandle(STD_INPUT_HANDLE);
    HANDLE out = GetStdHandle(STD_OUTPUT_HANDLE);
    if (consoleHandle(in)) SetConsoleMode(in, state.savedInputMode);
    if (state.savedOutputModeValid && consoleHandle(out)) {
        SetConsoleMode(out, state.savedOutputMode);
    }
    state.rawActive = false;
    state.savedOutputModeValid = false;
    return SysResult{0, SystemStatus::Ok};
}

SysResult sysTermRestore() {
    TerminalState& state = terminalState();
    if (!state.rawActive) return SysResult{0, SystemStatus::Ok};
    HANDLE out = GetStdHandle(STD_OUTPUT_HANDLE);
    if (consoleHandle(out)) {
        enableVtOutput(out);
        std::size_t written = 0;
        writeAllHandle(out, kTerminalRestoreSequence,
                       std::strlen(kTerminalRestoreSequence), written);
    }
    return sysTermRawDisable();
}

TextResult sysTermRead(long long timeoutMs) {
    if (timeoutMs < -1 || timeoutMs > 3600000) {
        return failText(SystemStatus::InvalidArgument);
    }
    HANDLE in = GetStdHandle(STD_INPUT_HANDLE);
    if (in == nullptr || in == INVALID_HANDLE_VALUE) {
        return failText(SystemStatus::InvalidHandle);
    }
    const DWORD wait = timeoutMs < 0 ? INFINITE : static_cast<DWORD>(timeoutMs);
    const DWORD ready = WaitForSingleObject(in, wait);
    if (ready == WAIT_TIMEOUT) return TextResult{"", SystemStatus::Ok};
    if (ready != WAIT_OBJECT_0) return failText(SystemStatus::IoError);

    if (consoleHandle(in)) {
        wchar_t buffer[1025];
        DWORD count = 0;
        if (!ReadConsoleW(in, buffer, 1024, &count, nullptr)) {
            return failText(SystemStatus::IoError);
        }
        if (count == 0) return TextResult{"", SystemStatus::Ok};
        int need = WideCharToMultiByte(CP_UTF8, 0, buffer, static_cast<int>(count),
                                       nullptr, 0, nullptr, nullptr);
        if (need <= 0) return TextResult{"", SystemStatus::Ok};
        std::string out(static_cast<std::size_t>(need), '\0');
        WideCharToMultiByte(CP_UTF8, 0, buffer, static_cast<int>(count), &out[0],
                            need, nullptr, nullptr);
        return TextResult{std::move(out), SystemStatus::Ok};
    }

    char buffer[4096];
    DWORD count = 0;
    if (!ReadFile(in, buffer, sizeof(buffer), &count, nullptr)) {
        DWORD error = GetLastError();
        if (error == ERROR_BROKEN_PIPE || error == ERROR_HANDLE_EOF) {
            return TextResult{"", SystemStatus::Ok};
        }
        return failText(SystemStatus::IoError);
    }
    if (count == 0) return TextResult{"", SystemStatus::Ok};
    return TextResult{std::string(buffer, count), SystemStatus::Ok};
}

SysResult sysTermWrite(const std::string& data) {
    if (!data.empty() && !isValidUtf8Bytes(data)) {
        return failResult(SystemStatus::InvalidArgument);
    }
    HANDLE out = GetStdHandle(STD_OUTPUT_HANDLE);
    if (out == nullptr || out == INVALID_HANDLE_VALUE) {
        return failResult(SystemStatus::InvalidHandle);
    }
    if (consoleHandle(out)) enableVtOutput(out);
    if (data.empty()) return SysResult{0, SystemStatus::Ok};
    std::size_t written = 0;
    if (!writeAllHandle(out, data.data(), data.size(), written)) {
        return failResult(SystemStatus::IoError);
    }
    return SysResult{static_cast<long long>(written), SystemStatus::Ok};
}

}  // namespace platform
}  // namespace raha
