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
raha <file.rh>
raha <file.rh> --start <function>
```

The optional `--start <function>` argument selects the program entry point from the command line. It must follow the source path as shown above; any other argument shape prints the usage line and exits with code 2. An unreadable source file also exits with code 2.

Exit codes:

- `0`: program finished successfully
- `1`: a Raha syntax, analysis, or runtime error occurred
- `2`: invalid command-line usage or unreadable input file

Raha diagnostics use the format:

```
<path>: [phase] line N, col C: message
```

The phase is `syntax`, `analysis`, or `runtime`. All language errors stop execution and exit with code 1.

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

Control flow includes `if`/`else`, `while`, C-style `for`, `for i in start..end`, `for i in array`, `for v of array`, and `foreach v in array`. Functions accept untyped parameters and may return values with `return`. Function definitions are allowed only at top level.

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

## Examples

The `examples` directory contains language examples and acceptance checks:

- `01_while.rh`: `while` loop
- `02_factorial.rh`: recursive function
- `03_array_forof.rh`: arrays, indexing, and array iteration forms
- `04_if_else_braces.rh` and `04b_if_else_colon.rh`: brace and colon block styles
- `05_for_c.rh` and `05b_for_range.rh`: C-style loops and range loops
- `06_syntax_error.rh`: syntax error due to mixed block styles
- `07_out_of_bounds.rh`: runtime array bounds error
- `08_goto_loop.rh`: `label` and `goto` loop
- `09_duplicate_label.rh`: duplicate label analysis error
- `10_missing_label.rh`: missing `goto` target analysis error
- `11_pointer_write.rh`: pointer reads, writes, and typed pointer declaration
- `12_invalid_pointer_deref.rh`: runtime dereference of a non-pointer value
- `13_dangling_pointer.rh`: runtime dereference of a dangling pointer
- `14_startpoint_main.rh`: in-code `startPoint` and skipped top-level execution
- `15_startpoint_cli_override.rh`: CLI `--start` overriding in-code `startPoint`
- `16_missing_start_target.rh`: missing `startPoint` target analysis error
- `17_parameterized_start_target.rh`: parameterized `startPoint` target analysis error

Some examples intentionally fail with analysis or runtime errors and are checked for the expected phase, line, and diagnostic message by the test suite.

## Tests

The `raha_tests` executable contains unit tests for the lexer, parser, analyzer, and interpreter, plus acceptance tests for all examples. Run everything through CTest with:

```
ctest --test-dir build --output-on-failure
```
