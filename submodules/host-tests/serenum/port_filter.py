# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Check the serial enumerator registration in the COM port filter sections
# COPYRIGHT:   Copyright 2026 LiberNT

"""Follow the model and AddFilter references in the LiberNT port INF."""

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


def upper_filters(inf, section):
    for line in inf.get(section + ".filters", []):
        key, _, value = line.partition("=")
        if key.strip() != "addfilter":
            continue
        service, _, settings = fields(value)
        for setting in inf[settings]:
            name, _, position = setting.partition("=")
            if name.strip() == "filterposition" and position.strip() == "upper":
                yield service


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
        if list(upper_filters(inf, section)).count("serenum") != 1:
            sys.exit(f"{section}: expected one upper filter declaration for serenum")
        found.update(matches)
    if found != ports:
        sys.exit(f"Missing COM port models: {ports - found}")


if __name__ == "__main__":
    check(Path(sys.argv[1]))
