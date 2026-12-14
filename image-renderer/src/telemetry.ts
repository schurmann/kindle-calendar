import { randomUUID } from "node:crypto";
import { readFileSync, renameSync, unlinkSync, writeFileSync } from "node:fs";
import type { Hono } from "hono";

const counters = [
  "awakeMs",
  "asleepMs",
  "scheduled",
  "early",
  "wifiMs",
  "success",
  "failure",
  "syncMs",
  "full",
  "partial",
] as const;
const gauges = {
  percent: [0, 100],
  mah: [0, 10000],
  volts: [2, 5],
  amps: [-5, 5],
  light: [0, 255],
} as const;
const fields = new Set([
  "v",
  "run",
  "seq",
  "state",
  ...counters,
  ...Object.keys(gauges),
]);
type Report = Record<(typeof counters)[number] | "run" | "seq", number> &
  Partial<Record<keyof typeof gauges, number>> & {
    v: 1;
    state?: "Charging" | "Discharging" | "Full" | "Not charging";
  };
type Snapshot = { report: Report; received: number; dischargeSince?: number };

function integer(n: unknown, min = 0): n is number {
  return typeof n === "number" && Number.isSafeInteger(n) && n >= min;
}

function valid(value: unknown): value is Report {
  if (
    !value ||
    typeof value !== "object" ||
    Object.keys(value).some((k) => !fields.has(k))
  )
    return false;
  const r = value as Report;
  if (
    r.v !== 1 ||
    !integer(r.run, 1) ||
    !integer(r.seq, 1) ||
    !counters.every((k) => integer(r[k]))
  )
    return false;
  if (
    r.state !== undefined &&
    !["Charging", "Discharging", "Full", "Not charging"].includes(r.state)
  )
    return false;
  for (const key of Object.keys(gauges) as (keyof typeof gauges)[]) {
    const n = r[key];
    if (n === undefined) continue;
    const [min, max] = gauges[key];
    if (!Number.isFinite(n) || n < min || n > max) return false;
    if (key !== "volts" && key !== "amps" && !integer(n)) return false;
  }
  return true;
}

function metrics({ report: r, received, dischargeSince }: Snapshot) {
  const lines: string[] = [];
  function family(name: string, help: string, type: "counter" | "gauge") {
    lines.push(
      `# HELP kindle_${name} ${help}`,
      `# TYPE kindle_${name} ${type}`,
    );
  }
  function gauge(name: string, help: string, n?: number) {
    if (n === undefined) return;
    family(name, help, "gauge");
    lines.push(`kindle_${name} ${n}`);
  }
  function counter(name: string, help: string, n: number) {
    family(name + "_total", help, "counter");
    lines.push(`kindle_${name}_total ${n}`);
  }
  function breakdown(
    name: string,
    help: string,
    label: string,
    values: Record<string, number>,
  ) {
    family(name + "_total", help, "counter");
    for (const [key, count] of Object.entries(values))
      lines.push(`kindle_${name}_total{${label}="${key}"} ${count}`);
  }

  gauge(
    "last_seen_timestamp_seconds",
    "Server receipt time of the latest accepted report in Unix seconds.",
    received / 1000,
  );
  gauge(
    "process_start_timestamp_seconds",
    "Calendar process start time in device Unix seconds.",
    r.run / 1000,
  );
  gauge("battery_percent", "Remaining battery percentage.", r.percent);
  gauge(
    "battery_charge_mah",
    "Remaining battery charge in milliampere hours.",
    r.mah,
  );
  gauge("battery_voltage_volts", "Battery voltage in volts.", r.volts);
  gauge(
    "battery_current_amperes",
    "Signed instantaneous awake current in amperes.",
    r.amps,
  );
  if (r.state !== undefined)
    gauge(
      "battery_charging",
      "One while charging, zero otherwise.",
      Number(r.state === "Charging"),
    );
  gauge(
    "discharge_start_timestamp_seconds",
    "First receipt in uninterrupted observed discharge in Unix seconds.",
    dischargeSince === undefined ? undefined : dischargeSince / 1000,
  );
  gauge(
    "front_light_level",
    "Last confirmed firmware front-light level.",
    r.light,
  );
  counter("awake_seconds", "Process awake time in seconds.", r.awakeMs / 1000);
  counter(
    "asleep_seconds",
    "Detected suspend time in seconds.",
    r.asleepMs / 1000,
  );
  breakdown("wakeups", "Detected resumes by reason.", "reason", {
    scheduled: r.scheduled,
    early: r.early,
  });
  counter(
    "wifi_session_seconds",
    "Time holding managed Wi-Fi settings in awake seconds.",
    r.wifiMs / 1000,
  );
  breakdown(
    "sync_attempts",
    "Completed calendar requests by result.",
    "result",
    { success: r.success, failure: r.failure },
  );
  counter(
    "sync_duration_seconds",
    "Cumulative completed calendar request duration in seconds.",
    r.syncMs / 1000,
  );
  breakdown("refreshes", "Successful E Ink refresh requests by type.", "type", {
    full: r.full,
    partial: r.partial,
  });
  return lines.join("\n") + "\n";
}

