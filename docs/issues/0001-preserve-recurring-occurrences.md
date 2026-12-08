# Preserve recurring Google Calendar occurrences

**Priority** High

The provider deduplicates by `iCalUID` alone. Google shares that UID across every occurrence in a series. A reproduction with two weekly dates and the same UID returned one event, and the deployed server image contains the same logic.

## Acceptance criteria

- Two distinct occurrences in a series both reach the snapshot.
- Copies of the same occurrence across calendars produce one row per covered civil date.
- A moved occurrence retains its identity through its normalized original start, and a cancelled occurrence is absent from the source calendar.
- Tests exercise expansion across provider result pages and cover all-day and timed recurrence.

Use the provider boundary for occurrence identity. Timed identity depends on [normalizing provider timestamps](0002-normalize-provider-timestamps.md).

[Google provider](../../image-renderer/src/providers/google-calendar.provider.ts#L80) · [Google Calendar event resource](https://developers.google.com/workspace/calendar/api/v3/reference/events#resource)
