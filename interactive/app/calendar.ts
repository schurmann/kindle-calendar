/// <reference path="snapshot-store.ts" />
/// <reference path="debug-view.ts" />
type View = "Month" | "Day" | "Agenda";

const black = 0x171717;
const white = 0xffffff;
const muted = 0x4a4a4a;
const rule = 0xb8b8b8;
const paper = 0xf3f3f3;
const monthNames = ["January", "February", "March", "April", "May", "June", "July",
  "August", "September", "October", "November", "December"];
const weekdayNames = ["Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday"];
const layoutWidth = 992;
const itemsPerPage = 9;
const snapshots = createSnapshotStore(native, native.remoteEnabled());
let visibleAt = Date.now();
let refreshAt = 0;
let today = native.wallTime();
let selected = today;
let view: View = "Agenda";
let page = 0;
let redraw = true;
let syncPending = false;
let batteryAvailable = false;
let debugReadings: DiagnosticsSection[] | null = null;
let lastSyncSuccess = 0;
let invalidSnapshot = false;
let light = native.frontLight();
let lightOpen = false;
let lightError = "";

function civilDate(value: string): Date { return new Date(value + "T00:00:00Z"); }
function iso(date: Date): string { return date.toISOString().slice(0, 10); }
function plusDays(date: string, days: number): string {
  const result = civilDate(date);
  result.setUTCDate(result.getUTCDate() + days);
  return iso(result);
}
function monthStart(date: string): string { return date.slice(0, 7) + "-01"; }
function plusMonths(date: string, months: number): string {
  const start = civilDate(monthStart(date));
  start.setUTCMonth(start.getUTCMonth() + months);
  const limit = civilDate(iso(start));
  limit.setUTCMonth(limit.getUTCMonth() + 1, 0);
  start.setUTCDate(Math.min(civilDate(date).getUTCDate(), limit.getUTCDate()));
  return iso(start);
}
function dateTitle(value: string): string {
  const date = civilDate(value);
  return monthNames[date.getUTCMonth()] + " " + date.getUTCDate();
}
function shortDateTitle(value: string): string {
  const date = civilDate(value);
  return weekdayNames[date.getUTCDay()].slice(0, 3) + " " + date.getUTCDate()
    + " " + monthNames[date.getUTCMonth()].slice(0, 3);
}
function isoWeek(monday: string): number {
  const thursday = civilDate(plusDays(monday, 3));
  const yearStart = Date.UTC(thursday.getUTCFullYear(), 0, 1);
  return Math.floor((thursday.getTime() - yearStart) / (7 * 86400000)) + 1;
}
function mockRows(): Occurrence[] {
  return [
    { date: today, time: "09:00", title: "Coffee with Bilbo", allDay: false },
    { date: today, time: "12:30", title: "Lunch at the Green Dragon", allDay: false },
    { date: plusDays(today, 1), time: "", title: "Shire market", allDay: true },
    { date: plusDays(today, 3), time: "16:00", title: "Plan the walking route", allDay: false },
    ...Array.from({ length: 10 }, (_, index) => ({
      date: plusDays(today, 5 + index), time: "10:00", title: "Morning walk", allDay: false,
    })),
  ];
}

function rows(): Occurrence[] {
  const events = snapshots.snapshot?.occurrences;
  if (!events) return native.remoteEnabled() ? [] : mockRows();
  return events.filter(event => event.date !== today || event.allDay
    || !event.endsAt || Date.parse(event.endsAt) > visibleAt);
}

function updateCalendarClock(now: number, date: string): void {
  if (today !== date) {
    if (selected === today) selected = date;
    today = date;
    redraw = true;
  }
  visibleAt = now;
  const midnight = new Date(now);
  midnight.setHours(24, 0, 0, 0);
  refreshAt = midnight.getTime();
  for (const event of snapshots.snapshot?.occurrences ?? []) {
    if (event.date !== today || event.allDay || !event.endsAt) continue;
    const end = Date.parse(event.endsAt);
    if (end > now && end < refreshAt) refreshAt = end;
  }
}

function appWait(): number {
  const delay = Math.max(0, refreshAt - Date.now());
  return debugReadings && debugWifi?.minutes ? Math.min(delay, 60000) : delay;
}

function appSync(json: string | null): boolean {
  if (batteryAvailable || syncPending) redraw = true;
  syncPending = false;
  const now = Date.now();
  const { changed, accepted } = snapshots.receive(json);
  invalidSnapshot = json !== null && !accepted;
  if (accepted) lastSyncSuccess = now;
  if (now >= refreshAt || changed) redraw = true;
  updateCalendarClock(now, native.wallTime());
  return accepted;
}

