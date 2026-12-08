# Sort timed events chronologically through the repeated DST hour

**Priority** Medium

On Stockholm’s fall-back day, `02:50+02:00` occurs before `02:05+01:00`. The current snapshot sorts by the displayed time and puts `02:05` first.

## Acceptance criteria

- Timed starts within each civil date are ordered by absolute instant.
- All-day and timed continuation rows have deterministic positions.
- Events with the same displayed local time can be distinguished when they fall in different offsets of the repeated hour.
- A regression test reproduces the reversed local-clock ordering and covers two identical clock labels at different instants.

Use the normalized instant from the [provider boundary](0002-normalize-provider-timestamps.md) for ordering.

[Snapshot ordering](../../image-renderer/src/calendar-snapshot.ts#L103)
