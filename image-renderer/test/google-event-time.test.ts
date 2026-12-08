import { expect, test } from "bun:test";
import { projectSnapshot } from "../src/calendar-snapshot";
import { normalizeGoogleEvent } from "../src/providers/google-calendar.provider";

test("projects an offset-less New York event onto the Stockholm calendar", () => {
  const event = normalizeGoogleEvent({
    summary: "Late meeting",
    start: { dateTime: "2026-03-28T19:00:00", timeZone: "America/New_York" },
    end: { dateTime: "2026-03-28T20:00:00", timeZone: "America/New_York" },
    originalStartTime: {
      dateTime: "2026-03-28T18:00:00",
      timeZone: "America/New_York",
    },
  });

  expect(event.originalStart).toBe("2026-03-28T22:00:00.000Z");
  const snapshot = projectSnapshot(
    [event],
    new Date("2026-03-29T00:00:00Z"),
    "Europe/Stockholm",
  );
  expect(snapshot.occurrences).toEqual([
    {
      date: "2026-03-29",
      time: "00:00",
      title: "Late meeting",
      allDay: false,
      endsAt: "2026-03-29T00:00:00.000Z",
    },
  ]);
});

test("uses a supplied offset even during an ambiguous repeated hour", () => {
  const event = normalizeGoogleEvent({
    start: {
      dateTime: "2026-10-25T02:10:00+01:00",
      timeZone: "Europe/Stockholm",
    },
    end: {
      dateTime: "2026-10-25T02:10:00+02:00",
      timeZone: "Europe/Stockholm",
    },
  });

  expect(event.start?.dateTime).toBe("2026-10-25T01:10:00.000Z");
  expect(event.end?.dateTime).toBe("2026-10-25T00:10:00.000Z");
});

test("interprets an offset-less repeated hour as its earlier occurrence", () => {
  const event = normalizeGoogleEvent({
    start: { dateTime: "2026-10-25T02:10:00", timeZone: "Europe/Stockholm" },
  });

  expect(event.start?.dateTime).toBe("2026-10-25T00:10:00.000Z");
});

test("shifts an offset-less skipped hour forward across the spring transition", () => {
  const event = normalizeGoogleEvent({
    start: { dateTime: "2026-03-29T02:30:00", timeZone: "Europe/Stockholm" },
  });

  expect(event.start?.dateTime).toBe("2026-03-29T01:30:00.000Z");
});

test("retains exclusive civil ends and excludes a timed event from its midnight end date", () => {
  const allDay = normalizeGoogleEvent({
    summary: "Holiday",
    start: { date: "2026-03-28", timeZone: "America/New_York" },
    end: { date: "2026-03-30", timeZone: "America/New_York" },
    originalStartTime: { date: "2026-03-28" },
  });
  const timed = normalizeGoogleEvent({
    summary: "Late meeting",
    start: { dateTime: "2026-03-29T23:00:00", timeZone: "Europe/Stockholm" },
    end: { dateTime: "2026-03-30T00:00:00", timeZone: "Europe/Stockholm" },
  });
  const snapshot = projectSnapshot(
    [allDay, timed],
    new Date("2026-03-29T12:00:00Z"),
    "Europe/Stockholm",
  );

  expect(allDay.originalStart).toBe("2026-03-28");
  expect(
    snapshot.occurrences.map((row) => [row.date, row.time, row.title]),
  ).toEqual([
    ["2026-03-28", "", "Holiday"],
    ["2026-03-29", "", "Holiday"],
    ["2026-03-29", "23:00", "Late meeting"],
  ]);
});

test("rejects a timed boundary with neither a zone nor an offset", () => {
  expect(() =>
    normalizeGoogleEvent({
      start: { dateTime: "2026-03-29T12:00:00" },
    }),
  ).toThrow("Google Calendar dateTime has no offset or time zone");
});
