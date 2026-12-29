# raha.template

`raha.template` is a small template engine written in Raha. It supports HTML-escaped
variables, raw variables, dot-path lookups, conditionals, and array loops without
requiring any OS access.

The package manifest is `frameworks/template/raha.risk` (`name = raha.template`).
Optional risk metadata is intentionally omitted, so the package is inert and is
never auto-trusted.

## Importing

```raha
import "frameworks/template/template.rh" as tpl
```

## Syntax

- `{{name}}` inserts an HTML-escaped value.
- `{{user.name}}` resolves a dot path in maps.
- `{{{html}}}` inserts a raw value without escaping.
- `{% if flag %}...{% else %}...{% endif %}` renders a conditional section.
- `{% if not flag %}...{% endif %}` negates a boolean condition.
- `{% if kind == "admin" %}...{% endif %}` compares values.
- `{% if kind != "guest" %}...{% endif %}` compares values.
- `{% for item in items %}...{% endfor %}` repeats over arrays.

Nested conditionals and loops are supported. Loop bodies get a child scope, so loop
variables do not leak into the caller's context or other iterations. Missing
variables resolve to the empty string, and missing loop collections render no
iterations.

Conditions use template truthiness: `false`, `no`, `0`, `0.0`, and empty strings are
false; other non-empty values are true. Equality and inequality compare stringified
values, and quoted operands are treated as string literals. Block tags must be well
formed for meaningful output.

## API

- `template_render(source, context)` renders a template string with a context map.
- `template_render_file(path, context)` reads a file with `read_file` and renders it.
- `template_escape(text)` exposes the HTML escape helper (`&`, `<`, `>`, `"`, `'`).

## Example

```raha
import "frameworks/template/template.rh" as tpl

context = map_new()
context["title"] = "Hello <Raha>"
items = ["one", "two"]
context["items"] = items

print(tpl.template_render(
    "<h1>{{title}}</h1>{% for item in items %}<p>{{item}}</p>{% endfor %}",
    context))
```

The example is `frameworks/template/example/render.rh`.

## Tests

```powershell
.\build\raha.exe frameworks\template\tests\run_tests.rh --no-cache
```

Tests cover escaping, raw interpolation, dot paths, missing values, if/else, `not`,
equality/inequality, nested conditionals, loops, nested loops, empty loops, loop
scoping, template files, and the escape helper. CTest registers it as
`raha_framework_template`.
