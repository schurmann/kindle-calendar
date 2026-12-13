import { afterEach, expect, test } from "bun:test";
import { Hono } from "hono";
import {
  mkdtempSync,
  readdirSync,
  readFileSync,
  rmSync,
  writeFileSync,
} from "node:fs";
import { tmpdir } from "node:os";
import { join } from "node:path";
import { registerTelemetry } from "../src/telemetry";

const sample = {
  v: 1,
  run: 1000,
  seq: 1,
  awakeMs: 2345,
  asleepMs: 40000,
  scheduled: 3,
  early: 2,
  wifiMs: 1500,
  success: 4,
  failure: 1,
  syncMs: 1100,
  full: 2,
  partial: 11,
  mah: 238,
  percent: 16,
  volts: 3.714,
  amps: -0.051,
  light: 5,
  state: "Discharging",
};
const route = "/api/v1/telemetry";
let dir: string;
afterEach(() => {
  if (dir) rmSync(dir, { recursive: true, force: true });
});

function fixture() {
  dir = mkdtempSync(join(tmpdir(), "calendar-test-"));
  const file = join(dir, "state.json");
  let time = 10_000;
  function start() {
    const app = new Hono();
    app.onError((_, c) => c.body(null, 500));
    registerTelemetry(app, { CALENDAR_TELEMETRY_FILE: file }, () => time);
    return app;
  }
  let app = start();
  return {
    file,
    restart() {
      app = start();
    },
    advance(ms = 1000) {
      time += ms;
    },
    async post(value: unknown, type = "application/json") {
      const body = typeof value === "string" ? value : JSON.stringify(value);
      return (
        await app.request(route, {
          method: "POST",
          body,
          headers: { "Content-Type": type },
        })
      ).status;
    },
    get() {
      return app.request("/metrics");
    },
    async text() {
      return (await this.get()).text();
    },
  };
}

test("the storage path opts in to both routes", async () => {
  const disabled = new Hono();
  registerTelemetry(disabled, {});
  expect((await disabled.request(route, { method: "POST" })).status).toBe(404);
  expect((await disabled.request("/metrics")).status).toBe(404);
  const api = fixture();
  const response = await api.get();
  expect(response.status).toBe(200);
  expect(response.headers.has("WWW-Authenticate")).toBe(false);
  expect(response.headers.get("Cache-Control")).toContain("no-store");
  expect(await api.text()).toBe("");
  expect(readdirSync(dir)).toEqual([]);
});

test("shared API authentication covers calendar and telemetry and leaves metrics internal", async () => {
  const { file } = fixture();
  const proxy = new Hono();
  // Simulate the Ingress verifying credentials and stripping Authorization.
  const credentials = "Basic " + btoa("device:calendar");
  proxy.use("/api/v1/*", async (c, next) => {
    if (c.req.header("Authorization") !== credentials) return c.body(null, 401);
    c.req.raw.headers.delete("Authorization");
    await next();
  });
  proxy.get("/api/v1/calendar", (c) => c.body(null, 200));
  registerTelemetry(proxy, { CALENDAR_TELEMETRY_FILE: file });
  const post = (auth: string) =>
    proxy.request(route, {
      method: "POST",
      body: JSON.stringify(sample),
      headers: { Authorization: auth, "Content-Type": "application/json" },
    });
  expect((await proxy.request("/api/v1/calendar")).status).toBe(401);
  expect((await post("")).status).toBe(401);
  expect((await post("Basic " + btoa("device:wrong"))).status).toBe(401);
  expect(readdirSync(dir)).toEqual([]);
  expect(
    (
      await proxy.request("/api/v1/calendar", {
        headers: { Authorization: credentials },
      })
    ).status,
  ).toBe(200);
  expect((await post(credentials)).status).toBe(204);
  expect(await (await proxy.request("/metrics")).text()).toContain(
    "kindle_battery_percent 16",
  );
});

test("rejects unbounded, malformed and private fields before persistence", async () => {
  const api = fixture();
  expect(await api.post(sample, "text/plain")).toBe(415);
  expect(await api.post(" ".repeat(1025))).toBe(413);
  for (const body of [
    "{",
    null,
    [],
    { v: 1 },
    ...[
      { v: 2 },
      { seq: 0 },
      { run: 900000 },
      { success: 1.5 },
      { wifiMs: -1 },
      { awakeMs: "1" },
      { early: null },
      { state: "plugged" },
      { percent: 101 },
      { mah: -1 },
      { amps: 6 },
      { volts: 3714 },
      { light: 256 },
      { ssid: "x" },
      { title: "x" },
      { scheduled: undefined },
      { reason: "user" },
      { partial: Number.MAX_SAFE_INTEGER + 1 },
    ].map((patch) => ({ ...sample, ...patch })),
  ])
    expect(await api.post(body)).toBe(400);
  expect(readdirSync(dir)).toEqual([]);
});

