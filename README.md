# Raha Lang

Raha Lang is a small, deterministic programming language and C++17 interpreter
with a strong focus on predictable execution: static precondition analysis,
runtime guards, nonfatal error recovery, a deterministic analysis cache,
heuristic and neural risk scoring, safe manual memory, networking and terminal
modules, database modules, and a built-in package manager whose registry server
and frameworks are written in Raha itself.

Every command in this guide is available through both the `raha` and the
short `rh` executable; the two names run the same interpreter.

## Features

- **Deterministic interpreter** — preconditions, guards, nonfatal recovery,
  and a content-addressed analysis cache.
- **Risk analysis** — a deterministic heuristic and a fixed `16 -> 16 (ReLU)
  -> 1` neural model score sensitive operations. Per-package risk data and
  models are optional and inert unless explicitly trusted.
- **Built-in package manager** — `install`, `remove`, `list`, `search`,
  `info`, and `update`, deterministic `.rpkg` archives, and `raha.lock`.
- **Registry server and mirrors in Raha** — the public registry and its web UI
  are served by a Raha program using the `raha.web` framework.
- **Frameworks** — `raha.web`, `raha.test`, `raha.cli`, `raha.template`, and
  `raha.gui` live under `frameworks/`.
- **System modules** — TCP/UDP networking, terminal/TUI primitives, a desktop
  GUI layer, native FFI, and SQLite, MySQL, PostgreSQL, and MongoDB clients.

## Quick Start

Build with CMake and a C++17 compiler (MSVC, GCC, or Clang; Ninja or your
generator of choice):

```sh
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Debug
cmake --build build
ctest --test-dir build --output-on-failure
```

On Windows the resulting binaries are `build/raha.exe` and `build/rh.exe`; on
POSIX they are `build/raha` and `build/rh`. The test executable can also be
run directly with `build/raha_tests`. When `windres` is available on Windows,
`tools/raha_icon.rc` is compiled into `raha` from `website/assets/icon.png`
via `tools/make_ico.py`.

Run a Raha program:

```sh
build/raha examples/01_while.rh
raha examples/01_while.rh --analyze
raha examples/01_while.rh --risk --risk-debug=both
```

Install a package from a mirror:

```sh
raha install math --registry http://rhpm.coodeplus.ir --project .
raha list
```

## Repository Layout

| Path | Description |
| --- | --- |
| `src/` | Interpreter core, risk and cache logic, database and platform layers |
| `stdlib/` | Embedded Raha standard library (`std.rh`, `net.rh`, `term.rh`, database modules) |
| `frameworks/` | The five Raha framework packages |
| `examples/` | Runnable Raha examples and sample packages |
| `packagemanager-server/` | The registry server, static web UI, and sample registry |
| `website/` | Static project website source |
| `tests/` | C++ and CMake test suites |
| `tools/` | Build and maintenance scripts (benchmarks, risk training, icon build) |

## Language Guide

### Comments

Both line comments (`// ...`) and block comments are supported by the lexer.

### Variables and Types

Variables are introduced by assignment and may be declared locally in the
current scope with `:=`.

```raha
x = 10
y := 20
```

Typed declarations require an initializer. Supported type names are `int`,
`unsigned int`, `float`, `bool`, `array`, `map`, `func`, `ptr`, `Handle`, and
`string`.

```raha
int n = 5
unsigned int u = 7
float f = 1.5
bool flag = true
array items = [1, 2, 3]
map m = map_new()
func fn = add
ptr p = &n
string s = "hello"
Handle h = alloc(64)
```

Adding `fixed` locks a variable to its declared type:

```raha
fixed int counter = 0
counter = 1
```

Untyped assignments may change the dynamic type of a variable unless it is
`fixed`. Typed assignments, initializers, comparisons, arithmetic, and
condition checks follow the static and runtime rules of the language. Integer
overflow, unsigned underflow, and negative unsigned values are runtime errors.
Out-of-bounds array indexing, division or modulo by zero, and invalid pointer
dereference are guard errors by default; with `--no-guards` they are runtime
errors. `Handle` values belong to the manual memory API and require
`accessibleMemory` to be enabled.

### Expressions

Supported expressions include numeric and boolean literals, array literals,
string literals, maps, function values, variables, parentheses, unary `-` and
`not`, binary arithmetic, comparisons, `and`/`or`, array and map indexing,
function calls (including indirect calls through function values), and the
built-in `print` and `len` (plus `alloc` and `free` when accessible memory is
enabled).

`print` accepts any number of arguments and writes them space-separated on one
line. `len` returns the length of an array or string.

### Blocks and Control Flow

Blocks can use braces or colon indentation. Both styles cannot be mixed inside
the same block.

```raha
if x > 0 {
    print(x)
} else {
    print(0)
}

if x > 0:
    print(x)
else:
    print(0)
```

Control flow includes `if`/`else`, `while`, C-style `for`, `for i in
start..end`, `for i in array`, `for v of array`, and `foreach v in array`.

### Functions and Entry Points

Functions accept untyped or typed parameters and may return values with
`return`. Function definitions are allowed only at top level. Parameters can
declare the same type names as typed declarations, with an optional `fixed`
modifier:

```raha
function get(array arr, int i) {
    return arr[i]
}

function deref(ptr p) {
    return *p
}

function keep(fixed int n) {
    return n
}
```

Typed parameters are checked at the call site when the argument has a
statically known type, and again at runtime when the argument comes from a
dynamically typed expression. A `fixed` parameter cannot later be assigned a
value of another type.

Named functions are first-class values. A function name can be assigned,
stored in arrays or maps, passed as an argument, returned from another
function, and called through a variable. Anonymous function literals and nested
function definitions are not part of the language.

```raha
function add(a, b) {
    return a + b
}

function apply(func callback, int x, int y) {
    return callback(x, y)
}

f := add
func saved = apply
print(f(2, 3))
print(apply(add, 4, 5))
```

A top-level declaration `startPoint = functionName` selects the program entry
point:

```raha
startPoint = main

function main() {
    print(42)
}
```

`startPoint` may appear before or after the function definitions. Its target
must be a defined top-level parameterless function. A missing, non-function,
or parameterized target, a duplicate `startPoint`, or a `startPoint` inside a
function or nested block is an analysis error.

Entry point precedence:

1. `--start <function>` on the command line
2. in-code `startPoint = functionName`
3. normal top-level execution when neither is present

When an entry point is active, top-level functions are registered and top-level
global variable declarations and initializers are executed. Other top-level
executable statements are skipped, then the selected function is called.
Without an entry point, top-level statements execute normally in source order.

Program arguments are passed after `--` and read with `command_args()` or
`sys_args()`:

```sh
raha app.rh -- greet Raha --loud
```

### Arrays

Arrays are created with array literals and support indexing, assignment,
`len`, and the loop forms above. Out-of-bounds access is a guard error by
default and a runtime error with `--no-guards`.

```raha
items = [1, 2, 3]
print(items[0], len(items))
items[1] = 20
for v in items {
    print(v)
}
```

### Maps

Maps are ordered string-keyed collections with reference semantics, so
assignments through one variable are visible through aliases. There is no map
literal syntax; use `map_new` and `map_set` (or indexing).

```raha
map person = map_new()
person["name"] = "Raha"
person["age"] = 2
person["tags"] = str_split("lang,fun", ",")

print(person["name"])
print(map_get(person, "age"))
print(map_get(person, "city", "unknown"))
print(map_has(person, "age"), map_len(person))
print(map_keys(person))
```

