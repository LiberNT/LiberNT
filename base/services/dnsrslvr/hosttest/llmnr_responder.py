#!/usr/bin/env python3
"""An LLMNR responder for the proofs (RFC 4795, A records only).

Answers a query for one of --names with --address, echoing the id and the question as the
dnsrslvr responder does (llmnr.c). With --drop N the first N queries for a name are dropped,
so a client's retry is proven. --join adds the group 224.0.0.252 (a network that carries
multicast); a VM proof binds 0.0.0.0 and answers the unicast queries of the engine's
LLMNRResponder override. Every query is logged to stderr with the sender and the action.
"""
import argparse
import socket
import struct
import sys
import time


def question_name(packet):
    """The single label of the question (lowercase), or None when the packet is not a query we parse."""
    if len(packet) < 12 or packet[2] & 0x80 or packet[4:6] != b"\x00\x01":
        return None
    pos = 12
    if pos >= len(packet):
        return None
    label = packet[pos]
    if label == 0 or label > 63 or pos + 1 + label >= len(packet) or packet[pos + 1 + label] != 0:
        return None
    name = packet[pos + 1:pos + 1 + label].decode("ascii", "replace").lower()
    return name, pos + 1 + label + 1


def build_reply(query, address):
    name = question_name(query)
    if name is None:
        return None
    _, pos = name
    if pos + 4 > len(query) or query[pos:pos + 2] != b"\x00\x01" or query[pos + 2:pos + 4] != b"\x00\x01":
        return None            # an A query, class IN, as a Windows host answers
    reply = bytearray(query[:pos + 4])
    reply[2:4] = b"\x80\x00"   # QR, AA clear; RCODE 0 (the dnsrslvr responder's flags)
    reply[6:8] = b"\x00\x01"   # ANCOUNT
    reply[8:12] = b"\x00\x00\x00\x00"
    reply += b"\xc0\x0c" + struct.pack(">HHIH", 1, 1, 30, 4) + socket.inet_aton(address)
    return bytes(reply)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--bind", default="0.0.0.0")
    ap.add_argument("--port", type=int, default=5355)
    ap.add_argument("--names", default="winpc")
    ap.add_argument("--address", default="10.0.2.2")
    ap.add_argument("--drop", default="", help="drop the first N queries of a name: name=N[,name=N]")
    ap.add_argument("--join", action="store_true", help="join 224.0.0.252 (hardware)")
    ap.add_argument("--seconds", type=float, default=0, help="exit after that long (0: never)")
    args = ap.parse_args()

    names = set(n.strip().lower() for n in args.names.split(",") if n.strip())
    drop = {}
    for item in args.drop.split(","):
        if item.strip():
            name, _, count = item.partition("=")
            drop[name.strip().lower()] = int(count or 1)
    seen = {}
    sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    sock.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    if args.join:
        sock.setsockopt(socket.SOL_SOCKET, socket.SO_BROADCAST, 1)
    sock.bind((args.bind, args.port))
    if args.join:
        mreq = struct.pack("4s4s", socket.inet_aton("224.0.0.252"), socket.inet_aton("0.0.0.0"))
        sock.setsockopt(socket.IPPROTO_IP, socket.IP_ADD_MEMBERSHIP, mreq)
    sock.settimeout(0.5)
    print(f"llmnr_responder: listening on {args.bind}:{args.port} for {sorted(names)} -> {args.address}"
          f"{' (group joined)' if args.join else ''}", file=sys.stderr, flush=True)
    started = time.time()
    while not args.seconds or time.time() - started < args.seconds:
        try:
            packet, sender = sock.recvfrom(2048)
        except socket.timeout:
            continue
        name = question_name(packet)
        stamp = time.strftime("%H:%M:%S")
        if name is None or name[0] not in names:
            print(f"{stamp} {sender[0]}:{sender[1]} query {len(packet)} bytes: not ours, ignored", file=sys.stderr, flush=True)
            continue
        count = seen.get(name[0], 0) + 1
        seen[name[0]] = count
        if count <= drop.get(name[0], 0):
            print(f"{stamp} {sender[0]}:{sender[1]} query {name[0]} #{count}: dropped", file=sys.stderr, flush=True)
            continue
        reply = build_reply(packet, args.address)
        sock.sendto(reply, sender)
        print(f"{stamp} {sender[0]}:{sender[1]} query {name[0]} #{count} id 0x{packet[0]:02x}{packet[1]:02x}"
              f" -> {args.address}", file=sys.stderr, flush=True)


if __name__ == "__main__":
    main()
