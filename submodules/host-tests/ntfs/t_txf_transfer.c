/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check partial writes and failed transfers of TxF data and log records
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/filesystems/ntfs_new/txf.c"
#include <hostrt.h>

static UCHAR Source[NTFS_TXF_LOG_HEADER_SIZE * 2], Target[sizeof(Source)], Buffer[NTFS_TXF_COPY_CHUNK];
static ULONG Limit, Writes, Reads, Flushes, Sizes;
static NTSTATUS WriteStatus, FlushStatus;

NTSTATUS NTAPI ZwReadFile(HANDLE Handle, HANDLE Event, PIO_APC_ROUTINE Callback, PVOID Context,
                          PIO_STATUS_BLOCK Io, PVOID Data, ULONG Length, PLARGE_INTEGER Offset, PULONG Key)
{
    HOST_CHECK(Handle == Source && Length == sizeof(Buffer));
    Reads++;
    if (Offset->QuadPart == sizeof(Source))
        return STATUS_END_OF_FILE;
    if (Offset->QuadPart < 0 || Offset->QuadPart > sizeof(Source) || Reads > 8)
        return STATUS_UNSUCCESSFUL;
    Io->Information = sizeof(Source) - Offset->LowPart;
    RtlCopyMemory(Data, Source + Offset->LowPart, Io->Information);
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ZwWriteFile(HANDLE Handle, HANDLE Event, PIO_APC_ROUTINE Callback, PVOID Context,
                           PIO_STATUS_BLOCK Io, PVOID Data, ULONG Length, PLARGE_INTEGER Offset, PULONG Key)
{
    HOST_CHECK(Handle == Target);
    Writes++;
    if (Offset->QuadPart < 0 || Offset->QuadPart + Length > sizeof(Target) || Writes > 8)
        return STATUS_UNSUCCESSFUL;
    if (!NT_SUCCESS(WriteStatus))
        return WriteStatus;
    Io->Information = min(Length, Limit);
    RtlCopyMemory(Target + Offset->LowPart, Data, Io->Information);
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ZwFlushBuffersFile(HANDLE Handle, PIO_STATUS_BLOCK Io)
{
    HOST_CHECK(Handle == Target);
    Flushes++;
    return FlushStatus;
}

NTSTATUS NTAPI ZwSetInformationFile(HANDLE Handle, PIO_STATUS_BLOCK Io, PVOID Data,
                                    ULONG Length, FILE_INFORMATION_CLASS Class)
{
    PFILE_END_OF_FILE_INFORMATION Size = Data;

    HOST_CHECK(Handle == Target && Class == FileEndOfFileInformation);
    HOST_CHECK(Size->EndOfFile.QuadPart == (Sizes ? sizeof(Source) : 0));
    Sizes++;
    return STATUS_SUCCESS;
}

static VOID Reset(ULONG Maximum)
{
    RtlZeroMemory(Target, sizeof(Target));
    Writes = Reads = Flushes = Sizes = 0;
    WriteStatus = FlushStatus = STATUS_SUCCESS;
    Limit = Maximum;
}

int main(void)
{
    NTFS_TXF_TRANSACTION Tx = {0};
    NTSTATUS Status;
    ULONG Index;

    for (Index = 0; Index < sizeof(Source); Index++)
        Source[Index] = (UCHAR)(Index % 251 + 1);
    Tx.Log = (PNTFS_TXF_LOG_HEADER)Source;
    Tx.LogHandle = Target;
    Tx.LogSize = sizeof(Source);

    Reset(0);
    Status = NtfsTxfWriteLog(&Tx, Tx.LogSize);
    HOST_CHECK(Status == STATUS_IO_DEVICE_ERROR && !Flushes && Writes == 1);
    Reset(300);
    Status = NtfsTxfWriteLog(&Tx, Tx.LogSize);
    HOST_CHECK(Status == STATUS_SUCCESS && Flushes == 1 && Writes == 4);
    HOST_CHECK(RtlCompareMemory(Source, Target, Tx.LogSize) == Tx.LogSize);
    Reset(300);
    Status = NtfsTxfWriteLog(&Tx, NTFS_TXF_LOG_HEADER_SIZE);
    HOST_CHECK(Status == STATUS_SUCCESS && Flushes == 1 && Writes == 2);
    HOST_CHECK(RtlCompareMemory(Source, Target, NTFS_TXF_LOG_HEADER_SIZE) == NTFS_TXF_LOG_HEADER_SIZE);
    HOST_CHECK(!Target[NTFS_TXF_LOG_HEADER_SIZE]);
    Reset(512);
    WriteStatus = STATUS_DISK_FULL;
    Status = NtfsTxfWriteLog(&Tx, Tx.LogSize);
    HOST_CHECK(Status == STATUS_DISK_FULL && !Flushes && Writes == 1);
    Reset(1024);
    FlushStatus = STATUS_DEVICE_NOT_READY;
    Status = NtfsTxfWriteLog(&Tx, Tx.LogSize);
    HOST_CHECK(Status == STATUS_DEVICE_NOT_READY && Flushes == 1 && Writes == 1);

    Reset(0);
    Status = NtfsTxfCopyBytes(Source, Target, Buffer);
    HOST_CHECK(Status == STATUS_IO_DEVICE_ERROR && Sizes == 1 && Writes == 1 && Reads == 1);
    Reset(300);
    Status = NtfsTxfCopyBytes(Source, Target, Buffer);
    HOST_CHECK(Status == STATUS_SUCCESS && Sizes == 2 && Writes == 4 && Reads == 2);
    HOST_CHECK(RtlCompareMemory(Source, Target, sizeof(Source)) == sizeof(Source));
    Reset(1024);
    WriteStatus = STATUS_DISK_FULL;
    Status = NtfsTxfCopyBytes(Source, Target, Buffer);
    HOST_CHECK(Status == STATUS_DISK_FULL && Sizes == 1 && Writes == 1 && Reads == 1);
    return HOST_CHECK_DONE();
}
