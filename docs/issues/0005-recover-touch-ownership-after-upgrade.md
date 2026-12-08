# Release the touchscreen when recovering an orphan after an upgrade

**Priority** High

Replacing the installed binary while it is running appends ` (deleted)` to its `/proc/PID/exe` path. If the supervisor subsequently dies, the recovery script can skip the old process, restart the stock GUI, and erase its recovery state while the calendar still holds the exclusive touchscreen grab.

## Acceptance criteria

- Recovery identifies the recorded calendar process after atomic replacement and confirms it has exited before restoring the GUI or clearing state.
- A recycled PID or unrelated process cannot be terminated as part of recovery.
- Normal shutdown and orphan recovery use a shared process-identity and ownership check.
- Tests cover an orphan after binary replacement, a reused PID, and a child that fails to exit within the shutdown window.

[Recovery script](../../interactive/kindle/stop.sh#L26) · [Supervisor](../../interactive/kindle/start.sh)
