# Raha Lang

Raha Lang is a small interpreter for the Raha programming language, written in C++17. It implements the stage 1 language core, the stage 2 control-flow and pointer extensions, the stage 3 static precondition analysis, the stage 4 runtime guards, the stage 5 nonfatal runtime recovery policy, the stage 6 deterministic risk heuristic, the stage 7 deterministic analysis cache, the stage 8 deterministic neural-network risk model integrated with the heuristic and cache, the stage 9 manual memory management API with `Handle` values, `accessibleMemory`, `autofree`, and leak cleanup, the stage 10 memory-risk coverage that adds `alloc`, `free`, and `autofree` points to `--risk`, the heuristic, the neural network, and the cache, the stage 11 effect-data collection (`--collect-data` and `--data-out`) with a non-training training-script skeleton, the stage 12 measured interpreter speed optimizations (buffered output and analyzer-assigned variable slots) that preserve all stage 1 through stage 11 behavior and output, and the stage 13 operating-system abstraction layer (`sys_*` builtins, embedded `stdlib/std.rh` wrappers, `string` values, `len`, `--sys-access`, OS guards, effect collection, and expanded `--risk` coverage). Framework prerequisites are also included: first-class named function values and indirect calls, ordered string-keyed maps, namespaced file imports with `as`, and JSON, string, and conversion built-ins.

## Building and Testing

The project uses CMake and Ninja. A C++17 compiler is required.

```
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Debug
cmake --build build
ctest --test-dir build --output-on-failure
```

On Windows the resulting binaries are `build/raha.exe` and `build/raha_tests.exe`. On other platforms they are `build/raha` and `build/raha_tests`. The test executable can also be run directly with `build/raha_tests`.

## Running Programs

```
raha <file.rh> [--start <function>] [--no-guards] [--strict] [--no-cache] [--accessibleMemory] [--no-gc | --gc-warn-only] [--collect-data [--data-out=<path>]]
raha <file.rh> --clear-cache
raha <file.rh> --analyze [--accessibleMemory]
raha <file.rh> --risk [--accessibleMemory] [--risk-debug=nn|heuristic|both]
```

The optional `--start <function>` argument selects the program entry point from the command line. The optional `--no-guards` argument disables the stage 4 runtime guards and restores the stage 3 runtime checks and messages, except that stage 9 invalid-free guards are always enforced. The optional `--strict` argument disables stage 5 recovery so recoverable runtime errors fail fast with the `strict` phase. The `--analyze` option runs the static precondition analysis and prints its report without executing the program or using the cache. The `--risk` option runs the mandatory stage 6, stage 8, and stage 10 risk analysis and prints its report without executing the program or using the cache. `--risk-debug=nn`, `--risk-debug=heuristic`, and `--risk-debug=both` select the stage 8 risk report view and are accepted only together with `--risk`. Normal execution uses the stage 7 analysis cache and always includes the stage 8 neural-network risk model for both general and stage 10 memory risk points. `--no-cache` disables cache reading and writing so execution always performs full analysis, while `--clear-cache` removes the `.raha_cache` directory next to the source file and exits without parsing or executing the program.

The stage 9 `--accessibleMemory` option enables the manual memory API for normal execution, `--analyze`, and `--risk`; it overrides an in-code `accessibleMemory` declaration (see Stage 9). `--no-gc` completely disables leak cleanup and leak warnings for normal execution, while `--gc-warn-only` emits leak warnings without releasing reservations. `--no-gc` and `--gc-warn-only` are distinct options and may not be combined with each other. The stage 11 `--collect-data` option records executed risk points to a JSONL data file (see Stage 11). `--data-out=<path>` selects that file and is valid only together with `--collect-data`; without it, data is written to `raha_data.jsonl` in the current working directory.

These options must follow the source path as shown above, and each option may not be repeated. `--start`, `--no-guards`, `--strict`, `--no-cache`, `--accessibleMemory`, one of `--no-gc` or `--gc-warn-only`, and `--collect-data` (optionally with `--data-out=<path>`) may be combined in any order for normal execution. `--analyze` may be combined only with `--accessibleMemory`; it cannot be combined with `--start`, `--no-guards`, `--strict`, `--no-cache`, `--no-gc`, `--gc-warn-only`, `--collect-data`, `--data-out`, or `--clear-cache`. `--risk` may be combined with `--accessibleMemory` and `--risk-debug`; it cannot be combined with `--analyze`, `--start`, `--no-guards`, `--strict`, `--no-cache`, `--no-gc`, `--gc-warn-only`, `--collect-data`, `--data-out`, or `--clear-cache`. `--risk-debug` cannot be used without `--risk`. `--clear-cache` cannot be combined with any other option, including `--accessibleMemory`, `--no-gc`, `--gc-warn-only`, `--collect-data`, and `--data-out`. `--data-out` cannot be used without `--collect-data`. Any other argument shape, invalid debug value, conflicting combination, or duplicate option prints the usage line and exits with code 2. An unreadable source file also exits with code 2.

Exit codes:

- `0`: program finished successfully, including runs that recovered from recoverable errors, runs that completed leak cleanup with or without `[leak]` warnings, and a successful `--analyze`, `--risk`, or `--clear-cache` operation
- `1`: a Raha syntax, analysis, guard, runtime, or strict error occurred, including invalid-free guard errors reported even with `--no-guards`; also a data-collection output file that cannot be opened or written
- `2`: invalid command-line usage or unreadable input file

Raha diagnostics use the format:

```
<path>: [phase] line N, col C: message
```

The phase is `syntax`, `analysis`, `runtime`, `guard`, or `strict`. Default recovery warnings use the format:

```
<path>: [recover] line N, col C: reason
```

Recovery warnings are written to standard error while execution continues. Stage 9 leak cleanup warnings also use standard error and the `[leak]` prefix described in Stage 9; they do not change a successful exit code. Language errors and strict failures stop execution and exit with code 1.

## Language Summary

### Variables and Types

Variables are introduced by assignment and can be declared locally in the current scope with `:=`.

```
x = 10
y := 20
```

Typed declarations require an initializer and support `int`, `unsigned int`, `float`, `bool`, `array`, `map`, `func`, `ptr`, and `Handle` (stage 9 memory handles):

```
int n = 5
unsigned int u = 7
float f = 1.5
bool flag = true
array items = [1, 2, 3]
ptr p = &n
```

Adding `fixed` locks a variable to its declared type:

```
fixed int counter = 0
counter = 1
```

Untyped assignments may change the dynamic type of a variable unless it is `fixed`. Typed assignments, initializers, comparisons, arithmetic, and condition checks follow the static and runtime rules of the language. Integer overflow, unsigned underflow, and negative unsigned values remain runtime errors. Out-of-bounds array indexing, division or modulo by zero, and invalid pointer dereference are reported as guard errors by default; with `--no-guards` they are reported as runtime errors. `Handle` declarations and parameters are part of the stage 9 memory API and require `accessibleMemory` to be enabled; `Handle` values are distinct from `ptr` values and from all numeric and boolean types. Invalid `free` calls are always reported as guard errors even with `--no-guards` (see Stage 9).

### Expressions and Statements

Supported expressions include numeric and boolean literals, array literals, variables, parentheses, unary `-` and `not`, binary arithmetic, comparisons, `and`/`or`, array and map indexing, function calls (including indirect calls through function values), the built-in `print`, the built-in `len`, and, when accessible memory is enabled, the built-in `alloc` and `free`.

`print` accepts any number of arguments and writes them space-separated on one line. `len` returns the length of an array. `alloc` and `free` are described in Stage 9 and are reserved built-in names in every scope.

Blocks can use braces or colon indentation. Both styles cannot be mixed inside the same block.

```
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

Control flow includes `if`/`else`, `while`, C-style `for`, `for i in start..end`, `for i in array`, `for v of array`, and `foreach v in array`. Functions accept untyped parameters and may return values with `return`. Function definitions are allowed only at top level.

Function parameters may also declare a type using the same type names as typed variable declarations, with an optional `fixed` modifier:

```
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

Typed parameters are checked at the call site when the argument has a statically known type, and again at runtime when the argument comes from a dynamically typed expression. A `fixed` parameter cannot later be assigned a value of another type. Untyped parameters remain dynamically typed as before.

### Framework Prerequisites

Named functions are first-class values. A function name can be assigned, stored in arrays or maps, passed as an argument, returned from another function, and called through a variable with `f(...)`:

```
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

Function values are references to named top-level functions; anonymous function literals and nested function definitions are not part of the language. A value that is not a function produces a runtime error when called.

Maps are ordered string-keyed collections with reference semantics, so assignments through one variable are visible through aliases. Use `map` for typed declarations, `m["key"]` for indexing and assignment, and the map built-ins `map_new`, `map_get(map, key[, default])`, `map_set(map, key, value)`, `map_has`, `map_delete` (also spelled `map_remove`), `map_keys`, and `map_len`. Missing keys are runtime errors unless `map_get` is given a default; iterating with `map_keys` returns keys in sorted order.

```
map person = map_new()
person["name"] = "Raha"
person["age"] = 2
print(map_get(person, "name"), map_has(person, "name"), map_len(person))
```

Files can be imported into a namespace with `import "path.rh" as name`. Namespaced imports expose the imported file's top-level functions and variables as `name.symbol`, do not leak those names into the global scope, and still include transitive imports used by that file. Plain `import "path.rh"` keeps the original behavior and expands imported top-level names into the global scope. Imported files cannot contain `sysAccess` or `accessibleMemory` declarations.

```
import "math.rh" as math
print(math.add(2, 3))
```

Global conversion and JSON helpers are available alongside the standard library: `to_string`, `to_int`, `to_float`, `to_bool`, `json_parse`, and `json_stringify`. JSON objects become maps, JSON arrays become arrays, JSON `null` becomes integer `0`, and `json_stringify` encodes maps in sorted-key order. Invalid JSON and values that cannot be represented in JSON (such as functions or non-finite floats) are runtime errors.

String helpers are `str_split(text, separator)`, `str_join(array, separator)`, `str_trim`, `str_lower`, `str_upper`, `str_contains`, `str_starts_with`, `str_ends_with`, `str_index_of`, `str_replace(text, search, replacement)`, and `str_substr(text, start, length)`. String helpers and conversion helpers are ordinary built-ins that yield to user-defined functions with the same name.

### Frameworks

Five ordinary Raha framework packages live under `frameworks/<name>/`. Each has a
`raha.risk` manifest (`[package]` `name`/`version`), Raha sources, a README, tests,
and an example. Optional risk metadata is intentionally omitted from all five, so
they are inert packages and are never auto-trained or auto-trusted.

- `raha.web` (`frameworks/web/`): HTTP/1.1 server and network-free handler dispatch,
  routing with `:param` and `*wildcard` patterns, middleware, JSON/text/HTML/redirect
  response helpers, request query/header/body/JSON accessors, and traversal-safe
  static file serving. Import `frameworks/web/web.rh` as `web`.
- `raha.test` (`frameworks/test/`): TAP-style suites with named top-level test
  functions, assertion helpers that record failures and continue, summary maps, and
  `finish(summary)` for CLI exit codes. Import `frameworks/test/test.rh` as `t`.
- `raha.cli` (`frameworks/cli/`): command and subcommand groups, option parsing
  (`--name`, `--name=value`, `-n`, `--` terminator), generated help/version output,
  and array-based dispatch for tests. Import `frameworks/cli/cli.rh` as `cli`.
- `raha.template` (`frameworks/template/`): escaped `{{var}}` and raw `{{{var}}}`
  interpolation with dot paths, `{% if %}`/`{% else %}`/`{% endif %}` conditionals
  with `not`/`==`/`!=`, and nested `{% for item in items %}` array loops. Import
  `frameworks/template/template.rh` as `tpl`.
- `raha.gui` (`frameworks/gui/`): stateful application map over the standard GUI
  primitives, event and draw callbacks, headless dispatch testing, color helpers
  (`gui_rgb`, `gui_hex_color`), and a main loop. Import `frameworks/gui/gui.rh` as
  `gui`.

Main programs that call network, file, process, GUI, or `sys_exit` functionality
declare `sysAccess = true`; imported framework files never declare `sysAccess` or
`accessibleMemory`. Program-specific arguments are passed after `--` and read with
`command_args()` (or `sys_args()`):

```
raha app.rh -- greet Raha --loud
```

Run each framework's tests directly or through CTest:

```
build/raha frameworks/web/tests/run_tests.rh --no-cache
cmake --build build --config Debug
ctest --test-dir build --output-on-failure
```

CTest registers `raha_framework_web`, `raha_framework_test`, `raha_framework_cli`,
`raha_framework_template`, and `raha_framework_gui`, plus C++ tests for a real
localhost HTTP server (`framework_web_real_http_server`) and `--` argument forwarding
(`framework_cli_separator_arguments`).

### Comments

Both line comments and block comments are supported by the lexer.

## Stage 2 Features

### Labels and goto

Functions may contain `label name:` declarations and `goto name` statements.

```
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

