#!/usr/bin/env python3
"""
delete_sensor_messages.py — bulk-delete all measurements/alerts of a sensor
on the EnviServer API (v2.0.3, AWS API Gateway + Lambda).

DRY-RUN by default — it only shows what WOULD be deleted.
Pass --execute to actually delete.

Usage:
  export ENVISERVER_USERNAME='my_team'
  export ENVISERVER_PASSWORD='secret'
  python delete_sensor_messages.py "wrong-sensor-name"                 # dry run
  python delete_sensor_messages.py "wrong-sensor-name" --execute       # really delete
  python delete_sensor_messages.py <sensorUUID> --execute --types measurements
  python delete_sensor_messages.py "bad-sensor" --execute --limit 3    # trial run on 3 items

Password can also be entered interactively if ENVISERVER_PASSWORD is unset.
If you already have a JWT, pass --token instead of username/password.
"""

import argparse
import getpass
import os
import sys
import time
import uuid as uuidlib

from urllib.parse import quote  # add near the other imports
import requests

# ---------------------------------------------------------------------------
BASE_URL = "https://hvow92zgo5.execute-api.eu-central-1.amazonaws.com/enviserver"

LOGIN_URL        = BASE_URL + "/api/auth/login"
SENSORS_URL      = BASE_URL + "/api/sensors"
SENSOR_URL       = BASE_URL + "/api/sensors/{sensorUUID}"
MEASUREMENTS_URL = BASE_URL + "/api/measurements/{sensorUUID}"
ALERTS_URL       = BASE_URL + "/api/alerts/{sensorUUID}"

REQUEST_TIMEOUT = 30
RETRIES = 3

# Allowed characters in an ISO-8601 timestamp; anything else is refused
# rather than risk corrupting the query string.
_TS_ALLOWED = set("0123456789-.:TZ+")
# ---------------------------------------------------------------------------


def build_session(token: str) -> requests.Session:
    s = requests.Session()
    s.headers.update({"Authorization": f"Bearer {token}", "Accept": "application/json"})
    return s


def request(sess, method, url, **kwargs):
    """Request with retry on 5xx / network errors."""
    for attempt in range(1, RETRIES + 1):
        try:
            resp = sess.request(method, url, timeout=REQUEST_TIMEOUT, **kwargs)
            if resp.status_code >= 500:
                raise requests.HTTPError(f"HTTP {resp.status_code}")
            return resp
        except requests.RequestException as e:
            if attempt == RETRIES:
                raise
            wait = 2 ** attempt
            print(f"  ! {method} {url} failed ({e}), retry {attempt}/{RETRIES-1} in {wait}s ...")
            time.sleep(wait)


def login(args) -> str:
    if args.token:
        return args.token
    username = args.username or os.environ.get("ENVISERVER_USERNAME") or input("Team username: ")
    password = os.environ.get("ENVISERVER_PASSWORD") or getpass.getpass("Password: ")
    resp = request(requests, "POST", LOGIN_URL, json={"username": username, "password": password})
    if resp.status_code != 200:
        sys.exit(f"Login failed: HTTP {resp.status_code} {resp.text[:200]}")
    token = resp.json().get("token")
    if not token:
        sys.exit("Login response contained no token.")
    print(f"Logged in as '{username}' (token valid 24 h).")
    return token


def resolve_sensor(sess, name_or_uuid: str):
    """Return (sensorUUID, sensorName). Accepts a UUID directly or a sensor name."""
    if looks_like_uuid(name_or_uuid):
        r = request(sess, "GET", SENSORS_URL)
        r.raise_for_status()
        for s in r.json():
            if s["sensorUUID"] == name_or_uuid:
                return s["sensorUUID"], s["name"]
        sys.exit(f"No sensor with UUID {name_or_uuid} visible to your team.")

    r = request(sess, "GET", SENSORS_URL)
    r.raise_for_status()
    matches = [s for s in r.json() if s.get("name") == name_or_uuid]
    if not matches:
        names = ", ".join(sorted({s.get("name", "?") for s in r.json()}))
        sys.exit(f"No sensor named '{name_or_uuid}'. Available: {names}")
    if len(matches) > 1:
        detail = ", ".join(f"{m['sensorUUID']} ({m.get('sensorType')}, team {m.get('teamUUID')})" for m in matches)
        sys.exit(f"Ambiguous name '{name_or_uuid}' — {len(matches)} sensors share it: {detail}\n"
                 f"Rerun with the UUID instead.")
    return matches[0]["sensorUUID"], matches[0]["name"]


def looks_like_uuid(value: str) -> bool:
    try:
        uuidlib.UUID(value)
        return True
    except ValueError:
        return False


def collect_timestamps(sess, sensor_uuid: str, kind: str, page_size: int):
    """Page through all items of one sensor; returns list of timestamps."""
    url = MEASUREMENTS_URL.format(sensorUUID=sensor_uuid) if kind == "measurements" \
        else ALERTS_URL.format(sensorUUID=sensor_uuid)
    timestamps, token = [], None
    while True:
        params = {"limit": page_size}
        if token:
            params["nextPageToken"] = token
        r = request(sess, "GET", url, params=params)
        if r.status_code == 404:
            return []
        r.raise_for_status()
        data = r.json()
        items = data.get("data") or []
        timestamps.extend(i["timestamp"] for i in items if i.get("timestamp"))
        token = data.get("nextPageToken")
        if not token:
            return timestamps


