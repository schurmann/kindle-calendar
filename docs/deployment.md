# Kindle deployment

The Kindle build uses the KOReader `kindlepw2` 2026.08 cross-toolchain and statically links the native binary, including FBInk 1.25.0. It targets ARMv7 EABI with the soft-float calling convention. FBInk is GPL-3.0-or-later. If distributing a linked binary, resolve the release licensing and corresponding-source obligations first.

## Install and start

1. Build with `make -C interactive kindle`. Confirm that SSH points to the intended rooted Paperwhite 3.
2. Run `interactive/tools/deploy-kindle.sh kindle` to build and install the binary, JavaScript bundle, and KUAL scripts together. The script stages the files over SSH and renames the staging directory to `/mnt/us/extensions/interactive-calendar`. The destination must be free.
3. If a legacy PNG extension is still installed, stop its dashboard process before starting the interactive calendar. Copy `env.sh.example` to `env.sh` inside the new extension and set `CALENDAR_API_URL` and `TZ` to match the server. With no URL, the extension uses sample events. An optional `CALENDAR_NETRC` points to a credential file outside the USB-visible partition with mode 0600. The startup script defaults to `/var/local/kindle-calendar/snapshot.json` for the private cache.
4. Over SSH, run `/mnt/us/extensions/interactive-calendar/calendar --probe` to inspect model, framebuffer and input detection. Start through KUAL or invoke the extension's absolute `start.sh` path from SSH. The KUAL launcher starts the supervisor in a separate session so it can survive termination of the caller’s process group during the GUI handoff. It logs to `/tmp/interactive-calendar.log`.

The supervisor stops `lab126_gui` only if it is running and restores it when the application exits. While the calendar is running, the supervisor inhibits the stock screensaver so Agenda can stay visible. This can prevent normal idle suspend and increase battery use. Shutdown or recovery restores the previous screensaver setting. Run the extension’s absolute `stop.sh` path over SSH to stop the calendar. The app closes its evdev grab on exit. On an interrupted supervisor, `stop.sh` uses each recorded PID and kernel start time to recover ownership, including after the executable was replaced. If a recorded process cannot be identified or stopped, recovery keeps the state for a retry.

Set `CALENDAR_IDLE_SECONDS=120` in the extension's `env.sh` to try automatic suspend after two minutes without touch input. The default is `0` (disabled). Press the power button to wake and interact. RTC wakes handle sync and calendar display deadlines, and a Diagnostics Wi-Fi session keeps the device awake. In this mode a sync can enable Wi-Fi and wait briefly for a saved network to reconnect. The calendar restores the previous Wi-Fi settings when the sync and any Diagnostics session finish. Existing Wi-Fi settings and front-light levels carry into this mode.

Set `CALENDAR_SYNC_QUIET_HOURS=22:00-07:00` in `env.sh` to skip automatic syncs overnight. The calendar uses the configured `TZ`. It can still wake for local display changes, and **Sync now** remains available.

For SSH after suspend, wake the Kindle, hold the battery indicator for two seconds and tap **Connect Wi-Fi**. When **Gateway reachable** and **SSH listening** appear, use `ssh root@<displayed-ip>` from the same LAN. A DHCP reservation makes the address predictable. Check that `ssh -G kindle` uses that address if you use a host alias. Diagnostics checks an existing IPv4 listener on port 22. It cannot start an SSH server or verify inbound traffic from your computer. Use **Refresh readings** to check again and **End Wi-Fi session** when finished.

For a battery comparison, record the starting and ending charge and awake uptime over two unplugged overnight runs with the same front-light setting and sync interval. Use `CALENDAR_IDLE_SECONDS=0` for one run and `120` for the other. With `CALENDAR_REFRESH_LOG=1`, the suspend build also logs early and scheduled wakes and how long each suspend lasted.

## Rollback

Run `/mnt/us/extensions/interactive-calendar/rollback.sh` over SSH. It stops the app, restores the GUI if needed, and disables the interactive KUAL entry by renaming its configuration. Rename `config.xml.disabled` back to `config.xml` to re-enable the interactive entry.

## Migrating from the PNG dashboard

The calendar server in this checkout serves `/api/v1/calendar`. Before upgrading a deployed server, migrate any Kindle extension that fetches `/dashboard.png` to the interactive extension. Point `CALENDAR_API_URL` at the snapshot endpoint and configure a netrc file if the server is behind HTTP Basic authentication. Retire any browser bookmarks or proxy rules specific to the old `/calendar` HTML preview.

## Device verification

Host checks include SDL startup and shutdown with the dummy video driver, deterministic native LVGL screenshots and ARM cross-linking. The QEMU user-mode ARM suite covers interaction, screenshots and cache behavior. A mock service test checks startup, prior GUI state, failed probe and rollback. The framebuffer driver, evdev, suspend and service ownership require a firmware guest or physical Kindle.

On the PW3, inspect the logged 1072 × 1448 geometry, stride, bit depth, offsets and rotation, then verify asymmetric corner markers and touch coordinates. Set `CALENDAR_TOUCH_DEVICE` to override detection and `CALENDAR_TOUCH_ROTATION` to 0, 90, 180 or 270 as needed. A geometry outside the supported portrait mode causes startup to fail.

