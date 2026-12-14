#!/usr/bin/env python3
"""Copy the monitor's readings from Adafruit IO into a CSV file on this computer.

Usage:  python3 tools/aio_pull.py            (from the project folder)

- Reads AIO_USERNAME and AIO_KEY from secrets.h, so the key lives in one place.
- Writes data/readings.csv (git-ignored): one row per reading, with all five feeds
  side by side. Each run only downloads readings newer than the last row in the file,
  so it's safe to run as often as you like.
- Adafruit IO's free tier keeps data for 30 days, so run this at least every few weeks
  (or schedule it) to keep a complete history.
"""

import csv
import json
import re
import sys
import urllib.parse
import urllib.request
from datetime import datetime, timedelta, timezone
from pathlib import Path

PROJECT = Path(__file__).resolve().parent.parent
SECRETS = PROJECT / "secrets.h"
OUT = PROJECT / "data" / "readings.csv"
GROUP = "adanet"
FEEDS = ["co2", "temperature", "humidity", "pressure", "battery"]
PAGE = 1000  # most rows Adafruit IO returns per request
COLUMNS = ["time_utc", "time_local"] + FEEDS


def read_secret(name):
    match = re.search(rf'^#define {name} "([^"]*)"', SECRETS.read_text(), re.M)
    if not match:
        sys.exit(f"{name} not found in {SECRETS}")
    return match.group(1)


def fetch(user, key, feed, start):
    """All points of one feed created after `start` (UTC datetime or None), oldest first."""
    points = []
    end = None
    while True:
        params = {"limit": PAGE}
        if start:
            params["start_time"] = start.strftime("%Y-%m-%dT%H:%M:%SZ")
        if end:
            params["end_time"] = end
        url = (f"https://io.adafruit.com/api/v2/{user}/feeds/{GROUP}.{feed}/data?"
               + urllib.parse.urlencode(params))
        req = urllib.request.Request(url, headers={"X-AIO-Key": key})
        with urllib.request.urlopen(req, timeout=30) as resp:
            page = json.load(resp)  # newest first
        points += page
        if len(page) < PAGE:
            break
        end = page[-1]["created_at"]  # next page: everything before the oldest so far
    # pages overlap by one point at each boundary; dedupe by time
    return sorted({p["created_at"]: p for p in points}.values(), key=lambda p: p["created_at"])


def main():
    user, key = read_secret("AIO_USERNAME"), read_secret("AIO_KEY")

    rows = {}
    if OUT.exists():
        with OUT.open(newline="") as f:
            rows = {r["time_utc"]: r for r in csv.DictReader(f)}
    # re-fetch the last hour too, in case a feed's upload was still catching up last time
    start = None
    if rows:
        start = datetime.strptime(max(rows), "%Y-%m-%dT%H:%M:%SZ").replace(tzinfo=timezone.utc)
        start -= timedelta(hours=1)

    before = len(rows)
    for feed in FEEDS:
        for p in fetch(user, key, feed, start):
            t = p["created_at"]
            row = rows.setdefault(t, {"time_utc": t})
            row[feed] = p["value"]

    for t, row in rows.items():
        local = datetime.strptime(t, "%Y-%m-%dT%H:%M:%SZ").replace(tzinfo=timezone.utc).astimezone()
        row["time_local"] = local.strftime("%Y-%m-%d %H:%M:%S")

    OUT.parent.mkdir(exist_ok=True)
    tmp = OUT.with_suffix(".tmp")
    with tmp.open("w", newline="") as f:
        writer = csv.DictWriter(f, fieldnames=COLUMNS)
        writer.writeheader()
        for t in sorted(rows):
            writer.writerow({c: rows[t].get(c, "") for c in COLUMNS})
    tmp.replace(OUT)  # never leave a half-written file

    newest = rows[max(rows)]["time_local"] if rows else "none"
    print(f"{datetime.now():%Y-%m-%d %H:%M} {len(rows) - before} new readings, {len(rows)} total, newest {newest} -> {OUT}")


if __name__ == "__main__":
    main()
