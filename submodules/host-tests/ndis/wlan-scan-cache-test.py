#!/usr/bin/env python3
# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Check publication of complete WLAN scan results
# COPYRIGHT:   Copyright 2026 Igor Zateryukin <xor2003@users.noreply.github.com>
import argparse
from pathlib import Path
import re
import subprocess
import tempfile

parser = argparse.ArgumentParser()
parser.add_argument('--root', type=Path, required=True)
parser.add_argument('--cc', required=True)
args = parser.parse_args()
source = (args.root / 'base/services/wlansvc/scan.c').read_text()


def function(name):
    match = re.search(r'(?ms)^(?:static )?(?:VOID|DWORD)\n' + name + r'\(.*?^\}', source)
    return match.group() if match else ''


fixture = """
#include <assert.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
typedef uint32_t ULONG, DWORD;
typedef unsigned char *PUCHAR;
typedef void VOID;
typedef struct list { struct list *Flink, *Blink; } LIST_ENTRY, *PLIST_ENTRY;
#define InitializeListHead(h) ((h)->Flink = (h)->Blink = (h))
#define IsListEmpty(h) ((h)->Flink == (h))
static PLIST_ENTRY RemoveHeadList(PLIST_ENTRY h) {
    PLIST_ENTRY item = h->Flink;
    h->Flink = item->Flink;
    h->Flink->Blink = h;
    return item;
}
static void InsertTailList(PLIST_ENTRY h, PLIST_ENTRY item) {
    item->Flink = h;
    item->Blink = h->Blink;
    h->Blink->Flink = item;
    h->Blink = item;
}
typedef struct { LIST_ENTRY ListEntry; } WLANSVC_BSS_ENTRY, *PWLANSVC_BSS_ENTRY;
typedef struct { LIST_ENTRY BssListHead; ULONG BssCount; } WLANSVC_INTERFACE, *PWLANSVC_INTERFACE;
typedef struct { ULONG Size, FirstEntryOffset, NumberOfItems; } NWIFI_BSS_LIST, *PNWIFI_BSS_LIST;
typedef struct { ULONG Size, IeLength, IeOffset; } NWIFI_BSS_ENTRY, *PNWIFI_BSS_ENTRY;
#define CONTAINING_RECORD(p,t,m) ((t *)((char *)(p) - offsetof(t,m)))
#define NWIFI_MAX_BSS_ENTRIES 64
#define ERROR_SUCCESS 0
#define ERROR_INVALID_DATA 13
#define ERROR_NOT_ENOUGH_MEMORY 8
static int live, budget;
#define HeapFree(h,f,p) (live--,free(p))
static PWLANSVC_BSS_ENTRY WlanSvcImportBss(PNWIFI_BSS_ENTRY entry) {
    (void)entry;
    if (budget-- == 0) return NULL;
    live++;
    return calloc(1, sizeof(WLANSVC_BSS_ENTRY));
}
"""

test = """
int main(void) {
    WLANSVC_INTERFACE iface = {0};
    struct scan_results { NWIFI_BSS_LIST list; NWIFI_BSS_ENTRY entries[NWIFI_MAX_BSS_ENTRIES + 1]; } results = {
        {sizeof(results), offsetof(struct scan_results, entries), 2},
        {{sizeof(NWIFI_BSS_ENTRY), 0, sizeof(NWIFI_BSS_ENTRY)},
         {sizeof(NWIFI_BSS_ENTRY), 0, sizeof(NWIFI_BSS_ENTRY)}}
    };
    PLIST_ENTRY first, last;
    InitializeListHead(&iface.BssListHead);
    budget = 2;
    assert(WlanSvcApplyBssCache(&iface, &results.list) == ERROR_SUCCESS);
    first = iface.BssListHead.Flink;
    last = iface.BssListHead.Blink;
    assert(first != last && iface.BssCount == 2 && live == 2);
    budget = 1;
    assert(WlanSvcApplyBssCache(&iface, &results.list) == ERROR_NOT_ENOUGH_MEMORY);
    assert(iface.BssCount == 2 && iface.BssListHead.Flink == first && iface.BssListHead.Blink == last);
    assert(live == 2);
    results.entries[1].Size = 0;
    budget = 2;
    assert(WlanSvcApplyBssCache(&iface, &results.list) == ERROR_INVALID_DATA);
    assert(iface.BssCount == 2 && live == 2);
    results.list.NumberOfItems = NWIFI_MAX_BSS_ENTRIES + 1;
    for (unsigned i = 1; i < results.list.NumberOfItems; i++)
        results.entries[i] = results.entries[0];
    budget = NWIFI_MAX_BSS_ENTRIES;
    assert(WlanSvcApplyBssCache(&iface, &results.list) == ERROR_SUCCESS);
    assert(iface.BssCount == NWIFI_MAX_BSS_ENTRIES && live == NWIFI_MAX_BSS_ENTRIES);
    results.list.NumberOfItems = 0;
    assert(WlanSvcApplyBssCache(&iface, &results.list) == ERROR_SUCCESS);
    assert(iface.BssCount == 0 && IsListEmpty(&iface.BssListHead) && live == 0);
    return 0;
}
"""
with tempfile.TemporaryDirectory() as directory:
    root = Path(directory)
    unit = root / 'scan.c'
    unit.write_text(fixture + '\n'.join(function(name) for name in (
        'WlanSvcFreeBssList', 'WlanSvcFlushBssList', 'WlanSvcApplyBssCache')) + test)
    subprocess.run([args.cc, '-std=gnu11', '-Wall', '-Wextra', '-Werror', unit, '-o', root/'test'], check=True)
    subprocess.run([root/'test'], check=True)
