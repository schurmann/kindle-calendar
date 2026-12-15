# Calendar snapshot API

`GET /api/v1/calendar` and `POST /api/v1/calendar` return the same v1 snapshot JSON with `Cache-Control: private, no-store`. The Hono server defaults to Google Calendar. `CALENDAR_PROVIDER=mock` selects server-side sample data. `CALENDAR_TIME_ZONE` sets the IANA calendar zone and defaults to the server's local zone. Configure access controls for this route when deploying the server. Clients can use a curl netrc file for HTTP Basic credentials.

```json
{
  "version": 1,
  "timeZone": "Europe/Stockholm",
  "today": "2026-12-07",
  "start": "2026-09-08",
  "end": "2027-12-08",
  "generatedAt": "2026-12-07T08:00:00.000Z",
  "occurrences": [
    {"date":"2026-12-07","time":"09:00","title":"Meeting","allDay":false,"endsAt":"2026-12-07T09:00:00.000Z"},
    {"date":"2026-12-07","time":"","title":"School holiday","allDay":true}
  ]
}
```

The snapshot covers 90 days before today's civil date through 365 days after it, with an exclusive `end`. Rows are sorted by civil date, with all-day rows first, timed continuations next, and timed starts ordered by instant. Timed starts in a repeated local hour include an optional `utcOffset` such as `+02:00` so clients can distinguish identical clock times. An occurrence that spans multiple dates has one row per covered date. An empty `time` represents an all-day row or a timed continuation. Google expands recurring events and returns each result page. The provider deduplicates on calendar UID plus occurrence start, using an exception's original start when available. Timed event boundaries are projected using the configured zone's rules, including DST. All-day dates keep their civil dates and exclusive end.

## Google Calendar configuration

Set `CALENDAR_PROVIDER=google` or leave it unset. The legacy setting `USE_MOCK_DATA=true` overrides the provider selection. Grant the service account read access to each calendar in `CALENDAR_IDS`.

| Variable | Value |
| --- | --- |
| `CALENDAR_IDS` | Comma-separated Google Calendar IDs |
| `GOOGLE_SERVICE_ACCOUNT_EMAIL` | Service account email |
| `GOOGLE_PRIVATE_KEY_BASE64` | Base64-encoded service account private key |
| `GOOGLE_PRIVATE_KEY_ID` | ID of the service account private key |
| `GOOGLE_PROJECT_ID` | Project ID required by server configuration |

The provider constructs a JWT client from the service account email, private key, and key ID with the Calendar read-only scope.

The Google provider normalizes timed start, end and original recurrence start to UTC before projection. An explicit offset determines the instant. For a local time with only an IANA zone, a repeated time selects its first occurrence and a skipped time moves forward by the size of the gap. A timed timestamp without either an offset or a zone fails the fetch so the client can retain the previous snapshot.

## Client synchronization and offline behavior

A provider or projection failure yields an HTTP error. The client fetches a full snapshot through a curl subprocess while LVGL continues handling touch. When the request completes, the application validates the response and synchronously writes the cache via a temporary file and atomic rename. The active view and date are preserved, and Day and Agenda clamp the page when the event list shrinks. It keeps the last valid snapshot on transport or validation failure and labels it offline. If writing the cache fails, the fresh data remains available for the current session and the calendar reports that it could not save it for offline use. Cached data covers the dates in the snapshot. Month uses a dash when a date has no loaded data. Day distinguishes an unavailable date from a loaded date with no events. Agenda starts at the selected date and can show later loaded events when the selection precedes the snapshot.

The first automatic fetch is due at launch, subject to quiet hours and Kindle Wi-Fi preparation. Subsequent attempts are due 900 seconds after completion by default. Set `CALENDAR_SYNC_SECONDS` to an interval from 1 to 86400 seconds. **Sync now** starts a request ahead of schedule or uses the request already in flight.

Set `CALENDAR_SYNC_QUIET_HOURS=22:00-07:00` to defer automatic requests until 07:00 in the Kindle's configured `TZ`. The start time is included in quiet hours and the end time is excluded. **Sync now** also works during quiet hours. Local display deadlines such as midnight still apply.

Timed rows include an optional `endsAt` UTC timestamp. Continuation rows carry the same end instant. Clients hide ended timed occurrences on the current civil date, retain ongoing and all-day events, and keep historical dates available. Cached snapshots from older servers still render and acquire end times on the next successful sync. Keep the Kindle's configured `TZ` aligned with `CALENDAR_TIME_ZONE` so the offline day rolls over at the same local midnight.

## One exchange per sync

With `CALENDAR_TELEMETRY=1`, the Kindle sends a [v1 report](telemetry.md#report-contract) as the entire `application/json` body of **POST /api/v1/calendar**. The report limit is 1024 bytes. Use **GET /api/v1/calendar** without a body when reporting is off, the URL is ineligible or a report cannot be prepared. Both methods use the same credentials, six-second connect timeout, 20-second overall curl timeout and 4 MiB snapshot limit. The client never follows redirects, retries or sends a second request to recover from an unsuccessful POST.

HTTP status and response body describe the calendar. The server processes the report before loading the calendar and sets the `X-Calendar-Telemetry` response header on POST, including on a provider failure. A failed calendar fetch can therefore return 500 with `accepted`. A successful calendar fetch can return 200 with `storage-error`. The client validates and caches only the snapshot body. A missing or unknown header leaves the report unconfirmed.

| POST response header value | Report result |
| --- | --- |
| `accepted` | Saved atomically |
| `ignored` | Duplicate or older report, last-seen unchanged |
| `disabled` | No server storage configured |
| `invalid` | Missing or malformed JSON, unknown field or invalid value |
| `regression` | A counter decreased in a newer report in the same run |
| `too-large` | Declared or streamed size over 1024 bytes |
| `unsupported-type` | Media type other than application/json |
| `storage-error` | Could not load or replace telemetry state |

The current attempt completes after the request body is built, so its completed counters arrive in the next report.

Ingress must authenticate **both methods** on the calendar path. Hono relies on this upstream check. Keep unauthenticated `GET /metrics` internal. See the [deployment checks](deployment.md#optional-telemetry).
