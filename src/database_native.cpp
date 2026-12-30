#include "database_native.hpp"

#include <cstdint>
#include <cstdlib>
#include <string>

#ifdef _WIN32
#include <io.h>
extern "C" __declspec(dllimport) void* __stdcall LoadLibraryA(const char*);
extern "C" __declspec(dllimport) void* __stdcall LoadLibraryExA(const char*, void*,
                                                                unsigned long);
extern "C" __declspec(dllimport) void* __stdcall GetProcAddress(void*, const char*);
extern "C" __declspec(dllimport) int __stdcall FreeLibrary(void*);
extern "C" __declspec(dllimport) unsigned long __stdcall GetLastError();
extern "C" __declspec(dllimport) unsigned long __stdcall GetEnvironmentVariableA(
    const char*, char*, unsigned long);
extern "C" __declspec(dllimport) unsigned long __stdcall GetFileAttributesA(const char*);
const unsigned long kInvalidFileAttributes = 0xFFFFFFFFul;
const unsigned long kFileAttributeDirectory = 0x10ul;
const unsigned long kLoadWithAlteredSearchPath = 0x8ul;
#else
#include <dirent.h>
#include <dlfcn.h>
#include <sys/stat.h>
#endif

namespace raha {
namespace database {

namespace {

#ifdef _WIN32
const char kPathSeparator = '\\';
#else
const char kPathSeparator = '/';
#endif

std::string readEnvironment(const char* name) {
    if (name == nullptr) return std::string();
#ifdef _WIN32
    const unsigned long needed = GetEnvironmentVariableA(name, nullptr, 0);
    if (needed == 0) return std::string();
    std::string value(static_cast<std::size_t>(needed), '\0');
    const unsigned long written = GetEnvironmentVariableA(name, value.data(), needed);
    if (written == 0 || written >= needed) return std::string();
    value.resize(static_cast<std::size_t>(written));
    return value;
#else
    const char* value = std::getenv(name);
    return value != nullptr ? std::string(value) : std::string();
#endif
}

std::string nativePath(std::string path) {
#ifdef _WIN32
    for (std::size_t i = 0; i < path.size(); ++i) {
        if (path[i] == '/') path[i] = '\\';
    }
#endif
    return path;
}

std::string joinPath(const std::string& base, const std::string& child) {
    if (base.empty()) return child;
    if (base[base.size() - 1] == '/' || base[base.size() - 1] == '\\') return base + child;
    return base + kPathSeparator + child;
}

bool isDirectory(const std::string& path) {
    if (path.empty()) return false;
#ifdef _WIN32
    const unsigned long attributes = GetFileAttributesA(path.c_str());
    return attributes != kInvalidFileAttributes &&
           (attributes & kFileAttributeDirectory) != 0;
#else
    struct stat info;
    return stat(path.c_str(), &info) == 0 && S_ISDIR(info.st_mode);
#endif
}

bool isRegularFile(const std::string& path) {
    if (path.empty()) return false;
#ifdef _WIN32
    const unsigned long attributes = GetFileAttributesA(path.c_str());
    return attributes != kInvalidFileAttributes &&
           (attributes & kFileAttributeDirectory) == 0;
#else
    struct stat info;
    return stat(path.c_str(), &info) == 0 && S_ISREG(info.st_mode);
#endif
}

bool startsWithIgnoreCase(const std::string& value, const std::string& prefix) {
    if (value.size() < prefix.size()) return false;
    for (std::size_t i = 0; i < prefix.size(); ++i) {
        char a = value[i];
        char b = prefix[i];
        if (a >= 'A' && a <= 'Z') a = static_cast<char>(a - 'A' + 'a');
        if (b >= 'A' && b <= 'Z') b = static_cast<char>(b - 'A' + 'a');
        if (a != b) return false;
    }
    return true;
}

void* openLibrary(const std::string& path, std::string& error) {
#ifdef _WIN32
    void* module = nullptr;
    if (path.find('\\') != std::string::npos || path.find('/') != std::string::npos ||
        path.find(':') != std::string::npos) {
        module = LoadLibraryExA(path.c_str(), nullptr, kLoadWithAlteredSearchPath);
    } else {
        module = LoadLibraryA(path.c_str());
    }
    if (module == nullptr) {
        error = "could not load '" + path + "' (error " + std::to_string(GetLastError()) + ")";
    }
    return static_cast<void*>(module);
#else
    void* handle = dlopen(path.c_str(), RTLD_LAZY | RTLD_LOCAL);
    if (handle == nullptr) {
        const char* reason = dlerror();
        error = "could not load '" + path + "'" + (reason != nullptr ? std::string(": ") + reason : "");
    }
    return handle;
#endif
}

void* probePath(const std::string& path) {
    if (!isRegularFile(path)) return nullptr;
    std::string ignored;
    return openLibrary(path, ignored);
}

void* probeDirectory(const std::string& directory,
                     std::initializer_list<const char*> names,
                     std::string& loadedPath) {
    for (const char* name : names) {
        const std::string candidate = joinPath(directory, nativePath(name));
        void* handle = probePath(candidate);
        if (handle != nullptr) {
            loadedPath = candidate;
            return handle;
        }
    }
    return nullptr;
}

void* probeTree(const std::string& base, std::initializer_list<const char*> names,
                std::string& loadedPath, bool scanChildren) {
    if (!isDirectory(base)) return nullptr;
    void* handle = probeDirectory(base, names, loadedPath);
    if (handle != nullptr) return handle;
    const char* subdirs[] = {"lib", "bin", "lib64", "libs"};
    for (const char* subdir : subdirs) {
        handle = probeDirectory(joinPath(base, subdir), names, loadedPath);
        if (handle != nullptr) return handle;
    }
    if (!scanChildren) return nullptr;
#ifdef _WIN32
    struct _finddata_t data;
    const std::string pattern = joinPath(base, "*");
    intptr_t find = _findfirst(pattern.c_str(), &data);
    if (find == -1) return nullptr;
    do {
        const std::string name = data.name;
        if (name == "." || name == "..") continue;
        if ((data.attrib & _A_SUBDIR) == 0) continue;
        const std::string child = joinPath(base, name);
        handle = probeDirectory(child, names, loadedPath);
        if (handle != nullptr) {
            _findclose(find);
            return handle;
        }
        for (const char* subdir : subdirs) {
            handle = probeDirectory(joinPath(child, subdir), names, loadedPath);
            if (handle != nullptr) {
                _findclose(find);
                return handle;
            }
        }
    } while (_findnext(find, &data) == 0);
    _findclose(find);
#else
    DIR* dir = opendir(base.c_str());
    if (dir == nullptr) return nullptr;
    while (struct dirent* entry = readdir(dir)) {
        const std::string name = entry->d_name;
        if (name == "." || name == "..") continue;
        const std::string child = joinPath(base, name);
        if (!isDirectory(child)) continue;
        handle = probeDirectory(child, names, loadedPath);
        if (handle != nullptr) {
            closedir(dir);
            return handle;
        }
        for (const char* subdir : subdirs) {
            handle = probeDirectory(joinPath(child, subdir), names, loadedPath);
            if (handle != nullptr) {
                closedir(dir);
                return handle;
            }
        }
    }
    closedir(dir);
#endif
    return nullptr;
}

void* probeScanRoot(const std::string& root, const char* prefix,
                    std::initializer_list<const char*> names, std::string& loadedPath) {
    if (!isDirectory(root)) return nullptr;
#ifdef _WIN32
    struct _finddata_t data;
    const std::string pattern = joinPath(root, "*");
    intptr_t find = _findfirst(pattern.c_str(), &data);
    if (find == -1) return nullptr;
    do {
        const std::string name = data.name;
        if (name == "." || name == "..") continue;
        if ((data.attrib & _A_SUBDIR) == 0) continue;
        if (!startsWithIgnoreCase(name, prefix)) continue;
        void* handle = probeTree(joinPath(root, name), names, loadedPath, false);
        if (handle != nullptr) {
            _findclose(find);
            return handle;
        }
    } while (_findnext(find, &data) == 0);
    _findclose(find);
#else
    (void)prefix;
#endif
    return nullptr;
}

}  // namespace

DynamicLibrary::~DynamicLibrary() {
    if (handle_ == nullptr) return;
#ifdef _WIN32
    FreeLibrary(handle_);
#else
    dlclose(handle_);
#endif
    handle_ = nullptr;
}

bool DynamicLibrary::load(const char* envVar, std::initializer_list<const char*> names) {
    if (handle_ != nullptr) return true;
    error_.clear();
    if (envVar != nullptr) {
        const std::string overridePath = readEnvironment(envVar);
        if (!overridePath.empty()) {
            std::string openError;
            void* handle = openLibrary(overridePath, openError);
            if (handle != nullptr) {
                handle_ = handle;
                loadedPath_ = overridePath;
                return true;
            }
            error_ = std::string(envVar) + ": " + openError;
            return false;
        }
    }
    std::string lastError;
    for (const char* name : names) {
        std::string openError;
        void* handle = openLibrary(name, openError);
        if (handle != nullptr) {
            handle_ = handle;
            loadedPath_ = name;
            return true;
        }
        if (!lastError.empty()) lastError += "; ";
        lastError += openError;
    }
    std::string loadedPath;
    void* handle = nullptr;
#ifdef _WIN32
    const char* envBases[] = {"MYSQL_HOME", "MARIADB_HOME", "MYSQLD_HOME"};
    for (const char* envName : envBases) {
        const std::string base = readEnvironment(envName);
        if (base.empty()) continue;
        handle = probeTree(nativePath(base), names, loadedPath, true);
        if (handle != nullptr) break;
    }
    if (handle == nullptr) {
        std::string drive = readEnvironment("SystemDrive");
        if (drive.empty()) drive = "C:";
        const char* relativeBases[] = {
            "wamp64/bin/mysql", "wamp64/bin/mariadb", "wamp/bin/mysql",
            "wamp/bin/mariadb", "xampp/mysql", "laragon/bin/mysql",
            "laragon/bin/mariadb", "tools/mysql", "tools/mariadb",
        };
        for (const char* relative : relativeBases) {
            const std::string base = joinPath(drive, nativePath(relative));
            handle = probeTree(base, names, loadedPath, true);
            if (handle != nullptr) break;
        }
    }
    if (handle == nullptr) {
        const char* programRoots[] = {"ProgramFiles", "ProgramFiles(x86)"};
        for (const char* envName : programRoots) {
            const std::string root = readEnvironment(envName);
            if (root.empty()) continue;
            handle = probeScanRoot(root, "mysql", names, loadedPath);
            if (handle == nullptr) handle = probeScanRoot(root, "mariadb", names, loadedPath);
            if (handle != nullptr) break;
        }
    }
#else
    const char* bases[] = {
        "/usr/lib", "/usr/lib64", "/usr/lib/x86_64-linux-gnu",
        "/usr/lib/aarch64-linux-gnu", "/usr/local/lib", "/usr/local/mysql/lib",
        "/usr/lib/mysql", "/usr/lib/mariadb", "/opt/homebrew/lib",
        "/opt/homebrew/opt/mysql/lib", "/opt/homebrew/opt/mariadb/lib",
        "/usr/local/opt/mysql/lib", "/usr/local/opt/mariadb/lib",
    };
    for (const char* base : bases) {
        handle = probeTree(base, names, loadedPath, false);
        if (handle != nullptr) break;
    }
#endif
    if (handle != nullptr) {
        handle_ = handle;
        loadedPath_ = loadedPath;
        return true;
    }
    error_ = "client library not found";
    if (!lastError.empty()) error_ += " (" + lastError + ")";
    return false;
}

void* DynamicLibrary::symbol(std::initializer_list<const char*> names) const {
    if (handle_ == nullptr) return nullptr;
    for (const char* name : names) {
#ifdef _WIN32
        void* proc = GetProcAddress(handle_, name);
        if (proc != nullptr) return proc;
#else
        void* proc = dlsym(handle_, name);
        if (proc != nullptr) return proc;
#endif
    }
    return nullptr;
}

void* DynamicLibrary::symbol(const char* name) const {
    if (handle_ == nullptr || name == nullptr) return nullptr;
#ifdef _WIN32
    void* proc = GetProcAddress(handle_, name);
    return proc;
#else
    return dlsym(handle_, name);
#endif
}

}  // namespace database
}  // namespace raha
