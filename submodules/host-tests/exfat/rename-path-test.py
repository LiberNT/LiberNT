# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     A rename on an exFAT volume does not write behind the new paths it builds
# COPYRIGHT:   Copyright 2026 LiberNT
import argparse
from pathlib import Path
import re
import subprocess
import tempfile

HEADER = r'''
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define TRUE 1
#define FALSE 0
#define MAXUSHORT 0xffff
#define FF_MAX_LFN 255
#define FIELD_OFFSET(t, f) ((ULONG)offsetof(t, f))
#define CONTAINING_RECORD(p, t, f) ((t *)((char *)(p) - offsetof(t, f)))
#define UNREFERENCED_PARAMETER(x) ((void)(x))
#define NT_SUCCESS(s) ((NTSTATUS)(s) >= 0)
#define STATUS_SUCCESS 0
#define STATUS_INVALID_PARAMETER ((NTSTATUS)0xC000000D)
#define STATUS_ACCESS_DENIED ((NTSTATUS)0xC0000022)
#define STATUS_OBJECT_NAME_INVALID ((NTSTATUS)0xC0000033)
#define STATUS_OBJECT_NAME_COLLISION ((NTSTATUS)0xC0000035)
#define STATUS_DELETE_PENDING ((NTSTATUS)0xC0000056)
#define STATUS_INSUFFICIENT_RESOURCES ((NTSTATUS)0xC000009A)
#define STATUS_NAME_TOO_LONG ((NTSTATUS)0xC0000106)
#define FILE_ATTRIBUTE_READONLY 1
#define FILE_ACTION_RENAMED_OLD_NAME 4
#define FILE_ACTION_RENAMED_NEW_NAME 5
#define AM_RDO 1
#define AM_DIR 0x10
#define TAG_EXFAT_PATH 0
#define NonPagedPool 0
#define MmFlushForDelete 0
#define min(a, b) ((a) < (b) ? (a) : (b))
#define max(a, b) ((a) > (b) ? (a) : (b))
#define RtlCopyMemory memcpy
#define RtlZeroMemory(p, n) memset(p, 0, n)
#define VOID void
#define UNICODE_NULL 0
typedef int32_t NTSTATUS, LONG;
typedef uint32_t ULONG;
typedef uint64_t ULONGLONG;
typedef uint16_t USHORT, WCHAR, TCHAR, *PWCHAR;
typedef uint8_t BOOLEAN, UCHAR, *PUCHAR;
typedef void *HANDLE, *PVOID;
typedef struct { USHORT Length, MaximumLength; PWCHAR Buffer; } UNICODE_STRING, *PUNICODE_STRING;
typedef struct _LIST_ENTRY { struct _LIST_ENTRY *Flink, *Blink; } LIST_ENTRY, *PLIST_ENTRY;
typedef struct { BOOLEAN ReplaceIfExists; HANDLE RootDirectory; ULONG FileNameLength; WCHAR FileName[1]; } FILE_RENAME_INFORMATION, *PFILE_RENAME_INFORMATION;
typedef struct { void *FsContext; UNICODE_STRING FileName; } FILE_OBJECT, *PFILE_OBJECT;
typedef struct { struct { struct { PFILE_OBJECT FileObject; BOOLEAN ReplaceIfExists; } SetFile; } Parameters; } IO_STACK_LOCATION, *PIO_STACK_LOCATION;
typedef struct { void *DataSectionObject; } SECTION_OBJECT_POINTERS;
typedef struct { LIST_ENTRY FcbListHead; ULONG NamespaceGeneration; } EXFAT_VCB, *PEXFAT_VCB;
typedef struct { LIST_ENTRY ListEntry; PEXFAT_VCB Vcb; UNICODE_STRING PathName; TCHAR *FatPath; SECTION_OBJECT_POINTERS SectionObjectPointers; ULONGLONG IndexNumber; ULONG FileAttributes, OpenHandleCount; BOOLEAN IsDirectory, IsVolume, DeletePending, DeleteCompleted; } EXFAT_FCB, *PEXFAT_FCB;
typedef struct { UCHAR fattrib; } FILINFO;
typedef enum { FR_OK, FR_NO_FILE, FR_EXIST } FRESULT;
#define ExFatIsRootPath(Path) ((Path)->Length == sizeof(WCHAR) && (Path)->Buffer[0] == L'\\')
#define ExFatAcquireFatFs(v) ((void)(v))
#define ExFatReleaseFatFs(v) ((void)(v))
#define ExFatCloseFcbFile(f) ((void)(f))
#define ExFatDereferenceFcb(f) ((void)(f))
#define ExFatDirIndexRemove(v, n) ((void)(n))
#define ExFatDropDirIndexes(v) ((void)(v))
#define ExFatDirIndexInsert(v, p, l, i, f) ((void)(l))
#define ExFatReportChange(v, n, f, a) ((void)(f))
#define ExFatNameChangeFilter(d) 1
#define ExFatNtAttributesToFat(a) 0
#define ExFatMapResult(r) STATUS_ACCESS_DENIED
#define ExFatHashPath(p) 0
#define ExFatNormalizePath(p) 0
#define ExFatFindFcb(v, p, h) NULL
#define MmFlushImageSection(p, f) TRUE
#define f_unlink(p) FR_OK
#define f_rename(o, n) (Renames++, FR_OK)
/* A block is followed by room that must keep its value */
#define ROOM 0x30000
static int Cases, Failures, Renames, Blocks, Written;
static void *ExAllocatePoolWithTag(int Type, size_t Size, ULONG Tag)
{
    unsigned char *p = malloc(16 + Size + ROOM);
    *(size_t *)p = Size; memset(p + 16, 0x5a, Size); memset(p + 16 + Size, 0xa5, ROOM); Blocks++;
    return p + 16;
}
static void ExFreePoolWithTag(void *Block, ULONG Tag)
{
    unsigned char *p = (unsigned char *)Block - 16; size_t i, n = *(size_t *)p;
    for (i = 0; i < ROOM; i++) if (p[16 + n + i] != 0xa5) { Written = 1; break; }
    free(p); Blocks--;
}
static BOOLEAN RtlEqualUnicodeString(PUNICODE_STRING a, PUNICODE_STRING b, BOOLEAN i) { return a->Length == b->Length && !memcmp(a->Buffer, b->Buffer, a->Length); }
static BOOLEAN RtlPrefixUnicodeString(PUNICODE_STRING a, PUNICODE_STRING b, BOOLEAN i) { return a->Length <= b->Length && !memcmp(a->Buffer, b->Buffer, a->Length); }
static TCHAR *ExFatBuildFatPath(PEXFAT_VCB Vcb, PUNICODE_STRING Path) { return ExAllocatePoolWithTag(0, 2, 0); }
static NTSTATUS ExFatProbePath(PEXFAT_VCB v, PUNICODE_STRING p, ULONGLONG h, TCHAR *f, FILINFO *i, FRESULT *r) { *r = FR_NO_FILE; return STATUS_SUCCESS; }
'''

