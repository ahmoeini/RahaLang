# Raha Lang

Raha Lang is a small interpreter for the Raha programming language, written in C++17. It implements the stage 1 language core, the stage 2 control-flow and pointer extensions, the stage 3 static precondition analysis, the stage 4 runtime guards, the stage 5 nonfatal runtime recovery policy, the stage 6 deterministic risk heuristic, the stage 7 deterministic analysis cache, and the stage 8 deterministic neural-network risk model integrated with the heuristic and cache.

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
raha <file.rh> [--start <function>] [--no-guards] [--strict] [--no-cache]
raha <file.rh> --clear-cache
raha <file.rh> --analyze
raha <file.rh> --risk [--risk-debug=nn|heuristic|both]
```

The optional `--start <function>` argument selects the program entry point from the command line. The optional `--no-guards` argument disables the stage 4 runtime guards and restores the stage 3 runtime checks and messages. The optional `--strict` argument disables stage 5 recovery so recoverable runtime errors fail fast with the `strict` phase. The optional `--no-cache` argument disables the stage 7 analysis cache for that run. The `--clear-cache` option removes the analysis cache directory for the source location without parsing or executing the program. The `--analyze` option runs the static precondition analysis and prints its report without executing the program or using the cache. The `--risk` option runs the mandatory stage 6 and stage 8 risk analysis and prints its report without executing the program or using the cache. `--risk-debug=nn`, `--risk-debug=heuristic`, and `--risk-debug=both` select the stage 8 risk report view and are accepted only together with `--risk`. Normal execution uses the stage 7 analysis cache and always includes the stage 8 neural-network risk model. `--no-cache` disables cache reading and writing so execution always performs full analysis, while `--clear-cache` removes the `.raha_cache` directory next to the source file and exits without parsing or executing the program.

`--analyze` cannot be combined with `--start`, `--no-guards`, `--strict`, `--no-cache`, or `--clear-cache`. `--risk` cannot be combined with `--analyze`, `--start`, `--no-guards`, `--strict`, `--no-cache`, or `--clear-cache`. `--risk-debug` cannot be used without `--risk`. `--clear-cache` cannot be combined with any other option. These options must follow the source path as shown above, and each option may not be repeated; any other argument shape, invalid debug value, conflicting combination, or duplicate option prints the usage line and exits with code 2. An unreadable source file also exits with code 2.

Exit codes:

- `0`: program finished successfully, including runs that recovered from recoverable errors, a successful `--analyze` or `--risk` operation, and a successful `--clear-cache` operation
- `1`: a Raha syntax, analysis, guard, runtime, or strict error occurred
- `2`: invalid command-line usage or unreadable input file

Raha diagnostics use the format:

```
<path>: [phase] line N, col C: message
```

The phase is `syntax`, `analysis`, `runtime`, `guard`, or `strict`. Default recovery warnings use the format:

```
<path>: [recover] line N, col C: reason
```

Recovery warnings are written to standard error while execution continues. Language errors and strict failures stop execution and exit with code 1.

## Language Summary

### Variables and Types

Variables are introduced by assignment and can be declared locally in the current scope with `:=`.

```
x = 10
y := 20
```

Typed declarations require an initializer and support `int`, `unsigned int`, `float`, `bool`, `array`, and `ptr`:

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

Untyped assignments may change the dynamic type of a variable unless it is `fixed`. Typed assignments, initializers, comparisons, arithmetic, and condition checks follow the static and runtime rules of the language. Integer overflow, unsigned underflow, negative unsigned values, division by zero, modulo by zero, and out-of-bounds array indexing are runtime errors.

### Expressions and Statements

Supported expressions include numeric and boolean literals, array literals, variables, parentheses, unary `-` and `not`, binary arithmetic, comparisons, `and`/`or`, array indexing, function calls, the built-in `print`, and the built-in `len`.

`print` accepts any number of arguments and writes them space-separated on one line. `len` returns the length of an array.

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

Control flow includes `if`/`else`, `while`, C-style `for`, `for i in start..end`, `for i in array`, `for v of array`, and `foreach v in array`. Functions accept typed or untyped parameters (`int`, `unsigned int`, `float`, `bool`, `array`, `ptr`, optionally with `fixed`) and may return values with `return`. Function definitions are allowed only at top level.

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

The address operator is restricted to local non-array scalar variables. Taking the address of an array, an array element, a function, or a pointer is not allowed. Pointer-to-pointer declarations such as `ptr ptr p` and repeated dereference such as `**p` are analysis errors.

Statically known pointer values cannot be used with arithmetic, ordered or equality comparisons, logical operators, indexing, or condition contexts; these are analysis type errors. If a pointer value reaches an operation only through dynamically typed parameters or unknown return types, the interpreter reports the corresponding runtime error instead.

Pointer cells carry an identity and generation counter. Local storage is invalidated when its scope exits, so a pointer that outlives its target becomes dangling. Dereferencing a non-pointer value or a dangling pointer is a runtime error. There is no null literal and no `ptr p = 0` special case; invalid pointer values are detected dynamically on dereference.

Assigning through a dereferenced pointer respects `fixed` type locks on the target variable. Assigning a pointer or an array through `*p` is rejected because pointers refer only to scalar variables.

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

The command `raha <file.rh> --analyze` runs the analyzer and then a deterministic precondition analysis over each function in the file. It does not execute the program, insert guards, or change runtime behavior. The report is printed in function definition order:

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

A deferred precondition is still enforced when its operation executes; it is checked by the operation guard rather than at function entry. Entry-checkable preconditions print only their `requires` line, so the analyze output for simple cases is preserved.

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

### Null-Equivalent Invalid Pointers and Deferred Checks

Raha has no `null` literal, no pointer casts, and no `ptr p = 0` special case. The stage 3 precondition text `p != null` therefore represents pointer validity rather than a comparison with a literal value. In stage 4, the null-equivalent invalid pointer cases are:

- a non-pointer value reaching a dereference through dynamically typed code, such as an `int` returned by an untyped function and then stored in an untyped variable used with `*p`;
- an invalid pointer whose target does not exist or is not alive;
- a dangling pointer whose target cell was released when its scope exited.

For example, if `p = identity(5)` produces the integer `5` and the program evaluates `*p`, the default pointer guard reports `[guard] ... pointer guard failed ...: cannot dereference non-pointer value (got int)`, while `--no-guards` reports the stage 3 runtime error `invalid pointer dereference: value is not a pointer (got: int)`.

A precondition marked as deferred in the `--analyze` report is not ignored. For example, if an index expression calls a helper function, the entry guard cannot evaluate it before the body runs, so the array access itself performs the bounds guard when it executes. The `--analyze` report adds `note: entry check deferred to operation guard for '<precondition text>'` after that `requires` line. Simple entry-checkable preconditions keep the stage 3 report text unchanged, and `--analyze` still never executes the program or triggers guards.

### Disabling Guards

Passing `--no-guards` disables the four stage 4 guard categories and restores the stage 3 runtime checks and diagnostics exactly. `--no-guards` may be combined with `--start` for normal execution, but it cannot be combined with `--analyze`; that combination is a usage error that prints the usage line and exits with code 2.

With default guards, an out-of-bounds access in `07_out_of_bounds.rh` reports a `[guard]` error at line 3, while `--no-guards` reports the stage 3 `[runtime]` out-of-bounds error. The same comparison applies to division or modulo by zero, invalid pointer dereference, dangling pointer dereference, and function-entry preconditions; the guard forms fail at entry or at the operation, while the stage 3 forms fail later at the original runtime check.

## Stage 5 Features

### Nonfatal Runtime Error Recovery

Stage 5 enables deterministic nonfatal recovery by default. Only four runtime error categories are recoverable:

- **Undefined variable reads:** reading a variable that is not defined recovers to the default value `0`. Assigning to an undefined variable still introduces a variable as before, taking its address (`&x`) and calling an undefined function are still analysis errors, and each undefined read produces its own warning.
- **Missing function return values:** using the result of a function that ends through a bare `return` or without a `return` recovers to `0`. The warning is reported at the call site. Calling such a function as a standalone expression statement is still valid and does not warn.
- **Implicit incompatible numeric typing:** assigning, initializing, passing, or returning a numeric value into an incompatible numeric declared type recovers with a deterministic conversion and warning. Float-to-integer conversions truncate toward zero and saturate at the integer bounds; negative floats converted to `unsigned int` saturate to `0`; integer and unsigned values convert to `float` by ordinary conversion.
- **Uninitialized shared variables:** `shared name` without an initializer declares a shared variable in the target scope with no value. Reading it before assignment recovers to `0` and warns; assignment initializes the variable for later reads.

Each recovery writes a `[recover]` warning to standard error with the source path, line, column, and reason, and execution continues. A program that finishes with only recoveries exits with code 0. Healthy programs produce exactly the same output as stage 4 and no `[recover]` warnings.

Fatal errors are never recovered or hidden. Out-of-bounds array indexing, division or modulo by zero, invalid or dangling pointer dereference, missing `goto` labels, redefinitions, pointer-to-pointer violations, invalid targets, and nonnumeric type mismatches remain fatal. With guards enabled these keep their `[guard]` diagnostics; with `--no-guards` they keep their `[runtime]` diagnostics. If a recoverable warning occurs before a fatal failure, the fatal error still stops execution and determines the exit code.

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

The heuristic reports five kinds of sensitive points:

- array access `arr[i]`
- division and remainder `x / y` and `x % y`
- dereference `*p`
- user-defined function calls, scored using stage 3 preconditions
- `goto` statements

The built-in `print` and `len` calls are not reported as risk points. Each point is evaluated as:

```
risk = clamp(base + adjustments, 1, 10)
```

Base scores are `6` for array access, `6` for division or remainder, `8` for dereference, `4` for a call, and `3` for `goto`. Adjustments are deterministic and conservative:

- `+2` when the index, divisor, or pointer is dynamically unknown, including values derived from function parameters.
- `-2` when the index or divisor is a statically known safe constant, such as `arr[0]` with a known array length and in-bounds index, or a non-zero constant divisor. A dereference of a direct address-of expression such as `*(&x)` is also treated as a known safe point.
- An additional `+2` for statically known hazards such as a constant out-of-bounds index or a constant zero divisor.
- `+1` per enclosing loop level, capped at `+3` for nested loops. Loop conditions and bodies count as inside the loop.
- `+1` when the point is inside an `if` condition expression; points in the `if` body do not receive this adjustment.
- `+2` for a function call when the target function has at least one stage 3 precondition.
- `-3` when a stage 4 guard directly covers the risk: statically safe points whose operation guard always passes, or calls whose target preconditions are all entry-checkable and checked by the entry guard.
- `-1` when an operational guard exists but dynamic risk remains: array accesses, division or remainder, and dereferences with unknown or parameter-derived operands, or calls whose target preconditions are deferred.
- Calls to functions without preconditions and `goto` statements have no guard adjustment.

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

The `--risk` option uses the execution-mode analyzer, so recoverable undefined reads and implicit numeric mismatches from stage 5 do not prevent a risk report. Syntax errors, missing `goto` labels, pointer-depth violations, redefinitions, invalid start targets, and other structural errors still stop the report with their normal diagnostics. `--risk` cannot be combined with `--analyze`, `--start`, `--no-guards`, `--strict`, `--no-cache`, or `--clear-cache`. Those invalid combinations print the usage line and exit with code 2. `--analyze` remains strict and unchanged, and normal execution keeps identical output and guard behavior.

## Stage 7 Features

### Deterministic Analysis Cache

Stage 7 adds a deterministic on-disk analysis cache that avoids repeating stage 3 precondition collection, stage 6 risk heuristic scoring, stage 8 neural-network risk work, and stage 4 guard decision planning when the same source is run again with the same configuration. The cache only stores analysis data. It never stores program output, variable values, runtime recovery results such as the default recovery value `0`, or runtime errors. It is a performance and analysis-reuse mechanism for risk reduction, not a proof of safety and not a security boundary.

The cache lives in a `.raha_cache` directory next to the source file. Each cache entry is named `<key-hex>.cache` inside that directory. The directory can be deleted manually at any time without harming the program, and `raha <file.rh> --clear-cache` removes the whole `.raha_cache` directory for that source location without parsing or executing the program. Because the directory is shared by all source files in the same folder, clearing it removes all cached entries for that folder.

The composite cache key is a SHA-256 hash computed from a canonical serialization of:

- the complete source text of the `.rh` file
- the interpreter version identifier `raha-0.8.0`
- the risk heuristic version identifier, currently `1`
- the neural-network risk model version identifier, currently `1`
- the risk thresholds `7` for `boundary` and `9` for `high`
- the cache format version, currently `2`
- the execution configuration that affects analysis: whether guards are enabled, whether strict mode is enabled, and the CLI `--start` function name if any

The file path is not part of the key and is not stored in the cache content, so moving the same source and configuration to another directory reuses the same key. Changing the source, interpreter version, heuristic version, neural-network version, risk thresholds, format version, `--no-guards`, `--strict`, or `--start` changes the key and causes a full analysis instead of a cache hit. The SHA-256 implementation is self-contained and uses only the C++17 standard library; no external hashing library is required.

The cache file uses a binary format with an eight-byte magic header, a format version, the 32-byte key, the payload length, a SHA-256 hash of the payload, and a length-prefixed payload. The payload stores:

- the SHA-256 hash of the source text, checked against the current source on load
- stage 3 function preconditions with requirement kind, text, parameter, upper-bound information, entry-checkability, and source positions for expression rebinding
- the stage 6 and stage 8 risk report string with all scores and labels
- structured risk point records for every reported point, including group header, kind, line, column, rendered text, the 13 model input features, heuristic score, neural-network score, and final score
- stage 4 guard decision records for array index, division, modulo, dereference, and entry guard points

Stage 5 recovery behavior is runtime policy and is not cached as separate analysis data; only the strict/guard configuration that influences analysis is part of the key. Analysis errors are never cached. A cache entry with a mismatched source hash, malformed risk record, inconsistent features, invalid score combination, or report that does not match its risk records is rejected as invalid.

On a cache miss or after a corrupt or stale entry, execution parses and analyzes the program as in earlier stages. After a successful analysis it writes the cache entry atomically through a temporary file, ignoring any write failure silently, and then runs the program. On a cache hit, the interpreter parses the source to build the current AST, rebinds cached precondition expressions to that AST, skips precondition collection and guard decision planning, and validates the cached risk records against the current AST with a fresh scan. For cached points whose final score is below `7`, the neural network is not run again. For cached points whose final score is at least `7`, the neural network is evaluated again and must reproduce the cached neural-network and final scores; any mismatch rejects the cache entry and triggers a full analysis. If the cache entry is missing, has a different key, has invalid magic or format version, fails its payload hash or length checks, contains truncated or malformed fields, has invalid risk records, has a mismatched source hash, or its preconditions cannot be rebound to the parsed program, the interpreter silently falls back to full analysis without crashing or printing a cache error. A later successful analysis replaces the invalid entry. A neural-network fallback result is never written to the cache, and an existing valid cache entry is not rewritten when a cache hit encounters a neural-network fallback.

The cache never hides fatal errors. A program with a syntax, analysis, guard, or runtime error still reports that error on every run; an out-of-bounds program for example fails with the guard error on the first run and again on a cache hit. Healthy programs produce identical output, warnings, and exit codes with or without the cache, and repeated runs with the same source and configuration produce byte-identical cache entries. `--no-cache` always performs full analysis, including the neural network on every risk point, and neither reads nor writes cache entries. `--analyze` and `--risk` always produce fresh uncached reports and neither read nor write cache entries. The cache format uses a checksum to detect accidental corruption and simple manual edits; it is not encrypted or authenticated against deliberate recomputation.

## Stage 8 Features

### Mandatory Deterministic Neural-Network Risk Model

Stage 8 adds a deterministic neural-network risk model that is always part of normal analysis and `--risk`. There is no command-line switch to disable it. The network runs entirely in the interpreter using only the C++17 standard library and fixed embedded weights; no Python, external runtime, or additional executable is required at run time. The optional offline script `tools/train_risk_nn.py` documents how the weights were distilled and can regenerate `src/risk_nn_weights.hpp`; it is outside the interpreter and is not needed to build or use Raha Lang.

Each risk point is converted into the same 13 integer inputs:

- a one-hot encoding of the five point kinds: array index, division or remainder, dereference, user-defined call, and `goto`
- `fromInput`: whether a relevant operand is derived from a function parameter
- `inLoop`: whether the point is inside a loop
- `loopDepth`: enclosing loop depth clamped to `0` through `3`
- `inIf`: whether the point is inside an `if` condition
- `knownSafe`: whether static analysis proved the operation hazard free
- `knownUnsafe`: whether static analysis proved a known hazard such as a constant out-of-bounds index or zero divisor
- `hasDirectGuard`: whether a direct stage 4 guard covers the point
- `hasPrecondition`: whether a relevant stage 3 precondition exists

Input validation rejects non-binary flags, a non-one-hot point kind, impossible loop-depth or in-loop combinations, and mutually exclusive `knownSafe` and `knownUnsafe` flags. The fixed architecture is `13 -> 16 (ReLU) -> 1`. The single real output is rounded with `floor(x + 0.5)` and clamped to the score range `1` through `10`. The embedded weights were distilled over all 960 valid feature vectors so the network reproduces the deterministic stage 6 heuristic score on every valid input. The final score is always:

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
- `29_recover_undefined.rh`: undefined variable reads recover with warnings
- `30_recover_missing_return.rh`: missing function return values recover to zero
- `31_recover_numeric.rh`: implicit numeric conversions recover with warnings
- `32_recover_shared.rh`: uninitialized shared variable read recovers to zero
- `33_recover_strict.rh`: recoverable failure stopped by `--strict`
- `34_recover_fatal_guard.rh`: recoverable warning followed by a fatal guard error
- `35_recover_healthy.rh`: healthy program unchanged by recovery
- `36_risk_array_input.rh`: risk report for parameter-derived array indexing
- `37_risk_array_constant.rh`: risk report for constant known-safe array indexing
- `38_risk_division_input.rh`: risk report for parameter-derived division
- `39_risk_deref_input.rh`: risk report for dereference of a parameter-derived pointer
- `40_risk_goto.rh`: risk report for `goto`
- `41_risk_none.rh`: program with no risk points
- `42_cache_healthy.rh`: healthy program used for first-run cache population, second-run cache reuse, stale-key and `--no-guards` key changes, corrupt-entry fallback, and unchanged output checks
- `43_cache_fatal_oob.rh`: fatal array bounds guard or runtime error that must repeat even when a valid cached analysis is present
- `44_nn_cache_mix.rh`: healthy program with one boundary risk point and two low risk points used to verify full neural-network analysis on a cache miss or `--no-cache` and high-risk-only neural-network evaluation on a cache hit
- `45_nn_fatal_oob.rh`: fatal array bounds guard or runtime error that repeats under the mandatory stage 8 neural-network model and cache hits

Some examples intentionally fail with analysis, guard, runtime, or strict errors and are checked for the expected phase, line, and diagnostic message by the test suite. The guard examples are tested both with default guards and with `--no-guards`, recovery examples are checked for `[recover]` warnings and strict failures, risk examples are checked for deterministic `--risk` reports and debug views, cache examples are checked for cache hits, stale keys, corrupt-entry fallback, `--no-cache`, `--clear-cache`, neural-network evaluation on hits, and repeated fatal errors, and the precondition examples are also checked through `--analyze` for deterministic report output.

## Tests

The `raha_tests` executable contains unit tests for the lexer, parser, analyzer, precondition analysis, guards, recovery, risk heuristic, neural-network risk model, analysis cache, and interpreter, plus acceptance tests for all examples. A separate `raha_cache_cli` CTest script runs the `raha` executable against temporary copies of the cache and neural-network examples and verifies cache creation, cache hits without rewriting entries, corrupt-entry fallback and repair, `--no-cache`, `--analyze` and `--risk` cache isolation, `--risk-debug` modes and invalid combinations, `--clear-cache`, stale-source and configuration key changes, stage 8 cache scenarios, repeated fatal errors, and invalid CLI combinations. Run everything through CTest with:

```
ctest --test-dir build --output-on-failure
```
