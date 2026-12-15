# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Order the NTFS metadata writebacks of a volume without holding up those of another volume
# COPYRIGHT:   Copyright 2026 LiberNT
import argparse
from pathlib import Path
import re
import subprocess
import tempfile

parser = argparse.ArgumentParser()
parser.add_argument('--root', type=Path, required=True)
parser.add_argument('--cxx', default='c++')
args = parser.parse_args()
source = (args.root / 'sdk/lib/fslib/ntfslib_new/env/km/km.cpp').read_text()


def function(name):
    start = source.index('\n' + name + '(') + 1
    start = source.rindex('\n', 0, start - 1) + 1
    return source[start:source.index('\n}', start) + 2]


writer = re.search(r'typedef struct _NTFS_CACHE_WRITER\n\{.*?\n\} [^;]*;', source, re.S).group(0)
fixture = r'''
#include <cassert>
#include <cstddef>
#include <cstdio>
#define _In_
#define _Out_
#define _Inout_
#define TRUE true
#define FALSE false
#define ASSERT assert
#define CONTAINING_RECORD(a,t,f) ((t *)((char *)(a) - offsetof(t, f)))
#define DISPATCH_LEVEL 2
#define KeGetCurrentIrql() 0
enum { Executive, KernelMode, NotificationEvent, IO_NO_INCREMENT };
using VOID = void;
using BOOLEAN = bool;
struct DEVICE_OBJECT {int unused;};
using PDEVICE_OBJECT = DEVICE_OBJECT *;
typedef struct _LIST_ENTRY {_LIST_ENTRY *Flink, *Blink;} LIST_ENTRY, *PLIST_ENTRY;
struct KEVENT {bool set;};
static int NtfsCacheMutex, locks, regions, waits;
static KEVENT *waiting;
static void InitializeListHead(PLIST_ENTRY h) {h->Flink = h->Blink = h;}
static void InsertTailList(PLIST_ENTRY h, PLIST_ENTRY e) {e->Flink = h; e->Blink = h->Blink; h->Blink->Flink = e; h->Blink = e;}
static void RemoveEntryList(PLIST_ENTRY e) {e->Blink->Flink = e->Flink; e->Flink->Blink = e->Blink; e->Flink = e->Blink = nullptr;}
static void ExAcquireFastMutex(int *) {assert(!locks); locks++;}
static void ExReleaseFastMutex(int *) {assert(locks == 1); locks--;}
static void KeEnterCriticalRegion() {regions++;}
static void KeLeaveCriticalRegion() {assert(regions > 0); regions--;}
static void KeInitializeEvent(KEVENT *e, int, bool s) {e->set = s;}
static void KeSetEvent(KEVENT *e, int, bool) {assert(locks == 1); e->set = true;}
/* Returns at once: the caller stands for a thread that sleeps until its event is set */
static void KeWaitForSingleObject(KEVENT *e, int, int, bool, void *) {assert(!locks); waits++; waiting = e;}
'''
test = r'''
static LIST_ENTRY NtfsCacheWriters;
#define CHECK(c) do { if (!(c)) { printf("line %d: %s\n", __LINE__, #c); return 1; } } while (0)
int main()
{
    DEVICE_OBJECT disk, file;
    NTFS_CACHE_WRITER w[6];

    InitializeListHead(&NtfsCacheWriters);
    /* A volume on a file of another one writes while the other one does */
    NtfsCacheBeginWriteback(&file, &w[0]);
    NtfsCacheBeginWriteback(&disk, &w[1]);
    CHECK(waits == 0);

    /* Two more for the disk and one for the file sleep, the last one after the others */
    NtfsCacheBeginWriteback(&disk, &w[2]);
    CHECK(waits == 1 && waiting == &w[2].Turn && !w[2].Turn.set);
    NtfsCacheBeginWriteback(&disk, &w[3]);
    CHECK(waits == 2 && waiting == &w[3].Turn && !w[3].Turn.set);
    NtfsCacheBeginWriteback(&file, &w[4]);
    CHECK(waits == 3 && waiting == &w[4].Turn && !w[4].Turn.set);

    /* The end of a writeback wakes the next one of the same volume only */
    NtfsCacheEndWriteback(&w[1]);
    CHECK(w[2].Turn.set && !w[3].Turn.set && !w[4].Turn.set);
    /* Somebody who comes now cannot take that away and gets in line */
    NtfsCacheBeginWriteback(&disk, &w[5]);
    CHECK(waits == 4 && w[2].Turn.set && !w[5].Turn.set);
    NtfsCacheEndWriteback(&w[2]);
    CHECK(w[3].Turn.set && !w[5].Turn.set && !w[4].Turn.set);
    NtfsCacheEndWriteback(&w[3]);
    CHECK(w[5].Turn.set && !w[4].Turn.set);
    NtfsCacheEndWriteback(&w[0]);
    CHECK(w[4].Turn.set);
    NtfsCacheEndWriteback(&w[5]);
    NtfsCacheEndWriteback(&w[4]);
    CHECK(NtfsCacheWriters.Flink == &NtfsCacheWriters && !locks && !regions);

    NtfsCacheBeginWriteback(&disk, &w[0]);
    CHECK(waits == 4);
    NtfsCacheEndWriteback(&w[0]);
    puts("writeback order: PASS");
    return 0;
}
'''
with tempfile.TemporaryDirectory() as directory:
    path = Path(directory)
    parts = [function(name) for name in ('NtfsCacheFirstWriter', 'NtfsCacheBeginWriteback', 'NtfsCacheEndWriteback')]
    (path / 'test.cpp').write_text(fixture + writer + '\nextern LIST_ENTRY NtfsCacheWriters;\n'.replace('extern', 'static') +
                                   '\n'.join('static ' + re.sub(r'^static\s+', '', part) for part in parts) +
                                   test.replace('static LIST_ENTRY NtfsCacheWriters;\n', ''))
    subprocess.run([args.cxx, '-std=c++17', '-g', '-fsanitize=address,undefined', '-o', str(path / 'test'), str(path / 'test.cpp')],
                   check=True)
    subprocess.run([str(path / 'test')], check=True)
