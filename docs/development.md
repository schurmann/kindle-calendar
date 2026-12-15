# Development

The build uses GNU make 4.3+, GCC/G++, Python 3, Node/npm, curl, tar and SHA-256 tools. The desktop target additionally uses pkg-config and SDL2 development headers. The Kindle target also needs zstd. The source archives and GCC cross-toolchain are pinned by checksum. TypeScript is pinned in the npm lockfile. The desktop compiler and SDL2 come from the host. A clean checkout downloads dependencies into `interactive/build/deps`.

From the repository root:

```sh
make -C interactive test desktop
cd interactive
build/desktop/calendar --desktop build/calendar.js
```

Remote sync requires curl at runtime. With no `CALENDAR_API_URL`, the application uses sample events. Desktop settings include `CALENDAR_SCALE=0.5`, `CALENDAR_GRAY_LEVELS=4` and `CALENDAR_REFRESH_MS=120`. Left mouse input maps to the shared pointer path. Press and drag to swipe.

## Testing

`make -C interactive test` runs the native activity tests, the TypeScript calendar clock checks, the headless LVGL interaction suite, and the Kindle lifecycle script tests with mocked services. The interaction suite covers touch injection, a simulated LVGL clock, grayscale screenshot hashes, a loopback snapshot server and offline restart. Set `CALENDAR_TEST_NOW=YYYY-MM-DD` to fix the civil date manually. The headless protocol accepts `touch X Y DOWN`, `advance MILLISECONDS`, `shot PATH`, `stats` and `quit` as separate lines. HTTP synchronization uses real elapsed time.

```sh
cd interactive
make kindle kindle-probe
CALENDAR_TEST_BINARY='qemu-arm -cpu cortex-a9 build/kindle/calendar' \
  python3 tests/interaction.py
```

The ARM headless suite exercises the compiled runtime, screenshots and cache behavior. See [deployment](deployment.md) for what requires firmware or hardware.

## Bindings and extensions

The generator reads the selected C declarations from LVGL headers and emits C++ entry points and TypeScript signatures into `build/`. Add a supported declaration to the allowlist in `tools/generate.py` and rebuild. The upstream JSON metadata can support a broader generator when the additional C types justify it. Pointer lifetime, arrays, events and native buffers still need explicit ownership rules with either source.

The host passes live LVGL object handles to JavaScript and invalidates them on deletion. `native.on` registers LVGL event handlers. Rebuild screens after an event returns, through the optional `appFrame` function. `appSwipe(dx, dy)` opts into discrete swipes. Leaving it out gives LVGL the full pointer stream for native gestures and scrolling. `appWait()` can provide the milliseconds until the application needs another frame. The host combines that deadline with its own sync and Wi-Fi deadlines. `appSync(json)` receives the response body as a string, or `null` on fetch failure, and returns whether the application accepted it. A cache write failure still counts as accepted. The month grid demonstrates an application-defined TypeScript component that draws into an LVGL canvas.

A linked extension can implement `register_app_extension` using `native/runtime_api.hpp` and provide TypeScript declarations. Select its C++ filename stem with `APP_EXTENSION`. The calendar's canvas buffer and drawing functions are in `native/calendar_extension.cpp`. Applications run in separate processes and can pass their own JavaScript bundle after the backend argument. Treat installed bundles and extensions as trusted code.

## Calendar server

The container uses Bun 1.4.5. Use the same version for local development and install dependencies from the lockfile. The mock provider runs without Google credentials.

```sh
cd image-renderer
bun install --frozen-lockfile
bun test
bun x tsc --noEmit
CALENDAR_PROVIDER=mock CALENDAR_TIME_ZONE=Europe/Stockholm bun run dev
```

Then run the desktop application with `TZ=Europe/Stockholm`, `CALENDAR_API_URL=http://localhost:3000/api/v1/calendar` and optionally an absolute `CALENDAR_CACHE` path whose parent directory exists. The default cache is `kindle-calendar/snapshot.json` under `XDG_CACHE_HOME` or `~/.cache`.

See [Google Calendar configuration](server-api.md#google-calendar-configuration) for running against real calendars.

Build the server container locally from the repository root with `docker build -t kindle-calendar image-renderer`. Run a mock instance with `docker run --rm -p 127.0.0.1:3000:3000 -e CALENDAR_PROVIDER=mock kindle-calendar`. The `mise run publish` task builds and pushes the server image to GitHub Container Registry.

## Interactive QEMU preview

Run `make -C interactive qemu-preview` from the repository root. This requires `qemu-arm` and an SDL2 desktop session. The host window forwards mouse input to the ARM build and displays screenshots from the guest. Close the window or press Esc to end the session.

The Kindle top bar shows the remaining battery charge. It reads capacity during calendar redraws, including navigation and sync completion. Desktop and headless omit the indicator when battery data is unavailable.

On Kindles that expose front-light control, tap **Light**, then use **Dimmer** and **Brighter** to adjust the level. **Done** returns to the current view and page. The control reads the supported range and confirms changes through the Kindle power service.

The calendar's Montserrat font is generated from the TTF and SIL Open Font License material in the pinned LVGL archive. It includes Swedish letters and other Latin glyphs, plus common punctuation. Emoji fonts are outside this subset.

## Hidden Kindle diagnostics

Hold the battery indicator for about two seconds. The Diagnostics screen captures sync timing and errors, snapshot coverage and cache state, E Ink refresh counts and the last refresh reason, and battery, awake uptime, wake and clock readings. **Refresh readings** captures a new set of values. **Done** returns to the calendar without resetting its view or page. The diagnostics screen omits credentials and event titles.

On the Kindle, tap **Connect Wi-Fi** to reconnect to a saved network for SSH. The calendar stays awake for ten minutes, even after **Done**. The countdown appears only in Diagnostics. The calendar restores the prior Wi-Fi settings on expiry, **End Wi-Fi session** or normal exit. If a sync is in progress, restoration waits for it to finish.

Connect and **Refresh readings** check the firmware connection state, the IPv4 address and default route on `wlan0`, a ping to that gateway and a local TCP listener on port 22. The result is a snapshot. Refreshing leaves the original deadline intact. If connectivity still fails after 15 seconds, Diagnostics can toggle Wi-Fi once per session and check for another 15 seconds. It defers recovery during sync and skips the toggle if an IPv4 SSH connection is established. A gateway that ignores ping can trigger this recovery. Automatic sync and telemetry never run this probe.

## Telemetry checks

The server suite covers ingestion, replay, storage and exposition. The host suite also tests PW3 readings, the boot-clock regression, managed Wi-Fi accounting, a delayed connection, independent calendar and telemetry outcomes, and quiet hours.

With telemetry enabled on a local test server, validate the metrics exposition with Prometheus promtool.

```sh
curl -fsS http://localhost:3000/metrics | promtool check metrics
```