function box(parent: LvObject, x: number, y: number, w: number, h: number, background: number): LvObject {
  const object = lv.lv_obj_create(parent);
  lv.lv_obj_remove_style_all(object);
  lv.lv_obj_remove_flag(object, native.SCROLLABLE);
  lv.lv_obj_remove_flag(object, native.CLICKABLE);
  lv.lv_obj_set_pos(object, x, y);
  lv.lv_obj_set_size(object, w, h);
  lv.lv_obj_set_style_bg_color(object, background, 0);
  lv.lv_obj_set_style_bg_opa(object, 255, 0);
  return object;
}

function label(parent: LvObject, text: string, x: number, y: number, w: number,
  color = black, style: "body" | "bold" | "title" = "body"): LvObject {
  const object = lv.lv_label_create(parent);
  lv.lv_obj_set_pos(object, x, y);
  lv.lv_obj_set_size(object, w, style === "title" ? 58 : 40);
  lv.lv_obj_set_style_text_color(object, color, 0);
  lv.lv_label_set_long_mode(object, native.DOT);
  lv.lv_label_set_text(object, text);
  if (style === "title") native.titleFont(object);
  else if (style === "bold") native.boldFont24(object);
  else native.font24(object);
  return object;
}

function button(parent: LvObject, caption: string, x: number, y: number,
  w: number, h: number, action: (() => void) | null, active = false, secondary?: string): void {
  const control = box(parent, x, y, w, h, active ? black : white);
  lv.lv_obj_set_style_border_width(control, 2, 0);
  lv.lv_obj_set_style_border_color(control, action ? black : rule, 0);
  const color = active ? white : action ? black : rule;
  const text = label(control, caption, 0, Math.floor((h - (secondary ? 56 : 28)) / 2), w - 4, color, active ? "bold" : "body");
  lv.lv_obj_set_style_text_align(text, 2, 0);
  if (secondary) {
    const subtext = label(control, secondary, 0, Math.floor(h / 2), w - 4, black, "bold");
    lv.lv_obj_set_style_text_align(subtext, 2, 0);
  }
  if (action) {
    lv.lv_obj_add_flag(control, native.CLICKABLE);
    native.on(control, native.CLICKED, action);
  }
}

function setView(next: View): void {
  if (next !== view) page = 0;
  view = next;
  redraw = true;
}

function requestCalendarSync(): void {
  if (!syncPending && native.syncNow()) {
    syncPending = true;
    redraw = true;
  }
}
function goToday(): void {
  const now = Date.now();
  updateCalendarClock(now, native.wallTime());
  selected = today;
  page = 0;
  redraw = true;
}
function listRows(): Occurrence[] {
  return rows().filter(row => view === "Day" ? row.date === selected : row.date >= selected);
}
function changePage(delta: number): void {
  if (view === "Month") selected = plusMonths(selected, delta);
  if (view === "Day") selected = plusDays(selected, delta);
  if (view === "Agenda") {
    scroll(delta);
    return;
  }
  page = 0;
  redraw = true;
}
function lastEventPage(eventCount: number): number {
  return Math.max(0, Math.ceil(eventCount / itemsPerPage) - 1);
}

function scroll(delta: number): void {
  if (view === "Month") return;
  const next = Math.max(0, Math.min(lastEventPage(listRows().length), page + delta));
  if (next !== page) { page = next; redraw = true; }
}
function appSwipe(x: number, y: number): void {
  if (debugReadings || lightOpen) return;
  if (Math.abs(x) > Math.abs(y)) changePage(x < 0 ? 1 : -1);
  else scroll(y < 0 ? 1 : -1);
}

function missingCalendarMessage(): string {
  if (snapshots.status === "waiting") return "Waiting for first sync";
  return syncPending ? "Syncing calendar..." : "Calendar data unavailable";
}

