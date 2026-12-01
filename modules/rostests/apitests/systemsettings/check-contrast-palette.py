#!/usr/bin/env python3
"""Check three phase-wrapped palette-probe captures; never changes the desktop."""
import argparse
import re
import sys
from pathlib import Path

NAMES = ("Scrollbar Background ActiveTitle InactiveTitle Menu Window WindowFrame "
         "MenuText WindowText TitleText ActiveBorder InactiveBorder AppWorkSpace "
         "Hilight HilightText ButtonFace ButtonShadow GrayText ButtonText "
         "InactiveTitleText ButtonHilight ButtonDkShadow ButtonLight InfoText "
         "InfoWindow ButtonAlternateFace HotTrackingColor GradientActiveTitle "
         "GradientInactiveTitle MenuHilight MenuBar").split()
PHASES = ("before", "active", "restored")
COLOR = re.compile(r"color index=(\d+) name=(\w+) COLORREF=0x([0-9A-Fa-f]{8}) registry_status=(\d+) type=(\d+) size=(\d+) (utf16=(?:[0-9A-Fa-f]{4}(?:,[0-9A-Fa-f]{4})*)?(?: odd_byte=[0-9A-Fa-f]{2})?|bytes_hex=[0-9A-Fa-f]*)")
SPI = re.compile(r"SPI_GETHIGHCONTRAST success=(\d+) error=(\d+) flags=0x([0-9A-Fa-f]{8})")

class Invalid(ValueError):
    pass

def require(condition, message):
    if not condition:
        raise Invalid(message)

def check(text):
    states = []
    phase = None
    for number, line in enumerate(text.splitlines(), 1):
        if line.startswith("PALETTE_PHASE="):
            name = line.partition("=")[2]
            require(phase is None and len(states) < 3 and name == PHASES[len(states)], f"line {number}: unexpected phase")
            phase = {"name": name, "flags": None, "key": False, "colors": {}}
        elif line.startswith("PALETTE_END="):
            require(phase is not None and line == "PALETTE_END=" + phase["name"], f"line {number}: unexpected end")
            require(phase["flags"] is not None and phase["key"] and len(phase["colors"]) == len(NAMES), f"line {number}: incomplete phase")
            states.append(phase)
            phase = None
        elif phase is not None:
            m = SPI.fullmatch(line)
            c = COLOR.fullmatch(line)
            if m:
                require(phase["flags"] is None and m.group(1) == "1" and m.group(2) == "0", f"line {number}: failed or duplicate SPI")
                phase["flags"] = int(m.group(3), 16)
            elif line == "Colors key_status=0":
                require(not phase["key"], f"line {number}: duplicate key")
                phase["key"] = True
            elif c:
                idx, name, color, status, typ, size, value = c.groups()
                idx, typ, size = int(idx), int(typ), int(size)
                require(idx < len(NAMES) and name == NAMES[idx] and idx not in phase["colors"], f"line {number}: invalid or duplicate color")
                require(status == "0", f"line {number}: registry read failed")
                if value.startswith("utf16="):
                    require(typ in (1, 2, 7), f"line {number}: invalid string type")
                    parts = value[6:].split(" odd_byte=")
                    units = parts[0].split(",") if parts[0] else []
                    data = b"".join(int(u, 16).to_bytes(2, "little") for u in units)
                    if len(parts) == 2:
                        data += bytes.fromhex(parts[1])
                else:
                    require(typ not in (1, 2, 7), f"line {number}: invalid binary type")
                    try:
                        data = bytes.fromhex(value[len("bytes_hex="):])
                    except ValueError as exc:
                        raise Invalid(f"line {number}: malformed bytes") from exc
                require(len(data) == size, f"line {number}: size mismatch")
                phase["colors"][idx] = (int(color, 16), typ, data)
            elif (line.startswith("SHA256 hash of ") and line.endswith(":")) or re.fullmatch(r"[0-9A-Fa-f]{64}", line) or line.rstrip(".") == "CertUtil: -hashfile command completed successfully":
                pass  # Optional capture metadata; not evidence of binary identity.
            else:
                raise Invalid(f"line {number}: unexpected output")
        else:
            raise Invalid(f"line {number}: output outside phase")
    require(phase is None and len(states) == 3, "missing or unterminated phase")
    before, active, restored = states
    require(not (before["flags"] & 1) and (active["flags"] & 1) and not (restored["flags"] & 1), "contrast flags do not show off/on/off")
    for i in range(len(NAMES)):
        require(before["colors"][i] == restored["colors"][i], f"{NAMES[i]} did not restore")
    live_changed = sum(before["colors"][i][0] != active["colors"][i][0] for i in range(len(NAMES)))
    registry_changed = sum(before["colors"][i][1:] != active["colors"][i][1:] for i in range(len(NAMES)))
    require(live_changed > 0 and registry_changed > 0, "active palette did not change both live and registry colors")
    return live_changed, registry_changed

def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("capture", type=Path, help="UTF-8/ASCII phase-wrapped raw output")
    args = parser.parse_args()
    try:
        live, registry = check(args.capture.read_text(encoding="utf-8"))
    except (OSError, UnicodeError, Invalid) as exc:
        print(f"FAIL: {exc}", file=sys.stderr)
        return 1
    print(f"PASS: 31 live and registry colors restored; active changed {live} live and {registry} registry colors; contrast off/on/off")
    return 0

if __name__ == "__main__":
    sys.exit(main())
