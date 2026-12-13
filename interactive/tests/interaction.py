import hashlib
import http.server
import json
import os
from pathlib import Path
import subprocess
import tempfile
import threading
import time
import unittest

BINARY = os.environ.get("CALENDAR_TEST_BINARY", "build/headless/calendar").split()
SCRIPT = "build/calendar.js"
DATE = "2026-12-07"
GOLDEN = {
    "month": "1efcd06a87d779e4dd1fd88e350eaac7e9f2747fc97e339412fb8f61a98e28f5",
    "day": "280658db32539c64431b0906a85298f21d2293b941befabfc58e4714ca2e775a",
    "agenda": "1cd53aeab8621fb5689a27318f2a64dd933f3901633214ed3b9194322e2d4e95",
}


def environment(**settings):
    env = os.environ.copy()
    for key in ("CALENDAR_API_URL", "CALENDAR_CACHE", "CALENDAR_NETRC", "CALENDAR_TELEMETRY", "CALENDAR_SYNC_QUIET_HOURS"):
        env.pop(key, None)
    return dict(env, CALENDAR_TEST_NOW=DATE, **settings)


def tap(x, y):
    return f"touch {x} {y} 1\ntouch {x} {y} 0\n"


def swipe(x1, y1, x2, y2):
    return f"touch {x1} {y1} 1\ntouch {x2} {y2} 1\ntouch {x2} {y2} 0\n"