// TypeScript owns the geometry of the custom month grid.
function monthGrid(parent: LvObject): void {
  const cellW = 141;
  const cellH = 151;
  const gridY = 322;
  const canvas = native.canvas(parent, cellW * 7 + 1, cellH * 6 + 1);
  native.fillCanvas(canvas, white);
  lv.lv_obj_set_pos(canvas, 0, gridY);
  for (let col = 0; col <= 7; col++)
    native.line(canvas, col * cellW, 0, col * cellW, 6 * cellH, 2, rule);
  for (let row = 0; row <= 6; row++)
    native.line(canvas, 0, row * cellH, 7 * cellW, row * cellH, 2, rule);
  ["Mon", "Tue", "Wed", "Thu", "Fri", "Sat", "Sun"].forEach((day, col) => {
    lv.lv_obj_set_style_text_align(label(parent, day, col * cellW, gridY - 43, cellW, muted), 2, 0);
  });
  const start = monthStart(selected);
  const offset = (civilDate(start).getUTCDay() + 6) % 7;
  const counts = new Map<string, number>();
  for (const event of rows()) counts.set(event.date, (counts.get(event.date) ?? 0) + 1);
  let hasUnavailableDates = false;
  for (let index = 0; index < 42; index++) {
    const date = plusDays(start, index - offset);
    const x = (index % 7) * cellW + 2;
    const y = gridY + Math.floor(index / 7) * cellH + 2;
    const inMonth = monthStart(date) === start;
    const available = snapshots.coverage(date) === "available";
    if (!available) hasUnavailableDates = true;
    const cell = box(parent, x, y, cellW - 3, cellH - 3, date === today ? paper : white);
    lv.lv_obj_add_flag(cell, native.CLICKABLE);
    if (date === selected) lv.lv_obj_set_style_border_width(cell, 3, 0);
    label(cell, String(civilDate(date).getUTCDate()), 14, 14, 100, inMonth && available ? black : muted);
    const count = counts.get(date);
    if (!available) label(cell, "—", 14, 92, 113, muted);
    else if (count) label(cell, count === 1 ? "1 event" : count + " events", 14, 92, 113, muted);
    native.on(cell, native.CLICKED, () => { selected = date; setView("Day"); });
  }
  if (hasUnavailableDates) {
    const legend = snapshots.snapshot ? "—  Outside loaded dates" : "—  " + missingCalendarMessage();
    label(parent, legend, 0, 1241, layoutWidth, muted);
  }
}

function eventList(parent: LvObject): void {
  const events = listRows();
  const last = lastEventPage(events.length);
  page = Math.min(page, last);
  if (!events.length) {
    const coverage = snapshots.coverage(selected);
    let status = "No events";
    if (coverage === "missing") status = missingCalendarMessage();
    else if (coverage === "outside") status = view === "Day" ? "Date not loaded" : "Dates not loaded";
    label(parent, status, 12, 340, layoutWidth, muted, "title");
    return;
  }
  const first = page * itemsPerPage;
  const visible = events.slice(first, first + itemsPerPage);
  let previousWeekStart: string | undefined;
  visible.forEach((event, index) => {
    const y = 302 + index * 101;
    box(parent, 0, y, layoutWidth, 2, rule);
    const time = event.utcOffset ? event.time + " " + event.utcOffset : event.time;
    const detail = time || (event.allDay ? "All day" : "Continues");
    if (view === "Agenda") {
      const weekday = civilDate(event.date).getUTCDay() || 7;
      const weekStart = plusDays(event.date, 1 - weekday);
      if (weekStart !== previousWeekStart) {
        const badge = box(parent, layoutWidth - 134, y - 15, 134, 31, black);
        const weekLabel = label(badge, "Week " + isoWeek(weekStart), 0, -3, 134, white, "bold");
        lv.lv_obj_set_style_text_align(weekLabel, 2, 0);
      }
      previousWeekStart = weekStart;
      const isToday = event.date === today;
      const dateLabel = isToday ? "Today, " + shortDateTitle(today) : dateTitle(event.date);
      label(parent, dateLabel, 12, y + 21, 250, isToday ? black : muted);
      label(parent, detail, 12, y + 50, 250, muted);
    } else {
      label(parent, detail, 12, y + 34, 250, muted);
    }
    label(parent, event.title, 278, y + 34, layoutWidth - 288, black, view === "Agenda" ? "body" : "bold");
  });
  if (last > 0) {
    label(parent, "Page " + (page + 1) + " of " + (last + 1), 424, 1235, 250, muted);
    if (page > 0) button(parent, "Up", 0, 1216, 160, 62, () => scroll(-1));
    if (page < last) button(parent, "Down", 832, 1216, 160, 62, () => scroll(1));
  }
}

function batteryIndicator(parent: LvObject, x: number): void {
  const battery = native.battery();
  batteryAvailable = battery !== null;
  if (!battery) return;
  const control = box(parent, x, 42, light ? 155 : 186, 72, white);
  lv.lv_obj_add_flag(control, native.CLICKABLE);
  native.on(control, native.LONG_PRESSED, captureDebugReadings);
  const outline = box(control, 13, 24, 49, 24, white);
  lv.lv_obj_set_style_border_width(outline, 2, 0);
  lv.lv_obj_set_style_border_color(outline, black, 0);
  box(control, 62, 30, 4, 12, black);
  const fill = Math.round(41 * battery.percent / 100);
  if (fill > 0) box(control, 17, 28, fill, 16, black);
  label(control, battery.percent + "%", 80, 23, 106);
}

function openLight(): void {
  const current = native.frontLight();
  lightError = current ? "" : "Couldn't read the front light";
  if (current) light = current;
  lightOpen = true;
  redraw = true;
}

function adjustLight(delta: number): void {
  if (!light) return;
  const requested = light.level + delta;
  const confirmed = native.setFrontLight(requested);
  lightError = confirmed === requested ? "" : "Couldn't set the requested level";
  if (confirmed !== null) light.level = confirmed;
  redraw = true;
}

