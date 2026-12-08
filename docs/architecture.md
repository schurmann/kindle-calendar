# Interactive calendar architecture

The calendar runs in its own native process. The C++ host owns LVGL, input, and presentation. Application TypeScript owns the calendar's selected civil date, view, and page. Compile strict TypeScript to JavaScript for the embedded runtime. Use direct LVGL bindings for layout, styling, events, widgets, and custom drawing, with linked native extensions for APIs that require explicit lifetime or callback handling.

The desktop and headless backends share the production LVGL renderer and pointer interface. Headless runs on an injected clock and captures pixels from the same flush path. Kindle evdev maps device coordinates into logical portrait coordinates. FBInk owns native framebuffer mapping and display updates. The host copies each LVGL flush into its own surface before releasing the buffer, batches physical work once per render cycle, and tracks pixel changes before requesting a refresh.

The existing Hono server owns provider authentication and event normalization. Snapshots carry server-projected civil dates so clients without Intl do not need IANA time-zone rules. Background synchronization replaces a validated cache atomically. Applying a snapshot leaves the selected date, view, and page in application state.

## Milestones and verification

1. Build a native LVGL probe with a custom canvas and pointer event. Run it on SDL and cross-build the ARM probe.
2. Embed QuickJS. Generate a typed subset and add an explicit native extension. Drive the probe from TypeScript.
3. Exercise the shared LVGL rendering path with deterministic headless input and screenshot regression tests.
4. Implement month, day, and agenda views. Verify selection, paging, swipe, and today.
5. Add the versioned snapshot endpoint to the existing server. Verify provider normalization, atomic cache replacement, and offline behavior.
6. Cross-build the Kindle backend and provide reversible launch and installation. Verify the panel, input and firmware services on physical hardware.

The repository implements the six slices. Desktop and headless rendering, ARM headless execution, and the mock API are verified. See [deployment](deployment.md#device-verification) for the remaining device and firmware checks.

See [upstream research](upstream-research.md) for runtime, binding, and toolchain alternatives.
