const assert = require("node:assert/strict");
const fs = require("node:fs");
const vm = require("node:vm");

const date = "2026-03-29";
let now = Date.parse(date + "T12:00:00Z");
let labels = [];
const events = [
  ["Ended", "10:00", "11:00"],
  ["Ongoing", "11:30", "12:01"],
  ["Upcoming", "12:30", "13:00"],
].map(([title, time, end]) => ({
  date, title, time, allDay: false, endsAt: date + "T" + end + ":00Z",
}));
events.push({ date, title: "All day", time: "", allDay: true });
class FakeDate extends Date {
  constructor(...args) { super(...(args.length ? args : [now])); }
  static now() { return now; }
}
const context = vm.createContext({
  Date: FakeDate,
  lv: new Proxy({
    lv_obj_clean: () => { labels = []; },
    lv_label_set_text: (_, text) => labels.push(text),
  }, { get: (target, key) => target[key] ?? (() => ({})) }),
  native: {
    battery: () => ({ percent: 38, status: "Discharging" }),
    frontLight: () => null,
    wallTime: () => new Date(now).toISOString().slice(0, 10),
    remoteEnabled: () => true,
    readCache: () => null,
    saveCache: () => true,
    canvas: () => ({}),
    fillCanvas() {},
    line() {},
    font24() {},
    boldFont24() {},
    titleFont() {},
    on() {},
  },
});
vm.runInContext(fs.readFileSync("build/calendar.js", "utf8"), context);
assert(labels.includes("Waiting for first sync") && !labels.includes("No events"));
vm.runInContext('setView("Day"); appFrame()', context);
assert(labels.includes("Waiting for first sync") && !labels.includes("No events"));
vm.runInContext("appSync(null); appFrame()", context);
assert(labels.includes("Calendar data unavailable") && !labels.includes("No events"));
context.payload = JSON.stringify({
  version: 1, today: date, timeZone: "UTC", generatedAt: new Date(now).toISOString(),
  start: date, end: "2026-05-01", occurrences: events,
});
vm.runInContext('appSync(payload); setView("Day"); appFrame()', context);
assert(labels.includes("Ongoing") && labels.includes("Upcoming") && labels.includes("All day"));
assert(!labels.includes("Ended"));
assert(labels.includes("38%") && !labels.includes("Battery"));
assert.equal(vm.runInContext("appWait()", context), 60_000);

now += 60_000;
vm.runInContext("appFrame()", context);
assert(!labels.includes("Ongoing") && labels.includes("Upcoming"));

now = Date.parse("2026-03-30T00:00:00Z");
vm.runInContext("appFrame()", context);
assert(labels.includes("Monday, March 30"));

vm.runInContext("changePage(3); appFrame()", context);
now = Date.parse("2026-03-31T00:00:00Z");
vm.runInContext("appFrame()", context);
assert(labels.includes("Thursday, April 2"));


context.payload = JSON.stringify({
  version: 1, today: "2026-03-31", timeZone: "UTC", generatedAt: new Date(now).toISOString(),
  start: "2026-03-29", end: "2026-04-02", occurrences: [],
});
context.native.saveCache = () => false;
vm.runInContext("appSync(payload); appFrame()", context);
assert(labels.includes("Date not loaded") && !labels.includes("No events"));
assert(labels.includes("Couldn't save for offline use"));

vm.runInContext("changePage(-1); appFrame()", context);
assert(labels.includes("No events"));

vm.runInContext('changePage(-4); appSync(null); appFrame()', context);
assert(labels.includes("Date not loaded") && !labels.includes("No events"));

vm.runInContext('setView("Agenda"); appFrame()', context);
assert(labels.includes("Dates not loaded") && !labels.includes("No events"));

vm.runInContext('setView("Month"); appFrame()', context);
assert(labels.includes("—  Outside loaded dates"));
assert.equal(labels.filter(text => text === "—").length, 38);

const pageDate = "2026-03-31";
const pageRows = Array.from({ length: 10 }, (_, index) => ({
  date: pageDate, title: "Agenda item " + (index + 1), time: "", allDay: true,
}));
function syncPageRows(occurrences) {
  context.payload = JSON.stringify({
    version: 1, today: pageDate, timeZone: "UTC", generatedAt: new Date(now).toISOString(),
    start: "2026-03-29", end: "2026-04-02", occurrences,
  });
  vm.runInContext("appSync(payload); appFrame()", context);
}
syncPageRows(pageRows);
vm.runInContext('goToday(); setView("Agenda"); scroll(1); appFrame()', context);
assert(labels.includes("Page 2 of 2") && labels.includes("Agenda item 10"));

syncPageRows([...pageRows.slice(0, 9), { ...pageRows[9], title: "Renamed item" }]);
assert(labels.includes("Page 2 of 2") && labels.includes("Renamed item"));

syncPageRows(pageRows.slice(0, 9));
assert(labels.includes("Agenda") && labels.includes("From today"));
assert(labels.includes("Tue 31 Mar") && labels.includes("Today, Tue 31 Mar"));
assert.equal(labels.filter(text => text === "Week 14").length, 1);
assert(labels.includes("Agenda item 1") && !labels.includes("No events"));

syncPageRows([]);
assert(labels.includes("No events"));
assert(labels.includes("Tue 31 Mar"));

syncPageRows([...pageRows.slice(0, 9), {
  date: pageDate, title: "Ending soon", time: "00:00", allDay: false,
  endsAt: pageDate + "T00:01:00Z",
}]);
vm.runInContext('setView("Day"); scroll(1); appFrame()', context);
assert(labels.includes("Page 2 of 2") && labels.includes("Ending soon"));

now += 60_000;
vm.runInContext("appFrame()", context);
assert(labels.includes("Tuesday, March 31") && labels.includes("Agenda item 1"));
assert(!labels.includes("Ending soon") && !labels.includes("No events"));

now = Date.parse("2026-10-25T00:00:00Z");
context.payload = JSON.stringify({
  version: 1, today: "2026-10-25", timeZone: "Europe/Stockholm", generatedAt: new Date(now).toISOString(),
  start: "2026-10-24", end: "2026-10-26", occurrences: [
    { date: "2026-10-25", title: "First", time: "02:05", allDay: false, utcOffset: "+02:00" },
    { date: "2026-10-25", title: "Second", time: "02:05", allDay: false, utcOffset: "+01:00" },
  ],
});
vm.runInContext('appSync(payload); goToday(); appFrame()', context);
assert(labels.includes("02:05 +02:00") && labels.includes("02:05 +01:00"));
vm.runInContext('setView("Agenda"); appFrame()', context);
assert(labels.includes("Today, Sun 25 Oct"));
assert(labels.includes("02:05 +02:00") && labels.includes("02:05 +01:00"));
