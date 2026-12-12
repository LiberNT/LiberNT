# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Verify persisted NTFS file contents across resize, rename and disk exhaustion
# COPYRIGHT:   Copyright 2026 xor2003 <xor2003@users.noreply.github.com>
import argparse
import hashlib
import random
import shutil
import subprocess
import tempfile
from pathlib import Path

def run(tool, directory):
    image = directory / "test.ntfs"
    image.touch(exist_ok=False)
    independent_reader = shutil.which("ntfscat")

    def read_file(name):
        if independent_reader:
            return subprocess.check_output([independent_reader, image, "/" + name])
        return subprocess.check_output([tool, "--cat", image, "/" + name])

    def operate(action, *args):
        subprocess.run([tool, action, image, *map(str, args)], check=True, stdout=subprocess.DEVNULL)
    operate("--format", 131072, 0, 8, "DURABILITY")
    expected = {}
    random_data = random.Random(1935)
    checks = 0
    def verify():
        nonlocal checks
        for name, data in expected.items():
            observed = read_file(name)
            if observed != data:
                raise RuntimeError(f"{name}: expected {len(data)} bytes, got {len(observed)}, "
                                   f"expected SHA256 {hashlib.sha256(data).hexdigest()}, "
                                   f"observed {hashlib.sha256(observed).hexdigest()}")
            checks += 1
    def write(name, offset, data):
        source = directory / "source"
        source.write_bytes(data)
        operate("--write", "/" + name, offset, source)
        buf = expected[name]
        buf.extend(bytes(max(0, offset + len(data) - len(buf))))
        buf[offset:offset + len(data)] = data
    for name, size in [("guard.bin", 1024 * 1024), ("state.bin", 128), ("next.bin", 8193)]:
        operate("--create-file", "/" + name)
        expected[name] = bytearray()
        write(name, 0, random_data.randbytes(size))
        verify()
    name = "state.bin"
    for offset, size in [(127, 491), (510, 73), (4093, 11), (4095, 65539), (89, 257)]:
        write(name, offset, random_data.randbytes(size))
        verify()
    for size in [4097, 94, 8193, 0, 4095]:
        operate("--truncate", "/" + name, size)
        del expected[name][size:]
        expected[name].extend(bytes(size - len(expected[name])))
        verify()
    write(name, 4095, b"compressed-content" * 10000)
    for compressed in [1, 0]:
        operate("--set-compression", "/" + name, compressed)
        verify()
    operate("--rename", "/" + name, "/renamed.bin")
    expected["renamed.bin"] = expected.pop(name)
    verify()
    operate("--create-file", "/filler.bin")
    block = directory / "chunk"
    chunk_size = 1024 * 1024
    chunk_payload = random_data.randbytes(chunk_size - 4)
    def chunk(index):
        return index.to_bytes(4, "little") + chunk_payload

    for megabyte in range(65):
        block.write_bytes(chunk(megabyte))
        result = subprocess.run([tool, "--write", image, "/filler.bin", str(megabyte * chunk_size), block],
                                capture_output=True, text=True)
        if result.returncode:
            if "0xc000007f" not in result.stderr.lower():
                raise RuntimeError(result.stderr)
            print(f"Append refused after {megabyte} successful 1 MiB writes: {result.stderr.strip()}")
            break
    else:
        raise RuntimeError("Volume-full control did not reach a write failure")
    verify()
    filler = read_file("filler.bin")
    if not megabyte:
        raise RuntimeError("No successful append before the volume-full condition")
    expected_filler_size = megabyte * chunk_size
    if len(filler) != expected_filler_size:
        raise RuntimeError(f"Filler size after the refused append is {len(filler)}, expected {expected_filler_size}")
    for index in range(megabyte):
        if filler[index * chunk_size:(index + 1) * chunk_size] != chunk(index):
            raise RuntimeError(f"Acknowledged chunk {index} changed after the later write failed")
    print(f"Verified {megabyte * chunk_size} acknowledged filler bytes after refusal")
    operate("--remove", "/filler.bin")
    verify()
    write("renamed.bin", 98, random_data.randbytes(8192))
    verify()
    operate("--check")
    print(f"PASS {checks} full-file comparisons using {independent_reader or tool}; volume check passed.")

if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("tool", type=Path)
    args = parser.parse_args()
    with tempfile.TemporaryDirectory() as work:
        run(args.tool.resolve(), Path(work))
