"""Verify cached file replacement and the no-replace control."""
from pathlib import Path

source, target = Path("source"), Path("destination")
for iteration in range(32):
    before = bytes([iteration]) * 65536
    after = bytes([iteration + 1]) * 32768
    target.write_bytes(before)
    source.write_bytes(after)
    try:
        source.rename(target)
    except FileExistsError:
        pass
    else:
        raise AssertionError("Rename unexpectedly replaced the destination")
    if source.read_bytes() != after or target.read_bytes() != before:
        raise AssertionError("Collision changed file contents")
    source.replace(target)
    if source.exists() or target.read_bytes() != after:
        raise AssertionError("Replacement did not preserve the source contents")
    target.unlink()
    if target.exists():
        raise AssertionError("Destination remains after deletion")
print("REPLACE OK")
