from pathlib import Path
import re
import sys

report = Path(sys.argv[1]).read_text()
records = re.findall(r"^char hkl=([0-9A-F]{8}) char=([0-9A-F]{4}) count=(\d+)$",
                     report, re.MULTILINE)
if len(records) != 3:
    raise SystemExit(f"Expected three character records, got {len(records)}")

layouts, characters, counts = zip(*records)
if (characters != ("0040", "0022", "0040") or counts != ("1", "2", "3")
        or layouts[0] == layouts[1] or layouts[0] != layouts[2]):
    raise SystemExit(f"US, UK, US sequence did not match: {records}")

print("US, UK, US characters and layouts matched")