Labels are function-scoped: different functions may reuse the same label name, but labels from one function are not visible in another. A duplicate label in one function is an analysis error, and a `goto` whose target is missing in the current function is an analysis error. `label` and `goto` at top level are analysis errors.

Jumps out of and into nested blocks are allowed without structured restrictions. Execution follows the flat instruction stream of the function: scopes that are left are closed and their local storage is released, while scopes that are entered are made available. Jumping into a block skips any statements before the target label in that block.

### Pointers

Raha supports simple pointers to local scalar variables.

```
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
- `ptr p = &x` is the optional typed pointer declaration.
- `*p` reads the value stored in the pointed-to variable.
- `*p = expr` writes a scalar value through the pointer.

The address operator is restricted to local non-array scalar variables. Taking the address of an array, an array element, a function, a pointer, or a `Handle` variable is not allowed. Pointer-to-pointer declarations such as `ptr ptr p` and repeated dereference such as `**p` are analysis errors.

Statically known pointer values cannot be used with arithmetic, ordered or equality comparisons, logical operators, indexing, or condition contexts; these are analysis type errors. If a pointer value reaches an operation only through dynamically typed parameters or unknown return types, the interpreter reports a guard error by default or the corresponding runtime error with `--no-guards`. `Handle` values are also not pointers: they cannot be mixed with `ptr` values, dereferenced, indexed, addressed, or used in unary, binary, or condition contexts (see Stage 9).

Pointer cells carry an identity and generation counter. Local storage is invalidated when its scope exits, so a pointer that outlives its target becomes dangling. Dereferencing a non-pointer value or a dangling pointer is reported as a pointer guard error by default and as a runtime error with `--no-guards`. There is no `null` literal and no `ptr p = 0` special case; invalid pointer values are detected dynamically on dereference. See the stage 4 section for the complete null-equivalent semantics.

Assigning through a dereferenced pointer respects `fixed` type locks on the target variable. Assigning a pointer, an array, or a `Handle` through `*p` is rejected because pointers refer only to scalar variables.

### Program Entry Point

A top-level declaration `startPoint = functionName` selects the program entry point:

```
startPoint = main

function main() {
    print(42)
}
```

`startPoint` may appear before or after the function definitions. Its target must be a defined top-level function with no parameters. A missing target, a non-function target, a parameterized target, a duplicate `startPoint` declaration, or `startPoint` inside a function or nested block is an analysis error.

The precedence order for entry point selection is:

1. `--start <function>` on the command line
2. in-code `startPoint = functionName`
3. normal top-level execution when neither is present

Both the CLI target and any in-code `startPoint` are always validated. Even when `--start` overrides an in-code `startPoint`, an invalid in-code target or duplicate in-code declaration is still an analysis error, and an invalid CLI target is an analysis error.

When an entry point is active, top-level function definitions are registered and top-level global variable declarations and initializers are executed. All other top-level executable statements, including standalone calls and `print` statements, loops, conditionals, and pointer write statements, are skipped. After top-level setup, the selected parameterless function is called. Without an entry point, top-level statements execute normally in source order.

## Stage 3 Features

### Static Precondition Analysis

The command `raha <file.rh> --analyze` runs the analyzer and then a deterministic precondition analysis over each function in the file. It does not execute the program, insert guards, or change runtime behavior. Beginning with stage 4, the same analysis supplies the function-entry guard preconditions, but `--analyze` itself remains report-only and its output for simple preconditions is unchanged from stage 3. The report is printed in function definition order:

```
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

The analysis detects four kinds of parameter preconditions:

- **Array index bounds:** when an array access `arr[index]` uses a parameter in the index expression, the analyzer emits `0 <= index`. If the array base is a known array variable (a typed array parameter, an untyped parameter used as an index base, or a local variable known to hold an array), the upper bound ` < len(arr)` is added. For a literal array base, the literal length is used. When the length cannot be determined, the analyzer prints the lower bound followed by ` (upper bound unknown)`.
- **Non-zero divisors:** when a parameter occurs in the right operand of `/` or `%`, the analyzer emits a condition of the form `p != 0`. For a compound right operand the whole expression is printed, for example `y - 1 != 0`.
- **Pointer dereference:** when `*p` is used and `p` is a parameter, the analyzer emits `p != null`. Pointer validity is not analyzed more deeply at this stage.
- **Parameter-dependent loops:** when a `while` or C-style `for` condition compares a parameter in a loop-bound position (such as `i < n`, `i <= n`, `n > i`, `n >= i`, or a comparison against a non-negative bound), the analyzer emits the minimal lower bound `i >= 0`. Comparisons combined with `and` are traversed; no claim is extracted from `or`.

Type information from typed parameters guides the analysis. For untyped parameters, the analysis infers array or pointer usage from the operations applied to the parameter. The precondition report contains only parameter names, not their declared types. Local variables shadowing a parameter name are not treated as that parameter. Preconditions are deduplicated and sorted deterministically by category and text, so repeated analysis of the same source produces identical output.

When a reported precondition cannot be evaluated at function entry, for example because it contains a function call, a nested index or dereference, or a local variable or local array base that does not exist before the body runs, the analyzer adds a note immediately after that `requires` line:

```
function localArray(i):
  requires 0 <= i < len(arr)
  note: entry check deferred to operation guard for '0 <= i < len(arr)'
```

A deferred precondition is still enforced when its operation executes; it is checked by the operation guard rather than at function entry. Entry-checkable preconditions print only their `requires` line, so the stage 3 analyze output for existing simple cases is preserved.

The analysis is function-local and conservative. It does not perform interprocedural analysis, flow-sensitive value tracking, or deep pointer liveness analysis, and the printed preconditions are advisory information rather than a proof of safety.

Syntax and analysis errors are reported in the same phase format and with a nonzero exit code as in earlier stages. Programs that fail only at runtime can still be analyzed successfully because `--analyze` never executes them. Intentionally invalid syntax or analysis examples continue to fail in analyze mode.

## Stage 4 Features

### Runtime Guards

Stage 4 adds optional runtime guards that are enabled by default. A guard violation fails fast: execution stops immediately, the diagnostic phase is `guard`, the process exits with code 1, and the message identifies the function or top level, the guard operation, and the reason. The format is:

```
<path>: [guard] line N, col C: message
```

Guards are deterministic and conservative. Running the same program with the same inputs produces the same guard result and diagnostic. When all entry preconditions hold and execution does not violate a guard, the program output is identical to stage 3. Passing the guards is not a proof of safety and does not guarantee that a program can never fail for some input; the guards only check the specific conditions described here.

Guards operate at four points:

- **Function entry:** after arguments are evaluated and parameters are bound and converted to their declared types, but before the function body starts. Entry guards check the entry-checkable stage 3 preconditions: array index bounds, non-zero divisors, non-null pointers, and loop lower bounds such as `n >= 0`. The reported line and column are the call site. For example, calling `get` with index 5 for an array of length 3 reports `precondition guard failed at entry to function 'get': 0 <= i < len(arr) (index expression evaluated to 5, len(arr) = 3)`. Preconditions containing function calls, nested indexing or dereference, or local variables and local array bases are deferred because those values are not available at function entry; `--analyze` marks them with a note, and the corresponding operation guard enforces them when the operation executes.
- **Array index access:** every evaluated array access `arr[i]` checks that the integer index is in `0 <= i < len(arr)`. A violation reports `array index guard failed in function 'name': index 5 out of bounds for array of length 3` or `at top level` outside a function. A non-integer index remains a runtime type error.
- **Division and modulo:** `/` and `%` check that their divisor is non-zero before dividing. A violation reports `division guard failed ...: divisor is zero` or `modulo guard failed ...: divisor is zero`.
- **Pointer dereference:** every read or write through `*p` checks pointer validity. A non-pointer value, an invalid pointer target, or a dangling pointer reports `pointer guard failed ...` with the specific reason. Non-pointer values are reported as `cannot dereference non-pointer value (got int)` and dangling pointers as `dangling pointer (target is no longer alive)`.

`goto` targets and labels are already checked by static analysis, so no separate `goto` guard is needed.

Stage 9 adds one exception to the guard model: invalid `free` calls always report a `[guard]` error, even when `--no-guards` is passed. The free guard checks the dynamic argument type, whether the handle was ever allocated, and whether it was already freed. It is not one of the four stage 4 guard categories and is not disabled by `--no-guards` (see Stage 9).

### Null-Equivalent Invalid Pointers and Deferred Checks

Raha has no `null` literal, no pointer casts, and no `ptr p = 0` special case. The stage 3 precondition text `p != null` therefore represents pointer validity rather than a comparison with a literal value. In stage 4, the null-equivalent invalid pointer cases are:

- a non-pointer value reaching a dereference through dynamically typed code, such as an `int` returned by an untyped function and then stored in an untyped variable used with `*p`;
- an invalid pointer whose target does not exist or is not alive;
- a dangling pointer whose target cell was released when its scope exited.

For example, if `p = identity(5)` produces the integer `5` and the program evaluates `*p`, the default pointer guard reports `[guard] ... pointer guard failed ...: cannot dereference non-pointer value (got int)`, while `--no-guards` reports the stage 3 runtime error `invalid pointer dereference: value is not a pointer (got: int)`.

A precondition marked as deferred in the `--analyze` report is not ignored. For example, if an index expression calls a helper function, the entry guard cannot evaluate it before the body runs, so the array access itself performs the bounds guard when it executes. The `--analyze` report adds `note: entry check deferred to operation guard for '<precondition text>'` after that `requires` line. Simple entry-checkable preconditions keep the stage 3 report text unchanged, and `--analyze` still never executes the program or triggers guards.

### Disabling Guards

Passing `--no-guards` disables the four stage 4 guard categories and restores the stage 3 runtime checks and diagnostics exactly, except that stage 9 invalid-free guards are always enforced. `--no-guards` may be combined with `--start`, `--no-gc`, `--gc-warn-only`, and `--accessibleMemory` for normal execution, but it cannot be combined with `--analyze`, `--risk`, or `--clear-cache`; these combinations are usage errors that print the usage line and exit with code 2.

With default guards, an out-of-bounds access in `07_out_of_bounds.rh` reports a `[guard]` error at line 3, while `--no-guards` reports the stage 3 `[runtime]` out-of-bounds error. The same comparison applies to division or modulo by zero, invalid pointer dereference, dangling pointer dereference, and function-entry preconditions; the guard forms fail at entry or at the operation, while the stage 3 forms fail later at the original runtime check.

## Stage 5 Features

### Nonfatal Runtime Error Recovery

Stage 5 enables deterministic nonfatal recovery by default. Only four runtime error categories are recoverable:

- **Undefined variable reads:** reading a variable that is not defined recovers to the default value `0`. Assigning to an undefined variable still introduces a variable as before, taking its address (`&x`) and calling an undefined function are still analysis errors, and each undefined read produces its own warning.
- **Missing function return values:** using the result of a function that ends through a bare `return` or without a `return` recovers to `0`. The warning is reported at the call site. Calling such a function as a standalone expression statement is still valid and does not warn.
- **Implicit incompatible numeric typing:** assigning, initializing, passing, or returning a numeric value into an incompatible numeric declared type recovers with a deterministic conversion and warning. Float-to-integer conversions truncate toward zero and saturate at the integer bounds; negative floats converted to `unsigned int` saturate to `0`; integer and unsigned values convert to `float` by ordinary conversion.
- **Uninitialized shared variables:** `shared name` without an initializer declares a shared variable in the target scope with no value. Reading it before assignment recovers to `0` and warns; assignment initializes the variable for later reads.

Each recovery writes a `[recover]` warning to standard error with the source path, line, column, and reason, and execution continues. A program that finishes with only recoveries exits with code 0. Healthy programs produce exactly the same output as stage 4 and no `[recover]` warnings.

Fatal errors are never recovered or hidden. Out-of-bounds array indexing, division or modulo by zero, invalid or dangling pointer dereference, missing `goto` labels, redefinitions, pointer-to-pointer violations, invalid targets, nonnumeric type mismatches, and stage 9 invalid-free guards remain fatal. With guards enabled these keep their `[guard]` diagnostics; with `--no-guards` they keep their `[runtime]` diagnostics, except invalid-free guards which remain `[guard]` errors. If a recoverable warning occurs before a fatal failure, the fatal error still stops execution and determines the exit code, and stage 9 leak cleanup does not run after a fatal failure.