Map built-ins: `map_new`, `map_get(map, key[, default])`, `map_set(map, key,
value)`, `map_has`, `map_delete` (also spelled `map_remove`), `map_keys`, and
`map_len`. Missing keys are runtime errors unless `map_get` is given a default.
`map_keys` returns keys in sorted order.

Nested maps work by storing one map inside another:

```raha
map cfg = map_new()
map db = map_new()
db["host"] = "127.0.0.1"
db["port"] = 3306
cfg["db"] = db
print(cfg["db"]["host"])
```

### Strings

`string` is a first-class immutable byte string. It supports byte length via
`len(s)`, arbitrary bytes from files (including NUL), `+` and `+=`, bytewise
comparisons (`==`, `!=`, `<`, `<=`, `>`, `>=`), indexing `s[i]` returning a
one-byte string, raw `print(s)`, typed `string` and `fixed string`
declarations, arrays, parameters, and returns. Literal escapes are `\n`, `\r`,
`\t`, `\0`, `\\`, `\"`, `\'`, and `\xHH`; unknown, incomplete, unclosed, or
multi-line literals are syntax errors.

Global string helpers are `str_split(text, separator)`, `str_join(array,
separator)`, `str_trim`, `str_lower`, `str_upper`, `str_contains`,
`str_starts_with`, `str_ends_with`, `str_index_of`, `str_replace(text, search,
replacement)`, and `str_substr(text, start, length)`. Conversion helpers are
`to_string`, `to_int`, `to_float`, and `to_bool`. JSON helpers are
`json_parse` and `json_stringify`: JSON objects become maps, JSON arrays become
arrays, JSON `null` becomes integer `0`, and `json_stringify` encodes maps in
sorted-key order. Invalid JSON and values that cannot be represented in JSON
(such as functions or non-finite floats) are runtime errors.

String helpers and conversion helpers are ordinary built-ins that yield to
user-defined functions with the same name.

### Pointers

Raha supports simple pointers to local scalar variables:

```raha
x = 10
p = &x
print(*p)
*p = 25
print(x, *p)

ptr q = &x
*q = *q + 1
```

- `&x` obtains the address of a variable.
- `p = &x` stores a pointer in a dynamically typed variable.
- `ptr p = &x` is a typed pointer declaration.
- `*p` reads the value stored in the pointed-to variable.
- `*p = expr` writes a scalar value through the pointer.

The address operator is restricted to local non-array scalar variables. Taking
the address of an array, an array element, a function, a pointer, or a `Handle`
variable is not allowed. Pointer-to-pointer declarations such as `ptr ptr p`
and repeated dereference such as `**p` are analysis errors.

Statically known pointer values cannot be used with arithmetic, ordered or
equality comparisons, logical operators, indexing, or condition contexts; these
are analysis type errors. If a pointer value reaches an operation only through
dynamically typed parameters or unknown return types, the interpreter reports
a guard error by default or the corresponding runtime error with
`--no-guards`. `Handle` values are not pointers: they cannot be mixed with
`ptr` values, dereferenced, indexed, addressed, or used in unary, binary, or
condition contexts.

Pointer cells carry an identity and generation counter. Local storage is
invalidated when its scope exits, so a pointer that outlives its target becomes
dangling. Dereferencing a non-pointer value or a dangling pointer is reported
as a pointer guard error by default and as a runtime error with `--no-guards`.
There is no `null` literal and no `ptr p = 0` special case; invalid pointer
values are detected dynamically on dereference. Assigning through a
dereferenced pointer respects `fixed` type locks on the target variable.
Assigning a pointer, an array, or a `Handle` through `*p` is rejected because
pointers refer only to scalar variables.

### Labels and goto

Functions may contain `label name:` declarations and `goto name` statements.

```raha
function countToThree() {
    i = 0
label loop:
    if i >= 3 {
        goto done
    }
    print(i)
    i = i + 1
    goto loop
label done:
    print(99)
}
```

Labels are function-scoped: different functions may reuse the same label name,
but labels from one function are not visible in another. A duplicate label, a
`goto` whose target is missing in the current function, or `label`/`goto` at
top level is an analysis error.

Jumps out of and into nested blocks are allowed. Execution follows the flat
instruction stream of the function: scopes that are left are closed and their
local storage is released, while scopes that are entered are made available.
Jumping into a block skips statements before the target label in that block.

### Imports and Modules

Files can be imported into a namespace with `import "path.rh" as name`.
Namespaced imports expose the imported file's top-level functions and variables
as `name.symbol`, do not leak those names into the global scope, and include
transitive imports used by that file.

```raha
import "math.rh" as math
print(math.add(2, 3))
```

Plain `import "path.rh"` expands imported top-level statements at the import
site before analysis. Paths are resolved relative to the importing file (or the
current directory when there is no source path). Duplicate imports are loaded
once, and circular imports are rejected with a syntax error. Imported functions
are ordinary user code, not trusted stdlib: guards, risk analysis, and
`sysAccess` rules still apply, and imported files cannot declare `sysAccess` or
`accessibleMemory`.

Built-in modules are top-level declarations: `import std`, `import gui`,
`import net`, `import term`, `import sqlite`, `import mysql`, `import
postgres`, and `import mongo`. The standard library is always auto-injected;
`net`, `term`, `gui`, and the database modules inject their embedded trusted
wrappers only when imported. Unknown module names are rejected by the analyzer.

## System Access and Standard Library

### `sysAccess`

Direct access to `sys_*` builtins requires `--sys-access` or a top-level
`sysAccess = true` declaration (default `false`; the CLI flag overrides an
in-code `false`). The analyzer and interpreter both enforce this, including
cache-hit paths. User definitions of `sys_*` names take precedence in user code
and do not require access.

Core system builtins:

- Files: `sys_open(path, mode)` (`r`, `w`, `a`; handle or `-1`),
  `sys_read(handle, size)` (string, empty at EOF), `sys_write(handle, data)`
  (bytes written or `-1`), `sys_close(handle)` (`0` or `-1`),
  `sys_file_exists(path)`, `sys_file_size(path)` (`-1` on failure),
  `sys_mkdir(path)` (creates missing directories; `0` or `-1`),
  `sys_remove(path)` (recursively removes a file or directory, returning the
  removed entry count or `-1`), `sys_sha256(data)` (lowercase hex SHA-256).
- Processes: `sys_exec(command)`, `sys_spawn(command)`, `sys_wait(handle)`.
- Time and environment: `sys_time()` (Unix epoch milliseconds),
  `sys_sleep(milliseconds)` (`0` or `-1`), `sys_get_env(name)` (empty string if
  missing), `sys_set_env(name, value)`.
- Exit: `sys_exit(code)` flushes output, runs leak cleanup, and exits with the
  requested code.

Paths, commands, and environment arguments must be valid UTF-8 without NUL;
file contents are arbitrary bytes. Commands run through the system shell
(`cmd.exe /C` on Windows, `/bin/sh -c` on POSIX).

