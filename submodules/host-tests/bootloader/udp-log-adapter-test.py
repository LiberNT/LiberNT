#!/usr/bin/env python3
# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
# PURPOSE:     The UDP log never waits on a sent frame and keeps the adapter initialized across the boot manager's own loader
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
root = pathlib.Path(args.root)

udplog = re.sub(r'^#include [<"].*$', '', (root / 'bootloader/net/udplog.c').read_text(), flags=re.M)
platform = (root / 'bootloader/uefi/platform.c').read_text()
start = re.search(r'^FwStartImage\(.*?^\}\n', platform, re.M | re.S)
if not start:
    raise RuntimeError('FwStartImage not found in bootloader/uefi/platform.c')
before, sep, after = start.group(0).partition('BootServices->StartImage(Handle, NULL, NULL);')
if not sep:
    raise RuntimeError('FwStartImage does not start the image')
before_calls = re.findall(r'^\s*(UdpLog\w+\(\);)', before.rsplit('LoadOptionsSize', 1)[-1], re.M)
after_calls = re.findall(r'^\s*(UdpLog\w+\(\);)', after.split('*Cancelled', 1)[0], re.M)

EXPORTS = ('UdpLogOpen', 'UdpLogClose', 'UdpLogWrite', 'UdpLogSuspend', 'UdpLogResume',
           'UdpLogRecycleForeign', 'UdpLogForeignRecycle')

header = r'''
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
typedef unsigned char BOOLEAN, UCHAR, UINT8, *PUCHAR;
typedef char CHAR;
typedef const char *PCSTR;
typedef unsigned short USHORT, UINT16;
typedef unsigned int ULONG, UINT32;
typedef uint64_t UINT64;
typedef size_t UINTN, SIZE_T;
typedef intptr_t INTN;
typedef UINTN EFI_STATUS, EFI_TPL;
typedef void *EFI_HANDLE, *PVOID;
#define VOID void
#define TRUE 1
#define FALSE 0
#define _In_
#define _Out_
#define _In_opt_
#define _Inout_
#define _In_reads_bytes_(x)
#define _Out_writes_bytes_(x)
#define _Inout_updates_bytes_(x)
#define _In_z_
#define min(a, b) ((a) < (b) ? (a) : (b))
#define RtlZeroMemory(d, l) memset((d), 0, (l))
#define RtlFillMemory(d, l, v) memset((d), (v), (l))
#define RtlCopyMemory(d, s, l) memcpy((d), (s), (l))
#define RtlMoveMemory(d, s, l) memmove((d), (s), (l))
#define RtlEqualMemory(a, b, l) (memcmp((a), (b), (l)) == 0)
#define ASSERT(c) do { if (!(c)) { printf("FAIL assert %s:%d %s\n", __FILE__, __LINE__, #c); exit(1); } } while (0)
#define EFI_ERROR_BIT ((UINTN)1 << (sizeof(UINTN) * 8 - 1))
#define EFI_SUCCESS 0
#define EFI_INVALID_PARAMETER (EFI_ERROR_BIT | 2)
#define EFI_UNSUPPORTED (EFI_ERROR_BIT | 3)
#define EFI_NOT_READY (EFI_ERROR_BIT | 6)
#define EFI_NOT_STARTED (EFI_ERROR_BIT | 19)
#define EFI_NOT_FOUND (EFI_ERROR_BIT | 14)
#define EFI_ERROR(s) ((INTN)(s) < 0)
#define TPL_APPLICATION 4
#define TPL_CALLBACK 8
#define TPL_NOTIFY 16
#define TPL_HIGH_LEVEL 31
typedef struct { UINT32 Data1; UINT16 Data2; UINT16 Data3; UINT8 Data4[8]; } EFI_GUID;
#define EFI_SIMPLE_NETWORK_PROTOCOL_GUID { 0xA19832B9, 0xAC25, 0x11D3, { 0x9A, 0x2D, 0x00, 0x90, 0x27, 0x3F, 0xC1, 0x4D } }
typedef enum { ByProtocol = 2 } EFI_LOCATE_SEARCH_TYPE;
typedef enum { EFI_NATIVE_INTERFACE } EFI_INTERFACE_TYPE;
typedef enum { EfiSimpleNetworkStopped, EfiSimpleNetworkStarted, EfiSimpleNetworkInitialized } EFI_SIMPLE_NETWORK_STATE;
typedef struct { UINT8 Addr[32]; } EFI_MAC_ADDRESS;
typedef struct
{
    UINT32 State;
    UINT32 HwAddressSize;
    UINT32 MediaHeaderSize;
    EFI_MAC_ADDRESS CurrentAddress;
    BOOLEAN MediaPresentSupported;
    BOOLEAN MediaPresent;
} EFI_SIMPLE_NETWORK_MODE;
typedef struct _EFI_SIMPLE_NETWORK_PROTOCOL EFI_SIMPLE_NETWORK_PROTOCOL;
struct _EFI_SIMPLE_NETWORK_PROTOCOL
{
    EFI_STATUS (*Start)(EFI_SIMPLE_NETWORK_PROTOCOL*);
    EFI_STATUS (*Stop)(EFI_SIMPLE_NETWORK_PROTOCOL*);
    EFI_STATUS (*Initialize)(EFI_SIMPLE_NETWORK_PROTOCOL*, UINTN, UINTN);
    EFI_STATUS (*Shutdown)(EFI_SIMPLE_NETWORK_PROTOCOL*);
    EFI_STATUS (*GetStatus)(EFI_SIMPLE_NETWORK_PROTOCOL*, UINT32*, VOID**);
    EFI_STATUS (*Transmit)(EFI_SIMPLE_NETWORK_PROTOCOL*, UINTN, UINTN, VOID*, VOID*, VOID*, UINT16*);
    EFI_SIMPLE_NETWORK_MODE* Mode;
};
typedef struct
{
    EFI_TPL (*RaiseTPL)(EFI_TPL);
    VOID (*RestoreTPL)(EFI_TPL);
    EFI_STATUS (*LocateHandleBuffer)(EFI_LOCATE_SEARCH_TYPE, EFI_GUID*, VOID*, UINTN*, EFI_HANDLE**);
    EFI_STATUS (*HandleProtocol)(EFI_HANDLE, EFI_GUID*, VOID**);
    EFI_STATUS (*InstallProtocolInterface)(EFI_HANDLE*, EFI_GUID*, EFI_INTERFACE_TYPE, VOID*);
    EFI_STATUS (*UninstallProtocolInterface)(EFI_HANDLE, EFI_GUID*, VOID*);
    EFI_STATUS (*FreePool)(VOID*);
    EFI_STATUS (*Stall)(UINTN);
} EFI_BOOT_SERVICES;
typedef struct { EFI_BOOT_SERVICES* BootServices; } EFI_SYSTEM_TABLE;
extern EFI_SYSTEM_TABLE* GlobalSystemTable;
extern BOOLEAN FwDebugEnabled;
extern volatile BOOLEAN BootServicesExitedFlag;
PVOID FwAllocatePages(SIZE_T Size);
VOID FwFreePages(PVOID Base, SIZE_T Size);
VOID UefiLattePandaFixMac(EFI_SIMPLE_NETWORK_PROTOCOL* Snp);
'''

