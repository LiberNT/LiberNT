# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
# PURPOSE:     Check VFAT truncation error propagation before FAT mutation
# COPYRIGHT:   Copyright 2026 LiberNT

import argparse
import subprocess
import tempfile
from pathlib import Path


def extract_function(source: str, name: str) -> str:
    start = source.index(f"NTSTATUS\n{name}")
    brace = source.index("{", start)
    depth = 0
    for index in range(brace, len(source)):
        if source[index] == "{":
            depth += 1
        elif source[index] == "}":
            depth -= 1
            if depth == 0:
                return source[start:index + 1]
    raise SystemExit(f"{name}: function end not found")


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--root", type=Path, required=True)
    parser.add_argument("--cc", default="cc")
    args = parser.parse_args()

    source = (args.root / "drivers/filesystems/vfatfs/finfo.c").read_text()
    function = extract_function(source, "VfatSetAllocationSizeInformation")

    harness = r'''
#include <stdint.h>
#include <stdio.h>
#include <string.h>

typedef int32_t NTSTATUS;
typedef uint32_t ULONG;
typedef ULONG *PULONG;
typedef unsigned char BOOLEAN;
typedef int64_t LONGLONG;
typedef uint16_t USHORT;

#define TRUE 1
#define FALSE 0
#define NT_SUCCESS(s) ((NTSTATUS)(s) >= 0)
#define STATUS_SUCCESS ((NTSTATUS)0)
#define STATUS_FILE_CORRUPT_ERROR ((NTSTATUS)0xC0000102)
#define STATUS_DISK_FULL ((NTSTATUS)0xC000007F)
#define STATUS_INVALID_PARAMETER ((NTSTATUS)0xC000000D)
#define STATUS_USER_MAPPED_FILE ((NTSTATUS)0xC00000E9)
#define FAT32 3
#define FCB_IS_DIRTY 1u
#define FILE_NOTIFY_CHANGE_SIZE 0x20
#define FILE_ACTION_MODIFIED 3
#define ROUND_DOWN(size, align) ((ULONG)(size) & ~((ULONG)(align) - 1))
#define ROUND_UP_64(size, align) ((LONGLONG)(((ULONG)(size) + (align) - 1) & ~((ULONG)(align) - 1)))
#define DPRINT(...) do { } while (0)
#define DPRINT1(...) do { } while (0)
#define ASSERT(x) do { } while (0)

typedef union _LARGE_INTEGER {
    struct { ULONG LowPart; int32_t HighPart; } u;
    LONGLONG QuadPart;
} LARGE_INTEGER, *PLARGE_INTEGER;

typedef struct _FILE_OBJECT {
    int Dummy;
    void *SectionObjectPointer;
} FILE_OBJECT, *PFILE_OBJECT;

typedef struct _VFATFCB {
    struct {
        struct { USHORT FirstCluster; USHORT FirstClusterHigh; ULONG FileSize; } Fat;
        struct { ULONG FirstCluster; ULONG FileSize; } FatX;
    } entry;
    struct { LARGE_INTEGER AllocationSize; LARGE_INTEGER FileSize; LARGE_INTEGER ValidDataLength; } RFCB;
    ULONG LastCluster;
    ULONG LastOffset;
    ULONG Flags;
    ULONG PathNameU;
} VFATFCB, *PVFATFCB;

typedef struct _DEVICE_EXTENSION {
    struct { ULONG BytesPerCluster; ULONG FatType; } FatInfo;
} DEVICE_EXTENSION, *PDEVICE_EXTENSION;

static int ForceOffsetFailure;
static int WriteCalls;
static ULONG WrittenClusters[16];
static ULONG WrittenValues[16];
static ULONG FirstClusterForTest = 2;

static BOOLEAN vfatVolumeIsFatX(PDEVICE_EXTENSION DeviceExt)
{
    (void)DeviceExt;
    return FALSE;
}

static ULONG vfatDirEntryGetFirstCluster(PDEVICE_EXTENSION DeviceExt, void *Entry)
{
    (void)DeviceExt;
    (void)Entry;
    return FirstClusterForTest;
}

static void UpdateFileSize(PFILE_OBJECT FileObject, PVFATFCB Fcb, ULONG Size, ULONG ClusterSize, BOOLEAN IsFatX)
{
    (void)FileObject;
    (void)IsFatX;
    Fcb->RFCB.AllocationSize.QuadPart = Size ? ROUND_UP_64(Size, ClusterSize) : 0;
    Fcb->RFCB.FileSize.QuadPart = Size;
    Fcb->RFCB.ValidDataLength.QuadPart = Size;
}

static BOOLEAN MmCanFileBeTruncated(void *SectionObjectPointer, PLARGE_INTEGER AllocationSize)
{
    (void)SectionObjectPointer;
    (void)AllocationSize;
    return TRUE;
}

static NTSTATUS OffsetToCluster(PDEVICE_EXTENSION DeviceExt, ULONG FirstCluster, ULONG FileOffset, PULONG Cluster, BOOLEAN Extend)
{
    (void)FirstCluster;
    (void)Extend;
    if (ForceOffsetFailure)
        return STATUS_FILE_CORRUPT_ERROR;
    *Cluster = 2 + FileOffset / DeviceExt->FatInfo.BytesPerCluster;
    return STATUS_SUCCESS;
}

static NTSTATUS NextCluster(PDEVICE_EXTENSION DeviceExt, ULONG FirstCluster, PULONG CurrentCluster, BOOLEAN Extend)
{
    (void)DeviceExt;
    (void)FirstCluster;
    (void)Extend;
    if (*CurrentCluster == 0 || *CurrentCluster >= 0xfffffff0)
        return STATUS_FILE_CORRUPT_ERROR;
    if (*CurrentCluster >= 5)
        *CurrentCluster = 0xffffffff;
    else
        ++*CurrentCluster;
    return STATUS_SUCCESS;
}

static NTSTATUS WriteCluster(PDEVICE_EXTENSION DeviceExt, ULONG ClusterToWrite, ULONG NewValue)
{
    (void)DeviceExt;
    if (WriteCalls < 16) {
        WrittenClusters[WriteCalls] = ClusterToWrite;
        WrittenValues[WriteCalls] = NewValue;
    }
    WriteCalls++;
    return STATUS_SUCCESS;
}

static void FAT32UpdateFreeClustersCount(PDEVICE_EXTENSION DeviceExt)
{
    (void)DeviceExt;
}

static void VfatUpdateEntry(PDEVICE_EXTENSION DeviceExt, PVFATFCB Fcb)
{
    (void)DeviceExt;
    (void)Fcb;
}

static void vfatReportChange(PDEVICE_EXTENSION DeviceExt, PVFATFCB Fcb, ULONG Filter, ULONG Action)
{
    (void)DeviceExt;
    (void)Fcb;
    (void)Filter;
    (void)Action;
}
'''

    test_main = r'''
static void ResetChain(FILE_OBJECT *FileObject, VFATFCB *Fcb, DEVICE_EXTENSION *DeviceExt, LARGE_INTEGER *AllocationSize)
{
    memset(FileObject, 0, sizeof(*FileObject));
    memset(Fcb, 0, sizeof(*Fcb));
    memset(DeviceExt, 0, sizeof(*DeviceExt));
    DeviceExt->FatInfo.BytesPerCluster = 4096;
    DeviceExt->FatInfo.FatType = 0;
    Fcb->entry.Fat.FirstCluster = 2;
    Fcb->entry.Fat.FileSize = 16384;
    Fcb->RFCB.AllocationSize.QuadPart = 16384;
    AllocationSize->QuadPart = 8192;
    ForceOffsetFailure = 0;
    WriteCalls = 0;
    memset(WrittenClusters, 0, sizeof(WrittenClusters));
    memset(WrittenValues, 0, sizeof(WrittenValues));
}

int main(void)
{
    FILE_OBJECT FileObject;
    VFATFCB Fcb;
    DEVICE_EXTENSION DeviceExt;
    LARGE_INTEGER AllocationSize;
    NTSTATUS Status;
    int errors = 0;
    int i;

    ResetChain(&FileObject, &Fcb, &DeviceExt, &AllocationSize);
    Status = VfatSetAllocationSizeInformation(&FileObject, &Fcb, &DeviceExt, &AllocationSize);
    printf("positive status=0x%lx write_calls=%d", (unsigned long)Status, WriteCalls);
    for (i = 0; i < WriteCalls && i < 16; i++)
        printf(" write%d=(0x%lx,0x%lx)", i, (unsigned long)WrittenClusters[i], (unsigned long)WrittenValues[i]);
    printf("\n");
    if (Status != STATUS_SUCCESS || WriteCalls != 3 ||
        WrittenClusters[0] != 3 || WrittenValues[0] != 0xffffffff ||
        WrittenClusters[1] != 4 || WrittenValues[1] != 0 ||
        WrittenClusters[2] != 5 || WrittenValues[2] != 0) {
        printf("FAIL: the positive truncation control did not mark the new end and free the tail\n");
        errors++;
    }

    ResetChain(&FileObject, &Fcb, &DeviceExt, &AllocationSize);
    ForceOffsetFailure = 1;
    Status = VfatSetAllocationSizeInformation(&FileObject, &Fcb, &DeviceExt, &AllocationSize);
    printf("negative status=0x%lx write_calls=%d", (unsigned long)Status, WriteCalls);
    for (i = 0; i < WriteCalls && i < 16; i++)
        printf(" write%d=(0x%lx,0x%lx)", i, (unsigned long)WrittenClusters[i], (unsigned long)WrittenValues[i]);
    printf("\n");
    if (Status != STATUS_FILE_CORRUPT_ERROR) {
        printf("FAIL: the cluster lookup failure did not propagate\n");
        errors++;
    }
    if (WriteCalls != 0) {
        printf("FAIL: truncation wrote the FAT after the cluster lookup failure\n");
        errors++;
    }
    if (Fcb.entry.Fat.FileSize != 16384 || Fcb.RFCB.AllocationSize.QuadPart != 16384) {
        printf("FAIL: the failed truncation changed the file or allocation size\n");
        errors++;
    }

    if (errors == 0)
        printf("PASS\n");
    return errors;
}
'''

    code = harness + "\n" + function + "\n" + test_main
    with tempfile.TemporaryDirectory() as directory:
        source_file = Path(directory) / "truncate-status.c"
        binary = Path(directory) / "truncate-status"
        source_file.write_text(code)
        compile_result = subprocess.run(
            [args.cc, "-std=c11", "-Wall", "-Wextra", "-Wno-unused-parameter", "-g", "-o", binary, source_file],
            stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT,
            text=True,
        )
        if compile_result.returncode:
            print(compile_result.stdout, end="")
            raise SystemExit("truncation status test compilation failed")
        result = subprocess.run([binary], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
        print(result.stdout, end="")
        raise SystemExit(result.returncode)


if __name__ == "__main__":
    main()