Invalid paths, modes, handles, read sizes, sleep durations, environment names,
invalid UTF-8/NUL OS text, and dangerous commands fail with the `[guard]`
diagnostic path when guards are enabled. Dangerous commands are detected before
process creation by a case-insensitive heuristic (for example recursive/forced
deletion, disk formatting, shutdown/reboot, privilege and service commands,
piped shells, and download-and-execute tools). The heuristic can have false
positives and is risk reduction, not proof of safety. With `--no-guards` these
cases do not execute; they return the documented failure sentinel (`-1`,
`false`, empty string, or no-op) without making an invalid OS call.

### Public wrappers in `std.rh`

The auto-imported, Raha-written `stdlib/std.rh` is embedded at build time and
injected as trusted code. User definitions of public names win, and user
shadowing of `len` or `sys_*` cannot hijack trusted standard-library calls.
Trusted standard-library declarations are excluded from risk reports and
`--analyze` output, while user call sites are analyzed and reported normally.

Public wrappers: `read_file`, `write_file`, `file_exists`, `file_size`,
`make_dir`, `remove_path`, `sha256_hex`, `run_command`, `execute_command`,
`start_process`, `spawn_process`, `wait_process`, `current_time`, `sleep`,
`get_env`, `set_env`, and `command_args`.

### Accessible Memory

The explicit manual memory API is `alloc(size)` and `free(handle)`. `alloc`
returns a `Handle` value and records a reservation of the requested positive
integer size; `free` releases that reservation. The interpreter tracks each
reservation's handle identity, size, allocation line and column, associated
variable name, `autofree` flag, and freed/released state. Handles are opaque
bookkeeping values; the language does not expose raw addresses or readable or
writable memory contents through a handle.

Memory operations require accessible memory, enabled by a top-level source
declaration:

```raha
accessibleMemory = true
```

or by `--accessibleMemory`. The CLI flag enables it and overrides an in-code
`false`; the default is `false`. An `accessibleMemory` declaration is valid
only at top level with the literal `true` or `false`. Duplicate declarations
and declarations inside functions or nested blocks are analysis errors. Without
accessible memory, any `alloc`/`free` call is an analysis error.

`alloc(size)` requires one `int` or `unsigned int` argument greater than zero.
Negative, zero, or non-integer sizes are runtime errors. `free(handle)`
requires one argument and returns no value. The names `alloc` and `free` are
reserved: variables, functions, and parameters cannot reuse them. Wrong builtin
arity and using `free(...)` as a value are analysis errors.

A handle can be stored with an explicit typed declaration, inferred with an
ordinary assignment, passed to functions, and declared as a typed parameter:

```raha
accessibleMemory = true

Handle explicitHandle = alloc(64)
inferred = alloc(128)

function release(Handle h) {
    free(h)
}

release(explicitHandle)
free(inferred)
```

Explicit `Handle` declarations require an initializer, like other typed
declarations. `Handle` is distinct from `ptr` and from all scalar types. It
cannot be mixed with `ptr` in declarations, parameters, arguments, or
assignments, and cannot be dereferenced, indexed, addressed, used in unary or
binary operations/comparisons, or used as an `if`/loop condition. Statically
known violations are analysis type errors; violations reached through untyped
code produce runtime type errors or handle guard behavior.

`autofree` declares the variable in the current scope with `Handle` type and
tracks the allocation associated with it:

```raha
accessibleMemory = true
autofree buffer = alloc(512)
```

`autofree` is valid only when accessible memory is enabled and requires a
direct `alloc(...)` initializer. It is allowed at top level, inside functions,
and inside nested blocks. Same-scope redefinition is an analysis error. Calling
`free(buffer)` explicitly suppresses the leak warning for that allocation.

Leak cleanup runs only when execution reaches a successful or nonfatal-normal
end, never after a fatal syntax, analysis, guard, runtime, or strict error.
Every reservation not explicitly freed produces one `[leak]` warning on
standard error in allocation order:

```text
[leak] line 12: allocated 1024 bytes (variable 'x'), never freed; freed by cleanup
[leak] line 15: autofree variable 'y' (512 bytes) was not freed; freed by cleanup
```

Unnamed handles use `(unnamed handle)`. Reassigning a variable does not hide an
earlier unfreed allocation. By default cleanup releases each unfreed
reservation after reporting it; successful cleanup does not change program
output or the exit code. `--no-gc` disables leak cleanup and warnings;
`--gc-warn-only` emits warnings without releasing reservations. The two flags
are mutually exclusive.

Invalid `free` calls always report a `[guard]` error, even with `--no-guards`:
wrong argument type, a handle that was never allocated, or a handle that was
already freed (`cannot free non-Handle value`, `handle was never allocated`,
`double free of handle`). Invalid frees are fatal, are never recovered, and
suppress leak cleanup.

### Desktop GUI

The core builtins are `sys_create_window(title, width, height)` (window handle
or `-1`; dimensions `1..10000`), `sys_show_window(window)`,
`sys_destroy_window(window)`, `sys_poll_event(window, timeout_ms)` (event code;
`0` on timeout), `sys_window_should_close(window)` (bool), event queries
`sys_event_key`, `sys_event_x`, `sys_event_y`, `sys_event_button`,
`sys_event_width`, and `sys_event_height`, and frame drawing `sys_begin_frame`,
`sys_clear`, `sys_fill_rect`, `sys_draw_text`, and `sys_end_frame`. Colors are
packed `0xRRGGBB` integer values written in decimal (for example `16746496` is
orange `0xFF8800`, since Raha has no hex literals). Window handles are separate
from file/process/socket handles, and direct access to `sys_*` requires
`--sys-access` or `sysAccess = true`.

Public trusted wrappers: `create_window`, `show_window`, `destroy_window`,
`window_should_close`, `poll_event`, `event_key`, `event_x`, `event_y`,
`event_button`, `event_width`, `event_height`, `begin_frame`, `clear`,
`fill_rect`, `draw_text`, `end_frame`, and event-code helpers `event_none`,
`event_quit`, `event_key_down`, `event_key_up`, `event_mouse_move`,
`event_mouse_down`, `event_mouse_up`, and `event_resize`.

Events are polled without callbacks: `0` none/timeout, `1` quit, `2` key_down,
`3` key_up, `4` mouse_move, `5` mouse_down, `6` mouse_up, `7` resize. Mouse
buttons are `1` (left), `2` (right), and `3` (middle). Rendering uses an
off-screen 32-bit backbuffer that is resized with the window and presented on
`sys_end_frame`. Invalid handles, dimensions, titles, colors, text, sizes,
timeouts, and coordinates follow guard/`--no-guards` sentinel behavior; remaining
windows are destroyed at interpreter exit.

On Windows the backend uses Win32/GDI. On POSIX, CMake detects X11 with
`find_package(X11 QUIET)`; when X11 development libraries or a display are not
available the same functions return `Unsupported`/`IoError` without breaking
the build. OS-specific code stays in `src/platform_win32.cpp` and
`src/platform_posix.cpp` behind `src/platform.hpp`; CMake selects the platform
with `-DRAHA_PLATFORM=auto|win32|posix`.

### Native FFI

Core builtins `sys_lib_open(path)`, `sys_lib_symbol(library, name)`,
`sys_lib_call_int(symbol, arg1, ... arg6)`, and `sys_lib_close(library)` load a
shared library (`.dll`/`.so`/`.dylib`), resolve a symbol, call it through the C
ABI with up to six signed 32-bit integer arguments and a 32-bit integer return
value, and unload it. These builtins require `--sys-access` or
`sysAccess = true`. Invalid handles and malformed paths/names follow the
existing guard/`--no-guards` sentinel (`-1`) behavior. OS-specific loading lives
in the platform layer (`LoadLibraryW`/`GetProcAddress` on Win32,
`dlopen`/`dlsym` on POSIX).

