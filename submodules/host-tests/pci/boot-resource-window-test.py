# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Check PnP firmware choices against the forwarding bus windows
# COPYRIGHT:   Copyright 2026 LiberNT contributors

import argparse
from pathlib import Path
import subprocess
import tempfile

parser = argparse.ArgumentParser()
parser.add_argument('--root', type=Path, required=True)
parser.add_argument('--cc', required=True)
args = parser.parse_args()
source = (args.root / 'ntos/io/pnpmgr/pnpresource.c').read_text()


def function(name):
    at = source.index('\n' + name + '(')
    return source[source.rindex('\nstatic\n', 0, at):source.index('\n}\n', at) + 3]


fixture = r'''
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#define _In_
#define _Out_
#define _In_opt_
#define _Inout_
#define _In_reads_opt_(x)
#define _In_reads_(x)
#define PAGED_CODE()
#define ASSERT assert
#define TRUE 1
#define FALSE 0
#define MAXULONGLONG UINT64_MAX
#define NT_SUCCESS(x) ((x) >= 0)
#define RTL_NUMBER_OF(a) (sizeof(a) / sizeof(*(a)))
#define UNREFERENCED_PARAMETER(x) ((void)(x))
#define min(a,b) ((a)<(b)?(a):(b))
#define max(a,b) ((a)>(b)?(a):(b))
typedef int BOOLEAN, NTSTATUS;
typedef uint32_t ULONG;
typedef uint64_t ULONGLONG, *PULONGLONG, KAFFINITY;
typedef int64_t LONGLONG;
typedef void *PVOID;
enum { CmResourceTypePort, CmResourceTypeMemory, CmResourceTypeMemoryLarge,
       CmResourceTypeInterrupt, CmResourceTypeDevicePrivate,
       CmResourceTypeConfigData, CmResourceTypeDeviceSpecific };
enum { CM_RESOURCE_MEMORY_PREFETCHABLE = 1, CM_RESOURCE_INTERRUPT_MESSAGE = 2,
       CM_RESOURCE_INTERRUPT_POLICY_INCLUDED = 4, IOP_RAW_LINE_INTERRUPT_AFFINITY = 0 };
enum { STATUS_SUCCESS = 0, STATUS_CONFLICTING_ADDRESSES = -1 };
typedef struct { LONGLONG QuadPart; } Address;
typedef struct { Address Start, MinimumAddress, MaximumAddress; ULONG Alignment, Length; } Range;
typedef struct {
    ULONG Type, Flags;
    union { Range Generic, Port; struct { KAFFINITY Affinity; } Interrupt; } u;
} IO_RESOURCE_DESCRIPTOR, *PIO_RESOURCE_DESCRIPTOR,
  CM_PARTIAL_RESOURCE_DESCRIPTOR, *PCM_PARTIAL_RESOURCE_DESCRIPTOR;
typedef struct { struct { ULONG Count; CM_PARTIAL_RESOURCE_DESCRIPTOR PartialDescriptors[2]; }
                 PartialResourceList; } FullList, *PCM_FULL_RESOURCE_DESCRIPTOR;
typedef struct { ULONG Count; FullList List[1]; } BootList, *PCM_RESOURCE_LIST;
typedef struct { PCM_RESOURCE_LIST BootResources; } Node, *PDEVICE_NODE;
#define CmiGetNextPartialDescriptor(x) ((x)+1)
#define CmiGetNextResourceDescriptor(x) ((x)+1)
#define IopAllocateMessageInterrupt(...) (assert(0), -1)
#define IopInterruptPolicyAffinity(...) (assert(0), 0)
#define IopReportNoSetting(...) ((void)0)
#define IopResDbCheckDescriptor(...) 0
#define IopResDbCheckBootDescriptor(d,n,c) ((d)->u.Generic.Start.QuadPart == Occupied)
#define IopResDbConflictsWithChosen(d,n,a,k) ((k) && (a)->u.Generic.Start.QuadPart == (d)->u.Generic.Start.QuadPart)
#define IopAdvanceCandidate(...) (assert(0), 0)
#define MmGetPhysicalAddressLimit() (1ULL << 36)
static LONGLONG Occupied = -1;
static CM_PARTIAL_RESOURCE_DESCRIPTOR Apertures[2];
static int Decodes = 1;
static ULONG Count = 1;
static ULONGLONG RtlCmDecodeMemIoResource(PCM_PARTIAL_RESOURCE_DESCRIPTOR d, PULONGLONG first)
{
    *first = d->u.Generic.Start.QuadPart;
    return d->u.Generic.Length;
}
static BOOLEAN IopResDbGetDecodingWindows(PDEVICE_NODE node, ULONG kind, PCM_PARTIAL_RESOURCE_DESCRIPTOR w,
                                          ULONG capacity, ULONG *count)
{
    assert(node && capacity >= Count);
    *count = 0;
    for (ULONG i = 0; i < Count; ++i)
        if (Apertures[i].Type == kind) w[(*count)++] = Apertures[i];
    return Decodes;
}
'''
fixture += function('IopRangeFits') + function('IopLastAlignedStart')
fixture += r'''
static NTSTATUS IopDescribeFromRequirement(PIO_RESOURCE_DESCRIPTOR r, PCM_PARTIAL_RESOURCE_DESCRIPTOR d)
{
    ULONGLONG start, last = r->u.Generic.MaximumAddress.QuadPart;
    if (r->Type == CmResourceTypeMemory) last = min(last, MmGetPhysicalAddressLimit() - 1);
    if (!IopLastAlignedStart(r->u.Generic.MinimumAddress.QuadPart, r->u.Generic.Alignment,
                             r->u.Generic.Length, last, &start)) return STATUS_CONFLICTING_ADDRESSES;
    *d = *r;
    d->u.Generic.Start.QuadPart = start;
    return STATUS_SUCCESS;
}
'''
for name in ('IopPickBootSetting', 'IopSearchDownward', 'IopWindowBounds',
             'IopSearchInsideWindows', 'IopPickOneDescriptor'):
    fixture += function(name)
