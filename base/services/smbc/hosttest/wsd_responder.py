#!/usr/bin/env python3
"""A WS-Discovery responder for the host test and the VM proof of the SMB client's discovery.

Answers a Probe (UDP 3702) with a ProbeMatches carrying two devices, and the metadata
exchange (HTTP 5357, POST /<id>) with a GetResponse shaped as a Windows computer's: a
FriendlyName on ThisDevice, a pub:Computer with pub:Name (the SMB server's name) and pub:Domain
(the workgroup). The prefixes deliberately differ from the client's own (wsa:, wsd:, wsdp:,
pub:), and the second device answers with other ones (s12:, wsa10:, wsd10:): the client must
read both by local names. It also logs every Probe it receives (the client's namespaces).

usage: wsd_responder.py [bind-address] [xaddr-host]   (default 127.0.0.1 127.0.0.1; bound on
0.0.0.0 for a VM, the XAddrs name 10.0.2.2: the host as the guest's user-mode network sees it)
"""
import re
import sys
import threading
import xml.etree.ElementTree as ET
from http.server import BaseHTTPRequestHandler, HTTPServer

DEVICES = {
    "f0e1d2c3-b4a5-9678-8901-23456789abcd": dict(
        name="winpc", friendly="Living room PC", domain="HOME", prefixes=("s", "wsa", "wsd", "wsdp", "pub")),
    "01234567-89ab-cdef-0123-456789abcdef": dict(
        name="nas-box", friendly="nas-box", domain="WORKGROUP", prefixes=("s12", "wsa10", "wsd10", "wsdp10", "pub")),
}
ADDR = "http://schemas.xmlsoap.org/ws/2004/08/addressing"
DISC = "http://schemas.xmlsoap.org/ws/2005/04/discovery"
DEVPROF = "http://schemas.xmlsoap.org/ws/2006/02/devprof"
PUB = "http://schemas.microsoft.com/windows/2006/08/wsdapi/publish"
MEX = "http://schemas.xmlsoap.org/ws/2004/09/mex"
XADDR_HOST = "127.0.0.1"   # the host as the client reaches it: 10.0.2.2 for a VM's user-mode network


def local(tag):
    return tag.rsplit("}", 1)[-1]


def envelope(prefixes, body_xml):
    s, wsa, wsd, wsdp, pub = prefixes
    ns = ('xmlns:%s="http://www.w3.org/2003/05/soap-envelope" xmlns:%s="%s" xmlns:%s="%s" '
          'xmlns:%s="%s" xmlns:%s="%s"' % (s, wsa, ADDR, wsd, DISC, wsdp, DEVPROF, pub, PUB))
    return '<?xml version="1.0" encoding="utf-8"?><%s:Envelope %s>%s</%s:Envelope>' % (s, ns, body_xml, s)


def probe_matches(prefixes, relates_to, host):
    s, wsa, wsd, wsdp, _ = prefixes
    matches = "".join(
        "<%s:ProbeMatch><%s:EndpointReference><%s:Address>urn:uuid:%s</%s:Address></%s:EndpointReference>"
        "<%s:Types>%s:Device</%s:Types><%s:XAddrs>http://%s:5357/%s</%s:XAddrs>"
        "<%s:MetadataVersion>1</%s:MetadataVersion></%s:ProbeMatch>"
        % (wsd, wsa, wsa, uid, wsa, wsa, wsd, wsdp, wsd, wsd, host, uid, wsd, wsd, wsd, wsd)
        for uid in DEVICES)
    body = ("<%s:Header><%s:Action>%s/ProbeMatches</%s:Action><%s:RelatesTo>%s</%s:RelatesTo>"
            "<%s:To>%s/role/anonymous</%s:To></%s:Header><%s:Body><%s:ProbeMatches>%s</%s:ProbeMatches></%s:Body>"
            % (s, wsa, DISC, wsa, wsa, relates_to, wsa, wsa, ADDR, wsa, s, s, wsd, matches, wsd, s))
    return envelope(prefixes, body)


