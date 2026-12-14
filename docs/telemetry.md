# PW3 battery and activity

The Kindle can send a battery and activity report in the request that fetches its calendar. Prometheus scrapes the Bun calendar server. Grafana reads Prometheus. Nothing polls the Kindle, and the calendar server stores a single current snapshot for one Kindle.

## Setup

1. Expose only `/api/v1/calendar` through HTTPS Ingress. Apply the same authentication rule to GET and POST. Hono delegates authentication to that boundary, so direct Service access bypasses the check. Disable proxy caching and request body/header logging. Verify through Ingress that missing or incorrect credentials are rejected for both methods before enabling uploads.
2. Set `CALENDAR_TELEMETRY_FILE=/var/lib/kindle-calendar/telemetry.json` on the [calendar server](development.md#calendar-server). Leaving it empty or unset disables ingestion and metrics. Calendar POST still returns a calendar with `X-Calendar-Telemetry: disabled`. Mount a writable persistent volume at the parent directory and use one replica with a Recreate rollout strategy to avoid concurrent writers. The server creates the file on the first accepted report. Use a filesystem with atomic same-directory rename.
3. **`GET /metrics` is unauthenticated.** Scrape the internal Kubernetes Service directly. Exclude `/metrics` from any public catch-all route. Restrict pod access to trusted callers, including Prometheus and the API ingress controller. Merge [the scrape job](../monitoring/prometheus.yml) into Prometheus, substitute your Service name, namespace and port, then reload and check the target. An empty body is normal before the first report. Set retention in Prometheus.
4. After [checking the server](deployment.md#optional-telemetry), install the binary and JS together. Add `CALENDAR_TELEMETRY=1` to the extension's `env.sh`. Keep the existing calendar URL and credentials. The POST uses the calendar curl settings, including `CALENDAR_NETRC` when configured. For Basic auth keep the netrc file outside USB storage with mode 0600. The client requires an exact HTTP(S) origin plus `/api/v1/calendar`, without userinfo, query or fragment. Use HTTP only for isolated loopback tests.
5. After a successful upload, import [kindle-calendar.json](../monitoring/kindle-calendar.json) through Grafana's dashboard import screen. Choose the Prometheus data source, server instance and activity window in the dashboard. Verify `kindle_last_seen_timestamp_seconds` advances on a new report and that the age rises between reports. Remove `CALENDAR_TELEMETRY` and restart the app to stop reporting.

Kindle environment for the normal power profile

```sh
TZ=Europe/Stockholm
CALENDAR_API_URL=https://calendar.example.net/api/v1/calendar
# Keep this if the calendar API uses Basic auth
# CALENDAR_NETRC=/var/local/kindle-calendar/netrc
CALENDAR_TELEMETRY=1
CALENDAR_IDLE_SECONDS=120
CALENDAR_SYNC_SECONDS=900
CALENDAR_SYNC_QUIET_HOURS=22:00-07:00
```

## Report contract

Send up to 1024 bytes of `application/json` to `POST /api/v1/calendar`.

```json
{"v":1,"run":1797000000000,"seq":12,"awakeMs":174321,"asleepMs":9723000,"scheduled":10,"early":1,"wifiMs":46112,"success":10,"failure":1,"syncMs":10250,"full":2,"partial":15,"percent":16,"mah":238,"volts":3.714,"amps":-0.051,"state":"Discharging","light":6}
```

Only the six final gauge fields are optional. Unsupported or invalid readings disappear from the next snapshot. No labels, identifiers, event data, SSIDs, arbitrary strings or credentials belong in the body. The exporter derives the fixed labels from counter names.

| Fields | Meaning |
| --- | --- |
| `run`, `seq` | Positive safe integers. Device Unix milliseconds at process startup and sequence within that run. |
| `awakeMs`, `asleepMs` | Steady-clock uptime and cumulative detected suspension. The PW3 sleep clock retains the highest boot-minus-monotonic difference, dropping backward jumps and ignoring increments of 150 ms or less. Diagnostics and reporting use the same totals. |
| `scheduled`, `early` | Wakes classified by the existing RTC deadline check. Early includes unscheduled wakes of unknown cause. |
| `wifiMs` | Awake time from capturing the original wireless and Wi-Fi settings until both are confirmed restored. Includes association, retries and overlapping Diagnostics and sync once, even if Wi-Fi was already on. Excludes radio use outside managed sessions. |
| `success`, `failure`, `syncMs` | Completed calendar attempts and cumulative steady time from starting the fetch through polling, validation and cache work. Association is separate. A valid snapshot counts as success even when saving fails. Invalid snapshots and transport failures count as failures. |
| `full`, `partial` | The physical FBInk requests accepted by the driver, shared with Diagnostics. |
| `percent`, `mah`, `volts`, `amps` | Integer 0–100%, integer 0–10000 mAh remaining, 2–5 V, signed −5 to 5 A. Current is an instantaneous awake sample taken around sync start. |
| `state`, `light` | Charging, Discharging, Full or Not charging. Light is the last firmware-confirmed integer level (0–255 on the wire), captured at launch or a light interaction. External changes may take until the next interaction to show up. |

The [Lab126 MAX77696 driver](https://github.com/katadelos/linux-3.0.35-lab126/blob/master/drivers/power/max77696-battery.c#L2584-L2691) exposes `capacity`, `status`, `charge_now` in mAh, `voltage_now` in mV and `current_now` in mA under `/sys/class/power_supply/max77696-battery/`. The native battery reader owns these units. Avoid applying generic Linux micro-unit scaling or guessing from magnitude.

All counters are absolute, nonnegative safe integers in RAM. The exporter converts durations to seconds. **Completed sync counters arrive in the next report.** For example, the first report carries zero attempts. The second includes the first attempt’s result and elapsed time. Later refreshes and the tail of the current Wi-Fi session also appear in a later report. Missed totals carry forward until process exit. A restart loses the unreported tail and resets device counters. There is no telemetry flash journal on the Kindle.

One curl process fetches the calendar. The Kindle samples telemetry in the sync child and provides the report on stdin. Missing gauges are optional. If report preparation fails, the child uses GET. A POST shares the calendar connection and timeout, even when managed Wi-Fi cannot confirm association. There is no separate upload, retry, Wi-Fi session or wait before suspend.

Diagnostics shows the [telemetry outcome](server-api.md#one-exchange-per-sync) separately from calendar errors. An absent or unknown header appears as **Unconfirmed**. Check **Skipped** for a noncanonical URL or local report preparation failure. Only known outcomes reach Diagnostics. Keep bodies, credentials and raw header values out of logs.

The server orders reports by `(run, seq)`. Older or duplicate reports leave the original receipt time and values intact. A newer sequence within a run must preserve or increase every counter. Keep clocks synchronized. Startup more than five minutes ahead of receipt is rejected, and a restart with an older clock will be ignored until a later run supersedes it. The server publishes the new snapshot only after atomically replacing its private file. Corrupt storage fails closed for telemetry. Restore a known good file and restart the server to recover. Prometheus owns all history.

## Reading the dashboard

- Age uses the original server receipt timestamp. A gap from roughly 21:45 until 07:00 is normal. After 45 minutes the dashboard hides stale readings and activity estimates. At ten hours the age turns red. Manual sync still works overnight. Local display deadlines can still cause wakes.
- The daily rate compares fresh endpoints 24 hours apart, dividing the percentage-point loss by elapsed server receipt time in days. Life left divides remaining percent by that rate. Both need at least 24 distinct receipt changes, at least 23 hours elapsed, a drop of two points or more and uninterrupted observed discharge. Charging, full or unknown status, increasing or missing percentage, a new run or a gap over ten hours breaks that interval. The server keeps its start alongside the latest snapshot. Repeated scrapes do not supply new observations. Charging entirely between reports can escape detection.
- Rolling activity uses Prometheus `increase` per counter, with at least two report changes. Decreases are treated as resets. Counts may be fractional due to extrapolation. Sleep percentage uses observed asleep plus awake time. Latency uses completed requests. Neither ratio appears for a zero denominator. Overnight totals arrive in a batch, so use a full day for comparisons. For exact intervals compare absolute endpoints within a single run and check `kindle_process_start_timestamp_seconds`.

## Physical check and 72-hour experiment

A read-only PW3 check during implementation returned 16%, 238 mAh remaining, 1408 mAh full, 3714 mV, −51 mA, Discharging, front light **6**, and curl 7.86.0. This was an awake SSH session with the existing software. See [single-request verification](deployment.md#single-request-verification) for the later deployment. The battery comparison still needs a measured trial. A full 1408 mAh over seven days would average about 8.4 mA or 14.3 percentage points per day. The single awake sample cannot establish that average or explain the week.

After deployment, first check a long press, an early power-button wake, a scheduled wake, manual sync during quiet hours and overlapping Diagnostics Wi-Fi. End Diagnostics, verify both original settings return, and confirm the next upload includes the completed session. Check for spurious full refreshes. Exclude this exercise from the comparison.

Charge first, unplug, set **Light** to **5** and verify it on the next report. Keep telemetry on, use the same view, network, location and 900-second interval, avoid SSH and Diagnostics during each window, and log any interaction, charge or outage. Start each 24-hour window at the same local time, for example 08:00. Record the last report before changing settings and the first after restart. Compare like durations using actual receipt timestamps.

| Day | Sleep and Wi-Fi | Quiet hours | Question |
| --- | --- | --- | --- |
| 1 | Idle 0, firmware Wi-Fi left on | Unset | What is the awake baseline? |
| 2 | Idle 120, Wi-Fi initially off, managed during sync | Unset | How much does the combined sleep and radio policy save? |
| 3 | Same as day 2 | 22:00–07:00 | What does skipping overnight sync add? |

For a 48-hour trial use days 2 and 3. Restore the normal profile afterwards. Compare mAh lost per elapsed hour, percentage points lost per day, awake fraction, scheduled and early wakes, managed Wi-Fi seconds, sync failures and latency, and full versus partial refreshes. Use same-run endpoint differences if the 24-hour projection is hidden after restarts. Day 1 has unmanaged Wi-Fi, so zero managed seconds there says nothing about radio draw. To isolate Wi-Fi, repeat day 2 with Wi-Fi initially on and all other settings unchanged. Repeat across comparable battery ranges before attributing a difference to one change.
