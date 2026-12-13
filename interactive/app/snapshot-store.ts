type Occurrence = { date: string; time: string; title: string; allDay: boolean; endsAt?: string; utcOffset?: string };
type CalendarSnapshot = {
  version: 1;
  timeZone: string;
  today: string;
  start: string;
  end: string;
  generatedAt: string;
  occurrences: Occurrence[];
};

function isCivilDate(value: unknown): value is string {
  if (typeof value !== "string" || !/^\d{4}-\d{2}-\d{2}$/.test(value)) return false;
  const date = new Date(value + "T00:00:00Z");
  return Number.isFinite(date.getTime()) && date.toISOString().slice(0, 10) === value;
}

function readSnapshot(json: string): CalendarSnapshot | null {
  try {
    const data = JSON.parse(json) as Partial<CalendarSnapshot> | null;
    if (!data || data.version !== 1 || !isCivilDate(data.today) || !isCivilDate(data.start)
      || !isCivilDate(data.end) || data.start >= data.end || typeof data.timeZone !== "string"
      || typeof data.generatedAt !== "string" || !Number.isFinite(Date.parse(data.generatedAt))
      || !Array.isArray(data.occurrences)) return null;
    const { start, end } = data;
    if (!data.occurrences.every((row) =>
        row && isCivilDate(row.date) && row.date >= start && row.date < end
        && typeof row.title === "string" && typeof row.time === "string"
        && typeof row.allDay === "boolean" && (!row.allDay || row.time === "")
        && (row.endsAt === undefined || (typeof row.endsAt === "string" && Number.isFinite(Date.parse(row.endsAt))))
        && (row.utcOffset === undefined || (!row.allDay && row.time !== ""
          && typeof row.utcOffset === "string" && /^[+-]\d{2}:\d{2}(?::\d{2})?$/.test(row.utcOffset)))
        && /^(?:(?:[01]\d|2[0-3]):[0-5]\d)?$/.test(row.time))) return null;
    return {
      version: 1, today: data.today, start: data.start, end: data.end,
      generatedAt: data.generatedAt, timeZone: data.timeZone,
      occurrences: data.occurrences,
    };
  } catch {
    return null;
  }
}

type SnapshotStatus = "waiting" | "offline" | "saved" | "unsaved";

function createSnapshotStore(storage: Pick<typeof native, "readCache" | "saveCache">, enabled: boolean) {
  const cached = enabled ? storage.readCache() : null;
  let snapshot = cached === null ? null : readSnapshot(cached);
  let saved = snapshot !== null;
  let status: SnapshotStatus = enabled && !snapshot ? "waiting" : "offline";

  return {
    get snapshot() { return snapshot; },
    get saved() { return saved; },
    get status() { return status; },
    coverage(date: string): "available" | "outside" | "missing" {
      if (!enabled) return "available";
      if (!snapshot) return "missing";
      return date >= snapshot.start && date < snapshot.end ? "available" : "outside";
    },
    receive(json: string | null): { changed: boolean; accepted: boolean } {
      const previousStatus = status;
      const next = json === null ? null : readSnapshot(json);
      if (next === null || json === null) {
        status = "offline";
        return { changed: status !== previousStatus, accepted: false };
      }
      const changed = !snapshot || snapshot.start !== next.start || snapshot.end !== next.end
        || snapshot.today !== next.today || snapshot.occurrences.length !== next.occurrences.length
        || snapshot.occurrences.some((row, index) => {
          const other = next.occurrences[index];
          return row.date !== other.date || row.time !== other.time
            || row.title !== other.title || row.allDay !== other.allDay
            || row.endsAt !== other.endsAt || row.utcOffset !== other.utcOffset;
        });
      saved = storage.saveCache(json);
      status = saved ? "saved" : "unsaved";
      snapshot = next;
      return { changed: changed || status !== previousStatus, accepted: true };
    },
  };
}
