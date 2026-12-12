# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
# PURPOSE:     Check that drivers set a value on every path before they use it
# COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
import argparse
from pathlib import Path
import re
import subprocess
import tempfile

PREFIX = r'''
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define IN
#define NTAPI
#define TRUE 1
#define FALSE 0
#define DPRINT1(...) ((void)0)
#define UNREFERENCED_PARAMETER(x) ((void)(x))
#define NT_SUCCESS(s) ((NTSTATUS)(s) >= 0)
#define STATUS_SUCCESS 0
#define STATUS_NO_MORE_ENTRIES ((NTSTATUS)0x8000001A)
#define STATUS_INSUFFICIENT_RESOURCES ((NTSTATUS)0xC000009A)
#define STATUS_INVALID_PARAMETER ((NTSTATUS)0xC000000D)
#define RtlCopyMemory memcpy
#define PAGE_SIZE 4096
typedef void *PVOID;
typedef char *PCHAR;
typedef unsigned char UCHAR, BOOLEAN;
typedef unsigned short USHORT, WCHAR;
typedef unsigned int ULONG;
typedef int NTSTATUS, LONG;
static int Checks, Failures;
static void Check(int Good, const char *What)
{
    Checks++;
    if (!Good) { printf("FAIL %s\n", What); Failures++; }
}
static int Done(void) { printf("%d checks, %d failures\n", Checks, Failures); return Failures != 0; }
'''

FATX = r'''
#define ROUND_DOWN(n, a) ((n) & ~((a) - 1))
#define MAP_WAIT 1
#define _SEH2_TRY if (1)
#define _SEH2_EXCEPT(x) else
#define _SEH2_YIELD(x) x
#define _SEH2_END
typedef union { struct { ULONG LowPart; LONG HighPart; } u; long long QuadPart; } LARGE_INTEGER, *PLARGE_INTEGER;
typedef struct { USHORT Length, MaximumLength; WCHAR *Buffer; } UNICODE_STRING, *PUNICODE_STRING;
typedef struct { USHORT Length, MaximumLength; char *Buffer; } OEM_STRING, *POEM_STRING;
%s
%s
typedef union { FATX_DIR_ENTRY FatX; } DIR_ENTRY;
typedef struct { void *FileObject; DIR_ENTRY entry; struct { LARGE_INTEGER FileSize; } RFCB; int Root; } VFATFCB, *PVFATFCB;
typedef struct { ULONG StartIndex, DirIndex; DIR_ENTRY DirEntry; UNICODE_STRING LongNameU, ShortNameU; void *DeviceExt; } VFAT_DIRENTRY_CONTEXT, *PVFAT_DIRENTRY_CONTEXT;
static FATX_DIR_ENTRY Directory[3 * PAGE_SIZE / sizeof(FATX_DIR_ENTRY)], Elsewhere[PAGE_SIZE / sizeof(FATX_DIR_ENTRY)];
static int Held, Stray;
#define vfatFCBIsRoot(f) ((f)->Root)
#define vfatFCBInitializeCacheFromVolume(e, f) STATUS_SUCCESS
static void CopyWide(WCHAR *d, const WCHAR *s) { while ((*d++ = *s++)) ; }
#define wcscpy CopyWide
static void CcUnpinData(PVOID c) { Held--; }
static BOOLEAN CcMapData(void *f, PLARGE_INTEGER o, ULONG l, int w, PVOID *c, PVOID *p)
{
    int Good = o->u.HighPart == 0 && o->u.LowPart %% PAGE_SIZE == 0 && o->u.LowPart < sizeof(Directory);
    Stray += !Good;
    Held++;
    *p = Good ? (char *)Directory + o->u.LowPart : (char *)Elsewhere;
    *c = *p;
    return TRUE;
}
static NTSTATUS RtlOemStringToUnicodeString(PUNICODE_STRING d, POEM_STRING s, BOOLEAN a)
{
    int i;
    for (i = 0; i < s->Length; i++) d->Buffer[i] = (UCHAR)s->Buffer[i];
    d->Length = s->Length * sizeof(WCHAR);
    return STATUS_SUCCESS;
}
'''

