# raha.test

`raha.test` is a small TAP-style test harness for Raha programs and packages. Tests
are ordinary named top-level functions registered in a suite; assertion failures
are recorded and reported without aborting the remaining tests in the suite.

The package manifest is `frameworks/test/raha.risk` (`name = raha.test`). Optional
risk metadata is intentionally omitted, so the package is inert and is never
auto-trusted.

## Importing

```raha
sysAccess = true
import "frameworks/test/test.rh" as t
```

`sysAccess = true` is only needed when calling `t.finish(summary)` because it calls
`sys_exit`. `suite_run` itself performs no OS calls.

## Suites

- `suite_new(name)` creates a suite map.
- `suite_add(suite, name, test_fn)` registers a named test function (a named
  top-level function with no parameters).
- `suite_run(suite)` runs all tests, prints TAP output, and returns a summary map:
  `{name, total, passed, failed_tests, failed_checks, ok}`.
- `suite_ok(summary)`, `exit_code(summary)`, and `finish(summary)` inspect or act on
  a summary. `finish` exits with code `0` on success and `1` on failure.

## Assertions

All assertions record a failure message and return a boolean so test code can
continue or branch:

- `assert_true(condition, message)`
- `assert_false(condition, message)`
- `assert_eq(actual, expected, message)`
- `assert_ne(actual, unexpected, message)`
- `assert_contains(text, needle, message)`
- `assert_not_contains(text, needle, message)`
- `assert_lt(left, right, message)`
- `assert_gt(left, right, message)`

TAP output uses `ok`/`not ok` lines, a `1..N` plan, failure details prefixed with
`#`, and a summary line. The runner exits non-zero for failing suites.

## Example

```raha
sysAccess = true
import "frameworks/test/test.rh" as t

function test_add() {
    t.assert_eq(2 + 3, 5, "addition")
}

function main() {
    suite = t.suite_new("math")
    t.suite_add(suite, "addition", test_add)
    t.finish(t.suite_run(suite))
}

main()
```

The example is `frameworks/test/example/run.rh`.

## Tests

Run the harness self-tests from the repository root:

```powershell
.\build\raha.exe frameworks\test\tests\run_tests.rh --no-cache
```

The self-test deliberately runs a failing suite to verify failure counting,
continues executing after assertion failures, and checks passing summaries.
CTest registers it as `raha_framework_test`.
