#!/usr/bin/env python3
# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Drive shutdown, FIN, and delivery callbacks in fixed order
# COPYRIGHT:   Copyright 2026 Igor Zateryukin <xor2003@users.noreply.github.com>

import argparse
from pathlib import Path
import re
import subprocess
import tempfile

parser = argparse.ArgumentParser()
parser.add_argument('--root', type=Path, required=True)
parser.add_argument('--cc', required=True)
args = parser.parse_args()
tcp = args.root / 'drivers/network/tcpip/ip/transport/tcp'
with tempfile.TemporaryDirectory() as temp:
    header = Path(temp) / 'shutdown.inc'
    with header.open('w') as out:
        for file, functions in [('event.c', ['CompleteShutdownRequestsInState', 'FlushShutdownQueue',
                                              'FlushAllQueues', 'TCPFinEventHandler']),
                                ('tcp.c', ['TCPDisconnectDeliveredWorker', 'TCPDisconnectDeliveredCallback',
                                           'TCPDisconnectSentWorker', 'TCPDisconnect'])]:
            source = (tcp / file).read_text()
            for name in functions:
                match = re.search(r'^(?:VOID|NTSTATUS)\s+' + name + r'\s*\(.*?^\}', source, re.M | re.S)
                if match:
                    out.write(match.group() + '\n')
    binary = Path(temp) / 'shutdown'
    subprocess.run([args.cc, '-std=c11', '-Wall', '-Werror', '-I', temp,
                    Path(__file__).with_name('t_tcp_shutdown.c'), '-o', binary], check=True)
    subprocess.run([binary], check=True)