function lightPanel(screen: LvObject): void {
  if (!light || !lightOpen) return;
  const overlay = box(screen, 0, 0, 1072, 1448, black);
  lv.lv_obj_set_style_bg_opa(overlay, 68, 0);
  lv.lv_obj_add_flag(overlay, native.CLICKABLE);
  const panel = box(overlay, 176, 466, 720, 440, white);
  lv.lv_obj_set_style_border_width(panel, 2, 0);
  label(panel, "Front light", 36, 34, 640, black, "title");
  const readable = lightError !== "Couldn't read the front light";
  button(panel, "Dimmer", 36, 133, 152, 100, readable && light.level > 0 ? () => adjustLight(-1) : null);
  const level = readable ? (light.level === 0 ? "Minimum" : String(light.level)) + " / " + light.maximum : "Unavailable";
  lv.lv_obj_set_style_text_align(label(panel, level, 202, 152, 312, black, "title"), 2, 0);
  button(panel, "Brighter", 528, 133, 152, 100, readable && light.level < light.maximum ? () => adjustLight(1) : null);
  if (lightError) label(panel, lightError, 36, 258, 640, muted);
  button(panel, "Done", 528, 326, 152, 74, () => {
    lightOpen = false;
    redraw = true;
  });
}

function appFrame(): void {
  if (debugReadings) updateDebugWifi();
  const now = Date.now();
  if (now >= refreshAt) {
    updateCalendarClock(now, native.wallTime());
    redraw = true;
  }
  if (!redraw) return;
  redraw = false;
  const screen = lv.lv_screen_active();
  lv.lv_obj_clean(screen);
  lv.lv_obj_remove_style_all(screen);
  lv.lv_obj_remove_flag(screen, native.SCROLLABLE);
  lv.lv_obj_set_style_bg_color(screen, white, 0);
  lv.lv_obj_set_style_bg_opa(screen, 255, 0);
  const body = box(screen, 40, 0, layoutWidth, 1448, white);
  if (debugReadings) {
    showDebugView(body, debugReadings);
    return;
  }
  const views: View[] = ["Month", "Day", "Agenda"];
  views.forEach((item, index) => button(body, item, index * (light ? 174 : 201), 42, light ? 158 : 186, 72,
    () => setView(item), view === item));
  if (light) button(body, "Light", 524, 42, 100, 72, openLight);
  batteryIndicator(body, light ? 640 : 603);
  button(body, "Today", 806, 42, 186, 72, goToday, false, shortDateTitle(today));
  const date = civilDate(selected);
  const title = view === "Month" ? monthNames[date.getUTCMonth()] + " " + date.getUTCFullYear()
    : view === "Day" ? weekdayNames[date.getUTCDay()] + ", " + dateTitle(selected) : "Agenda";
  label(body, title, 0, 164, 660, black, "title");
  if (view === "Agenda") {
    const snapshot = snapshots.snapshot;
    const loadedFrom = snapshot && selected < snapshot.start ? snapshot.start : null;
    const startsToday = !loadedFrom && selected === today;
    const subtitle = loadedFrom ? "Loaded from " + shortDateTitle(loadedFrom)
      : startsToday ? "From today" : "From " + shortDateTitle(selected);
    label(body, subtitle, 0, 232, 670, muted);
  }
  if (view === "Month") monthGrid(body);
  else eventList(body);
  box(body, 0, 1296, layoutWidth, 2, rule);
  button(body, "Previous", 0, 1318, 205, 84, () => changePage(-1));
  button(body, "Next", 787, 1318, 205, 84, () => changePage(1));
  const snapshot = snapshots.snapshot;
  const outsideSnapshot = snapshots.coverage(selected) === "outside";
  if (native.remoteEnabled()) {
    button(body, syncPending ? "Syncing..." : "Sync now", 616, 1318, 150, 84, requestCalendarSync);
  }
  if (!native.remoteEnabled()) {
    label(body, "Sample calendar", 330, 1345, 300, muted);
  } else if (!syncPending) {
    let status = "";
    if (snapshots.status === "offline") {
      status = outsideSnapshot ? "Offline · outside calendar dates"
        : snapshots.saved ? "Offline · saved calendar"
        : snapshot ? "Offline · calendar not saved" : "Offline · no saved calendar";
    } else if (snapshots.status === "unsaved") {
      status = "Couldn't save for offline use";
    } else if (snapshots.status === "waiting") {
      status = "Checking for updates...";
    } else if (outsideSnapshot) {
      status = "Outside synchronized dates";
    }
    if (status) label(body, status, 230, 1345, 370, muted);
  }
  lightPanel(screen);
}
appFrame();
