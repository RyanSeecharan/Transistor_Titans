"""Verify CRC-16/CCITT-FALSE on device CSV, JSON Lines, or PuTTY captures.

Usage: python tools/verify_crc.py D03S001.CSV D03S001.JSN
       python tools/verify_crc.py --capture putty.txt
Optional cross-format check compares all records by (device, session, sequence).
"""
from pathlib import Path
import argparse
import binascii
import json
import sys
from decimal import Decimal

KEYS = ("device", "session", "sequence", "utc", "elapsed_ms", "bpm",
        "pnn50", "flags", "alarm")
HEADER = ",".join((*KEYS, "crc"))


def decimal_value(value):
    return "NA" if value is None else f"{Decimal(str(value)):.1f}"


def parse_record(line):
    if line.startswith("{"):
        obj = json.loads(line)
        fields = [decimal_value(obj[k]) if k in ("bpm", "pnn50") else str(obj[k])
                  for k in KEYS]
        checksum = obj["crc"]
    else:
        fields = line.split(",")
        if len(fields) != 10:
            raise ValueError("expected 10 CSV fields")
        checksum = fields.pop()
    if len(checksum) != 4:
        raise ValueError("CRC must be 4 hex digits")
    canonical = ",".join(fields)
    expected = binascii.crc_hqx(canonical.encode("ascii"), 0xFFFF)
    if int(checksum, 16) != expected:
        raise ValueError(f"CRC mismatch: received {checksum}, expected {expected:04X}")
    key = tuple(int(fields[i]) for i in (0, 1, 2))
    return key, canonical


def scan(path, capture):
    good = {}
    bad = 0
    gaps = 0
    previous = {}
    with path.open("r", encoding="utf-8-sig", errors="strict") as source:
        for n, raw in enumerate(source, 1):
            line = raw.strip()
            if capture:
                if " | LIVE " in line:
                    line = line.split(" | LIVE ", 1)[1]
                elif not (line.startswith("{") or (line and line[0].isdigit() and "," in line)):
                    continue
            if not line or line == HEADER:
                continue
            try:
                if not raw.endswith("\n"):
                    raise ValueError("incomplete unterminated record")
                key, value = parse_record(line)
                if key in good:
                    raise ValueError(f"duplicate record {key}")
                stream = key[:2]
                if stream in previous:
                    delta = key[2] - previous[stream]
                    if delta <= 0:
                        raise ValueError("out-of-order sequence")
                    if delta > 1:
                        gaps += 1
                previous[stream] = key[2]
                good[key] = value
            except (ValueError, KeyError, TypeError, ArithmeticError) as error:
                print(f"{path}:{n}: INVALID: {error}")
                bad += 1
    print(f"{path}: valid={len(good)} invalid={bad} sequence_jumps={gaps}")
    if gaps:
        print("  Sequence jumps are expected when the logging interval exceeds 1 s.")
    if not good:
        print("  No verified records.")
    return good, bad


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("files", nargs="+", type=Path)
    parser.add_argument("--capture", action="store_true",
                        help="ignore non-record PuTTY output, extract LIVE and DUMP lines")
    args = parser.parse_args()
    results = [scan(path, args.capture) for path in args.files]
    ok = all(count == 0 and len(records) > 0 for records, count in results)
    if len(results) > 1:
        first = results[0][0]
        for path, (records, _) in zip(args.files[1:], results[1:]):
            missing = len(first.keys() - records.keys())
            extra = len(records.keys() - first.keys())
            mismatched = sum(first[k] != records[k] for k in first.keys() & records.keys())
            print(f"Cross-check {args.files[0]} vs {path}: missing={missing}, extra={extra}, mismatched={mismatched}")
            ok = ok and not (missing or extra or mismatched)
    print("PASS" if ok else "FAIL")
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
