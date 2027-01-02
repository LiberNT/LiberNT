/*
 * PROJECT:     LiberNT NTFS File System Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Controls for reparse points and for files kept compressed by an overlay provider
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntfspch.h"
#include "include/fsctrl.h"

#define NTFS_REPARSE_CHANGE_ACCESS (FILE_WRITE_DATA | FILE_APPEND_DATA | FILE_WRITE_ATTRIBUTES)

typedef struct _NTFS_FILE_EXTERNAL_BACKING
{
    WOF_EXTERNAL_INFO Wof;
    FILE_PROVIDER_EXTERNAL_INFO_V1 File;
} NTFS_FILE_EXTERNAL_BACKING, *PNTFS_FILE_EXTERNAL_BACKING;

C_ASSERT(sizeof(NTFS_FILE_EXTERNAL_BACKING) == 20);
C_ASSERT(sizeof(REPARSE_GUID_DATA_BUFFER) == 28);

static
NTSTATUS
NtfsCheckReparseChange(_In_ PNTFS_CONTROL Control)
{
    if (!NtfsControlHasFile(Control))
        return STATUS_INVALID_PARAMETER;
    if (NtfsVolumeDismountStarted(Control->VolCB))
        return STATUS_VOLUME_DISMOUNTED;
    if (Control->Irp->RequestorMode == UserMode && !(Control->FileCB->DesiredAccess & NTFS_REPARSE_CHANGE_ACCESS))
        return STATUS_ACCESS_DENIED;
    return NtfsVolumeIsReadOnly(Control->VolCB->DiskVolume) ? STATUS_MEDIA_WRITE_PROTECTED : STATUS_SUCCESS;
}

static
NTSTATUS
NtfsCheckReparseData(_In_ PNTFS_CONTROL Control)
{
    const REPARSE_GUID_DATA_BUFFER *Reparse = Control->Input;
    ULONG HeaderLength;

    if (!Reparse)
        return STATUS_INVALID_BUFFER_SIZE;
    if (Control->InputLength < REPARSE_DATA_BUFFER_HEADER_SIZE)
        return STATUS_IO_REPARSE_DATA_INVALID;
    if (Reparse->ReparseTag == IO_REPARSE_TAG_RESERVED_ZERO || Reparse->ReparseTag == IO_REPARSE_TAG_RESERVED_ONE)
        return STATUS_IO_REPARSE_TAG_INVALID;
    HeaderLength = IsReparseTagMicrosoft(Reparse->ReparseTag) ? REPARSE_DATA_BUFFER_HEADER_SIZE
                                                              : REPARSE_GUID_DATA_BUFFER_HEADER_SIZE;
    return Control->InputLength == HeaderLength + Reparse->ReparseDataLength ? STATUS_SUCCESS
                                                                             : STATUS_IO_REPARSE_DATA_INVALID;
}

static
BOOLEAN
NtfsHasBackedFile(_In_ PNTFS_CONTROL Control)
{
    BOOLEAN Backed = FALSE;

    if (NtfsControlHasFile(Control) && NT_SUCCESS(NtfsBeginControl(Control, NtfsControlQueries)))
    {
        Backed = NtfsFileRecordIsWofBacked(Control->FileCB->FileRec);
        NtfsEndControl(Control, NtfsControlQueries);
    }
    return Backed;
}

NTSTATUS
NtfsGetReparsePoint(_Inout_ PNTFS_CONTROL Control)
{
    PNtfsFileRecord File = Control->FileCB->FileRec;
    PUCHAR Whole = NULL;
    ULONG Length = 0;
    NTSTATUS Status;

    if (NtfsHasBackedFile(Control))
        return STATUS_NOT_A_REPARSE_POINT;
    if (!NtfsControlHasFile(Control) || Control->InputLength)
        return STATUS_INVALID_PARAMETER;
    if (!Control->Output)
        return STATUS_INVALID_USER_BUFFER;
    Status = NtfsBeginControl(Control, NtfsControlQueries);
    if (!NT_SUCCESS(Status))
        return Status;

    Status = NtfsFileRecordIsWofBacked(File) ? STATUS_NOT_A_REPARSE_POINT
                                             : NtfsFileRecordReadReparsePoint(File, NULL, &Length);
    if (Status == STATUS_BUFFER_TOO_SMALL && Control->OutputLength >= min(Length, sizeof(REPARSE_GUID_DATA_BUFFER)))
    {
        Whole = ExAllocatePoolWithTag(PagedPool, Length, TAG_NTFS);
        Status = Whole ? NtfsFileRecordReadReparsePoint(File, Whole, &Length) : STATUS_INSUFFICIENT_RESOURCES;
    }
    NtfsEndControl(Control, NtfsControlQueries);

    if (Whole && NT_SUCCESS(Status))
    {
        Control->Information = min(Length, Control->OutputLength);
        RtlCopyMemory(Control->Output, Whole, Control->Information);
        if (Length > Control->OutputLength)
            Status = STATUS_BUFFER_OVERFLOW;
    }
    if (Whole)
        ExFreePoolWithTag(Whole, TAG_NTFS);
    return Status;
}

static
BOOLEAN
NtfsReadDeveloperMode(_In_ PCWSTR KeyPath,
                      _Out_ PULONG Value)
{
    UNICODE_STRING KeyName, ValueName = RTL_CONSTANT_STRING(L"AllowDevelopmentWithoutDevLicense");
    UCHAR Buffer[FIELD_OFFSET(KEY_VALUE_PARTIAL_INFORMATION, Data) + sizeof(ULONG)];
    PKEY_VALUE_PARTIAL_INFORMATION Data = (PKEY_VALUE_PARTIAL_INFORMATION)Buffer;
    OBJECT_ATTRIBUTES Attributes;
    HANDLE Key;
    ULONG Length;
    NTSTATUS Status;

    RtlInitUnicodeString(&KeyName, KeyPath);
    InitializeObjectAttributes(&Attributes, &KeyName, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, NULL, NULL);
    if (!NT_SUCCESS(ZwOpenKey(&Key, KEY_QUERY_VALUE, &Attributes)))
        return FALSE;
    Status = ZwQueryValueKey(Key, &ValueName, KeyValuePartialInformation, Data, sizeof(Buffer), &Length);
    ZwClose(Key);
    if (!NT_SUCCESS(Status) || Data->Type != REG_DWORD || Data->DataLength != sizeof(ULONG))
        return FALSE;
    RtlCopyMemory(Value, Data->Data, sizeof(ULONG));
    return TRUE;
}

/* The policy decides when it is set to 0 or 1, the setting of the user otherwise */
static
BOOLEAN
NtfsIsDeveloperModeEnabled(VOID)
{
    ULONG Value;

    PAGED_CODE();
    if (NtfsReadDeveloperMode(L"\\Registry\\Machine\\SOFTWARE\\Policies\\Microsoft\\Windows\\Appx", &Value) &&
        Value <= 1)
    {
        return Value == 1;
    }
    return NtfsReadDeveloperMode(L"\\Registry\\Machine\\SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\AppModelUnlock",
                                 &Value) && Value == 1;
}

