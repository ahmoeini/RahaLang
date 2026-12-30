#pragma once

#include <initializer_list>
#include <string>

namespace raha {
namespace database {

// Small cross-platform loader for optional database client libraries.  Raha's
// executable keeps no hard link dependency on MySQL/libpq/libmongoc: each
// adapter tries to load its client library at runtime and reports a structured
// error when it is missing.
class DynamicLibrary {
public:
    DynamicLibrary() = default;
    ~DynamicLibrary();
    DynamicLibrary(const DynamicLibrary&) = delete;
    DynamicLibrary& operator=(const DynamicLibrary&) = delete;

    bool load(const char* envVar, std::initializer_list<const char*> names);
    void* symbol(std::initializer_list<const char*> names) const;
    void* symbol(const char* name) const;
    bool loaded() const { return handle_ != nullptr; }
    const std::string& error() const { return error_; }
    const std::string& path() const { return loadedPath_; }

private:
    void* handle_ = nullptr;
    std::string loadedPath_;
    std::string error_;
};

}  // namespace database
}  // namespace raha