FATX_MAIN = r'''
static void Walk(int Root, int First, int Last, int End, const char *What)
{
    enum { Count = sizeof(Directory) / sizeof(Directory[0]) };
    char Text[160];
    WCHAR Name[64];
    VFATFCB Fcb = {0};
    VFAT_DIRENTRY_CONTEXT Context = {0};
    PVOID Map = NULL, Page = NULL;
    NTSTATUS Status;
    int i, Expected = Root ? 0 : 2, Seen = 0, Wrong = 0, Next = 0;

    memset(Directory, 0, sizeof(Directory));
    for (i = 0; i < Count; i++)
    {
        Directory[i].FilenameLength = i >= End ? 0xff : i >= First && i <= Last ? 0xe5 : 2;
        Directory[i].Filename[0] = 'a' + i / 16;
        Directory[i].Filename[1] = 'a' + i % 16;
        Expected += Directory[i].FilenameLength == 2;
    }
    memset(Elsewhere, 0xff, sizeof(Elsewhere));
    Held = Stray = 0;
    Fcb.Root = Root;
    Fcb.RFCB.FileSize.u.LowPart = sizeof(Directory);
    Context.LongNameU.Buffer = Name;

    for (;;)
    {
        Status = FATXGetNextDirEntry(&Map, &Page, &Fcb, &Context, Seen == 0);
        if (Status != STATUS_SUCCESS || Seen > Count + 2) break;
        if (Root || Seen >= 2)
        {
            while (Next < Count && Directory[Next].FilenameLength != 2) Next++;
            Wrong += Next >= Count || Name[0] != Directory[Next].Filename[0] || Name[1] != Directory[Next].Filename[1];
            Next++;
        }
        Seen++;
        Context.DirIndex++;
    }
    if (Map) CcUnpinData(Map);

    snprintf(Text, sizeof(Text), "%s, %s: every file is listed", Root ? "root" : "subdirectory", What);
    Check(Status == STATUS_NO_MORE_ENTRIES && Seen == Expected && Wrong == 0, Text);
    snprintf(Text, sizeof(Text), "%s, %s: only pages of the directory are mapped, and all are given back", Root ? "root" : "subdirectory", What);
    Check(Stray == 0 && Held == 0, Text);
}

int main(void)
{
    int Root;
    for (Root = 0; Root < 2; Root++)
    {
        Walk(Root, 1000, 1000, 140, "nothing deleted");
        Walk(Root, 10, 20, 140, "deleted files inside a page");
        Walk(Root, 60, 70, 140, "deleted files across a page");
        Walk(Root, 60, 130, 140, "a whole page of deleted files");
        Walk(Root, 180, 191, 192, "deleted files up to the end");
    }
    return Done();
}
'''

ARBITERS = r'''
#define PagedPool 1
#define PCI_POOL_TAG 1
#define ASSERT_FDO(x) ((void)0)
#define ASSERT_PDO(x) ((void)0)
#define PCI_IS_ROOT_FDO(x) ((x)->Root)
#define _swprintf(...) ((void)0)
typedef enum { PciArb_Io = 1, PciArb_Memory, PciArb_Interrupt, PciArb_BusNumber } PCI_SIGNATURE;
typedef NTSTATUS (*PCI_INITIALIZER)(void *);
typedef struct { PCI_SIGNATURE Signature; PCI_INITIALIZER Initializer; } PCI_INTERFACE, *PPCI_INTERFACE;
typedef struct { struct { struct { UCHAR SubtractiveDecode; } type1; } Dependent; } PCI_PDO_EXTENSION, *PPCI_PDO_EXTENSION;
typedef struct { PPCI_PDO_EXTENSION DeviceExtension; } DEVICE_OBJECT;
typedef struct { int Root, SecondaryExtension, SecondaryExtLock; UCHAR BaseBus; DEVICE_OBJECT *PhysicalDeviceObject; } PCI_FDO_EXTENSION, *PPCI_FDO_EXTENSION;
typedef struct { int Header; PPCI_FDO_EXTENSION BusFdoExtension; PPCI_INTERFACE Interface; WCHAR InstanceName[24]; } PCI_ARBITER_INSTANCE, *PPCI_ARBITER_INSTANCE;
static const char *PciArbiterNames[] = {"I/O Port", "Memory", "Interrupt", "Bus Number"};
static PPCI_INTERFACE PciInterfaces[4];
static PCI_ARBITER_INSTANCE Pool[4];
static int Linked, Used, NoMemory;
static void PciArbiterDestructor(void) { }
static void *ExAllocatePoolWithTag(int t, size_t n, int g) { return NoMemory ? NULL : &Pool[Used++]; }
#define PcipLinkSecondaryExtension(a, b, c, d, e) (Linked++)
static NTSTATUS Works(void *i) { return STATUS_SUCCESS; }
static NTSTATUS Fails(void *i) { return STATUS_INVALID_PARAMETER; }
'''