static
BOOLEAN
NtfsMayCreateSymbolicLink(_In_ KPROCESSOR_MODE Mode)
{
    return Mode == KernelMode ||
           SeSinglePrivilegeCheck(RtlConvertLongToLuid(SE_CREATE_SYMBOLIC_LINK_PRIVILEGE), Mode) ||
           NtfsIsDeveloperModeEnabled();
}

/* The content of a file that a provider keeps compressed becomes ordinary data again */
static
NTSTATUS
NtfsRestoreBackedData(_In_ PNTFS_CONTROL Control)
{
    NTSTATUS Status = NtfsFileRecordDeleteExternalBacking(Control->FileCB->FileRec);

    if (NT_SUCCESS(Status))
        InterlockedOr((volatile LONG *)&Control->FileObject->Flags, FO_FILE_SIZE_CHANGED);
    return Status;
}

NTSTATUS
NtfsSetReparsePoint(_Inout_ PNTFS_CONTROL Control)
{
    PNtfsFileRecord File = Control->FileCB->FileRec;
    const REPARSE_DATA_BUFFER *Reparse = Control->Input;
    BOOLEAN Changed = FALSE;
    NTSTATUS Status;

    Status = NtfsCheckReparseChange(Control);
    if (NT_SUCCESS(Status))
        Status = Control->OutputLength ? STATUS_INVALID_PARAMETER : NtfsCheckReparseData(Control);
    if (!NT_SUCCESS(Status))
        return Status;
    if (Reparse->ReparseTag == IO_REPARSE_TAG_SYMLINK && !NtfsMayCreateSymbolicLink(Control->Irp->RequestorMode))
        return STATUS_PRIVILEGE_NOT_HELD;

    Status = NtfsBeginDataChange(Control, NtfsKeepCache);
    if (!NT_SUCCESS(Status))
        return Status;
    if (Reparse->ReparseTag != IO_REPARSE_TAG_WOF && NtfsFileRecordIsWofBacked(File))
    {
        Status = Reparse->ReparseTag == IO_REPARSE_TAG_MOUNT_POINT ? STATUS_NOT_A_DIRECTORY
                                                                   : NtfsRestoreBackedData(Control);
        Changed = NT_SUCCESS(Status);
    }
    if (NT_SUCCESS(Status))
        Status = NtfsFileRecordSetReparsePoint(File, Control->Input, Control->InputLength);
    NtfsEndDataChange(Control, Changed || NT_SUCCESS(Status));
    Control->JournalReason = USN_REASON_REPARSE_POINT_CHANGE;
    return Status;
}

