# Project calendar dates on the server

Normalize provider events and project occurrences onto civil dates on the existing server. Embedded QuickJS has no Intl time-zone database, and a single projection keeps recurrence, all-day dates, multi-day overlap, and DST rules consistent across clients.
