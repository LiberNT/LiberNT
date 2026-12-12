# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Run driver routines with one allocation that fails
# COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
import argparse
from pathlib import Path
import re
import subprocess
import tempfile

PREFIX = r'''
#include <assert.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define IN
#define OUT
#define NTAPI
#define TRUE 1
#define FALSE 0
#define ASSERT(x) ((void)0)
#define DPRINT(...) ((void)0)
#define DPRINT1(...) ((void)0)
#define PAGE_SIZE 4096
#define UNICODE_NULL ((WCHAR)0)
#define NT_SUCCESS(s) ((NTSTATUS)(s) >= 0)
#define STATUS_SUCCESS 0
#define STATUS_UNSUCCESSFUL ((NTSTATUS)0xC0000001)
#define STATUS_INVALID_PARAMETER ((NTSTATUS)0xC000000D)
#define STATUS_BUFFER_OVERFLOW ((NTSTATUS)0x80000005)
#define STATUS_BUFFER_TOO_SMALL ((NTSTATUS)0xC0000023)
#define STATUS_OBJECT_NAME_INVALID ((NTSTATUS)0xC0000033)
#define STATUS_OBJECT_NAME_NOT_FOUND ((NTSTATUS)0xC0000034)
#define STATUS_OBJECT_PATH_NOT_FOUND ((NTSTATUS)0xC000003A)
#define STATUS_DISK_FULL ((NTSTATUS)0xC000007F)
#define STATUS_INSUFFICIENT_RESOURCES ((NTSTATUS)0xC000009A)
#define STATUS_NAME_TOO_LONG ((NTSTATUS)0xC0000106)
#define EXCEPTION_EXECUTE_HANDLER 1
#define _SEH2_TRY Raised = 0; do
#define _SEH2_EXCEPT(x) while (0); if (Raised)
#define _SEH2_END
#define _SEH2_YIELD(x) x
#define _SEH2_GetExceptionCode() STATUS_UNSUCCESSFUL
#define RtlCopyMemory memcpy
#define RtlMoveMemory memmove
#define RtlZeroMemory(p, n) memset((p), 0, (n))
#define BooleanFlagOn(a, b) (((a) & (b)) != 0)
#define max(a, b) ((a) > (b) ? (a) : (b))
#define RTL_CONSTANT_STRING(s) {sizeof(s) - sizeof((s)[0]), sizeof(s), s}
#define FILE_ATTRIBUTE_DIRECTORY 0x10
typedef void *PVOID, *HANDLE, VOID;
typedef char CHAR, *PCHAR;
typedef unsigned char UCHAR, *PUCHAR, BOOLEAN, *PBOOLEAN;
typedef unsigned short USHORT, WCHAR, *PWSTR, *PWCHAR, USAGE, *PUSAGE;
typedef unsigned int ULONG, *PULONG;
typedef int NTSTATUS, LONG;
typedef unsigned long long ULONGLONG, *PULONGLONG;
typedef long long LONGLONG;
typedef uintptr_t ULONG_PTR;
typedef struct { USHORT Length, MaximumLength; PWSTR Buffer; } UNICODE_STRING, *PUNICODE_STRING;
typedef struct { USHORT Length, MaximumLength; PCHAR Buffer; } OEM_STRING;
typedef union { struct { ULONG LowPart; LONG HighPart; } u; LONGLONG QuadPart; } LARGE_INTEGER;
typedef struct _LIST_ENTRY { struct _LIST_ENTRY *Flink, *Blink; } LIST_ENTRY;
enum { NonPagedPool, PagedPool };
static int Raised, FailAt, Calls, Outstanding;
static void *ExAllocatePoolWithTag(int Pool, size_t Size, ULONG Tag)
{
    if (++Calls == FailAt) return NULL;
    Outstanding++;
    return calloc(1, Size);
}
static void ExFreePoolWithTag(void *p, ULONG Tag) { assert(p); Outstanding--; free(p); }
#define ExFreePool(p) ExFreePoolWithTag((p), 0)
#define ExAllocatePoolUninitialized ExAllocatePoolWithTag
static int Report(int Good)
{
    if (!Good) puts("FAIL wrong result after the failed allocation");
    return !Good;
}
'''


