# Preserve the preferred day across month navigation

**Priority** Medium

Moving forward from January 31 selects February 28 and then March 28. Moving from January 31 to February and back returns to January 28. Switching to Day after browsing months can therefore land on an unexpected date.

## Acceptance criteria

- Month navigation carries the preferred day and clamps only the visible selection in a shorter month.
- February uses the correct last day in leap and ordinary years.
- Selecting a date explicitly or using Today establishes a new preferred day.
- Tests cover a round trip, consecutive forward and backward navigation, and switching to Day from a clamped date.

[Month arithmetic](../../interactive/app/calendar.ts#L33)
