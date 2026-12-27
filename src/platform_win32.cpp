#include "platform.hpp"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <chrono>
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

}  // namespace platform
}  // namespace raha
