/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test which UEFI boot manager Setup installs as the removable media boot file
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"
#include <strsafe.h>

static const CHAR OtherManager[] = "another system's boot manager";

static
PCWSTR
GetRemovableMediaName(
    _In_ USHORT Machine)
{
    switch (Machine)
    {
        case IMAGE_FILE_MACHINE_I386:
            return L"bootia32.efi";
        case IMAGE_FILE_MACHINE_AMD64:
            return L"bootx64.efi";
        case IMAGE_FILE_MACHINE_THUMB:
            return L"bootarm.efi";
        case IMAGE_FILE_MACHINE_ARM64:
            return L"bootaa64.efi";
        case 0x5064:
            return L"bootriscv64.efi";
    }
    return NULL;
}

static
BOOL
WriteBytes(
    _In_ PCWSTR Path,
    _In_reads_bytes_(Size) const VOID* Data,
    _In_ DWORD Size)
{
    HANDLE File;
    DWORD Written = 0;
    BOOL Success;

    File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    ok(File != INVALID_HANDLE_VALUE, "CreateFileW(%S) failed with %lu\n", Path, GetLastError());
    if (File == INVALID_HANDLE_VALUE)
        return FALSE;
    Success = WriteFile(File, Data, Size, &Written, NULL) && Written == Size;
    ok(Success, "WriteFile(%S) failed with %lu\n", Path, GetLastError());
    CloseHandle(File);
    return Success;
}

