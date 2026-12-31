/*
 * PROJECT:     LiberNT Runtime Library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Boot status data file
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <rtl.h>

#define NDEBUG
#include <debug.h>

#include "bootstatus.h"

#define BOOT_STATUS_ITEM(Field) { FIELD_OFFSET(RTL_BSD_DATA, Field), RTL_FIELD_SIZE(RTL_BSD_DATA, Field) }

/* The version is the size of the data, so an item is there when the version covers it */
C_ASSERT(sizeof(RTL_BSD_DATA) == 0xc8);
C_ASSERT(FIELD_OFFSET(RTL_BSD_DATA, Checksum) == 0x32);

static const struct
{
    UCHAR Offset;
    UCHAR Size;
} RtlpBootStatusItems[] =
{
    [RtlBsdItemVersionNumber] = BOOT_STATUS_ITEM(Version),
    [RtlBsdItemProductType] = BOOT_STATUS_ITEM(ProductType),
    [RtlBsdItemAabEnabled] = BOOT_STATUS_ITEM(AabEnabled),
    [RtlBsdItemAabTimeout] = BOOT_STATUS_ITEM(AabTimeout),
    [RtlBsdItemBootGood] = BOOT_STATUS_ITEM(LastBootSucceeded),
    [RtlBsdItemBootShutdown] = BOOT_STATUS_ITEM(LastBootShutdown),
    [RtlBsdSleepInProgress] = BOOT_STATUS_ITEM(SleepInProgress),
    [RtlBsdPowerTransition] = BOOT_STATUS_ITEM(PowerTransition),
    [RtlBsdItemBootAttemptCount] = BOOT_STATUS_ITEM(BootAttemptCount),
    [RtlBsdItemBootCheckpoint] = BOOT_STATUS_ITEM(LastBootCheckpoint),
    [RtlBsdItemBootId] = BOOT_STATUS_ITEM(LastBootId),
    [RtlBsdItemShutdownBootId] = BOOT_STATUS_ITEM(LastSuccessfulShutdownBootId),
    [RtlBsdItemReportedAbnormalShutdownBootId] = BOOT_STATUS_ITEM(LastReportedAbnormalShutdownBootId),
    [RtlBsdItemErrorInfo] = BOOT_STATUS_ITEM(ErrorInfo),
    [RtlBsdItemPowerButtonPressInfo] = BOOT_STATUS_ITEM(PowerButtonPressInfo),
    [RtlBsdItemChecksum] = BOOT_STATUS_ITEM(Checksum),
    [RtlBsdPowerTransitionExtension] = BOOT_STATUS_ITEM(PowerTransitionExtension),
    [RtlBsdItemFeatureConfigurationState] = BOOT_STATUS_ITEM(FeatureConfigurationState),
    [RtlBsdItemRevocationListInfo] = BOOT_STATUS_ITEM(RevocationListInfo),
};

C_ASSERT(RTL_NUMBER_OF(RtlpBootStatusItems) == RtlBsdItemMax);

static
UCHAR
RtlpSumBootStatusBytes(
    _In_reads_bytes_(Length) const VOID *Data,
    _In_ ULONG Length)
{
    const UCHAR *Bytes = Data;
    UCHAR Sum = 0;

    while (Length-- != 0)
        Sum += *Bytes++;

    return Sum;
}

static
NTSTATUS
RtlpTransferBootStatusData(
    _In_ HANDLE FileHandle,
    _In_ BOOLEAN Read,
    _In_ ULONG Offset,
    _Inout_updates_bytes_(Length) PVOID Buffer,
    _In_ ULONG Length,
    _Out_ PULONG Transferred)
{
    IO_STATUS_BLOCK IoStatusBlock;
    LARGE_INTEGER Position;
    NTSTATUS Status;

    Position.QuadPart = Offset;

    if (Read)
        Status = ZwReadFile(FileHandle, NULL, NULL, NULL, &IoStatusBlock, Buffer, Length, &Position, NULL);
    else
        Status = ZwWriteFile(FileHandle, NULL, NULL, NULL, &IoStatusBlock, Buffer, Length, &Position, NULL);

    if (Status == STATUS_PENDING)
    {
        Status = ZwWaitForSingleObject(FileHandle, FALSE, NULL);
        if (NT_SUCCESS(Status))
            Status = IoStatusBlock.Status;
    }

    if (!NT_SUCCESS(Status))
        return Status;

    ASSERT(IoStatusBlock.Information <= Length);
    *Transferred = (ULONG)IoStatusBlock.Information;
    return STATUS_SUCCESS;
}

