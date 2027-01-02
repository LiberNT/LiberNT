# PROJECT:     LiberNT printing tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Check the USB printer fixture using usbredir packets
# COPYRIGHT:   Copyright 2026 LiberNT
import io
import socket
import struct
import tempfile
import threading
import unittest
from pathlib import Path

import printer


class PrinterTest(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.state = Path(tmp.name) / 'state'
        self.output = io.BytesIO()

    def connect(self, fault=None):
        self.client, peer = socket.socketpair()
        self.client.settimeout(3)
        self.input = self.client.makefile('rb')

        def run():
            with peer:
                try:
                    printer.serve(peer, self.output, self.state, fault)
                except EOFError:
                    pass

        thread = threading.Thread(target=run, daemon=True)
        thread.start()
        self.addCleanup(thread.join, 3)
        self.addCleanup(self.client.close)
        self.addCleanup(self.input.close)
        self.client.sendall(struct.pack('<III64sI', 0, 68, 0, b'test', 0x72))
        self.assertEqual(self.input.read(12), struct.pack('<III', 0, 68, 0))
        self.input.read(68)
        for kind, length in ((4, 132), (5, 160), (1, 10)):
            self.assertEqual(self.receive()[:3], (kind, length, 0))

    def receive(self):
        kind, size, ident = struct.unpack('<IIQ', self.input.read(16))
        return kind, size, ident, self.input.read(size)

    def exchange(self, kind, body, reply):
        ident = 1 << 40
        self.client.sendall(struct.pack('<IIQ', kind, len(body), ident) + body)
        code, _, tag, payload = self.receive()
        self.assertEqual((code, tag), (reply, ident))
        return payload

    def request(self, rt, req, value, length):
        header = struct.pack('<BBBBHHH', 128, req, rt, 0, value, 0, length)
        data = self.exchange(100, header, 100)
        self.assertEqual(len(data), 10 + int.from_bytes(data[8:10], 'little'))
        return data[3], data[10:]

    def bulk(self, data, endpoint=1):
        header = struct.pack('<BBHIH', endpoint, 0, len(data) & 65535, 0, len(data) >> 16)
        return self.exchange(101, header + data, 101)

    def test_enumerate(self):
        self.connect()
        self.assertEqual(self.request(128, 6, 256, 8), (0, printer.DEVICE[:8]))
        rc, config = self.request(128, 6, 512, 255)
        self.assertEqual(rc, 0)
        self.assertEqual(len(config), int.from_bytes(config[2:4], 'little'))
        self.assertEqual(config[14:17], bytes([7, 1, 2]))
        self.assertEqual(self.request(128, 6, 0x3ee, 18), (4, b''))

    def test_class_requests(self):
        self.connect()
        rc, identity = self.request(0xa1, 0, 0, 1024)
        self.assertEqual(rc, 0)
        self.assertEqual(len(identity), int.from_bytes(identity[:2], 'big'))
        self.assertIn(b'CMD:PDF;', identity)
        self.assertEqual(self.request(0xa1, 1, 0, 1), (0, b'\x18'))
        self.state.write_text('paper')
        self.assertEqual(self.request(0xa1, 1, 0, 1), (0, b'\x38'))

    def test_stream(self):
        self.connect()
        self.assertEqual(self.bulk(b'unconfigured')[1], 4)
        self.assertEqual(self.exchange(6, b'\1', 8), b'\0\1')
        self.assertEqual(self.bulk(b'wrong', 2)[1], 4)
        job = bytes(range(256)) * 257
        self.assertEqual(self.bulk(job)[1], 0)
        self.state.write_text('stall')
        self.assertEqual(self.bulk(b'failed')[1], 4)
        self.state.unlink()
        self.assertEqual(self.bulk(b'end')[1], 0)
        self.assertEqual(self.output.getvalue(), job + b'end')


    def test_paper_fault(self):
        self.connect('paper')
        self.assertEqual(self.request(0xa1, 1, 0, 1), (0, b'\x38'))
        self.assertEqual(self.request(0xa1, 1, 0, 1), (0, b'\x18'))
        self.assertEqual(self.output.getvalue(), b'')

    def test_stall_fault(self):
        self.connect('stall')
        self.assertEqual(self.exchange(6, b'\1', 8), b'\0\1')
        self.assertEqual(self.bulk(b'')[1], 0)
        self.assertEqual(self.bulk(b'stalled')[1], 4)
        self.assertEqual(self.bulk(b'recovered')[1], 0)
        self.assertEqual(self.output.getvalue(), b'recovered')

    def test_disconnect_fault(self):
        self.connect('disconnect')
        self.assertEqual(self.exchange(6, b'\1', 8), b'\0\1')
        self.assertEqual(self.bulk(b'accepted')[1], 0)
        self.assertEqual(self.bulk(b'')[1], 0)
        data = b'not-sent!'
        packet = struct.pack('<BBHIH', 1, 0, len(data), 0, 0) + data
        self.client.sendall(struct.pack('<IIQ', 101, len(packet), 1) + packet)
        self.assertEqual(self.input.read(1), b'')
        self.assertEqual(self.output.getvalue(), b'accepted')


if __name__ == '__main__':
    unittest.main()