ARBITERS_MAIN = r'''
static NTSTATUS Start(int Root, int Subtractive, int Registered, PCI_INITIALIZER Initializer, int Empty)
{
    static PCI_INTERFACE Interfaces[3];
    static const PCI_SIGNATURE Kinds[] = {PciArb_BusNumber, PciArb_Memory, PciArb_Io};
    PCI_PDO_EXTENSION Pdo = {{{Subtractive}}};
    DEVICE_OBJECT Device = {&Pdo};
    PCI_FDO_EXTENSION Fdo = {Root};
    int i;
    Fdo.PhysicalDeviceObject = &Device;
    memset(PciInterfaces, 0, sizeof(PciInterfaces));
    for (i = 0; i < Registered; i++)
    {
        Interfaces[i].Signature = Kinds[i];
        Interfaces[i].Initializer = Initializer;
        PciInterfaces[i] = &Interfaces[i];
    }
    Linked = Used = 0;
    NoMemory = Empty;
    return PciInitializeArbiters(&Fdo);
}

int main(void)
{
    Check(Start(1, 0, 3, Works, 0) == STATUS_SUCCESS && Linked == 3, "the root bus gets its three arbiters");
    Check(Start(0, 0, 3, Works, 0) == STATUS_SUCCESS && Linked == 3, "a bridge gets its three arbiters");
    Check(Start(0, 1, 3, Works, 0) == STATUS_SUCCESS && Linked == 0, "a bridge with subtractive decode starts without arbiters");
    Check(Start(1, 0, 0, Works, 0) == STATUS_SUCCESS && Linked == 0, "a bus starts when no arbiter is registered");
    Check(Start(1, 0, 3, Works, 1) == STATUS_INSUFFICIENT_RESOURCES && Linked == 0, "missing memory is reported");
    Check(Start(1, 0, 3, Fails, 0) == STATUS_INVALID_PARAMETER && Linked == 0, "a failed arbiter is reported");
    return Done();
}
'''