MAIN = r'''
static EXFAT_VCB Vcb;
static EXFAT_FCB File, Child, Target;
static void Path(PEXFAT_FCB Fcb, ULONG Characters, ULONG Leaf, WCHAR Fill)
{
    ULONG i;
    memset(Fcb, 0, sizeof(*Fcb)); Fcb->Vcb = &Vcb; Fcb->PathName.Length = (USHORT)(Characters * 2); Fcb->PathName.MaximumLength = Fcb->PathName.Length + 2;
    Fcb->PathName.Buffer = ExAllocatePoolWithTag(0, Characters * 2 + 2, 0); Fcb->FatPath = ExAllocatePoolWithTag(0, 2, 0);
    for (i = 0; i < Characters; i++) Fcb->PathName.Buffer[i] = i % 200 == 0 || i == Characters - Leaf - 1 ? '\\' : Fill;
    Fcb->PathName.Buffer[Characters] = 0;
}
static void Free(PEXFAT_FCB Fcb) { if (Fcb->PathName.Buffer) ExFreePoolWithTag(Fcb->PathName.Buffer, 0); if (Fcb->FatPath) ExFreePoolWithTag(Fcb->FatPath, 0); memset(Fcb, 0, sizeof(*Fcb)); }
/* Renames a file whose path has the given length; below it is a child, and it can move into another folder */
static void Case(const char *What, ULONG Old, ULONG Leaf, ULONG Suffix, ULONG Folder, ULONG Name, ULONG Room, NTSTATUS Expected, ULONG NewLength, int Lost)
{
    PFILE_RENAME_INFORMATION Information = malloc(0x40000);
    IO_STACK_LOCATION Stack; FILE_OBJECT Object; WCHAR Long[300]; ULONG i, k; NTSTATUS Status; int Bad;
    memset(&Stack, 0, sizeof(Stack)); memset(&Vcb, 0, sizeof(Vcb)); Renames = Written = 0;
    Vcb.FcbListHead.Flink = Vcb.FcbListHead.Blink = &Vcb.FcbListHead;
    Path(&File, Old, Leaf, 'a');
    if (Suffix)
    {
        Path(&Child, Old + Suffix, Suffix - 1, 'a'); memcpy(Child.PathName.Buffer, File.PathName.Buffer, Old * 2); File.IsDirectory = TRUE;
        Vcb.FcbListHead.Flink = Vcb.FcbListHead.Blink = &Child.ListEntry; Child.ListEntry.Flink = Child.ListEntry.Blink = &Vcb.FcbListHead;
    }
    memset(Information, 0, 64); Information->FileNameLength = Name;
    for (i = 0; i < 0x10100; i++) Information->FileName[i] = 'n';
    if (Folder)
    {
        Path(&Target, Folder, 5, 't'); Target.IsDirectory = TRUE;
        for (k = 0; k < 300; k++) Long[k] = 'n';
        Object.FsContext = &Target; Object.FileName.Buffer = Long; Object.FileName.Length = Object.FileName.MaximumLength = (USHORT)Name; Stack.Parameters.SetFile.FileObject = &Object;
    }
    Status = ExFatSetRenameInformation(&File, &Stack, Information, FIELD_OFFSET(FILE_RENAME_INFORMATION, FileName) + Room);
    Bad = Status != Expected || Renames != (Expected == 0) || (NT_SUCCESS(Expected) && File.PathName.Length != NewLength * 2) || (Suffix && Child.DeleteCompleted != Lost) || (Suffix && NT_SUCCESS(Expected) && !Lost && Child.PathName.Length != (NewLength + Suffix) * 2);
    Free(&File); if (Suffix) Free(&Child); if (Folder) Free(&Target);
    Cases++;
    if (Bad || Written || Blocks) { Failures++; printf("FAIL %s: status %08x, %d renames%s%s\n", What, (unsigned)Status, Renames, Written ? ", written behind a block" : "", Blocks ? ", blocks lost" : ""); Blocks = 0; }
    free(Information);
}
int main(void)
{
    Case("a short name", 20, 4, 0, 0, 16, 16, STATUS_SUCCESS, 24, 0);
    Case("a file in the root", 5, 4, 0, 0, 16, 16, STATUS_SUCCESS, 9, 0);
    Case("255 characters", 20, 4, 0, 0, 510, 510, STATUS_SUCCESS, 271, 0);
    Case("256 characters", 20, 4, 0, 0, 512, 512, STATUS_OBJECT_NAME_INVALID, 0, 0);
    Case("a length that is short in 16 bits", 20, 4, 0, 0, 0x10008, 0x10008, STATUS_OBJECT_NAME_INVALID, 0, 0);
    Case("a name behind the buffer", 20, 4, 0, 0, 18, 16, STATUS_INVALID_PARAMETER, 0, 0);
    Case("the longest name", 20, 4, 0, 0, 0xfffe, 0xfffe, STATUS_OBJECT_NAME_INVALID, 0, 0);
    Case("a long path that still fits", 32600, 100, 0, 0, 510, 510, STATUS_SUCCESS, 32755, 0);
    Case("a path that gets too long", 32700, 100, 0, 0, 510, 510, STATUS_NAME_TOO_LONG, 0, 0);
    Case("into another folder", 20, 4, 0, 30, 16, 16, STATUS_SUCCESS, 39, 0);
    Case("into a folder with a long path", 20, 4, 0, 32700, 510, 510, STATUS_NAME_TOO_LONG, 0, 0);
    Case("a folder with a child", 20, 4, 10, 0, 16, 16, STATUS_SUCCESS, 24, 0);
    Case("a folder whose child gets a path that is too long", 20, 4, 1000, 32000, 16, 16, STATUS_SUCCESS, 32009, 1);
    printf("%d cases, %d failures\n", Cases, Failures);
    return Failures != 0;
}
'''

parser = argparse.ArgumentParser()
parser.add_argument('--root', type=Path, required=True)
parser.add_argument('--cc', required=True)
options = parser.parse_args()


def function(text, name):
    return re.search(r'(?ms)^(?:static\s+)?\w+\s+' + name + r'\(\n.*?^\}\n', text).group(0)


folder = options.root / 'drivers/filesystems/exfat'
misc = (folder / 'misc.c').read_text(errors='replace').replace('\r\n', '\n')
info = (folder / 'info.c').read_text(errors='replace').replace('\r\n', '\n')
code = '\n'.join([function(misc, 'ExFatSplitPath'), function(misc, 'ExFatSetFcbPath'),
                  function(info, 'ExFatRenameDescendants'), function(info, 'ExFatSetRenameInformation')])
with tempfile.TemporaryDirectory() as temp:
    path, binary = Path(temp) / 'test.c', Path(temp) / 'test'
    path.write_text(HEADER + code + MAIN)
    subprocess.run([options.cc, '-std=gnu11', '-w', '-fshort-wchar', '-Werror=implicit-function-declaration', '-o', str(binary), str(path)], check=True)
    raise SystemExit(subprocess.run([str(binary)]).returncode)
