/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     IOCTL_DISK_GET_DRIVE_GEOMETRY_EX returns initialized bytes through the reported length
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/storage/class/disk/disk.c"
#include <hostrt.h>
#include <string.h>

/* The not-supported contract leaves DetectInfo unwritten. disk.h makes the call one on a machine without BIOS data. */
#ifndef DiskGetDetectInfo
NTSTATUS
DiskGetDetectInfo(
    IN PFUNCTIONAL_DEVICE_EXTENSION FdoExtension,
    OUT PDISK_DETECTION_INFO DetectInfo
    )
{
    (void)FdoExtension;
    (void)DetectInfo;
    return STATUS_NOT_SUPPORTED;
}
#endif

typedef struct _TEST_DEVICE {
    DEVICE_OBJECT Device;
    FUNCTIONAL_DEVICE_EXTENSION FdoExtension;
    FUNCTIONAL_DEVICE_EXTENSION PartitionZero;
    DISK_DATA DiskData;
} TEST_DEVICE;

typedef struct _TEST_REQUEST {
    IO_STACK_LOCATION Stack;
    IRP Irp;
} TEST_REQUEST;

static VOID SetupDevice(TEST_DEVICE *Test)
{
    RtlZeroMemory(Test, sizeof(*Test));

    Test->Device.DeviceExtension = &Test->FdoExtension;
    Test->Device.Characteristics = 0;

    Test->FdoExtension.CommonExtension.DeviceObject = &Test->Device;
    Test->FdoExtension.CommonExtension.DriverData = &Test->DiskData;
    Test->FdoExtension.CommonExtension.PartitionZeroExtension = &Test->PartitionZero;
    Test->FdoExtension.DeviceObject = &Test->Device;

    Test->FdoExtension.DiskGeometry.MediaType = FixedMedia;
    Test->FdoExtension.DiskGeometry.Cylinders.QuadPart = 16;
    Test->FdoExtension.DiskGeometry.TracksPerCylinder = 4;
    Test->FdoExtension.DiskGeometry.SectorsPerTrack = 8;
    Test->FdoExtension.DiskGeometry.BytesPerSector = 512;

    Test->PartitionZero.CommonExtension.PartitionLength.QuadPart = 0x200000;
    Test->DiskData.PartitionStyle = PARTITION_STYLE_MBR;
    Test->DiskData.Mbr.Signature = 0x11223344;
    Test->DiskData.Mbr.MbrCheckSum = 0x55667788;
}

static NTSTATUS RunRequest(TEST_DEVICE *Test, UCHAR *Output, ULONG OutputLength, TEST_REQUEST *Request)
{
    RtlZeroMemory(Request, sizeof(*Request));
    memset(Output, 0xa5, 256);
    Request->Stack.Parameters.DeviceIoControl.OutputBufferLength = OutputLength;
    Request->Irp.AssociatedIrp.SystemBuffer = Output;
    Request->Irp.Tail.Overlay.CurrentStackLocation = &Request->Stack;
    return DiskIoctlGetDriveGeometryEx(&Test->Device, &Request->Irp);
}

static BOOLEAN RangeIsZero(PCUCHAR Bytes, SIZE_T Count)
{
    SIZE_T Index;
    for (Index = 0; Index < Count; Index++)
    {
        if (Bytes[Index] != 0)
            return FALSE;
    }
    return TRUE;
}

static BOOLEAN RangeIsPoison(PCUCHAR Bytes, SIZE_T Count)
{
    SIZE_T Index;
    for (Index = 0; Index < Count; Index++)
    {
        if (Bytes[Index] != 0xa5)
            return FALSE;
    }
    return TRUE;
}

static VOID CheckZeroRange(PCUCHAR Bytes, SIZE_T Count, PCSTR Name)
{
    HOST_CHECK_MSG(RangeIsZero(Bytes, Count), "%s bytes are not zero (first bytes %02x %02x %02x %02x)",
                   Name, Bytes[0], Bytes[1], Bytes[2], Bytes[3]);
}