def get_response(prefixes, relates_to, uid):
    s, wsa, _, wsdp, pub = prefixes
    dev = DEVICES[uid]
    body = ("<%s:Header><%s:Action>%s/GetResponse</%s:Action><%s:RelatesTo>%s</%s:RelatesTo></%s:Header>"
            "<%s:Body><%s:Metadata><%s:ThisDevice><%s:FriendlyName>%s</%s:FriendlyName></%s:ThisDevice>"
            "<%s:ThisModelMetadata><%s:Manufacturer>Example</%s:Manufacturer></%s:ThisModelMetadata>"
            "<%s:Relationship Type=\"%s/host\"><%s:Host><%s:EndpointReference><%s:Address>urn:uuid:%s</%s:Address>"
            "</%s:EndpointReference><%s:Types>%s:Computer</%s:Types><%s:Computer><%s:Name>%s</%s:Name>"
            "<%s:Domain>%s</%s:Domain></%s:Computer></%s:Host></%s:Relationship></%s:Metadata></%s:Body>"
            % (s, wsa, MEX, wsa, wsa, relates_to, wsa, s, s, s, wsdp, wsdp, dev["friendly"], wsdp, wsdp,
               wsdp, wsdp, wsdp, wsdp, wsdp, DEVPROF, wsdp, wsa, wsa, uid, wsa, wsa, wsdp, pub, wsdp, pub,
               pub, dev["name"], pub, pub, dev["domain"], pub, pub, wsdp, wsdp, s, s))
    body = body.replace("</%s:Types>" % wsdp,
                        "</%s:Types><%s:XAddrs>http://%s:5357/%s</%s:XAddrs>" % (wsdp, wsdp, XADDR_HOST, uid, wsdp), 1)
    return envelope(prefixes, body)


def udp_responder(bind, xaddr_host):
    sock = __import__("socket").socket(__import__("socket").AF_INET, __import__("socket").SOCK_DGRAM)
    sock.setsockopt(__import__("socket").SOL_SOCKET, __import__("socket").SO_REUSEADDR, 1)
    sock.bind((bind, 3702))
    print("wsd responder: udp %s:3702" % bind, flush=True)
    while True:
        packet, peer = sock.recvfrom(8192)
        try:
            text = packet.decode("utf-8", "replace")
            root = ET.fromstring(text)
            header = {local(e.tag): (e.text or "") for e in root.iter() if local(e.tag) in ("Action", "MessageID", "To")}
            ns = sorted(set(re.findall(r'xmlns:[\w.-]+="[^"]+"', text)))
            types = [e.text for e in root.iter() if local(e.tag) == "Types"]
            print("probe from %s: action=%s types=%s namespaces=%s" % (peer, header.get("Action"), types, ns), flush=True)
            if not header.get("Action", "").endswith("/Probe") or "MessageID" not in header:
                continue
            if not any(t and t.endswith("Device") for t in types):
                print("probe ignored: Types is not a device", flush=True)
                continue
            sock.sendto(probe_matches(("s", "wsa", "wsd", "wsdp", "pub"), header["MessageID"], xaddr_host).encode(), peer)
        except ET.ParseError:
            print("probe from %s: not XML (%d bytes)" % (peer, len(packet)), flush=True)


class Metadata(BaseHTTPRequestHandler):
    def do_POST(self):
        length = int(self.headers.get("Content-Length", "0"))
        body = self.rfile.read(length).decode("utf-8", "replace")
        uid = self.path.rsplit("/", 1)[-1]
        try:
            root = ET.fromstring(body)
            relates = [e.text for e in root.iter() if local(e.tag) == "MessageID"][0]
            action = [e.text for e in root.iter() if local(e.tag) == "Action"][0]
        except (ET.ParseError, IndexError):
            self.send_error(400)
            return
        print("get %s: action=%s" % (self.path, action), flush=True)
        if uid not in DEVICES or not action.endswith("/transfer/Get"):
            self.send_error(404)
            return
        reply = get_response(DEVICES[uid]["prefixes"], relates, uid).encode()
        self.send_response(200)
        self.send_header("Content-Type", "application/soap+xml; charset=utf-8")
        self.send_header("Content-Length", str(len(reply)))
        self.end_headers()
        self.wfile.write(reply)

    def log_message(self, fmt, *args):
        pass


def main():
    bind = sys.argv[1] if len(sys.argv) > 1 else "127.0.0.1"
    xaddr_host = sys.argv[2] if len(sys.argv) > 2 else ("127.0.0.1" if bind == "127.0.0.1" else "10.0.2.2")
    globals()["XADDR_HOST"] = xaddr_host
    threading.Thread(target=udp_responder, args=(bind, xaddr_host), daemon=True).start()
    server = HTTPServer((bind, 5357), Metadata)
    print("wsd responder: http %s:5357" % bind, flush=True)
    server.serve_forever()


if __name__ == "__main__":
    main()
