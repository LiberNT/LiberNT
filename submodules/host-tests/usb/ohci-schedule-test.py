#!/usr/bin/env python3
# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Check the OHCI hardware chain when endpoints share a scheduling list
# COPYRIGHT:   Copyright 2026 LiberNT
import argparse
from pathlib import Path
import re
import subprocess
import tempfile

parser = argparse.ArgumentParser()
parser.add_argument('--root', required=True)
parser.add_argument('--cc', required=True)
args = parser.parse_args()
driver = Path(args.root) / 'drivers/usb/usbohci'
source = (driver / 'usbohci.c').read_text()
types = ''.join(re.findall(r'(?m)^#define OHCI_STATIC_ED_TYPE_.*\n', (driver / 'usbohci.h').read_text()))
insert = re.search(r'(?ms)^VOID\nNTAPI\nOHCI_InsertEndpointInSchedule\(.*?^\}\n', source)[0]
remove = re.search(r'(?ms)^VOID\nNTAPI\nOHCI_RemoveEndpointFromSchedule\(.*?^\}\n', source)[0]
fixture = r'''
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#define IN
#define VOID void
#define NTAPI
#define DPRINT_OHCI(...) ((void)0)
#define DPRINT1(...) ((void)0)
#define READ_REGISTER_ULONG(p) (*(p))
#define WRITE_REGISTER_ULONG(p, v) (*(p) = (v))
#define CONTAINING_RECORD(p, t, f) ((t *)((char *)(p) - offsetof(t, f)))
#define IsListEmpty(h) ((h)->Flink == (h))
#define InsertHeadList(h, e) InsertBefore((h)->Flink, e)
#define InsertTailList(h, e) InsertBefore(h, e)
typedef struct _LIST_ENTRY { struct _LIST_ENTRY *Flink, *Blink; } LIST_ENTRY, *PLIST_ENTRY;
typedef struct {
    struct { uint32_t NextED; } HwED;
    uint32_t PhysicalAddress;
    LIST_ENTRY HcdEDLink;
} OHCI_HCD_ED, *POHCI_HCD_ED;
typedef struct { LIST_ENTRY Link; uint32_t Type, *pNextED; } OHCI_STATIC_ED, *POHCI_STATIC_ED;
typedef struct { POHCI_STATIC_ED HeadED; POHCI_HCD_ED HcdED; } OHCI_ENDPOINT, *POHCI_ENDPOINT;

static const uint32_t *IncomingLink, *NewNextED;
static uint32_t ExpectedSuccessor;
static int SawPublicationBarrier;

static void KeMemoryBarrier(void)
{
    __sync_synchronize();
    if (*IncomingLink == ExpectedSuccessor && *NewNextED == ExpectedSuccessor)
        SawPublicationBarrier = 1;
}

static void InsertBefore(PLIST_ENTRY Next, PLIST_ENTRY Entry)
{
    Entry->Flink = Next;
    Entry->Blink = Next->Blink;
    Next->Blink->Flink = Entry;
    Next->Blink = Entry;
}

static void RemoveEntryList(PLIST_ENTRY Entry)
{
    Entry->Blink->Flink = Entry->Flink;
    Entry->Flink->Blink = Entry->Blink;
}
''' + types + insert + remove + r'''
#define CHECK(x) do { if (!(x)) { printf("type %u successor %#x: %s failed\n", Type, Successor, #x); return 1; } } while (0)

static int CheckSchedule(uint32_t Type, uint32_t Successor)
{
    uint32_t First = Successor;
    OHCI_STATIC_ED Head = { {&Head.Link, &Head.Link}, Type, &First };
    OHCI_HCD_ED Ed[3] = {0};
    OHCI_ENDPOINT Endpoint[3];

    for (unsigned i = 0; i < 3; ++i)
    {
        Ed[i].PhysicalAddress = 0x1000 + 0x40 * i;
        Ed[i].HwED.NextED = UINT32_MAX;
        Endpoint[i].HeadED = &Head;
        Endpoint[i].HcdED = &Ed[i];
        IncomingLink = i ? &Ed[i - 1].HwED.NextED : &First;
        NewNextED = &Ed[i].HwED.NextED;
        ExpectedSuccessor = Successor;
        SawPublicationBarrier = 0;
        OHCI_InsertEndpointInSchedule(&Endpoint[i]);
        if ((i || Type == OHCI_STATIC_ED_TYPE_INTERRUPT) && !SawPublicationBarrier)
        {
            printf("type %u endpoint %u: missing barrier before publishing ED with successor %#x\n",
                   Type, i + 1, Successor);
            return 1;
        }
        CHECK(First == Ed[0].PhysicalAddress);
        CHECK(Head.Link.Blink == &Ed[i].HcdEDLink);
        if (i)
            CHECK(Ed[i - 1].HwED.NextED == Ed[i].PhysicalAddress);
        if (Ed[i].HwED.NextED != Successor)
        {
            printf("after adding endpoint %u: NextED %#x, expected %#x\n", i + 1, Ed[i].HwED.NextED, Successor);
            return 1;
        }
    }

    OHCI_RemoveEndpointFromSchedule(&Endpoint[1]);
    CHECK(Ed[0].HwED.NextED == Ed[2].PhysicalAddress);
    CHECK(Ed[2].HcdEDLink.Blink == &Ed[0].HcdEDLink);
    OHCI_RemoveEndpointFromSchedule(&Endpoint[2]);
    CHECK(Ed[0].HwED.NextED == Successor);
    CHECK(Head.Link.Blink == &Ed[0].HcdEDLink);
    OHCI_RemoveEndpointFromSchedule(&Endpoint[0]);
    CHECK(First == Successor);
    CHECK(IsListEmpty(&Head.Link) && Head.Link.Blink == &Head.Link);
    return 0;
}

int main(void)
{
    int Failed = CheckSchedule(OHCI_STATIC_ED_TYPE_INTERRUPT, 0x2000);
    Failed |= CheckSchedule(OHCI_STATIC_ED_TYPE_INTERRUPT, 0);
    Failed |= CheckSchedule(OHCI_STATIC_ED_TYPE_CONTROL, 0);
    Failed |= CheckSchedule(OHCI_STATIC_ED_TYPE_BULK, 0);
    return Failed;
}
'''
with tempfile.TemporaryDirectory() as work:
    exe = Path(work) / 'test'
    subprocess.run([args.cc, '-std=gnu99', '-x', 'c', '-', '-o', str(exe)], input=fixture, text=True, check=True)
    raise SystemExit(subprocess.run([str(exe)]).returncode)