def function(source, name):
    match = re.search(r'(?m)^' + re.escape(name) + r'\([^;{]*?\)\n\{', source)
    start = match.start()
    while re.fullmatch(r'[A-Za-z_][\w *]*', source[source.rfind('\n', 0, start - 1) + 1:start].strip()):
        start = source.rfind('\n', 0, start - 1) + 1
    return source[start:source.index('\n}', match.end()) + 2] + '\n\n'


VFAT = r'''
#define FATX_ENTRIES_PER_PAGE 64
#define FAT_ENTRIES_PER_PAGE 128
#define ENTRY_VOLUME(x, e) 1
#define ENTRY_END(x, e) 1
#define _A_VOLID 8
#define TAG_FCB 1
#define TAG_DIRENT 2
#define PIN_WAIT 1
#define MAP_WAIT 1
#define FAT32 2
#define FastIoIsNotPossible 0
#define FCB_CACHE_INITIALIZED 1
#define FILE_DIRECTORY_FILE 1
#define VFAT_CASE_LOWER_BASE 8
#define VFAT_CASE_LOWER_EXT 16
#define LONGNAME_MAX_LENGTH 256
#pragma pack(push, 1)
typedef struct {
    union { struct { UCHAR Filename[8], Ext[3]; }; UCHAR ShortName[11]; };
    UCHAR Attrib, lCase, CreationTimeMs;
    USHORT CreationTime, CreationDate, AccessDate, FirstClusterHigh, UpdateTime, UpdateDate, FirstCluster;
    ULONG FileSize;
} FAT_DIR_ENTRY, *PFAT_DIR_ENTRY;
typedef struct { UCHAR id; WCHAR name0_4[5]; UCHAR attr, reserved, alias_checksum; WCHAR name5_10[6]; UCHAR start[2]; WCHAR name11_12[2]; } slot;
#pragma pack(pop)
_Static_assert(sizeof(FAT_DIR_ENTRY) == 32 && sizeof(slot) == 32, "directory entries are 32 bytes");
typedef struct { int Unused; } GENERATE_NAME_CONTEXT;
typedef struct { UCHAR FilenameLength, Attrib, Filename[42]; ULONG FirstCluster, FileSize; USHORT UpdateTime, UpdateDate, CreationTime, CreationDate, AccessTime, AccessDate; } FATX_DIR_ENTRY, *PFATX_DIR_ENTRY;
typedef union { FAT_DIR_ENTRY Fat; FATX_DIR_ENTRY FatX; } DIR_ENTRY, *PDIR_ENTRY;
typedef struct _FCB {
    DIR_ENTRY entry;
    struct { ULONG Hash; } Hash, ShortHash;
    struct { LARGE_INTEGER FileSize, ValidDataLength, AllocationSize; int IsFastIoPossible; } RFCB;
    int RefCount, dirIndex, Flags;
    UNICODE_STRING PathNameU, LongNameU;
    LIST_ENTRY ParentListHead, ParentListEntry;
    struct _FCB *parentFcb;
    void *FileObject;
} VFATFCB, *PVFATFCB;
typedef struct { struct { ULONG rootDirectorySectors, BytesPerSector, FatType, RootCluster, BytesPerCluster; } FatInfo; PVFATFCB RootFcb; int DirResource; } DEVICE_EXTENSION, *PDEVICE_EXTENSION, VCB, *PVCB;
typedef struct { ULONG Type; PVOID DeviceExtension; struct { USHORT VolumeLabelLength; WCHAR VolumeLabel[32]; } *Vpb; } DEVICE_OBJECT, *PDEVICE_OBJECT;
typedef struct { UNICODE_STRING LongNameU, ShortNameU; DIR_ENTRY DirEntry; ULONG StartIndex, DirIndex; PDEVICE_EXTENSION DeviceExt; } VFAT_DIRENTRY_CONTEXT, *PVFAT_DIRENTRY_CONTEXT;
typedef struct { ULONG FirstCluster, FileSize; USHORT CreationDate, CreationTime; BOOLEAN InPlace; } VFAT_MOVE_CONTEXT, *PVFAT_MOVE_CONTEXT;
typedef struct { ULONG VolumeLabelLength; WCHAR VolumeLabel[1]; } FILE_FS_LABEL_INFORMATION, *PFILE_FS_LABEL_INFORMATION;
static BOOLEAN FatX;
static DIR_ENTRY Page[PAGE_SIZE / sizeof(DIR_ENTRY)], NewDirectory[PAGE_SIZE / sizeof(DIR_ENTRY)];
static int Released, Dirty, Pinned, Pins, FailPin, Clusters;
static ULONG FreeSlot;
static BOOLEAN vfatVolumeIsFatX(PDEVICE_EXTENSION e) { return FatX; }
static PVFATFCB vfatNewFCB(PDEVICE_EXTENSION e, PUNICODE_STRING n) { return ExAllocatePoolWithTag(NonPagedPool, sizeof(VFATFCB), TAG_FCB); }
static NTSTATUS NextCluster(PDEVICE_EXTENSION e, ULONG f, PULONG c, BOOLEAN x) { *c = x ? 5 : 0xffffffff; Clusters += x; return STATUS_SUCCESS; }
static NTSTATUS WriteCluster(PDEVICE_EXTENSION e, ULONG c, ULONG v) { assert(c == 5 && v == 0); Clusters--; return STATUS_SUCCESS; }
static NTSTATUS FAT32UpdateFreeClustersCount(PDEVICE_EXTENSION e) { return STATUS_SUCCESS; }
static NTSTATUS FindFile(PDEVICE_EXTENSION e, PVFATFCB p, PUNICODE_STRING n, PVFAT_DIRENTRY_CONTEXT c, BOOLEAN f) { return STATUS_OBJECT_NAME_NOT_FOUND; }
static BOOLEAN RtlIsNameLegalDOS8Dot3(PUNICODE_STRING s, OEM_STRING *o, PBOOLEAN b) { *b = FALSE; if (s->Length > 24) return FALSE; memcpy(o->Buffer, "SHORT.TXT", 9); o->Length = 9; return TRUE; }
static void RtlGenerate8dot3Name(PUNICODE_STRING n, BOOLEAN a, GENERATE_NAME_CONTEXT *c, PUNICODE_STRING s) { memcpy(s->Buffer, L"SHORT.TXT", 18); s->Length = 18; }
static NTSTATUS RtlUpcaseUnicodeString(PUNICODE_STRING d, PUNICODE_STRING s, BOOLEAN a) { d->Length = s->Length; memcpy(d->Buffer, s->Buffer, s->Length); return STATUS_SUCCESS; }
static NTSTATUS vfatFCBInitializeCacheFromVolume(PDEVICE_EXTENSION e, PVFATFCB f) { f->Flags |= FCB_CACHE_INITIALIZED; f->FileObject = NewDirectory; return STATUS_SUCCESS; }
static void vfatAddFCBToTable(PDEVICE_EXTENSION e, PVFATFCB f) { f->RefCount++; }
static PVFATFCB vfatGrabFCBFromTable(PDEVICE_EXTENSION e, PUNICODE_STRING n) { return NULL; }
static void vfatGrabFCB(PDEVICE_EXTENSION e, PVFATFCB f) { f->RefCount++; }
static void vfatReleaseFCB(PDEVICE_EXTENSION e, PVFATFCB f) { f->RefCount--; Released++; }
static BOOLEAN vfatFCBIsDirectory(PVFATFCB f) { return f->entry.Fat.Attrib != 0xff; }
static BOOLEAN vfatFCBIsRoot(PVFATFCB f) { return TRUE; }
static NTSTATUS vfatMakeFullName(PVFATFCB d, PUNICODE_STRING l, PUNICODE_STRING s, PUNICODE_STRING n) { n->Buffer = ExAllocatePoolWithTag(PagedPool, 8, TAG_FCB); return STATUS_SUCCESS; }
static NTSTATUS vfatInitFCBFromDirEntry(PVCB v, PVFATFCB d, PVFATFCB f, PVFAT_DIRENTRY_CONTEXT c) { f->dirIndex = 1; return STATUS_SUCCESS; }
static NTSTATUS vfatDirFindFile(PDEVICE_EXTENSION e, PVFATFCB d, PUNICODE_STRING n, PVFATFCB *f) { return STATUS_OBJECT_NAME_NOT_FOUND; }
static void InsertTailList(LIST_ENTRY *h, LIST_ENTRY *e) { }
static BOOLEAN RtlEqualUnicodeString(PUNICODE_STRING a, PUNICODE_STRING b, BOOLEAN c) { return a->Length == b->Length; }
static void RtlCopyUnicodeString(PUNICODE_STRING a, PUNICODE_STRING b) { a->Length = b->Length; memcpy(a->Buffer, b->Buffer, b->Length); }
static void RtlInitEmptyUnicodeString(PUNICODE_STRING s, PWSTR b, USHORT n) { s->Length = 0; s->MaximumLength = n; s->Buffer = b; }
static void RtlAppendUnicodeToString(PUNICODE_STRING a, const WCHAR *b) { }
static void RtlAppendUnicodeStringToString(PUNICODE_STRING a, PUNICODE_STRING b) { }
static NTSTATUS RtlUnicodeStringToOemString(OEM_STRING *o, PUNICODE_STRING s, BOOLEAN a) { for (o->Length = 0; o->Length < s->Length / 2; o->Length++) o->Buffer[o->Length] = (CHAR)s->Buffer[o->Length]; return STATUS_SUCCESS; }
static NTSTATUS RtlOemStringToUnicodeString(PUNICODE_STRING s, OEM_STRING *o, BOOLEAN a) { s->Length = 2; return STATUS_SUCCESS; }
static void vfat8Dot3ToString(FAT_DIR_ENTRY *e, PUNICODE_STRING s) { s->Length = 2; }
static int Pin(void *f, LARGE_INTEGER *o, ULONG n, ULONG w, PVOID *c, PVOID *b)
{
    if (++Pins == FailPin) return 0;
    *c = *b = (PUCHAR)(f ? NewDirectory : Page) + o->u.LowPart;
    Pinned++;
    return 1;
}
/* Leaves the _SEH2_TRY block: a longjmp would lose the locals set inside it in optimized builds */
#define CcMapData(...) if (!Pin(__VA_ARGS__)) { Raised = 1; break; }
#define CcPinRead CcMapData
static void CcSetDirtyPinnedData(PVOID c, PVOID l) { Dirty++; }
static void CcUnpinData(PVOID c) { Pinned--; }
static BOOLEAN vfatFindDirSpace(PDEVICE_EXTENSION e, PVFATFCB f, ULONG n, PULONG i) { *i = FreeSlot; return TRUE; }
static NTSTATUS VfatReadDisk(PDEVICE_OBJECT d, LARGE_INTEGER *o, ULONG n, PUCHAR b, BOOLEAN x) { return STATUS_SUCCESS; }
static void ExAcquireResourceExclusiveLite(int *r, BOOLEAN w) { }
static void ExReleaseResourceLite(int *r) { }
static void KeQuerySystemTime(LARGE_INTEGER *t) { }
static void FsdSystemTimeToDosDateTime(PDEVICE_EXTENSION e, LARGE_INTEGER *t, USHORT *d, USHORT *h) { }
static NTSTATUS vfatUpdateFCB(PDEVICE_EXTENSION e, PVFATFCB f, PVFAT_DIRENTRY_CONTEXT c, PVFATFCB p) { return STATUS_SUCCESS; }
static DEVICE_EXTENSION Volume;
'''


