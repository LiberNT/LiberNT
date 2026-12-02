# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
# PURPOSE:     Verifies that the ARM64 compile options keep a load or store away from a 64-bit multiply-accumulate
# COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
import argparse
import pathlib
import re
import subprocess
import sys
import tempfile

parser = argparse.ArgumentParser()
parser.add_argument('--root', required=True)
parser.add_argument('--cc', required=True)
parser.add_argument('--objdump', required=True)
args = parser.parse_args()

cmake = (pathlib.Path(args.root) / 'sdk/cmake/clang.cmake').read_text()
block = re.search(r'^elseif\(ARCH STREQUAL "arm64"\)\n(.*?)^(?:elseif|endif)', cmake, re.M | re.S).group(1)
flags = []
for options in re.findall(r'add_compile_options\((.*)\)', block):
    for token in re.findall(r'(?:(?<=[\s;:"(>])|^)(-m[\w-]+)', options):
        flags.append(token)

MEMORY = re.compile(r'^\s*[0-9a-f]+:\s+(ldr|ldur|ldp|ldnp|ldrsw|ldxr|ldaxr|ldar|str|stur|stp|stnp|stxr|stlxr|stlr|prfm)\b')
MULTIPLY = re.compile(r'^\s*[0-9a-f]+:\s+(madd|msub|smaddl|smsubl|umaddl|umsubl)\s+x')

probe = r'''
long long madd_after_load(long long a, long long b, long long *p) { long long x = *p; return a * b + x; }
long long msub_after_load(long long a, long long b, long long *p) { long long x = *p; return x - a * b; }
long long smaddl_after_load(int a, int b, long long *p) { long long x = *p; return (long long)a * b + x; }
unsigned long long umaddl_after_store(unsigned a, unsigned b, unsigned long long c, unsigned long long *p)
{
    *p = c;
    return (unsigned long long)a * b + c;
}
'''

failures = 0
with tempfile.TemporaryDirectory(prefix='a53-835769-') as tmp:
    path = pathlib.Path(tmp)
    (path / 'probe.c').write_text(probe)
    subprocess.run([args.cc, '--target=aarch64-windows-msvc', '-O2', '-c', str(path / 'probe.c'),
                    '-o', str(path / 'probe.o')] + flags, check=True)
    text = subprocess.run([args.objdump, '-d', '--no-show-raw-insn', str(path / 'probe.o')],
                          capture_output=True, text=True, check=True).stdout
    previous = None
    pairs = 0
    multiplies = 0
    for line in text.splitlines():
        if MULTIPLY.match(line):
            multiplies += 1
            if previous is not None and MEMORY.match(previous):
                pairs += 1
                print('FAIL multiply-accumulate right after a memory access: %s / %s' % (previous.strip(), line.strip()))
        if re.match(r'^\s*[0-9a-f]+:', line):
            previous = line
    if multiplies == 0:
        failures += 1
        print('FAIL the probe produced no 64-bit multiply-accumulate')
    failures += pairs

ketypes = (pathlib.Path(args.root) / 'sdk/include/ndk/arm64/ketypes.h').read_text()
asm_loads = re.findall(r'__asm__ __volatile__\("((?:ldr|ldrb|ldrh|str|strb|strh)[^"]*\[x18[^"]*"[^:]*)', ketypes)
for load in asm_loads:
    if '\\n\\tnop"' not in load:
        failures += 1
        print('FAIL inline asm load or store through x18 is not followed by a nop: %s' % load.strip()[:80])
if not asm_loads:
    failures += 1
    print('FAIL no x18 inline asm accessor found in arm64 ketypes.h')

print('a53-erratum-835769: flags %s, %d failures' % (' '.join(flags), failures))
sys.exit(1 if failures else 0)
