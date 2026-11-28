#!/usr/bin/env python3
"""Analyze Node-RED's plant_t24_reliability.csv for the CS147 72-hour Reliability Report.

Usage:
  python tools/analyze_72h.py plant_t24_reliability.csv --period 60 --measured-ma 75
"""
import argparse
import csv
from datetime import datetime


def parse_iso(ts):
    return datetime.fromisoformat(ts.replace("Z", "+00:00"))


def main():
    ap = argparse.ArgumentParser(description="Summarize 72-hour plant monitor reliability CSV.")
    ap.add_argument("csv_path", help="Path to plant_t24_reliability.csv")
    ap.add_argument("--period", type=int, default=60, help="Expected publish period in seconds (default: 60)")
    ap.add_argument("--measured-ma", type=float, default=None, help="Measured average current in mA (from USB meter)")
    ap.add_argument("--predicted-ma", type=float, default=70.0, help="Progress Report predicted current in mA (default: 70)")
    args = ap.parse_args()

    rows = []
    with open(args.csv_path, newline="", encoding="utf-8") as f:
        reader = csv.DictReader(f)
        for row in reader:
            if not row.get("received_iso") or row["received_iso"] == "received_iso":
                continue
            try:
                row["_dt"] = parse_iso(row["received_iso"])
                row["_boot"] = int(row["boot_count"])
                row["_seq"] = int(row["seq"])
                rows.append(row)
            except (ValueError, KeyError):
                continue

    if not rows:
        print("No valid telemetry rows found.")
        return

    rows.sort(key=lambda r: r["_dt"])
    start_dt = rows[0]["_dt"]
    end_dt = rows[-1]["_dt"]
    span_s = (end_dt - start_dt).total_seconds()
    span_h = span_s / 3600.0
    expected = int(span_s // args.period) + 1
    received = len(rows)
    buffered = sum(1 for r in rows if str(r.get("buffered", "")).lower() == "true")

    gaps = []
    reboots = []
    prev = None
    for r in rows:
        if prev is not None:
            dt_gap = (r["_dt"] - prev["_dt"]).total_seconds()
            if r["_boot"] != prev["_boot"]:
                reboots.append((prev["_dt"], r["_dt"], prev["_boot"], r["_boot"], r.get("reset_reason", "")))
            elif r["_seq"] > prev["_seq"] + 1:
                missing = r["_seq"] - prev["_seq"] - 1
                gaps.append((prev["_dt"], r["_dt"], dt_gap, prev["_seq"] + 1, r["_seq"] - 1, missing, "seq_gap"))
            elif dt_gap > args.period * 2.5:
                gaps.append((prev["_dt"], r["_dt"], dt_gap, prev["_seq"], r["_seq"], 0, "delayed_or_buffered"))
        prev = r

    def stats(key):
        vals = []
        for r in rows:
            try:
                if r.get(key) not in (None, "", "null"):
                    vals.append(float(r[key]))
            except ValueError:
                pass
        if not vals:
            return "n/a"
        return f"min={min(vals):.1f}, max={max(vals):.1f}, avg={sum(vals)/len(vals):.1f}"

    print("=== Team 24 72-Hour Reliability Summary ===")
    print(f"Start (UTC)       : {start_dt.isoformat()}")
    print(f"End   (UTC)       : {end_dt.isoformat()}")
    print(f"Elapsed duration  : {span_h:.2f} hours ({span_s:.0f} s)")
    print(f"Messages received : {received} (of {expected} expected -> {100.0 * received / expected:.2f}%)")
    print(f"Buffered & synced : {buffered} messages recovered from offline RAM queue")
    print(f"Reboots observed  : {len(reboots)}")
    print(f"Gaps observed     : {len(gaps)}")
    print(f"Moisture (%)      : {stats('moisture_pct')}")
    print(f"Temperature (C)   : {stats('temp_c')}")
    print(f"Ambient light (lx): {stats('light_lux')}")
    print(f"Wi-Fi RSSI (dBm)  : {stats('rssi')}")

    if reboots:
        print("\n--- Reboots ---")
        for t0, t1, b0, b1, reason in reboots:
            print(f"  {t0.isoformat()} -> {t1.isoformat()} | boot {b0}->{b1} | reason={reason}")

    if gaps:
        print("\n--- Gaps / Delays ---")
        for t0, t1, dur, s0, s1, miss, kind in gaps:
            print(f"  {t0.isoformat()} -> {t1.isoformat()} | {dur:.0f}s | seq {s0}-{s1} ({miss} missing) | {kind}")

    if args.measured_ma is not None:
        # 10,000 mAh power bank @ 3.7 V -> 5 V at 85% boost efficiency = 6,290 mAh effective
        pred_h = 6290.0 / args.predicted_ma
        meas_h = 6290.0 / args.measured_ma
        print("\n--- Power Comparison (10,000 mAh Power Bank) ---")
        print(f"Predicted: {args.predicted_ma:.1f} mA -> {pred_h:.1f} h ({pred_h/24:.2f} days)")
        print(f"Measured : {args.measured_ma:.1f} mA -> {meas_h:.1f} h ({meas_h/24:.2f} days)")


if __name__ == "__main__":
    main()
