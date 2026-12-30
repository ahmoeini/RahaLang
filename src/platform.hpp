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
    Unsupported = 6,
    Timeout = 7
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
SysResult sysMkdir(const std::string& path);
SysResult sysRemove(const std::string& path);

// Processes.  Commands are executed through the system shell.
SysResult sysExec(const std::string& command);
SysResult sysSpawn(const std::string& command);
SysResult sysWait(long long handle);

// Time and environment.
SysResult sysTime();
SysResult sysSleep(long long milliseconds);
TextResult sysGetEnv(const std::string& name);
SysResult sysSetEnv(const std::string& name, const std::string& value);

// GUI windows.  Window handles are opaque non-negative integer identifiers
// owned by the platform layer (separate from file/process handles).  Drawing
// uses an off-screen backbuffer that is presented by sysEndFrame.  Colors are
// packed 0xRRGGBB values.  Event codes returned by sysPollEvent:
//   0 = none/timeout, 1 = quit, 2 = key_down, 3 = key_up, 4 = mouse_move,
//   5 = mouse_down, 6 = mouse_up, 7 = resize.
constexpr long long kGuiEventNone = 0;
constexpr long long kGuiEventQuit = 1;
constexpr long long kGuiEventKeyDown = 2;
constexpr long long kGuiEventKeyUp = 3;
constexpr long long kGuiEventMouseMove = 4;
constexpr long long kGuiEventMouseDown = 5;
constexpr long long kGuiEventMouseUp = 6;
constexpr long long kGuiEventResize = 7;

SysResult sysCreateWindow(const std::string& title, long long width, long long height);
SysResult sysShowWindow(long long window);
SysResult sysDestroyWindow(long long window);
SysResult sysPollEvent(long long window, long long timeoutMs);
SysResult sysWindowShouldClose(long long window);
SysResult sysEventKey(long long window);
SysResult sysEventX(long long window);
SysResult sysEventY(long long window);
SysResult sysEventButton(long long window);
SysResult sysEventWidth(long long window);
SysResult sysEventHeight(long long window);
SysResult sysBeginFrame(long long window);
SysResult sysClear(long long window, long long color);
SysResult sysFillRect(long long window, long long x, long long y, long long width,
                      long long height, long long color);
SysResult sysDrawText(long long window, long long x, long long y,
                      const std::string& text, long long size, long long color);
SysResult sysEndFrame(long long window);

// Dynamic libraries (FFI).  Library and symbol handles are opaque non-negative
// integer identifiers owned by the platform layer.  sysLibCallInt invokes a
// symbol using the C calling convention with up to six signed 32-bit integer
// arguments and a signed 32-bit integer return value.
SysResult sysLibOpen(const std::string& path);
SysResult sysLibSymbol(long long library, const std::string& name);
SysResult sysLibCallInt(long long symbol, const int* args, int argCount);
SysResult sysLibClose(long long library);

// Network sockets (TCP/UDP).  Socket handles are opaque non-negative integer
// identifiers owned by the platform layer, separate from all other handles.
// Timeout arguments: -1 waits forever, 0 polls immediately, >0 is milliseconds.
// For sysNetWait, mode/result bits are:
//   1 = readable (including peer hangup/EOF), 2 = writable, 4 = error/exception.
constexpr long long kNetWaitRead = 1;
constexpr long long kNetWaitWrite = 2;
constexpr long long kNetWaitError = 4;

SysResult sysNetTcpConnect(const std::string& host, long long port, long long timeoutMs);
SysResult sysNetTcpListen(const std::string& host, long long port, long long backlog);
SysResult sysNetTcpAccept(long long listener, long long timeoutMs);
SysResult sysNetTcpSend(long long handle, const std::string& data, long long timeoutMs);
TextResult sysNetTcpRecv(long long handle, unsigned long long maxBytes, long long timeoutMs);
SysResult sysNetTcpShutdown(long long handle);
SysResult sysNetWait(long long handle, long long timeoutMs, long long mode);

SysResult sysNetUdpBind(const std::string& host, long long port);
SysResult sysNetUdpSend(long long handle, const std::string& host, long long port,
                        const std::string& data);
TextResult sysNetUdpRecv(long long handle, unsigned long long maxBytes, long long timeoutMs);
TextResult sysNetLastPeerIp(long long handle);
SysResult sysNetLastPeerPort(long long handle);

SysResult sysNetLocalPort(long long handle);
TextResult sysNetResolve(const std::string& host);
SysResult sysNetClose(long long handle);

// Terminals / TTYs.  These primitives only expose OS-level terminal state and
// raw byte I/O; ANSI rendering and escape-sequence parsing live in the
// standard library (`stdlib/term.rh`).  Timeout arguments use the same
// convention as the network primitives: -1 waits forever, 0 polls, >0 is
// milliseconds.  sysTermRestore is idempotent and is also called by the
// interpreter during shutdown/error cleanup so a failed program never leaves
// the user's terminal in raw mode.
SysResult sysTermIsTty();
SysResult sysTermWidth();
SysResult sysTermHeight();
SysResult sysTermRawEnable();
SysResult sysTermRawDisable();
SysResult sysTermRestore();
TextResult sysTermRead(long long timeoutMs);
SysResult sysTermWrite(const std::string& data);
}  // namespace platform
}  // namespace raha
