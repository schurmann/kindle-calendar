import { Temporal } from "@js-temporal/polyfill";
import { CalendarProviderFactory } from "./providers";
import type { CalendarEvent } from "./types/calendar";

const DAY_MS = 86_400_000;

function addCivilDays(date: string, days: number): string {
  return new Date(Date.parse(date + "T00:00:00Z") + DAY_MS * days)
    .toISOString()
    .slice(0, 10);
}

function civilParts(
  date: Date,
  formatter: Intl.DateTimeFormat,
): { date: string; time: string } {
  const values = Object.fromEntries(
    formatter.formatToParts(date).map((part) => [part.type, part.value]),
  );
  return {
    date: `${values.year}-${values.month}-${values.day}`,
    time: `${values.hour}:${values.minute}`,
  };
}

function isCivilDate(value: string): boolean {
  const parsed = Date.parse(value + "T00:00:00Z");
  return (
    /^\d{4}-\d{2}-\d{2}$/.test(value) &&
    Number.isFinite(parsed) &&
    new Date(parsed).toISOString().slice(0, 10) === value
  );
}

function occurrenceBoundaries(
  event: CalendarEvent,
  formatter: Intl.DateTimeFormat,
) {
  const allDay = event.start?.date;
  if (allDay && isCivilDate(allDay)) {
    const end = event.end?.date;
    return {
      start: allDay,
      last:
        end && isCivilDate(end) && end > allDay
          ? addCivilDays(end, -1)
          : allDay,
      time: "",
      endsAt: null,
      startsAt: null,
    };
  }
  const start = Date.parse(event.start?.dateTime ?? "");
  if (!Number.isFinite(start)) return null;
  const end = Date.parse(event.end?.dateTime ?? "");
  const first = civilParts(new Date(start), formatter);
  const last =
    end > start ? civilParts(new Date(end - 1), formatter).date : first.date;
  return {
    start: first.date,
    last,
    time: first.time,
    endsAt: end > start ? end : start,
    startsAt: start,
  };
}

function repeatedHourOffset(
  instant: number,
  timeZone: string,
): string | undefined {
  const zoned =
    Temporal.Instant.fromEpochMilliseconds(instant).toZonedDateTimeISO(
      timeZone,
    );
  const local = zoned.toPlainDateTime();
  const earlier = local.toZonedDateTime(timeZone, {
    disambiguation: "earlier",
  });
  const later = local.toZonedDateTime(timeZone, { disambiguation: "later" });
  return earlier.equals(later) ? undefined : zoned.offset;
}

export function projectSnapshot(
  events: CalendarEvent[],
  now: Date,
  timeZone: string,
) {
  const formatter = new Intl.DateTimeFormat("en-CA", {
    timeZone,
    year: "numeric",
    month: "2-digit",
    day: "2-digit",
    hour: "2-digit",
    minute: "2-digit",
    hourCycle: "h23",
  });
  const { date: today } = civilParts(now, formatter);
  const start = addCivilDays(today, -90);
  const end = addCivilDays(today, 366);
  const projected = events.flatMap((event) => {
    const boundaries = occurrenceBoundaries(event, formatter);
    if (!boundaries) return [];
    const result = [];
    for (
      let date = boundaries.start < start ? start : boundaries.start;
      date <= boundaries.last && date < end;
      date = addCivilDays(date, 1)
    ) {
      const startsAt = date === boundaries.start ? boundaries.startsAt : null;
      const utcOffset =
        startsAt === null ? undefined : repeatedHourOffset(startsAt, timeZone);
      result.push({
        startsAt,
        row: {
          date,
          time: startsAt === null ? "" : boundaries.time,
          title: event.summary?.trim().slice(0, 200) || "(Untitled event)",
          allDay: boundaries.startsAt === null,
          ...(boundaries.endsAt === null
            ? {}
            : { endsAt: new Date(boundaries.endsAt).toISOString() }),
          ...(utcOffset === undefined ? {} : { utcOffset }),
        },
      });
    }
    return result;
  });
  projected.sort(
    (a, b) =>
      a.row.date.localeCompare(b.row.date) ||
      Number(b.row.allDay) - Number(a.row.allDay) ||
      Number(a.startsAt !== null) - Number(b.startsAt !== null) ||
      (a.startsAt ?? 0) - (b.startsAt ?? 0) ||
      a.row.title.localeCompare(b.row.title),
  );
  return {
    version: 1,
    timeZone: formatter.resolvedOptions().timeZone,
    today,
    start,
    end,
    generatedAt: now.toISOString(),
    occurrences: projected.map(({ row }) => row),
  };
}

export async function loadCalendarSnapshot() {
  const now = new Date();
  const timeZone =
    process.env.CALENDAR_TIME_ZONE ??
    Intl.DateTimeFormat().resolvedOptions().timeZone;
  const provider = CalendarProviderFactory.createFromEnvironment(process.env);
  const window = projectSnapshot([], now, timeZone);
  // Widen the provider interval across every UTC offset. Projection clips the result.
  const events = await provider.getEvents(
    new Date(addCivilDays(window.start, -2) + "T00:00:00Z"),
    new Date(addCivilDays(window.end, 2) + "T00:00:00Z"),
  );
  return projectSnapshot(events, now, timeZone);
}
