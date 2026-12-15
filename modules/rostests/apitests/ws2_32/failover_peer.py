# PROJECT:     LiberNT API tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Report the peer-observed IPv4 source for the TCP and UDP failover test
# COPYRIGHT:   Copyright 2026 LiberNT
"""Run on a dedicated, routed test peer reachable through both NICs without NAT.

Bind to an off-link IPv4 address and set LIBERNT_TEST_FAILOVER_PEER=IP:port.
Set LIBERNT_TEST_FAILOVER_PREFERRED and LIBERNT_TEST_FAILOVER_SOURCE to the
primary and secondary guest addresses, and LIBERNT_TEST_LINK_IFINDEX to the
primary index. Use static addresses and distinct metrics. Start tcp_failover
with both links up. Disconnect the primary only after 'baseline complete'
and restore only after 'down complete'. Keep both up until 'restored complete'.
Capture each guest NIC separately to verify egress independently of source
selection. Expect TCP and UDP payloads U (unbound) and B (bound) on the
primary, secondary, then primary NIC. The peer exits after twelve replies.
"""

import argparse
import ipaddress
import selectors
import socket


def reply(sock, phase):
    if sock.type == socket.SOCK_STREAM:
        connection, address = sock.accept()
        with connection:
            connection.settimeout(5)
            marker = connection.recv(1)
            if marker not in (b"B", b"U"):
                raise ValueError("Expected a TCP probe")
            connection.sendall(socket.inet_aton(address[0]))
    else:
        marker, address = sock.recvfrom(2)
        if marker not in (b"B", b"U"):
            raise ValueError("Expected a UDP probe")
        sock.sendto(socket.inet_aton(address[0]), address)
    print(phase, sock.type.name, marker.decode(), address[0], flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("address", type=ipaddress.IPv4Address)
    parser.add_argument("port", type=int)
    args = parser.parse_args()
    if args.address.is_unspecified or not 0 < args.port <= 65535:
        parser.error("Specify the dedicated test address and port")
    with socket.socket() as tcp, socket.socket(type=socket.SOCK_DGRAM) as udp, \
            selectors.DefaultSelector() as selector:
        for sock in (tcp, udp):
            sock.bind((str(args.address), args.port))
            selector.register(sock, selectors.EVENT_READ)
        tcp.listen(4)
        print("Ready", flush=True)
        for phase in ("baseline", "down", "restored"):
            for _ in range(4):
                events = selector.select(180)
                if not events:
                    raise TimeoutError(phase)
                reply(events[0][0].fileobj, phase)


if __name__ == "__main__":
    main()
