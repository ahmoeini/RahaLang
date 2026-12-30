#include "database_native.hpp"

#include <cstdlib>
#include <string>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <dlfcn.h>
#endif

namespace raha {
namespace database {

namespace {

void* openLibrary(const std::string& path, std::string& error) {
#ifdef _WIN32
    HMODULE module = nullptr;
    if (path.find('\\') != std::string::npos || path.find('/') != std::string::npos ||
        path.find(':') != std::string::npos) {
        module = LoadLibraryExA(path.c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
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

}  // namespace

DynamicLibrary::~DynamicLibrary() {
    if (handle_ == nullptr) return;
#ifdef _WIN32
    FreeLibrary(static_cast<HMODULE>(handle_));
#else
    dlclose(handle_);
#endif
    handle_ = nullptr;
}

bool DynamicLibrary::load(const char* envVar, std::initializer_list<const char*> names) {
    if (handle_ != nullptr) return true;
    error_.clear();
    if (envVar != nullptr) {
        const char* overridePath = std::getenv(envVar);
        if (overridePath != nullptr && overridePath[0] != '\0') {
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
            error_.clear();
            return true;
        }
        if (!lastError.empty()) lastError += "; ";
        lastError += openError;
    }
    error_ = "client library not found";
    if (!lastError.empty()) error_ += " (" + lastError + ")";
    return false;
}

void* DynamicLibrary::symbol(std::initializer_list<const char*> names) const {
    if (handle_ == nullptr) return nullptr;
    for (const char* name : names) {
#ifdef _WIN32
        FARPROC proc = GetProcAddress(static_cast<HMODULE>(handle_), name);
        if (proc != nullptr) return reinterpret_cast<void*>(proc);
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
    FARPROC proc = GetProcAddress(static_cast<HMODULE>(handle_), name);
    return reinterpret_cast<void*>(proc);
#else
    return dlsym(handle_, name);
#endif
}

}  // namespace database
}  // namespace raha