fixture += r'''
static int failures;
static void check(int line, ULONG type, ULONG flags, LONGLONG start, LONGLONG expected)
{
    BootList boot = { .Count = 1 };
    Node node = { &boot };
    IO_RESOURCE_DESCRIPTOR r = { .Type = type, .Flags = flags }, result = {0};
    r.u.Generic.MaximumAddress.QuadPart = INT64_MAX;
    r.u.Generic.Length = 0x1000;
    r.u.Generic.Alignment = 0x100;
    boot.List[0].PartialResourceList.Count = 1;
    boot.List[0].PartialResourceList.PartialDescriptors[0] = r;
    boot.List[0].PartialResourceList.PartialDescriptors[0].u.Generic.Start.QuadPart = start;
    NTSTATUS status = IopPickOneDescriptor(&r, &node, NULL, NULL, 0, &result);
    if (expected < 0 ? status != STATUS_CONFLICTING_ADDRESSES :
        (status != STATUS_SUCCESS || result.u.Generic.Start.QuadPart != expected ||
         result.Type != type || result.Flags != flags || result.u.Generic.Length != 0x1000))
    {
        fprintf(stderr, "case %d status %d start %#llx expected %#llx\n", line, status,
                (unsigned long long)result.u.Generic.Start.QuadPart, (unsigned long long)expected);
        ++failures;
    }
}
#define CHECK(...) check(__LINE__, __VA_ARGS__)
int main(void)
{
    const ULONG mem = CmResourceTypeMemory, port = CmResourceTypePort, pf = CM_RESOURCE_MEMORY_PREFETCHABLE;
    Apertures[0].Type = mem;
    Apertures[0].u.Generic.Start.QuadPart = 0x4000;
    Apertures[0].u.Generic.Length = 0x4000;
    CHECK(mem, 0, 0x4000, 0x4000);
    CHECK(mem, 0, 0x7000, 0x7000);
    CHECK(mem, 0, 0x7100, 0x7000);
    CHECK(mem, 0, 0x3000, 0x7000);
    CHECK(mem, 0, 0x9000, 0x7000);
    CHECK(port, 0, 0x4000, -1);
    CHECK(mem, pf, 0x5000, 0x5000);
    Occupied = 0x5000;
    CHECK(mem, 0, 0x5000, 0x7000);
    Occupied = -1;
    Apertures[0].Flags = pf;
    CHECK(mem, 0, 0x4000, -1);
    Apertures[1] = Apertures[0];
    Apertures[1].Flags = 0;
    Apertures[1].u.Generic.Start.QuadPart = 0xa000;
    Count = 2;
    CHECK(mem, 0, 0x4000, 0xd000);
    CHECK(mem, pf, 0xb000, 0xb000);
    CHECK(mem, pf, 0x9000, 0x7000);
    Apertures[1].Type = port;
    CHECK(port, 0, 0x4000, 0xd000);
    CHECK(port, 0, 0xb000, 0xb000);
    Apertures[1].u.Generic.Length = 0;
    CHECK(port, 0, 0xb000, -1);
    Decodes = 0;
    CHECK(mem, 0, 0x1000, 0x1000);
    CHECK(mem, 0, 1LL << 36, (1LL << 36) - 0x1000);
    return failures != 0;
}
'''
with tempfile.TemporaryDirectory() as temp:
    binary = Path(temp) / 'boot-resource-window'
    subprocess.run([args.cc, '-std=c11', '-x', 'c', '-', '-o', binary],
                   input=fixture, text=True, check=True)
    subprocess.run([binary], check=True)