prototypes = ''.join(f'ULONG Parent{n}(); ULONG Child{n}();\n' for n in ('UdpLogOpen',)) + ''.join(
    f'VOID Parent{n}(); VOID Child{n}();\n' for n in ('UdpLogClose', 'UdpLogSuspend', 'UdpLogResume')) + \
    'VOID ParentUdpLogWrite(PCSTR); VOID ChildUdpLogWrite(PCSTR);\n' \
    'VOID ParentStartChild(VOID (*Child)(VOID));\nextern const unsigned long ParentRecyclePolls, ParentTxBuffers;\n'

firmware = r'''
#include "fw.h"
#define MAX_FRAMES 4096
#define MAX_PENDING 256
static int Failures;
#define CHECK(c, ...) do { if (!(c)) { printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); Failures++; } } while (0)

static EFI_SIMPLE_NETWORK_MODE Mode;
static EFI_SIMPLE_NETWORK_PROTOCOL Snp;
static UCHAR AdapterHandle;
static EFI_GUID Installed;
static VOID* InstalledInterface;
static BOOLEAN HaveInstalled;
static EFI_TPL Tpl = TPL_APPLICATION;
static unsigned long Starts, Stops, Initializes, Shutdowns, Transmits, GetStatuses, Stalls;
static unsigned long CompletionDelay;
static UINT32 ChildEndState = (UINT32)-1;
static unsigned long ChildEndInitializes;
static struct { VOID* Buffer; unsigned long Polls; } Pending[MAX_PENDING];
static unsigned PendingCount;
static char Sent[MAX_FRAMES][64];

EFI_SYSTEM_TABLE* GlobalSystemTable;
BOOLEAN FwDebugEnabled = TRUE;
volatile BOOLEAN BootServicesExitedFlag;

PVOID FwAllocatePages(SIZE_T Size) { return calloc(1, Size); }
VOID FwFreePages(PVOID Base, SIZE_T Size) { (void)Size; free(Base); }
VOID UefiLattePandaFixMac(EFI_SIMPLE_NETWORK_PROTOCOL* Protocol) { (void)Protocol; }

static EFI_STATUS Start(EFI_SIMPLE_NETWORK_PROTOCOL* This)
{
    (void)This;
    Starts++;
    if (Mode.State != EfiSimpleNetworkStopped)
        return EFI_INVALID_PARAMETER;
    Mode.State = EfiSimpleNetworkStarted;
    return EFI_SUCCESS;
}

static EFI_STATUS Stop(EFI_SIMPLE_NETWORK_PROTOCOL* This)
{
    (void)This;
    Stops++;
    if (Mode.State != EfiSimpleNetworkStarted)
        return EFI_NOT_STARTED;
    Mode.State = EfiSimpleNetworkStopped;
    return EFI_SUCCESS;
}

static EFI_STATUS Initialize(EFI_SIMPLE_NETWORK_PROTOCOL* This, UINTN Rx, UINTN Tx)
{
    (void)This; (void)Rx; (void)Tx;
    Initializes++;
    if (Mode.State != EfiSimpleNetworkStarted)
        return EFI_NOT_STARTED;
    Mode.State = EfiSimpleNetworkInitialized;
    return EFI_SUCCESS;
}

static EFI_STATUS Shutdown(EFI_SIMPLE_NETWORK_PROTOCOL* This)
{
    (void)This;
    Shutdowns++;
    if (Mode.State != EfiSimpleNetworkInitialized)
        return EFI_NOT_STARTED;
    Mode.State = EfiSimpleNetworkStarted;
    PendingCount = 0;
    return EFI_SUCCESS;
}

/* A USB adapter hands a sent frame back only once its bulk transfer completed: CompletionDelay status reads later */
static EFI_STATUS GetStatus(EFI_SIMPLE_NETWORK_PROTOCOL* This, UINT32* Interrupts, VOID** TxBuf)
{
    unsigned i;

    (void)This;
    GetStatuses++;
    if (Interrupts)
        *Interrupts = 0;
    if (Mode.State != EfiSimpleNetworkInitialized)
        return EFI_NOT_STARTED;
    if (!TxBuf)
        return EFI_SUCCESS;
    *TxBuf = NULL;
    if (PendingCount && Pending[0].Polls == 0)
    {
        *TxBuf = Pending[0].Buffer;
        memmove(&Pending[0], &Pending[1], --PendingCount * sizeof(Pending[0]));
    }
    for (i = 0; i < PendingCount; i++)
        if (Pending[i].Polls && Pending[i].Polls != (unsigned long)-1)
            Pending[i].Polls--;
    return EFI_SUCCESS;
}

static EFI_STATUS Transmit(EFI_SIMPLE_NETWORK_PROTOCOL* This, UINTN HeaderSize, UINTN Size, VOID* Buffer,
                           VOID* Source, VOID* Destination, UINT16* Protocol)
{
    (void)This; (void)HeaderSize; (void)Source; (void)Destination; (void)Protocol;
    if (Mode.State != EfiSimpleNetworkInitialized)
        return EFI_NOT_STARTED;
    if (PendingCount == MAX_PENDING)
        return EFI_NOT_READY;
    if (Transmits < MAX_FRAMES && Size > 42)
        snprintf(Sent[Transmits], sizeof(Sent[0]), "%.*s", (int)(Size - 42 < 63 ? Size - 42 : 63), (char*)Buffer + 42);
    Transmits++;
    Pending[PendingCount].Buffer = Buffer;
    Pending[PendingCount].Polls = CompletionDelay;
    PendingCount++;
    return EFI_SUCCESS;
}

static EFI_TPL RaiseTPL(EFI_TPL New) { EFI_TPL Old = Tpl; Tpl = New; return Old; }
static VOID RestoreTPL(EFI_TPL Old) { Tpl = Old; }
static EFI_GUID SnpGuid = EFI_SIMPLE_NETWORK_PROTOCOL_GUID;

static EFI_STATUS LocateHandleBuffer(EFI_LOCATE_SEARCH_TYPE Type, EFI_GUID* Guid, VOID* Key, UINTN* Count, EFI_HANDLE** Handles)
{
    (void)Type; (void)Key;
    if (memcmp(Guid, &SnpGuid, sizeof(*Guid)) != 0)
        return EFI_NOT_FOUND;
    *Handles = malloc(sizeof(EFI_HANDLE));
    (*Handles)[0] = &AdapterHandle;
    *Count = 1;
    return EFI_SUCCESS;
}

static EFI_STATUS HandleProtocol(EFI_HANDLE Handle, EFI_GUID* Guid, VOID** Interface)
{
    if (Handle != &AdapterHandle)
        return EFI_UNSUPPORTED;
    if (memcmp(Guid, &SnpGuid, sizeof(*Guid)) == 0)
    {
        *Interface = &Snp;
        return EFI_SUCCESS;
    }
    if (HaveInstalled && memcmp(Guid, &Installed, sizeof(*Guid)) == 0)
    {
        *Interface = InstalledInterface;
        return EFI_SUCCESS;
    }
    return EFI_UNSUPPORTED;
}

static EFI_STATUS InstallProtocolInterface(EFI_HANDLE* Handle, EFI_GUID* Guid, EFI_INTERFACE_TYPE Type, VOID* Interface)
{
    (void)Type;
    if (*Handle != &AdapterHandle || memcmp(Guid, &SnpGuid, sizeof(*Guid)) == 0 || HaveInstalled)
        return EFI_INVALID_PARAMETER;
    Installed = *Guid;
    InstalledInterface = Interface;
    HaveInstalled = TRUE;
    return EFI_SUCCESS;
}

static EFI_STATUS UninstallProtocolInterface(EFI_HANDLE Handle, EFI_GUID* Guid, VOID* Interface)
{
    if (Handle != &AdapterHandle || !HaveInstalled || memcmp(Guid, &Installed, sizeof(*Guid)) != 0 ||
        Interface != InstalledInterface)
        return EFI_NOT_FOUND;
    HaveInstalled = FALSE;
    return EFI_SUCCESS;
}

static EFI_STATUS FreePool(VOID* Buffer) { free(Buffer); return EFI_SUCCESS; }
static EFI_STATUS Stall(UINTN Microseconds) { (void)Microseconds; Stalls++; return EFI_SUCCESS; }

static EFI_BOOT_SERVICES Services = { RaiseTPL, RestoreTPL, LocateHandleBuffer, HandleProtocol,
                                      InstallProtocolInterface, UninstallProtocolInterface, FreePool, Stall };
static EFI_SYSTEM_TABLE Table = { &Services };

static VOID WriteLines(VOID (*Write)(PCSTR), const char* Who, unsigned Count)
{
    char Line[64];
    unsigned i;

    for (i = 0; i < Count; i++)
    {
        snprintf(Line, sizeof(Line), "%s line %u\n", Who, i);
        Write(Line);
    }
}

static VOID ChildFails(VOID)
{
    ChildUdpLogOpen();
    WriteLines(ChildUdpLogWrite, "child", 3);
}

static VOID ChildBoots(VOID)
{
    ChildUdpLogOpen();
    WriteLines(ChildUdpLogWrite, "child", 3);
    ChildUdpLogClose();
    ChildEndState = Mode.State;
    ChildEndInitializes = Initializes;
}

int main(int argc, char** argv)
{
    const char* Scenario = argc > 1 ? argv[1] : "";

    GlobalSystemTable = &Table;
    Snp.Start = Start;
    Snp.Stop = Stop;
    Snp.Initialize = Initialize;
    Snp.Shutdown = Shutdown;
    Snp.GetStatus = GetStatus;
    Snp.Transmit = Transmit;
    Snp.Mode = &Mode;
    Mode.State = EfiSimpleNetworkStopped;
    Mode.HwAddressSize = 6;
    Mode.MediaHeaderSize = 14;
    Mode.MediaPresentSupported = TRUE;
    Mode.MediaPresent = TRUE;
    memcpy(Mode.CurrentAddress.Addr, "\x02\x00\x00\x00\x00\x01", 6);

    if (!strcmp(Scenario, "async"))
    {
        /* The frame comes back on the second status read after it was sent */
        CompletionDelay = 1;
        CHECK(ParentUdpLogOpen() == 1, "the adapter was not opened");
        WriteLines(ParentUdpLogWrite, "boot", 40);
        CHECK(Transmits == 40, "%lu of 40 lines were sent", Transmits);
        CHECK(Stalls == 0, "the log stalled %lu times waiting for sent frames to come back", Stalls);
        CHECK(Transmits == 40 && !strncmp(Sent[39], "boot line 39", 12), "the last frame holds '%s'", Sent[39]);
    }
    else if (!strcmp(Scenario, "never"))
    {
        /* The firmware never hands a sent frame back */
        CompletionDelay = (unsigned long)-1;
        CHECK(ParentUdpLogOpen() == 1, "the adapter was not opened");
        WriteLines(ParentUdpLogWrite, "boot", 100);
        CHECK(Transmits >= 2, "only %lu frames were sent", Transmits);
        CHECK(Stalls <= ParentRecyclePolls, "the log stalled %lu times, more than one bounded wait of %lu",
              Stalls, ParentRecyclePolls);
    }
    else if (!strcmp(Scenario, "handover-return"))
    {
        CompletionDelay = 1;
        CHECK(ParentUdpLogOpen() == 1, "the adapter was not opened");
        WriteLines(ParentUdpLogWrite, "manager", 3);
        ParentStartChild(ChildFails);
        WriteLines(ParentUdpLogWrite, "manager again", 3);
        CHECK(Initializes == 1, "the adapter was initialized %lu times across the loader handover", Initializes);
        CHECK(Shutdowns == 0 && Stops == 0, "the adapter was shut down %lu and stopped %lu times", Shutdowns, Stops);
        CHECK(Mode.State == EfiSimpleNetworkInitialized, "the adapter ended in state %u", Mode.State);
        CHECK(Transmits == 9, "%lu of 9 lines were sent", Transmits);
        CHECK(Transmits == 9 && !strncmp(Sent[8], "manager again line 2", 20), "the last frame holds '%s'", Sent[8]);
        CHECK(!HaveInstalled, "the handover marker is still installed after the loader returned");
    }
    else if (!strcmp(Scenario, "handover-boot"))
    {
        CompletionDelay = 1;
        CHECK(ParentUdpLogOpen() == 1, "the adapter was not opened");
        WriteLines(ParentUdpLogWrite, "manager", 3);
        ParentStartChild(ChildBoots);
        CHECK(ChildEndInitializes == 1, "the adapter was initialized %lu times before the loader left",
              ChildEndInitializes);
        CHECK(ChildEndState == EfiSimpleNetworkStopped,
              "the loader left the adapter in state %u, not the stopped state the firmware gave", ChildEndState);
        CHECK(Transmits == 6, "%lu of 6 lines were sent", Transmits);
        WriteLines(ParentUdpLogWrite, "manager again", 1);
        CHECK(Mode.State == EfiSimpleNetworkInitialized && Transmits == 7,
              "after the loader returned the log sent %lu frames in adapter state %u", Transmits, Mode.State);
    }
    else
    {
        printf("unknown scenario %s\n", Scenario);
        return 2;
    }

    printf("%s: %s (initialize %lu, shutdown %lu, transmit %lu, status %lu, stall %lu)\n", Scenario,
           Failures ? "FAIL" : "PASS", Initializes, Shutdowns, Transmits, GetStatuses, Stalls);
    return Failures != 0;
}
'''


