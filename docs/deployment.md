# Kindle deployment

The Kindle build uses the KOReader `kindlepw2` 2026.08 cross-toolchain and statically links the native binary, including FBInk 1.25.0. It targets ARMv7 EABI with the soft-float calling convention. FBInk is GPL-3.0-or-later. If distributing a linked binary, resolve the release licensing and corresponding-source obligations first.

## Install and start

1. Build with `make -C interactive kindle`. Confirm that SSH points to the intended rooted Paperwhite 3.
2. Run `interactive/tools/deploy-kindle.sh kindle` to stage the extension in `/mnt/us/extensions/interactive-calendar`. Installation requires that destination to be free.
3. If a legacy PNG extension is still installed, stop its dashboard process before starting the interactive calendar. Copy `env.sh.example` to `env.sh` inside the new extension and set `CALENDAR_API_URL` and `TZ` to match the server. With no URL, the extension uses sample events. An optional `CALENDAR_NETRC` points to a credential file outside the USB-visible partition with mode 0600. The startup script defaults to `/var/local/kindle-calendar/snapshot.json` for the private cache.
4. Over SSH, run `/mnt/us/extensions/interactive-calendar/calendar --probe` to inspect model, framebuffer and input detection. Start through KUAL or invoke the extension's absolute `start.sh` path from SSH. The KUAL launcher starts the supervisor in a separate session so it can survive termination of the caller’s process group during the GUI handoff. It logs to `/tmp/interactive-calendar.log`.

The supervisor stops `lab126_gui` only if it is running and restores it when the application exits. While the calendar is running, the supervisor inhibits the stock screensaver so Agenda can stay visible. This can prevent normal idle suspend and increase battery use. Shutdown or recovery restores the previous screensaver setting. Run the extension’s absolute `stop.sh` path over SSH to stop the calendar. The app closes its evdev grab on exit. On an interrupted supervisor, `stop.sh` uses each recorded PID and kernel start time to recover ownership, including after the executable was replaced. If a recorded process cannot be identified or stopped, recovery keeps the state for a retry.

## Rollback

Run `/mnt/us/extensions/interactive-calendar/rollback.sh` over SSH. It stops the app, restores the GUI if needed, and disables the interactive KUAL entry by renaming its configuration. Rename `config.xml.disabled` back to `config.xml` to re-enable the interactive entry.

## Migrating from the PNG dashboard

The calendar server in this checkout serves `/api/v1/calendar`. Before upgrading a deployed server, migrate any Kindle extension that fetches `/dashboard.png` to the interactive extension. Point `CALENDAR_API_URL` at the snapshot endpoint and configure a netrc file if the server is behind HTTP Basic authentication. Retire any browser bookmarks or proxy rules specific to the old `/calendar` HTML preview.

## Device verification

Host checks include SDL startup and shutdown with the dummy video driver, deterministic native LVGL screenshots and ARM cross-linking. The QEMU user-mode ARM suite covers interaction, screenshots and cache behavior. A mock service test checks startup, prior GUI state, failed probe and rollback. The framebuffer driver, evdev, suspend and service ownership require a firmware guest or physical Kindle.

On the PW3, inspect the logged 1072 × 1448 geometry, stride, bit depth, offsets and rotation, then verify asymmetric corner markers and touch coordinates. Set `CALENDAR_TOUCH_DEVICE` to override detection and `CALENDAR_TOUCH_ROTATION` to 0, 90, 180 or 270 as needed. A geometry outside the supported portrait mode causes startup to fail.

Use `CALENDAR_REFRESH_LOG=1` to record UTC timestamps, physical rectangles, waveforms, call durations and the policy reason (`startup`, `resume`, `dirty-area`, `partial-limit`, or `dirty`). Compare `dirty_area` with `changed_writes` to see when a few changed pixels span a large rectangle. A pixel can count more than once if LVGL writes it in multiple flushes. Defaults are GL16 partial updates and GC16 flashing full updates. Override with `CALENDAR_PARTIAL_WAVEFORM`, `CALENDAR_FULL_WAVEFORM` or `CALENDAR_FULL_AFTER`. Check first paint, isolated and rapid touches, idle refresh count, ghosting over repeated navigation, GUI restoration, and touch and redraw after suspend. Measure overnight battery use with normal power management active. HTTPS certificate trust and curl feature compatibility also need device verification.

The [emulator evaluation](upstream-research.md#firmware-emulation) identifies a PW3 firmware smoke-test path. It still needs execution. The physical Muscat probe subsequently passed over SSH. It detected a 1072 × 1448, 8-bit framebuffer with a 1088-byte stride and rotation 3, plus an MT-B touchscreen on `/dev/input/event1` with axes 0–1071 and 0–1447. The probe opened the devices for inspection while the stock GUI was running. Live touch alignment, physical refresh, and service restoration still need an interactive run.

The sample calendar was installed alongside the PNG extension on the physical PW3. FBInk accepted a full-screen refresh, and SSH shutdown restored `lab126_gui` to `start/running` and removed the supervisor state. Additional full refreshes appeared during the first run. Touch alignment and the cause of those refreshes need an observed device session.
