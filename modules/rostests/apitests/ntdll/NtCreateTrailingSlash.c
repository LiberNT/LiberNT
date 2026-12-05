/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests create-status classification for trailing directory separators
 * COPYRIGHT:   Copyright 2026 xor2003 <1642627+xor2003@users.noreply.github.com>
 */

#include "precomp.h"

#define TEST_PATH_CHARS (MAX_PATH * 2)
#define UNIQUE_ROOT_ATTEMPTS 64

static
BOOLEAN
CopyUnicodeStringToBuffer(
    _In_ PCUNICODE_STRING Source,
    _Out_writes_(DestinationCount) PWCHAR Destination,
    _In_ ULONG DestinationCount)
{
    ULONG Characters = Source->Length / sizeof(WCHAR);

    if (Characters + 1 > DestinationCount)
        return FALSE;

    RtlCopyMemory(Destination, Source->Buffer, Source->Length);
    Destination[Characters] = UNICODE_NULL;
    return TRUE;
}

static
BOOLEAN
CreateUniqueRoot(
    _Out_writes_(RootCount) PWCHAR Root,
    _In_ ULONG RootCount)
{
    WCHAR Temp[MAX_PATH];
    HRESULT Hr;
    DWORD Error;
    DWORD Length;
    ULONG Index;

    Length = GetTempPathW(RTL_NUMBER_OF(Temp), Temp);
    ok(Length != 0 && Length < RTL_NUMBER_OF(Temp), "GetTempPathW failed or is too long: %lu\n", GetLastError());
    if (Length == 0 || Length >= RTL_NUMBER_OF(Temp))
        return FALSE;

    for (Index = 0; Index < UNIQUE_ROOT_ATTEMPTS; Index++)
    {
        if (Temp[Length - 1] == L'\\')
        {
            Hr = StringCchPrintfW(Root, RootCount, L"%slnttrail%lu_%lu", Temp, GetCurrentProcessId(), Index);
        }
        else
        {
            Hr = StringCchPrintfW(Root, RootCount, L"%s\\lnttrail%lu_%lu", Temp, GetCurrentProcessId(), Index);
        }
        if (FAILED(Hr))
        {
            ok(FALSE, "Formatting the test root failed with 0x%08lx\n", (ULONG)Hr);
            return FALSE;
        }

        if (CreateDirectoryW(Root, NULL))
            return TRUE;

        Error = GetLastError();
        if (Error != ERROR_ALREADY_EXISTS)
        {
            ok(FALSE, "CreateDirectoryW(%ls) failed with %lu\n", Root, Error);
            return FALSE;
        }
    }

    ok(FALSE, "Could not create a unique test directory below %ls\n", Temp);
    return FALSE;
}

static
NTSTATUS
CreateNativeDirectory(
    _In_ PCWSTR Path,
    _Out_opt_ PHANDLE CreatedHandle)
{
    OBJECT_ATTRIBUTES ObjectAttributes;
    IO_STATUS_BLOCK IoStatus;
    UNICODE_STRING Name;
    HANDLE Handle = NULL;
    NTSTATUS Status;

    if (CreatedHandle)
        *CreatedHandle = NULL;

    RtlInitUnicodeString(&Name, Path);
    InitializeObjectAttributes(&ObjectAttributes, &Name, OBJ_CASE_INSENSITIVE, NULL, NULL);
    Status = NtCreateFile(&Handle,
                          FILE_LIST_DIRECTORY | SYNCHRONIZE,
                          &ObjectAttributes,
                          &IoStatus,
                          NULL,
                          FILE_ATTRIBUTE_NORMAL,
                          FILE_SHARE_READ | FILE_SHARE_WRITE,
                          FILE_CREATE,
                          FILE_DIRECTORY_FILE | FILE_SYNCHRONOUS_IO_NONALERT,
                          NULL,
                          0);
    if (!NT_SUCCESS(Status))
        return Status;

    if (CreatedHandle)
        *CreatedHandle = Handle;
    else
        NtClose(Handle);
    return Status;
}