DELETE = r'''
#include <setjmp.h>
#define ASSERT(x) ((void)0)
#define DPRINT(...) ((void)0)
#define PIN_WAIT 1
#define OUT
#define _SEH2_TRY if (1)
#define _SEH2_EXCEPT(x) else
#define _SEH2_YIELD(x) x
#define _SEH2_END
#define _SEH2_GetExceptionCode() STATUS_IO_DEVICE_ERROR
#define STATUS_IO_DEVICE_ERROR ((NTSTATUS)0xC0000185)
#define STATUS_FILE_CORRUPT_ERROR ((NTSTATUS)0xC0000102)
#define VFAT_BREAK_ON_CORRUPTION 1
#define FAT32 3
typedef ULONG *PULONG;
typedef LONG *PLONG;
typedef union { struct { ULONG LowPart; LONG HighPart; } u; long long QuadPart; } LARGE_INTEGER, *PLARGE_INTEGER;
typedef struct { UCHAR Filename[11], Pad[9]; ULONG FileSize, First; USHORT CreationTime, CreationDate; } FAT_DIR_ENTRY, *PFAT_DIR_ENTRY;
typedef struct { UCHAR FilenameLength, Pad[19]; ULONG FileSize, First; USHORT CreationTime, CreationDate; } FATX_DIR_ENTRY, *PFATX_DIR_ENTRY;
typedef union { FAT_DIR_ENTRY Fat; FATX_DIR_ENTRY FatX; } DIR_ENTRY, *PDIR_ENTRY;
typedef struct _FCB { struct _FCB *parentFcb; void *FileObject; ULONG startIndex, dirIndex; } VFATFCB, *PVFATFCB;
typedef struct { ULONG FirstCluster, FileSize; USHORT CreationTime, CreationDate; } VFAT_MOVE_CONTEXT, *PVFAT_MOVE_CONTEXT;
typedef struct _EXT { struct { ULONG FatType; } FatInfo; int FatResource, AvailableClustersValid; ULONG AvailableClusters;
    NTSTATUS (*GetNextCluster)(struct _EXT *, ULONG, PULONG); NTSTATUS (*WriteCluster)(struct _EXT *, ULONG, ULONG, PULONG); } DEVICE_EXTENSION, *PDEVICE_EXTENSION;
static struct { ULONG Flags; } Global, *VfatGlobalData = &Global;
static DIR_ENTRY Page;
static ULONG Fat[32];
static int Held, Locked, Reads, Foreign, GoodReads, GoodWrites;
static jmp_buf Endless;
#define vfatFCBInitializeCacheFromVolume(e, f) STATUS_SUCCESS
#define vfatVolumeIsFatX(e) TRUE
#define vfatDirEntryGetFirstCluster(e, d) (Page.Fat.First)
#define FAT32UpdateFreeClustersCount(e) ((void)0)
#define CcPinRead(f, o, n, w, c, p) (Held++, *(c) = &Page, *(p) = &Page)
#define CcSetDirtyPinnedData(c, l) ((void)0)
#define CcUnpinData(c) (Held--)
#define ExAcquireResourceSharedLite(r, w) (Locked++)
#define ExAcquireResourceExclusiveLite(r, w) (Locked++)
#define ExReleaseResourceLite(r) (Locked--)
#define InterlockedIncrement(p) (++*(p))
#define InterlockedDecrement(p) (--*(p))
static NTSTATUS ReadFat(PDEVICE_EXTENSION e, ULONG c, PULONG n)
{
    if (++Reads > 100) longjmp(Endless, 1);
    if (Reads > GoodReads) return STATUS_IO_DEVICE_ERROR;
    *n = Fat[c];
    return Fat[c] ? STATUS_SUCCESS : STATUS_FILE_CORRUPT_ERROR;
}
static NTSTATUS WriteFat(PDEVICE_EXTENSION e, ULONG c, ULONG v, PULONG o)
{
    if (c < 4 || c > 7) { Foreign++; return STATUS_IO_DEVICE_ERROR; }
    if (GoodWrites-- <= 0) return STATUS_IO_DEVICE_ERROR;
    *o = Fat[c];
    Fat[c] = v;
    return STATUS_SUCCESS;
}
'''

