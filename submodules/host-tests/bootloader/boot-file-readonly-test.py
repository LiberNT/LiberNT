#!/usr/bin/env python3
# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     The UEFI loader writes no boot file to a CD or read-only boot volume, and still writes to a disk
# COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
import argparse
import pathlib
import re
import subprocess
import sys
import tempfile

parser = argparse.ArgumentParser()
parser.add_argument('--root', required=True)
parser.add_argument('--cc', required=True)
args = parser.parse_args()
source = (pathlib.Path(args.root) / 'bootloader/uefi/uefi.c').read_text()


def function(name, static=False):
    prefix = r'static\n' if static else ''
    match = re.search(r'^' + prefix + r'BOOLEAN\n' + name + r'\(.*?^\}\n', source, re.M | re.S)
    if not match:
        return None
    return match.group(0)


bodies = []
helper = function('FwBootVolumeIsWritable', static=True)
if helper:
    bodies.append(helper)
for name in ('FwWriteBootFile', 'FwRewriteBootFile'):
    body = function(name)
    if not body:
        raise RuntimeError(name + ' not found in bootloader/uefi/uefi.c')
    bodies.append(body)

fixture = r'''
#include <stdint.h>
#include <stdio.h>
#include <string.h>
typedef unsigned char BOOLEAN, UINT8, UCHAR, *PUCHAR;
typedef unsigned short CHAR16, UINT16;
typedef unsigned int ULONG, UINT32;
typedef uint64_t UINT64;
typedef size_t UINTN;
typedef intptr_t INTN;
typedef UINTN EFI_STATUS;
typedef void *EFI_HANDLE;
typedef const CHAR16 *PCWSTR;
typedef struct { UINT32 Data1; UINT16 Data2, Data3; UINT8 Data4[8]; } EFI_GUID;
#define VOID void
#define TRUE 1
#define FALSE 0
#define _In_
#define _In_reads_bytes_(x)
#define EFI_SUCCESS 0
#define EFI_ERROR_BIT ((UINTN)1 << (sizeof(UINTN) * 8 - 1))
#define EFI_NOT_FOUND (EFI_ERROR_BIT | 14)
#define EFI_WRITE_PROTECTED (EFI_ERROR_BIT | 8)
#define EFI_ERROR(Status) ((INTN)(Status) < 0)
#define EFI_FILE_MODE_READ 0x1ULL
#define EFI_FILE_MODE_WRITE 0x2ULL
#define EFI_FILE_MODE_CREATE 0x8000000000000000ULL
#define MEDIA_DEVICE_PATH 0x04
#define MEDIA_HARDDRIVE_DP 0x01
#define MEDIA_CDROM_DP 0x02
#define END_DEVICE_PATH_TYPE 0x7F

typedef struct { UINT8 Type, SubType, Length[2]; } EFI_DEVICE_PATH_PROTOCOL;
#define DevicePathType(Node) ((Node)->Type)
#define DevicePathSubType(Node) ((Node)->SubType)
#define IsDevicePathEnd(Node) ((Node)->Type == END_DEVICE_PATH_TYPE)
#define NextDevicePathNode(Node) ((EFI_DEVICE_PATH_PROTOCOL *)((PUCHAR)(Node) + ((Node)->Length[0] | ((Node)->Length[1] << 8))))

typedef struct { UINT32 MediaId; BOOLEAN RemovableMedia, MediaPresent, LogicalPartition, ReadOnly; } EFI_BLOCK_IO_MEDIA;
typedef struct { UINT64 Revision; EFI_BLOCK_IO_MEDIA *Media; } EFI_BLOCK_IO_PROTOCOL;

typedef struct _EFI_FILE_PROTOCOL EFI_FILE_PROTOCOL;
struct _EFI_FILE_PROTOCOL
{
    EFI_STATUS (*Open)(EFI_FILE_PROTOCOL *, EFI_FILE_PROTOCOL **, CHAR16 *, UINT64, UINT64);
    EFI_STATUS (*Close)(EFI_FILE_PROTOCOL *);
    EFI_STATUS (*Delete)(EFI_FILE_PROTOCOL *);
    EFI_STATUS (*Write)(EFI_FILE_PROTOCOL *, UINTN *, VOID *);
    EFI_STATUS (*Flush)(EFI_FILE_PROTOCOL *);
    EFI_STATUS (*SetPosition)(EFI_FILE_PROTOCOL *, UINT64);
};
typedef struct _EFI_SIMPLE_FILE_SYSTEM_PROTOCOL
{
    EFI_STATUS (*OpenVolume)(struct _EFI_SIMPLE_FILE_SYSTEM_PROTOCOL *, EFI_FILE_PROTOCOL **);
} EFI_SIMPLE_FILE_SYSTEM_PROTOCOL;
typedef struct { EFI_STATUS (*HandleProtocol)(EFI_HANDLE, EFI_GUID *, VOID **); } EFI_BOOT_SERVICES;
typedef struct { EFI_BOOT_SERVICES *BootServices; } EFI_SYSTEM_TABLE;

static EFI_GUID FwFileSystemGuid = { 1 }, FwBlockIoGuid = { 2 }, FwDevicePathGuid = { 3 };
static unsigned WriteOpens, Writes, Deletes;
static BOOLEAN ExistingFile;
static EFI_BLOCK_IO_MEDIA Media;
static EFI_BLOCK_IO_PROTOCOL BlockIo = { 0, &Media };
static UINT8 Path[64];

static EFI_STATUS FileClose(EFI_FILE_PROTOCOL *File) { (void)File; return EFI_SUCCESS; }
static EFI_STATUS FileDelete(EFI_FILE_PROTOCOL *File) { (void)File; Deletes++; ExistingFile = FALSE; return EFI_SUCCESS; }
static EFI_STATUS FileWrite(EFI_FILE_PROTOCOL *File, UINTN *Size, VOID *Data) { (void)File; (void)Size; (void)Data; Writes++; return EFI_SUCCESS; }
static EFI_STATUS FileFlush(EFI_FILE_PROTOCOL *File) { (void)File; return EFI_SUCCESS; }
static EFI_STATUS FileSetPosition(EFI_FILE_PROTOCOL *File, UINT64 Position) { (void)File; (void)Position; return EFI_SUCCESS; }
static EFI_STATUS FileOpen(EFI_FILE_PROTOCOL *, EFI_FILE_PROTOCOL **, CHAR16 *, UINT64, UINT64);
static EFI_FILE_PROTOCOL FileObject = { FileOpen, FileClose, FileDelete, FileWrite, FileFlush, FileSetPosition };

static EFI_STATUS FileOpen(EFI_FILE_PROTOCOL *Root, EFI_FILE_PROTOCOL **File, CHAR16 *Name, UINT64 Mode, UINT64 Attributes)
{
    (void)Root; (void)Name; (void)Attributes;
    if (Mode & EFI_FILE_MODE_WRITE)
        WriteOpens++;
    if (!(Mode & EFI_FILE_MODE_CREATE) && !ExistingFile)
        return EFI_NOT_FOUND;
    *File = &FileObject;
    return EFI_SUCCESS;
}

static EFI_STATUS OpenVolume(EFI_SIMPLE_FILE_SYSTEM_PROTOCOL *FileSystem, EFI_FILE_PROTOCOL **Root)
{
    (void)FileSystem;
    *Root = &FileObject;
    return EFI_SUCCESS;
}
static EFI_SIMPLE_FILE_SYSTEM_PROTOCOL FileSystemObject = { OpenVolume };

static EFI_STATUS HandleProtocol(EFI_HANDLE Handle, EFI_GUID *Guid, VOID **Interface)
{
    (void)Handle;
    if (Guid == &FwFileSystemGuid) { *Interface = &FileSystemObject; return EFI_SUCCESS; }
    if (Guid == &FwBlockIoGuid) { *Interface = &BlockIo; return EFI_SUCCESS; }
    if (Guid == &FwDevicePathGuid) { *Interface = Path; return EFI_SUCCESS; }
    return EFI_NOT_FOUND;
}
static EFI_BOOT_SERVICES Services = { HandleProtocol };
static EFI_SYSTEM_TABLE SystemTable = { &Services };
static EFI_SYSTEM_TABLE *GlobalSystemTable = &SystemTable;
static EFI_HANDLE FwGetBootDeviceHandle(VOID) { return (EFI_HANDLE)1; }

static void SetPath(UINT8 MediaSubType)
{
    UINT8 *Node = Path;
    memset(Path, 0, sizeof(Path));
    Node[0] = 0x01; Node[1] = 0x01; Node[2] = 6;
    Node += 6;
    Node[0] = MEDIA_DEVICE_PATH; Node[1] = MediaSubType; Node[2] = 24;
    Node += 24;
    Node[0] = END_DEVICE_PATH_TYPE; Node[1] = 0xFF; Node[2] = 4;
}

BODIES

static int Failures;
static void Check(int Condition, const char *What)
{
    if (!Condition)
    {
        printf("FAIL: %s (write opens %u, writes %u, deletes %u)\n", What, WriteOpens, Writes, Deletes);
        Failures++;
    }
}

static void Reset(UINT8 MediaSubType, BOOLEAN ReadOnly, BOOLEAN Existing)
{
    SetPath(MediaSubType);
    Media.ReadOnly = ReadOnly;
    Media.MediaPresent = TRUE;
    ExistingFile = Existing;
    WriteOpens = Writes = Deletes = 0;
}

int main(void)
{
    static const CHAR16 Name[] = { 'b', 's', 0 };
    static const char Data[] = "BootStarts=1";

    Reset(MEDIA_CDROM_DP, FALSE, FALSE);
    Check(!FwWriteBootFile(Name, Data, sizeof(Data) - 1), "a CD boot volume reported the boot file written");
    Check(WriteOpens == 0 && Writes == 0 && Deletes == 0, "a CD boot volume was opened for writing");

    Reset(MEDIA_CDROM_DP, FALSE, TRUE);
    Check(!FwRewriteBootFile(Name, Data, sizeof(Data) - 1), "a CD boot volume reported the boot file rewritten");
    Check(WriteOpens == 0 && Writes == 0, "a CD boot volume was opened for rewriting");

    Reset(MEDIA_HARDDRIVE_DP, TRUE, FALSE);
    Check(!FwWriteBootFile(Name, Data, sizeof(Data) - 1), "a read-only boot volume reported the boot file written");
    Check(WriteOpens == 0 && Writes == 0 && Deletes == 0, "a read-only boot volume was opened for writing");

    Reset(MEDIA_HARDDRIVE_DP, FALSE, FALSE);
    Check(FwWriteBootFile(Name, Data, sizeof(Data) - 1), "a writable disk volume did not take the boot file");
    Check(Writes == 1, "the boot file was not written to a writable disk volume");

    Reset(MEDIA_HARDDRIVE_DP, FALSE, TRUE);
    Check(FwRewriteBootFile(Name, Data, sizeof(Data) - 1), "a writable disk volume did not take the rewrite");
    Check(Writes == 1, "the boot file was not rewritten on a writable disk volume");

    printf("boot file on read-only volumes: %d failure(s)\n", Failures);
    return Failures != 0;
}
'''.replace('BODIES', '\n'.join(bodies))

with tempfile.TemporaryDirectory() as work:
    work = pathlib.Path(work)
    (work / 't.c').write_text(fixture)
    built = subprocess.run([args.cc, '-std=c11', '-fshort-wchar', '-Wno-incompatible-pointer-types', '-o', str(work / 't'),
                            str(work / 't.c')], capture_output=True, text=True)
    if built.returncode:
        sys.stdout.write(built.stdout + built.stderr)
        sys.exit(1)
    result = subprocess.run([str(work / 't')], capture_output=True, text=True)
    sys.stdout.write(result.stdout)
    sys.exit(result.returncode)
