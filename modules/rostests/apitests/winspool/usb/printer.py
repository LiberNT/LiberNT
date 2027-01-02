# PROJECT:     LiberNT printing tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     USB printer class 1.1 fixture on a local QEMU usb-redir socket
# COPYRIGHT:   Copyright 2026 LiberNT
"""Run with QEMU -chardev socket,id=p,path=printer.sock,server=on,wait=off
-device usb-redir,chardev=p. Output is the exact bulk OUT stream.
"""
import argparse
import socket
import struct
from pathlib import Path

VID, PID = 0x1209, 0x0001  # pid.codes test ID, never used for driver matching
DEVICE = struct.pack('<BBHBBBBHHHBBBB', 18, 1, 0x200, 0, 0, 0, 64, VID, PID, 0x100, 1, 2, 3, 1)
CONFIG = bytes.fromhex('09 02 20 00 01 01 00 80 32 09 04 00 00 02 07 01 02 00'
                       ' 07 05 01 02 00 02 00 07 05 82 02 00 02 00')
DEVICE_ID = b'MFG:LiberNT;MDL:USB Test Printer;CLS:PRINTER;CMD:PDF;DES:LiberNT USB Test Printer;'
ID_RESPONSE = struct.pack('>H', len(DEVICE_ID) + 2) + DEVICE_ID
STRINGS = ('', 'LiberNT', 'USB Test Printer', 'LNTUSB001')
DESCRIPTORS = {0x100: DEVICE, 0x200: CONFIG, 0x300: bytes.fromhex('04 03 09 04'),
               0x600: bytes.fromhex('0a 06 00 02 00 00 00 40 01 00')}
DESCRIPTORS[0x700] = bytes([9, 7]) + CONFIG[2:22] + bytes([64, 0]) + CONFIG[24:29] + bytes([64, 0, 0])
for i, name in enumerate(STRINGS[1:], 1):
    value = name.encode('utf-16le')
    DESCRIPTORS[0x300 + i] = bytes((len(value)+2, 3)) + value


def control(rt, req, val, idx, status):
    if (rt, req) == (0x80, 6):
        return DESCRIPTORS.get(val)
    if req == 0 and rt in (0x80, 0x81, 0x82):
        return bytes(2)
    if (rt, req) in ((2, 1), (0, 5), (0x21, 2), (0x23, 2)):
        return b''
    if (rt, req, val, idx) == (0xa1, 0, 0, 0):
        return ID_RESPONSE
    if (rt, req, idx) == (0xa1, 1, 0):
        return bytes([status])
    return None


def serve(sock, out, state, fault=None):
    stream = sock.makefile('rb')

    def receive(size):
        data = stream.read(size)
        if len(data) != size:
            raise EOFError
        return data

    def send(kind, ident, payload):
        sock.sendall(struct.pack('<IIQ', kind, len(payload), ident) + payload)

    kind, length, _ = struct.unpack('<III', receive(12))
    if kind or not 68 <= length <= 4096:
        raise ValueError('Invalid usbredir hello')
    caps = struct.unpack_from('<I', receive(length), 64)[0]
    # Use 64-bit IDs, extended lengths, packet sizes and device revision.
    if caps & 0x72 != 0x72:
        raise ValueError('QEMU lacks required usbredir capabilities')
    sock.sendall(struct.pack('<III64sI', 0, 68, 0, b'LiberNT printer', 0x72))
    interfaces = struct.pack('<I32s32s32s32s', 1, b'', bytes([7]), bytes([1]), bytes([2]))
    types, sizes = [255]*32, [0]*32
    for slot in (0, 16, 1, 18):
        types[slot] = 0 if slot % 16 == 0 else 2
        sizes[slot] = 64 if slot % 16 == 0 else 512
    send(4, 0, interfaces)
    send(5, 0, bytes(types) + bytes(64) + struct.pack('<32H', *sizes))
    send(1, 0, struct.pack('<BBBBHHH', 2, 0, 0, 0, VID, PID, 0x100))
    config = 0
    acknowledged = 0
    print('connected', flush=True)
    while True:
        kind, size, ident = struct.unpack('<IIQ', receive(16))
        if size > 16*1024*1024:
            raise ValueError('Oversized packet')
        data = receive(size)
        mode = state.read_text().strip() if state.exists() else 'ready'
        if kind == 3:
            config = 0
        elif kind in (6, 7):
            if kind == 6:
                config = data[0]
            send(8, ident, bytes([0, config]))
            print('configuration', config, flush=True)
        elif kind in (9, 10):
            send(11, ident, bytes([0, data[0], 0]))
        elif kind == 100:
            ep, req, rt, _, val, idx, count = struct.unpack_from('<BBBBHHH', data)
            if fault == 'paper' and (rt, req) == (0xa1, 1) and count:
                print('fault paper', flush=True)
                mode = 'paper'
                fault = None
            reply = control(rt, req, val, idx, 0x38 if mode == 'paper' else 0x18)
            body = (reply or b'')[:count]
            print('control', hex(rt), req, hex(val), idx, count, len(body), flush=True)
            send(100, ident, struct.pack('<BBBBHHH', ep, req, rt, 4 if reply is None else 0,
                                        val, idx, len(body)) + body)
        elif kind == 101:
            ep, _, low, sid, high = struct.unpack_from('<BBHIH', data)
            length = low + (high << 16)
            ok = ep == 1 and config == 1 and len(data) == 10 + length and mode == 'ready'
            if ok and length and fault == 'stall':
                print('fault stall', flush=True)
                ok = False
                fault = None
            if ok and length and fault == 'disconnect' and acknowledged:
                print(f'fault disconnect after {acknowledged} before {length}', flush=True)
                sock.shutdown(socket.SHUT_RDWR)
                return True
            if ok:
                out.write(data[10:])
                out.flush()
            print('bulk', length, 'ok' if ok else 'stall', flush=True)
            send(101, ident, struct.pack('<BBHIH', ep, 0 if ok else 4, low if ok else 0,
                                        sid, high if ok else 0))
            if ok:
                acknowledged += length
        elif kind != 21:
            print('other', kind, flush=True)


def capture_connection(path, capture, state, fault=None):
    with socket.socket(socket.AF_UNIX) as conn, open(capture, 'xb') as output:
        conn.connect(path)
        try:
            return serve(conn, output, state, fault)
        except (EOFError, ConnectionResetError, BrokenPipeError):
            return False


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('socket')
    parser.add_argument('capture')
    parser.add_argument('--state', type=Path, default=Path('printer.state'))
    parser.add_argument('--device-id', type=Path, help='IEEE 1284 text to advertise')
    parser.add_argument('--fault', choices=('paper', 'stall', 'disconnect'))
    parser.add_argument('--recovery-capture', type=Path,
                        help='new capture after the deliberate mid-transfer disconnect')
    args = parser.parse_args()
    if bool(args.recovery_capture) != (args.fault == 'disconnect'):
        parser.error('--recovery-capture is required only with --fault disconnect')
    if args.device_id:
        identity = args.device_id.read_bytes().strip()
        if not 1 <= len(identity) <= 1022:
            parser.error('device ID must contain 1 to 1022 bytes')
        ID_RESPONSE = struct.pack('>H', len(identity) + 2) + identity
    disconnected = capture_connection(args.socket, args.capture, args.state, args.fault)
    if args.fault == 'disconnect':
        if not disconnected:
            parser.exit(1, 'printer disconnected before the injected transfer fault\n')
        capture_connection(args.socket, args.recovery_capture, args.state)
