# Kindle Calendar

An interactive LVGL calendar for jailbroken Kindles with Month, Day, and Agenda views. The app lives in `interactive/`. The Bun and Hono server in `image-renderer/` supplies calendar snapshots from Google Calendar or a mock provider.

<img src="docs/qemu-agenda.png" alt="Kindle Calendar Agenda view with fictional events" width="536">

Agenda view captured from the ARM Kindle build running under QEMU with built-in sample data.

- [Architecture](docs/architecture.md)
- [Development and testing](docs/development.md)
- [Calendar snapshot API](docs/server-api.md)
- [Battery telemetry and Grafana](docs/telemetry.md)
- [Kindle deployment and recovery](docs/deployment.md)

## Acknowledgments

The original Kindle dashboard drew inspiration from [kindle-dash-client](https://github.com/samkhawase/kindle-dash-client) and [school-dash-backend](https://github.com/samkhawase/school-dash-backend).