Syntax, label, structural, and non-deferrable analysis errors are still reported during analysis before execution starts. Only undefined variable value reads and implicit incompatible numeric typing are deferred from the execution-mode analyzer to runtime recovery. The `--no-guards` option changes only guard diagnostics and does not change recovery behavior, so guards and recovery are orthogonal and either can be combined with `--start`.

### Strict Mode

Passing `--strict` disables recovery. The four recoverable categories fail fast with the `strict` phase diagnostic:

```
<path>: [strict] line N, col C: reason
```

No `[recover]` warning is printed for a strict failure. Strict failures exit with code 1. Fatal errors keep their normal `[guard]`, `[runtime]`, or analysis diagnostics. The `--strict` option may be combined with `--start` and `--no-guards`, but not with `--analyze`.

### Analyzer Mode Unchanged

`raha <file.rh> --analyze` keeps the stage 3 report and the strict stage 4 analysis behavior unchanged. Recoverable undefined reads and numeric type mismatches still fail analysis in `--analyze` mode, and valid programs that rely only on runtime recovery continue to be analyzed with the same report format. Combining `--analyze` with `--strict`, `--no-guards`, or `--start` is a usage error with exit code 2.

## Stage 6 Features

### Deterministic Risk Heuristic

Stage 6 adds a read-only heuristic that assigns each sensitive point a deterministic score from `1` to `10` and marks boundary regions. It only produces information: it does not execute the program, insert or enable new guards, change recovery behavior, or alter the interpreter. The scores are heuristic risk estimates intended for risk reduction, not a proof of safety.

The heuristic reports eight kinds of sensitive points:

- array access `arr[i]`
- division and remainder `x / y` and `x % y`
- dereference `*p`
- user-defined function calls, scored using stage 3 preconditions
- `goto` statements
- memory allocation `alloc(size)`
- memory release `free(handle)`
- an `autofree` declaration `autofree x = alloc(size)`, reported as one exclusive `autofree` point

The built-in `print` and `len` calls are not reported as risk points. Since stage 10, `alloc`, `free`, and `autofree` are reported as memory risk points; `accessibleMemory` declarations themselves are not risk points. Each point is evaluated as:

```
risk = clamp(base + adjustments, 1, 10)
```

Base scores are `6` for array access, `6` for division or remainder, `8` for dereference, `4` for a call, `3` for `goto`, `4` for `alloc`, `3` for `free`, and `5` for `autofree`. Adjustments are deterministic and conservative:

- `+2` when the index, divisor, or pointer is dynamically unknown, including values derived from function parameters.
- `-2` when the index or divisor is a statically known safe constant, such as `arr[0]` with a known array length and in-bounds index, or a non-zero constant divisor. A dereference of a direct address-of expression such as `*(&x)` is also treated as a known safe point.
- An additional `+2` for statically known hazards such as a constant out-of-bounds index or a constant zero divisor.
- `+1` per enclosing loop level, capped at `+3` for nested loops. Loop conditions and bodies count as inside the loop.
- `+1` when the point is inside an `if` condition expression; points in the `if` body do not receive this adjustment.
- `+2` for a function call when the target function has at least one stage 3 precondition.
- `-3` when a stage 4 guard directly covers the risk: statically safe points whose operation guard always passes, or calls whose target preconditions are all entry-checkable and checked by the entry guard.
- `-1` when an operational guard exists but dynamic risk remains: array accesses, division or remainder, and dereferences with unknown or parameter-derived operands, or calls whose target preconditions are deferred.
- Calls to functions without preconditions and `goto` statements have no guard adjustment.

Memory risk points use the same loop-depth and `if`-condition context adjustments as the other point kinds, plus their own memory adjustments. A memory point has a baseline hazard adjustment of `+1`; a parameter-derived allocation size adds `+2`, while a statically known positive constant allocation size applies `-2` (changing the hazard adjustment from `+1` to `-1`). A statically known invalid constant size changes the hazard adjustment to `+3`. For example, `alloc(64)` scores `4 + 1 - 2 = 3 (low)`, `alloc(n)` for a parameter `n` scores `4 + 1 + 2 = 7 (boundary)`, `free(h)` scores `3 + 1 = 4 (low)`, `autofree x = alloc(64)` scores `5 + 1 - 2 = 4 (low)`, and `autofree x = alloc(n)` scores `5 + 1 + 2 = 8 (boundary)`. An `alloc(n)` in one loop level scores `8 (boundary)` and in two loop levels scores `9 (high)` after clamping to `1` through `10`.

Scores `1` through `6` are labeled `low`, scores `7` through `8` are labeled `boundary`, and scores `9` through `10` are labeled `high`. The label is always printed. For example:

```
top level:
  line 5: get([10, 20, 30], 1) risk=3 (low)
function get(arr, i):
  line 2: arr[i] risk=7 (boundary)
function read(p):
  line 2: *p risk=9 (high)
```

Points are grouped under `top level:` first and then under each function in definition order. Functions without risk points are omitted. Within a group, points are sorted by line and column. If the whole program has no risk points, the report is exactly `(no risk points)`. Repeating the analysis on the same source always produces the same report.

The `--risk` option uses the execution-mode analyzer, so recoverable undefined reads and implicit numeric mismatches from stage 5 do not prevent a risk report. Syntax errors, missing `goto` labels, pointer-depth violations, redefinitions, invalid start targets, memory access errors, and other structural errors still stop the report with their normal diagnostics. `--risk` cannot be combined with `--analyze`, `--start`, `--no-guards`, `--strict`, `--no-cache`, `--no-gc`, `--gc-warn-only`, or `--clear-cache`; it may be combined with `--accessibleMemory` and `--risk-debug`. Those invalid combinations print the usage line and exit with code 2. `--analyze` remains strict and unchanged apart from stage 9 memory access rules, and normal execution with or without `--risk` keeps identical output and guard behavior.

## Stage 7 Features

### Deterministic Analysis Cache

Stage 7 adds a deterministic on-disk analysis cache that avoids repeating stage 3 precondition collection, stage 6 and stage 10 risk heuristic scoring, stage 8 and stage 10 neural-network risk work, stage 4 guard decision planning, and stage 9 memory analysis when the same source is run again with the same configuration. The cache only stores analysis data. It never stores program output, variable values, runtime recovery results such as the default recovery value `0`, or runtime errors. It is a performance and analysis-reuse mechanism for risk reduction, not a proof of safety and not a security boundary.

The cache lives in a `.raha_cache` directory next to the source file. Each cache entry is named `<key-hex>.cache` inside that directory. The directory can be deleted manually at any time without harming the program, and `raha <file.rh> --clear-cache` removes the whole `.raha_cache` directory for that source location without parsing or executing the program. Because the directory is shared by all source files in the same folder, clearing it removes all cached entries for that folder.

The composite cache key is a SHA-256 hash computed from a canonical serialization of:

- the complete source text of the `.rh` file
- the interpreter version identifier `raha-0.10.0`
- the risk heuristic version identifier, currently `1`
- the neural-network risk model version identifier, currently `2`
- the risk thresholds `7` for `boundary` and `9` for `high`
- the cache format version, currently `4`
- the execution configuration that affects analysis: whether guards are enabled, whether strict mode is enabled, whether `--accessibleMemory` is enabled, and the CLI `--start` function name if any

The file path is not part of the key and is not stored in the cache content, so moving the same source and configuration to another directory reuses the same key. Changing the source, interpreter version, heuristic version, neural-network version, risk thresholds, format version, `--no-guards`, `--strict`, `--accessibleMemory`, or `--start` changes the key and causes a full analysis instead of a cache hit. The SHA-256 implementation is self-contained and uses only the C++17 standard library; no external hashing library is required.

The cache file uses a binary format with an eight-byte magic header, a format version, the 32-byte key, the payload length, a SHA-256 hash of the payload, and a length-prefixed payload. The payload stores:

- the SHA-256 hash of the source text, checked against the current source on load
- stage 3 function preconditions with requirement kind, text, parameter, upper-bound information, entry-checkability, and source positions for expression rebinding
- the stage 6 and stage 8 risk report string with all scores and labels
- structured risk point records for every reported point, including group header, kind, line, column, rendered text, the 16 model input features, heuristic score, neural-network score, and final score, including the stage 10 `alloc`, `free`, and `autofree` kinds
- stage 4 guard decision records for array index, division, modulo, dereference, and entry guard points
- stage 9 memory analysis records for every `alloc`, `free`, and `autofree` in the source, including kind, enclosing function name if any, line, column, variable name for `autofree`, and detail text

Stage 5 recovery behavior is runtime policy and is not cached as separate analysis data; only the strict/guard configuration that influences analysis is part of the key. Stage 9 leak cleanup and `--no-gc`/`--gc-warn-only` execution policy are also runtime-only and not part of the cache key or cached analysis. Analysis errors are never cached. A cache entry with a mismatched source hash, malformed risk record, inconsistent features, invalid memory risk kind or features, invalid score combination, report that does not match its risk records, malformed memory analysis record, or memory analysis that does not match the current source is rejected as invalid. The stage 10 version bump means old stage 9 cache entries under `raha-0.9.0` or format `3` have a different key or format and are automatically ignored and rebuilt rather than read as valid stage 10 entries.

On a cache miss or after a corrupt or stale entry, execution parses and analyzes the program as in earlier stages. After a successful analysis it writes the cache entry atomically through a temporary file, ignoring any write failure silently, and then runs the program. On a cache hit, the interpreter parses the source to build the current AST, rebinds cached precondition expressions to that AST, skips precondition collection and guard decision planning, and validates the cached risk records and memory analysis records against the current AST with fresh scans. For cached points whose final score is below `7`, the neural network is not run again. For cached points whose final score is at least `7`, the neural network is evaluated again and must reproduce the cached neural-network and final scores; any mismatch rejects the cache entry and triggers a full analysis. If the cache entry is missing, has a different key, has invalid magic or format version, fails its payload hash or length checks, contains truncated or malformed fields, has invalid risk records or memory analysis records, has a mismatched source hash, or its preconditions cannot be rebound to the parsed program, the interpreter silently falls back to full analysis without crashing or printing a cache error. A later successful analysis replaces the invalid entry. A neural-network fallback result is never written to the cache, and an existing valid cache entry is not rewritten when a cache hit encounters a neural-network fallback.

The cache never hides fatal errors. A program with a syntax, analysis, guard, or runtime error still reports that error on every run; an out-of-bounds program for example fails with the guard error on the first run and again on a cache hit. Healthy programs produce identical output, warnings, and exit codes with or without the cache, and repeated runs with the same source and configuration produce byte-identical cache entries. `--no-cache` always performs full analysis, including the neural network on every risk point, and neither reads nor writes cache entries. `--analyze` and `--risk` always produce fresh uncached reports and neither read nor write cache entries. The cache format uses a checksum to detect accidental corruption and simple manual edits; it is not encrypted or authenticated against deliberate recomputation.

## Stage 8 Features

### Mandatory Deterministic Neural-Network Risk Model

Stage 8 adds a deterministic neural-network risk model that is always part of normal analysis and `--risk`. There is no command-line switch to disable it. The network runs entirely in the interpreter using only the C++17 standard library and fixed embedded weights; no Python, external runtime, or additional executable is required at run time. The optional offline script `tools/train_risk_nn.py` documents how the weights were distilled and can regenerate `src/risk_nn_weights.hpp`; it is outside the interpreter and is not needed to build or use Raha Lang.

Each risk point is converted into the same 16 integer inputs:

- a one-hot encoding of the eight point kinds: array index, division or remainder, dereference, user-defined call, `goto`, `alloc`, `free`, and `autofree`
- `fromInput`: whether a relevant operand, or a memory point's allocation size, is derived from a function parameter
- `inLoop`: whether the point is inside a loop
- `loopDepth`: enclosing loop depth clamped to `0` through `3`
- `inIf`: whether the point is inside an `if` condition
- `knownSafe`: whether static analysis proved the operation hazard free
- `knownUnsafe`: whether static analysis proved a known hazard such as a constant out-of-bounds index or zero divisor
- `hasDirectGuard`: whether a direct stage 4 guard covers the point
- `hasPrecondition`: whether a relevant stage 3 precondition exists

Input validation rejects non-binary flags, a non-one-hot point kind, impossible loop-depth or in-loop combinations, and mutually exclusive `knownSafe` and `knownUnsafe` flags. The fixed architecture is `16 -> 16 (ReLU) -> 1` and the neural-network model version is `2`. The single real output is rounded with `floor(x + 0.5)` and clamped to the score range `1` through `10`. The embedded weights were distilled over all 1536 valid feature vectors so the network reproduces the deterministic stage 6 and stage 10 heuristic score on every valid input. The final score is always:

```
finalScore = clamp(max(nnScore, heuristicScore), 1, 10)
```

The neural network can therefore raise a heuristic score but never lower it. Execution, guards, recovery, output, exit codes, and fatal error reporting are unchanged; the model only contributes a risk score and never skips a guard, suppresses an error, or proves that a program is safe.

If the neural network cannot produce a valid score, analysis falls back to the heuristic score for the affected points. Weight-validation failures emit one warning on standard error, and per-point input or numerical failures emit a warning for that point, in the format:

```
[nn-fallback] line <N>: <reason>; heuristic used
```

The normal path prints no warning and has no verbose mode. Fallback affects only scoring, not execution. Fallback results are not written to the cache, and a cache hit with fallback leaves the existing cache entry unchanged.

When a cache hit evaluates a risk report, the neural network runs only for cached points whose final score is at least `7`; lower-score points reuse their cached result. Missing, stale, corrupt, or invalid cache entries, `--no-cache`, and `--risk` evaluate all risk points from scratch; `--analyze` does not run risk analysis and ignores the cache. The cache key includes the neural-network version, so changing the recorded model version causes a full analysis.

By default `--risk` renders the heuristic risk report using the final combined score. `--risk-debug=nn` renders only the neural-network score, `--risk-debug=heuristic` renders only the heuristic score, and `--risk-debug=both` renders the final score together with both component scores. The debug view for a point keeps the same section grouping, ordering, and zone labels as stage 6. `--risk-debug` is valid only with `--risk`; malformed, duplicate, or conflicting combinations exit with code 2.

## Stage 9 Features

### Accessible Memory and Allocation API

Stage 9 adds an explicit manual memory API. `alloc(size)` returns a `Handle` value and records a reservation of the requested positive integer size. `free(handle)` releases that reservation. The interpreter tracks each reservation's handle identity, size, allocation line and column, associated variable name, `autofree` flag, and freed/released state. Handles are opaque bookkeeping values; the language does not expose raw addresses or readable or writable memory contents through a handle.

Memory operations require accessible memory. It can be enabled by a top-level source declaration:

```
accessibleMemory = true
```

or by the CLI option `--accessibleMemory`. The precedence order is:

1. CLI `--accessibleMemory` (enables accessible memory)
2. in-code `accessibleMemory = true` or `accessibleMemory = false`
3. default `false`

An `accessibleMemory` declaration is valid only as a top-level global declaration with the literal `true` or `false`. Inside a function or nested block it is an analysis error (`accessibleMemory is only allowed at top level`), and more than one top-level declaration is an analysis error (`duplicate accessibleMemory declaration`). `accessibleMemory = false` is valid when no memory operations are used, `accessibleMemory = true` is valid even when the program never uses `alloc`, `free`, or `autofree`, and the CLI flag can enable memory operations when the source declaration is absent or `false`. Without accessible memory, any `alloc` or `free` call is an analysis error with message `alloc/free require accessibleMemory = true`.

`alloc(size)` requires exactly one argument of integer type `int` or `unsigned int` and a value greater than zero. Negative, zero, or non-integer sizes are runtime errors: a non-positive integer reports `alloc size must be greater than 0 (got: N)`, and a non-integer argument reports `alloc size must be an integer (got: type)`. `alloc` returns a `Handle`. `free(handle)` requires exactly one argument and returns no value. The built-in names `alloc` and `free` are reserved: variables, functions, and parameters cannot reuse them. Wrong built-in arity and using `free(...)` as a value in an assignment, `print` argument, `return`, function argument, `alloc` size, nested `free` argument, or loop expression are analysis errors.

### Handle Type

A handle can be stored with an explicit typed declaration, inferred with an ordinary assignment, passed to functions, and declared as a typed parameter:

```
accessibleMemory = true

Handle explicitHandle = alloc(64)
inferred = alloc(128)

function release(Handle h) {
    free(h)
}

release(explicitHandle)
free(inferred)
```

Explicit `Handle` declarations require an initializer like other typed declarations. `Handle` is distinct from `ptr` and from all scalar types. It cannot be mixed with `ptr` in typed declarations, typed parameters, call arguments, or assignments in either direction, including untyped assignments that would change an existing `ptr` cell into a `Handle` or a `Handle` cell into a `ptr`. Handles cannot be dereferenced with `*h` or assigned through `*h = ...`, a `Handle` cannot be assigned through a pointer dereference `*p = h`, and `&h` cannot take the address of a `Handle` variable. Indexing a handle `h[i]`, using unary `-` or `not` on a handle, using a handle in binary operations or comparisons, and using a handle as an `if`/loop condition are rejected. When the operand type is statically known, these are analysis type errors; when a handle reaches an operation through an untyped function parameter or return value, the interpreter reports the corresponding runtime type error or handle guard behavior. In particular, `*h` on a dynamically obtained handle reports `dereference (*) is not allowed on Handle values (Handle is not a pointer; got: handle)`.

### Autofree Declarations

```
accessibleMemory = true
autofree buffer = alloc(512)
```

`autofree` is valid only when accessible memory is enabled; otherwise analysis reports `autofree only valid with accessibleMemory = true`. The initializer must be a direct `alloc(...)` call; otherwise analysis reports `autofree requires alloc initialization`. `autofree` is allowed at top level and inside functions and nested blocks. It declares the named variable in the current scope with `Handle` type, and the analyzer rejects a same-scope redefinition with `redefinition of variable 'name' in the same scope is not allowed`. The allocation is tracked as an `autofree` allocation associated with that variable. Calling `free(buffer)` explicitly is still allowed and suppresses the leak warning for that allocation. If the allocation is still unfreed at normal program end, leak cleanup reports it with the dedicated autofree warning format and releases it unless cleanup is disabled.

### Leak Cleanup and Warnings

Leak cleanup runs only when execution reaches a successful or nonfatal-normal end, including completion after stage 5 recoverable errors. It never runs after a fatal syntax, analysis, guard, runtime, or strict error. Every reservation that was not explicitly freed produces one `[leak]` warning on standard error in allocation order, including allocations still open after a function or block has returned:

```
[leak] line 12: allocated 1024 bytes (variable 'x'), never freed; freed by cleanup
[leak] line 15: autofree variable 'y' (512 bytes) was not freed; freed by cleanup
```

Named variables use `(variable 'name')`. An allocation that is never bound to a variable uses `(unnamed handle)` instead, for example `[leak] line 8: allocated 64 bytes (unnamed handle), never freed; freed by cleanup`. An `autofree` variable uses the dedicated `autofree variable 'name' (N bytes) was not freed; freed by cleanup` form. Reassigning a variable does not hide an earlier unfreed allocation; each allocation is reported with the variable name recorded when it was bound. Explicitly freed allocations produce no warning. If there are no leaks, cleanup prints nothing.

By default cleanup releases each unfreed reservation after reporting it. Successful leak cleanup does not change program output or the exit code: a normal program finishing with `[leak]` warnings still exits with code `0`. `--no-gc` completely disables leak cleanup and release and emits no `[leak]` warnings. `--gc-warn-only` emits the same `[leak]` warnings but does not release reservations. `--no-gc` and `--gc-warn-only` are distinct flags; combining them or combining either flag with `--analyze`, `--risk`, or `--clear-cache` is a usage error that prints the usage line and exits with code 2. Both flags are runtime execution policy only and are not stored in the analysis cache.

### Free Guard Exception

**Invalid `free` calls always report a `[guard]` error, even when `--no-guards` is passed.** This is an explicit exception to the `--no-guards` behavior of stage 4. Because a wrong value can reach `free` through dynamically typed code, the analyzer does not statically reject the argument type of `free`; the check is performed at runtime on the dynamic value. Invalid free cases are:

- wrong argument type, such as `free(5)` or `free(pointer)`: `cannot free non-Handle value (got: type)`
- a handle value that was never allocated: `handle was never allocated`
- a handle that was already freed: `double free of handle`

The diagnostic has the form:

```
<path>: [guard] line N, col C: free guard failed <at top level|in function 'name'>: <reason>
```

Invalid free failures exit with code 1, are never recovered by stage 5 recovery, and do not trigger leak cleanup or `[leak]` warnings. Valid free calls are unaffected by `--no-guards`, `--no-gc`, and `--gc-warn-only`.

### Risk Analysis and Memory Coverage

Stage 9 originally deferred memory risk points to stage 10. With stage 10, `alloc`, `free`, and `autofree` are first-class `--risk` points and are scored by the updated heuristic and 16-input neural network; `accessibleMemory` declarations themselves remain non-risk declarations. Array, division, dereference, call, and `goto` risk points in the same program continue to be reported normally.

As with all earlier stages, static checks, guards, and leak cleanup are risk-reduction mechanisms and do not prove memory safety or guarantee that a program cannot leak or misuse memory. Manual allocation mistakes such as forgetting to free are reported with cleanup warnings, and invalid frees are detected dynamically by the free guard, not statically.

## Stage 10 Features

### Memory Risk Points, Updated Heuristic, Neural Network, and Cache

Stage 10 extends `--risk` with memory-risk points:

- `alloc(size)` is reported as an `alloc` point with base score `4`; for example `alloc(n)` with a parameter-derived size scores `7 (boundary)` and `alloc(64)` scores `3 (low)`.
- `free(handle)` is reported as a `free` point with base score `3`; for example `free(h)` scores `3 + 1 = 4 (low)` (option A: the hazard adjustment is `+1` with no separate free-guard subtraction).
- `autofree x = alloc(size)` is reported as one exclusive `autofree` point with base score `5` (`alloc + 1`), not as separate `alloc` and `autofree` points; for example `autofree x = alloc(64)` scores `4 (low)` and `autofree x = alloc(n)` scores `8 (boundary)`.

For memory points, the deterministic heuristic starts from the base score, applies a `+1` baseline hazard (a known positive constant allocation size contributes `-2`, for a net `-1`; a known invalid constant size contributes `+3`), adds `+2` when the allocation size is parameter-derived, adds `+1` per loop level capped at `+3`, adds `+1` inside an `if` condition, and clamps to `1` through `10`. The ordinary call point is not also emitted for `alloc` or `free`, and arguments to `alloc` are still scanned for nested risk points. `autofree` emits exactly one point and skips a separate `alloc` point for its initializer. Memory points use the same `low`, `boundary` (`7`), and `high` (`9`) thresholds as other points, and the same `--risk-debug=nn|heuristic|both` views.

The neural network now has model version `2`, `16` inputs, and architecture `16 -> 16 (ReLU) -> 1`; the three additional one-hot kind inputs are `isAlloc`, `isFree`, and `isAutofree`, making eight mutually exclusive point kinds and `1536` valid feature vectors. The embedded weights are distilled deterministically over the full domain so the rounded neural-network score equals the updated heuristic on every valid vector. `finalScore` remains `clamp(max(nnScore, heuristicScore), 1, 10)`, so the neural network is still conservative and affects only `--risk` scoring, never execution, guards, recovery, `[guard]` errors, leak cleanup, or `accessibleMemory` behavior.

The cache format version is now `4` with interpreter identifier `raha-0.10.0` and neural-network model version `2`; old cache entries are automatically invalidated by the version/key change. Memory risk points are serialized in the cache payload and validated against fresh scans, including their kind, features, heuristic score, neural-network score, and final score; tampered memory risk records are rejected as invalid, while valid cache entries still produce deterministic cache hits and re-evaluate the neural network on cache hits for points whose final score is at least `7`.

Guards, recovery, leak cleanup, `accessibleMemory`, `autofree` runtime behavior, and CLI parsing remain unchanged. Invalid CLI combinations still exit with code `2`; healthy output is unchanged; and fatal out-of-bounds or double-free errors still report their `[guard]` diagnostics exactly as in stage 9.

## Stage 11 Features

### Deterministic Runtime Effect-Data Collection

Stage 11 adds optional deterministic collection of executed risk points with `--collect-data` and `--data-out=<path>`. Normal execution without `--collect-data` is unchanged. Collection is runtime-only: the flag is not part of the cache key and the cache format is unchanged, so collected data is byte-identical on a cache miss, on a cache hit, and with `--no-cache`, and cache files are byte-identical with and without the flag.

Data is written as UTF-8 JSON Lines, one compact JSON object per line, to `raha_data.jsonl` in the current working directory by default, or to the path selected by `--data-out=<path>`. Every record has the same fixed key order:

