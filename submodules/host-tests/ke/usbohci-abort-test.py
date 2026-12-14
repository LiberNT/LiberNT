# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Check that the OHCI driver takes one transfer off an endpoint and leaves the others
# COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
import argparse
from pathlib import Path
import re
import subprocess
import tempfile

PREFIX = r'''
#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>
#define IN
#define OUT
#define VOID void
#define NTAPI
#define TRUE 1
#define FALSE 0
#define PAGE_SIZE 4096
#define PAGE_SHIFT 12
#define DPRINT(...) ((void)0)
#define DPRINT1(...) ((void)0)
#define DPRINT_OHCI(...) ((void)0)
#define USBPORT_TRANSFER_TYPE_ISOCHRONOUS 0
#define USBPORT_TRANSFER_TYPE_BULK 2
#define OHCI_ED_HEAD_POINTER_MASK 0xFFFFFFF0
#define OHCI_ED_HEAD_POINTER_CARRY 2
#define OHCI_HCD_TD_FLAG_NOT_ACCESSED 0x10
#define OHCI_TD_CONDITION_NO_ERROR 0
#define OHCI_TD_DIRECTION_PID_SETUP 0
#define USBD_STATUS_HALTED 0xC0000000
typedef void *PVOID;
typedef uint8_t BOOLEAN;
typedef uint32_t ULONG, *PULONG, USBD_STATUS;
typedef struct _LIST_ENTRY { struct _LIST_ENTRY *Flink, *Blink; } LIST_ENTRY;
typedef struct _OHCI_TRANSFER *POHCI_TRANSFER;
typedef struct _OHCI_HCD_TD { struct { struct { struct { ULONG DirectionPID, ConditionCode; } Control; ULONG CurrentBuffer, NextTD, BufferEnd; } gTD; } HwTD; ULONG PhysicalAddress, Flags; POHCI_TRANSFER OhciTransfer; struct _OHCI_HCD_TD *NextTDVa; ULONG TransferLen; LIST_ENTRY DoneLink; } OHCI_HCD_TD, *POHCI_HCD_TD;
typedef struct { struct { ULONG HeadPointer, TailPointer; } HwED; } OHCI_HCD_ED, *POHCI_HCD_ED;
typedef struct { struct { ULONG TransferType; } EndpointProperties; POHCI_HCD_TD FirstTD; POHCI_HCD_ED HcdED; ULONG MaxTransferDescriptors; POHCI_HCD_TD HcdHeadP, HcdTailP; } OHCI_ENDPOINT, *POHCI_ENDPOINT;
typedef struct _OHCI_TRANSFER { ULONG TransferLen; PVOID TransferParameters; ULONG PendingTDs; USBD_STATUS USBDStatus; POHCI_ENDPOINT OhciEndpoint; POHCI_HCD_TD NextTD; } OHCI_TRANSFER;
typedef struct { int Unused; } OHCI_EXTENSION, *POHCI_EXTENSION;

#define TDS 7
static void Fail(const char *Why) { printf("  %s\n", Why); fflush(stdout); _exit(1); }
static OHCI_HCD_TD Td[TDS];
static OHCI_HCD_ED Ed;
static OHCI_ENDPOINT Endpoint;
static OHCI_TRANSFER Transfer[4];
static OHCI_EXTENSION Extension;
static int Completed;
static PVOID Map(ULONG Address, PVOID e, PVOID p) { ULONG n = (Address - 0x1000) / 0x100; if (n >= TDS) Fail("no such address"); return &Td[n]; }
static void Complete(PVOID e, PVOID p, PVOID t, USBD_STATUS s, ULONG l) { Completed++; }
static struct { PVOID (*UsbPortGetMappedVirtualAddress)(ULONG, PVOID, PVOID); void (*UsbPortCompleteTransfer)(PVOID, PVOID, PVOID, USBD_STATUS, ULONG); } RegPacket = {Map, Complete};
'''

