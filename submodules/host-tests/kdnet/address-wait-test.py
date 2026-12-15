# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     The network debugger broadcasts in the clear only when the load options ask for it
# COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>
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
root = pathlib.Path(args.root) / 'drivers/base/kdnet'
source = (root / 'kdnet.c').read_text()
header = (root / 'kdnet.h').read_text()

start = source.index('static\nBOOLEAN\nKdpHostUnresolved(')
end = source.index('static\nVOID\nKdpGatherEntropy(')
options = header[header.index('typedef struct _KDNET_OPTIONS'):]
options = options[:options.index('} KDNET_OPTIONS, *PKDNET_OPTIONS;')] + '} KDNET_OPTIONS, *PKDNET_OPTIONS;\n'
defines = '\n'.join(line for line in header.splitlines()
                    if re.match(r'#define (KDNET_(DEFAULT_PORT|DEFAULT_HOST|KEY_TEXT_SIZE|HOST_NAME_SIZE|SECOND)|KDNET_IP\()', line))
defines += '\n' + '\n'.join(line for line in source[:start].splitlines() if line.startswith('#define KDNET_'))

fixture = r'''
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define VOID void
#define TRUE 1
#define FALSE 0
#define NTAPI
#define ANSI_NULL 0
#define PCI_MAX_DEVICES 32
#define PCI_MAX_FUNCTION 8
#define _In_
#define _Inout_opt_z_
#define _Out_writes_(x)
#define RtlZeroMemory(d, n) memset(d, 0, n)
#define RtlCopyMemory(d, s, n) memcpy(d, s, n)
typedef unsigned char BOOLEAN, UCHAR, *PUCHAR;
typedef char CHAR, *PCHAR;
typedef const char *PCSTR;
typedef unsigned short USHORT;
typedef unsigned int ULONG, *PULONG;
typedef long LONG;
typedef unsigned long long ULONG64;
typedef size_t SIZE_T;
typedef void (*PKD_TERMINAL_HOST_PROMPT)(PCSTR);
typedef struct { PKD_TERMINAL_HOST_PROMPT ShowPrompt; } KD_TERMINAL_HOST;
@DEFINES@
@OPTIONS@
static KDNET_OPTIONS KdNetOptions;
static volatile LONG KdNetReady = 1;
static BOOLEAN KdNetNative;
static BOOLEAN KdNetBroadcasting;
static KD_TERMINAL_HOST KdNetHost;
static ULONG KdIpAddress;
static BOOLEAN KdNicLinkState;
static ULONG64 Clock;
static BOOLEAN KdpInService, KdpHostShown;
#if DBG
static ULONG64 KdpLinkSince;
#endif
static ULONG64 KdNetTime(void) { return Clock; }
static BOOLEAN KdNicReceive(PUCHAR *Frame, PULONG Length, PULONG Handle) { (void)Frame; (void)Length; (void)Handle; return FALSE; }
static void KdIpInput(PUCHAR Frame, ULONG Length) { (void)Frame; (void)Length; }
static void KdNicRelease(ULONG Handle) { (void)Handle; }
static void KdIpTimer(ULONG64 Now) { (void)Now; }
static void KdNativeTimer(ULONG64 Now) { (void)Now; }
static void KdSessionTimer(ULONG64 Now) { (void)Now; }
@BODY@
static int Failures;
static BOOLEAN Run(const char *Text, BOOLEAN Address)
{
    char Options[256];
    ULONG Second;
    BOOLEAN Broadcast = FALSE;

    strcpy(Options, Text);
    KdpParseOptions(Options);
    KdIpAddress = Address ? KDNET_IP(10, 0, 0, 2) : 0;
    KdNicLinkState = TRUE;
    for (Clock = 0, Second = 0; Second < 120; Second++, Clock += KDNET_SECOND)
    {
        KdNetService();
        Broadcast |= KdNetBroadcasting;
    }
    return Broadcast;
}
static void Expect(const char *Text, BOOLEAN Address, BOOLEAN Expected)
{
    BOOLEAN Broadcast = Run(Text, Address);
    if (Broadcast != Expected)
    {
        printf("%s%s: broadcasts in the clear %d, expected %d\n", Text, Address ? " (address)" : " (no address)", Broadcast, Expected);
        Failures++;
    }
}
int main(void)
{
    Expect("DEBUG DEBUGPORT=NET", FALSE, FALSE);
    Expect("DEBUG DEBUGPORT=NET", TRUE, FALSE);
    Expect("DEBUG DEBUGPORT=NET HOST_IP=10.0.2.2", FALSE, FALSE);
    Expect("DEBUG DEBUGPORT=NET HOST_NAME=libernt.com HOST_PORT=50000", FALSE, FALSE);
    Expect("DEBUG DEBUGPORT=NET ENCRYPTION_KEY=a.b.c.d", FALSE, FALSE);
    Expect("DEBUG DEBUGPORT=NET LOCAL_BROADCAST=1", FALSE, TRUE);
    Expect("DEBUG DEBUGPORT=NET LOCAL_BROADCAST=0", FALSE, FALSE);
    return Failures != 0;
}
'''

program = (fixture.replace('@DEFINES@', defines).replace('@OPTIONS@', options)
           .replace('@BODY@', source[start:end]))
failed = False
with tempfile.TemporaryDirectory() as directory:
    for name, flags in (('debug', ['-DDBG=1']), ('remote assistance', ['-DDBG=1', '-DREMOTE_ASSISTANCE'])):
        path = pathlib.Path(directory) / 'test.c'
        path.write_text(program)
        binary = pathlib.Path(directory) / 'test'
        subprocess.run([args.cc, '-std=c11', '-Wno-unused', *flags, str(path), '-o', str(binary)], check=True)
        result = subprocess.run([str(binary)], capture_output=True, text=True)
        if result.returncode:
            print(name + ':\n' + result.stdout, end='')
            failed = True
print('failed' if failed else 'passed')
sys.exit(1 if failed else 0)