```
line, function, point, kind, features, heuristic, nn, final, zone, outcome, effect
```

- `line` is the executed point's source line.
- `function` is the enclosing function name, or `null` at top level.
- `point` is the risk point's static source text.
- `kind` is one of `array`, `division`, `dereference`, `call`, `goto`, `alloc`, `free`, or `autofree`.
- `features` is the 16-element integer feature vector from the risk analysis, including the loop-depth value `0` through `3`.
- `heuristic`, `nn`, and `final` are the point's deterministic heuristic, neural-network, and final scores; `zone` is `low`, `boundary`, or `high`.
- `outcome` is one of `none`, `guard`, `recover`, `leak`, or `fatal`, and `effect` is `none` or `<class>:<detail>` as described below.

A record is emitted only when a sensitive point actually executes, in execution order; points in unexecuted branches are not recorded, and a point inside a loop produces one record for each execution. If an executed point has an error or recovery, its outcome and effect reflect that runtime event, while non-sensitive failures outside points do not create point records. Top-level function metadata is `null`, and points in functions use the function name. Strings are JSON-escaped. Records contain no timestamps, file paths, raw memory addresses, handles, or random identifiers, so repeated runs with the same source and runtime behavior produce byte-identical files.

The effect classes are:

- `none`: the point executed normally, with `outcome` `none` and `effect` `none`.
- `guard:<reason>`: a stage 4 guard failure occurred at the point, with `outcome` `guard`. The guard error is still reported and rethrown unchanged with its normal diagnostic and exit code. For example, the out-of-bounds example produces `outcome: "guard"` and `effect: "guard:array index guard failed at top level: index 5 out of bounds for array of length 3"`. With `--no-guards`, the same program produces `outcome: "fatal"` and `effect: "fatal:array index out of bounds: index 5 for length 3"` while preserving the runtime error.
- `recover:<reason>`: stage 5 recovery occurred while the point was active, with `outcome` `recover`. Recovery warnings and continued execution are unchanged; for example an undefined index variable produces `effect: "recover:undefined variable 'missing'"`. Under `--strict`, the strict failure is recorded as `fatal` and is still reported unchanged.
- `leak:<bytes> bytes`: at normal completion and leak cleanup, each execution that allocated a still-unfreed reservation produces a separate appended record at cleanup/end with `outcome` `leak` and `effect` `leak:<bytes> bytes`. The record keeps the same point metadata, features, scores, zone, function, line, and point text as the executed allocation point, while that allocation's earlier execution record may remain `none` (or `recover` if recovery occurred there). Leak records are produced during collection even with `--no-gc` or `--gc-warn-only`, without changing those flags' warning/release behavior, and fatal errors suppress cleanup and therefore leak records.
- `fatal:<reason>`: any other fatal error at the point, such as a runtime or strict error, with `outcome` `fatal`. Errors are never swallowed or hidden; original diagnostics and exit codes are preserved.

The data file is opened before program execution. If it cannot be opened for writing, execution does not start, standard output remains empty, a clear error is printed on standard error, and the process exits with code `1`. `--collect-data` may be combined with normal execution options including `--start`, `--no-guards`, `--strict`, `--no-cache`, `--accessibleMemory`, `--no-gc`, and `--gc-warn-only`. Combining `--collect-data` with `--analyze`, `--risk`, or `--clear-cache` is a usage error with exit code `2`, and `--data-out` without `--collect-data` is also a usage error with exit code `2`. Existing option conflicts and output behavior are unchanged.

Stage 11 effects cover only in-interpreter effects and runtime metadata. System-level effects are added in Stage 13 (`file_open`, `file_write`, and `process_exec`); `file_delete:<path>` and `network_connect:<host>` remain reserved. Collecting data and scoring risks reduce risk but do not prove safety.

### Training-Script Skeleton

`tools/train_risk_nn_real.py` is a non-training skeleton for future effect-based neural-network training. It reads JSONL from `raha_data.jsonl` by default or from a supplied path (`python tools/train_risk_nn_real.py [<path>] [--input <path>] [--min-records <N>]`), validates the JSON syntax and record structure, including required fields, 16 feature values, score ranges, point kinds, zones, outcomes, and effect strings, and treats records with `effect != "none"` as labeled. Malformed JSONL or a missing/unreadable file is reported clearly with a nonzero exit code (`2`).

If there are fewer than 50 labeled records (the default minimum), the script reports insufficient data and exits with code `0` without changing any weights. If there are at least 50 labeled records, it prints a `TODO` message stating that real training is not implemented, writes no weights, and exits with code `3`. Stage 11 contains no training logic; `kRiskNnVersion` remains `2`. The reserved system-effect prefixes above are documented for future data but are not produced or trained on in this stage.

## Stage 12 Features

### Interpreter Speed Optimizations with Preserved Behavior

Stage 12 adds interpreter performance optimizations selected from measured execution time: buffered `print` output and analyzer-assigned variable slots. Language semantics, healthy and error output, guard and recovery behavior, leak cleanup, `--collect-data` records, `--risk`/`--analyze` reports, and the cache format and parity are unchanged. These optimizations reduce execution risk and interpreter overhead only; they do not claim absolute safety.

`print` output is accumulated in an in-memory buffer and flushed when the buffer reaches approximately 64 KiB, at the normal end of a run, before fatal errors and runtime recovery throws, before `--collect-data` writes records (including cleanup leak records), and before any future input operation if one is added. Each evaluated argument and its preceding separator is appended as soon as the argument finishes evaluating, so if a later argument fails (for example, `print(10, 20, 1 / 0)`), the output emitted for earlier arguments is preserved exactly as before and the buffer is flushed before the error is reported. Integer, unsigned, float, pointer, and Handle formatting uses `std::to_chars` where available with the same fallback and output text as stage 11.

The analyzer now assigns a slot index within each lexical scope and records the scope nesting depth on variable references, assignments, declarations, loop variables, parameters, typed declarations, and `autofree` declarations. The runtime `Environment` keeps the original name-to-symbol map and cells for diagnostics, lookups, redefinition checks, and fallback, and also stores a slot-indexed cell-ID vector for fast variable reads and writes. A slot fast path is used only when the recorded slot and depth resolve to a live cell; otherwise execution falls back safely to the original name lookup. Consequently runs that skip the analyzer on a cache hit (where no slot metadata is present), uninitialized or skipped declarations (including `goto` across scopes), shadowed variables, shared declarations, nested scopes, closures using the global environment, typed and `fixed` assignments, address-of operations, and error reporting by variable name all keep their previous behavior. Guard checks, strict failures, and the `goto` guard/data-point path are not optimized away.

Benchmarks compare stage 12 against stage 11 for 1M-print, 1M-arithmetic, `goto`, and `while` workloads. Print buffering removes the per-value stream formatting cost and showed the largest improvement; slot-based variable access reduces lookup overhead for arithmetic and loop execution. The `goto` benchmark shows `goto` execution is comparable to or faster than the equivalent `while` loop and is not a bottleneck relative to variable and block operations, so stage 12 does not add a separate `goto` map optimization and preserves guarded `goto` behavior and data points.

The benchmark harness `tools/bench_interpreter.py` generates the four workloads, verifies their outputs against both executables, runs `--no-cache`, alternates runs, and reports median/min CPU times (using process CPU time on Windows and a resource usage fallback elsewhere):

```
python tools/bench_interpreter.py --exe build/raha [--baseline-exe <stage11-raha>] --iterations 1000000 --repeats 3
```

The benchmark is a measurement tool, not a guarantee of absolute speedup; absolute timings depend on the compiler, machine, and operating system. The `raha_bench_script` CTest smoke test checks the harness's verification and comparison output when Python 3 is available.

## Stage 13 Features

### OS Abstraction Layer, Strings, and Standard Library

Stage 13 adds a neutral operating-system interface behind `src/platform.hpp`. All OS-specific code lives in `src/platform_win32.cpp` or `src/platform_posix.cpp`; core interpreter sources contain no Windows or POSIX headers, macros, or calls. CMake selects the implementation with `-DRAHA_PLATFORM=auto|win32|posix` (`auto` detects the host; only the matching platform source is compiled). Adding another platform requires a new `src/platform_*.cpp` implementation and build selection, without interpreter changes. Unavailable or invalid OS operations return documented sentinel values and clear errors instead of crashing.

`string` is a first-class immutable byte string. It supports byte length via `len(s)`, arbitrary bytes from files (including NUL), `+` and `+=`, bytewise comparisons (`==`, `!=`, `<`, `<=`, `>`, `>=`), indexing `s[i]` returning a one-byte string, raw `print(s)`, typed `string` and `fixed string` declarations, arrays, parameters, and returns. Literal escapes are `\n`, `\r`, `\t`, `\0`, `\\`, `\"`, `\'`, and `\xHH`; unknown, incomplete, unclosed, or multi-line literals are syntax errors. Slicing, regex, Unicode operations, and number/string conversion are not added in this stage. `len` is a public core builtin for arrays and strings; a user-defined `len` still takes precedence for compatibility, while trusted standard-library code always resolves builtin `len` and `sys_*`.

The core builtins are `sys_open(path, mode)` (`r`, `w`, `a`; handle or `-1`), `sys_read(handle, size)` (string, empty at EOF), `sys_write(handle, data)` (bytes written or `-1`), `sys_close(handle)` (`0` or `-1`), `sys_file_exists(path)`, `sys_file_size(path)` (`-1` on failure), `sys_mkdir(path)` (creates missing directories; `0` or `-1`), `sys_remove(path)` (recursively removes a file or directory, returning the removed entry count or `-1`), `sys_sha256(data)` (lowercase hex SHA-256 of a byte string), `sys_exec(command)`, `sys_spawn(command)`, `sys_wait(handle)`, `sys_time()` (Unix epoch milliseconds), `sys_sleep(milliseconds)` (`0` or `-1`), `sys_get_env(name)` (empty string if missing), `sys_set_env(name, value)`, and `sys_exit(code)` (flushes output, runs leak cleanup, and exits with the requested code). Paths, commands, and environment arguments must be valid UTF-8 without NUL; file contents are arbitrary bytes. Commands run through the system shell (`cmd.exe /C` on Windows, `/bin/sh -c` on POSIX).

Direct access to `sys_*` requires `--sys-access` or a top-level `sysAccess = true` declaration (default `false`; the CLI flag overrides an in-code `false`). The analyzer and interpreter both enforce this, including cache-hit paths. User definitions of `sys_*` names take precedence in user code and do not require access. Normal programs use the auto-imported, Raha-written `stdlib/std.rh`, embedded at build time and injected as trusted code; user definitions of public names such as `read_file` win, and user shadowing of `len` or `sys_*` cannot hijack trusted standard-library calls. The public wrappers are `read_file`, `write_file`, `file_exists`, `file_size`, `make_dir`, `remove_path`, `sha256_hex`, `run_command`, `execute_command`, `start_process`, `spawn_process`, `wait_process`, `current_time`, `sleep`, `get_env`, and `set_env`. Trusted standard-library declarations are excluded from risk reports and `--analyze` output, while user call sites are analyzed and reported normally.

Invalid paths, modes, handles, read sizes, sleep durations, environment names, invalid UTF-8/NUL OS text, and dangerous commands passed to `sys_exec`, `sys_spawn`, or the process wrappers fail with the existing `[guard]` diagnostic path when guards are enabled. Dangerous commands are detected before process creation by a case-insensitive heuristic (for example recursive/forced deletion, disk formatting, shutdown/reboot, privilege and service commands, piped shells, and download-and-execute tools); the heuristic can have false positives and is risk reduction, not proof of safety. With `--no-guards` these cases do not report or execute the dangerous command; they return the documented failure sentinel (`-1`, `false`, empty string, or no-op) without making an invalid OS call.

`--collect-data` now records successful operating-system effects using the same JSONL schema: `file_open:<path>` for successful file opens/reads, `file_write:<path>` for successful writes, and `process_exec:<cmd>` for successful process launches. A single point can produce multiple effect records (for example `write_file` records both `file_open` and `file_write`). Failed, guarded, unsupported, or optional calls emit no effect; a point with no effect records `none`. New-kind records render `"nn":null` and their feature vector keeps the old neural-network type bits zero.

`--risk` adds heuristic-only kinds `file_open` (base `4`), `file_write` (base `6`), `process_exec` (base `7`), `time` (base `2`), and `env` (base `3`), mapped from the sys builtins and standard-library wrappers; user-shadowed names remain generic `call` points. Inputs add `+2`, loop nesting and `if` context add the existing context adjustment, known-safe literal paths/names/times and safe commands subtract `1`, dangerous constant commands add `3` (and file/environment known-unsafe add `2`). New kinds never use the neural network: `nnScore` is `-1` (N/A), `final` equals `heuristic`, `--risk-debug=nn|both` renders `nn=n/a`, and old point kinds retain their exact Stage 10 scores, neural-network evaluation, and `--risk-debug` output. The data collector also emits `null` for `nn` on new kinds.

