# raha.web

`raha.web` is a small HTTP/1.1 web framework written entirely in Raha. It provides
request/response maps, a registration-order router, middleware, JSON helpers, safe
static file serving, and a sequential network server over the standard `net`
module.

The package manifest is `frameworks/web/raha.risk` (`name = raha.web`). Optional risk
metadata is intentionally omitted, so the package is inert and is never auto-trusted.

## Importing

```raha
sysAccess = true
import "frameworks/web/web.rh" as web
```

Main programs that call `app_serve` or `app_serve_limit` need `sysAccess = true`
because the network server uses OS sockets. Imported framework files do not grant
themselves `sysAccess`; grant it only in the main program.

## Application API

- `app_new()` creates an application map.
- `app_get`, `app_post`, `app_put`, `app_delete`, `app_patch`, `app_options`
  register a named handler for a route pattern.
- `app_use(app, middleware)` adds middleware in registration order.
- `app_static(app, prefix, dir)` serves files under `dir` below `prefix`
  (`GET`/`HEAD` only; the request must be a `GET` here).
- `app_handle(app, method, target, headers, body)` handles one request without any
  network I/O and returns a response map. This is the primary unit-test entry point.
- `app_serve(app, host, port)` serves until the process stops.
- `app_serve_limit(app, host, port, maxRequests)` serves until `maxRequests`
  requests have been handled (`0` means unlimited); useful for tests and examples.

Routes are matched in registration order. Patterns support exact segments, `:name`
parameters (captured percent-decoded into `req["params"]`), and `*name` wildcards
(capturing the remaining path). Unmatched paths return `404`; paths that match a
route with a different method return `405` with an `Allow` header.

## Handlers and middleware

Handlers and middleware are ordinary named top-level Raha functions (anonymous
functions are not part of the language). A handler receives the request map and
returns a response map.

Middleware receives the request map and returns:

- `web.next()` (an empty map) to continue to the next middleware or the router; or
- a non-empty response map to short-circuit request handling immediately.

Middleware may mutate the request map before returning `next()`.

```raha
function require_token(map req) {
    if web.request_header(req, "Authorization") != "Bearer secret" {
        return web.text_status(401, "unauthorized")
    }
    return web.next()
}

function hello(map req) {
    return web.json(map_new())
}
```

## Request helpers

- `request_method(req)`, `request_path(req)`, `request_body(req)`
- `request_param(req, name)` for route parameters
- `request_query(req, name)` / `request_query_default(req, name, fallback)`
- `request_header(req, name)` (header names are case-insensitive)
- `request_json(req)` parses the request body with `json_parse`

Requests created by `app_handle` have the shape
`{method, path, query, headers, params, body, target}`.

## Response helpers

- `response(status, body)`, `with_header`, `response_with_header`, `with_status`
- `text`, `text_status`, `html`, `html_status`
- `json`, `json_status`, `redirect`, `redirect_status`, `status_text`
- `response_header(res, name)`
- `normalize_response`, `serialize_response`
- `parse_http_request(raw, maxBody)` parses a raw HTTP request for testing.

Response maps have the shape `{status, reason, headers, body}`; response header keys
are normalized to lowercase.

## Static files

`app_static` serves files from the configured directory, maps an empty relative path
to `index.html`, and picks a content type from the file extension. Paths are
percent-decoded and rejected if they contain `..`, backslashes, drive colons, or NUL
bytes, so traversal outside the configured root is blocked.

## Security and limits

The server reads request heads with a 64 KiB limit and bodies with a 1 MiB limit,
rejects invalid `Content-Length` values, and always sends `Connection: close`.
`raha.web` is intended as a compact, readable framework; it is not a hardened
production reverse proxy and should run behind one when exposed to the Internet.

## Tests and example

Run the framework tests from the repository root:

```powershell
.\build\raha.exe frameworks\web\tests\run_tests.rh --no-cache
```

The CTest suite also runs `raha_framework_web` and a real localhost HTTP server test
(`framework_web_real_http_server`) that exercises routing, query parsing, static
files, 404 handling, and response serialization end to end.

The example application is `frameworks/web/example/app.rh`:

```powershell
.\build\raha.exe frameworks\web\example\app.rh
```
