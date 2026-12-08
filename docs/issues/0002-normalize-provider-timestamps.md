# Normalize Google Calendar timestamps with explicit time zones

**Priority** High

Google event boundaries can carry a `dateTime` without an offset and a separate IANA `timeZone`. The provider discards that zone. Projection then parses the remaining value in the server’s local zone. A New York event can consequently land on the wrong Stockholm date or disappear at the wrong time.

## Acceptance criteria

- The provider normalizes timed start, end and original recurrence start to absolute instants before deduplication and projection.
- Offsets in provider timestamps are respected. Offset-less timestamps use the supplied zone and produce the same result under different server time zones.
- All-day boundaries remain civil dates with exclusive ends.
- Tests cover different source and display zones, spring-forward and fall-back transitions, and a timed event ending exactly at local midnight.

[Provider mapping](../../image-renderer/src/providers/google-calendar.provider.ts#L49) · [Snapshot projection](../../image-renderer/src/calendar-snapshot.ts#L34) · [Google Calendar time fields](https://developers.google.com/workspace/calendar/api/v3/reference/events#resource)
