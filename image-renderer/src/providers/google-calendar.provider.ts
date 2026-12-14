import { Temporal } from "@js-temporal/polyfill";
import { google, type calendar_v3 } from "googleapis";
import { compareAsc } from "date-fns";
import { logger } from "../logger";
import type { CalendarProvider } from "./calendar-provider.interface";
import type { CalendarEvent } from "../types/calendar";
import { CALENDAR_CONFIG } from "../config/constants";
import {
  getGoogleAuthCredentials,
  getCalendarIds,
} from "../config/environment";

function normalizeBoundary(
  boundary: calendar_v3.Schema$EventDateTime | undefined,
): CalendarEvent["start"] {
  if (boundary?.date) return { date: boundary.date };
  if (!boundary?.dateTime) return undefined;

  const { dateTime, timeZone } = boundary;
  if (/(?:Z|[+-]\d{2}:\d{2})$/i.test(dateTime)) {
    return {
      dateTime: Temporal.Instant.from(dateTime).toString({
        smallestUnit: "millisecond",
      }),
    };
  }
  if (!timeZone)
    throw new RangeError("Google Calendar dateTime has no offset or time zone");
  const instant = Temporal.PlainDateTime.from(dateTime)
    .toZonedDateTime(timeZone, { disambiguation: "compatible" })
    .toInstant();
  return { dateTime: instant.toString({ smallestUnit: "millisecond" }) };
}

export function normalizeGoogleEvent(
  item: calendar_v3.Schema$Event,
): CalendarEvent {
  const original = normalizeBoundary(item.originalStartTime);
  return {
    summary: item.summary ?? undefined,
    iCalUID: item.iCalUID ?? undefined,
    originalStart: original?.dateTime ?? original?.date,
    start: normalizeBoundary(item.start),
    end: normalizeBoundary(item.end),
  };
}

type GoogleEvents = {
  list(query: calendar_v3.Params$Resource$Events$List): Promise<{
    data: calendar_v3.Schema$Events;
  }>;
};

export class GoogleCalendarProvider implements CalendarProvider {
  public readonly name = "google";

  private readonly events: GoogleEvents;
  private readonly calendarIds: string[];

  constructor(
    env: NodeJS.ProcessEnv | Record<string, string | undefined>,
    events?: GoogleEvents,
  ) {
    this.calendarIds = getCalendarIds(env);
    if (events) {
      this.events = events;
    } else {
      const credentials = getGoogleAuthCredentials(env);
      const auth = new google.auth.JWT({
        email: credentials.client_email,
        key: credentials.private_key,
        keyId: credentials.private_key_id,
        scopes: CALENDAR_CONFIG.SCOPES,
      });
      this.events = google.calendar({ version: "v3", auth }).events;
    }
  }

  async getEvents(startDate: Date, endDate: Date): Promise<CalendarEvent[]> {
    logger.info("Fetching Google Calendar events", {
      calendarCount: this.calendarIds.length,
    });

    const calendarResponses = await Promise.all(
      this.calendarIds.map(async (calendarId) => {
        const occurrences: CalendarEvent[] = [];
        let pageToken: string | undefined;
        do {
          const response = await this.events.list({
            calendarId,
            timeMin: startDate.toISOString(),
            timeMax: endDate.toISOString(),
            maxResults: 500,
            singleEvents: true,
            orderBy: "startTime",
            pageToken,
          });
          for (const item of response.data.items ?? []) {
            if (item.status === "cancelled") continue;
            occurrences.push(normalizeGoogleEvent(item));
          }
          pageToken = response.data.nextPageToken ?? undefined;
        } while (pageToken);
        return occurrences;
      }),
    );
    const allEvents = calendarResponses.flat();

    // A series UID is shared by every occurrence of a recurring event.
    const uniqueEvents = this.deduplicateEvents(allEvents);

    // Sort by start time
    return this.sortEventsByStartTime(uniqueEvents);
  }

  private deduplicateEvents(events: CalendarEvent[]): CalendarEvent[] {
    const seenOccurrences = new Set<string>();

    return events.filter((event) => {
      const occurrenceStart =
        event.originalStart ?? event.start?.dateTime ?? event.start?.date;
      if (!event.iCalUID || !occurrenceStart) return true;

      const key = JSON.stringify([event.iCalUID, occurrenceStart]);
      if (seenOccurrences.has(key)) return false;

      seenOccurrences.add(key);
      return true;
    });
  }

  private sortEventsByStartTime(events: CalendarEvent[]): CalendarEvent[] {
    return events.sort((a, b) => {
      const aTime = new Date(a.start?.dateTime || a.start?.date || 0);
      const bTime = new Date(b.start?.dateTime || b.start?.date || 0);
      return compareAsc(aTime, bTime);
    });
  }
}