/* Only the difference goes into the checksum, a file that was damaged before stays so */
static
NTSTATUS
RtlpWriteBootStatusItem(
    _In_ HANDLE FileHandle,
    _In_ RTL_BSD_ITEM_TYPE Item,
    _In_ PVOID Buffer,
    _Out_ PULONG Transferred)
{
    UCHAR OldData[sizeof(RTL_BSD_POWER_BUTTON_PRESS_INFO)];
    ULONG Offset = RtlpBootStatusItems[Item].Offset;
    ULONG Size = RtlpBootStatusItems[Item].Size;
    ULONG Length;
    UCHAR Checksum;
    NTSTATUS Status;

    ASSERT(Size <= sizeof(OldData));

    Status = RtlpTransferBootStatusData(FileHandle, TRUE, Offset, OldData, Size, &Length);
    if (!NT_SUCCESS(Status))
        return Status;

    Checksum = RtlpSumBootStatusBytes(OldData, Length);

    Status = RtlpTransferBootStatusData(FileHandle, TRUE, FIELD_OFFSET(RTL_BSD_DATA, Checksum), OldData, sizeof(UCHAR), &Length);
    if (!NT_SUCCESS(Status))
        return Status;

    Checksum += OldData[0];

    Status = RtlpTransferBootStatusData(FileHandle, FALSE, Offset, Buffer, Size, Transferred);
    if (!NT_SUCCESS(Status))
        return Status;

    Checksum -= RtlpSumBootStatusBytes(Buffer, Size);
    return RtlpTransferBootStatusData(FileHandle, FALSE, FIELD_OFFSET(RTL_BSD_DATA, Checksum), &Checksum, sizeof(Checksum), &Length);
}

static
NTSTATUS
RtlpGetSetBootStatusData(
    _In_ HANDLE FileHandle,
    _In_ BOOLEAN Read,
    _In_ RTL_BSD_ITEM_TYPE Item,
    _Inout_updates_bytes_(BufferSize) PVOID Buffer,
    _In_ ULONG BufferSize,
    _Out_opt_ PULONG ReturnLength)
{
    ULONG Version = 0;
    ULONG Transferred;
    NTSTATUS Status;

    Status = RtlpTransferBootStatusData(FileHandle, TRUE, 0, &Version, sizeof(Version), &Transferred);
    if (!NT_SUCCESS(Status))
        return Status;

    if ((ULONG)Item >= RtlBsdItemMax || (!Read && Item == RtlBsdItemChecksum))
        return STATUS_INVALID_PARAMETER;

    if (RtlpBootStatusItems[Item].Offset + RtlpBootStatusItems[Item].Size > Version ||
        (!Read && Version <= FIELD_OFFSET(RTL_BSD_DATA, Checksum)))
    {
        return STATUS_REVISION_MISMATCH;
    }

    if (BufferSize < RtlpBootStatusItems[Item].Size)
        return STATUS_BUFFER_TOO_SMALL;

    if (Read)
    {
        Status = RtlpTransferBootStatusData(FileHandle,
                                            TRUE,
                                            RtlpBootStatusItems[Item].Offset,
                                            Buffer,
                                            RtlpBootStatusItems[Item].Size,
                                            &Transferred);
    }
    else
    {
        Status = RtlpWriteBootStatusItem(FileHandle, Item, Buffer, &Transferred);
    }

    if (NT_SUCCESS(Status) && ReturnLength != NULL)
        *ReturnLength = Transferred;

    return Status;
}