## Analysis, Guards, Recovery, and Strict Mode

### Static Precondition Analysis

`raha <file.rh> --analyze` runs the analyzer and a deterministic precondition
analysis over each function. It does not execute the program, insert guards, or
change runtime behavior. The report is printed in function definition order:

```text
function get(arr, i):
  requires 0 <= i < len(arr)
function divide(x, y):
  requires y != 0
function read(p):
  requires p != null
function advance(i, n):
  requires i >= 0
function noPre(x):
  (no preconditions)
```

Four kinds of parameter preconditions are detected:

- **Array index bounds:** array access `arr[index]` using a parameter in the
  index emits `0 <= index`. If the base is a known array variable or typed
  array parameter, the upper bound `< len(arr)` is added; literal array bases
  use their literal length. If the length cannot be determined, the report adds
  `(upper bound unknown)`.
- **Non-zero divisors:** a parameter in the right operand of `/` or `%` emits a
  condition such as `p != 0` or `y - 1 != 0`.
- **Pointer dereference:** `*p` where `p` is a parameter emits `p != null`.
- **Parameter-dependent loops:** comparisons in `while` or C-style `for`
  conditions emit the minimal lower bound, such as `i >= 0`. Comparisons
  combined with `and` are traversed; `or` is not used.

Type information from typed parameters guides the analysis; for untyped
parameters, array or pointer usage is inferred from operations. Preconditions
are deduplicated and sorted deterministically. When a precondition cannot be
evaluated at function entry (for example because it contains a call, nested
index, or local variable), the report adds:

```text
  note: entry check deferred to operation guard for '<precondition text>'
```

A deferred precondition is enforced by the operation guard when the operation
executes. The analysis is function-local and conservative; it does not perform
interprocedural analysis, flow-sensitive value tracking, or deep pointer
liveness analysis, and the report is advisory rather than a proof of safety.

### Runtime Guards

Guards are enabled by default. A guard violation fails fast with phase `guard`
and exit code 1:

```text
<path>: [guard] line N, col C: message
```

Guards operate at four points:

- **Function entry:** after arguments are evaluated and parameters are bound
  and converted, entry-checkable preconditions are checked. The diagnostic
  points at the call site.
- **Array index access:** every evaluated `arr[i]` checks `0 <= i < len(arr)`.
  A non-integer index is a runtime type error.
- **Division and modulo:** `/` and `%` check that the divisor is non-zero.
- **Pointer dereference:** every read or write through `*p` checks pointer
  validity and reports non-pointer values or dangling pointers specifically.

Passing `--no-guards` disables these four guard categories and restores the
corresponding runtime errors, except that invalid-free guards are always
enforced. `--no-guards` cannot be combined with `--analyze`, `--risk`, or
`--clear-cache`.

### Nonfatal Runtime Error Recovery

Recovery is enabled by default for four runtime error categories:

- **Undefined variable reads:** reading an undefined variable recovers to `0`
  with a `[recover]` warning. Assigning to an undefined variable introduces it;
  taking its address (`&x`) and calling an undefined function remain analysis
  errors.
- **Missing function return values:** using the result of a function that ends
  through a bare `return` or without `return` recovers to `0` with a warning at
  the call site. Calling such a function as a standalone statement is valid and
  does not warn.
- **Implicit incompatible numeric typing:** assigning, initializing, passing,
  or returning a numeric value into an incompatible numeric declared type
  recovers with deterministic conversion. Float-to-integer truncates toward
  zero and saturates at integer bounds; negative floats converted to
  `unsigned int` saturate to `0`; integer and unsigned values convert to
  `float` normally.
- **Uninitialized shared variables:** reading a `shared name` before assignment
  recovers to `0` and warns; assignment initializes it for later reads.

Each recovery writes a warning to standard error and execution continues:

```text
<path>: [recover] line N, col C: reason
```

A program that finishes with only recoveries exits with code 0. Fatal errors are
never recovered: out-of-bounds indexing, division/modulo by zero, invalid or
dangling pointer dereference, missing `goto` labels, redefinitions,
pointer-to-pointer violations, invalid targets, nonnumeric type mismatches, and
invalid-free guards remain fatal.

### Strict Mode

`--strict` disables recovery. The four recoverable categories fail fast with
phase `strict` and exit code 1:

```text
<path>: [strict] line N, col C: reason
```

No `[recover]` warning is printed for a strict failure. Fatal errors keep their
normal diagnostics. `--strict` may be combined with `--start` and
`--no-guards`, but not with `--analyze`.

### Diagnostics

Raha diagnostics use the format:

```text
<path>: [phase] line N, col C: message
```

The phase is `syntax`, `analysis`, `runtime`, `guard`, `strict`, or `recover`.
Recovery warnings and `[leak]` warnings are written to standard error; they do
not change a successful exit code.

## Risk Analysis

Risk analysis is read-only and never executes the program, inserts guards, or
changes runtime behavior. Scores are heuristic risk estimates intended for risk
reduction, not a proof of safety.

### Heuristic and Neural Model

The heuristic scores eight kinds of sensitive points from `1` to `10` and marks
zones: `1`–`6` `low`, `7`–`8` `boundary`, and `9`–`10` `high`. Point kinds are
array access, division/remainder, dereference, user-defined calls, `goto`,
`alloc`, `free`, and `autofree`. The built-ins `print` and `len` are not risk
points. System wrappers and builtins also produce heuristic-only kinds
`file_open` (base `4`), `file_write` (base `6`), `process_exec` (base `7`),
`time` (base `2`), and `env` (base `3`); user-shadowed names remain generic
`call` points.

Base scores are array `6`, division/remainder `6`, dereference `8`, call `4`,
`goto` `3`, `alloc` `4`, `free` `3`, and `autofree` `5`. Adjustments are
deterministic and conservative:

- `+2` when the relevant operand (or memory size) is parameter-derived or
  dynamically unknown.
- `-2` when a statically known safe constant is used, such as an in-bounds
  constant index, a non-zero constant divisor, or a safe direct `*(&x)`.
- An additional `+2` for statically known hazards such as a constant
  out-of-bounds index or a constant zero divisor.
- `+1` per enclosing loop level, capped at `+3`.
- `+1` when the point is inside an `if` condition expression.
- `+2` for a call when the target function has at least one precondition.
- `-3` when a direct guard fully covers a statically safe point or an
  entry-checkable call; `-1` when an operational guard exists but dynamic risk
  remains.
- For memory points: a baseline `+1` hazard adjustment; a known positive
  constant allocation size contributes `-2`, a known invalid constant size
  contributes `+3`, and a parameter-derived size adds `+2`.
- For system kinds: input/unsafe adjustments apply; known-safe literal
  paths/names/times and safe commands subtract `1`; dangerous constant commands
  add `3`; file/environment known-unsafe add `2`.

The deterministic neural network runs in the interpreter with embedded fixed
weights (no external runtime needed). Each point is converted to 16 integer
inputs: one-hot point kind plus `fromInput`, `inLoop`, `loopDepth`, `inIf`,
`knownSafe`, `knownUnsafe`, `hasDirectGuard`, and `hasPrecondition`. The
architecture is `16 -> 16 (ReLU) -> 1`, model version `2`, and the rounded
output is clamped to `1..10`. The final score is:

