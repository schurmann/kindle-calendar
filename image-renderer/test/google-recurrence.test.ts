import { expect, test } from "bun:test";
import type { calendar_v3 } from "googleapis";
import { projectSnapshot } from "../src/calendar-snapshot";
import { GoogleCalendarProvider } from "../src/providers/google-calendar.provider";

test("keeps recurring occurrences across pages and merges copies by original start", async () => {
  const calls: string[] = [];
  const first: calendar_v3.Schema$Event = {
    iCalUID: "timed-series",
    summary: "First weekly meeting",
    start: { dateTime: "2026-12-07T10:00:00+01:00" },
    end: { dateTime: "2026-12-07T11:00:00+01:00" },
    originalStartTime: { dateTime: "2026-12-07T10:00:00+01:00" },
  };
  const moved: calendar_v3.Schema$Event = {
    iCalUID: "timed-series",
    summary: "Moved weekly meeting",
    start: { dateTime: "2026-12-15T10:00:00+01:00" },
    end: { dateTime: "2026-12-15T11:00:00+01:00" },
    originalStartTime: {
      dateTime: "2026-12-14T10:00:00",
      timeZone: "Europe/Stockholm",
    },
  };
  const holiday = (day: string, end: string): calendar_v3.Schema$Event => ({
    iCalUID: "all-day-series",
    summary: "Recurring all-day event",
    start: { date: day },
    end: { date: end },
    originalStartTime: { date: day },
  });
  const provider = new GoogleCalendarProvider(
    { CALENDAR_IDS: "primary,copy" },
    {
      async list({ calendarId, pageToken, singleEvents }) {
        expect(singleEvents).toBe(true);
        calls.push(`${calendarId}:${pageToken ?? "first"}`);
        if (calendarId === "copy") {
          return {
            data: {
              items: [
                {
                  ...moved,
                  summary: "Older copy",
                  start: { dateTime: "2026-12-14T09:00:00Z" },
                  originalStartTime: { dateTime: "2026-12-14T09:00:00Z" },
                },
                holiday("2026-12-08", "2026-12-10"),
              ],
            },
          };
        }
        if (!pageToken) {
          return {
            data: {
              items: [first, holiday("2026-12-08", "2026-12-10")],
              nextPageToken: "second",
            },
          };
        }
        return {
          data: {
            items: [
              moved,
              holiday("2026-12-22", "2026-12-23"),
              {
                ...first,
                summary: "Cancelled meeting",
                status: "cancelled",
                originalStartTime: { dateTime: "2026-12-21T09:00:00Z" },
              },
            ],
          },
        };
      },
    },
  );
  const now = new Date("2026-12-01T12:00:00Z");
  const events = await provider.getEvents(
    now,
    new Date("2026-12-31T12:00:00Z"),
  );
  const snapshot = projectSnapshot(events, now, "Europe/Stockholm");

  expect(calls.sort()).toEqual([
    "copy:first",
    "primary:first",
    "primary:second",
  ]);
  expect(snapshot.occurrences.map(({ date, title }) => [date, title])).toEqual([
    ["2026-12-07", "First weekly meeting"],
    ["2026-12-08", "Recurring all-day event"],
    ["2026-12-09", "Recurring all-day event"],
    ["2026-12-15", "Moved weekly meeting"],
    ["2026-12-22", "Recurring all-day event"],
  ]);
});
