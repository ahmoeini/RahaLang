# raha.cli

`raha.cli` provides command and subcommand dispatch, option parsing, and help text
for Raha command-line programs. It works on an argument array so commands can be
unit-tested without spawning processes.

The package manifest is `frameworks/cli/raha.risk` (`name = raha.cli`). Optional
risk metadata is intentionally omitted, so the package is inert and is never
auto-trusted.

## Program arguments

Raha passes program arguments after a `--` separator:

```powershell
raha script.rh [raha options] -- <program arguments...>
```

The stdlib `command_args()` (and the underlying `sys_args()`) returns those
arguments as an array of strings. `--` cannot be combined with `--analyze`,
`--risk`, or `--clear-cache`.

## Application API

- `cli_new(name, version, description)` creates an application map.
- `cli_command(app, name, description, handler)` registers a top-level command.
- `cli_group(app, name, description)` registers a command group.
- `cli_subcommand(app, groupName, name, description, handler)` adds a subcommand to
  a group.
- `cli_run(app, args)` dispatches an argument array and returns the exit code:
  `0` success/help, the handler's return code, or `2` for usage errors.
- `cli_finish(app)` reads `command_args()`, runs the application, and calls
  `sys_exit` with the resulting status. Main programs using it need
  `sysAccess = true`.

Handlers are named top-level functions. They receive a context map created by
`parse_cli_options(raw, start)` with `args` (positional arguments), `arg_count`,
`options`, `command`, and `subcommand`.

## Context helpers

- `cli_arg(ctx, index)` returns a positional argument or `""`.
- `cli_arg_count(ctx)` returns the number of positional arguments.
- `cli_has_option(ctx, name)` checks an option flag.
- `cli_option(ctx, name)` / `cli_option_default(ctx, name, fallback)` read option
  values.
- `parse_cli_options(raw, start)` parses `--name`, `--name=value`, `-n`, `-n=value`,
  and stops option parsing at `--`.

Options are stored as their string value or `true` for bare flags. Unknown options
are preserved in the context rather than rejected, so commands can validate their
own options. Built-in commands include `help`, `--help`/`-h`, and
`--version`/`-v`; groups print subcommand help when invoked without a subcommand.

## Example

```raha
sysAccess = true
import "frameworks/cli/cli.rh" as cli

function greet(map ctx) {
    print("Hello, " + cli.cli_arg(ctx, 0))
    return 0
}

function main() {
    app = cli.cli_new("demo", "1.0.0", "Demo CLI")
    cli.cli_command(app, "greet", "Greet someone", greet)
    cli.cli_finish(app)
}

main()
```

Run the example:

```powershell
.\build\raha.exe frameworks\cli\example\demo.rh -- greet Raha --loud
.\build\raha.exe frameworks\cli\example\demo.rh -- db migrate up
```

## Tests

```powershell
.\build\raha.exe frameworks\cli\tests\run_tests.rh --no-cache
```

CTest registers `raha_framework_cli` and C++ tests for `--` argument forwarding and
invalid option combinations (`framework_cli_separator_arguments`).
