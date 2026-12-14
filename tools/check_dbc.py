"""Checks docs/p914.dbc against lib/p914_can (run by CI).

- The DBC loads with cantools in strict mode (no overlapping signals).
- Every frame is DLC 8 with an 11-bit ID.
- Every frame ID is declared in p914_can.h (directly, or as a per-node base
  + node number for the 0x600/0x680/0x700 ranges).
- The DBC VERSION string matches kProtocolVersion.
"""
import pathlib
import re
import sys

import cantools

ROOT = pathlib.Path(__file__).resolve().parent.parent
DBC = ROOT / "docs" / "p914.dbc"
HEADER = ROOT / "lib" / "p914_can" / "src" / "p914_can.h"
NODE_RANGE = 0x80  # per-node bases span base .. base + 0x7F


def main() -> int:
    errors = []
    db = cantools.database.load_file(str(DBC), strict=True)
    header = HEADER.read_text(encoding="utf-8")

    ids = {int(v, 16): name for name, v in re.findall(
        r"constexpr\s+uint16_t\s+(kId\w+)\s*=\s*(0x[0-9A-Fa-f]+)", header)}
    bases = [i for i, n in ids.items() if n.endswith("Base")]

    version = re.search(r"kProtocolVersion\s*=\s*(\d+)", header)
    dbc_version = re.search(r"(\d+)\s*$", db.version or "")
    if not version or not dbc_version or version.group(1) != dbc_version.group(1):
        errors.append(f"DBC VERSION '{db.version}' does not match kProtocolVersion "
                      f"{version.group(1) if version else '?'}")

    for msg in db.messages:
        if msg.is_extended_frame or msg.frame_id > 0x7FF:
            errors.append(f"{msg.name}: not an 11-bit ID")
        if msg.length != 8:
            errors.append(f"{msg.name}: DLC {msg.length}, expected 8")
        known = msg.frame_id in ids and not ids[msg.frame_id].endswith("Base")
        known = known or any(b < msg.frame_id < b + NODE_RANGE for b in bases)
        if not known:
            errors.append(f"{msg.name}: ID 0x{msg.frame_id:03X} is not in p914_can.h")

    for e in errors:
        print(f"ERROR: {e}")
    print(f"{len(db.messages)} frames checked, {len(errors)} problem(s).")
    return 1 if errors else 0


if __name__ == "__main__":
    sys.exit(main())