function load(path: string): Snapshot | undefined {
  let data;
  try {
    data = readFileSync(path, "utf8");
  } catch (error) {
    if ((error as NodeJS.ErrnoException).code === "ENOENT") return;
    throw error;
  }
  const saved = JSON.parse(data);
  if (
    !valid(saved?.report) ||
    !integer(saved.received, 1) ||
    (saved.dischargeSince !== undefined && !integer(saved.dischargeSince, 1))
  )
    throw Error("Invalid telemetry state");
  return saved;
}

function save(path: string, snapshot: Snapshot) {
  const temp = path + "." + randomUUID();
  try {
    writeFileSync(temp, JSON.stringify(snapshot), { flag: "wx", mode: 0o600 });
    renameSync(temp, path);
  } catch (error) {
    try {
      unlinkSync(temp);
    } catch {}
    throw error;
  }
}

type Outcome =
  | "accepted"
  | "ignored"
  | "invalid"
  | "regression"
  | "too-large"
  | "unsupported-type"
  | "storage-error";

export function registerTelemetry(
  app: Hono,
  env: NodeJS.ProcessEnv,
  now = Date.now,
) {
  if (!env.CALENDAR_TELEMETRY_FILE) return async () => "disabled" as const;
  const path = env.CALENDAR_TELEMETRY_FILE;

  let latest: Snapshot | undefined;

  async function ingest(request: Request): Promise<Outcome> {
    if (
      request.headers
        .get("Content-Type")
        ?.split(";")[0]
        .trim()
        .toLowerCase() !== "application/json"
    )
      return "unsupported-type";
    const limit = 1024;
    if (Number(request.headers.get("Content-Length")) > limit)
      return "too-large";
    let r: unknown;
    try {
      const reader = request.body?.getReader();
      if (!reader) return "invalid";
      const bytes = new Uint8Array(limit);
      let offset = 0;
      for (;;) {
        const { done, value } = await reader.read();
        if (done) break;
        if (offset + value.length > limit) {
          void reader.cancel().catch(() => {});
          return "too-large";
        }
        bytes.set(value, offset);
        offset += value.length;
      }
      r = JSON.parse(new TextDecoder().decode(bytes.subarray(0, offset)));
    } catch {
      return "invalid";
    }
    const received = now();
    if (!valid(r) || r.run > received + 300_000) return "invalid";
    try {
      return commit(r, received);
    } catch {
      return "storage-error";
    }
  }

  // Never yield between checking the sequence and publishing the saved state.
  function commit(report: Report, received: number): Outcome {
    latest ??= load(path);
    const old = latest?.report;
    if (
      old &&
      (report.run < old.run ||
        (report.run === old.run && report.seq <= old.seq))
    )
      return "ignored";
    if (
      old &&
      report.run === old.run &&
      counters.some((k) => report[k] < old[k])
    )
      return "regression";

    const next: Snapshot = { report, received };
    if (report.state === "Discharging" && report.percent !== undefined) {
      next.dischargeSince =
        latest?.dischargeSince &&
        latest.report.run === report.run &&
        received - latest.received <= 10 * 3600_000 &&
        latest.report.percent !== undefined &&
        report.percent <= latest.report.percent
          ? latest.dischargeSince
          : received;
    }
    save(path, next);
    latest = next;
    return "accepted";
  }

  app.get("/metrics", (c) => {
    c.header("Cache-Control", "private, no-store");
    latest ??= load(path);
    c.header("Content-Type", "text/plain; version=0.0.4; charset=utf-8");
    return c.body(latest ? metrics(latest) : "");
  });

  return ingest;
}
