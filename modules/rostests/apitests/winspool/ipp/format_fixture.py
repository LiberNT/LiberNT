# PROJECT:     LiberNT printing tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Exercise IPP format selection against independent virtual queues
# COPYRIGHT:   Copyright 2026 LiberNT
"""Run in an empty capture directory. See README.md for the queue matrix."""

import argparse
import hashlib
import struct
from http.server import BaseHTTPRequestHandler, HTTPServer
from pathlib import Path


def attribute(tag, key, value):
    """Encode a single IPP attribute or a continuation value."""
    name = key.encode("ascii")
    return struct.pack(">BH", tag, len(name)) + name + struct.pack(">H", len(value)) + value


def capabilities(profile):
    """Return the format list and the advertised raster constraints."""
    format_tag = 0x44 if profile == 10 else 0x49
    format_name = "document-format-supported"
    if profile == 11:
        format_name += "\x00x"
    formats = [b"application/PCLm"]
    if profile == 2:
        formats.append(b"application/pdf")
    if profile == 5:
        formats = [b"application/pdf"]
    if profile in (6, 7, 8, 9, 12):
        formats = [b"image/pwg-raster"]
        if profile == 7:
            formats.append(b"application/pdf")
    data = attribute(format_tag, format_name, formats[0])
    for value in formats[1:]:
        data += attribute(0x49, "", value)
    if profile in (6, 7, 8, 9, 12):
        dpi = 600 if profile == 8 else 300
        data += attribute(0x32, "pwg-raster-document-resolution-supported", struct.pack(">IIB", dpi, dpi, 3))
        data += attribute(0x44, "pwg-raster-document-type-supported", b"black_1" if profile == 9 else b"sgray_8")
        data += attribute(0x44, "sides-supported", b"one-sided")
    elif profile != 5:
        height = 64 if profile == 3 else 128
        data += attribute(0x21, "pclm-strip-height-supported", struct.pack(">I", height))
        data += attribute(0x44, "pclm-compression-method-preferred", b"rle")
        dpi = 300 if profile == 4 else 600
        data += attribute(0x32, "pclm-source-resolution-supported", struct.pack(">IIB", dpi, dpi, 3))
    data += attribute(0x41 if profile == 12 else 0x44, "media-supported", b"na_letter_8.5x11in")
    data += attribute(0x44, "media-default", b"na_letter_8.5x11in")
    return data + attribute(0x44, "printer-state-reasons", b"none")


def validate_document(profile, body, capture_path=None):
    """Reject incompatible, mislabelled or duplicate submissions."""
    if profile >= 10 or profile in (4, 8, 9):
        return False
    mime = b"application/pdf" if profile in (2, 5, 7) else b"application/PCLm"
    if profile == 6:
        mime = b"image/pwg-raster"
    if attribute(0x49, "document-format", mime) not in body:
        return False
    start = body.find(b"\x03RaS2" if profile == 6 else b"\x03%PDF-")
    if start < 0:
        return False
    document = body[start + 1:]
    if profile == 6:
        if attribute(0x44, "media", b"na_letter_8.5x11in") not in body[:start]:
            return False
        if attribute(0x44, "sides", b"one-sided") not in body[:start]:
            return False
    elif mime == b"application/PCLm":
        height = b"64" if profile == 3 else b"128"
        if not document.startswith(b"%PDF-1.7\n%PCLm 1.0\n"):
            return False
        if b"strip-height: " + height + b"\n" not in document[:1024]:
            return False
    elif not document.startswith(b"%PDF-1.4\n"):
        return False
    try:
        with Path(capture_path or f"queue-{profile}.bin").open("xb") as capture:
            capture.write(document)
    except FileExistsError:
        return False
    return True


class Printer(BaseHTTPRequestHandler):
    """Expose local queues on one IPP listener."""

    protocol_version = "HTTP/1.1"

    def do_POST(self):
        if self.path not in {f"/ipp/{i}" for i in range(1, 13)}:
            self.send_error(404)
            return
        profile = int(self.path.split("/")[-1])
        length = int(self.headers.get("Content-Length", "0"))
        if not 8 <= length <= 64 * 1024 * 1024:
            self.send_error(400)
            return
        self.connection.settimeout(30)
        body = self.rfile.read(length)
        if len(body) != length:
            self.send_error(400)
            return
        operation = int.from_bytes(body[2:4], "big")
        status = 0
        values = b"\x01" + attribute(0x47, "attributes-charset", b"utf-8")
        values += attribute(0x48, "attributes-natural-language", b"en")
        if operation == 11:
            if b"\x00\x0fdocument-format\x00" in body:
                status = 0x040A
            values += b"\x04" + capabilities(profile)
        elif operation == 2:
            fault = self.server.submission_fault if profile == 5 else None
            if self.server.queue_pair:
                sequence = self.server.queue_job_counts.get(profile, 0) + 1
                capture = f"queue-{profile}-job-{sequence}.bin"
                if profile not in (2, 5) or sequence > 2 or not validate_document(profile, body, capture):
                    status = 0x040A
                else:
                    self.server.queue_job_counts[profile] = sequence
                    job_id = profile * 10 + sequence
                    values += b"\x02" + attribute(0x21, "job-id", struct.pack(">I", job_id))
                    values += attribute(0x23, "job-state", struct.pack(">I", 9))
                    print(f"queue {profile} job {sequence} accepted as {job_id}", flush=True)
            else:
                if fault:
                    self.server.submission_count += 1
                    sequence = self.server.submission_count
                    start = body.find(b"\x03%PDF-")
                    digest = hashlib.sha256(body[start + 1:]).hexdigest() if start >= 0 else "missing"
                    print(f"queue 5 submission {sequence} sha256 {digest}", flush=True)
                if fault == "reject" and sequence == 1:
                    status = 0x040A
                elif fault == "drop-ack" and sequence == 1:
                    if not validate_document(profile, body, "accepted-without-reply.bin"):
                        self.send_error(400)
                        return
                    print("queue 5 accepted submission 1 without reply", flush=True)
                    self.close_connection = True
                    return
                elif validate_document(profile, body):
                    values += b"\x02" + attribute(0x21, "job-id", struct.pack(">I", profile))
                    values += attribute(0x23, "job-state", struct.pack(">I", 9))
                else:
                    status = 0x040A
        else:
            status = 0x0501
        print(f"queue {profile} operation {operation} status {status:#06x}", flush=True)
        reply = body[:2] + struct.pack(">H", status) + body[4:8] + values + b"\x03"
        self.send_response(200)
        self.send_header("Content-Type", "application/ipp")
        self.send_header("Content-Length", str(len(reply)))
        self.send_header("Connection", "close")
        self.end_headers()
        self.wfile.write(reply)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--port", type=int, default=28639)
    modes = parser.add_mutually_exclusive_group()
    modes.add_argument("--submission-fault", choices=("reject", "drop-ack"),
                       help="Inject one Print-Job failure on PDF queue 5")
    modes.add_argument("--queue-pair", action="store_true", help="Accept two jobs each on queues 2 and 5")
    args = parser.parse_args()
    with HTTPServer(("127.0.0.1", args.port), Printer) as server:
        server.submission_fault = args.submission_fault
        server.submission_count = 0
        server.queue_pair = args.queue_pair
        server.queue_job_counts = {}
        server.serve_forever()