int main(void)
{
    TEST_DEVICE Test;
    TEST_REQUEST Request;
    UCHAR Output[256];
    PDISK_GEOMETRY_EX_INTERNAL GeometryEx = (PDISK_GEOMETRY_EX_INTERNAL)Output;
    NTSTATUS Status;
    PUCHAR PartitionBytes;
    PUCHAR DetectionBytes;
    SIZE_T PartitionTrailingOffset;
    SIZE_T PartitionTrailingLength;
    SIZE_T DetectionPayloadOffset;
    SIZE_T DetectionPayloadLength;
    ULONG BaseLength = FIELD_OFFSET(DISK_GEOMETRY_EX, Data);
    ULONG PartitionEndLength = FIELD_OFFSET(DISK_GEOMETRY_EX_INTERNAL, Detection);
    ULONG FullLength = sizeof(DISK_GEOMETRY_EX_INTERNAL);

    HOST_CHECK_MSG(sizeof(DISK_GEOMETRY) + sizeof(LARGE_INTEGER) == FIELD_OFFSET(DISK_GEOMETRY_EX, Data),
                   "base geometry size %zu offset %zu", sizeof(DISK_GEOMETRY) + sizeof(LARGE_INTEGER),
                   (size_t)FIELD_OFFSET(DISK_GEOMETRY_EX, Data));
    HOST_CHECK_MSG(sizeof(DISK_GEOMETRY_EX_INTERNAL) ==
                   sizeof(DISK_GEOMETRY) + sizeof(LARGE_INTEGER) + sizeof(DISK_PARTITION_INFO) + sizeof(DISK_DETECTION_INFO),
                   "internal geometry size %zu documented composition %zu", sizeof(DISK_GEOMETRY_EX_INTERNAL),
                   sizeof(DISK_GEOMETRY) + sizeof(LARGE_INTEGER) + sizeof(DISK_PARTITION_INFO) + sizeof(DISK_DETECTION_INFO));

    SetupDevice(&Test);

    /* One byte beyond the required base: the optional byte has no valid payload,
     * but it is included in Information and therefore must be zero. */
    Status = RunRequest(&Test, Output, BaseLength + 1, &Request);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS, "base+1 status 0x%lx", (unsigned long)Status);
    HOST_CHECK(Request.Irp.IoStatus.Information == BaseLength + 1);
    CheckZeroRange(Output + BaseLength, 1, "base+1 optional");

    /* A length ending before a complete DISK_PARTITION_INFO leaves that optional
     * part absent; every reported byte after the base must still be defined. */
    Status = RunRequest(&Test, Output, PartitionEndLength - 1, &Request);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS, "partial partition status 0x%lx", (unsigned long)Status);
    HOST_CHECK(Request.Irp.IoStatus.Information == PartitionEndLength - 1);
    CheckZeroRange(Output + BaseLength, PartitionEndLength - 1 - BaseLength, "partial partition");

    /* A length ending inside DISK_DETECTION_INFO leaves detection absent. */
    Status = RunRequest(&Test, Output, FullLength - 1, &Request);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS, "partial detection status 0x%lx", (unsigned long)Status);
    HOST_CHECK(Request.Irp.IoStatus.Information == FullLength - 1);
    CheckZeroRange(Output + PartitionEndLength, FullLength - 1 - PartitionEndLength, "partial detection");

    /* Full length, MBR partition style, and no detection data. This is the common
     * fixed-disk case and exposes both the unused GPT-sized union bytes and the
     * undefined payload behind DetectNone. */
    Status = RunRequest(&Test, Output, FullLength, &Request);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS, "full status 0x%lx", (unsigned long)Status);
    HOST_CHECK_MSG(Request.Irp.IoStatus.Information == sizeof(DISK_GEOMETRY_EX_INTERNAL),
                   "returned length %llu expected %zu", (unsigned long long)Request.Irp.IoStatus.Information,
                   sizeof(DISK_GEOMETRY_EX_INTERNAL));
    HOST_CHECK(GeometryEx->Geometry.MediaType == FixedMedia);
    HOST_CHECK(GeometryEx->Geometry.BytesPerSector == 512);
    HOST_CHECK(GeometryEx->DiskSize.QuadPart == 0x200000);
    HOST_CHECK(GeometryEx->Partition.SizeOfPartitionInfo == sizeof(GeometryEx->Partition));
    HOST_CHECK(GeometryEx->Partition.PartitionStyle == PARTITION_STYLE_MBR);
    HOST_CHECK(GeometryEx->Partition.Mbr.Signature == 0x11223344);
    HOST_CHECK(GeometryEx->Partition.Mbr.CheckSum == 0x55667788);
    HOST_CHECK(GeometryEx->Detection.SizeOfDetectInfo == sizeof(GeometryEx->Detection));
    HOST_CHECK(GeometryEx->Detection.DetectionType == DetectNone);

    PartitionBytes = (PUCHAR)&GeometryEx->Partition;
    /* The fixed-size union is sized for the GPT disk identifier. The MBR member
     * occupies only its first eight bytes, so bytes 8..15 of the union are unused
     * padding in an MBR response and must be defined zeros. */
    PartitionTrailingOffset = FIELD_OFFSET(DISK_PARTITION_INFO, Mbr) + sizeof(GeometryEx->Partition.Mbr.Signature) +
                              sizeof(GeometryEx->Partition.Mbr.CheckSum);
    PartitionTrailingLength = sizeof(GeometryEx->Partition) - PartitionTrailingOffset;
    HOST_CHECK_MSG(PartitionTrailingLength == 8, "MBR partition trailing length %llu",
                   (unsigned long long)PartitionTrailingLength);
    CheckZeroRange(PartitionBytes + PartitionTrailingOffset, PartitionTrailingLength, "unused MBR partition");

    DetectionBytes = (PUCHAR)&GeometryEx->Detection;
    DetectionPayloadOffset = sizeof(ULONG) + sizeof(DETECTION_TYPE);
    DetectionPayloadLength = sizeof(GeometryEx->Detection) - DetectionPayloadOffset;
    CheckZeroRange(DetectionBytes + DetectionPayloadOffset, DetectionPayloadLength, "DetectNone payload");

    /* Sanity check proving that the poison pattern itself is detectable. */
    memset(Output, 0xa5, sizeof(Output));
    HOST_CHECK(RangeIsPoison(Output, sizeof(DISK_GEOMETRY_EX_INTERNAL)));

    {
        int CheckResult = HOST_CHECK_DONE();
        if (!CheckResult)
            puts("PASS: IOCTL_DISK_GET_DRIVE_GEOMETRY_EX initializes every byte it reports");
        return CheckResult;
    }
}
