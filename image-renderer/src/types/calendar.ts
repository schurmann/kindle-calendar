// Calendar event types extracted from Google Calendar API
export interface CalendarEvent {
  summary?: string;
  start?: {
    dateTime?: string;
    date?: string;
  };
  end?: {
    dateTime?: string;
    date?: string;
  };
  iCalUID?: string;
  originalStart?: string;
}
