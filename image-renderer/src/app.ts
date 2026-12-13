import { Hono } from "hono";
import { loadCalendarSnapshot } from "./calendar-snapshot";
import { logger } from "./logger";
import { registerTelemetry } from "./telemetry";

const app = new Hono();

app.onError((error, c) => {
  logger.error("Failed to handle request", error);
  return c.text("Internal Server Error", 500);
});

app.get("/api/v1/calendar", async (c) => {
  c.header("Cache-Control", "private, no-store");
  return c.json(await loadCalendarSnapshot());
});

registerTelemetry(app, process.env);

export default {
  fetch: app.fetch,
  idleTimeout: 60,
};
