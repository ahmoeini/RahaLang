# raha.gui

`raha.gui` is a small stateful wrapper over the standard GUI primitives
(`create_window`, `show_window`, `poll_event`, `begin_frame`, `clear`, `fill_rect`,
`draw_text`, `end_frame`, and event accessors). It adds an application map, event
callbacks, a draw callback, color helpers, and a main loop.

The package manifest is `frameworks/gui/raha.risk` (`name = raha.gui`). Optional
risk metadata is intentionally omitted, so the package is inert and is never
auto-trusted.

## Importing

```raha
sysAccess = true
import "frameworks/gui/gui.rh" as gui
```

Main programs that open a window should grant `sysAccess = true`. Framework files
cannot declare `sysAccess` themselves. Dispatch and state helpers work without a
window, so application logic can be tested headlessly.

## Application API

- `gui_new(title, width, height)` creates an app map with `window = -1` (closed),
  `running = true`, event fields, a clear color, a callback table, and a draw slot.
- `gui_open(app)` validates dimensions, creates/shows the window, and returns its
  handle, or `-1` when invalid/unavailable.
- `gui_close(app)`, `gui_window(app)`, `gui_is_open(app)`.
- `gui_on(app, event, handler)` registers an event callback. Handlers are named
  top-level functions receiving the app map.
- `gui_on_draw(app, handler)` registers the per-frame draw callback.
- `gui_set_clear_color`, `gui_set_title`, `gui_set_viewport`, `gui_style`.
- `gui_dispatch(app, event, key, x, y, button)` updates event state (`event`, `key`,
  `mouse_x`, `mouse_y`, `button`), handles quit/resize defaults, invokes a callback
  if registered, and returns whether a callback ran. It performs no OS calls.
- `gui_stop(app)` stops the main loop.
- `gui_step(app, timeoutMs)` polls an event, dispatches it, and returns
  `{event, handled, close_requested}` (empty map when no window is open).
- `gui_draw_frame(app)` draws one frame using the registered draw callback and clear
  color; returns `false` when no window is open.
- `gui_run(app)` opens the window, runs until close/quit/stop, closes the window, and
  returns the number of frames drawn (`-1` if the window could not open).

The quit event (`event_quit()`) sets `running` to `false`; a registered quit callback
still runs. Resize events update `width`/`height` from the event dimensions.

## Color helpers

- `gui_rgb(r, g, b)` packs `0xRRGGBB`.
- `gui_hex_color("#RRGGBB")` parses hex colors (with or without `#`) and returns
  `-1` for invalid input.

## Example

```raha
sysAccess = true
import "frameworks/gui/gui.rh" as gui

function on_key(map app) {
    if app["key"] == 27 { gui.gui_stop(app) }
}

function draw(map app) {
    win = gui.gui_window(app)
    fill_rect(win, 40, 40, 240, 80, gui.gui_rgb(255, 136, 0))
    draw_text(win, 56, 64, "Hello", 20, 16777215)
}

function main() {
    app = gui.gui_new("raha.gui example", 640, 360)
    gui.gui_set_clear_color(app, gui.gui_hex_color("#20242C"))
    gui.gui_on(app, event_key_down(), on_key)
    gui.gui_on_draw(app, draw)
    gui.gui_run(app)
}

main()
```

The example is `frameworks/gui/example/demo.rh`.

## Tests

```powershell
.\build\raha.exe frameworks\gui\tests\run_tests.rh --no-cache
```

Tests cover color packing/parsing, app state, callbacks and event dispatch, resize
updates, quit handling, headless drawing no-ops, invalid window dimensions, close
safety, and stop behavior. CTest registers it as `raha_framework_gui`.
