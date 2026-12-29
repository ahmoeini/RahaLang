#include "platform.hpp"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <chrono>
#include <cstring>
#include <deque>
#include <map>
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

}  // namespace platform
}  // namespace raha
