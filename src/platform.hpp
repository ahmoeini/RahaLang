#pragma once

#include <cstdint>
#include <string>

namespace raha {
namespace platform {

constexpr unsigned long long kMaxReadSize = 64ULL * 1024ULL * 1024ULL;

// All operating-system specific code lives behind this interface.  The core
// interpreter only uses plain C++ types and the neutral operations below.
enum class SystemStatus : int {
    Ok = 0,
    InvalidArgument = 1,
    InvalidHandle = 2,
    NotFound = 3,
    PermissionDenied = 4,
    IoError = 5,
    Unsupported = 6
};

struct SysResult {
    long long value = -1;
    SystemStatus status = SystemStatus::IoError;
    bool ok() const { return status == SystemStatus::Ok; }
};

struct TextResult {
    std::string value;
    SystemStatus status = SystemStatus::IoError;
    bool ok() const { return status == SystemStatus::Ok; }
};

// Windows: switch the console to UTF-8.  Other platforms: no-op.
void initializeConsole();

// Validates UTF-8 text that will be passed to the OS (paths, commands, env).
// NUL bytes are rejected.  File contents are arbitrary bytes and are not
// passed through this validation.
bool isValidOsText(const std::string& text);
const char* systemStatusName(SystemStatus status);

// Files.  Handles are opaque non-negative integer identifiers owned by the
// platform layer.  Invalid handles and other failures return the documented
// sentinel (-1, false, empty string) together with a status.
SysResult sysOpen(const std::string& path, const std::string& mode);
TextResult sysRead(long long handle, unsigned long long size);
SysResult sysWrite(long long handle, const std::string& data);
SysResult sysClose(long long handle);
SysResult sysFileExists(const std::string& path);
SysResult sysFileSize(const std::string& path);

// Processes.  Commands are executed through the system shell.
SysResult sysExec(const std::string& command);
SysResult sysSpawn(const std::string& command);
SysResult sysWait(long long handle);

// Time and environment.
SysResult sysTime();
SysResult sysSleep(long long milliseconds);
TextResult sysGetEnv(const std::string& name);
SysResult sysSetEnv(const std::string& name, const std::string& value);

}  // namespace platform
}  // namespace raha