NTSTATUS
NTAPI
RtlpVerifyBootStatusData(
    _In_ HANDLE FileHandle,
    _Out_ PBOOLEAN Verified)
{
    UCHAR Data[sizeof(RTL_BSD_DATA)];
    ULONG Version = 0;
    ULONG Transferred;
    NTSTATUS Status;

    Status = RtlpTransferBootStatusData(FileHandle, TRUE, 0, &Version, sizeof(Version), &Transferred);
    if (!NT_SUCCESS(Status))
        return Status;

    if (Version <= FIELD_OFFSET(RTL_BSD_DATA, Checksum) || Version > sizeof(Data))
    {
        *Verified = FALSE;
        return STATUS_SUCCESS;
    }

    Status = RtlpTransferBootStatusData(FileHandle, TRUE, 0, Data, Version, &Transferred);
    if (!NT_SUCCESS(Status))
        return Status;

    *Verified = (Transferred == Version && RtlpSumBootStatusBytes(Data, Version) == 0);
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
RtlpWriteDefaultBootStatusData(
    _In_ HANDLE FileHandle)
{
    RTL_BSD_DATA Data;
    ULONG Transferred;

    RtlZeroMemory(&Data, sizeof(Data));
    Data.Version = sizeof(Data);
    Data.ProductType = SharedUserData->NtProductType;
    Data.AabTimeout = 30;
    Data.LastBootSucceeded = TRUE;
    Data.LastBootCheckpoint = TRUE;
    Data.Checksum = (UCHAR)(0 - RtlpSumBootStatusBytes(&Data, sizeof(Data)));

    ASSERT(RtlpSumBootStatusBytes(&Data, sizeof(Data)) == 0);

    return RtlpTransferBootStatusData(FileHandle, FALSE, 0, &Data, sizeof(Data), &Transferred);
}

static
NTSTATUS
RtlpOpenBootStatusFile(
    _In_ ACCESS_MASK DesiredAccess,
    _Out_ PHANDLE FileHandle)
{
    UNICODE_STRING FileName = RTL_CONSTANT_STRING(RTL_BOOT_STATUS_FILE);
    OBJECT_ATTRIBUTES ObjectAttributes;
    IO_STATUS_BLOCK IoStatusBlock;

    InitializeObjectAttributes(&ObjectAttributes, &FileName, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, NULL, NULL);
    return ZwOpenFile(FileHandle,
                      DesiredAccess | SYNCHRONIZE,
                      &ObjectAttributes,
                      &IoStatusBlock,
                      FILE_SHARE_READ,
                      FILE_SYNCHRONOUS_IO_NONALERT | FILE_NON_DIRECTORY_FILE);
}

/*
 * @implemented
 */
NTSTATUS
NTAPI
RtlGetSetBootStatusData(
    _In_ HANDLE FileHandle,
    _In_ BOOLEAN Read,
    _In_ RTL_BSD_ITEM_TYPE DataClass,
    _Inout_updates_bytes_(BufferSize) PVOID Buffer,
    _In_ ULONG BufferSize,
    _Out_opt_ PULONG ReturnLength)
{
    NTSTATUS Status;

    RtlpAcquireBootStatusLock();
    Status = RtlpGetSetBootStatusData(FileHandle, Read, DataClass, Buffer, BufferSize, ReturnLength);
    RtlpReleaseBootStatusLock();

    return Status;
}

/*
 * @implemented
 */
NTSTATUS
NTAPI
RtlGetSystemBootStatus(
    _In_ RTL_BSD_ITEM_TYPE DataClass,
    _Out_writes_bytes_(BufferSize) PVOID Buffer,
    _In_ ULONG BufferSize,
    _Out_opt_ PULONG ReturnLength)
{
    HANDLE FileHandle;
    NTSTATUS Status;

    if (Buffer == NULL && BufferSize != 0)
        return STATUS_ACCESS_VIOLATION;

    RtlpAcquireBootStatusLock();
    Status = RtlpOpenBootStatusFile(FILE_READ_DATA, &FileHandle);
    if (NT_SUCCESS(Status))
    {
        Status = RtlpGetSetBootStatusData(FileHandle, TRUE, DataClass, Buffer, BufferSize, ReturnLength);
        ZwClose(FileHandle);
    }
    RtlpReleaseBootStatusLock();

    return Status;
}

/*
 * @implemented
 */
NTSTATUS
NTAPI
RtlSetSystemBootStatus(
    _In_ RTL_BSD_ITEM_TYPE DataClass,
    _In_reads_bytes_(BufferSize) PVOID Buffer,
    _In_ ULONG BufferSize,
    _Out_opt_ PULONG ReturnLength)
{
    HANDLE FileHandle;
    NTSTATUS Status;

    if (Buffer == NULL && BufferSize != 0)
        return STATUS_ACCESS_VIOLATION;

    RtlpAcquireBootStatusLock();
    Status = RtlpOpenBootStatusFile(FILE_READ_DATA | FILE_WRITE_DATA, &FileHandle);
    if (NT_SUCCESS(Status))
    {
        Status = RtlpGetSetBootStatusData(FileHandle, FALSE, DataClass, Buffer, BufferSize, ReturnLength);
        if (Status == STATUS_BUFFER_TOO_SMALL)
            Status = STATUS_INVALID_PARAMETER;
        ZwClose(FileHandle);
    }
    RtlpReleaseBootStatusLock();

    return Status;
}

/*
 * @implemented
 */
NTSTATUS
NTAPI
RtlCheckSystemBootStatusIntegrity(
    _Out_ PBOOLEAN Verified)
{
    HANDLE FileHandle;
    NTSTATUS Status;

    if (Verified == NULL)
        return STATUS_INVALID_PARAMETER;

    RtlpAcquireBootStatusLock();
    Status = RtlpOpenBootStatusFile(FILE_READ_DATA, &FileHandle);
    if (NT_SUCCESS(Status))
    {
        Status = RtlpVerifyBootStatusData(FileHandle, Verified);
        ZwClose(FileHandle);
    }
    RtlpReleaseBootStatusLock();

    return Status;
}

/*
 * @implemented
 */
NTSTATUS
NTAPI
RtlRestoreSystemBootStatusDefaults(VOID)
{
    HANDLE FileHandle;
    NTSTATUS Status;

    RtlpAcquireBootStatusLock();
    Status = RtlpOpenBootStatusFile(FILE_READ_DATA | FILE_WRITE_DATA, &FileHandle);
    if (NT_SUCCESS(Status))
    {
        Status = RtlpWriteDefaultBootStatusData(FileHandle);
        ZwClose(FileHandle);
    }
    RtlpReleaseBootStatusLock();

    return Status;
}
