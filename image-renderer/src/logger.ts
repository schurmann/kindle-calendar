import pino from "pino";

type LogContext = Record<string, string | number | boolean | undefined>;

const log = pino(
  {
    messageKey: "message",
    formatters: {
      level: (label) => ({ level: label }),
    },
  },
  pino.multistream(
    [
      { level: "info", stream: process.stdout },
      { level: "error", stream: process.stderr },
    ],
    { dedupe: true },
  ),
);

export const logger = {
  info(message: string, context?: LogContext) {
    log.info(context ?? {}, message);
  },

  error(message: string, error: unknown, context?: LogContext) {
    // Dependency errors can include credentials, URLs, and response bodies.
    // Keep stack frames and use the caller's fixed message for the event.
    const stack =
      error instanceof Error
        ? error.stack
            ?.replace(error.message, "")
            .split("\n")
            .filter((line) => line.startsWith("    at "))
            .join("\n")
        : undefined;
    log.error({ ...context, stack: stack || undefined }, message);
  },
};
