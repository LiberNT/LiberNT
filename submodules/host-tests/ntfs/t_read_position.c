/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check the file position after synchronous fast reads of an eight-byte file
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntos/io/iomgr/iordwr.c"
#include <hostrt.h>

static FILE_OBJECT File;
static DEVICE_OBJECT Device;
static ULONG Reads;
static BOOLEAN ChangePosition;

BOOLEAN IoCountOperations;
POBJECT_TYPE IoFileObjectType;

NTSTATUS NTAPI ObReferenceObjectByHandle(HANDLE Handle, ACCESS_MASK Access, POBJECT_TYPE Type,
                                         KPROCESSOR_MODE Mode, PVOID *Object,
                                         POBJECT_HANDLE_INFORMATION Information)
{
    HOST_CHECK(Handle == &File);
    HOST_CHECK(Access == FILE_READ_DATA);
    ObReferenceObject(&File);
    *Object = &File;
    if (Information)
        Information->GrantedAccess = FILE_READ_DATA;
    return STATUS_SUCCESS;
}

PDEVICE_OBJECT NTAPI IoGetRelatedDeviceObject(PFILE_OBJECT Object)
{
    HOST_CHECK(Object == &File);
    return &Device;
}

static BOOLEAN NTAPI Read(PFILE_OBJECT Object, PLARGE_INTEGER Offset, ULONG Length, BOOLEAN Wait,
                          ULONG Key, PVOID Buffer, PIO_STATUS_BLOCK IoStatus, PDEVICE_OBJECT Target)
{
    HOST_CHECK(Object == &File && Target == &Device);
    HOST_CHECK(Object->Busy && Wait);
    Reads++;
    if (ChangePosition) Object->CurrentByteOffset.QuadPart = 42;
    IoStatus->Status = Length && Offset->QuadPart >= 8 ? STATUS_END_OF_FILE : STATUS_SUCCESS;
    IoStatus->Information = Offset->QuadPart < 8 ? min(Length, 8 - Offset->LowPart) : 0;
    return TRUE;
}

static VOID CheckPosition(ULONG Length, ULONG Start, NTSTATUS Expected, ULONG Bytes, ULONG Position)
{
    UCHAR Buffer[4];
    ULONG Previous = Reads;
    LARGE_INTEGER Offset;
    IO_STATUS_BLOCK IoStatus = {0};
    NTSTATUS Status;

    Offset.QuadPart = Start;
    File.CurrentByteOffset.QuadPart = 3;
    Status = NtReadFile(&File, NULL, NULL, NULL, &IoStatus, Buffer, Length, &Offset, NULL);
    HOST_CHECK(Reads == Previous + 1);
    HOST_CHECK(Status == Expected);
    HOST_CHECK(IoStatus.Status == Expected && IoStatus.Information == Bytes);
    HOST_CHECK(File.CurrentByteOffset.QuadPart == Position);
    HOST_CHECK(!File.Busy);
}

static VOID CheckReadAt(ULONG Start, ULONG Position, NTSTATUS Expected, ULONG Bytes)
{
    UCHAR Buffer[4];
    LARGE_INTEGER Offset;
    IO_STATUS_BLOCK IoStatus = {0};
    NTSTATUS Status;
    ULONG Previous = Reads;

    Offset.QuadPart = Start;
    File.CurrentByteOffset.QuadPart = Position;
    Status = LntReadFileAt(&File, NULL, &IoStatus, Buffer, sizeof(Buffer), &Offset);
    HOST_CHECK(Reads == Previous + 1);
    HOST_CHECK(Status == Expected);
    HOST_CHECK(IoStatus.Status == Expected && IoStatus.Information == Bytes);
    HOST_CHECK(File.CurrentByteOffset.QuadPart == Position);
    HOST_CHECK(!File.Busy);
}

int main(void)
{
    static DRIVER_OBJECT Driver;
    static FAST_IO_DISPATCH FastIo;
    LARGE_INTEGER Negative;
    IO_STATUS_BLOCK IoStatus;
    UCHAR Buffer;

    Device.DriverObject = &Driver;
    Driver.FastIoDispatch = &FastIo;
    FastIo.SizeOfFastIoDispatch = sizeof(FastIo);
    FastIo.FastIoRead = Read;
    File.Flags = FO_SYNCHRONOUS_IO;
    File.PrivateCacheMap = &File;

    CheckPosition(0, 1, STATUS_SUCCESS, 0, 3);
    CheckPosition(0, 6, STATUS_SUCCESS, 0, 3);
    CheckPosition(0, 12, STATUS_SUCCESS, 0, 3);
    CheckPosition(4, 1, STATUS_SUCCESS, 4, 5);
    CheckPosition(4, 6, STATUS_SUCCESS, 2, 8);
    CheckPosition(4, 12, STATUS_END_OF_FILE, 0, 3);
    ChangePosition = TRUE;
    CheckReadAt(1, 7, STATUS_SUCCESS, 4);
    CheckReadAt(6, 12345, STATUS_SUCCESS, 2);
    CheckReadAt(12, 12345, STATUS_END_OF_FILE, 0);
    Negative.QuadPart = -1;
    HOST_CHECK(LntReadFileAt(&File, NULL, &IoStatus, &Buffer, 1, &Negative) == STATUS_INVALID_PARAMETER);
    HOST_CHECK(!File.Busy && File.CurrentByteOffset.QuadPart == 12345);
    return HOST_CHECK_DONE();
}
