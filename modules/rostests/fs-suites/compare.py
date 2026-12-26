"""Compare individual filesystem checks across two report.json files."""
import argparse
import json
from pathlib import Path


def flatten(report):
    rows = {}
    for key, item in report["cases"].items():
        rows[key] = item["status"]
        for n, status in item.get("checks", {}).items():
            rows[f"{key}/{n}"] = status
    return rows


def compare(left, right):
    if left["hashes"] != right["hashes"]:
        raise ValueError("Different test packages")
    if left["filesystem"] != right["filesystem"]:
        raise ValueError("Different filesystems")
    a, b = flatten(left), flatten(right)
    for key in sorted(a.keys() | b.keys()):
        ref, actual = a.get(key, "missing"), b.get(key, "missing")
        if ref == actual == "pass":
            continue
        if ref == actual == "fail":
            label = "shared-failure"
        elif ref == "pass" and actual == "fail":
            label = "regression"
        elif ref == "fail" and actual == "pass":
            label = "improvement"
        else:
            label = "review"
        yield key, ref, actual, label


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("reports", type=Path, nargs=2)
    inputs = [json.loads(path.read_text()) for path in parser.parse_args().reports]
    print("case\treference\tcandidate\tclassification")
    for row in compare(*inputs):
        print(*row, sep="\t")
