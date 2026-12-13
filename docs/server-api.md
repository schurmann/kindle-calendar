# Calendar snapshot API

`GET /api/v1/calendar` returns JSON with `Cache-Control: private, no-store`. The Hono server uses its existing provider and credentials. `CALENDAR_PROVIDER=mock` selects development data. `CALENDAR_TIME_ZONE` sets the IANA calendar zone and defaults to the server's local zone. Configure access controls for this route when deploying the server. Clients can use a curl netrc file for HTTP Basic credentials.

```json
{
  "version": 1,
  "timeZone": "Europe/Stockholm",
  "today": "2026-12-07",
  "start": "2026-09-08",
  "end": "2027-12-08",
  "generatedAt": "2026-12-07T08:00:00.000Z",
  "occurrences": [
    {"date":"2026-12-07","time":"09:00","title":"Meeting","allDay":false},
    {"date":"2026-12-07","time":"","title":"School holiday","allDay":true}
  ]
}
```

The snapshot covers 90 days before today's civil date through 365 days after it, with an exclusive `end`. Rows are sorted by civil date, with all-day rows first, timed continuations next, and timed starts ordered by instant. Timed starts in a repeated local hour include an optional `utcOffset` such as `+02:00` so clients can distinguish identical clock times. An occurrence that spans multiple dates has one row per covered date. An empty `time` represents an all-day row or a timed continuation. Google expands recurring events and returns each result page. The provider deduplicates on calendar UID plus occurrence start, using an exception's original start when available. Timed event boundaries are projected using the configured zone's rules, including DST. All-day dates keep their civil dates and exclusive end.

The Google provider normalizes timed start, end and original recurrence start to UTC before projection. An explicit offset determines the instant. For a local time with only an IANA zone, a repeated time selects its first occurrence and a skipped time moves forward by the size of the gap. A timed timestamp without either an offset or a zone fails the fetch so the client can retain the previous snapshot.

A provider or projection failure yields an HTTP error. The client periodically fetches a full snapshot through a curl subprocess while LVGL continues handling touch. It validates the response, atomically replaces the previous cache and preserves the active view and date. It keeps the last valid snapshot on transport or validation failure and labels it offline. If writing the cache fails, the fresh data remains available for the current session and the calendar reports that it could not save it for offline use. Use the same zone on the host for date rollover when offline. Cached data covers only the dates in the snapshot. Month uses a dash for dates outside coverage, and Day and Agenda distinguish an unavailable date from a loaded date with no events.

The client fetches at launch, then waits 900 seconds after each attempt by default. Override the interval with `CALENDAR_SYNC_SECONDS`. **Sync now** starts a request ahead of schedule or uses the request already in flight.

Set `CALENDAR_SYNC_QUIET_HOURS=22:00-07:00` to defer automatic requests until 07:00 in the Kindle's configured `TZ`. The start time is included in quiet hours and the end time is excluded. **Sync now** also works during quiet hours. Local display deadlines such as midnight still apply.

Timed rows include an optional `endsAt` UTC timestamp. Continuation rows carry the same end instant. Clients hide ended timed occurrences on the current civil date, retain ongoing and all-day events, and keep historical dates available. Cached snapshots from older servers still render and acquire end times on the next successful sync. Keep the Kindle's configured `TZ` aligned with `CALENDAR_TIME_ZONE` so the offline day rolls over at the same local midnight.

See [battery telemetry](telemetry.md#report-contract) for the opt-in telemetry routes. Apply the same Ingress authentication policy to `POST /api/v1/telemetry` and `GET /api/v1/calendar`. Hono relies on the upstream check for both routes. `GET /metrics` is unauthenticated and should stay on the internal network. Neither route includes calendar data.