static
PVOID
ReadBytes(
    _In_ PCWSTR Path,
    _Out_ PDWORD Size)
{
    HANDLE File;
    PVOID Data = NULL;
    DWORD Read = 0;

    *Size = 0;
    File = CreateFileW(Path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (File == INVALID_HANDLE_VALUE)
        return NULL;
    *Size = GetFileSize(File, NULL);
    if (*Size != INVALID_FILE_SIZE)
        Data = HeapAlloc(GetProcessHeap(), 0, *Size ? *Size : 1);
    if (Data && !(ReadFile(File, Data, *Size, &Read, NULL) && Read == *Size))
    {
        HeapFree(GetProcessHeap(), 0, Data);
        Data = NULL;
    }
    CloseHandle(File);
    return Data;
}

static
BOOL
HasContent(
    _In_ PCWSTR Path,
    _In_reads_bytes_(Size) const VOID* Expected,
    _In_ DWORD Size)
{
    DWORD ActualSize;
    PVOID Actual = ReadBytes(Path, &ActualSize);
    BOOL Same = Actual && ActualSize == Size && memcmp(Actual, Expected, Size) == 0;

    if (Actual)
        HeapFree(GetProcessHeap(), 0, Actual);
    return Same;
}

static
VOID
RemoveTree(
    _In_ PCWSTR Dir)
{
    WIN32_FIND_DATAW Find;
    WCHAR Path[MAX_PATH];
    HANDLE Search;

    StringCchPrintfW(Path, MAX_PATH, L"%s\\*", Dir);
    Search = FindFirstFileW(Path, &Find);
    if (Search != INVALID_HANDLE_VALUE)
    {
        do
        {
            if (wcscmp(Find.cFileName, L".") == 0 || wcscmp(Find.cFileName, L"..") == 0)
                continue;
            StringCchPrintfW(Path, MAX_PATH, L"%s\\%s", Dir, Find.cFileName);
            if (Find.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
                RemoveTree(Path);
            else
                DeleteFileW(Path);
        } while (FindNextFileW(Search, &Find));
        FindClose(Search);
    }
    RemoveDirectoryW(Dir);
}

static
VOID
MakeDirectories(
    _In_ PCWSTR Base,
    _In_ PCWSTR Relative)
{
    WCHAR Path[MAX_PATH];
    PWCHAR Separator;

    StringCchPrintfW(Path, MAX_PATH, L"%s\\%s", Base, Relative);
    for (Separator = wcschr(Path + wcslen(Base) + 1, L'\\'); Separator; Separator = wcschr(Separator + 1, L'\\'))
    {
        *Separator = UNICODE_NULL;
        CreateDirectoryW(Path, NULL);
        *Separator = L'\\';
    }
    ok(CreateDirectoryW(Path, NULL) || GetLastError() == ERROR_ALREADY_EXISTS,
       "CreateDirectoryW(%S) failed with %lu\n", Path, GetLastError());
}

START_TEST(EfiLoaderFiles)
{
    WCHAR Temp[MAX_PATH], Source[MAX_PATH], System[MAX_PATH], Self[MAX_PATH];
    WCHAR SourceNt[MAX_PATH], SystemNt[MAX_PATH];
    WCHAR Manager[MAX_PATH], Fallback[MAX_PATH], Copied[MAX_PATH], Own[MAX_PATH], BootDir[MAX_PATH];
    UNICODE_STRING SourceRoot, SystemRoot;
    PIMAGE_NT_HEADERS NtHeaders;
    PCWSTR Name;
    PVOID Image;
    DWORD ImageSize;
    BOOLEAN Kept;
    NTSTATUS Status;

    NtHeaders = RtlImageNtHeader(GetModuleHandleW(NULL));
    ok(NtHeaders != NULL, "RtlImageNtHeader failed\n");
    if (!NtHeaders)
        return;
    Name = GetRemovableMediaName(NtHeaders->FileHeader.Machine);
    ok(Name != NULL, "No removable media boot file name for machine 0x%x\n", NtHeaders->FileHeader.Machine);
    if (!Name)
        return;

    GetModuleFileNameW(NULL, Self, MAX_PATH);
    Image = ReadBytes(Self, &ImageSize);
    ok(Image != NULL, "Reading %S failed with %lu\n", Self, GetLastError());
    if (!Image)
        return;

    GetTempPathW(MAX_PATH, Temp);
    StringCchPrintfW(Source, MAX_PATH, L"%sLiberNTEfiSource", Temp);
    StringCchPrintfW(System, MAX_PATH, L"%sLiberNTEfiSystem", Temp);
    RemoveTree(Source);
    RemoveTree(System);
    CreateDirectoryW(Source, NULL);
    CreateDirectoryW(System, NULL);
    StringCchPrintfW(SourceNt, MAX_PATH, L"\\??\\%s\\", Source);
    StringCchPrintfW(SystemNt, MAX_PATH, L"\\??\\%s\\", System);
    RtlInitUnicodeString(&SourceRoot, SourceNt);
    RtlInitUnicodeString(&SystemRoot, SystemNt);

    StringCchPrintfW(BootDir, MAX_PATH, L"%s\\EFI\\BOOT", System);
    StringCchPrintfW(Fallback, MAX_PATH, L"%s\\%s", BootDir, Name);
    StringCchPrintfW(Copied, MAX_PATH, L"%s\\bootmgfw.efi", BootDir);
    StringCchPrintfW(Own, MAX_PATH, L"%s\\EFI\\LiberNT\\Boot\\bootmgfw.efi", System);
    StringCchPrintfW(Manager, MAX_PATH, L"%s\\Windows\\Boot\\EFI\\bootmgfw.efi", Source);

    Kept = TRUE;
    Status = InstallEfiLoaderFiles(&SystemRoot, &SourceRoot, FALSE, &Kept);
    ok_ntstatus(Status, STATUS_SUCCESS);
    ok_int(Kept, FALSE);
    ok(GetFileAttributesW(BootDir) == INVALID_FILE_ATTRIBUTES, "%S was created\n", BootDir);

    MakeDirectories(Source, L"Windows\\Boot\\EFI");
    WriteBytes(Manager, Image, ImageSize);
    Kept = TRUE;
    Status = InstallEfiLoaderFiles(&SystemRoot, &SourceRoot, FALSE, &Kept);
    ok_ntstatus(Status, STATUS_SUCCESS);
    ok_int(Kept, FALSE);
    ok(HasContent(Fallback, Image, ImageSize), "%S is not the boot manager of the source\n", Fallback);
    ok(GetFileAttributesW(Copied) == INVALID_FILE_ATTRIBUTES, "%S was created\n", Copied);

    WriteBytes(Fallback, OtherManager, sizeof(OtherManager));
    Kept = FALSE;
    Status = InstallEfiLoaderFiles(&SystemRoot, &SourceRoot, TRUE, &Kept);
    ok_ntstatus(Status, STATUS_SUCCESS);
    ok_int(Kept, TRUE);
    ok(HasContent(Fallback, OtherManager, sizeof(OtherManager)), "%S was replaced\n", Fallback);

    MakeDirectories(System, L"EFI\\LiberNT\\Boot");
    WriteBytes(Own, OtherManager, sizeof(OtherManager));
    Kept = TRUE;
    Status = InstallEfiLoaderFiles(&SystemRoot, &SourceRoot, TRUE, &Kept);
    ok_ntstatus(Status, STATUS_SUCCESS);
    ok_int(Kept, FALSE);
    ok(HasContent(Fallback, Image, ImageSize), "%S is not the boot manager of the source\n", Fallback);

    WriteBytes(Fallback, OtherManager, sizeof(OtherManager));
    DeleteFileW(Own);
    Kept = TRUE;
    Status = InstallEfiLoaderFiles(&SystemRoot, &SourceRoot, FALSE, &Kept);
    ok_ntstatus(Status, STATUS_SUCCESS);
    ok_int(Kept, FALSE);
    ok(HasContent(Fallback, Image, ImageSize), "%S is not the boot manager of the source\n", Fallback);

    HeapFree(GetProcessHeap(), 0, Image);
    RemoveTree(Source);
    RemoveTree(System);
}
