import { expect, test } from "bun:test";
import { projectSnapshot } from "../src/calendar-snapshot";

test("projects exclusive all-day ends, DST offsets and timed continuation dates", () => {
  const snapshot = projectSnapshot(
    [
      {
        summary: "All day",
        start: { date: "2026-03-28" },
        end: { date: "2026-03-30" },
      },
      {
        summary: "Overnight",
        start: { dateTime: "2026-03-28T22:30:00Z" },
        end: { dateTime: "2026-03-29T05:30:00Z" },
      },
      {
        summary: "Midnight end",
        start: { dateTime: "2026-03-29T21:00:00Z" },
        end: { dateTime: "2026-03-29T22:00:00Z" },
      },
      { summary: "Before change", start: { dateTime: "2026-03-29T00:30:00Z" } },
      { summary: "After change", start: { dateTime: "2026-03-29T01:30:00Z" } },
    ],
    new Date("2026-03-28T23:30:00Z"),
    "Europe/Stockholm",
  );

  expect(snapshot.today).toBe("2026-03-29");
  expect(
    snapshot.occurrences.map(({ date, time, title, allDay }) => [
      date,
      time,
      title,
      allDay,
    ]),
  ).toEqual([
    ["2026-03-28", "", "All day", true],
    ["2026-03-28", "23:30", "Overnight", false],
    ["2026-03-29", "", "All day", true],
    ["2026-03-29", "", "Overnight", false],
    ["2026-03-29", "01:30", "Before change", false],
    ["2026-03-29", "03:30", "After change", false],
    ["2026-03-29", "23:00", "Midnight end", false],
  ]);
});

test("orders the repeated Stockholm hour by instant and labels both offsets", () => {
  const snapshot = projectSnapshot(
    [
      { summary: "Later 02:05", start: { dateTime: "2026-10-25T01:05:00Z" } },
      { summary: "Earlier 02:50", start: { dateTime: "2026-10-25T00:50:00Z" } },
      { summary: "Earlier 02:05", start: { dateTime: "2026-10-25T00:05:00Z" } },
      {
        summary: "After transition",
        start: { dateTime: "2026-10-25T02:05:00Z" },
      },
      { summary: "All day", start: { date: "2026-10-25" } },
      {
        summary: "Continues",
        start: { dateTime: "2026-10-24T20:00:00Z" },
        end: { dateTime: "2026-10-25T02:00:00Z" },
      },
    ],
    new Date("2026-10-25T00:00:00Z"),
    "Europe/Stockholm",
  );
  expect(
    snapshot.occurrences
      .filter((row) => row.date === "2026-10-25")
      .map((row) => [row.title, row.time, row.utcOffset]),
  ).toEqual([
    ["All day", "", undefined],
    ["Continues", "", undefined],
    ["Earlier 02:05", "02:05", "+02:00"],
    ["Earlier 02:50", "02:50", "+02:00"],
    ["Later 02:05", "02:05", "+01:00"],
    ["After transition", "03:05", undefined],
  ]);
});