# Creates NAME twice: the first attempt fails and must leave nothing behind, the second one must work.
FAT_CREATE = r'''
    static const DIR_ENTRY Unused[PAGE_SIZE / sizeof(DIR_ENTRY)];
    VFATFCB Directory = {.Flags = FCB_CACHE_INITIALIZED}, *File = NULL;
    UNICODE_STRING Name = RTL_CONSTANT_STRING(L"a rather long file name.txt");
    const PFAT_DIR_ENTRY Entries = (PFAT_DIR_ENTRY)Page;
    const ULONG Last = %d + 3;
    NTSTATUS Status;
    int Good;

    FreeSlot = %d;
    FailPin = %d;
    Volume.FatInfo.BytesPerCluster = 512;
    Status = FATAddEntry(&Volume, &Name, &File, &Directory, %s, 0, NULL);
    Good = Status == %s && !File && !Outstanding && !Dirty && !Pinned && !Clusters && !memcmp(Page, Unused, sizeof(Page));
    Dirty = 0;
    memset(Page, 0, sizeof(Page));
    File = NULL;
    Clusters = 0;
    Status = FATAddEntry(&Volume, &Name, &File, &Directory, %s, 0, NULL);
    Good = Good && Status == STATUS_SUCCESS && File && Dirty && !Pinned && Clusters == %d;
    Good = Good && Entries[Last - 3].ShortName[0] == 0x43 && Entries[Last - 3].Attrib == 0xf && Entries[Last - 2].ShortName[0] == 2
           && Entries[Last - 1].ShortName[0] == 1 && !memcmp(Entries[Last].ShortName, "SHORT   TXT", 11);
    Good = Good && Entries[Last].FirstCluster == 5 * %d && ((PFAT_DIR_ENTRY)NewDirectory)[0].ShortName[0] == '.' * %d;
    return Report(Good);
'''


