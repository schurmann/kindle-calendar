import { Hono } from "hono";
import { loadCalendarSnapshot } from "./calendar-snapshot";
import { logger } from "./logger";
import { registerTelemetry } from "./telemetry";

export function createApp(
  env: NodeJS.ProcessEnv,
  snapshot = loadCalendarSnapshot,
  now = Date.now,
) {
  const app = new Hono();

  app.onError((error, c) => {
    logger.error("Failed to handle request", error);
    return c.text("Internal Server Error", 500);
  });

  const ingest = registerTelemetry(app, env, now);
  app.on(["GET", "POST"], "/api/v1/calendar", async (c) => {
    c.header("Cache-Control", "private, no-store");
    if (c.req.method === "POST") {
      // Finish ingestion first so provider errors retain the report and its outcome.
      c.header("X-Calendar-Telemetry", await ingest(c.req.raw));
    }
    return c.json(await snapshot());
  });

  return app;
}

export default {
  fetch: createApp(process.env).fetch,
  idleTimeout: 60,
};
