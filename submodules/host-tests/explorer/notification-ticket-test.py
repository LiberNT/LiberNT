# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Check the shared ticket built for each shell notification
# COPYRIGHT:   Copyright 2026 LiberNT
import argparse
import pathlib
import re
import subprocess
import tempfile

parser = argparse.ArgumentParser()
parser.add_argument('--root', type=pathlib.Path, required=True)
parser.add_argument('--cxx', required=True)
args = parser.parse_args()
shell = args.root / 'dll/win32/shell32'
source = (shell / 'changenotify.cpp').read_text()
header = (shell / 'shelldesktop/CChangeNotifyServer.h').read_text()
layout = re.search(r'(?ms)^#define DWORD_ALIGNMENT\(offset\).*?^} DELITICKET, \*LPDELITICKET;', header)
create = re.search(r'(?ms)^static HANDLE\nCreateNotificationParam\(.*?^}\n', source)
if not layout or not create:
    raise RuntimeError('Shell change notification ticket or constructor not found')

fixture = r'''
#include <stdint.h>
#include <stdio.h>
#include <string.h>

typedef uint32_t DWORD, UINT;
typedef uint64_t ULONGLONG;
typedef int32_t LONG;
typedef unsigned char BYTE, *LPBYTE;
typedef const BYTE *LPCITEMIDLIST;
typedef void *HANDLE;
#define TRUE 1
#define ERR(...)
#define MAXDWORD UINT32_MAX
#define DELITICKET_MAGIC 0xDEADFACE
''' + layout.group() + r'''

static const BYTE first[] = {5, 0, 1, 2, 3, 0, 0};
static const BYTE second[] = {4, 0, 4, 5, 0, 0};
static DWORD firstSize = sizeof(first);
static DWORD requested;
static unsigned allocations;
static struct { DELITICKET ticket; BYTE items[32]; } storage;

static UINT ILGetSize(LPCITEMIDLIST item)
{
    return item == first ? firstSize : sizeof(second);
}

static HANDLE SHAllocShared(const void *, DWORD size, DWORD)
{
    requested = size;
    ++allocations;
    if (firstSize != sizeof(first))
        return NULL;
    memset(&storage, 0, sizeof(storage));
    return &storage;
}

static void *SHLockSharedEx(HANDLE handle, DWORD, int) { return handle; }
static void SHFreeShared(HANDLE, DWORD) {}
static void SHUnlockShared(void *) {}

''' + create.group() + r'''
static int check(LPCITEMIDLIST a, LPCITEMIDLIST b)
{
    const DWORD offset1 = a ? sizeof(DELITICKET) : 0;
    const DWORD offset2 = b ? sizeof(DELITICKET) + (a ? 8 : 0) : 0;
    const DWORD end = b ? offset2 + sizeof(second) : sizeof(DELITICKET) + (a ? sizeof(first) : 0);
    HANDLE handle = CreateNotificationParam(2, 1, a, b, 42, 1234);
    const DELITICKET *t = &storage.ticket;
    const BYTE *bytes = reinterpret_cast<const BYTE *>(&storage);
    if (handle != &storage || requested != end ||
        t->dwMagic != DELITICKET_MAGIC || t->wEventId != 2 || t->uFlags != 1 ||
        t->dwTick != 1234 || t->ibOffset1 != offset1 || t->ibOffset2 != offset2 ||
        (a && memcmp(bytes + offset1, first, sizeof(first))) ||
        (b && memcmp(bytes + offset2, second, sizeof(second))))
    {
        fprintf(stderr, "PIDLs %d/%d: size %u (need %u), offsets %u/%u, tick %u\n",
                !!a, !!b, requested, end, t->ibOffset1, t->ibOffset2, t->dwTick);
        return 1;
    }
    return 0;
}

int main()
{
    int failures = check(NULL, NULL);
    failures += check(first, NULL);
    failures += check(NULL, second);
    failures += check(first, second);
    allocations = 0;
    firstSize = MAXDWORD - sizeof(DELITICKET) - sizeof(DWORD) + 1;
    CreateNotificationParam(2, 1, first, NULL, 42, 1234);
    firstSize = MAXDWORD;
    CreateNotificationParam(2, 1, first, second, 42, 1234);
    if (allocations)
    {
        fprintf(stderr, "attempted to allocate %u oversized tickets\n", allocations);
        ++failures;
    }
    return failures != 0;
}
'''
with tempfile.TemporaryDirectory(prefix='shell32-ticket-') as directory:
    binary = pathlib.Path(directory) / 'test'
    subprocess.run([args.cxx, '-std=c++17', '-Wall', '-Wextra', '-Werror', '-Wno-unused-parameter',
                    '-x', 'c++', '-', '-o', binary], input=fixture, text=True, check=True)
    raise SystemExit(subprocess.run([binary]).returncode)
