# PROJECT:     LiberNT API tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Check phase boundaries independently of probe delivery
# COPYRIGHT:   Copyright 2026 LiberNT

import os
import socket
import unittest
from concurrent.futures import ThreadPoolExecutor
from contextlib import redirect_stdout
from io import StringIO

from failover_peer import serve


class FailoverPeerTest(unittest.TestCase):
    def run_cycle(self, drop_down):
        log = StringIO()
        with socket.socket() as tcp, socket.socket(type=socket.SOCK_DGRAM) as udp:
            tcp.bind(("127.0.0.1", 0))
            address = tcp.getsockname()
            tcp.listen(4)
            udp.bind(address)
            reader, writer = os.pipe()
            with redirect_stdout(log), ThreadPoolExecutor(1) as worker, os.fdopen(reader) as control:
                result = worker.submit(serve, tcp, udp, control)
                with os.fdopen(writer, "w", buffering=1) as commands:
                    for phase in range(3):
                        print(phase, file=commands)
                        self.wait_for(log, f"armed {phase}")
                        if phase == 1 and drop_down:
                            continue
                        for kind in (socket.SOCK_STREAM, socket.SOCK_DGRAM):
                            for marker in ("U", "B"):
                                with socket.socket(type=kind) as client:
                                    client.settimeout(3)
                                    client.connect(address)
                                    client.sendall(f"{phase}{marker}".encode())
                                    self.assertEqual(client.recv(4), socket.inet_aton(address[0]))
                    print("done", file=commands)
                self.assertEqual(result.result(timeout=3), not drop_down)
        self.assertIn("baseline 4 of 4", log.getvalue())
        self.assertIn("down 0 of 4" if drop_down else "down 4 of 4", log.getvalue())
        self.assertIn("restored 4 of 4", log.getvalue())

    def wait_for(self, log, marker):
        import time

        deadline = time.monotonic() + 3
        while marker not in log.getvalue():
            if time.monotonic() >= deadline:
                self.fail(f"missing {marker}")
            time.sleep(0.01)

    def test_all_delivered(self):
        self.run_cycle(False)

    def test_no_delivery_while_down(self):
        self.run_cycle(True)


if __name__ == "__main__":
    unittest.main()