NTSTATUS
NtfsDeleteReparsePoint(_Inout_ PNTFS_CONTROL Control)
{
    PNtfsFileRecord File = Control->FileCB->FileRec;
    NTSTATUS Status;

    if (NtfsHasBackedFile(Control))
        return STATUS_NOT_A_REPARSE_POINT;
    if (Control->OutputLength)
        return STATUS_INVALID_PARAMETER;
    Status = NtfsCheckReparseChange(Control);
    if (!NT_SUCCESS(Status))
        return Status;
    if (!Control->InputLength)
        return STATUS_INVALID_BUFFER_SIZE;

    Status = NtfsBeginDataChange(Control, NtfsKeepCache);
    if (!NT_SUCCESS(Status))
        return Status;
    Status = NtfsFileRecordIsWofBacked(File)
                 ? STATUS_NOT_A_REPARSE_POINT
                 : NtfsFileRecordDeleteReparsePoint(File, Control->Input, Control->InputLength);
    NtfsEndDataChange(Control, NT_SUCCESS(Status));
    Control->JournalReason = USN_REASON_REPARSE_POINT_CHANGE;
    return Status;
}

NTSTATUS
NtfsGetExternalBacking(_Inout_ PNTFS_CONTROL Control)
{
    UCHAR Data[REPARSE_DATA_BUFFER_HEADER_SIZE + sizeof(NTFS_FILE_EXTERNAL_BACKING)];
    PNTFS_FILE_EXTERNAL_BACKING Backing = (PNTFS_FILE_EXTERNAL_BACKING)(Data + REPARSE_DATA_BUFFER_HEADER_SIZE);
    ULONG ShortLength = sizeof(Backing->Wof) + sizeof(FILE_PROVIDER_EXTERNAL_INFO_V0);
    ULONG Length = sizeof(Data);
    NTSTATUS Status;

    if (!NtfsControlHasFile(Control))
        return STATUS_OBJECT_NOT_EXTERNALLY_BACKED;
    RtlZeroMemory(Data, sizeof(Data));
    Status = NtfsBeginControl(Control, NtfsControlQueries);
    if (!NT_SUCCESS(Status))
        return Status;
    Status = NtfsFileRecordIsWofBacked(Control->FileCB->FileRec)
                 ? NtfsFileRecordReadReparsePoint(Control->FileCB->FileRec, Data, &Length)
                 : STATUS_OBJECT_NOT_EXTERNALLY_BACKED;
    NtfsEndControl(Control, NtfsControlQueries);

    /* TODO: return WIM_PROVIDER_EXTERNAL_INFO for files the WIM provider backs, whose longer data ends here */
    if (Status == STATUS_BUFFER_TOO_SMALL || (NT_SUCCESS(Status) && Backing->Wof.Provider != WOF_PROVIDER_FILE))
        return STATUS_INVALID_DEVICE_REQUEST;
    if (NT_SUCCESS(Status) && Length != REPARSE_DATA_BUFFER_HEADER_SIZE + ShortLength)
        return STATUS_IO_REPARSE_DATA_INVALID;
    if (NT_SUCCESS(Status) && Control->OutputLength < ShortLength)
        return STATUS_BUFFER_TOO_SMALL;
    if (NT_SUCCESS(Status))
    {
        Control->Information = Control->OutputLength < sizeof(*Backing) ? ShortLength : sizeof(*Backing);
        RtlCopyMemory(Control->Output, Backing, Control->Information);
    }
    return Status;
}

NTSTATUS
NtfsDeleteExternalBacking(_Inout_ PNTFS_CONTROL Control)
{
    NTSTATUS Status;

    if (!NtfsControlHasFile(Control))
        return STATUS_OBJECT_NOT_EXTERNALLY_BACKED;
    Status = NtfsBeginDataChange(Control, NtfsKeepCache);
    if (!NT_SUCCESS(Status))
        return Status;
    if (!NtfsFileRecordIsWofBacked(Control->FileCB->FileRec))
        Status = STATUS_OBJECT_NOT_EXTERNALLY_BACKED;
    else if (NtfsVolumeIsReadOnly(Control->VolCB->DiskVolume))
        Status = STATUS_MEDIA_WRITE_PROTECTED;
    else
        Status = NtfsRestoreBackedData(Control);
    NtfsEndDataChange(Control, NT_SUCCESS(Status));
    Control->JournalReason = USN_REASON_REPARSE_POINT_CHANGE | USN_REASON_STREAM_CHANGE | USN_REASON_BASIC_INFO_CHANGE;
    return Status;
}
