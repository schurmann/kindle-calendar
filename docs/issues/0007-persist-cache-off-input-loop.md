# Persist the calendar cache off the input loop

**Priority** Medium

The sync callback writes and flushes the cache on the thread that handles touch and rendering. The cache writer also reports success if opening or flushing the parent directory fails, leaving the durability of the replacement uncertain after a power loss.

## Acceptance criteria

- Slow storage does not block touch or rendering while the cache is being saved.
- The cache writer reports success only after the file and directory update are durable.
- A failed save keeps the downloaded snapshot available for the current session and preserves a valid cache when possible.
- Tests cover slow storage, a failed directory flush, and overlapping saves with older and newer snapshots.

[Cache writer](../../interactive/native/sync.cpp#L112) · [Sync callback](../../interactive/native/runtime.cpp#L186)
