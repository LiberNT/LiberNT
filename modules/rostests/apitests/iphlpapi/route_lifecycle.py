# PROJECT:     LiberNT API tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Hold the QEMU link state until the guest completes each route check
# COPYRIGHT:   Copyright 2026 LiberNT
"""Run before starting iphlpapi_apitest.exe GetIpForwardTable.

Use QEMU -qmp unix:qmp.sock,server=on,wait=off and two NICs on 10.0.2/24
and 10.0.3/24. Forward guest stdout to a host log without buffering.
Run python3 route_lifecycle.py qmp.sock nic0 guest.log with the device ID
of the first NIC. Only output appended after startup is consumed.
The guest test result remains authoritative for assertion failures.
"""

import argparse
import json
import socket
import time


def execute(stream, command, **arguments):
    stream.write(json.dumps({"execute": command, "arguments": arguments}).encode() + b"\n")
    stream.flush()
    while True:
        reply = json.loads(stream.readline())
        if "error" in reply:
            raise RuntimeError(reply["error"])
        if "return" in reply:
            return


def wait_phase(log, phase, timeout):
    marker = f"GetIpForwardTable phase {phase} complete".encode()
    deadline = time.monotonic() + timeout
    pending = b""
    while time.monotonic() < deadline:
        chunk = log.readline()
        if not chunk:
            time.sleep(0.1)
            continue
        pending = (pending + chunk)[-256:]
        if marker in pending:
            return
    raise TimeoutError(phase)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("qmp")
    parser.add_argument("device")
    parser.add_argument("log")
    args = parser.parse_args()
    with socket.socket(socket.AF_UNIX) as client, open(args.log, "rb") as log:
        log.seek(0, 2)
        client.settimeout(10)
        client.connect(args.qmp)
        with client.makefile("rwb") as stream:
            if "QMP" not in json.loads(stream.readline()):
                raise RuntimeError("Missing QMP greeting")
            execute(stream, "qmp_capabilities")
            execute(stream, "set_link", name=args.device, up=True)
            print("Ready for GetIpForwardTable", flush=True)
            wait_phase(log, "baseline", 420)
            try:
                execute(stream, "set_link", name=args.device, up=False)
                wait_phase(log, "down", 180)
            finally:
                execute(stream, "set_link", name=args.device, up=True)
            wait_phase(log, "restored", 210)


if __name__ == "__main__":
    main()
