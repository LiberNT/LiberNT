#!/usr/bin/env python3
# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
# PURPOSE:     The loader log and the console mirror reach a firmware serial port in whole writes, not one character per call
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
source = (pathlib.Path(args.root) / 'bootloader/uefi/serial.c').read_text()

WANTED = ('UefiSerialWriteBytes', 'UefiSerialWritePort', 'UefiSerialPutChar', 'UefiSerialMirror', 'FwDebugPrint')
functions = []
for name in WANTED:
    match = re.search(r'^(?:static\n)?VOID\n' + name + r'\(.*?^\}\n', source, re.M | re.S)
    if match:
        functions.append(match.group(0))
    elif name not in ('UefiSerialWriteBytes',):
        raise RuntimeError(f'{name} not found in bootloader/uefi/serial.c')
defines = ''.join(m.group(0) + '\n' for m in re.finditer(r'^#define UEFI_SERIAL_\w+ .*$', source, re.M))

fixture = r'''
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
typedef unsigned char BOOLEAN, UCHAR;
typedef char CHAR;
typedef const char *PCSTR;
typedef unsigned short CHAR16, WCHAR;
typedef const CHAR16 *PCWSTR;
typedef unsigned int ULONG;
typedef size_t UINTN, SIZE_T;
typedef UINTN EFI_STATUS;
typedef void *EFI_HANDLE;
#define VOID void
#define TRUE 1
#define FALSE 0
#define UNICODE_NULL 0
#define ANSI_NULL 0
#define _In_
#define _In_z_
#define _In_reads_bytes_(x)
#define _In_reads_(x)
#define ASSERT(c) do { if (!(c)) { printf("FAIL assert %s\n", #c); exit(1); } } while (0)
#define RTL_NUMBER_OF(a) (sizeof(a) / sizeof((a)[0]))
#define EISA_PNP_ID(x) (x)
typedef struct _EFI_SERIAL_IO_PROTOCOL EFI_SERIAL_IO_PROTOCOL;
struct _EFI_SERIAL_IO_PROTOCOL { EFI_STATUS (*Write)(EFI_SERIAL_IO_PROTOCOL*, UINTN*, VOID*); };
typedef struct { EFI_STATUS (*OutputString)(VOID*, CHAR16*); } CONOUT;
typedef struct { CONOUT* ConOut; } EFI_SYSTEM_TABLE;

static int Failures;
#define CHECK(c, ...) do { if (!(c)) { printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); Failures++; } } while (0)

static unsigned long Writes;
static char Received[4096];
static size_t ReceivedLength;
static char Direct[4096];
static size_t DirectLength;

static EFI_STATUS PortWrite(EFI_SERIAL_IO_PROTOCOL* This, UINTN* Size, VOID* Buffer)
{
    (void)This;
    Writes++;
    if (ReceivedLength + *Size < sizeof(Received))
    {
        memcpy(Received + ReceivedLength, Buffer, *Size);
        ReceivedLength += *Size;
    }
    return 0;
}

static EFI_SERIAL_IO_PROTOCOL Port = { PortWrite };
static EFI_SYSTEM_TABLE Table;
static EFI_SYSTEM_TABLE* GlobalSystemTable = &Table;
static volatile BOOLEAN BootServicesExitedFlag;
static BOOLEAN FwDebugEnabled = TRUE;
static BOOLEAN FwDebugScreen;
static VOID (*FwLateDebugPutChar)(UCHAR Character);
static EFI_SERIAL_IO_PROTOCOL* UefiSerialPorts[16] = { &Port };
static ULONG UefiSerialCount = 1;
static BOOLEAN UefiSerialProbed = TRUE;
static BOOLEAN UefiSerialUseConsole;
static BOOLEAN UefiSerialConsoleWritten;
static BOOLEAN UefiSerialDirect;

static VOID UefiSerialProbe(VOID) { }
static BOOLEAN UefiSerialIsConsole(VOID) { return FALSE; }
static VOID UdpLogWrite(PCSTR Text) { (void)Text; }
static VOID BootLogWrite(PCSTR Text) { (void)Text; }
static BOOLEAN FwArchDebugPutChar(UCHAR Character)
{
    if (DirectLength + 1 < sizeof(Direct))
        Direct[DirectLength++] = (char)Character;
    return TRUE;
}

static VOID Reset(VOID)
{
    Writes = 0;
    ReceivedLength = DirectLength = 0;
    memset(Received, 0, sizeof(Received));
    memset(Direct, 0, sizeof(Direct));
}
'''