The cache format version is now `5` with interpreter identifier `raha-0.11.0`; old entries are invalidated. Cache keys and configuration include `sysAccess` and the embedded `std.rh` hash (source `sysAccess` and the effective CLI/source access produce the same key when equivalent). New risk points round-trip through the cache, are validated on read (including that new-kind `nnScore` is `-1` and `final == heuristic`), and tampered entries are rejected and reanalyzed. Normal execution, guards, recovery, memory management, leak cleanup, and output for Stages 1 through 12 remain compatible.

## Stage 14 Features

### Desktop GUI Layer (Win32 Backend)

Stage 14 adds a polling-based, immediate-mode GUI layer on top of the neutral platform interface in `src/platform.hpp`. All Win32/GDI code stays in `src/platform_win32.cpp` and all X11 code stays in `src/platform_posix.cpp`; core interpreter sources remain OS-neutral. On POSIX, CMake detects X11 (`find_package(X11 QUIET)`): when available, the Xlib backend is compiled and linked; when X11 development libraries are not found (or no display is available), the same functions return `Unsupported`/`IoError` without breaking the build.

The core builtins are `sys_create_window(title, width, height)` (window handle or `-1`; dimensions `1..10000`), `sys_show_window(window)`, `sys_destroy_window(window)`, `sys_poll_event(window, timeout_ms)` (event code; `0` on timeout), `sys_window_should_close(window)` (bool), event queries `sys_event_key`, `sys_event_x`, `sys_event_y`, `sys_event_button`, `sys_event_width`, and `sys_event_height`, and frame drawing `sys_begin_frame`, `sys_clear`, `sys_fill_rect`, `sys_draw_text`, and `sys_end_frame`. Colors are packed `0xRRGGBB` integer values written in decimal (for example `16746496` is orange `0xFF8800`, since Raha has no hex literals). Window handles are separate from file/process handles, and direct access to `sys_*` still requires `--sys-access` or `sysAccess = true`.

The public trusted wrappers in `stdlib/std.rh` are `create_window`, `show_window`, `destroy_window`, `window_should_close`, `poll_event`, `event_key`, `event_x`, `event_y`, `event_button`, `event_width`, `event_height`, `begin_frame`, `clear`, `fill_rect`, `draw_text`, `end_frame`, and event-code helpers `event_none`, `event_quit`, `event_key_down`, `event_key_up`, `event_mouse_move`, `event_mouse_down`, `event_mouse_up`, and `event_resize`.

Events are polled without callbacks: `0` none/timeout, `1` quit, `2` key_down, `3` key_up, `4` mouse_move, `5` mouse_down, `6` mouse_up, `7` resize. Mouse buttons are `1` (left), `2` (right), and `3` (middle). Rendering uses an off-screen 32-bit backbuffer that is resized with the window and presented to the window on `sys_end_frame`; `WM_PAINT` repaints from the backbuffer. Invalid handles, dimensions, titles, colors, text, sizes, timeouts, and coordinates follow the existing guard/`--no-guards` sentinel behavior; remaining windows are destroyed at interpreter exit.

## Stage 15 Features

### Imports, Built-in Modules, and Native FFI

- **File imports**: `import "path.rh"` parses the target file and expands its top-level statements at the import site before analysis. Paths are resolved relative to the importing file (or the current directory when there is no source path). Duplicate imports are loaded once, and circular imports are rejected with a syntax error. Imported functions are ordinary user code, not trusted stdlib: guards, risk analysis, and `sysAccess` rules still apply, and imported files cannot declare `sysAccess` or `accessibleMemory`.
- **Built-in modules**: `import std`, `import gui`, `import net`, `import term`, `import sqlite`, `import mysql`, `import postgres`, and `import mongo` are accepted as top-level declarations (stdlib is always auto-injected; `net`, `term`, and the database modules inject their embedded trusted wrappers only when imported). Unknown module names are rejected by the analyzer.
- **Dynamic libraries / FFI**: core builtins `sys_lib_open(path)`, `sys_lib_symbol(library, name)`, `sys_lib_call_int(symbol, arg1, ... arg6)`, and `sys_lib_close(library)` load a shared library (`.dll`/`.so`/`.dylib`), resolve a symbol, call it through the C ABI with up to six signed 32-bit integer arguments and a 32-bit integer return value, and unload it. These builtins require `--sys-access` or `sysAccess = true`. Invalid handles and malformed paths/names follow the existing guard/`--no-guards` sentinel (`-1`) behavior. All OS-specific loading code lives in the platform layer (`LoadLibraryW`/`GetProcAddress` on Win32, `dlopen`/`dlsym` on POSIX).

## Stage 16 Features

### Network Module (`import net`)

Stage 16 adds raw TCP and UDP sockets behind the neutral platform interface in `src/platform.hpp`. All OS-specific networking code lives in `src/platform_win32.cpp` (Winsock2, linked with `ws2_32`) and `src/platform_posix.cpp` (BSD sockets, `getaddrinfo`, `poll`, `dlopen`-style libc calls only in the platform layer). Core sources remain OS-neutral. Socket handles are opaque non-negative integers separate from file/process/window/library handles, and open sockets are closed when the interpreter exits.

The `net` module uses real module gating: `stdlib/net.rh` is embedded into the binary and its trusted wrappers (`tcp_connect`, `tcp_listen`, `tcp_accept`, `tcp_send`, `tcp_recv`, `tcp_shutdown`, `udp_bind`, `udp_send`, `udp_recv`, `net_wait`, `net_close`, `net_local_port`, `net_last_peer_ip`, `net_last_peer_port`, `net_resolve`, plus `net_wait_read`/`net_wait_write`/`net_wait_both`) are injected only when the program contains `import net`. Direct access to the `sys_net_*` builtins requires `sysAccess = true` or `--sys-access`.

Timeouts use `-1` for infinite wait, `0` for immediate polling, and a positive value in milliseconds. `net_wait(handle, timeout, mode)` returns a bitmask (`1` readable/EOF, `2` writable, `4` error) or `0` on timeout. `tcp_recv`/`udp_recv` return a string that may contain arbitrary bytes and is empty on EOF, timeout, or error; use `net_wait` to distinguish readiness/EOF from timeout. Invalid handles and arguments follow the existing guard/`--no-guards` sentinel (`-1` or empty string) behavior, while network failures such as refused connections, DNS failure, or timeouts return sentinels rather than guard failures. Loopback tests cover TCP and UDP round-trips, binary data, timeouts, shutdown/EOF, invalid handles, and cleanup in `tests/test_stage16.cpp`.

## Stage 17 Features

### Optional Per-Package Risk Data and Models

هر کتابخانه می‌تواند به‌صورت کاملاً اختیاری داده و مدل ریسک مخصوص خودش را همراه داشته باشد. نبودِ `raha.risk`، نبودِ داده، یا نبودِ مدل هیچ خطا، هشدار یا محدودیتی ایجاد نمی‌کند و برنامه دقیقاً با رفتار قبلی (امتیاز هیوریستیک و شبکه عصبی سراسری) اجرا می‌شود. این قابلیت بدون نیاز به package manager کار می‌کند و قالب فایل‌ها برای package manager آینده قابل استفاده است. هیچ داده‌ای از کاربر جمع‌آوری یا ارسال نمی‌شود و هیچ آموزش‌دهنده مرکزی وجود ندارد؛ هر کتابخانه فقط داده و مدل ریسک خودش را عرضه می‌کند.

A package is any directory containing `raha.risk`; the nearest ancestor directory of an imported `.rh` file is used to attribute its functions. All risk files are optional:

- `raha.risk`: INI-like manifest with `[package]` (`name`, `version`) and optional `[risk]` (`data = <relative path>`, `model = <relative path>`, either may be `none`). Unknown sections/keys (including any attempt to declare trust) are rejected.
- `risk_data.jsonl`: one explicit labeled sample per line, schema `1`, with `package`, `version`, `function`, `kind` (`call`), `features` (16 integers), and `label` (`1..10`). Explicit labels are required: the absence of a guard or effect is never treated as a safe label. `--collect-data` emits package provenance (`package`, `package_version`, `package_function`, and package score/trust when present) to help curate data.
- `risk_model.txt`: versioned `16 -> 16 -> 1` MLP trained deterministically in C++ (`raha risk train <package-dir>`), with package identity, source/data SHA-256 hashes, and trainer version. Each covered function gets a learned bias entry, and uncovered functions never receive a package score. Package models ship prebuilt; Raha never trains at program runtime.

Scoring for a `Call` point that resolves to a package function (the call point is attributed by the resolved callee declaration, not by name guessing):

- No valid package model: existing heuristic/global behavior, with a diagnostic in `--risk-debug` if the point belongs to a package.
- Untrusted package model: `final = max(heuristic, globalNN, packageNN)` — it can only raise risk.
- Explicitly trusted package model: `final = clamp(packageNN, 1, 10)` — it may lower risk.

Only `Call` points resolving into that package are affected; non-`Call` risk kinds (array index, division, dereference, etc.) inside package code remain under heuristic/global scoring. Calls to builtins, stdlib, the main program, or another package are not attributed to this package.

Trust is an explicit user action stored in `raha.trust` beside the main program file (`raha risk trust <package-dir> --project <dir>`), recording package name/version and source-tree, data, and model hashes. Editing package source, data, or model automatically invalidates trust; a package manifest can never self-declare trust. Invalid declared data or a stale/invalid model only warns and ignores that model without breaking the package or unrelated programs. A data-only package is valid and inert at runtime until someone trains a model with `raha risk train`.

The deterministic C++ CLI commands are:

```
raha risk train <package-dir>            # train and write the declared model file
raha risk validate <package-dir>         # validate manifest/data/model and show fit/trust
raha risk info <package-dir>             # show hashes, coverage, and trust state
raha risk trust <package-dir> --project <dir>
raha risk untrust <package-dir> --project <dir>
```

Cache format version is now `6`. Cache keys include the risk-package algorithm version and a fingerprint of package source/data/model hashes and trust state, and cached risk records carry package attribution/score/trust fields that are validated on read, so package updates and trust changes invalidate stale cache entries. A complete sample package is in `examples/packages/math` with a usage example in `examples/risk_package_use.rh` (`raha examples/risk_package_use.rh --risk --risk-debug=both`).

## Stage 18 Features

### Terminal / TUI Primitives (`import term`)

TUI support is provided as OS-level terminal primitives plus a standard-library module, not as a framework under `frameworks/`. The neutral platform interface in `src/platform.hpp` exposes `sys_term_isatty`, `sys_term_width`, `sys_term_height`, `sys_term_raw_enable`, `sys_term_raw_disable`, `sys_term_restore`, `sys_term_read(timeoutMs)`, and `sys_term_write(text)`. Windows uses Console modes with virtual-terminal processing (`src/platform_win32.cpp`); POSIX uses `termios`, `ioctl(TIOCGWINSZ)`, and `poll` (`src/platform_posix.cpp`). Direct access to these builtins requires `sysAccess = true` or `--sys-access`.

`stdlib/term.rh` is embedded and injected only when a program contains `import term`. Its trusted wrappers expose:

- Terminal lifecycle and inspection: `term_enter`, `term_leave`, `term_restore`, `term_isatty`, `term_width`, `term_height`, `term_size`, `term_poll_size`, `term_raw_enter`, `term_raw_leave`, `term_read`, `term_write`.
- Pure ANSI builders: styles (`term_reset`, `term_bold`, `term_dim`, `term_italic`, `term_underline`, `term_reverse`), 16-color and 24-bit colors (`term_fg`, `term_bg`, `term_fg_rgb`, `term_bg_rgb`), screen/line clearing, cursor movement, alternate screen, mouse enable/disable, `term_repeat`, `term_progress`, and `term_clear_line_text`.
- Pure input parsing: `term_extract_keys`, `term_flush_keys`, and `term_poll` decode raw bytes into normalized `key` and `mouse` event maps. Keys include arrows, Home/End, Insert/Delete, PageUp/PageDown, F1-F12, Enter/Tab/Backspace/Esc, Ctrl combinations, Alt combinations, and UTF-8 characters; modified CSI arrows and SGR mouse press/release/drag/wheel events are recognized. Incomplete trailing escape sequences or UTF-8 characters stay in `rest` until more input arrives or `term_flush_keys` is called. `term_is_key` and `term_is_mouse` inspect events.

