# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     QueryVolumeName frees the file name information on every failure
# COPYRIGHT:   Copyright 2026 LiberNT

import argparse
from pathlib import Path
import subprocess
import tempfile


parser = argparse.ArgumentParser()
parser.add_argument("--root", type=Path, required=True)
parser.add_argument("--cc", required=True)
args = parser.parse_args()
database = (args.root / "drivers/storage/mountmgr/database.c").read_text()
start = database.index("\nNTSTATUS\nQueryVolumeName(IN HANDLE RootDirectory,") + 1
routine = database[start:database.index("\n}\n", start) + 3]

fixture = r"""
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define IN
#define OUT
#define OPTIONAL
typedef void VOID, *PVOID, *HANDLE;
typedef unsigned char UCHAR;
typedef uint16_t USHORT, WCHAR, *PWSTR;
typedef uint32_t ULONG;
typedef int32_t NTSTATUS;
typedef uintptr_t ULONG_PTR;
typedef int64_t LONGLONG;
typedef union { LONGLONG QuadPart; } LARGE_INTEGER;
typedef struct { USHORT Length, MaximumLength; PWSTR Buffer; } UNICODE_STRING, *PUNICODE_STRING;
typedef struct { PUNICODE_STRING ObjectName; ULONG Attributes; HANDLE RootDirectory; } OBJECT_ATTRIBUTES;
typedef struct { NTSTATUS Status; ULONG_PTR Information; } IO_STATUS_BLOCK;
typedef struct { LARGE_INTEGER FileReference; ULONG Tag; } FILE_REPARSE_POINT_INFORMATION, *PFILE_REPARSE_POINT_INFORMATION;
typedef struct { ULONG FileNameLength; WCHAR FileName[1]; } FILE_NAME_INFORMATION, *PFILE_NAME_INFORMATION;
typedef struct { ULONG ReparseTag; USHORT ReparseDataLength, Reserved;
                 struct { USHORT SubstituteNameOffset, SubstituteNameLength, PrintNameOffset, PrintNameLength; WCHAR PathBuffer[1]; } MountPointReparseBuffer;
               } REPARSE_DATA_BUFFER, *PREPARSE_DATA_BUFFER;
#define NT_SUCCESS(s) ((NTSTATUS)(s) >= 0)
#define STATUS_SUCCESS ((NTSTATUS)0)
#define STATUS_BUFFER_OVERFLOW ((NTSTATUS)0x80000005)
#define STATUS_INVALID_PARAMETER ((NTSTATUS)0xC000000D)
#define STATUS_ACCESS_DENIED ((NTSTATUS)0xC0000022)
#define STATUS_BUFFER_TOO_SMALL ((NTSTATUS)0xC0000023)
#define STATUS_INSUFFICIENT_RESOURCES ((NTSTATUS)0xC000009A)
#define STATUS_INVALID_DEVICE_REQUEST ((NTSTATUS)0xC0000010)
#define STATUS_NAME_TOO_LONG ((NTSTATUS)0xC0000106)
#define UNICODE_STRING_MAX_BYTES ((USHORT)65534)
#define UNICODE_NULL ((WCHAR)0)
#define OBJ_KERNEL_HANDLE 0x200
#define OBJ_CASE_INSENSITIVE 0x40
#define SYNCHRONIZE 0x100000
#define FILE_READ_ATTRIBUTES 0x80
#define FILE_SHARE_READ 1
#define FILE_SHARE_WRITE 2
#define FILE_SHARE_DELETE 4
#define FILE_SYNCHRONOUS_IO_NONALERT 0x20
#define FILE_OPEN_REPARSE_POINT 0x200000
#define FILE_OPEN_BY_FILE_ID 0x2000
#define FSCTL_GET_REPARSE_POINT 0x900A8
#define MAXIMUM_REPARSE_DATA_BUFFER_SIZE (16 * 1024)
#define FileNameInformation 9
#define RtlCopyMemory memcpy
#define MOUNTMGR_IS_VOLUME_NAME(s) 1
#define InitializeObjectAttributes(p, n, a, r, s) ((p)->ObjectName = (n), (p)->Attributes = (a), (p)->RootDirectory = (r))

static int Checks, Failures;
static const char *Case;
#define CHECK(x) do { Checks++; if (!(x)) { \
    Failures++; fprintf(stderr, "%s: line %d: %s\n", Case, __LINE__, #x); \
} } while (0)

static int Outstanding, AllocationsLeft = -1, OpenHandles;
static PVOID AllocatePool(size_t Size)
{
    if (AllocationsLeft == 0)
        return NULL;
    if (AllocationsLeft > 0)
        AllocationsLeft--;
    Outstanding++;
    return calloc(1, Size);
}
static VOID FreePool(PVOID P) { Outstanding--; free(P); }

static NTSTATUS ZwOpenFile(HANDLE *Handle, ULONG Access, OBJECT_ATTRIBUTES *Attributes, IO_STATUS_BLOCK *Iosb, ULONG Share, ULONG Options)
{
    (void)Access; (void)Attributes; (void)Iosb; (void)Share; (void)Options;
    *Handle = (HANDLE)1;
    OpenHandles++;
    return STATUS_SUCCESS;
}
static NTSTATUS ZwClose(HANDLE Handle) { (void)Handle; OpenHandles--; return STATUS_SUCCESS; }

static const WCHAR Target[] = { '\\', '?', '?', '\\', 'V', '\\' };
static NTSTATUS ZwFsControlFile(HANDLE Handle, HANDLE Event, PVOID Apc, PVOID ApcContext, IO_STATUS_BLOCK *Iosb, ULONG Code,
                                PVOID In, ULONG InLength, PVOID Out, ULONG OutLength)
{
    PREPARSE_DATA_BUFFER Reparse = Out;
    (void)Handle; (void)Event; (void)Apc; (void)ApcContext; (void)Iosb; (void)Code; (void)In; (void)InLength; (void)OutLength;
    Reparse->MountPointReparseBuffer.SubstituteNameOffset = 0;
    Reparse->MountPointReparseBuffer.SubstituteNameLength = sizeof(Target);
    memcpy(Reparse->MountPointReparseBuffer.PathBuffer, Target, sizeof(Target));
    return STATUS_SUCCESS;
}

static NTSTATUS QueryResults[2];
static int Queries;
static NTSTATUS ZwQueryInformationFile(HANDLE Handle, IO_STATUS_BLOCK *Iosb, PVOID Buffer, ULONG Length, int Class)
{
    PFILE_NAME_INFORMATION Name = Buffer;
    NTSTATUS Status = QueryResults[Queries++];
    (void)Handle; (void)Iosb; (void)Length; (void)Class;
    Name->FileNameLength = 4 * sizeof(WCHAR);
    if (Status == STATUS_SUCCESS)
        memcpy(Name->FileName, Target, Name->FileNameLength);
    return Status;
}
""" + routine + r"""
static NTSTATUS Run(NTSTATUS First, NTSTATUS Second, int Allocations, UNICODE_STRING *VolumeName)
{
    static WCHAR SymbolicBuffer[64];
    UNICODE_STRING SymbolicName = { 0, sizeof(SymbolicBuffer), SymbolicBuffer };
    FILE_REPARSE_POINT_INFORMATION Information = { { 0 }, 0 };

    Outstanding = 0;
    OpenHandles = 0;
    Queries = 0;
    QueryResults[0] = First;
    QueryResults[1] = Second;
    AllocationsLeft = Allocations;
    VolumeName->Buffer = NULL;
    return QueryVolumeName(NULL, &Information, NULL, &SymbolicName, VolumeName);
}

int main(void)
{
    UNICODE_STRING VolumeName;

    Case = "file name query fails";
    CHECK(Run(STATUS_ACCESS_DENIED, STATUS_SUCCESS, -1, &VolumeName) == STATUS_ACCESS_DENIED);
    CHECK(Outstanding == 0 && OpenHandles == 0);

    Case = "file name query fails after the buffer was enlarged";
    CHECK(Run(STATUS_BUFFER_OVERFLOW, STATUS_INVALID_DEVICE_REQUEST, -1, &VolumeName) == STATUS_INVALID_DEVICE_REQUEST);
    CHECK(Outstanding == 0 && OpenHandles == 0);

    Case = "volume name cannot be allocated";
    CHECK(Run(STATUS_BUFFER_OVERFLOW, STATUS_SUCCESS, 3, &VolumeName) == STATUS_INSUFFICIENT_RESOURCES);
    CHECK(Outstanding == 0 && OpenHandles == 0);

    Case = "volume name returned";
    CHECK(Run(STATUS_BUFFER_OVERFLOW, STATUS_SUCCESS, -1, &VolumeName) == STATUS_SUCCESS);
    CHECK(Outstanding == 1 && OpenHandles == 0 && VolumeName.Length == 4 * sizeof(WCHAR));

    printf("mountmgr query volume name: %d checks, %d failures\n", Checks, Failures);
    return Failures ? 1 : 0;
}
"""

with tempfile.TemporaryDirectory() as directory:
    source = Path(directory) / "test.c"
    program = Path(directory) / "test"
    source.write_text(fixture)
    subprocess.run([args.cc, "-std=c11", "-Wall", "-Wno-unused-function", "-o", str(program), str(source)], check=True)
    raise SystemExit(subprocess.run([str(program)]).returncode)
