# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Check the serial enumerator registration on COM port hardware keys
# COPYRIGHT:   Copyright 2026 LiberNT

"""Follow the model and AddReg references in the LiberNT port INF."""

import csv
import sys
from pathlib import Path


def sections(path):
    result = {}
    current = []
    for line in path.read_text(encoding="utf-8-sig").splitlines():
        line = line.partition(";")[0].strip().lower()
        if line.startswith("[") and line.endswith("]"):
            current = result.setdefault(line[1:-1], [])
        elif line:
            current.append(line)
    return result


def fields(line):
    return next(csv.reader([line], skipinitialspace=True))


def filters(inf, section):
    values = []
    for line in inf.get(section, []):
        key, _, value = line.partition("=")
        if key.strip() != "addreg":
            continue
        for name in fields(value):
            for entry in inf[name.strip()]:
                row = fields(entry)
                if row[:3] == ["hkr", "", "upperfilters"] and int(row[3], 0) == 0x00010000:
                    values.extend(row[4:])
    return values


def check(path):
    inf = sections(path)
    ports = {"*pnp0500", "*pnp0501", r"pci\cc_070002"}
    found = set()
    for model in inf["stdmfg"]:
        install, *ids = fields(model.split("=", 1)[1])
        matches = ports.intersection(ids)
        if not matches:
            continue
        section = install + ".nt"
        if filters(inf, section + ".hw").count("serenum") != 1 or "serenum" in filters(inf, section):
            sys.exit(f"{section}: expected one serenum entry on the hardware key only")
        found.update(matches)
    if found != ports:
        sys.exit(f"Missing COM port models: {ports - found}")


if __name__ == "__main__":
    check(Path(sys.argv[1]))
