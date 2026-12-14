type DiagnosticsSection = { title: string; readings: [string, string][] };

let debugWifi: ReturnType<typeof native.wifiSession> = null;
let debugWifiStartFailed = false;

function updateDebugWifi(): void {
  const session = native.wifiSession();
  if (session?.state === debugWifi?.state && session?.ip === debugWifi?.ip
    && session?.ssh === debugWifi?.ssh && session?.minutes === debugWifi?.minutes) return;
  debugWifi = session;
  redraw = true;
}

function diagnosticsTime(epochSeconds: number): string {
  return epochSeconds ? new Date(epochSeconds * 1000).toISOString().slice(0, 19).replace("T", " ") + " UTC" : "None this run";
}

function diagnosticsDuration(seconds: number): string {
  const hours = Math.floor(seconds / 3600);
  const minutes = Math.floor(seconds / 60) % 60;
  const remainder = seconds % 60;
  return (hours ? hours + "h " : "") + minutes + "m " + remainder + "s";
}

function captureDebugReadings(): void {
  const data = native.diagnostics();
  const battery = native.battery();
  const snapshot = snapshots.snapshot;
  const cacheStatus = snapshots.saved ? "Saved" : snapshot ? "Not saved" : "No snapshot";
  const nextSync = data.syncInFlight ? "In progress"
    : data.nextSyncSeconds >= 0 ? "In " + diagnosticsDuration(data.nextSyncSeconds) : "Disabled";
  debugReadings = [
    { title: "Sync & cache", readings: [
      ["Last attempt", diagnosticsTime(data.lastAttempt)],
      ["Last success", diagnosticsTime(Math.floor(lastSyncSuccess / 1000))],
      ["Next sync", nextSync],
      ["Last error", invalidSnapshot ? "Invalid calendar snapshot" : data.syncError || "None"],
      ["Telemetry", data.telemetryStatus],
      ["Cache", cacheStatus],
      ["Snapshot generated", snapshot ? diagnosticsTime(Math.floor(Date.parse(snapshot.generatedAt) / 1000)) : "None"],
      ["Loaded dates", snapshot ? snapshot.start + " to " + plusDays(snapshot.end, -1) : "None"],
    ] },
    { title: "E Ink", readings: [
      ["Refreshes", data.full + " full, " + data.partial + " partial"],
      ["Last refresh", diagnosticsTime(data.lastRefresh)],
      ["Reason and region", data.lastRefresh ? data.refreshReason + " · " + data.refreshRegion : "None"],
      ["Changed pixel writes", data.lastRefresh ? String(data.changedWrites) : "None"],
    ] },
    { title: "Device & clock", readings: [
      ["Battery", battery ? battery.percent + "% · " + battery.status : "Unavailable"],
      ["Awake / asleep", diagnosticsDuration(data.awakeSeconds) + " / " + diagnosticsDuration(data.asleepSeconds)],
      ["Last detected wake", diagnosticsTime(data.lastWake)],
      ["Screensaver", data.screensaverInhibited ? "Inhibited" : "Not inhibited by calendar"],
      ["Kindle time", data.localTime],
      ["Kindle zone", data.localZone],
      ["Calendar zone", snapshot?.timeZone ?? "Unknown"],
    ] },
  ];
  redraw = true;
}

function showDebugView(parent: LvObject, sections: DiagnosticsSection[]): void {
  label(parent, "Diagnostics", 0, 42, 650, black, "title");
  let y = 145;
  for (const section of sections) {
    box(parent, 0, y, layoutWidth, 2, rule);
    y += 14;
    label(parent, section.title, 0, y, layoutWidth);
    y += 46;
    for (const [heading, value] of section.readings) {
      label(parent, heading, 12, y, 352, muted);
      label(parent, value, 376, y, layoutWidth - 376);
      y += 44;
    }
    y += 26;
  }
  if (debugWifi !== null) {
    const { state, minutes, ip, ssh } = debugWifi;
    const active = state !== "inactive";
    const status = {
      inactive: debugWifiStartFailed ? "Couldn't enable Wi-Fi" : "",
      connecting: "Checking Wi-Fi...",
      reconnecting: "Reconnecting Wi-Fi...",
      connected: "Gateway reachable",
      disconnected: "Wi-Fi disconnected",
      "no-address": "No IP address",
      "no-route": "No gateway",
      "no-reply": "No gateway reply",
      "check-error": "Wi-Fi check failed",
      "restore-error": "Retrying Wi-Fi restoration",
    }[state];
    if (status) label(parent, status, 0, 1260, 360, muted);
    if (ip && (state === "connected" || state === "no-route" || state === "no-reply"))
      label(parent, ip + (ssh ? " · SSH listening" : " · SSH unavailable"), 365, 1260, 472);
    if (minutes) label(parent, minutes + " min left", 838, 1260, 154, muted);
    button(parent, active ? "End Wi-Fi session" : "Connect Wi-Fi", 284, 1318, 320, 84, () => {
      debugWifiStartFailed = !native.setWifiSession(!active) && !active;
      updateDebugWifi();
      redraw = true;
    });
  }
  button(parent, "Refresh readings", 0, 1318, 262, 84, () => {
    native.refreshWifi();
    captureDebugReadings();
  });
  button(parent, "Done", 787, 1318, 205, 84, () => {
    debugReadings = null;
    debugWifiStartFailed = false;
    redraw = true;
  });
}
