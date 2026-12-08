# Distinguish unavailable dates from empty days

**Priority** High

A date outside the saved snapshot range can show “No events” even though that date was never loaded. A cache-write warning can hide the coverage warning, and Month uses the same blank cell for unavailable and empty dates.

## Acceptance criteria

- Day and Agenda distinguish a loaded empty range, an unavailable range, and a first sync in progress.
- Month visibly marks cells outside snapshot coverage, including leading and trailing dates in the grid.
- Coverage stays clear when the device is offline or a cache write fails.
- Tests cover both snapshot boundaries and a first launch with no cached data.

[Empty state](../../interactive/app/calendar.ts#L207) · [Coverage status](../../interactive/app/calendar.ts#L274)
