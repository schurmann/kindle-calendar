# Calendar fix plan

Work through this list in order, one issue at a time. Start each issue by reproducing the symptom or adding a failing regression test at the relevant boundary. Make the smallest change that satisfies the issue, then run its targeted checks and the affected existing suite before moving on. Record checks that require the physical Kindle separately from host and QEMU results.

Aim for one reviewable change per issue. Use the issue's acceptance criteria to determine which checks to run against the interactive Kindle app and the `/api/v1/calendar` snapshot endpoint. Verify changes that require the live server or Kindle during rollout when needed.

Issues 0002, 0001, and 0005 are deployed. The authenticated snapshot route passed its live check. The new Kindle scripts passed a normal stock GUI handoff and relaunch. Orphan recovery after binary replacement is covered by the host regression test. Issues 0009, 0003, and 0004 are deployed. The Kindle relaunched with the updated UI, and the live server passed the repeated-hour projection and authenticated JSON checks. The next implementation issue is 0006.

| Order | Issue | Verification before moving on |
| --- | --- | --- |
| 1 | [0002 · Normalize provider timestamps](0002-normalize-provider-timestamps.md) | Verify offset-bearing and IANA-zone timestamps under different server time zones. Cover both DST transitions, exclusive all-day ends, and a timed event ending exactly at midnight. |
| 2 | [0001 · Preserve recurring occurrences](0001-preserve-recurring-occurrences.md) | Use the normalized original start from 0002. Verify weekly instances, moved and cancelled instances, copies across calendars, and multiple provider result pages in the JSON snapshot. |
| 3 | [0005 · Recover touchscreen ownership after an upgrade](0005-recover-touch-ownership-after-upgrade.md) | Exercise a running binary replaced by an update, an orphaned supervisor, a reused PID, and a shutdown timeout. Verify on the Kindle that the stock GUI regains touch only after the calendar releases it. |
| 4 | [0009 · Distinguish unavailable dates from empty days](0009-distinguish-unavailable-dates-from-empty-days.md) | Capture Month, Day and Agenda before the first sync and at both snapshot boundaries. Include an offline cache and an unsaved snapshot. |
| 5 | [0003 · Reconcile pages after events change](0003-reconcile-pages-after-events-change.md) | Reproduce ten events shrinking to nine from page two. Check expiry, cancellation and a genuinely empty list while preserving the selected date and view. |
| 6 | [0004 · Sort the repeated DST hour by instant](0004-sort-repeated-dst-hour-by-instant.md) | Use the start instant from 0002. Test reversed local-clock ordering and identical local labels during the repeated hour. |
| 7 | [0006 · Preserve touch across redraws](0006-preserve-touch-across-redraws.md) | Inject sync, expiry or midnight between touch-down and release. Verify input delivery and the eventual redraw in headless mode, then check on the Kindle. |
| 8 | [0007 · Persist the cache off the input loop](0007-persist-cache-off-input-loop.md) | Simulate slow and failed writes, including a failed directory flush and overlapping snapshots. Verify touch stays responsive and offline restart reads a valid cache. |
| 9 | [0008 · Recover from transient Kindle device errors](0008-recover-from-transient-kindle-device-errors.md) | Inject transient and persistent framebuffer and input failures. Verify bounded recovery, clean handoff on persistent failure, and suspend/resume on the PW3. |
| 10 | [0013 · Show snapshot freshness](0013-show-calendar-snapshot-freshness.md) | Build on the coverage states from 0009 and the save result from 0007. Check recent and stale caches, unsaved live data, and a failed sync without a timestamp change. |
| 11 | [0010 · Keep Agenda metadata and titles readable](0010-keep-agenda-metadata-and-long-titles-readable.md) | Render a long month name with all-day and continuation rows. Open two events whose titles differ only beyond the visible portion. Verify the layout at Kindle resolution. |
| 12 | [0011 · Preserve the selected day across month navigation](0011-preserve-selected-day-across-month-navigation.md) | Check January 31 through ordinary and leap Februaries in both directions. Verify explicit date selection, Today, and switching to Day. |
| 13 | [0012 · Clarify Agenda pagination controls](0012-clarify-agenda-pagination-controls.md) | Use the page reconciliation from 0003. Verify that buttons and swipes respect the same limits for empty, single-page and multi-page lists. |
