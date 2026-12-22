# Raha Lang

Raha Lang is a small interpreter for the Raha programming language, written in C++17. It implements the stage 1 language core and the stage 2 control-flow and pointer extensions.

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
raha <file.rh> [--start <function>] [--no-guards]
raha <file.rh> --analyze
```

The optional `--start <function>` argument selects the program entry point from the command line. The optional `--no-guards` argument disables the stage 4 runtime guards and restores the stage 3 runtime checks and messages. The `--analyze` option runs the static precondition analysis and prints its report without executing the program. `--analyze` cannot be combined with `--start` or `--no-guards`. These options must follow the source path as shown above; any other argument shape prints the usage line and exits with code 2. An unreadable source file also exits with code 2.

Exit codes:

- `0`: program finished successfully, including a successful `--analyze` operation
- `1`: a Raha syntax, analysis, guard, or runtime error occurred
- `2`: invalid command-line usage or unreadable input file

Raha diagnostics use the format:

```
<path>: [phase] line N, col C: message
```

The phase is `syntax`, `analysis`, `runtime`, or `guard`. Language errors stop execution and exit with code 1.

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

Some examples intentionally fail with analysis, guard, or runtime errors and are checked for the expected phase, line, and diagnostic message by the test suite. The guard examples are tested both with default guards and with `--no-guards`, and the precondition examples are also checked through `--analyze` for deterministic report output.

## Tests

The `raha_tests` executable contains unit tests for the lexer, parser, analyzer, precondition analysis, guards, and interpreter, plus acceptance tests for all examples. Run everything through CTest with:

```
ctest --test-dir build --output-on-failure
```