```text
finalScore = clamp(max(nnScore, heuristicScore), 1, 10)
```

The neural network can raise a heuristic score but never lower it. System-only
kinds never use the neural network (`nnScore` is `-1`/`n/a`; final equals
heuristic). If the network cannot produce a valid score, analysis falls back to
the heuristic and may warn:

```text
[nn-fallback] line <N>: <reason>; heuristic used
```

Fallback affects only scoring, never execution or guards. The optional
`tools/train_risk_nn.py` script documents how the embedded weights were
distilled and regenerates `src/risk_nn_weights.hpp`; it is not needed to build
or run Raha.

Report format groups points under `top level:` and then each function in
definition order, sorted by line and column. A program with no points prints
`(no risk points)`.

```sh
raha <file.rh> --risk
raha <file.rh> --risk --risk-debug=nn
raha <file.rh> --risk --risk-debug=heuristic
raha <file.rh> --risk --risk-debug=both
```

`--risk-debug` is valid only with `--risk`; default `--risk` renders the final
combined score. `--risk` cannot be combined with `--analyze`, `--start`,
`--no-guards`, `--strict`, `--no-cache`, `--no-gc`, `--gc-warn-only`, or
`--clear-cache`; it may be combined with `--accessibleMemory` and
`--risk-debug`.

### Runtime Effect Data Collection

`--collect-data` records executed risk points to UTF-8 JSON Lines: by default
`raha_data.jsonl` in the current working directory, or the path selected with
`--data-out=<path>`. `--data-out` is valid only with `--collect-data`.

Every record has fixed key order:

```text
line, function, point, kind, features, heuristic, nn, final, zone, outcome, effect
```

- `line` is the executed point's source line.
- `function` is the enclosing function name, or `null` at top level.
- `point` is the point's static source text.
- `kind` is `array`, `division`, `dereference`, `call`, `goto`, `alloc`,
  `free`, or `autofree`.
- `features` is the 16-element integer feature vector.
- `heuristic`, `nn`, and `final` are the scores; `zone` is `low`, `boundary`,
  or `high`.
- `outcome` is `none`, `guard`, `recover`, `leak`, or `fatal`.
- `effect` is `none` or `<class>:<detail>`.

Records are emitted only when sensitive points actually execute, in execution
order; loops emit one record per iteration. Effect classes are:

- `none`: executed normally.
- `guard:<reason>`: a guard failure occurred at the point; the guard error is
  still reported unchanged.
- `recover:<reason>`: recovery occurred while the point was active; recovery
  warnings and continuation are unchanged.
- `leak:<bytes> bytes`: at cleanup, each unfreed allocation emits an appended
  record with `outcome` `leak`, keeping the allocation point metadata. Leak
  records are produced even with `--no-gc`/`--gc-warn-only`; fatal errors
  suppress cleanup and leak records.
- `fatal:<reason>`: another fatal error at the point.

Successful OS effects are recorded with the same schema: `file_open:<path>`,
`file_write:<path>`, and `process_exec:<cmd>`. Failed, guarded, unsupported, or
optional calls emit no effect. New-kind records render `"nn":null` and keep the
old neural-network type bits zero. Records contain no timestamps, paths, raw
addresses, handles, or random identifiers, so repeated runs are byte-identical.

The data file is opened before execution. If it cannot be opened, execution does
not start and the process exits with code 1. `--collect-data` cannot be combined
with `--analyze`, `--risk`, or `--clear-cache`.

`tools/train_risk_nn_real.py` validates JSONL data (`[<path>]`, `--input
<path>`, `--min-records <N>`). It is a skeleton: with fewer than 50 labeled
records it reports insufficient data and exits 0; with enough data it prints a
`TODO` message, writes no weights, and exits 3. It does not train models.

### Analysis Cache

The deterministic on-disk analysis cache avoids repeating precondition
collection, risk heuristic scoring, neural-network risk work, guard planning,
and memory analysis when the same source and configuration run again. It stores
only analysis data — never program output, variable values, recovery results, or
runtime errors.

The cache lives in `.raha_cache` next to the source file; each entry is
`<key-hex>.cache`. It can be deleted manually at any time. `raha <file.rh>
--clear-cache` removes the whole `.raha_cache` directory for that source
location without parsing or executing the program.

The key is a SHA-256 hash of: source text, interpreter version (`raha-1.0.0`),
heuristic version (`1`), neural-network version (`2`), risk thresholds (`7` for
boundary, `9` for high), cache format version (`6`), analysis configuration
(guards, strict, accessible memory, CLI `--start`, `sysAccess`), and the
embedded `std.rh` hash. The file path is not part of the key. Changing any of
these causes a full analysis.

The cache file contains an eight-byte magic header, format version, 32-byte key,
payload length, payload SHA-256, and length-prefixed payload. The payload stores
the source hash, function preconditions with metadata and source positions,
risk reports and structured risk records (features, heuristic, neural, final
scores, package attribution), guard decision records, and memory analysis
records. Malformed, stale, or inconsistent entries, mismatched source hashes,
invalid risk records, or preconditions that cannot be rebound are silently
rejected and rebuilt.

Cache hits parse the source to build the current AST, rebind preconditions to
it, skip precondition collection and guard planning, and validate risk and
memory records against fresh scans. Neural evaluation is rerun only for cached
points whose final score is at least `7`; lower-score points reuse cached
results. Neural fallback results are never written to the cache. Cache entries
are written atomically through a temporary file; write failures are ignored.
`--no-cache` performs full analysis and neither reads nor writes entries;
`--analyze` and `--risk` are always fresh and uncached. Cache checks detect
accidental corruption and simple edits; the cache is not encrypted or
authenticated against deliberate recomputation.

### Optional Per-Package Risk Data and Models

Every Raha library can optionally carry its own risk data and model. The absence
of `raha.risk`, data, or a model produces no error, warning, or restriction, and
the program behaves as usual. No user data is collected or sent, and there is no
central trainer.

A package is any directory containing `raha.risk`; the nearest ancestor
directory of an imported `.rh` file is used to attribute its functions. Files:

- `raha.risk`: INI-like manifest with `[package]` (`name`, `version`) and
  optional `[risk]` (`data = <relative path>`, `model = <relative path>`,
  either may be `none`). Unknown sections/keys (including any attempt to
  declare trust) are rejected.
- `risk_data.jsonl`: one explicit labeled sample per line, schema `1`, with
  `package`, `version`, `function`, `kind` (`call`), `features` (16 integers),
  and `label` (`1..10`). Explicit labels are required; the absence of a guard
  or effect is never treated as a safe label. `--collect-data` emits package
  provenance (`package`, `package_version`, `package_function`, and package
  score/trust when present) to help curate data.
- `risk_model.txt`: versioned `16 -> 16 -> 1` MLP trained deterministically in
  C++ (`raha risk train <package-dir>`), with package identity, source/data
  SHA-256 hashes, and trainer version. Each covered function gets a learned
  bias entry; uncovered functions never receive a package score. Models ship
  prebuilt; Raha never trains at program runtime.

Scoring for a `Call` point resolving to a package function (attributed by the
resolved callee declaration, not by name guessing):

- No valid package model: existing heuristic/global behavior, with a
  diagnostic in `--risk-debug` if the point belongs to a package.