def module(prefix, extra=''):
    renames = ''.join(f'#define {name} {prefix}{name}\n' for name in EXPORTS)
    return f'#include "fw.h"\n{renames}{udplog}\n{extra}'


parent_extra = ('const unsigned long ParentRecyclePolls = UDPLOG_RECYCLE_POLLS;\n'
                'const unsigned long ParentTxBuffers = UDPLOG_TX_BUFFERS;\n'
                'VOID StartChild(VOID (*Child)(VOID))\n{\n' +
                ''.join(f'    {call}\n' for call in before_calls) + '    Child();\n' +
                ''.join(f'    {call}\n' for call in after_calls) + '}\n')
parent_extra = parent_extra.replace('VOID StartChild', 'VOID ParentStartChild')

with tempfile.TemporaryDirectory() as directory:
    work = pathlib.Path(directory)
    (work / 'fw.h').write_text(header + prototypes)
    (work / 'fw.c').write_text(firmware)
    (work / 'parent.c').write_text(module('Parent', parent_extra))
    (work / 'child.c').write_text(module('Child'))
    binary = work / 'udplog-test'
    build = subprocess.run([args.cc, '-std=gnu11', '-O1', '-g', '-Wall', '-Wno-unused-function', '-Wno-unused-variable',
                            '-fsanitize=address,undefined', '-I', str(work), str(work / 'fw.c'), str(work / 'parent.c'),
                            str(work / 'child.c'), '-o', str(binary)], capture_output=True, text=True)
    if build.returncode != 0:
        print(build.stdout + build.stderr)
        print('FAIL the UDP log does not build against the fake firmware')
        sys.exit(1)
    failed = False
    for scenario in ('async', 'never', 'handover-return', 'handover-boot'):
        run = subprocess.run([str(binary), scenario], capture_output=True, text=True, timeout=60,
                             env={'ASAN_OPTIONS': 'detect_leaks=0'})
        sys.stdout.write(run.stdout + run.stderr)
        failed |= run.returncode != 0
    sys.exit(1 if failed else 0)
