"""Evaluate the dashboard's actual PromQL with synthetic one-minute scrapes."""
import json
from pathlib import Path
import subprocess
import tempfile

dashboard = json.loads(Path(__file__).with_name("kindle-calendar.json").read_text())
expressions = {}
for panel in dashboard["panels"]:
    query = panel["targets"][0]["expr"].replace("$instance", "test").replace("$window", "24h")
    subprocess.run(["promtool", "--experimental", "promql", "format", query],
                   stdout=subprocess.DEVNULL, check=True)
    expressions[panel["title"]] = query


def scenario(name, *, sparse=False, stale=False, interrupted=False, charging=False, flat=False, expected=False):
    # A full day of scrapes with the previous evening and this morning on
    # either side of nine hours of quiet time. Only reports advance seen.
    seen, percent = [], []
    for minute in range(1441):
        if minute == 0 or (minute % 15 == 0 and minute < 900 and not sparse) or (minute == 1440 and not stale):
            last = minute * 60
        seen.append(last)
        percent.append(80 if flat or last < 45000 else 70)

    def series(key, values):
        return {"series": 'kindle_' + key + '{instance="test"}', "values": " ".join(map(str, values))}

    return {
        "name": name, "interval": "1m",
        "input_series": [
            series("last_seen_timestamp_seconds", seen),
            series("battery_percent", percent),
            series("discharge_start_timestamp_seconds", [0] * 1440 + ["stale" if charging else 86400 if interrupted else 0]),
        ],
        "promql_expr_test": [
            {"expr": expressions[title], "eval_time": "24h", "exp_samples":
                [{"labels": '{instance="test"}', "value": value}] if expected else []}
            for title, value in [("Discharge per day", 10), ("Estimated life left", 7)]
        ],
    }


tests = [
    scenario("morning after quiet hours", expected=True),
    scenario("repeated scrapes of two reports", sparse=True),
    scenario("still quiet or stale", stale=True),
    scenario("charging right now", charging=True),
    scenario("charging or restart broke discharge", interrupted=True),
    scenario("insufficient drop", flat=True),
]
# Reset both counters halfway through. A raw endpoint subtraction would
# give a different sleep fraction because the initial totals predate this day.
tests.append({
    "name": "process restart",
    "interval": "1m",
    "input_series": [
        {"series": 'kindle_last_seen_timestamp_seconds{instance="test"}', "values": "0+60x1440"},
        {"series": 'kindle_asleep_seconds_total{instance="test"}', "values": "1000+45x719 0+45x720"},
        {"series": 'kindle_awake_seconds_total{instance="test"}', "values": "1000+15x719 0+15x720"},
    ],
    "promql_expr_test": [{
        "expr": expressions["Time asleep · $window"], "eval_time": "24h",
        "exp_samples": [{"labels": '{instance="test"}', "value": 75}],
    }],
})

with tempfile.TemporaryDirectory() as directory:
    path = Path(directory) / "tests.yml"
    path.write_text(json.dumps({"tests": tests}))
    subprocess.run(["promtool", "test", "rules", str(path)], check=True)
