# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
# PURPOSE:     Verifies that the ARM64 READ/WRITE_REGISTER accessors fence before the access as the WDK does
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
args = parser.parse_args()

text = (pathlib.Path(args.root) / 'sdk/include/xdk/iofuncs.h').read_text()
start = text.index('#if (defined(_M_ARM64) || defined(_M_ARM64EC)) && !defined(NO_PORT_MACROS)')
end = text.index('#endif', text.index('WRITE_REGISTER_BUFFER_ULONG64(', start))
block = text[start:end]
block = block[block.index('#endif', block.index('_ARM64_REGISTER_STORE_BARRIER')) + len('#endif'):]
block = block.replace('FORCEINLINE', 'static inline')

types = {'UCHAR': 'uint8_t', 'USHORT': 'uint16_t', 'ULONG': 'uint32_t', 'ULONG64': 'uint64_t'}
calls = []
for name, kind in re.findall(r'\n((?:READ|WRITE)_REGISTER_(UCHAR|USHORT|ULONG64|ULONG))\(', block):
    calls.append('    TestValue_%s(%s, "%s");' % ('READ' if name.startswith('READ') else 'WRITE', kind, name))
for name, kind in re.findall(r'\n((?:READ|WRITE)_REGISTER_BUFFER_(UCHAR|USHORT|ULONG64|ULONG))\(', block):
    calls.append('    TestBuffer_%s(%s, "%s");' % ('READ' if name.startswith('READ') else 'WRITE', kind, name))

fixture = r'''
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define VOID void
#define IN
#define OUT
typedef uint8_t UCHAR, *PUCHAR;
typedef uint16_t USHORT, *PUSHORT;
typedef uint32_t ULONG, *PULONG;
typedef uint64_t ULONG64, *PULONG64;
typedef void *PVOID;

static unsigned Checks, Failures;
#define CHECK(e) do { Checks++; if (!(e)) { Failures++; printf("FAIL %%s:%%d %%s (%%s)\n", __FILE__, __LINE__, #e, Name); } } while (0)

static const char *Name;
static volatile uint64_t Register;
static uint64_t Seen[8];
static char Kind[8];
static unsigned Barriers;

static void Barrier(char K)
{
    if (Barriers < 8)
    {
        Kind[Barriers] = K;
        Seen[Barriers] = Register;
    }
    Barriers++;
    if (K == 'S')
        Register = 0x5a5a5a5a5a5a5a5aULL;
}

#define _ARM64_REGISTER_ACCESS_BARRIER() Barrier('S')
#define _ARM64_REGISTER_LOAD_BARRIER() Barrier('L')
#define _ARM64_REGISTER_STORE_BARRIER() Barrier('W')
#define WriteUCharNoFence(p, v) (*(p) = (v))
#define WriteUShortNoFence(p, v) (*(p) = (v))
#define WriteULongNoFence(p, v) (*(p) = (v))
#define WriteULong64NoFence(p, v) (*(p) = (v))
#define ReadUCharNoFence(p) (*(p))
#define ReadUShortNoFence(p) (*(p))
#define ReadULongNoFence(p) (*(p))
#define ReadULong64NoFence(p) (*(p))
#define ReadPointerNoFence(p) (*(p))

%(block)s

#define TestValue_READ(T, N) do { \
    T Value; Name = N; Register = 0x1111111111111111ULL; Barriers = 0; \
    Value = READ_REGISTER_##T((volatile T *)&Register); \
    CHECK(Barriers == 2 && Kind[0] == 'S' && Kind[1] == 'L'); \
    CHECK(Value == (T)0x5a5a5a5a5a5a5a5aULL); \
} while (0)

#define TestValue_WRITE(T, N) do { \
    Name = N; Register = 0x1111111111111111ULL; Barriers = 0; \
    WRITE_REGISTER_##T((volatile T *)&Register, (T)0x2222222222222222ULL); \
    CHECK(Barriers == 2 && Kind[0] == 'S' && Kind[1] == 'W'); \
    CHECK(Seen[0] == 0x1111111111111111ULL); \
    CHECK((T)Register == (T)0x2222222222222222ULL); \
} while (0)

#define TestBuffer_READ(T, N) do { \
    T Buffer[3] = { 0 }; Name = N; Register = 0x1111111111111111ULL; Barriers = 0; \
    READ_REGISTER_BUFFER_##T((volatile T *)&Register, Buffer, 3); \
    CHECK(Barriers >= 2 && Kind[0] == 'S' && Kind[Barriers - 1] == 'L'); \
    CHECK(Buffer[0] == (T)0x5a5a5a5a5a5a5a5aULL); \
} while (0)

#define TestBuffer_WRITE(T, N) do { \
    T Buffer[3] = { (T)0x2222222222222222ULL, (T)0x3333333333333333ULL, (T)0x4444444444444444ULL }; \
    Name = N; Register = 0x1111111111111111ULL; Barriers = 0; \
    WRITE_REGISTER_BUFFER_##T((volatile T *)&Register, Buffer, 3); \
    CHECK(Barriers >= 2 && Kind[0] == 'S' && Kind[Barriers - 1] == 'W'); \
    CHECK(Seen[0] == 0x1111111111111111ULL); \
} while (0)

int main(void)
{
%(calls)s
    printf("arm64-register-access: %%u accessors, %%u checks, %%u failures\n", %(count)d, Checks, Failures);
    return Failures != 0;
}
'''

source = fixture % {'block': block, 'calls': '\n'.join(calls), 'count': len(calls)}

with tempfile.TemporaryDirectory(prefix='arm64-register-access-') as tmp:
    path = pathlib.Path(tmp)
    (path / 'test.c').write_text(source)
    subprocess.run([args.cc, '-std=gnu11', '-O1', '-Wall', '-Wno-unused-function', '-Wno-unused-variable',
                    str(path / 'test.c'), '-o', str(path / 'test')], check=True)
    result = subprocess.run([str(path / 'test')], capture_output=True, text=True, timeout=60)
    print(result.stdout, end='')
    if result.returncode != 0 or len(calls) != 16:
        if len(calls) != 16:
            print('FAIL expected 16 fenced accessors, found %d' % len(calls))
        raise SystemExit(1)