def fat_create(slot, directory=0, pool=0, pin=0):
    options = 'FILE_DIRECTORY_FILE' if directory else '0'
    status = 'STATUS_UNSUCCESSFUL' if pin else 'STATUS_INSUFFICIENT_RESOURCES'
    return vfat('dirwr.c', 'FATAddEntry', FAT_CREATE % (slot, slot, pin, options, status, options, directory,
                                                        directory, directory), pool)


def vfat(file, name, body, fail):
    def build(read):
        fcb = read('drivers/filesystems/vfatfs/fcb.c')
        names = ['vfatMakeRootFCB', 'vfatOpenRootFCB', 'vfatMakeFCBFromDirEntry', 'vfatGetFCBForFile']
        code = ''.join(function(fcb, each) for each in names)
        if name not in names:
            code += function(read('drivers/filesystems/vfatfs/' + file), name)
        return VFAT + code + 'int main(void)\n{\n    FailAt = %d;\n%s}\n' % (fail, body)
    return build


PCIX = r'''
#define PCI_POOL_TAG 1
#define REG_BINARY 3
#define PCI_INVALID_VENDORID 0xffff
#define PCI_HACK_HAS_REVISION_INFO 1
#define PCI_HACK_HAS_SUBSYSTEM_INFO 2
#define PCI_HACK_ENTRY_SIZE 16
#define PCI_HACK_ENTRY_REV_SIZE 20
#define PCI_HACK_ENTRY_SUBSYS_SIZE 32
#define PCI_HACK_ENTRY_FULL_SIZE 36
enum { KeyFullInformation, KeyValueFullInformation };
typedef struct { ULONG Values; } KEY_FULL_INFORMATION, *PKEY_FULL_INFORMATION;
typedef struct { ULONG Type, DataOffset, DataLength, NameLength; WCHAR Name[1]; } KEY_VALUE_FULL_INFORMATION, *PKEY_VALUE_FULL_INFORMATION;
typedef struct { USHORT VendorID, DeviceID, SubVendorID, SubSystemID; ULONGLONG HackFlags; USHORT RevisionID; UCHAR Flags; } PCI_HACK_ENTRY, *PPCI_HACK_ENTRY;
static PPCI_HACK_ENTRY PciHackTable;
static NTSTATUS ZwQueryKey(HANDLE k, int c, PVOID b, ULONG n, PULONG r) { *r = sizeof(KEY_FULL_INFORMATION); if (!b) return STATUS_BUFFER_TOO_SMALL; ((PKEY_FULL_INFORMATION)b)->Values = 1; return STATUS_SUCCESS; }
static NTSTATUS ZwEnumerateValueKey(HANDLE k, ULONG i, int c, PVOID b, ULONG n, PULONG r) { ((PKEY_VALUE_FULL_INFORMATION)b)->Type = 0; return k ? STATUS_UNSUCCESSFUL : STATUS_SUCCESS; }
static BOOLEAN PciStringToUSHORT(PWCHAR s, USHORT *v) { return FALSE; }
'''