test("one durable snapshot, absolute counters, server freshness and no replay after reset", async () => {
  const api = fixture();
  expect(await api.post(sample)).toBe(204);
  const response = await api.get();
  expect(response.headers.get("content-type")).toContain(
    "text/plain; version=0.0.4",
  );
  const text = await response.text();
  for (const metric of [
    "# HELP kindle_battery_percent ",
    "# TYPE kindle_wifi_session_seconds_total counter",
    "kindle_last_seen_timestamp_seconds 10\n",
    "kindle_battery_percent 16\n",
    "kindle_battery_charge_mah 238\n",
    "kindle_battery_voltage_volts 3.714\n",
    "kindle_battery_current_amperes -0.051\n",
    "kindle_battery_charging 0\n",
    "kindle_front_light_level 5\n",
    "kindle_awake_seconds_total 2.345\n",
    "kindle_asleep_seconds_total 40\n",
    'kindle_wakeups_total{reason="early"} 2\n',
    'kindle_sync_attempts_total{result="failure"} 1\n',
    'kindle_refreshes_total{type="partial"} 11\n',
    "kindle_sync_duration_seconds_total 1.1\n",
    "kindle_wifi_session_seconds_total 1.5\n",
  ])
    expect(text).toContain(metric);
  api.advance();
  api.restart();
  expect(await api.text()).toBe(text);
  expect(await api.post({ ...sample, percent: 1 })).toBe(204);
  expect(await api.post({ ...sample, seq: 2, awakeMs: 1 })).toBe(409);
  expect(await api.text()).toBe(text);
  expect(
    await api.post({ ...sample, seq: 3, awakeMs: 3456, percent: 14 }),
  ).toBe(204);
  await api.post({ ...sample, seq: 2 });
  const fresh = await api.text();
  expect(fresh).toContain("kindle_awake_seconds_total 3.456\n");
  expect(fresh).toContain("kindle_last_seen_timestamp_seconds 11\n");
  expect(fresh).toContain("kindle_discharge_start_timestamp_seconds 10\n");
  expect(readdirSync(dir)).toEqual(["state.json"]);
  expect(readFileSync(api.file, "utf8")).not.toContain("upload");
  expect(
    await api.post({
      ...sample,
      run: 2000,
      awakeMs: 10,
      percent: undefined,
      amps: undefined,
      state: undefined,
    }),
  ).toBe(204);
  api.restart();
  await api.post({ ...sample, seq: 99 });
  const reset = await api.text();
  expect(reset).toContain("kindle_awake_seconds_total 0.01\n");
  expect(reset).not.toContain("kindle_battery_percent");
  expect(reset).not.toContain("kindle_battery_current");
  expect(reset).not.toContain("kindle_discharge_start");
});

test("charging, rising capacity and long gaps break discharge history", async () => {
  const api = fixture();
  await api.post(sample);
  api.advance();
  await api.post({ ...sample, seq: 2, state: "Charging" });
  expect(await api.text()).toContain("kindle_battery_charging 1");
  expect(await api.text()).not.toContain("kindle_discharge_start");
  api.advance();
  await api.post({ ...sample, seq: 3 });
  expect(await api.text()).toContain(
    "kindle_discharge_start_timestamp_seconds 12\n",
  );
  api.advance();
  await api.post({ ...sample, seq: 4, percent: 17 });
  expect(await api.text()).toContain(
    "kindle_discharge_start_timestamp_seconds 13\n",
  );
  api.advance(11 * 3600_000);
  await api.post({ ...sample, seq: 5 });
  expect(await api.text()).toContain(
    "kindle_discharge_start_timestamp_seconds 39613\n",
  );
});

test("failed persistence does not publish or roll back corrupt state", async () => {
  const api = fixture();
  await api.post(sample);
  const old = await api.text();
  rmSync(dir, { recursive: true });
  expect(await api.post({ ...sample, seq: 2, percent: 5 })).toBe(500);
  expect(await api.text()).toBe(old);
  const corrupt = fixture();
  writeFileSync(corrupt.file, "bad data");
  expect(await corrupt.post(sample)).toBe(500);
  expect(readFileSync(corrupt.file, "utf8")).toBe("bad data");
});