Use `CALENDAR_REFRESH_LOG=1` to record UTC timestamps, physical rectangles, waveforms, call durations and the policy reason (`startup`, `resume`, `dirty-area`, `partial-limit`, or `dirty`). Compare `dirty_area` with `changed_writes` to see when a few changed pixels span a large rectangle. A pixel can count more than once if LVGL writes it in multiple flushes. Defaults are GL16 partial updates and GC16 flashing full updates. Override with `CALENDAR_PARTIAL_WAVEFORM`, `CALENDAR_FULL_WAVEFORM` or `CALENDAR_FULL_AFTER`. Check first paint, isolated and rapid touches, idle refresh count, ghosting over repeated navigation, GUI restoration, and touch and redraw after suspend. Measure overnight battery use with normal power management active. See [single-request verification](#single-request-verification) for the HTTPS and curl checks on the deployed endpoint.

The [emulator evaluation](upstream-research.md#firmware-emulation) identifies a PW3 firmware smoke-test path. It still needs execution. The physical Muscat probe subsequently passed over SSH. It detected a 1072 × 1448, 8-bit framebuffer with a 1088-byte stride and rotation 3, plus an MT-B touchscreen on `/dev/input/event1` with axes 0–1071 and 0–1447. The probe opened the devices for inspection while the stock GUI was running. Live touch alignment still needs an observed device session.

The sample calendar was installed alongside the PNG extension on the physical PW3. FBInk accepted a full-screen refresh, and SSH shutdown restored `lab126_gui` to `start/running` and removed the supervisor state. Additional full refreshes appeared during the first run. Touch alignment and the cause of those refreshes need an observed device session.

On the physical PW3 running Linux 3.0.35-lab126, `rtcwake -d /dev/rtc1 -m mem -s 12` suspended the device while the interactive calendar was running. The RTC interrupt woke it, SSH resumed, and the same calendar process remained alive. The calendar reinitialized FBInk and issued a full refresh with zero changed pixel writes. In a separate touch-wake trial the device slept until its 25-second RTC alarm, and the touchscreen interrupt was absent from the kernel's wake-source list. In the power-button trial the device resumed about eight seconds into a 25-second cycle, the power-button interrupt counters advanced, and the same calendar process remained active. Battery drain across repeated sleep cycles still needs measurement.

With automatic sleep enabled and Wi-Fi initially on, the physical Kindle fetched at startup, then completed two RTC wakes and two more successful syncs. Neither scheduled wake forced a full refresh. This short trial used a five-second idle timeout and a 22-second sync interval. With Wi-Fi initially off, a second trial used a 26-second sync interval. The Kindle reconnected and fetched at startup and after an RTC wake, then restored both Wi-Fi properties to off. The firmware needed a brief retry to confirm the restored settings.

On the physical PW3, the difference between the boot and monotonic clocks briefly fell from 417398 ms to 413102 ms while awake. Its recovery appeared in the log as `wake early asleep_ms=4296` followed by a full refresh with zero changed writes. Each false wake also reset the active touch. The backend now keeps the largest observed total sleep time. With event mode restored and that fix installed, the device logged no resume refreshes in the first 30 seconds, down from four in a four-second sample.

With the stock GUI active and Wi-Fi already connected, a headless Diagnostics session on the physical PW3 reported the assigned IPv4 address, gateway reachability, a listening SSH port and ten minutes remaining. SSH from the laptop succeeded. Ending the session returned the status to inactive with both firmware switches still on. Recovery from a failed association after suspend still needs a physical test.

## Optional telemetry

See [battery telemetry](telemetry.md) for private server storage, credentials, the read-only PW3 check and a 48–72 hour light-level-5 trial. Deploy the server before enabling telemetry on the Kindle. To switch back to GET, unset `CALENDAR_TELEMETRY` and restart the client.

1. Expose only the exact path `/api/v1/calendar` and authenticate both GET and POST. In the homelab, Caddy proxies the Kindle host to the gateway. The Kindle Helm chart’s `templates/httproute.yaml` matches the calendar path without a method filter. The Istio gateway’s `security.yaml` applies the oauth2-proxy policy to the Kindle host. Keep `/metrics` internal.
2. Use a single writer and a private persistent telemetry volume. Verify through live ingress that missing and incorrect credentials cannot access either calendar method. With valid credentials, check calendar GET and POST and header forwarding. A malformed report should yield `invalid` with a usable snapshot when storage is enabled. Use an isolated test store for synthetic reports to avoid superseding the device’s real sequence.
3. Install the matching Kindle binary and JS together. Keep the existing URL and netrc and enable `CALENDAR_TELEMETRY=1`. Verify that device curl can extract `X-Calendar-Telemetry` using `--write-out` with `%header{x-calendar-telemetry}`. Check Diagnostics after a manual sync and a scheduled RTC wake. Confirm one calendar POST per attempt at ingress, advancing last-seen for fresh reports, previous-attempt counters in the next report, Wi-Fi restoration and normal suspend.

### Single-request verification

With the previous client, some physical wake cycles showed successful calendar GETs without corresponding telemetry POSTs at ingress. A 3.2-second connection delay reproduced the missed upload locally. The cause on the device is unconfirmed.

**Host and ARM QEMU.** Both headless suites passed with a loopback proxy delaying connection setup by 3.2 seconds. Both use host curl.

**Live ingress and physical PW3, 2026-12-14.** One sync received 503 during the single-writer Recreate rollout. Missing and incorrect credentials received 302 on both calendar methods. After rollout, device curl 7.86.0 received 200 and calendar JSON for authenticated GET and for POST with an invalid report. It extracted `invalid` from the POST response header.

The updated Kindle client started at 09:16:57 UTC. Ingress logged one calendar POST returning 200. The server stored sequence 1, the metrics endpoint reflected its receipt time and the Kindle replaced its cache. The existing settings and netrc were preserved.

At 09:26:35 UTC, ingress recorded a second calendar POST returning 200. Sequence 2 reported one completed success, zero failures, 437.5 seconds asleep and one early wake. Ingress recorded one request per sync. A scheduled RTC wake remains unverified for this build.
