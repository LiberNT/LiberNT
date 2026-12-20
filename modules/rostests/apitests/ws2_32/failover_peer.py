# PROJECT:     LiberNT API tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Report the peer-observed IPv4 source for the TCP and UDP failover test
# COPYRIGHT:   Copyright 2026 LiberNT
"""Run on a dedicated, routed test peer reachable through both NICs without NAT.

Bind to an off-link IPv4 address and set LIBERNT_TEST_FAILOVER_PEER=IP:port.
Set LIBERNT_TEST_FAILOVER_PREFERRED and LIBERNT_TEST_FAILOVER_SOURCE to the
primary and secondary guest addresses, and LIBERNT_TEST_LINK_IFINDEX to the
primary index. Use static addresses and distinct metrics. Capture both NICs.

For each phase the guest prints "tcp_failover ready N". Set the primary
link (0 up, 1 down, 2 up), write N and a newline to this peer's stdin, wait
for "armed N", then acknowledge the guest with the same line on its stdin.
For a repeated ready request, wait one second and resend only the guest ack.
Keep the link unchanged until the guest reports completion. Send "done" to
the peer after the final completion, even if some probes failed. Bound each
phase with a controller timeout. A missing reply must not delay a transition.
"""

import argparse
import ipaddress
import selectors
import socket
import sys


PHASES = ("baseline", "down", "restored")


def reply(sock, phase):
    """Return the observed source only for a probe from the active phase."""
    tag = str(phase).encode()

    def respond(marker, address, send):
        if marker not in (tag + b"B", tag + b"U"):
            print("ignored", marker, address[0], flush=True)
            return None
        send(socket.inet_aton(address[0]))
        kind = sock.type.name
        binding = chr(marker[1])
        print(PHASES[phase], kind, binding, address[0], flush=True)
        return kind, binding

    if sock.type == socket.SOCK_STREAM:
        connection, address = sock.accept()
        with connection:
            connection.settimeout(5)
            return respond(connection.recv(2, socket.MSG_WAITALL), address, connection.sendall)
    marker, address = sock.recvfrom(3)
    return respond(marker, address, lambda data: sock.sendto(data, address))


def serve(tcp, udp, control):
    phase = -1
    seen = set()
    complete = True
    with selectors.DefaultSelector() as selector:
        for stream in (tcp, udp, control):
            selector.register(stream, selectors.EVENT_READ)
        print("Ready", flush=True)
        while True:
            events = selector.select(180)
            if not events:
                raise TimeoutError("controller or probe timeout")
            for key, _ in events:
                if key.fileobj is not control:
                    try:
                        probe = reply(key.fileobj, phase)
                    except (ConnectionError, TimeoutError) as error:
                        print("probe failed", error, flush=True)
                        continue
                    if probe:
                        seen.add(probe)
                    continue

                command = control.readline().strip()
                expected = "done" if phase == 2 else str(phase + 1)
                if command != expected:
                    raise ValueError(f"expected {expected}, got {command!r}")
                if phase >= 0:
                    print(PHASES[phase], len(seen), "of 4", flush=True)
                    complete &= len(seen) == 4
                    seen.clear()
                if command == "done":
                    return complete
                phase += 1
                print("armed", phase, flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("address", type=ipaddress.IPv4Address)
    parser.add_argument("port", type=int)
    args = parser.parse_args()
    if args.address.is_unspecified or not 0 < args.port <= 65535:
        parser.error("Specify the dedicated test address and port")
    with socket.socket() as tcp, socket.socket(type=socket.SOCK_DGRAM) as udp:
        for sock in (tcp, udp):
            sock.bind((str(args.address), args.port))
        tcp.listen(4)
        return 0 if serve(tcp, udp, sys.stdin) else 1


if __name__ == "__main__":
    sys.exit(main())
