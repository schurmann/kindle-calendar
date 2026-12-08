# Recover from transient Kindle framebuffer and input failures

**Priority** Medium

Several framebuffer refresh, resume, and evdev errors terminate the calendar. The supervisor restores the stock GUI, leaving the calendar absent until it is relaunched.

## Acceptance criteria

- Reversible device errors get a bounded recovery attempt with enough logging to identify the failed operation.
- Recovery resets pending touch and refresh state and resumes accepting input and presenting the current screen.
- Persistent failures exit cleanly, release the touchscreen, and allow the supervisor to restore the stock GUI.
- Fault-injection tests cover refresh, framebuffer reinitialization, and input failures. Verify resume recovery on the PW3.

[Framebuffer refresh](../../interactive/native/kindle.cpp#L240) · [Kindle event loop](../../interactive/native/kindle.cpp#L315)