DELETE_MAIN = r'''
static void Delete(NTSTATUS (*Routine)(PDEVICE_EXTENSION, PVFATFCB, PVFAT_MOVE_CONTEXT), const char *Kind, int Read, int Write, int Freed, const char *What)
{
    char Text[160];
    volatile int Ended = FALSE;
    int i, Empty = 0;
    DEVICE_EXTENSION Device = {{FAT32}};
    VFATFCB Parent = {0}, File = {&Parent};

    Device.AvailableClustersValid = TRUE;
    Device.AvailableClusters = 10;
    Device.GetNextCluster = ReadFat;
    Device.WriteCluster = WriteFat;
    for (i = 0; i < 32; i++) Fat[i] = 0xffffffff;
    for (i = 4; i < 7; i++) Fat[i] = i + 1;
    Page.Fat.First = 4;
    Held = Locked = Reads = Foreign = 0;
    GoodReads = Read;
    GoodWrites = Write;
    if (!setjmp(Endless))
    {
        Routine(&Device, &File, NULL);
        Ended = TRUE;
    }
    for (i = 4; i < 8; i++) Empty += Fat[i] == 0;

    snprintf(Text, sizeof(Text), "%s, %s: the delete ends", Kind, What);
    Check(Ended && Held == 0 && Locked == 0, Text);
    snprintf(Text, sizeof(Text), "%s, %s: only clusters of the file are freed", Kind, What);
    Check(Foreign == 0 && Empty == Freed, Text);
    snprintf(Text, sizeof(Text), "%s, %s: the free cluster count matches", Kind, What);
    Check(Device.AvailableClusters == 10 + Freed, Text);
}

int main(void)
{
    int i;
    for (i = 0; i < 2; i++)
    {
        NTSTATUS (*Routine)(PDEVICE_EXTENSION, PVFATFCB, PVFAT_MOVE_CONTEXT) = i ? FATXDelEntry : FATDelEntry;
        const char *Kind = i ? "FATX" : "FAT";
        Delete(Routine, Kind, 100, 100, 4, "a disk that works");
        Delete(Routine, Kind, 0, 100, 1, "no cluster can be read");
        Delete(Routine, Kind, 2, 100, 3, "the third cluster cannot be read");
        Delete(Routine, Kind, 2, 2, 2, "the disk is gone after two clusters");
    }
    return Done();
}
'''


def read(path):
    return (ROOT / path).read_text(encoding='latin-1').replace('\r\n', '\n')


def function(source, name):
    match = re.search(r'(?m)^' + re.escape(name) + r'\([^;{]*?\)\s*\{', source, re.S)
    start = match.start()
    while re.fullmatch(r'[A-Za-z_][\w *]*', source[source.rfind('\n', 0, start - 1) + 1:start].strip()):
        start = source.rfind('\n', 0, start - 1) + 1
    return source[start:source.index('\n}', match.end()) + 2] + '\n\n'


def vfatfs_fatx_walk():
    header = read('drivers/filesystems/vfatfs/vfat.h')
    entry = re.search(r'struct _FATXDirEntry\n\{.*?\n\};', header, re.S).group(0).replace('unsigned long', 'unsigned int')
    entry += '\ntypedef struct _FATXDirEntry FATX_DIR_ENTRY, *PFATX_DIR_ENTRY;'
    macros = '\n'.join(re.findall(r'(?m)^#define FATX_ENTR(?:Y_DELETED|Y_END|IES_PER_PAGE)\b.*$', header))
    return FATX % (entry, macros) + function(read('drivers/filesystems/vfatfs/direntry.c'), 'FATXGetNextDirEntry') + FATX_MAIN


def vfatfs_delete():
    fat = read('drivers/filesystems/vfatfs/fat.c')
    directory = read('drivers/filesystems/vfatfs/dirwr.c')
    return (DELETE + function(fat, 'GetNextCluster') + function(fat, 'WriteCluster') +
            function(directory, 'FATDelEntry') + function(directory, 'FATXDelEntry') + DELETE_MAIN)


def pcix_arbiters():
    return ARBITERS + function(read('drivers/bus/pcix/arb/arb_comn.c'), 'PciInitializeArbiters') + ARBITERS_MAIN


parser = argparse.ArgumentParser()
parser.add_argument('--root', required=True, type=Path)
parser.add_argument('--cc', default='cc')
args = parser.parse_args()
ROOT = args.root

failed = 0
with tempfile.TemporaryDirectory() as temporary:
    for case in (vfatfs_fatx_walk, vfatfs_delete, pcix_arbiters):
        source = Path(temporary) / (case.__name__ + '.c')
        program = source.with_suffix('')
        source.write_text(PREFIX + case(), encoding='latin-1')
        subprocess.run([args.cc, '-std=gnu11', '-w', '-fshort-wchar', '-ftrivial-auto-var-init=pattern',
                        str(source), '-o', str(program)], check=True)
        result = subprocess.run([str(program)], timeout=60, capture_output=True, text=True)
        print(f'{case.__name__}: exit {result.returncode}')
        print(''.join('  ' + line + '\n' for line in result.stdout.splitlines()), end='')
        failed |= result.returncode != 0
raise SystemExit(failed)
