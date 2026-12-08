# Keep Agenda metadata and long event titles readable

**Priority** Medium

A synthetic LVGL render clipped “September 30 All day” and “September 30 Continues.” It also made two titles with different room names at the end appear identical.

## Acceptance criteria

- Agenda displays full date, time, all-day and continuation labels without clipping them on the Kindle.
- A tap on an event in Day or Agenda reveals the full title and available timing details.
- Tests cover long month names, all-day and continuation labels, and two titles that differ only after the visible list text.

[Calendar rows](../../interactive/app/calendar.ts#L215)
