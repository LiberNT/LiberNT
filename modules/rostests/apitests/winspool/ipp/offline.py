# SPDX-License-Identifier: GPL-2.0-or-later

"""Answer the IppSubmitDocument setup probe once, then go offline.

Run python3 offline.py on the QEMU user networking host before each run.
Set IPPTEST_OFFLINE_URI to ipp://10.0.2.2:19699/ipp/print in the guest.
Keep IPPTEST_URI1 on a separate working PDF queue for recovery. Check the
receiver for one recovery document and no document from the failed job.
"""

import argparse
from http.server import BaseHTTPRequestHandler, HTTPServer
from struct import pack


def attribute(tag, name, value):
    return (pack(">BH", tag, len(name)) + name +
            pack(">H", len(value)) + value)


class SetupProbe(BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"
    timeout = 15

    def do_POST(self):
        length = self.headers.get("Content-Length", "")
        if not length.isdecimal() or not 9 <= int(length) <= 65536:
            self.send_error(400)
            return
        body = self.rfile.read(int(length))
        if len(body) != int(length) or body[2:4] != b"\x00\x0b":
            self.send_error(400, "Expected Get-Printer-Attributes")
            return

        reply = b"".join((
            body[:2], b"\x00\x00", body[4:8], b"\x01",
            attribute(0x47, b"attributes-charset", b"utf-8"),
            attribute(0x48, b"attributes-natural-language", b"en"),
            b"\x04",
            attribute(0x49, b"document-format-supported", b"application/pdf"),
            attribute(0x44, b"media-supported", b"iso_a4_210x297mm"),
            attribute(0x44, b"printer-state-reasons", b"none"),
            b"\x03",
        ))
        self.server.server_close()
        self.send_response(200)
        self.send_header("Content-Type", "application/ipp")
        self.send_header("Content-Length", str(len(reply)))
        self.send_header("Connection", "close")
        self.end_headers()
        self.wfile.write(reply)
        self.server.answered = True
        print("Answered configuration probe with listener closed", flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--port", type=int, default=19699)
    args = parser.parse_args()
    with HTTPServer(("127.0.0.1", args.port), SetupProbe) as server:
        server.answered = False
        print(f"Waiting for setup on port {server.server_port}", flush=True)
        server.handle_request()
        if not server.answered:
            raise SystemExit("Configuration probe did not complete")
