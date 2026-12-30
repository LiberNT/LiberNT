#!/usr/bin/env python3
# PROJECT:     LiberNT HTML document
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Compares the failing checks of two JS gate outputs: a failure whose message changed must pair
#              with exactly one old failure of the same check, so that renamed failures are not new ones
# COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
#
# Usage: pairmap.py <old gate.out> <new gate.out>

import collections
import re
import sys

old = collections.Counter(l for l in open(sys.argv[1], encoding="utf-8").read().split("\n") if l.startswith("FAIL "))
cur = collections.Counter(l for l in open(sys.argv[2], encoding="utf-8").read().split("\n") if l.startswith("FAIL "))
new = cur - old
gone = old - cur


def key(l):
    cfg, msg = l[5:].split("\t", 1)
    m = re.match(r"(.*?:[^:]+: .*?(=|unexpected) )", msg)
    return cfg, (m.group(1) if m else msg)


pool = collections.defaultdict(list)
for l in gone.elements():
    pool[key(l)].append(l)
paired = collections.Counter()
unpaired = []
for l in sorted(new.elements()):
    k = key(l)
    if pool[k]:
        o = pool[k].pop()
        paired[k[0]] += 1
        print("PAIR %s\n   new: %s\n   old: %s" % (k[0], l[5:].split("\t", 1)[1], o[5:].split("\t", 1)[1]))
    else:
        unpaired.append(l)
print("\nper config:", dict(paired))
print("unpaired:", len(unpaired))
for l in unpaired:
    print("  " + l)
