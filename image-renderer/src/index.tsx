import { logger } from "./logger";

try {
  const { default: app } = await import("./app");
  const server = Bun.serve(app);
  logger.info("Kindle renderer listening", { port: server.port });

  process.once("SIGINT", () => {
    logger.info("Received SIGINT, shutting down gracefully");
    process.exit(0);
  });

  process.once("SIGTERM", () => {
    logger.info("Received SIGTERM, shutting down gracefully");
    process.exit(0);
  });
} catch (error) {
  logger.error("Failed to start Kindle renderer", error);
  process.exitCode = 1;
}
