# PROJECT:     LiberNT verification kit
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Fail media flushes between the two DismountFlushRetry writes on a private QEMU disk
# COPYRIGHT:   Copyright 2026 LiberNT

"""Serve a disposable ntfstest.img to one QEMU guest over a local NBD socket."""

import argparse
import errno
import mmap
import socket
import struct
import tempfile
from pathlib import Path

NBD_READ, NBD_WRITE, NBD_DISC, NBD_FLUSH = range(4)
NBD_FLAG_HAS_FLAGS = 1
NBD_FLAG_SEND_FLUSH = 4
REQUEST = struct.Struct(">IHHQQI")
BLOCK = 4096
FIRST = b"\xd1" * BLOCK
SECOND = b"\xd2" * BLOCK


def serve(conn, stream, disk, windows):
    features = NBD_FLAG_HAS_FLAGS | NBD_FLAG_SEND_FLUSH
    conn.sendall(struct.pack(">8sQQI124x", b"NBDMAGIC", 0x420281861253, len(disk), features))
    block = None
    expected = FIRST if windows else SECOND
    failed = recovered = flushed = read_back = False
    while header := stream.read(REQUEST.size):
        magic, flags, op, cookie, offset, length = REQUEST.unpack(header)
        end = offset + length
        if magic != 0x25609513 or flags or end > len(disk):
            raise ValueError("Invalid NBD request")
        error = 0
        data = b""
        if op == NBD_DISC:
            break
        if op == NBD_READ:
            data = disk[offset:end]
            if failed and not read_back and offset <= block and block + BLOCK <= end:
                if (windows or flushed) and data[block - offset:block - offset + BLOCK] == expected:
                    read_back = True
                    print(f"Read back {expected[0]:02x} at {block}", flush=True)
        elif op == NBD_WRITE:
            payload = stream.read(length)
            if len(payload) != length:
                raise EOFError("Short NBD write")
            disk[offset:end] = payload
            for pos in range(offset - offset % BLOCK, end, BLOCK):
                if block is None and disk[pos:pos + BLOCK] == FIRST:
                    block = pos
                    print(f"Armed on first write at {pos}", flush=True)
                if pos == block and failed and not recovered and disk[pos:pos + BLOCK] == SECOND:
                    recovered = True
                    print(f"Cleared on replacement write at {pos}", flush=True)
        elif op == NBD_FLUSH:
            if block is not None and not recovered:
                if not failed:
                    print("Rejected media flush with EIO", flush=True)
                failed = True
                error = errno.EIO
            elif recovered and not flushed:
                print("Accepted media flush after recovery", flush=True)
                flushed = True
        else:
            raise ValueError(f"Unexpected NBD command {op}")
        conn.sendall(struct.pack(">IIQ", 0x67446698, error, cookie) + data)
    if not read_back:
        raise SystemExit("Missing flush or readback evidence")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("image", type=Path, help="raw ntfstest.img from the ntfstestimg target")
    parser.add_argument("--windows", action="store_true", help="expect the first write on remount")
    args = parser.parse_args()
    if not args.image.is_file():
        parser.error("Expected a regular scratch image")
    with tempfile.TemporaryDirectory() as root, socket.socket(socket.AF_UNIX) as server:
        path = str(Path(root) / "disk.sock")
        server.bind(path)
        server.listen(1)
        print(f"-drive if=none,id=ntfstest,format=raw,cache=writeback,file=nbd:unix:{path} "
              "-device nvme,drive=ntfstest,serial=NTFSRETRY", flush=True)
        conn, _ = server.accept()
        with conn, conn.makefile("rb") as stream, args.image.open("rb") as image:
            with mmap.mmap(image.fileno(), 0, access=mmap.ACCESS_COPY) as disk:
                serve(conn, stream, disk, args.windows)


if __name__ == "__main__":
    main()