- Untrusted package model: `final = max(heuristic, globalNN, packageNN)` — it
  can only raise risk.
- Explicitly trusted package model: `final = clamp(packageNN, 1, 10)` — it may
  lower risk.

Only `Call` points resolving into that package are affected; non-`Call` kinds
inside package code remain under heuristic/global scoring. Calls to builtins,
stdlib, the main program, or another package are not attributed to this package.

Trust is an explicit user action stored in `raha.trust` beside the main program
file, recording package name/version and source-tree, data, and model hashes.
Editing package source, data, or model automatically invalidates trust; a
manifest can never self-declare trust. Invalid data or a stale/invalid model
only warns and ignores that model. A data-only package is inert at runtime until
someone trains a model.

```sh
raha risk train <package-dir>            # train and write the declared model file
raha risk validate <package-dir>         # validate manifest/data/model and show fit/trust
raha risk info <package-dir>             # show hashes, coverage, and trust state
raha risk trust <package-dir> --project <dir>
raha risk untrust <package-dir> --project <dir>
```

A complete sample package is in `examples/packages/math` with usage in
`examples/risk_package_use.rh` (`raha examples/risk_package_use.rh --risk
--risk-debug=both`).

## Command-Line Reference

```text
raha <file.rh> [--start <function>] [--no-guards] [--strict] [--no-cache]
     [--accessibleMemory] [--sys-access] [--no-gc | --gc-warn-only]
     [--collect-data [--data-out=<path>]]
raha <file.rh> --clear-cache
raha <file.rh> --analyze [--accessibleMemory]
raha <file.rh> --risk [--accessibleMemory] [--risk-debug=nn|heuristic|both]
```

- `--start <function>` selects the entry point from the command line.
- `--no-guards` disables the four guard categories; invalid-free guards remain.
- `--strict` disables recovery and fails fast with phase `strict`.
- `--analyze` prints the static analysis report without executing or using the
  cache. It may be combined only with `--accessibleMemory`.
- `--risk` prints the risk report without executing or using the cache. It may
  be combined with `--accessibleMemory` and `--risk-debug`.
- `--risk-debug` selects the risk report view and is valid only with `--risk`.
- `--no-cache` disables cache reading and writing.
- `--clear-cache` removes `.raha_cache` next to the source and exits without
  parsing or executing the file. It cannot be combined with other options.
- `--accessibleMemory` enables the manual memory API for normal execution,
  `--analyze`, and `--risk`; it overrides an in-code declaration.
- `--sys-access` enables direct access to `sys_*` builtins.
- `--no-gc` disables leak cleanup and warnings; `--gc-warn-only` warns without
  releasing reservations. They are mutually exclusive.
- `--collect-data` records executed risk points; `--data-out=<path>` selects
  the output file and requires `--collect-data`.

Options must follow the source path, and each option may not be repeated. Normal
execution options `--start`, `--no-guards`, `--strict`, `--no-cache`,
`--accessibleMemory`, `--sys-access`, one of `--no-gc`/`--gc-warn-only`, and
`--collect-data` (with optional `--data-out`) may be combined in any order. Any
other shape, invalid debug value, conflicting combination, or duplicate option
prints the usage line and exits with code 2.

Exit codes:

- `0`: success, including runs that recovered, completed cleanup with or
  without `[leak]` warnings, and successful `--analyze`, `--risk`, or
  `--clear-cache`.
- `1`: syntax, analysis, guard, runtime, or strict error; invalid-free guards;
  failure to open/write a `--collect-data` output file.
- `2`: invalid command-line usage or unreadable input file.

## Built-in Modules

### Networking (`import net`)

The `net` module provides raw TCP and UDP sockets behind the platform layer.
Socket handles are opaque integers separate from file/process/window/library
handles, and open sockets close at interpreter exit. `stdlib/net.rh` is embedded
and injected only when `import net` is present. Direct `sys_net_*` access
requires `sysAccess = true` or `--sys-access`.

Public wrappers: `tcp_connect(host, port, timeoutMs)`, `tcp_listen(host, port,
backlog)`, `tcp_accept(listener, timeoutMs)`, `tcp_send(handle, data,
timeoutMs)`, `tcp_recv(handle, maxBytes, timeoutMs)`, `tcp_shutdown(handle)`,
`udp_bind(host, port)`, `udp_send(handle, host, port, data)`, `udp_recv(handle,
maxBytes, timeoutMs)`, `net_wait(handle, timeoutMs, mode)`, `net_close(handle)`,
`net_local_port(handle)`, `net_last_peer_ip(handle)`,
`net_last_peer_port(handle)`, `net_resolve(host)`, `net_wait_read()`,
`net_wait_write()`, and `net_wait_both()`.

Timeouts use `-1` for infinite wait, `0` for immediate polling, and positive
milliseconds otherwise. `net_wait` returns a bitmask (`1` readable/EOF, `2`
writable, `4` error) or `0` on timeout. `tcp_recv`/`udp_recv` return a string
that may contain arbitrary bytes and is empty on EOF, timeout, or error; use
`net_wait` to distinguish readiness/EOF from timeout. Invalid handles/arguments
follow guard/`--no-guards` sentinel behavior (`-1` or empty string); network
failures such as refused connections, DNS failure, or timeouts return
sentinels rather than guard failures.

### Terminal (`import term`)

TUI support is provided as OS-level terminal primitives plus a standard-library
module. The platform builtins are `sys_term_isatty`, `sys_term_width`,
`sys_term_height`, `sys_term_raw_enable`, `sys_term_raw_disable`,
`sys_term_restore`, `sys_term_read(timeoutMs)`, and `sys_term_write(text)`.
Windows uses console modes with virtual-terminal processing; POSIX uses
`termios`, `ioctl(TIOCGWINSZ)`, and `poll`. Direct access requires `sysAccess =
true` or `--sys-access`.

`stdlib/term.rh` is injected only when `import term` is present. Wrappers:

- Lifecycle/inspection: `term_enter`, `term_leave`, `term_restore`,
  `term_isatty`, `term_width`, `term_height`, `term_size`, `term_poll_size`,
  `term_raw_enter`, `term_raw_leave`, `term_read`, `term_write`.
- Pure ANSI builders: styles `term_reset`, `term_bold`, `term_dim`,
  `term_italic`, `term_underline`, `term_reverse`; 16-color and 24-bit colors
  `term_fg`, `term_bg`, `term_fg_rgb`, `term_bg_rgb`; clearing and cursor
  movement (`term_clear_screen`, `term_clear_line`, `term_clear_to_end`,
  `term_home`, `term_move`, `term_up`, `term_down`, `term_left`, `term_right`);
  alternate screen, cursor, and mouse enable/disable; `term_repeat`,
  `term_progress`, and `term_clear_line_text`.
- Input parsing: `term_extract_keys`, `term_flush_keys`, and `term_poll` decode
  raw bytes into normalized `key` and `mouse` event maps. Keys include arrows,
  Home/End, Insert/Delete, PageUp/PageDown, F1-F12, Enter/Tab/Backspace/Esc,
  Ctrl/Alt combinations, and UTF-8 characters. Modified CSI arrows and SGR
  mouse press/release/drag/wheel events are recognized. Incomplete trailing
  escape sequences or UTF-8 characters stay in `rest` until more input arrives
  or `term_flush_keys` is called. `term_is_key` and `term_is_mouse` inspect
  events.