class CalendarTest(unittest.TestCase):
    def test_front_light_panel(self):
        with tempfile.TemporaryDirectory() as path:
            script = Path(path) / "light.js"
            script.write_bytes(b"""
let lightLevel = 0;
native.frontLight = () => ({ level: lightLevel, maximum: 1 });
native.setFrontLight = level => {
    if (level < 0 || level > 1) throw Error("Light level out of range");
    lightLevel = level;
    return lightLevel;
};
""" + Path(SCRIPT).read_bytes())

            def shot(name):
                return f"shot {path}/{name}.pgm\n"

            commands = (
                tap(938, 1240) + shot("page-two")
                + tap(610, 75) + shot("minimum")
                + tap(285, 645) + shot("still-minimum")
                + tap(780, 645) + shot("maximum")
                + tap(780, 645) + shot("still-maximum")
                + swipe(680, 590, 680, 775)
                + tap(285, 645) + shot("back-to-minimum")
                + tap(780, 825) + shot("restored")
                + "quit\n"
            )
            result = subprocess.run(
                BINARY + ["--headless", str(script)], input=commands, env=environment(),
                check=True, text=True, capture_output=True, timeout=30,
            )
            self.assertEqual(result.stderr, "")

            def image(name):
                return (Path(path) / f"{name}.pgm").read_bytes()

            self.assertNotEqual(image("page-two"), image("minimum"))
            self.assertNotEqual(image("minimum"), image("maximum"))
            self.assertEqual(image("minimum"), image("still-minimum"))
            self.assertEqual(image("maximum"), image("still-maximum"))
            self.assertEqual(image("minimum"), image("back-to-minimum"))
            self.assertEqual(image("page-two"), image("restored"))

    def test_screens_and_navigation(self):
        with tempfile.TemporaryDirectory() as path:
            def shot(name):
                return f"shot {path}/{name}.pgm\n"

            commands = (
                shot("launch") + "stats\nadvance 60000\nstats\n"
                + tap(130, 75) + shot("month")
                + tap(945, 1360) + shot("next-month")
                + tap(900, 75) + shot("today")
                + tap(106, 540) + shot("day")
                + swipe(920, 600, 700, 600) + shot("next-day")
                + tap(900, 75) + tap(540, 75) + shot("agenda")
                + swipe(680, 775, 680, 590) + shot("page-two")
                + swipe(680, 590, 680, 775) + shot("page-one")
                + "quit\n"
            )
            result = subprocess.run(
                BINARY + ["--headless", SCRIPT], input=commands, env=environment(),
                check=True, text=True, capture_output=True, timeout=30,
            )
            self.assertEqual(result.stderr, "")
            self.assertEqual(result.stdout.splitlines(), ["presentations 1", "presentations 1"])
            def image(name):
                return (Path(path) / f"{name}.pgm").read_bytes()
            for name, digest in GOLDEN.items():
                self.assertEqual(hashlib.sha256(image(name)).hexdigest(), digest, name)
            self.assertEqual(image("launch"), image("agenda"))
            self.assertNotEqual(image("month"), image("next-month"))
            self.assertEqual(image("month"), image("today"))
            self.assertNotEqual(image("day"), image("next-day"))
            self.assertNotEqual(image("agenda"), image("page-two"))
            self.assertEqual(image("agenda"), image("page-one"))

    def test_diagnostics_hold_preserves_agenda_page(self):
        with tempfile.TemporaryDirectory() as path:
            script = Path(path) / "diagnostics.js"
            script.write_bytes(b"""
native.battery = () => ({ percent: 42, status: "Discharging" });
const initialReadings = native.diagnostics();
let diagnosticReads = 0;
native.diagnostics = () => ({
    ...initialReadings, awakeSeconds: Math.min(++diagnosticReads, 2) * 60,
});
let wifiSession = "inactive";
let wifiStartAttempts = 0;
native.wifiSession = () => ({state: wifiSession, minutes: wifiSession === "inactive" ? 0 : 10,
    ip: wifiSession === "connected" ? "192.168.1.86" : "", ssh: true});
native.refreshWifi = () => { if (wifiSession === "connecting") wifiSession = "connected"; };
native.setWifiSession = enabled => {
    if (enabled && ++wifiStartAttempts === 1) return false;
    wifiSession = enabled ? "connecting" : "inactive";
    return true;
};
""" + Path(SCRIPT).read_bytes())
            def shot(name):
                return f"shot {path}/{name}.pgm\n"

            commands = (
                swipe(680, 775, 680, 590) + shot("page-two")
                + tap(675, 76) + shot("after-tap")
                + "touch 675 76 1\nadvance 1900\nadvance 0\n" + shot("short-hold")
                + "advance 200\nadvance 0\ntouch 675 76 0\n" + shot("diagnostics")
                + "advance 60000\n" + shot("idle")
                + tap(160, 1360) + shot("updated")
                + tap(450, 1360) + shot("wifi-failed")
                + tap(450, 1360) + shot("wifi-active")
                + tap(160, 1360) + shot("wifi-connected")
                + tap(450, 1360) + shot("wifi-ended")
                + tap(930, 1360) + shot("restored")
                + "quit\n"
            )
            result = subprocess.run(
                BINARY + ["--headless", str(script)], input=commands, env=environment(),
                check=True, text=True, capture_output=True, timeout=30,
            )
            self.assertEqual(result.stderr, "")

            def image(name):
                return (Path(path) / f"{name}.pgm").read_bytes()

            self.assertEqual(image("page-two"), image("after-tap"))
            self.assertEqual(image("page-two"), image("short-hold"))
            self.assertNotEqual(image("page-two"), image("diagnostics"))
            self.assertEqual(image("diagnostics"), image("idle"))
            self.assertNotEqual(image("diagnostics"), image("updated"))
            self.assertNotEqual(image("updated"), image("wifi-failed"))
            self.assertNotEqual(image("wifi-failed"), image("wifi-active"))
            self.assertNotEqual(image("wifi-active"), image("wifi-connected"))
            self.assertNotEqual(image("wifi-connected"), image("wifi-ended"))
            self.assertEqual(image("updated"), image("wifi-ended"))
            self.assertEqual(image("page-two"), image("restored"))

    def test_swedish_glyphs(self):
        with tempfile.TemporaryDirectory() as path:
            script = Path(path) / "glyphs.js"
            script.write_text("""
const screen = lv.lv_screen_active();
lv.lv_obj_set_style_bg_color(screen, 0xffffff, 0);
lv.lv_obj_set_style_bg_opa(screen, 255, 0);
const text = lv.lv_label_create(screen);
lv.lv_obj_set_pos(text, 40, 35);
lv.lv_obj_set_style_text_color(text, 0, 0);
native.font24(text);
lv.lv_label_set_text(text, "Åsa äter öl · åäö ÅÄÖ");
""", encoding="utf-8")
            shot = Path(path) / "glyphs.pgm"
            subprocess.run(BINARY + ["--headless", str(script)], input=f"shot {shot}\nquit\n",
                           env=environment(), check=True, text=True, timeout=30)
            self.assertEqual(hashlib.sha256(shot.read_bytes()).hexdigest(),
                             "5306f9b13d7bc96ee89f33896fd30c7786314983749a652fe00008d2022129c7")

    def test_quiet_hours_defer_automatic_sync_but_allow_manual_sync(self):
        requests = []
        payload = dict(version=1, timeZone="UTC", today=DATE, start="2026-12-01",
                       end="2027-01-01", generatedAt="2026-12-07T08:00:00Z", occurrences=[])

        class Handler(http.server.BaseHTTPRequestHandler):
            def do_POST(self):
                requests.append(self.path)
                self.send_response(204)
                self.end_headers()

            def do_GET(self):
                requests.append(self.path)
                for _ in range(100):
                    if "/api/v1/telemetry" in requests:
                        break
                    time.sleep(0.01)
                self.send_response(200)
                self.end_headers()
                self.wfile.write(json.dumps(payload).encode())

            def log_message(self, *_):
                pass

        with tempfile.TemporaryDirectory() as path, http.server.ThreadingHTTPServer(("127.0.0.1", 0), Handler) as server:
            worker = threading.Thread(target=server.serve_forever)
            worker.start()
            cache = Path(path) / "snapshot.json"
            script = Path(path) / "quiet-hours.js"
            script.write_bytes(Path(SCRIPT).read_bytes() + b"""
const untilMorning = native.diagnostics().nextSyncSeconds;
if (untilMorning < 6 * 3600 || untilMorning > 8 * 3600)
    throw Error("Automatic sync should be scheduled for morning");
""")
            env = environment(TZ=f"QHT-{23 - time.gmtime().tm_hour}", CALENDAR_CACHE=str(cache),
                              CALENDAR_TELEMETRY="1",
                              CALENDAR_SYNC_QUIET_HOURS="22:00-07:00", CALENDAR_SYNC_SECONDS="1",
                              CALENDAR_API_URL=f"http://127.0.0.1:{server.server_port}/api/v1/calendar",
                              NO_PROXY="127.0.0.1")
            try:
                with subprocess.Popen(BINARY + ["--headless", str(script)], env=env, text=True,
                                      stdin=subprocess.PIPE, stdout=subprocess.PIPE) as client:
                    def service(commands=""):
                        client.stdin.write(commands + "stats\n")
                        client.stdin.flush()
                        self.assertTrue(client.stdout.readline().startswith("presentations "))

                    try:
                        service()
                        time.sleep(0.25)
                        service()
                        self.assertEqual(requests, [])
                        service(tap(725, 1360))
                        for _ in range(100):
                            if cache.exists():
                                break
                            time.sleep(0.02)
                            service()
                        self.assertEqual(json.loads(cache.read_text()), payload)
                        time.sleep(1.1)
                        service()
                        time.sleep(0.25)
                        service()
                        self.assertCountEqual(requests, ["/api/v1/calendar", "/api/v1/telemetry"])
                    finally:
                        client.communicate("quit\n", timeout=10)
            finally:
                server.shutdown()
                worker.join()

    def test_reports_are_absolute_and_do_not_hold_up_sync(self):
        reports, paths = [], []
        release = threading.Event()
        payload = dict(version=1, timeZone="UTC", today=DATE, start="2026-12-01",
                       end="2027-01-01", generatedAt="2026-12-07T08:00:00Z", occurrences=[])

        class Handler(http.server.BaseHTTPRequestHandler):
            def do_POST(self):
                raw = self.rfile.read(int(self.headers["Content-Length"]))
                reports.append((self.path, self.headers.get("Authorization"), json.loads(raw)))
                if len(reports) == 1:
                    release.wait(timeout=5)
                self.send_response(503)
                self.end_headers()

            def do_GET(self):
                paths.append((self.path, self.headers.get("Authorization")))
                # Allow the concurrent upload to arrive even under emulation.
                for _ in range(100):
                    if len(reports) >= len(paths):
                        break
                    time.sleep(0.01)
                self.send_response(200)
                self.end_headers()
                self.wfile.write(b'{"version":99}' if len(paths) == 2 else json.dumps(payload).encode())

            def log_message(self, *_):
                pass

        with tempfile.TemporaryDirectory() as path, http.server.ThreadingHTTPServer(("127.0.0.1", 0), Handler) as server:
            cache = Path(path) / "snapshot.json"
            netrc = Path(path) / "netrc"
            netrc.write_text("machine 127.0.0.1 login test password secret\n")
            netrc.chmod(0o600)
            env = environment(CALENDAR_CACHE=str(cache), CALENDAR_NETRC=str(netrc), CALENDAR_TELEMETRY="1",
                              CALENDAR_API_URL=f"http://127.0.0.1:{server.server_port}/api/v1/calendar",
                              NO_PROXY="127.0.0.1")
            worker = threading.Thread(target=server.serve_forever)
            worker.start()
            try:
                with subprocess.Popen(BINARY + ["--headless", SCRIPT], env=env, text=True,
                                      stdin=subprocess.PIPE, stdout=subprocess.PIPE) as client:
                    def service(commands=""):
                        client.stdin.write(commands + "advance 20\nstats\n")
                        client.stdin.flush()
                        self.assertTrue(client.stdout.readline().startswith("presentations "))

                    try:
                        service()
                        for _ in range(100):
                            if reports:
                                break
                            time.sleep(0.01)
                        self.assertTrue(reports)
                        deadline = time.monotonic() + 1.5
                        while not cache.exists() and time.monotonic() < deadline:
                            time.sleep(0.01)
                            service()
                        self.assertEqual(json.loads(cache.read_text()), payload)
                        for attempt in (2, 3):
                            for _ in range(100):
                                service(tap(725, 1360))
                                if len(reports) >= attempt:
                                    break
                                time.sleep(0.02)
                            self.assertEqual(len(reports), attempt)
                        self.assertEqual(paths, [("/api/v1/calendar", "Basic dGVzdDpzZWNyZXQ=")] * 3)
                        self.assertEqual(json.loads(cache.read_text()), payload)
                        for i, (url, auth, report) in enumerate(reports):
                            self.assertEqual(url, "/api/v1/telemetry")
                            self.assertEqual(auth, "Basic dGVzdDpzZWNyZXQ=")
                            self.assertEqual(report["seq"], i + 1)
                            self.assertEqual(report["run"], reports[0][2]["run"])
                            self.assertEqual((report["success"], report["failure"]), [(0, 0), (1, 0), (1, 1)][i])
                            self.assertNotIn("percent", report)
                            self.assertNotIn("occurrences", report)
                        self.assertGreater(reports[2][2]["syncMs"], reports[1][2]["syncMs"])
                    finally:
                        client.communicate("quit\n", timeout=10)
            finally:
                release.set()
                server.shutdown()
                worker.join()

    def test_sync_and_offline_restart(self):
        payload = dict(version=1, timeZone="UTC", today=DATE, start="2026-09-01",
                       end="2027-01-01", generatedAt="2026-12-07T08:00:00Z",
                       occurrences=[dict(date="2026-12-08", time="15:40", title="Cached meeting", allDay=False)])
        response_ready = threading.Event()
        served_first = threading.Event()
        served_invalid = threading.Event()

        class Handler(http.server.BaseHTTPRequestHandler):
            def do_GET(self):
                assert self.path == "/api/v1/calendar"
                response_ready.wait(timeout=10)
                first = not served_first.is_set()
                body = json.dumps(payload).encode() if first else b'{"version":99}'
                self.send_response(200)
                self.send_header("Content-Length", str(len(body)))
                self.end_headers()
                self.wfile.write(body)
                (served_first if first else served_invalid).set()

            def log_message(self, *_):
                pass

        with tempfile.TemporaryDirectory() as path:
            cache = Path(path) / "kindle-calendar" / "snapshot.json"
            server = http.server.ThreadingHTTPServer(("127.0.0.1", 0), Handler)
            server_thread = threading.Thread(target=server.serve_forever)
            server_thread.start()
            env = environment(XDG_CACHE_HOME=path, CALENDAR_SYNC_SECONDS="900",
                              CALENDAR_API_URL=f"http://127.0.0.1:{server.server_port}/api/v1/calendar",
                              NO_PROXY="127.0.0.1")
            try:
                with subprocess.Popen(
                    BINARY + ["--headless", SCRIPT], env=env, text=True,
                    stdin=subprocess.PIPE, stdout=subprocess.PIPE
                ) as client:
                    before = Path(path) / "before.pgm"
                    after = Path(path) / "after.pgm"
                    client.stdin.write(tap(300, 75) + tap(945, 1360) + f"shot {before}\n")
                    client.stdin.flush()
                    for _ in range(250):
                        if before.exists():
                            break
                        time.sleep(0.02)
                    self.assertTrue(before.exists(), "navigation should work before the server responds")
                    response_ready.set()
                    for _ in range(250):
                        client.stdin.write("advance 20\n")
                        client.stdin.flush()
                        if cache.exists():
                            break
                        time.sleep(0.02)
                    client.stdin.write(f"shot {after}\nstats\n")
                    client.stdin.flush()
                    self.assertTrue(client.stdout.readline().startswith("presentations "))
                    client.stdin.write(tap(725, 1360))
                    client.stdin.flush()
                    failed = Path(path) / "failed.pgm"
                    online = after.read_bytes()
                    for _ in range(250):
                        client.stdin.write(f"advance 20\nshot {failed}\nstats\n")
                        client.stdin.flush()
                        self.assertTrue(client.stdout.readline().startswith("presentations "))
                        if served_invalid.is_set() and failed.read_bytes() != online:
                            break
                        time.sleep(0.02)
                    self.assertTrue(served_invalid.is_set(), "Sync now should fetch without waiting for the interval")
                    self.assertNotEqual(failed.read_bytes(), online, "invalid response should mark data offline")
                    self.assertEqual(failed.read_bytes()[:1072 * 1250], online[:1072 * 1250])
                    client.communicate("quit\n", timeout=10)
                    self.assertEqual(client.returncode, 0)
                    self.assertEqual(json.loads(cache.read_text()), payload)
                    self.assertNotEqual(before.read_bytes(), online)
                served_first.clear()
                response_ready.clear()
                blocked_cache = Path(path) / "missing-parent" / "snapshot.json"
                unsaved = Path(path) / "unsaved.pgm"
                with subprocess.Popen(
                    BINARY + ["--headless", SCRIPT],
                    env=dict(env, CALENDAR_CACHE=str(blocked_cache)), text=True,
                    stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                ) as client:
                    client.stdin.write(tap(300, 75) + tap(945, 1360) + "stats\n")
                    client.stdin.flush()
                    self.assertTrue(client.stdout.readline().startswith("presentations "))
                    response_ready.set()
                    for _ in range(250):
                        client.stdin.write(f"advance 20\nshot {unsaved}\nstats\n")
                        client.stdin.flush()
                        self.assertTrue(client.stdout.readline().startswith("presentations "))
                        if unsaved.read_bytes()[:1072 * 1250] == online[:1072 * 1250]:
                            break
                        time.sleep(0.02)
                    client.communicate("quit\n", timeout=10)
                    self.assertEqual(client.returncode, 0)
                self.assertTrue(served_first.is_set())
                self.assertFalse(blocked_cache.exists())
                self.assertEqual(unsaved.read_bytes()[:1072 * 1250], online[:1072 * 1250])
                self.assertNotEqual(unsaved.read_bytes(), online, "cache failure needs distinct feedback")
            finally:
                response_ready.set()
                server.shutdown()
                server.server_close()
                server_thread.join()
            offline = subprocess.run(
                BINARY + ["--headless", SCRIPT], env=env, text=True, check=True,
                input=tap(300, 75) + tap(945, 1360) + f"shot {path}/offline.pgm\nquit\n",
                capture_output=True, timeout=15,
            )
            self.assertEqual(json.loads(cache.read_text()), payload)
            cached_day = (Path(path) / "offline.pgm").read_bytes()
            # Title/content rows are identical even though the offline status differs in the footer.
            self.assertEqual(cached_day[:1072 * 1250], after.read_bytes()[:1072 * 1250])


if __name__ == "__main__":
    unittest.main()
