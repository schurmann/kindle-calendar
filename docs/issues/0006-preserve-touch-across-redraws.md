# Preserve in-progress touch across sync and clock redraws

**Priority** Medium

Sync and clock updates can rebuild the LVGL widget tree between press and release. A native headless reproduction deleted the pressed widget and lost the click.

## Acceptance criteria

- A sync, expiry, or midnight transition between touch-down and release allows an existing tap or swipe to finish.
- Deferred updates are applied after release or cancellation.
- A headless regression test injects an update between the two touch reports and verifies both the input outcome and the updated screen.

[Calendar redraw](../../interactive/app/calendar.ts#L244) · [Host input and rendering](../../interactive/native/host.cpp#L123)