def pcix(key, fail, good):
    def build(read):
        return PCIX + function(read('drivers/bus/pcix/init.c'), 'PciBuildHackTable') + r'''
int main(void)
{
    FailAt = %d;
    NTSTATUS Status = PciBuildHackTable((HANDLE)%dl);
    return Report(%s);
}
''' % (fail, key, good)
    return build


HID = r'''
#define KBDHID_TAG 1
#define MOUHID_TAG 2
#define HIDP_STATUS_SUCCESS 0x110000
enum { IOCTL_HID_GET_COLLECTION_INFORMATION, IOCTL_HID_GET_COLLECTION_DESCRIPTOR, HidP_Input, HID_USAGE_PAGE_KEYBOARD, HID_USAGE_PAGE_BUTTON, HID_USAGE_PAGE_GENERIC,
       HID_USAGE_GENERIC_POINTER, HID_USAGE_GENERIC_MOUSE, HIDP_LINK_COLLECTION_UNSPECIFIED, HID_USAGE_GENERIC_X, HID_USAGE_GENERIC_Y, HID_USAGE_GENERIC_WHEEL, HID_USAGE_GENERIC_Z, WHEELMOUSE_HID_HARDWARE };
typedef struct { ULONG DescriptorSize; } HID_COLLECTION_INFORMATION;
typedef PVOID PHIDP_PREPARSED_DATA;
typedef struct { USAGE Usage, UsagePage; USHORT InputReportByteLength, NumberInputDataIndices; } HIDP_CAPS;
typedef struct { USAGE UsagePage; BOOLEAN IsAbsolute; } HIDP_VALUE_CAPS;
typedef struct { USAGE Usage, UsagePage; } USAGE_AND_PAGE, *PUSAGE_AND_PAGE;
typedef struct { ULONG ReportLength; PVOID Report, ReportMDL, UsageListBuffer, CurrentUsageList, PreviousUsageList, MakeUsageList, BreakUsageList, PreparsedData; USHORT UsageListLength; struct { UCHAR KeyboardMode; USHORT NumberOfKeysTotal; } Attributes; HIDP_VALUE_CAPS ValueCapsX, ValueCapsY; USHORT MouseIdentifier, WheelUsagePage; BOOLEAN MouseAbsolute; } EXTENSION, *PKBDHID_DEVICE_EXTENSION, *PMOUHID_DEVICE_EXTENSION;
typedef struct { PVOID DeviceExtension; } DEVICE_OBJECT, *PDEVICE_OBJECT;
static NTSTATUS KbdHid_SubmitRequest(PDEVICE_OBJECT d, ULONG c, ULONG i, PVOID in, ULONG o, PVOID out) { if (c == IOCTL_HID_GET_COLLECTION_INFORMATION) ((HID_COLLECTION_INFORMATION *)out)->DescriptorSize = 16; return STATUS_SUCCESS; }
#define MouHid_SubmitRequest KbdHid_SubmitRequest
static NTSTATUS HidP_GetCaps(PVOID p, HIDP_CAPS *c) { memset(c, 0, sizeof(*c)); c->Usage = HID_USAGE_GENERIC_MOUSE; c->UsagePage = HID_USAGE_PAGE_GENERIC; c->InputReportByteLength = 8; return HIDP_STATUS_SUCCESS; }
static ULONG HidP_MaxUsageListLength(int t, USAGE p, PVOID d) { return 3; }
static NTSTATUS HidP_GetSpecificValueCaps(int t, USAGE p, USHORT l, USAGE u, HIDP_VALUE_CAPS *v, USHORT *n, PVOID d) { return 0; }
static PVOID IoAllocateMdl(PVOID v, ULONG n, BOOLEAN s, BOOLEAN q, PVOID i) { return ExAllocatePoolWithTag(NonPagedPool, 64, 0); }
static void IoFreeMdl(PVOID m) { ExFreePoolWithTag(m, 0); }
static void MmBuildMdlForNonPagedPool(PVOID m) { *(volatile char *)m = 1; }
'''


