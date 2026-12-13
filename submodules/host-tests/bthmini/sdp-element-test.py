# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     SDP data elements a remote device sends never reach past the response
# COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>
import argparse
import pathlib
import subprocess
import sys
import tempfile

parser = argparse.ArgumentParser()
parser.add_argument('--root', required=True)
parser.add_argument('--cc', required=True)
args = parser.parse_args()
source = (pathlib.Path(args.root) / 'drivers/bluetooth/bthmini/sdp.c').read_text()

start = source.index('static const UCHAR BthSdpBaseUuid')
end = source.index('static\nVOID\nBthSdpSendQuery(')

fixture = r'''
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define VOID void
#define TRUE 1
#define FALSE 0
#define _In_
#define _Out_
#define _In_reads_bytes_(x)
#define RtlEqualMemory(a, b, n) (!memcmp(a, b, n))
#define SDP_TYPE_UINT 1
#define SDP_TYPE_UUID 3
#define SDP_TYPE_SEQUENCE 6
#define SDP_TYPE_ALTERNATIVE 7
#define SDP_ATTRIBUTE_PROTOCOLS 0x0004
#define SDP_UUID_RFCOMM 0x0003
#define SDP_MAX_DEPTH 8
typedef unsigned char UCHAR, *PUCHAR, BOOLEAN;
typedef unsigned short USHORT;
typedef unsigned int ULONG, *PULONG;
@BODY@
static int Failures;
#define CHECK(x) do { if (!(x)) { printf("%s: %s\n", Scenario, #x); Failures++; } } while (0)
static UCHAR Parse(const UCHAR *Data, ULONG Length)
{
    UCHAR *Copy = malloc(Length);
    UCHAR Channel;

    memcpy(Copy, Data, Length);
    Channel = BthSdpParseRecords(Copy, Length);
    free(Copy);
    return Channel;
}
int main(void)
{
    static const UCHAR Good[] = { 0x35, 0x13, 0x35, 0x11, 0x09, 0x00, 0x04, 0x35, 0x0C, 0x35, 0x03, 0x19, 0x01, 0x00,
                                  0x35, 0x05, 0x19, 0x00, 0x03, 0x08, 0x05 };
    static const UCHAR Wrap[] = { 0x35, 0x0E, 0x35, 0x0C, 0x09, 0x00, 0x04, 0x35, 0x07, 0x37, 0xFF, 0xFF, 0xFF, 0xFD, 0x00, 0x00 };
    static const UCHAR Element[] = { 0x37, 0xFF, 0xFF, 0xFF, 0xFF, 0x00 };
    ULONG ValueOffset, ValueLength;
    UCHAR Type;
    const char *Scenario;

    Scenario = "RFCOMM channel of a well-formed record";
    CHECK(Parse(Good, sizeof(Good)) == 5);
    Scenario = "sequence whose 32-bit length wraps";
    CHECK(BthSdpElement(Element, sizeof(Element), &Type, &ValueOffset, &ValueLength) == 0);
    Scenario = "record with an attribute whose 32-bit length wraps";
    CHECK(Parse(Wrap, sizeof(Wrap)) == 0);
    return Failures != 0;
}
'''

program = fixture.replace('@BODY@', source[start:end])
with tempfile.TemporaryDirectory() as directory:
    path = pathlib.Path(directory) / 'test.c'
    path.write_text(program)
    binary = pathlib.Path(directory) / 'test'
    subprocess.run([args.cc, '-std=c11', '-g', '-fsanitize=address', '-Wno-unused', str(path), '-o', str(binary)], check=True)
    result = subprocess.run([str(binary)], capture_output=True, text=True)
    failed = result.returncode != 0
    if failed:
        print(result.stdout, end='')
        print('\n'.join(line for line in result.stderr.splitlines() if 'ERROR' in line))
print('failed' if failed else 'passed')
sys.exit(1 if failed else 0)
