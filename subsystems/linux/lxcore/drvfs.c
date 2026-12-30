/*
 * PROJECT:     LiberNT Linux subsystem
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Open NT files in the security context of the Linux process launcher
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "lxcore.h"

NTSTATUS
LxClientCapture(
    _Out_ PLX_CLIENT *Result)
{
    SECURITY_QUALITY_OF_SERVICE Qos = {sizeof(Qos), SecurityImpersonation, SECURITY_STATIC_TRACKING, TRUE};
    PLX_CLIENT Client;
    NTSTATUS Status;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    *Result = NULL;
    Client = LxAlloc(sizeof(*Client));
    if (Client == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    Status = SeCreateClientSecurity(PsGetCurrentThread(), &Qos, FALSE, &Client->Security);
    if (!NT_SUCCESS(Status))
    {
        LxFree(Client);
        return Status;
    }
    ASSERT(Client->Security.ClientToken != NULL);
    Client->References = 1;
    *Result = Client;
    return STATUS_SUCCESS;
}

VOID
LxClientReference(
    _Inout_ PLX_CLIENT Client)
{
    LONG References = InterlockedIncrement(&Client->References);

    ASSERT(References > 1);
    UNREFERENCED_PARAMETER(References);
}

VOID
LxClientRelease(
    _Inout_ PLX_CLIENT Client)
{
    LONG References = InterlockedDecrement(&Client->References);

    ASSERT(References >= 0);
    if (References == 0)
    {
        SeDeleteClientSecurity(&Client->Security);
        LxFree(Client);
    }
}

PLX_CLIENT
LxCurrentClient(VOID)
{
    PLX_THREAD Thread = LxCurrentThread();

    return Thread != NULL ? Thread->Process->Client : NULL;
}

static
NTSTATUS
LxClientEnter(
    _In_opt_ PLX_CLIENT Client,
    _Out_ PSE_IMPERSONATION_STATE Saved)
{
    PETHREAD Thread = PsGetCurrentThread();
    NTSTATUS Status;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    if (Client == NULL)
        return STATUS_ACCESS_DENIED;
    ASSERT(Client->Security.ClientToken != NULL);
    RtlZeroMemory(Saved, sizeof(*Saved));
    PsDisableImpersonation(Thread, Saved);
    Status = SeImpersonateClientEx(&Client->Security, Thread);
    if (!NT_SUCCESS(Status) && Saved->Token != NULL)
        PsRestoreImpersonation(Thread, Saved);
    return Status;
}

static
VOID
LxClientLeave(
    _In_ PSE_IMPERSONATION_STATE Saved)
{
    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    if (Saved->Token != NULL)
        PsRestoreImpersonation(PsGetCurrentThread(), Saved);
    else
        PsRevertToSelf();
}

NTSTATUS
LxNtCreate(
    _In_opt_ PLX_CLIENT Client,
    _In_opt_ HANDLE Root,
    _In_ PCUNICODE_STRING Name,
    _In_ ACCESS_MASK Access,
    _In_ ULONG Disposition,
    _In_ ULONG Options,
    _In_ ULONG Attributes,
    _In_ ULONG Share,
    _Out_ PHANDLE Handle)
{
    SE_IMPERSONATION_STATE Saved;
    OBJECT_ATTRIBUTES ObjectAttributes;
    ULONG Flags = OBJ_KERNEL_HANDLE | OBJ_FORCE_ACCESS_CHECK;
    IO_STATUS_BLOCK Iosb;
    NTSTATUS Status;

    ASSERT(Name->Length <= Name->MaximumLength);
    ASSERT(Name->Length % sizeof(WCHAR) == 0);
    ASSERT(Name->Length == 0 || Name->Buffer != NULL);
    *Handle = NULL;
    if (!(Options & FILE_OPEN_BY_FILE_ID))
        Flags |= OBJ_CASE_INSENSITIVE;
    InitializeObjectAttributes(&ObjectAttributes, (PUNICODE_STRING)Name, Flags, Root, NULL);
    Status = LxClientEnter(Client, &Saved);
    if (!NT_SUCCESS(Status))
        return Status;
    Status = ZwCreateFile(Handle, Access | SYNCHRONIZE, &ObjectAttributes, &Iosb, NULL, Attributes, Share,
                          Disposition, (Options & ~FILE_OPEN_FOR_BACKUP_INTENT) | FILE_OPEN_REPARSE_POINT, NULL, 0);
    LxClientLeave(&Saved);
    return Status;
}

NTSTATUS
LxNtQueryAttributes(
    _In_ PUNICODE_STRING Path,
    _Out_ PFILE_NETWORK_OPEN_INFORMATION Information)
{
    SE_IMPERSONATION_STATE Saved;
    OBJECT_ATTRIBUTES Attributes;
    NTSTATUS Status;

    InitializeObjectAttributes(&Attributes, Path, OBJ_KERNEL_HANDLE | OBJ_CASE_INSENSITIVE | OBJ_FORCE_ACCESS_CHECK, NULL, NULL);
    Status = LxClientEnter(LxCurrentClient(), &Saved);
    if (!NT_SUCCESS(Status))
        return Status;
    Status = ZwQueryFullAttributesFile(&Attributes, Information);
    LxClientLeave(&Saved);
    return Status;
}

LONG
LxNtReopenFile(
    _In_ HANDLE Source,
    _In_ ACCESS_MASK Access,
    _In_ ULONG Share,
    _Out_ PHANDLE Handle)
{
    FILE_INTERNAL_INFORMATION Internal;
    IO_STATUS_BLOCK Iosb;
    UNICODE_STRING Id;
    NTSTATUS Status;

    *Handle = NULL;
    Status = ZwQueryInformationFile(Source, &Iosb, &Internal, sizeof(Internal), FileInternalInformation);
    if (!NT_SUCCESS(Status))
        return -LxStatusToErrno(Status);
    Id.Buffer = (PWCH)&Internal.IndexNumber;
    Id.Length = Id.MaximumLength = sizeof(Internal.IndexNumber);
    Status = LxNtCreate(LxCurrentClient(), Source, &Id, Access, FILE_OPEN,
                        FILE_OPEN_BY_FILE_ID | FILE_SYNCHRONOUS_IO_NONALERT, 0, Share, Handle);
    return -LxStatusToErrno(Status);
}

LONG
LxNtCheckExecute(
    _In_ PLX_FILE File)
{
    HANDLE Handle;
    LONG Error;

    if (!File->Mount || !File->Mount->Drive || !File->Handle)
        return 0;
    Error = LxNtReopenFile(File->Handle, FILE_EXECUTE, LX_NT_SHARE, &Handle);
    if (Error == 0)
        ZwClose(Handle);
    return Error;
}

LONG
LxNtSetName(
    _In_ PLX_PROCESS Process,
    _In_ HANDLE Source,
    _In_ PLX_NODE To,
    _In_ BOOLEAN Directory,
    _In_ FILE_INFORMATION_CLASS Class)
{
    UNICODE_STRING Parent = To->NtPath;
    PFILE_RENAME_INFORMATION Rename;
    SE_IMPERSONATION_STATE Saved;
    IO_STATUS_BLOCK Iosb;
    HANDLE Root;
    ULONG Index, Bytes, Size;
    NTSTATUS Status;
    LONG Error;

    ASSERT(Class == FileRenameInformation || Class == FileLinkInformation);
    C_ASSERT(FIELD_OFFSET(FILE_RENAME_INFORMATION, FileName) == FIELD_OFFSET(FILE_LINK_INFORMATION, FileName));
    C_ASSERT(FIELD_OFFSET(FILE_RENAME_INFORMATION, RootDirectory) == FIELD_OFFSET(FILE_LINK_INFORMATION, RootDirectory));
    C_ASSERT(FIELD_OFFSET(FILE_RENAME_INFORMATION, FileNameLength) == FIELD_OFFSET(FILE_LINK_INFORMATION, FileNameLength));
    for (Index = Parent.Length / sizeof(WCHAR); Index && Parent.Buffer[Index - 1] != L'\\'; Index--)
        NOTHING;
    if (!Index || Index * sizeof(WCHAR) == Parent.Length)
        return -LX_EINVAL;
    Bytes = Parent.Length - Index * sizeof(WCHAR);
    Parent.Length = (USHORT)(Index * sizeof(WCHAR));
    Error = LxNtOpenHandle(&Parent, Directory ? FILE_ADD_SUBDIRECTORY : FILE_ADD_FILE, FILE_OPEN,
                           FILE_DIRECTORY_FILE, 0, &Root);
    if (Error != 0)
        return Error;
    Size = max(sizeof(*Rename), FIELD_OFFSET(FILE_RENAME_INFORMATION, FileName) + Bytes);
    Rename = LxAllocPaged(Size);
    if (!Rename)
    {
        ZwClose(Root);
        return -LX_ENOMEM;
    }
    Rename->ReplaceIfExists = FALSE;
    Rename->RootDirectory = Root;
    Rename->FileNameLength = Bytes;
    RtlCopyMemory(Rename->FileName, Parent.Buffer + Index, Bytes);
    Status = LxClientEnter(Process->Client, &Saved);
    if (NT_SUCCESS(Status))
    {
        if (To->Exists && Class == FileRenameInformation)
            Error = LxVfsUnlink(Process, To, Directory);
        if (Error == 0)
        {
            Status = ZwSetInformationFile(Source, &Iosb, Rename, Size, Class);
            Error = -LxStatusToErrno(Status);
        }
        LxClientLeave(&Saved);
    }
    else
        Error = -LxStatusToErrno(Status);
    LxFreePaged(Rename);
    ZwClose(Root);
    return Error;
}
