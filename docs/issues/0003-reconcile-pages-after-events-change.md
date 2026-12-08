# Reconcile Day and Agenda pagination when events disappear

**Priority** Medium

Open page two with ten events, then sync a snapshot containing nine. The calendar retains page two and shows “No events,” even though nine events remain. An event expiring can trigger the same behavior.

## Acceptance criteria

- When a sync, cancellation, or expiry invalidates the current page, Day and Agenda use the last valid page.
- A page that still exists, the selected date, and the active view remain selected.
- An empty message appears only when the filtered list has zero rows.
- Tests cover ten rows shrinking to nine and a list becoming completely empty.

[Calendar pagination](../../interactive/app/calendar.ts#L207)