Raw mode coordinates with output buffering: `sys_term_write` flushes buffered
`print` output, and the interpreter restores the terminal on normal completion,
`sys_exit`, runtime errors, and destruction. An idempotent `atexit` restore
resets styles, disables mouse/bracketed-paste modes, shows the cursor, leaves
the alternate screen, and restores saved terminal modes.

### Databases (`sqlite`, `mysql`, `postgres`, `mongo`)

Each module is embedded and injected only when imported. Native adapters call
the C APIs directly: the bundled SQLite amalgamation in `third_party/sqlite/`,
the MySQL C API / MariaDB Connector/C, `libpq`, and `libmongoc` + `libbson`.
SQLite is always available; external client libraries are loaded dynamically at
runtime, so programs still start and report structured errors when a driver or
server is unavailable.

Common API per module: `sqlite_connect(map config)`, `sqlite_version()`,
`sqlite_close(conn)`, `sqlite_exec(conn, sql, params)`, `sqlite_begin(conn)`,
`sqlite_commit(conn)`, `sqlite_rollback(conn)`, and `sqlite_null()`. The same
names exist with prefixes `mysql_`, `postgres_` (e.g. `postgres_connect`,
`postgres_exec`, `postgres_null`), and MongoDB provides `mongo_connect`,
`mongo_version`, `mongo_close`, `mongo_exec`, `mongo_ping`, `mongo_find`,
`mongo_find_one`, `mongo_insert_one`, `mongo_insert_many`, `mongo_update_one`,
`mongo_update_many`, `mongo_delete_one`, `mongo_delete_many`, `mongo_count`,
`mongo_create_index`, `mongo_command`, and `mongo_null`.

Configuration maps are built with `map_new` and `map_set`:

```raha
import sqlite

cfg = map_new()
map_set(cfg, "path", ":memory:")
map_set(cfg, "busy_timeout", 1000)

conn = sqlite_connect(cfg)
if conn["ok"] == true {
    sqlite_exec(conn, "CREATE TABLE users(id INTEGER PRIMARY KEY, name TEXT, note TEXT)", [])
    sqlite_exec(conn, "INSERT INTO users(name, note) VALUES (?, ?)", ["Ali", sqlite_null()])
    result = sqlite_exec(conn, "SELECT id, name, note FROM users", [])
    print(result["rows"][0]["name"], result["nulls"][0][0])
    sqlite_close(conn)
}
```

Execution results include `columns`, `column_types`, `rows`, `nulls`,
`affected_rows`, and `last_insert_id`. A `NULL` value is sent as a parameter
with the driver's null helper and reported per row in `nulls`. Open connections
close automatically at program end, on `sys_exit`, and on runtime errors. A
missing library or connection failure returns a structured error map so programs
can degrade gracefully.

MySQL client discovery order: `RAHA_MYSQL_LIBRARY` (explicit path, which must
name a valid library on the host), normal platform loader paths, then
well-known install locations (WAMP, XAMPP, Laragon, MySQL tool directories, and
`Program Files` on Windows; standard library directories on POSIX). An invalid
explicit override reports the exact path and OS error; a missing library is a
structured connection error, not a crash.

## Frameworks

Five ordinary Raha framework packages live under `frameworks/<name>/`. Each has
a `raha.risk` manifest with `[package]` `name`/`version`, Raha sources, a README,
tests, and an example. Optional risk metadata is intentionally omitted from all
five, so they are inert packages and are never auto-trained or auto-trusted.

- `raha.web` (`frameworks/web/`): HTTP/1.1 server and network-free handler
  dispatch, routing with `:param` and `*wildcard` patterns, middleware,
  JSON/text/HTML/redirect response helpers, request query/header/body/JSON
  accessors, and traversal-safe static file serving. Import
  `frameworks/web/web.rh` as `web`.
- `raha.test` (`frameworks/test/`): TAP-style suites with named top-level test
  functions, assertion helpers that record failures and continue, summary maps,
  and `finish(summary)` for CLI exit codes. Import `frameworks/test/test.rh` as
  `t`.
- `raha.cli` (`frameworks/cli/`): command and subcommand groups, option parsing
  (`--name`, `--name=value`, `-n`, `--` terminator), generated help/version
  output, and array-based dispatch for tests. Import `frameworks/cli/cli.rh` as
  `cli`.
- `raha.template` (`frameworks/template/`): escaped `{{var}}` and raw
  `{{{var}}}` interpolation with dot paths, `{% if %}`/`{% else %}`/`{% endif
  %}` conditionals with `not`/`==`/`!=`, and nested `{% for item in items %}`
  array loops. Import `frameworks/template/template.rh` as `tpl`.
- `raha.gui` (`frameworks/gui/`): stateful application map over the standard
  GUI primitives, event and draw callbacks, headless dispatch testing, color
  helpers (`gui_rgb`, `gui_hex_color`), and a main loop. Import
  `frameworks/gui/gui.rh` as `gui`.

Main programs calling network, file, process, GUI, or `sys_exit` functionality
declare `sysAccess = true`; imported framework files never declare `sysAccess`
or `accessibleMemory`.

Run each framework's tests directly or through CTest:

```sh
build/raha frameworks/web/tests/run_tests.rh --no-cache
ctest --test-dir build --output-on-failure
```

CTest registers `raha_framework_web`, `raha_framework_test`,
`raha_framework_cli`, `raha_framework_template`, and `raha_framework_gui`, plus
C++ tests for a real localhost HTTP server (`framework_web_real_http_server`)
and `--` argument forwarding (`framework_cli_separator_arguments`).

## Package Manager

The package manager client is built into the interpreter (`src/package_manager`)
and requires no external tool. Packages install under `raha_packages/<name>/`
and are recorded in `raha.lock` (version, SHA-256, and source registry). The
default public mirror is `rhpm.coodeplus.ir`; it will move to
`pm.rahalang.com` in the future.

```sh
raha install <name>[@<version>] [--registry <url>] [--project <dir>]
raha remove <name> [--project <dir>]
raha list [--project <dir>]
raha search [query] [--project <dir>]
raha info <name> [--project <dir>]
raha update [name] [--project <dir>]
raha pack <dir> --out <file.rpkg>
raha registry build <packages-root> --out <dir> [--name <name>]
raha mirror add <url> [--name <name>] [--project <dir>]
raha mirror remove <name|url> [--project <dir>]
raha mirror list [--project <dir>]
raha mirror sync <url|name> [--out <dir>] [--project <dir>]
```

Package archives are deterministic and reproducible (`RAHA-PKG 1`); the SHA-256
of every file and of the whole archive is verified. Dangerous paths such as
`..`, absolute paths, backslashes, and drive letters are rejected in archives
and registries; extraction happens in a temporary directory followed by an
atomic move.

### Mirrors and Fallback

Mirror order is read from `<project>/raha.mirrors` (`raha-mirrors 1`, lines of
`<name> <url>`). When no mirrors file exists, the client uses `RAHA_MIRRORS`
(comma/semicolon/space separated URLs), then `RAHA_REGISTRY_URL`, then the
default `http://127.0.0.1:8787`. For `install`/`update`, the client tries
mirrors in order and falls back to the next mirror on connection errors, HTTP
errors, missing packages, size/hash mismatches, or invalid archives. Only
`http://` URLs are supported for now; TLS is expected to be terminated by a
reverse proxy such as Nginx or Caddy.