Raw mode is coordinated with interpreter output buffering: `sys_term_write` flushes buffered `print` output before writing, and the interpreter calls `sys_term_restore` on normal completion, `sys_exit`, runtime errors, and destruction. The platform layer also registers an idempotent `atexit` restore that resets styles, disables mouse/bracketed-paste modes, shows the cursor, leaves the alternate screen, and restores the saved terminal modes. Pure rendering and parser tests plus CLI import/analyze coverage live in `tests/test_terminal.cpp`.

## Stage 19 Features

### Database Modules (`sqlite`, `mysql`, `postgres`, `mongo`)

Stage 19 adds trusted standard-library modules for SQLite, MySQL, PostgreSQL, and MongoDB. Each module is embedded into the binary and injected only when imported (`import sqlite`, `import mysql`, `import postgres`, or `import mongo`). The native adapters call the C APIs directly: the bundled SQLite amalgamation in `third_party/sqlite/`, the MySQL C API / MariaDB Connector/C (not the C++ Connector), `libpq`, and `libmongoc` + `libbson`. SQLite is always available; the external client libraries are optional and loaded dynamically at runtime, so programs that import those modules still start and report structured errors when a driver library or server is unavailable.

Because the language has no map literal syntax, configuration maps are built with `map_new` and `map_set`:

```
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

Each connection wrapper returns a map with `ok`, `handle`, `driver`, `error`, and `code` (plus driver-specific fields such as `database`). Query and exec wrappers return `ok`, `error`, `code`, `sqlstate`, `columns`, `column_types`, `rows`, `nulls`, `affected_rows`, `last_insert_id`, and `row_count`. Rows are maps keyed by column name. SQL `NULL` values are represented as integer `0` in row maps and are recorded separately in `nulls`: `nulls[i]` is the array of column names that were `NULL` in row `i`. Parameters passed to `*_exec` are a Raha array; `*_null()` returns the sentinel map `{"$null": true, "null": true}` (built with `map_new`/`map_set` at runtime) that binds a real SQL `NULL` instead of a string.

SQL wrappers are `sqlite_connect` / `mysql_connect` / `postgres_connect`, `*_version`, `*_exec(conn, sql, params)`, `*_begin`, `*_commit`, `*_rollback`, `*_close`, and `*_null`. The `mongo` module wraps document operations: `mongo_connect`, `mongo_version`, `mongo_close`, `mongo_exec(conn, op, collection, options)`, `mongo_ping`, `mongo_find`, `mongo_find_one`, `mongo_insert_one`, `mongo_insert_many`, `mongo_update_one`, `mongo_update_many`, `mongo_delete_one`, `mongo_delete_many`, `mongo_count`, `mongo_create_index`, and `mongo_command`.

The native module layer is backed by core builtins `sys_db_connect(driver, config_json)`, `sys_db_exec(handle, sql, params_json)`, `sys_db_command(handle, command_json)`, `sys_db_close(handle)`, and `sys_db_info(driver)`. Direct access to these builtins requires `sysAccess = true` or `--sys-access`; module wrappers call them through the trusted standard-library path. The interpreter tracks open database handles and closes them on normal completion, `sys_exit`, runtime errors, and destruction.

External library paths can be overridden with `RAHA_MYSQL_LIBRARY`, `RAHA_POSTGRES_LIBRARY`, `RAHA_MONGO_LIBRARY`, and `RAHA_BSON_LIBRARY`. When no override is set, the dynamic loader searches the normal system library path and common installation locations (for example WAMP, XAMPP, Laragon, MariaDB, and MySQL under `Program Files` on Windows, plus standard library directories on POSIX). An explicit override that cannot be loaded reports the exact path and operating-system error. Missing libraries, failed connections, and invalid handles return structured error maps instead of crashing. The native database adapters keep their platform-specific dynamic-loading code in dedicated database files, which are exempted from the core platform-separation scan alongside `platform_*` files. SQLite CRUD, NULL tracking, result metadata, module gating, driver info, and unavailable-driver behavior are covered by `tests/test_database.cpp`.

## Examples

The `examples` directory contains language examples and acceptance checks:

- `01_while.rh`: `while` loop
- `02_factorial.rh`: recursive function
- `03_array_forof.rh`: arrays, indexing, and array iteration forms
- `04_if_else_braces.rh` and `04b_if_else_colon.rh`: brace and colon block styles
- `05_for_c.rh` and `05b_for_range.rh`: C-style loops and range loops
- `06_syntax_error.rh`: syntax error due to mixed block styles
- `07_out_of_bounds.rh`: array bounds guard error by default and runtime error with `--no-guards`
- `08_goto_loop.rh`: `label` and `goto` loop
- `09_duplicate_label.rh`: duplicate label analysis error
- `10_missing_label.rh`: missing `goto` target analysis error
- `11_pointer_write.rh`: pointer reads, writes, and typed pointer declaration
- `12_invalid_pointer_deref.rh`: pointer guard error for dereferencing a non-pointer value by default and runtime error with `--no-guards`
- `13_dangling_pointer.rh`: pointer guard error for dereferencing a dangling pointer by default and runtime error with `--no-guards`
- `14_startpoint_main.rh`: in-code `startPoint` and skipped top-level execution
- `15_startpoint_cli_override.rh`: CLI `--start` overriding in-code `startPoint`
- `16_missing_start_target.rh`: missing `startPoint` target analysis error
- `17_parameterized_start_target.rh`: parameterized `startPoint` target analysis error
- `18_precondition_array_index.rh`: array-index precondition
- `19_precondition_division.rh`: non-zero divisor precondition
- `20_precondition_pointer.rh`: non-null pointer precondition
- `21_precondition_loop.rh`: parameter-dependent loop precondition
- `22_precondition_none.rh`: function with no preconditions
- `23_guard_array_bounds.rh`: array entry and operation guard compared with `--no-guards`
- `24_guard_division.rh`: division-by-zero guard compared with `--no-guards`
- `25_guard_pointer.rh`: non-pointer dereference guard compared with `--no-guards`
- `26_guard_loop.rh`: negative loop precondition input guard compared with `--no-guards`
- `27_guard_healthy.rh`: healthy guarded program with unchanged output
- `28_guard_analyze_unchanged.rh`: unchanged stage 3 `--analyze` output while execution fails under guards
- `29_recover_undefined.rh`: undefined variable reads recover to `0` with warnings; `--strict` fails
- `30_recover_missing_return.rh`: bare and missing returns recover when a value is required, while statement calls stay healthy
- `31_recover_numeric.rh`: implicit numeric conversions recover deterministically; `--strict` fails
- `32_recover_shared.rh`: uninitialized shared variable read recovers before assignment; `--strict` fails
- `33_recover_strict.rh`: missing return value that recovers by default and fails under `--strict`
- `34_recover_fatal_guard.rh`: warning from undefined read followed by fatal division guard, or fatal runtime error with `--no-guards`
- `35_recover_healthy.rh`: healthy stage 5 program with unchanged output and no recovery warnings
- `36_risk_array_input.rh`: array access with a parameter-derived index reports a boundary risk score
- `37_risk_array_constant.rh`: constant in-bounds array access with a known length reports a low risk score
- `38_risk_division_input.rh`: division with a parameter-derived divisor reports a boundary risk score
- `39_risk_deref_input.rh`: dereference of a pointer parameter reports a high risk score
- `40_risk_goto.rh`: `goto` reports a low risk score
- `41_risk_none.rh`: program without sensitive points prints `(no risk points)`
- `42_cache_healthy.rh`: healthy program used for first-run cache population, second-run cache reuse, stale-key and `--no-guards` key changes, corrupt-entry fallback, and unchanged output checks
- `43_cache_fatal_oob.rh`: fatal array bounds guard or runtime error that must repeat even when a valid cached analysis is present
- `44_nn_cache_mix.rh`: healthy program with one boundary risk point and two low risk points used to verify full neural-network analysis on a cache miss or `--no-cache` and high-risk-only neural-network evaluation on a cache hit
- `45_nn_fatal_oob.rh`: fatal array bounds guard or runtime error that repeats under the mandatory stage 8 neural-network model and cache hits
- `46_memory_alloc_free.rh`: explicit `Handle` declaration, inferred handle, typed `Handle` parameter, and explicit `free` calls with clean exit
- `47_memory_leak.rh`: unfreed inferred allocation and unfreed `autofree` allocation reported with `[leak]` warnings by default; silent with `--no-gc`; warnings only with `--gc-warn-only`
- `48_memory_block_scope.rh`: `autofree` and `Handle` declarations across functions and nested blocks with explicit frees
- `49_memory_invalid_free.rh`: double-free guard error that remains a `[guard]` error even with `--no-guards` and emits no leak cleanup warnings
- `50_memory_handle_type_error.rh`: analysis error for mixing `Handle` and `ptr` values in assignment
- `51_memory_without_access.rh`: `alloc`/`free` require `accessibleMemory = true`; succeeds with `--accessibleMemory`
- `52_memory_invalid_size.rh`: `alloc(0)` runtime error for a non-positive allocation size
- `53_memory_risk_excluded.rh`: memory operations now reported as `--risk` points (`alloc`, `free`, `autofree`) alongside the array access point; the filename is retained from stage 9
- `54_memory_cli_access.rh`: program without an in-code declaration enabled by CLI `--accessibleMemory` for execution, `--analyze`, and `--risk`, including memory risk output
- `55_memory_risk_alloc_constant.rh`: constant-size `alloc(64)` reports a low `3` risk score and explicit `free(h)` reports `4`
- `56_memory_risk_alloc_parameter.rh`: parameter-derived `alloc(n)` reports a boundary `7` risk score and debug-both output matches heuristic and neural-network scores
- `57_memory_risk_free.rh`: `free(h)` reports a low `4` risk score
- `58_memory_risk_autofree.rh`: `autofree a = alloc(64)` reports a single low `4` autofree risk point
- `59_memory_risk_loop.rh`: `alloc(n)` in one loop level scores `8 (boundary)` and in two nested loop levels scores `9 (high)`
- `60_collect_healthy.rh`: healthy array access used to demonstrate `--collect-data` with `outcome: "none"` and unchanged output
- `61_collect_guard_oob.rh`: out-of-bounds array access used to demonstrate a `guard` effect (and `fatal` effect with `--no-guards`) while preserving the original error
- `62_collect_leak.rh`: unfreed allocation used to demonstrate the separate cleanup `leak` record and `leak:<bytes> bytes` effect
- `63_collect_recover.rh`: undefined index read used to demonstrate `recover` effect with preserved warning behavior and strict `fatal` effect
- `64_strings.rh`: string values, byte length, concatenation, byte indexing, typed `string` and `+=`, and literal escapes
- `65_stdlib_ops.rh`: public standard-library time, sleep, environment, file existence, and missing-file read wrappers
- `66_risk_sys_kinds.rh`: standard-library file, process, time, and environment calls used to demonstrate Stage 13 `--risk` coverage and `nn=n/a`
- `67_guard_dangerous_command.rh`: dangerous command blocked by the default `[guard]` path and returning `-1` with `--no-guards`
- `68_gui_window.rh`: interactive Win32 GUI window with a polling event loop, backbuffer drawing, rectangle fill, and text (not part of headless CTest runs)

Some examples intentionally fail with analysis, guard, runtime, or strict errors and are checked for the expected phase, line, and diagnostic message by the test suite. The guard examples are tested both with default guards and with `--no-guards`, the recovery examples verify warnings, exit behavior, strict mode, and fatal-vs-recovery precedence, and the healthy examples verify that output is preserved. The risk examples verify the expected scores, labels, grouping, and determinism, and the test suite runs `--risk` over all stage 1 through stage 5 examples, checking that valid examples report deterministically and intentionally invalid examples still produce their normal errors. The test suite also runs `--analyze` behavior over the valid stage 1 through stage 10 examples, checks the unchanged stage 3 report for example 28, checks that `--analyze` remains strict for recoverable examples 29 and 31, and verifies deterministic output. The stage 9 and stage 10 tests verify `accessibleMemory` source and CLI precedence, `Handle` isolation from `ptr`, `alloc` size errors, `autofree` validation, explicit and cleanup frees, exact `[leak]` warning text, `--no-gc` and `--gc-warn-only` behavior, fatal-error cleanup suppression, the invalid-free guard exception under `--no-guards`, memory analysis caching and tamper rejection, memory risk scoring for constant, parameter-derived, loop, free, and autofree cases, debug-both output and determinism, maximum combination, preserved healthy output and fatal OOB/double-free guards, cache v4 memory-risk record round-trip and tamper rejection, and old cache invalidation. The cache and neural-network tests verify SHA-256 vectors, composite-key sensitivity to source, versions, thresholds, and configuration, binary round-trip serialization, expression rebinding, corrupt, stale, and tampered-cache fallback, `--no-cache` behavior, cache clearing, deterministic cache bytes, identical healthy output with and without cache, preserved recovery and strict behavior, exhaustive deterministic neural-network output over all 1536 valid feature vectors with eight point kinds, conservative maximum combination with the heuristic, output validation, fallback warnings, unchanged execution and fatal errors, high-risk-only neural-network evaluation on cache hits, non-caching of fallback results, and debug rendering modes.

## Tests

The `raha_tests` executable contains unit tests for the lexer, parser, analyzer, precondition analysis, guards, recovery, risk heuristic, neural-network risk model, analysis cache, data collection, interpreter, stage 9 memory API, stage 10 memory risk coverage, stage 12 buffered output and slot execution, and stage 13 strings, `sys_*` builtins, standard-library wrappers, guards, risk kinds, cache keys, and effects, plus acceptance tests for all examples. The stage 12 tests cover large-output print parity, partial output preserved on guard/runtime/strict failures, nested scopes, shadowing, parameters, recursion, pointers and address-of, typed/autofree declarations, shared declarations, loop variants, `goto` across scopes with missing-cell fallback, preserved variable names in errors, and cache-miss/cache-hit/`--no-cache` parity including pointer mutation and repeated function calls. A separate `raha_cache_cli` CTest script runs the `raha` executable against temporary copies of the cache, neural-network, and memory examples and verifies cache creation, cache hits without rewriting entries, corrupt-entry fallback and repair, `--no-cache`, `--analyze` and `--risk` cache isolation, `--risk-debug` modes and invalid combinations, `--clear-cache`, stale-source and configuration key changes, stage 8 cache scenarios, stage 9 memory flags and `[leak]` diagnostics, the invalid-free guard exception under `--no-guards`, `--accessibleMemory` cache-key separation and analyze/risk support with memory risk output, `--no-gc` and `--gc-warn-only` behavior and invalid combinations, memory analysis and memory risk cache round-trips, repeated fatal errors, and invalid CLI combinations.

The `raha_stage13_cli` CTest script exercises Stage 13 through the `raha` executable: string output and escapes, `sysAccess` source/CLI gating and usage errors, trusted standard-library file/process/time/environment wrappers, user shadowing, `sys_exit` codes and output flushing, dangerous-command and invalid-mode guards with `--no-guards` sentinels, effect JSONL records and `"nn":null`, guarded/no-guard collection behavior, `--risk` new-kind rendering and `nn=n/a` with deterministic old-kind numeric NN behavior, cache key behavior for source and CLI `sysAccess`, cache miss/hit/`--no-cache` collection parity, and the Stage 13 examples. A separate `raha_platform_separation` CTest script scans all core sources for Windows/POSIX headers and macros and checks that the platform layer files exist.

The `raha_data_cli` CTest script exercises stage 11 data collection end to end: fixed JSONL key order and exact record content, all eight executed point kinds and execution order, deterministic byte-identical output, default `raha_data.jsonl` and explicit `--data-out`, guard/fatal/recovery/leak effects, unchanged program output and diagnostics, `--no-guards`, `--strict`, `--accessibleMemory`, `--no-gc`, `--gc-warn-only`, invalid CLI combinations, unwritable data paths, and cache miss/hit/`--no-cache` parity including byte-identical cache files with and without `--collect-data`. When Python 3 is available, the `raha_train_skeleton` CTest script verifies the training skeleton's default/positional/`--input` invocation, JSONL validation, insufficient-data exit `0` below 50 labeled records, sufficient-data `TODO`/exit `3` behavior, malformed-input errors, and unchanged weights, and the `raha_bench_script` CTest script verifies that `tools/bench_interpreter.py` runs its output checks and baseline comparison. Run everything through CTest with:

```
ctest --test-dir build --output-on-failure
```

## Package Manager, Registry Server, Mirrors and Website

The package manager is built directly into the `raha` CLI (`src/package_manager.hpp/.cpp`). HTTP registries are plain static directories, so anyone can host, copy, or mirror them. No package manager work requires a separate executable.

### Package layout and archive format

A package is a directory containing `raha.risk` with `[package]` (`name`, `version`) and optional `[risk]` declarations. `raha pack <dir> --out <file.rpkg>` writes a deterministic `RAHA-PKG 1` archive: every regular file except `.raha_cache` is sorted by package-relative path and stored with its size and SHA-256, followed by the payload. The writer skips its own output file when packing in place.

Extraction is bounded (file count, per-file size, total expanded size), rejects absolute paths, drive letters, backslashes, `.`/`..` components, duplicates, and trailing payload data, verifies every file hash before writing anything, and installs atomically through `raha_packages/.tmp-<name>` before replacing `raha_packages/<name>`. The registry entry's archive SHA-256 and size are verified before extraction.

### CLI commands

```
raha install <name>[@<version>] [--registry <url>] [--project <dir>]
raha remove <name> [--project <dir>]
raha list [--project <dir>]
raha search [<query>] [--registry <url>] [--project <dir>]
raha info <name> [--registry <url>] [--project <dir>]
raha update [<name>] [--registry <url>] [--project <dir>]
raha pack <package-dir> [--out <file.rpkg>]
raha registry build <packages-root> --out <registry-dir> [--name <name>]
raha mirror add <http://url> [--name <name>] [--project <dir>]
raha mirror remove <name|url> [--project <dir>]
raha mirror list [--project <dir>]
raha mirror sync <url|name> [--out <dir>] [--project <dir>]
```

Installed packages live in `<project>/raha_packages/<name>/` and are recorded in `<project>/raha.lock` (`raha-lock 1`, sorted by name/version, with source URL and archive SHA-256). `remove` deletes both the installed directory and lock entry. Cross-package dependencies and an online CLI `publish` command are intentionally out of scope; publishing is done through the registry server's web UI or HTTP API described below.

### Auto risk training on install

After a successful install, if the package declares both `[risk] data` and `[risk] model`, the package manager runs the same deterministic training as `raha risk train <package>` on the freshly installed directory. Success prints `[risk] Trained risk model ...`. Packages with no risk section or data-only packages are left untouched and produce no noise. Training failures are reported as `[risk] warning: ...`, do not roll back or fail the installation, and never create or modify `raha.trust`. Explicit user trust is still the only way a package model may lower risk.

### Mirrors and fallback

Mirror order is read from `<project>/raha.mirrors` (`raha-mirrors 1`, lines of `<name> <http://url>`). When no mirrors file exists, the client uses `RAHA_MIRRORS` (comma/semicolon/space separated URLs), then `RAHA_REGISTRY_URL`, then the default `http://127.0.0.1:8787`. For `install`/`update`, the client tries mirrors in order and falls back to the next mirror on connection errors, HTTP errors, missing packages, size/hash mismatches, or invalid archives. Only `http://` URLs are supported for now; TLS will be terminated by a reverse proxy such as Nginx.