MAIN = r'''
/* Three transfers with two descriptors of 100 bytes each, and the empty one at the end.
   The controller is at descriptor Hardware, the driver has taken back all before Software. */
static void Setup(int Software, int Hardware)
{
    for (int i = 0; i < TDS; i++)
    {
        Td[i].PhysicalAddress = 0x1000 + i * 0x100;
        Td[i].NextTDVa = i + 1 < TDS ? &Td[i + 1] : NULL;
        Td[i].HwTD.gTD.NextTD = i + 1 < TDS ? 0x1000 + (i + 1) * 0x100 : 0;
        Td[i].HwTD.gTD.Control.DirectionPID = 1;
        Td[i].TransferLen = 100;
        if (i >= Hardware) { Td[i].HwTD.gTD.CurrentBuffer = 0x8000; Td[i].HwTD.gTD.BufferEnd = 0x8063; }
        if (i < Software || i == TDS - 1) continue;
        Td[i].OhciTransfer = &Transfer[i / 2];
        Transfer[i / 2].PendingTDs++;
    }
    for (int i = 0; i < 3; i++) { Transfer[i].OhciEndpoint = &Endpoint; Transfer[i].NextTD = &Td[i * 2 + 2]; }
    Transfer[3].OhciEndpoint = &Endpoint;
    Ed.HwED.HeadPointer = Td[Hardware].PhysicalAddress | OHCI_ED_HEAD_POINTER_CARRY;
    Ed.HwED.TailPointer = Td[TDS - 1].PhysicalAddress;
    Endpoint = (OHCI_ENDPOINT){{USBPORT_TRANSFER_TYPE_BULK}, Td, &Ed, TDS, &Td[Software], &Td[TDS - 1]};
}
static ULONG Abort(int n) { ULONG l = 99; OHCI_AbortTransfer(&Extension, &Endpoint, &Transfer[n], &l); return l; }
/* What the controller reads from its head on has to be these transfers and nothing else */
static int Left(const char *Expected)
{
    POHCI_HCD_TD t = Map(Ed.HwED.HeadPointer & OHCI_ED_HEAD_POINTER_MASK, 0, 0);
    char Found[TDS + 1] = "";
    int n = 0;
    while (t != &Td[TDS - 1])
    {
        if (!t->OhciTransfer || n == TDS) return 0;
        if (t->NextTDVa->PhysicalAddress != t->HwTD.gTD.NextTD) return 0;
        Found[n++] = 'a' + (t->OhciTransfer - Transfer);
        t = t->NextTDVa;
    }
    return !strcmp(Found, Expected) && (Ed.HwED.HeadPointer & OHCI_ED_HEAD_POINTER_CARRY) && !Completed;
}
static int First(void) { Setup(0, 0); return !Abort(0) && Left("bbcc") && !Transfer[0].PendingTDs && Endpoint.HcdHeadP == &Td[2]; }
static int Queue(void) { Setup(0, 0); return Left("aabbcc"); }
static int Behind(int n, const char *Expected) { Setup(0, 1); return !Abort(n) && Left(Expected) && !Transfer[n].PendingTDs && Transfer[0].PendingTDs == 2; }
static int Second(void) { return Behind(1, "acc") && Transfer[0].NextTD == &Td[4]; }
static int Third(void) { return Behind(2, "abb") && Transfer[1].NextTD == &Td[6]; }
static int HalfDone(void) { Setup(0, 1); return Abort(0) == 100 && Left("bbcc") && !Transfer[0].PendingTDs; }
static int AllDone(void) { Setup(0, 2); return Abort(0) == 200 && Left("bbcc") && !Transfer[0].PendingTDs && Endpoint.HcdHeadP == &Td[2]; }
static int TakenBack(void) { Setup(2, 3); Transfer[0].TransferLen = 200; return Abort(0) == 200 && Left("bcc") && Transfer[1].PendingTDs == 2 && Transfer[2].PendingTDs == 2 && Transfer[1].NextTD == &Td[4]; }
static int NotQueued(void) { Setup(0, 1); return !Abort(3) && Left("abbcc") && Transfer[2].NextTD == &Td[6]; }
static int Nothing(void) { Setup(2, 2); Transfer[0].TransferLen = 200; return Abort(0) == 200 && Left("bbcc") && Endpoint.HcdHeadP == &Td[2]; }

static int Cases, Failures;
/* A case that could not run must not count as one that passed */
static int WaitForCase(pid_t Child)
{
    int Result = 0;
    pid_t Ended = -1;
    if (Child > 0) while ((Ended = waitpid(Child, &Result, 0)) < 0 && errno == EINTR) ;
    if (Child <= 0 || Ended != Child)
    {
        printf("a case could not run\n");
        exit(2);
    }
    return Result;
}
static void Case(const char *What, int (*Test)(void))
{
    int Status = 0;
    pid_t Child;
    fflush(stdout);
    Child = fork();
    if (!Child) { alarm(5); _exit(Test() ? 0 : 1); }
    Status = WaitForCase(Child);
    Cases++;
    if (!Status) return;
    Failures++;
    printf("FAIL %s%s\n", What, WIFSIGNALED(Status) || WEXITSTATUS(Status) > 1 ? " (crash)" : "");
}
int main(void)
{
    Case("queue of three transfers", Queue);
    Case("transfer the controller works on", First);
    Case("transfer that waits behind another", Second);
    Case("last transfer", Third);
    Case("transfer that is half done", HalfDone);
    Case("transfer that is done and not taken back", AllDone);
    Case("transfer that is taken back, controller ahead", TakenBack);
    Case("transfer that is taken back", Nothing);
    Case("transfer that is not on the endpoint", NotQueued);
    printf("%d cases, %d failures\n", Cases, Failures);
    return Failures != 0;
}
'''

parser = argparse.ArgumentParser()
parser.add_argument('--root', type=Path, required=True)
parser.add_argument('--cc', required=True)
options = parser.parse_args()

source = (options.root / 'drivers/usb/usbohci/usbohci.c').read_text(errors='replace').replace('\r\n', '\n')


def function(name):
    return 'static VOID ' + re.search(r'(?m)^VOID\nNTAPI\n(OHCI_' + name + r'\([^;{]*?\)\s*\{.*?^\}\n)', source, re.S).group(1)


code = [PREFIX] + [function(n) for n in ('ProcessDoneTD', 'ProcessDoneIsoTD', 'AbortTransfer')] + [MAIN]
with tempfile.TemporaryDirectory() as temp:
    path, binary = Path(temp) / 'test.c', Path(temp) / 'test'
    path.write_text('\n'.join(code))
    subprocess.run([options.cc, '-std=gnu11', '-w', '-Werror=implicit-function-declaration', '-fno-strict-aliasing', '-o', str(binary), str(path)], check=True)
    raise SystemExit(subprocess.run([str(binary)]).returncode)