tests = r'''
int main(void)
{
    static const CHAR16 Menu[] = { 'B', 'o', 'o', 't', ' ', 'm', 'e', 'n', 'u', '\r', '\n', 0 };
    static const char Line[] = "OS loader: reading the boot entry\n";
    char Long[301];
    CHAR16 Wide[301];
    unsigned i;

    Reset();
    FwDebugPrint(Line);
    CHECK(Writes == 1, "a %u-character log line took %lu serial writes", (unsigned)strlen(Line), Writes);
    CHECK(ReceivedLength == strlen(Line) + 1 && !memcmp(Received, "OS loader: reading the boot entry\r\n", ReceivedLength),
          "the port received '%.*s'", (int)ReceivedLength, Received);

    Reset();
    memset(Long, 'x', 300);
    Long[299] = '\n';
    Long[300] = 0;
    FwDebugPrint(Long);
    CHECK(Writes >= 1 && Writes <= 4, "a 300-character log line took %lu serial writes", Writes);
    CHECK(ReceivedLength == 301 && Received[299] == '\r' && Received[300] == '\n' && Received[298] == 'x',
          "the port received %u bytes for the 300-character line", (unsigned)ReceivedLength);

    Reset();
    UefiSerialMirror(Menu);
    CHECK(Writes == 1, "an 11-character console string took %lu serial writes", Writes);
    CHECK(ReceivedLength == 11 && !memcmp(Received, "Boot menu\r\n", 11),
          "the port received '%.*s'", (int)ReceivedLength, Received);

    Reset();
    for (i = 0; i < 300; i++)
        Wide[i] = 'y';
    Wide[300] = 0;
    UefiSerialMirror(Wide);
    CHECK(Writes >= 1 && Writes <= 4 && ReceivedLength == 300, "a 300-character console string took %lu writes for %u bytes",
          Writes, (unsigned)ReceivedLength);

    Reset();
    UefiSerialDirect = TRUE;
    FwDebugPrint(Line);
    CHECK(DirectLength == strlen(Line) + 1 && !memcmp(Direct, "OS loader: reading the boot entry\r\n", DirectLength),
          "the direct UART received '%.*s'", (int)DirectLength, Direct);
    CHECK(ReceivedLength == strlen(Line) + 1, "the firmware port received %u bytes next to the direct UART",
          (unsigned)ReceivedLength);
    UefiSerialDirect = FALSE;

    printf("serial log writes: %s\n", Failures ? "FAIL" : "PASS");
    return Failures != 0;
}
'''

with tempfile.TemporaryDirectory() as directory:
    work = pathlib.Path(directory)
    (work / 'serial.c').write_text(fixture + defines + '\n'.join(functions) + tests)
    binary = work / 'serial-test'
    build = subprocess.run([args.cc, '-std=gnu11', '-O1', '-g', '-Wall', '-Wno-unused-function', '-Wno-unused-variable',
                            '-fsanitize=address,undefined', str(work / 'serial.c'), '-o', str(binary)],
                           capture_output=True, text=True)
    if build.returncode != 0:
        print(build.stdout + build.stderr)
        print('FAIL the serial log does not build against the fake firmware')
        sys.exit(1)
    run = subprocess.run([str(binary)], capture_output=True, text=True, timeout=60, env={'ASAN_OPTIONS': 'detect_leaks=0'})
    sys.stdout.write(run.stdout + run.stderr)
    sys.exit(run.returncode)
