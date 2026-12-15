# Interactive calendar architecture

The calendar runs in its own native process. The C++ host owns LVGL, input, and presentation. Application TypeScript owns the calendar's selected civil date, view, and page. Compile strict TypeScript to JavaScript for the embedded runtime. Use direct LVGL bindings for layout, styling, events, widgets, and custom drawing, with linked native extensions for APIs that require explicit lifetime or callback handling.

The desktop and headless backends share the production LVGL renderer and pointer interface. Headless runs on an injected clock and captures pixels from the same flush path. Kindle evdev maps device coordinates into logical portrait coordinates. FBInk owns native framebuffer mapping and display updates. The host copies each LVGL flush into its own surface before releasing the buffer, batches physical work once per render cycle, and tracks pixel changes before requesting a refresh.

The Bun and Hono server in `image-renderer/` fetches provider events, normalizes timestamps, and projects occurrences onto calendar dates. The embedded QuickJS client uses these dates and time labels directly. It uses the device's configured `TZ` for the current date and midnight rollover.

The native host schedules sync and runs curl in a child process. The application validates the response and saves it through a synchronous native call that atomically replaces the cache. A valid snapshot becomes the active data even when the save fails. Event expiry and snapshot updates preserve the view and selected date, and Day and Agenda clamp the page to the available rows when rendering. At midnight, a selection on the previous today follows the new date.

On Kindle, the host coordinates idle suspend, RTC wakes, managed Wi-Fi, and optional battery reporting in the calendar request. The server stores the latest accepted report and exposes it to Prometheus. See [the snapshot and telemetry exchange](server-api.md#one-exchange-per-sync).

See [development](development.md) for native and QEMU checks, [deployment](deployment.md#device-verification) for physical-device results, and [upstream research](upstream-research.md) for the original runtime, binding, and toolchain evaluation.