`raha mirror sync <source> --out <dir>` downloads `/api/v1/index.json`, all listed archives, verifies sizes and SHA-256, writes the same static registry layout (`api/v1/index.json`, `api/v1/packages/<name>.json`, `packages/<name>/<version>/<name>-<version>.rpkg`), and can itself be served as an independent mirror.

### Registry server in Raha

`packagemanager-server/server.rh` is a public package registry HTTP/1.1 server written in Raha on top of the `raha.web` framework and the Raha MySQL module (requires `sysAccess = true`, declared in the script). It serves the static registry endpoints plus an English web UI and publishing API:

- `GET /health` -> `{"status":"ok","server":"raha-pm-server","schema":1}`
- `GET /api/v1/status` -> server status, MySQL availability, configured upload limit
- `GET /api/v1/index.json`
- `GET /api/v1/packages/<name>.json`
- `GET /packages/<name>/<version>/<name>-<version>.rpkg`
- `GET /api/v1/auth/me`, `POST /api/v1/auth/register`, `POST /api/v1/auth/login`, `POST /api/v1/auth/logout` (form fields `username`, `password`; session token in an `HttpOnly` `raha_session` cookie)
- `GET /api/v1/ownership` -> publisher metadata for indexed versions
- `POST /api/v1/packages` -> raw `application/octet-stream` `.rpkg` body; requires a signed-in user. The server validates the archive structure and `raha.risk` manifest, verifies every entry hash, computes SHA-256 and size, writes the archive to `packages/<name>/<version>/<name>-<version>.rpkg`, updates `api/v1/index.json` and `api/v1/packages/<name>.json`, and records ownership in MySQL.
- `DELETE /api/v1/packages/<name>/<version>` -> requires the user who published that version; removes the archive, updates the JSON indexes, and deletes the ownership row.
- English web UI (`packagemanager-server/web/`): browse/search packages, inspect versions, download archives, register/sign in/out, upload `.rpkg` files, and delete versions owned by the signed-in user. It is served at `/` by default; when `RAHA_PM_WEBROOT` is set the configured static site stays at `/` and the registry UI is served at `/ui/`.

MySQL stores users (`users`), sessions (`sessions`), and version ownership (`package_versions`). The server creates the database and tables on startup when the configured account has permission. Passwords are stored as salted, iterated SHA-256 hashes. If MySQL is unavailable the server still starts and serves the static registry/UI, reports the problem in `/api/v1/status` and the UI, and returns `503` for registration, login, upload, and delete operations.

Environment variables: `RAHA_PM_HOST` (default `127.0.0.1`), `RAHA_PM_PORT` (default `8787`), `RAHA_PM_REGISTRY` (default `registry`), `RAHA_PM_WEBROOT` (optional static website root), `RAHA_PM_UI_DIR` (default `packagemanager-server/web`), `RAHA_PM_MAX_REQUESTS` (default `0` = serve forever; a positive value exits cleanly after that many handled connections, used by deterministic tests), `RAHA_PM_MAX_UPLOAD_BYTES` (default `8388608`), `RAHA_PM_DB_HOST` (default `127.0.0.1`), `RAHA_PM_DB_PORT` (default `3306`), `RAHA_PM_DB_USER` (default `root`), `RAHA_PM_DB_PASSWORD` (default empty), `RAHA_PM_DB_NAME` (default `raha_pm`), and `RAHA_MYSQL_LIBRARY` (optional override for the full path to `libmysql.dll`/`libmysqlclient.so`; normally unnecessary because the MySQL module automatically probes the system path and common local installations). Responses use `Connection: close`, and registry paths containing `..`, backslashes, `%`, `:`, or control bytes are rejected. `raha.web` also exposes `web.app_set_max_body(app, bytes)` so applications can raise the default 1 MiB request-body limit; the registry server configures it from `RAHA_PM_MAX_UPLOAD_BYTES`.

Build the bundled sample registry and run the server:

```
build/raha registry build examples/packages --out packagemanager-server/registry --name "Raha Official Registry"
RAHA_PM_PORT=8787 RAHA_PM_REGISTRY=packagemanager-server/registry RAHA_PM_WEBROOT=build/website build/raha packagemanager-server/server.rh
```

On Windows set the same variables with `$env:RAHA_PM_PORT="8787"` etc. Then install the sample package:

```
build/raha install math --registry http://127.0.0.1:8787 --project my_app
build/raha list --project my_app
build/raha risk trust raha_packages/math --project my_app
```

### Website and distribution build

The Persian static project website source lives in `website/` (overview, docs, package manager guide, server/mirror guide, project status, and download page). The `raha_website` build target (built by default) copies it to `build/website`, creates `build/RahaLang.zip`, and places a copy at `build/website/downloads/RahaLang.zip` for the download page. The site has no external dependencies and can be served by the Raha registry server via `RAHA_PM_WEBROOT=build/website` or by any static web server/CDN.

### Tests

`tests/test_package_manager.cpp` covers deterministic archive packing, round-trip extraction, tamper rejection, unsafe archive paths, registry building/parsing, auto training semantics (train, data-only inert, invalid data warning without trust), mirror config commands, and real localhost integration against `packagemanager-server/server.rh` using the compiled `raha` executable: health check, install with automatic risk training and lockfile, mirror sync, serving the mirror, installing from the mirror, and removal. When local MySQL is reachable it also exercises the English UI at `/`, registration, session cookies, `.rpkg` upload validation/indexing/download, ownership enforcement on delete, owner deletion, and logout against a test database; when MySQL is unavailable it verifies that those requests degrade cleanly to the read-only status path. `tests/test_website.cmake` verifies the generated website and distribution archive. Commit `Raha Lang.rar`, if present in a working tree, is never part of the feature files.
