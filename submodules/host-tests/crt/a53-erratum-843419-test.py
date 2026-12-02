# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
# PURPOSE:     Verifies that pefixup removes Cortex-A53 erratum 843419 sequences from ARM64 images
# COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
import argparse
import pathlib
import struct
import subprocess
import sys
import tempfile

parser = argparse.ArgumentParser()
parser.add_argument('--root', required=True)
parser.add_argument('--cc', required=True)
args = parser.parse_args()

root = pathlib.Path(args.root)
failures = 0
checks = 0


def check(condition, message):
    global failures, checks
    checks += 1
    if not condition:
        failures += 1
        print('FAIL ' + message)


TEXT_RVA = 0x1000
CONFIG_RVA = 0x20000


def adrp(rd, pc, target):
    imm = ((target & ~0xFFF) - (pc & ~0xFFF)) >> 12
    imm &= 0x1FFFFF
    return 0x90000000 | ((imm & 3) << 29) | ((imm >> 2) << 5) | rd


def ldr_uimm(rt, rn, offset):
    return 0xF9400000 | ((offset // 8) << 10) | (rn << 5) | rt


def adr_target(insn, pc):
    imm = ((insn >> 29) & 3) | (((insn >> 5) & 0x7FFFF) << 2)
    if imm & (1 << 20):
        imm -= 1 << 21
    if insn & 0x80000000:
        return (pc & ~0xFFF) + (imm << 12)
    return pc + imm


def build(path, machine, text, text_vsize, chpe, code_map=()):
    file_align = 0x200
    text_raw = (len(text) + file_align - 1) & ~(file_align - 1)
    sections = [('.text', TEXT_RVA, text_vsize, text, 0x60000020)]
    config = b''
    if chpe is not None:
        config = struct.pack('<I', 0x140) + bytes(0xC8 - 4) + struct.pack('<Q', chpe) + bytes(0x140 - 0xC8 - 8)
        config += bytes(0x200 - len(config))
        config += struct.pack('<III', 1, CONFIG_RVA + 0x240, len(code_map)) + bytes(0x240 - 0x20C)
        config += b''.join(struct.pack('<II', start | kind, length) for start, length, kind in code_map)
        sections.append(('.rdata', CONFIG_RVA, len(config), config, 0x40000040))
    headers = 0x400
    raw = headers
    table = b''
    body = b''
    for name, rva, vsize, data, chars in sections:
        size = (len(data) + file_align - 1) & ~(file_align - 1)
        table += struct.pack('<8sIIIIIIHHI', name.encode(), vsize, rva, size, raw, 0, 0, 0, 0, chars)
        body += data + bytes(size - len(data))
        raw += size
    optional = struct.pack('<HBBIIIIIQIIHHHHHHIIIIHHQQQQII', 0x20B, 14, 0, text_raw, 0, 0, TEXT_RVA, TEXT_RVA,
                           0x140000000, 0x1000, file_align, 6, 0, 0, 0, 6, 0, 0, 0x30000, headers, 0, 3, 0x8160,
                           0x100000, 0x1000, 0x100000, 0x1000, 0, 16)
    directories = [(0, 0)] * 16
    if chpe is not None:
        directories[10] = (CONFIG_RVA, len(config))
    optional += b''.join(struct.pack('<II', a, b) for a, b in directories)
    coff = struct.pack('<HHIIIHH', machine, len(sections), 0, 0, 0, len(optional), 0x22)
    image = bytearray(headers)
    image[0:2] = b'MZ'
    struct.pack_into('<I', image, 0x3C, 0x80)
    image[0x80:0x84] = b'PE\0\0'
    image[0x84:0x84 + len(coff)] = coff
    image[0x84 + len(coff):0x84 + len(coff) + len(optional)] = optional
    image[0x84 + len(coff) + len(optional):0x84 + len(coff) + len(optional) + len(table)] = table
    path.write_bytes(bytes(image) + body)


def text_words(path):
    data = path.read_bytes()
    return [struct.unpack_from('<I', data, 0x400 + i * 4)[0] for i in range(0, 0x1400 // 4)]


def vsize(path):
    data = path.read_bytes()
    return struct.unpack_from('<I', data, 0x84 + 20 + 240 + 8)[0]


def sequence(site, target):
    words = [0xD503201F] * (0x1400 // 4)
    pc = TEXT_RVA + site
    words[site // 4] = adrp(3, pc, target)
    words[site // 4 + 1] = ldr_uimm(9, 9, 8)
    words[site // 4 + 2] = 0xB9401C0A
    words[site // 4 + 3] = ldr_uimm(4, 3, 0x40)
    return b''.join(struct.pack('<I', w) for w in words)


with tempfile.TemporaryDirectory(prefix='a53-843419-') as tmp:
    path = pathlib.Path(tmp)
    tool = path / 'pefixup'
    subprocess.run([args.cc, '-O1', '-I', str(root / 'sdk/include/host'), str(root / 'sdk/tools/pefixup.c'),
                    '-o', str(tool)], check=True, capture_output=True)

    def run(image):
        return subprocess.run([str(tool), '--checksum', str(image)], capture_output=True, text=True)

    site = 0xFF8
    near = path / 'near.exe'
    build(near, 0xAA64, sequence(site, TEXT_RVA + 0x10000), 0x1400, None)
    run(near)
    words = text_words(near)
    check((words[site // 4] & 0x9F000000) == 0x10000000, 'near ADRP is rewritten as ADR')
    check(adr_target(words[site // 4], TEXT_RVA + site) == (TEXT_RVA + 0x10000) & ~0xFFF, 'ADR gives the ADRP page')
    check(words[site // 4 + 3] == ldr_uimm(4, 3, 0x40), 'near fourth instruction stays in place')

    far = path / 'far.exe'
    build(far, 0xAA64, sequence(site, TEXT_RVA + 0x4000000), 0x1300, None)
    run(far)
    words = text_words(far)
    fourth = TEXT_RVA + site + 12
    branch = words[site // 4 + 3]
    check((branch & 0xFC000000) == 0x14000000, 'far fourth instruction becomes a branch')
    offset = branch & 0x03FFFFFF
    if offset & (1 << 25):
        offset -= 1 << 26
    stub = fourth + offset * 4
    check(stub == TEXT_RVA + 0x1300, 'the patch goes at the end of the section')
    stub_index = (stub - TEXT_RVA) // 4
    stub_words = words[stub_index:stub_index + 2] if 0 <= stub_index < len(words) - 1 else [0, 0]
    check(stub_words[0] == ldr_uimm(4, 3, 0x40), 'the patch holds the fourth instruction')
    back = stub_words[1] & 0x03FFFFFF
    if back & (1 << 25):
        back -= 1 << 26
    check((stub_words[1] & 0xFC000000) == 0x14000000 and stub + 4 + back * 4 == fourth + 4, 'the patch branches back')
    check(vsize(far) == 0x1308, 'the section grows by the patch')
    check(words[site // 4] == adrp(3, TEXT_RVA + site, TEXT_RVA + 0x4000000), 'far ADRP is kept')

    full = path / 'full.exe'
    build(full, 0xAA64, sequence(site, TEXT_RVA + 0x4000000), 0x1400, None)
    before = full.read_bytes()[0x400:0x1800]
    result = run(full)
    check(full.read_bytes()[0x400:0x1800] == before, 'a section with no room is left as it was')
    check('843419' in result.stderr, 'a sequence that cannot be patched is reported')

    other = path / 'other.exe'
    build(other, 0xAA64, sequence(0xFF0, TEXT_RVA + 0x4000000), 0x1300, None)
    before = other.read_bytes()[0x400:0x1800]
    run(other)
    check(other.read_bytes()[0x400:0x1800] == before, 'an ADRP away from the last two words of a page is left alone')

    amd64 = path / 'amd64.exe'
    build(amd64, 0x8664, sequence(site, TEXT_RVA + 0x4000000), 0x1300, None)
    before = amd64.read_bytes()[0x400:0x1800]
    run(amd64)
    check(amd64.read_bytes()[0x400:0x1800] == before, 'an AMD64 image is left alone')

    metadata = 0x140000000 + CONFIG_RVA + 0x200
    hybrid = path / 'hybrid.exe'
    build(hybrid, 0xAA64, sequence(site, TEXT_RVA + 0x10000), 0x1300, metadata,
          [(TEXT_RVA, 0x800, 2), (TEXT_RVA + 0x800, 0xB00, 1)])
    run(hybrid)
    words = text_words(hybrid)
    check((words[site // 4] & 0x9F000000) == 0x10000000, 'an ARM64EC range of an ARM64X image is patched')

    x64 = path / 'x64.exe'
    build(x64, 0xAA64, sequence(site, TEXT_RVA + 0x10000), 0x1300, metadata,
          [(TEXT_RVA, 0x1300, 2)])
    before = x64.read_bytes()[0x400:0x1800]
    run(x64)
    check(x64.read_bytes()[0x400:0x1800] == before, 'an X64 range of an ARM64X image is left alone')

    broken = path / 'broken.exe'
    build(broken, 0xAA64, sequence(site, TEXT_RVA + 0x10000), 0x1300, 0x140000000 + 0x900000)
    before = broken.read_bytes()[0x400:0x1800]
    result = run(broken)
    check(broken.read_bytes()[0x400:0x1800] == before, 'an ARM64X image without a code map is left alone')
    check('code map' in result.stderr, 'an ARM64X image without a code map is reported')

print('a53-erratum-843419: %d checks, %d failures' % (checks, failures))
sys.exit(1 if failures else 0)