def hid(driver, prefix, fail):
    def build(read):
        source = read(f'drivers/hid/{driver}/{driver}.c')
        return HID + function(source, prefix + '_FreeResources') + function(source, prefix + '_StartDevice') + r'''
int main(void)
{
    static EXTENSION Extension;
    DEVICE_OBJECT Device = {&Extension};
    int Good;

    FailAt = %d;
    Good = %s_StartDevice(&Device) == STATUS_INSUFFICIENT_RESOURCES && !Outstanding && !Extension.Report && !Extension.ReportMDL && !Extension.PreparsedData;
    Good = Good && NT_SUCCESS(%s_StartDevice(&Device)) && Outstanding == 4 && Extension.Report && Extension.ReportMDL && Extension.UsageListBuffer && Extension.PreparsedData;
    %s_FreeResources(&Device);
    return Report(Good && !Outstanding);
}
''' % (fail, prefix, prefix, prefix)
    return build


def sound_topology(read):
    source = read('drivers/wdm/audio/hdaudbus/fdo.cpp')
    start = source.index('            fdoCtx->sofTplg = ExAllocatePool')
    return r'''
#define SKLHDAUDBUS_POOL_TAG 1
int main(void)
{
    struct { ULONG length; } sofTplg = {sizeof(sofTplg)};
    struct { PVOID sofTplg; size_t sofTplgSz; } Context = {0}, *fdoCtx = &Context;

    FailAt = 1;
''' + source[start:source.index('\n        }\n', start)] + r'''
    return Report(!Context.sofTplg && !Context.sofTplgSz);
}
'''


