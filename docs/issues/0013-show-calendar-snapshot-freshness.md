# Show when the displayed calendar was last fetched

**Priority** Medium

“Offline · saved calendar” looks the same after one failed sync and after several days offline. Users cannot tell how old the displayed events are.

## Acceptance criteria

- While showing offline data, the calendar shows when the displayed snapshot was fetched or how old it is.
- Failed sync attempts do not advance the displayed timestamp.
- The UI distinguishes a fresh in-memory snapshot that could not be cached from a saved snapshot.
- Tests cover a recent cache, a stale cache, and a failed sync after a successful refresh.

[Sync status](../../interactive/app/calendar.ts#L282) · [Snapshot store](../../interactive/app/snapshot-store.ts)
