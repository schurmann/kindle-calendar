# Show one set of Agenda page controls with clear availability

**Priority** Medium

Agenda shows Previous and Next even when the list is empty or already at a boundary. On a populated multi-page list, those buttons duplicate the Up and Down controls.

## Acceptance criteria

- Agenda offers one pair of page controls.
- Unavailable directions are visibly disabled or omitted. An empty or single-page list offers no active paging controls.
- Swipes observe the same page boundaries as buttons.
- Tests cover empty, single-page, first-page, and last-page states.

[Page controls](../../interactive/app/calendar.ts#L223) · [Footer navigation](../../interactive/app/calendar.ts#L271) · [Reconcile pages after data changes](0003-reconcile-pages-after-events-change.md)