CASES = {
    'vfat_open_root': vfat('fcb.c', 'vfatOpenRootFCB', '    return Report(!vfatOpenRootFCB(&Volume) && !Volume.RootFcb);\n', 1),
    'vfat_open_path': vfat('fcb.c', 'vfatGetFCBForFile', r'''
    PVFATFCB Parent = NULL, File = NULL;
    UNICODE_STRING Name = RTL_CONSTANT_STRING(L"\\file");
    NTSTATUS Status = vfatGetFCBForFile(&Volume, &Parent, &File, &Name);
    return Report(Status == STATUS_INSUFFICIENT_RESOURCES && !Parent && !File);
''', 1),
    'vfat_open_root_path': vfat('fcb.c', 'vfatGetFCBForFile', r'''
    PVFATFCB Parent = NULL, File = NULL;
    UNICODE_STRING Name = RTL_CONSTANT_STRING(L"\\");
    NTSTATUS Status = vfatGetFCBForFile(&Volume, &Parent, &File, &Name);
    return Report(Status == STATUS_INSUFFICIENT_RESOURCES && !Parent && !File);
''', 1),
    'vfat_directory_entry': vfat('fcb.c', 'vfatMakeFCBFromDirEntry', r'''
    VFATFCB Directory = {0}, *File = NULL;
    VFAT_DIRENTRY_CONTEXT Context = {0};
    NTSTATUS Status = vfatMakeFCBFromDirEntry(&Volume, &Directory, &Context, &File);
    return Report(Status == STATUS_INSUFFICIENT_RESOURCES && !File && !Outstanding);
''', 2),
    'vfat_create_fatx_entry': vfat('dirwr.c', 'FATXAddEntry', r'''
    VFATFCB Directory = {.Flags = FCB_CACHE_INITIALIZED}, *File = NULL;
    UNICODE_STRING Name = RTL_CONSTANT_STRING(L"file");
    NTSTATUS Status = FATXAddEntry(&Volume, &Name, &File, &Directory, 0, 0, NULL);
    const DIR_ENTRY Unused = {0};
    int Good = Status == STATUS_INSUFFICIENT_RESOURCES && !File && !Dirty && !Pinned && !memcmp(&Page[0], &Unused, sizeof(Unused));
    Status = FATXAddEntry(&Volume, &Name, &File, &Directory, 0, 0, NULL);
    return Report(Good && Status == STATUS_SUCCESS && File && Dirty == 1 && !Pinned && Page[0].FatX.FilenameLength == 4);
''', 2),
    'vfat_create_fat_entry': fat_create(0, pool=3),
    'vfat_create_fat_entry_two_clusters': fat_create(14, pool=3),
    'vfat_create_fat_entry_second_pin': fat_create(14, pin=2),
    'vfat_create_fat_directory': fat_create(0, directory=1, pool=3),
    'vfat_create_fat_directory_pin': fat_create(0, directory=1, pin=1),
    'vfat_read_label': vfat('fsctl.c', 'ReadVolumeLabel', r'''
    WCHAR Text[12];
    UNICODE_STRING Label = {0, sizeof(Text), Text};
    return Report(ReadVolumeLabel(&Volume, 0, FALSE, &Label) == STATUS_INSUFFICIENT_RESOURCES && !Label.Length && !Released);
''', 1),
    'vfat_write_label': vfat('volume.c', 'FsdSetFsLabelInformation', r'''
    struct { ULONG Length; WCHAR Text[2]; } Label = {2, {'A'}};
    DEVICE_OBJECT Device = {.DeviceExtension = &Volume, .Vpb = calloc(1, 256)};
    NTSTATUS Status = FsdSetFsLabelInformation(&Device, (PFILE_FS_LABEL_INFORMATION)&Label);
    return Report(Status == STATUS_INSUFFICIENT_RESOURCES && !Device.Vpb->VolumeLabelLength);
''', 1),
    'pcix_value_buffer': pcix(0, 3, 'Status == STATUS_INSUFFICIENT_RESOURCES && !PciHackTable && !Outstanding'),
    'pcix_failed_table': pcix(1, 0, '!NT_SUCCESS(Status) && !PciHackTable && !Outstanding'),
    'kbdhid_report': hid('kbdhid', 'KbdHid', 2),
    'kbdhid_mdl': hid('kbdhid', 'KbdHid', 3),
    'kbdhid_usages': hid('kbdhid', 'KbdHid', 4),
    'mouhid_report': hid('mouhid', 'MouHid', 2),
    'mouhid_mdl': hid('mouhid', 'MouHid', 3),
    'mouhid_usages': hid('mouhid', 'MouHid', 4),
    'hdaudbus_topology': sound_topology,
}

parser = argparse.ArgumentParser()
parser.add_argument('--root', type=Path, required=True)
parser.add_argument('--cc', required=True)
parser.add_argument('--case', choices=CASES, required=True)
options = parser.parse_args()
with tempfile.TemporaryDirectory() as temp:
    path, binary = Path(temp) / 'test.c', Path(temp) / 'test'
    path.write_text(PREFIX + CASES[options.case](
        lambda name: (options.root / name).read_text(errors='replace').replace('\r\n', '\n')))
    failed = False
    for level in ('-O0', '-O2'):
        subprocess.run([options.cc, level, '-std=gnu11', '-w', '-fshort-wchar', '-Werror=implicit-function-declaration',
                        '-o', str(binary), str(path)], check=True)
        result = subprocess.run([str(binary)]).returncode
        if result < 0:
            print(f'FAIL crashed with signal {-result}')
        if result:
            print(f'FAIL at {level}')
            failed = True
    raise SystemExit(failed)