START_TEST(NtCreateTrailingSlash)
{
    WCHAR DosRoot[TEST_PATH_CHARS];
    WCHAR NtRoot[TEST_PATH_CHARS];
    WCHAR NtMissingPlain[TEST_PATH_CHARS];
    WCHAR NtMissingTrailing[TEST_PATH_CHARS];
    WCHAR NtNativeParent[TEST_PATH_CHARS];
    WCHAR NtNativeLeafTrailing[TEST_PATH_CHARS];
    WCHAR DosMissingPlain[TEST_PATH_CHARS];
    WCHAR DosMissingParent[TEST_PATH_CHARS];
    WCHAR DosMissingGrandparent[TEST_PATH_CHARS];
    WCHAR DosMissingTrailing[TEST_PATH_CHARS];
    WCHAR DosNativeParent[TEST_PATH_CHARS];
    WCHAR DosNativeLeaf[TEST_PATH_CHARS];
    WCHAR DosWin32Parent[TEST_PATH_CHARS];
    WCHAR DosWin32Leaf[TEST_PATH_CHARS];
    WCHAR DosWin32LeafTrailing[TEST_PATH_CHARS];
    UNICODE_STRING NtRootString;
    FILE_STANDARD_INFORMATION StandardInformation;
    IO_STATUS_BLOCK IoStatus;
    HANDLE LeafHandle = NULL;
    NTSTATUS Status;
    BOOLEAN Copied;
    DWORD Error;
    BOOL Success;

    if (!CreateUniqueRoot(DosRoot, RTL_NUMBER_OF(DosRoot)))
        return;

    StringCchPrintfW(DosMissingPlain, RTL_NUMBER_OF(DosMissingPlain), L"%s\\nonexist\\pkg\\0", DosRoot);
    StringCchPrintfW(DosMissingParent, RTL_NUMBER_OF(DosMissingParent), L"%s\\nonexist\\pkg", DosRoot);
    StringCchPrintfW(DosMissingGrandparent, RTL_NUMBER_OF(DosMissingGrandparent), L"%s\\nonexist", DosRoot);
    StringCchPrintfW(DosMissingTrailing, RTL_NUMBER_OF(DosMissingTrailing), L"%s\\nonexist\\pkg\\0\\", DosRoot);
    StringCchPrintfW(DosNativeParent, RTL_NUMBER_OF(DosNativeParent), L"%s\\native-parent", DosRoot);
    StringCchPrintfW(DosNativeLeaf, RTL_NUMBER_OF(DosNativeLeaf), L"%s\\native-parent\\leaf", DosRoot);
    StringCchPrintfW(DosWin32Parent, RTL_NUMBER_OF(DosWin32Parent), L"%s\\win32-parent", DosRoot);
    StringCchPrintfW(DosWin32Leaf, RTL_NUMBER_OF(DosWin32Leaf), L"%s\\win32-parent\\leaf", DosRoot);
    StringCchPrintfW(DosWin32LeafTrailing, RTL_NUMBER_OF(DosWin32LeafTrailing), L"%s\\win32-parent\\leaf\\", DosRoot);

    if (!RtlDosPathNameToNtPathName_U(DosRoot, &NtRootString, NULL, NULL))
    {
        ok(FALSE, "RtlDosPathNameToNtPathName_U failed for %ls\n", DosRoot);
        goto Cleanup;
    }
    Copied = CopyUnicodeStringToBuffer(&NtRootString, NtRoot, RTL_NUMBER_OF(NtRoot));
    RtlFreeUnicodeString(&NtRootString);
    ok(Copied, "The NT test root does not fit in %lu characters\n", (ULONG)RTL_NUMBER_OF(NtRoot));
    if (!Copied)
        goto Cleanup;

    StringCchPrintfW(NtMissingPlain, RTL_NUMBER_OF(NtMissingPlain), L"%s\\nonexist\\pkg\\0", NtRoot);
    StringCchPrintfW(NtMissingTrailing, RTL_NUMBER_OF(NtMissingTrailing), L"%s\\nonexist\\pkg\\0\\", NtRoot);
    StringCchPrintfW(NtNativeParent, RTL_NUMBER_OF(NtNativeParent), L"%s\\native-parent", NtRoot);
    StringCchPrintfW(NtNativeLeafTrailing, RTL_NUMBER_OF(NtNativeLeafTrailing), L"%s\\native-parent\\leaf\\", NtRoot);

    Status = CreateNativeDirectory(NtMissingTrailing, NULL);
    ok_ntstatus(Status, STATUS_OBJECT_PATH_NOT_FOUND);

    Status = CreateNativeDirectory(NtMissingPlain, NULL);
    ok_ntstatus(Status, STATUS_OBJECT_PATH_NOT_FOUND);

    Status = CreateNativeDirectory(NtNativeParent, NULL);
    ok_ntstatus(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status))
    {
        Status = CreateNativeDirectory(NtNativeLeafTrailing, &LeafHandle);
        ok_ntstatus(Status, STATUS_SUCCESS);
        if (NT_SUCCESS(Status))
        {
            RtlZeroMemory(&StandardInformation, sizeof(StandardInformation));
            Status = NtQueryInformationFile(LeafHandle,
                                            &IoStatus,
                                            &StandardInformation,
                                            sizeof(StandardInformation),
                                            FileStandardInformation);
            ok_ntstatus(Status, STATUS_SUCCESS);
            if (NT_SUCCESS(Status))
            {
                ok(StandardInformation.Directory != FALSE,
                   "The object created through a trailing separator is not a directory\n");
            }
            NtClose(LeafHandle);
            LeafHandle = NULL;
        }
    }

    SetLastError(ERROR_SUCCESS);
    Success = CreateDirectoryW(DosMissingTrailing, NULL);
    Error = GetLastError();
    ok(!Success, "CreateDirectoryW(%ls) unexpectedly succeeded\n", DosMissingTrailing);
    if (!Success)
    {
        ok(Error == ERROR_PATH_NOT_FOUND,
           "CreateDirectoryW(%ls) error %lu, expected ERROR_PATH_NOT_FOUND\n",
           DosMissingTrailing,
           Error);
    }

    Success = CreateDirectoryW(DosWin32Parent, NULL);
    Error = GetLastError();
    ok(Success, "CreateDirectoryW(%ls) failed with %lu\n", DosWin32Parent, Error);
    if (Success)
    {
        SetLastError(ERROR_SUCCESS);
        Success = CreateDirectoryW(DosWin32LeafTrailing, NULL);
        Error = GetLastError();
        ok(Success, "CreateDirectoryW(%ls) failed with %lu\n", DosWin32LeafTrailing, Error);
    }

Cleanup:
    if (LeafHandle)
        NtClose(LeafHandle);
    DeleteFileW(DosNativeLeaf);
    RemoveDirectoryW(DosNativeLeaf);
    RemoveDirectoryW(DosNativeParent);
    DeleteFileW(DosWin32Leaf);
    RemoveDirectoryW(DosWin32Leaf);
    RemoveDirectoryW(DosWin32Parent);
    DeleteFileW(DosMissingPlain);
    RemoveDirectoryW(DosMissingPlain);
    RemoveDirectoryW(DosMissingParent);
    RemoveDirectoryW(DosMissingGrandparent);
    RemoveDirectoryW(DosRoot);
}
