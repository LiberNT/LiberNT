#!/usr/bin/env python3
"""Receive LiberNT bugcheck summaries behind an HTTPS reverse proxy."""

import hashlib
import json
import os
import re
import sqlite3
import urllib.request
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer


def parse(body):
    build, firmware, code, module, offset, revision, model = body.decode("ascii").splitlines()
    if not (
        re.fullmatch(r"[0-9]{1,10}(\.[0-9]{1,10}){2}", build)
        and firmware in ("UEFI", "BIOS", "Unknown")
        and re.fullmatch(r"[0-9a-f]{8}", code)
        and re.fullmatch(r"[A-Za-z0-9_.-]{0,63}", module)
        and re.fullmatch(r"[0-9a-f]{1,16}", offset)
        and re.fullmatch(r"(?:[0-9a-f]{7,64})?", revision)
        and re.fullmatch(r"(?:PCI\\VEN_[0-9A-F]{4}&DEV_[0-9A-F]{4}|USB\\VID_[0-9A-F]{4}&PID_[0-9A-F]{4})?", model)
    ):
        raise ValueError("Invalid report")
    return build, firmware, code, module.lower(), offset.lstrip("0") or "0", revision, model


def publish(body, database, create_issue):
    build, firmware, code, module, offset, revision, model = parse(body)
    # Module offsets are comparable within a build. Without a module there is
    # insufficient evidence to group crashes, so keep the summary for triage.
    signature = hashlib.sha256(f"{build}:{revision}:{code}:{module}:{offset}".encode()).hexdigest()
    with sqlite3.connect(database) as connection:
        connection.execute(
            "CREATE TABLE IF NOT EXISTS reports "
            "(signature TEXT PRIMARY KEY, summary TEXT NOT NULL, issue INTEGER)"
        )
        inserted = connection.execute(
            "INSERT OR IGNORE INTO reports VALUES (?, ?, NULL)",
            (signature, body.decode("ascii")),
        ).rowcount
    if not inserted or not module:
        return False

    # Commit the reservation before the API call. An ambiguous failure must
    # remain reserved so a lost GitHub response cannot create a second issue.
    title = f"Bugcheck 0x{code} in {module}+0x{offset}"
    description = (
        f"Build: {build}\n\nFirmware: {firmware}\n\n"
        f"Revision: {revision or 'unknown'}\n\nCandidate device: {model or 'undetermined'}\n\n"
        f"Sanitized crash output:\n\n"
        f"```text\nStop code: 0x{code}\nFaulting module: {module} + 0x{offset}\n```\n\n"
        f"<!-- libernt-crash:{signature} -->"
    )
    issue = create_issue(title, description)
    with sqlite3.connect(database) as connection:
        connection.execute("UPDATE reports SET issue = ? WHERE signature = ?", (issue, signature))
    return True


def create_github_issue(title, body):
    repository = os.environ["LIBERNT_CRASH_REPOSITORY"]
    if not re.fullmatch(r"[A-Za-z0-9_.-]+/[A-Za-z0-9_.-]+", repository):
        raise ValueError("Invalid repository")
    request = urllib.request.Request(
        f"https://api.github.com/repos/{repository}/issues",
        data=json.dumps({"title": title, "body": body}).encode(),
        headers={
            "Authorization": "Bearer " + os.environ["LIBERNT_CRASH_GITHUB_TOKEN"],
            "Accept": "application/vnd.github+json",
            "Content-Type": "application/json",
        },
    )
    with urllib.request.urlopen(request, timeout=15) as response:
        return json.load(response)["number"]


class Receiver(BaseHTTPRequestHandler):
    def do_POST(self):
        if self.path != "/crash":
            self.send_error(404)
            return
        try:
            length = int(self.headers.get("Content-Length", "0"))
            if not 0 < length <= 256:
                raise ValueError("Invalid length")
            self.connection.settimeout(5)
            body = self.rfile.read(length)
            if len(body) != length:
                raise ValueError("Incomplete body")
            parse(body)
        except (ValueError, OSError):
            self.send_error(400)
            return

        try:
            created = publish(body, os.environ["LIBERNT_CRASH_DATABASE"], create_github_issue)
        except Exception as error:
            self.log_error("Publication failed (%s); inspect the database", type(error).__name__)
            self.send_error(503)
            return
        self.send_response(201 if created else 200)
        self.end_headers()


if __name__ == "__main__":
    ThreadingHTTPServer(("127.0.0.1", 8765), Receiver).serve_forever()