`raha mirror sync <source> --out <dir>` downloads `/api/v1/index.json`, all
listed archives, verifies sizes and SHA-256, writes the same static registry
layout (`api/v1/index.json`, `api/v1/packages/<name>.json`,
`packages/<name>/<version>/<name>-<version>.rpkg`), and can itself be served as
an independent mirror.

### Risk Training After Package Install

If the installed package has a risk manifest declaring both data and a model,
`raha risk train <pkg>` runs automatically and deterministically after a
successful install. Data-only packages are left unchanged, and no trust is ever
granted automatically. A training failure is only a warning and does not break
installation.

```sh
raha install math --registry http://rhpm.coodeplus.ir --project ./my_app
# [risk] Trained risk model for math 0.1.0 from 8 samples -> risk_model.txt

raha risk info raha_packages/math --project ./my_app
raha risk trust raha_packages/math --project ./my_app
raha risk untrust raha_packages/math --project ./my_app
```

An untrusted model can only raise risk for calls within its own package;
lowering risk requires explicit user trust and only applies to `Call` sites
entering that package. Changing source, data, or model invalidates trust.

## Registry Server and Own Mirrors

The registry server lives in `packagemanager-server/server.rh`, written in Raha
on top of `raha.web`. It serves the registry API, static registry files, the web
UI, and (when `RAHA_PM_WEBROOT` is set) the project website from `/`. It can be
run standalone or under a process manager such as systemd or PM2. Unsafe paths
such as `..`, backslashes, `%`, and `:` are rejected, and non-GET methods on
static routes receive a 405 response.

Build a static registry and run the server:

```sh
build/raha registry build examples/packages \
  --out packagemanager-server/registry \
  --name "Raha Official Registry"

RAHA_PM_PORT=8787 \
RAHA_PM_REGISTRY=packagemanager-server/registry \
RAHA_PM_WEBROOT=build/website \
build/raha packagemanager-server/server.rh
```

On Windows, set the same variables before running:

```powershell
$env:RAHA_PM_PORT="8787"
$env:RAHA_PM_REGISTRY="packagemanager-server\registry"
$env:RAHA_PM_WEBROOT="build\website"
.\build\raha.exe packagemanager-server\server.rh
```

To make a complete static copy of an existing registry:

```sh
build/raha mirror sync http://rhpm.coodeplus.ir --out my-mirror
RAHA_PM_PORT=8788 RAHA_PM_REGISTRY=my-mirror \
build/raha packagemanager-server/server.rh
```

The `my-mirror` directory uses the same static registry layout
(`api/v1/index.json`, `api/v1/packages/*.json`, and `packages/...`) and can be
served by any web server or CDN.

### Server Environment Variables

| Variable | Default | Purpose |
| --- | --- | --- |
| `RAHA_PM_HOST` | `127.0.0.1` | Bind address |
| `RAHA_PM_PORT` | `8787` | TCP listen port |
| `RAHA_PM_REGISTRY` | `registry` (or `packagemanager-server/registry`) | Static registry directory |
| `RAHA_PM_WEBROOT` | unset | Optional static website directory served at `/` |
| `RAHA_PM_UI_DIR` | `packagemanager-server/web` | Registry web UI directory |
| `RAHA_PM_MAX_REQUESTS` | `0` (forever) | Optional request limit then exit |
| `RAHA_PM_MAX_UPLOAD_BYTES` | `8388608` | Maximum `.rpkg` upload size |
| `RAHA_PM_DB_HOST` | `127.0.0.1` | MySQL host |
| `RAHA_PM_DB_PORT` | `3306` | MySQL port |
| `RAHA_PM_DB_USER` | `root` | MySQL user |
| `RAHA_PM_DB_PASSWORD` | empty | MySQL password |
| `RAHA_PM_DB_NAME` | `raha_pm` | MySQL database |
| `RAHA_MYSQL_LIBRARY` | auto-discovery | Full path to MySQL/MariaDB client shared library |
| `RAHA_PM_SECRET` | empty | Secret mixed into session token seeds |

The server reads database settings from the process environment only; it does
not load `.env` files or read a database config file. With PM2, set them in the
ecosystem `env` block and recreate the app (`pm2 delete <name>` then `pm2 start
ecosystem.config.cjs`), because a plain restart may keep the old environment.
With systemd, use `EnvironmentFile=` in the unit and run `systemctl daemon-reload`
before restarting. The MySQL client library is loaded dynamically; if it is
missing, install a client package (`libmariadb3` or equivalent) and set
`RAHA_MYSQL_LIBRARY` to the full versioned `.so` path when needed.

When local MySQL is reachable, the server supports accounts, sign-in/registration,
package publishing, and deletion. When MySQL is unavailable, browsing and
downloads still work and the same endpoints degrade cleanly to the read-only
status path. `GET /api/v1/status` reports `mysql_available`, `mysql_database`,
`mysql_server`, and `mysql_error`.

The server is built on `raha.web`, which also provides the full web UI. The
website and mirrors are plain static files and can sit behind Nginx/Caddy with
TLS.

## Project Website

The English static project website source lives in `website/` (home,
documentation, package-manager guide, server/mirror guide, and OS-aware
download page). The `raha_website` build target (built by default) copies it to
`build/website`, creates `build/RahaLang.zip`, and places a copy at
`build/website/downloads/RahaLang.zip` for the download page. The site has no
external dependencies and can be served by the Raha registry server via
`RAHA_PM_WEBROOT=build/website` or by any static web server or CDN.

## Testing

The CTest suite covers the interpreter, language, cache, neural model, risk
package, package manager, platform separation, terminal and database modules,
the five frameworks, the registry server (including a real localhost
integration with the Raha server), the training script, and the website.

```sh
ctest --test-dir build --output-on-failure
```

When local MySQL is reachable, the suite also exercises the registry web UI:
registration, session cookies, `.rpkg` upload validation and indexing,
ownership enforcement on delete, and logout against a test database. When
MySQL is unavailable, those requests degrade cleanly to the read-only status
path.

The package manager tests cover deterministic archive packing, round-trip
extraction, tamper rejection, unsafe archive paths, registry building/parsing,
automatic risk training semantics, mirror configuration, and real localhost
integration against `packagemanager-server/server.rh`: health check, install
with automatic risk training and lockfile, mirror sync, serving the mirror, and
installing from the mirror.

## Security and Design Guarantees

- Package archives are deterministic and reproducible (`RAHA-PKG 1`); the
  SHA-256 of every file and of the whole archive is verified.
- Dangerous paths such as `..`, absolute paths, backslashes, and drive letters
  are rejected in archives and registries; extraction happens in a temporary
  directory followed by an atomic move.
- Installing a package with `raha.risk` data and a model automatically trains
  the risk model after installation; training failures are only warnings and
  never grant automatic trust.
- No user data is collected or sent, and there is no central trainer. Per-package
  models are optional and inert unless explicitly trusted.
- Guards, recovery, static analysis, leak cleanup, and risk scoring reduce risk;
  they do not prove absolute safety. Passing guards does not guarantee that a
  program cannot fail for some input.
- The registry and mirrors are plain static files and can sit behind Nginx or
  Caddy with TLS. Only `http://` URLs are supported by the client; terminate TLS
  at a reverse proxy.
- The analysis cache stores only analysis data and uses checksums for accidental
  corruption; it is not encrypted or authenticated against deliberate
  recomputation and is not a security boundary.