def delete_all(sess, sensor_uuid: str, kind: str, timestamps, delay: float):
    url = MEASUREMENTS_URL.format(sensorUUID=sensor_uuid) if kind == "measurements" \
        else ALERTS_URL.format(sensorUUID=sensor_uuid)
    ok = gone = failed = 0
    for ts in timestamps:
        # Send the timestamp verbatim: the backend reads the raw query string
        # and does NOT url-decode it, so requests' params= encoding
        # (':' -> '%3A') breaks it. Guard against unsafe characters instead.
        bad = set(ts) - _TS_ALLOWED
        if bad:
            failed += 1
            print(f"  ! Skipping {kind} @{ts}: unexpected characters {bad}")
            continue
        r = request(sess, "DELETE", f"{url}?timestamp={ts}")
        if r.status_code in (200, 204):
            ok += 1
        elif r.status_code == 404:
            gone += 1  # already deleted
        else:
            failed += 1
            print(f"  ! HTTP {r.status_code} deleting {kind} @{ts}: {r.text[:150]}")
        if delay:
            time.sleep(delay)
    return ok, gone, failed


# add the function:
def delete_sensor(sess, sensor_uuid: str, name: str):
    r = request(sess, "DELETE", SENSOR_URL.format(sensorUUID=sensor_uuid))
    if r.status_code in (200, 204):
        print(f"Sensor '{name}' ({sensor_uuid}) deleted.")
    else:
        print(f"! HTTP {r.status_code} deleting sensor: {r.text[:150]}")


def main():
    p = argparse.ArgumentParser(description="Delete all messages (measurements/alerts) of a sensor.")
    p.add_argument("sensors", nargs="+", help="sensor name or sensorUUID")
    p.add_argument("--execute", action="store_true", help="actually delete (default: dry run)")
    p.add_argument("--yes", action="store_true", help="skip the DELETE confirmation prompt")
    p.add_argument("--types", default="measurements,alerts",
                   help="comma list: measurements, alerts (default: both)")
    p.add_argument("--limit", type=int, help="delete at most N items per sensor per type (safety cap)")
    p.add_argument("--page-size", type=int, default=50, help="items per listing page (default 50)")
    p.add_argument("--delay", type=float, default=0.05, help="seconds between delete calls")
    p.add_argument("--username"); p.add_argument("--password"); p.add_argument("--token")
    # in main(), add the argument:
    p.add_argument("--delete-sensor", action="store_true",
                   help="after deleting messages, also DELETE the sensor itself")
    args = p.parse_args()
    kinds = [t.strip() for t in args.types.split(",") if t.strip()]

    sess = build_session(login(args))

    # 1) Plan: resolve sensors and count items (collection happens BEFORE any delete)
    plan = []
    for sensor_ref in args.sensors:
        sensor_uuid, name = resolve_sensor(sess, sensor_ref)
        print(f"Resolved '{sensor_ref}' -> {name} ({sensor_uuid})")
        entry = {"uuid": sensor_uuid, "name": name}
        for kind in kinds:
            ts = collect_timestamps(sess, sensor_uuid, kind, args.page_size)
            if args.limit:
                ts = ts[: args.limit]
            entry[kind] = ts
        plan.append(entry)

    # 2) Show plan
    total = 0
    print("\n=== Plan ===")
    for e in plan:
        for kind in kinds:
            ts = e[kind]
            total += len(ts)
            sample = ", ".join(ts[:3]) + (" ..." if len(ts) > 3 else "")
            print(f"{e['name']}: {len(ts):5d} {kind:<12} (dry run)" if not args.execute
                  else f"{e['name']}: {len(ts):5d} {kind:<12} to DELETE   e.g. [{sample}]")
    if total == 0:
        print("Nothing to delete.")
        # and at the end of the --execute block in main():
        if args.delete_sensor:
            for e in plan:
                delete_sensor(sess, e["uuid"], e["name"])
        return

    # 3) Confirm
    if args.execute and not args.yes:
        if input(f"\nDelete {total} item(s) PERMANENTLY? Type 'DELETE' to confirm: ").strip() != "DELETE":
            print("Aborted.")
            return

    # 4) Execute
    deleted = already_gone = failed = 0
    if args.execute:
        for e in plan:
            for kind in kinds:
                ok, gone, bad = delete_all(sess, e["uuid"], kind, e[kind], args.delay)
                deleted += ok; already_gone += gone; failed += bad
        print(f"\n=== Done: deleted {deleted}, already gone {already_gone}, failed {failed} ===")
        # and at the end of the --execute block in main():
        if args.delete_sensor:
            for e in plan:
                delete_sensor(sess, e["uuid"], e["name"])
    else:
        print(f"\n=== Dry run: would delete {total} item(s). Rerun with --execute to apply. ===")
        print("Note: new messages arriving after this listing are not included — re-run afterwards if sensors are still sending to the wrong name.")
 

if __name__ == "__main__":
    main()
