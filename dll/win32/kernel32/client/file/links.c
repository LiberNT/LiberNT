/*
 * PROJECT:     LiberNT Win32 Base API
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Create additional directory entries for an existing file
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <k32.h>
#include <debug.h>

static NTSTATUS
BasepLinkFile(HANDLE File, PCUNICODE_STRING Name)
{
    FILE_LINK_INFORMATION *Link;
    IO_STATUS_BLOCK Io;
    ULONG Length;
    NTSTATUS Status;

    ASSERT(Name->Length != 0);
    ASSERT(Name->Length <= Name->MaximumLength);
    ASSERT(!(Name->Length % sizeof(WCHAR)));

    /* FileLinkInformation takes a counted, absolute native name. The
     * request never replaces a directory entry already at the destination. */
    Length = sizeof(*Link) + Name->Length;
    Link = RtlAllocateHeap(RtlGetProcessHeap(), HEAP_ZERO_MEMORY, Length);
    if (!Link)
        return STATUS_NO_MEMORY;

    Link->FileNameLength = Name->Length;
    RtlCopyMemory(Link->FileName, Name->Buffer, Name->Length);
    Status = NtSetInformationFile(File, &Io, Link, Length, FileLinkInformation);
    RtlFreeHeap(RtlGetProcessHeap(), 0, Link);
    return Status;
}

BOOL
WINAPI
CreateHardLinkW(LPCWSTR LinkName, LPCWSTR ExistingName, LPSECURITY_ATTRIBUTES Reserved)
{
    UNICODE_STRING Source, Target;
    IO_STATUS_BLOCK Io;
    OBJECT_ATTRIBUTES Object;
    NTSTATUS Status;
    HANDLE File;

    UNREFERENCED_PARAMETER(Reserved);
    if (!ExistingName || !*ExistingName || !LinkName || !*LinkName)
    {
        SetLastError(ERROR_PATH_NOT_FOUND);
        return FALSE;
    }

    Status = RtlDosPathNameToNtPathName_U_WithStatus(ExistingName, &Source, NULL, NULL);
    if (NT_SUCCESS(Status))
    {
        InitializeObjectAttributes(&Object, &Source, OBJ_CASE_INSENSITIVE, NULL, NULL);
        /* A link to a symbolic link names the reparse point itself. */
        Status = NtOpenFile(&File,
                            FILE_READ_ATTRIBUTES,
                            &Object,
                            &Io,
                            FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                            FILE_NON_DIRECTORY_FILE | FILE_OPEN_REPARSE_POINT);
        RtlFreeUnicodeString(&Source);
    }
    if (NT_SUCCESS(Status))
    {
        Status = RtlDosPathNameToNtPathName_U_WithStatus(LinkName, &Target, NULL, NULL);
        if (NT_SUCCESS(Status))
        {
            Status = BasepLinkFile(File, &Target);
            RtlFreeUnicodeString(&Target);
        }
        NtClose(File);
    }
    if (!NT_SUCCESS(Status))
        BaseSetLastNTError(Status);
    return NT_SUCCESS(Status);
}

BOOL
WINAPI
CreateHardLinkA(LPCSTR LinkName, LPCSTR ExistingName, LPSECURITY_ATTRIBUTES Reserved)
{
    UNICODE_STRING Source, Target;
    BOOL Result;

    if (!Basep8BitStringToDynamicUnicodeString(&Source, ExistingName))
        return FALSE;
    Result = Basep8BitStringToDynamicUnicodeString(&Target, LinkName);
    if (Result)
    {
        Result = CreateHardLinkW(Target.Buffer, Source.Buffer, Reserved);
        RtlFreeUnicodeString(&Target);
    }
    RtlFreeUnicodeString(&Source);
    return Result;
}
