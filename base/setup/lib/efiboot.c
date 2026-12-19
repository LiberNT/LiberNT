/*
 * PROJECT:     LiberNT Setup Library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     UEFI boot files of the system partition
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"

#include "filesup.h"
#include "efiboot.h"

#define NDEBUG
#include <debug.h>

static
BOOLEAN
AreFilesIdentical(
    _In_ PCWSTR FirstPath,
    _In_ PCWSTR SecondPath)
{
    HANDLE FirstFile, FirstSection, SecondFile, SecondSection;
    PVOID FirstBase, SecondBase;
    ULONG FirstSize, SecondSize;
    BOOLEAN Identical = FALSE;

    if (!NT_SUCCESS(OpenAndMapFile(NULL, FirstPath, &FirstFile, &FirstSize, &FirstSection, &FirstBase, FALSE)))
        return FALSE;

    if (NT_SUCCESS(OpenAndMapFile(NULL, SecondPath, &SecondFile, &SecondSize, &SecondSection, &SecondBase, FALSE)))
    {
        Identical = (FirstSize == SecondSize) && RtlEqualMemory(FirstBase, SecondBase, FirstSize);
        UnMapAndCloseFile(SecondFile, SecondSection, SecondBase);
    }

    UnMapAndCloseFile(FirstFile, FirstSection, FirstBase);
    return Identical;
}

VOID
GetEfiBootManagerSource(
    _In_ PCUNICODE_STRING SourceRootPath,
    _Out_writes_(Chars) PWSTR Path,
    _In_ SIZE_T Chars)
{
    ASSERT(SourceRootPath->Buffer);
    ASSERT(Chars != 0);

    CombinePaths(Path, Chars, 2, SourceRootPath->Buffer, EFI_BOOT_SOURCE_MANAGER);
}

static
PCWSTR
GetEfiRemovableMediaFileName(
    _In_ PCWSTR BootManagerPath)
{
    HANDLE File, Section;
    PVOID Base;
    ULONG Size;
    PIMAGE_NT_HEADERS NtHeaders;
    USHORT Machine = IMAGE_FILE_MACHINE_UNKNOWN;

    if (!NT_SUCCESS(OpenAndMapFile(NULL, BootManagerPath, &File, &Size, &Section, &Base, FALSE)))
        return NULL;

    if (NT_SUCCESS(RtlImageNtHeaderEx(0, Base, Size, &NtHeaders)))
        Machine = NtHeaders->FileHeader.Machine;
    UnMapAndCloseFile(File, Section, Base);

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
        case IMAGE_FILE_MACHINE_RISCV64:
            return L"bootriscv64.efi";
    }

    DPRINT1("%S is not a UEFI image of a known machine (0x%04x)\n", BootManagerPath, Machine);
    return NULL;
}

/* The boot loader loads these where the firmware has no network support of its own */
static
NTSTATUS
InstallEfiNetworkDrivers(
    _In_ PCUNICODE_STRING SourceRootPath,
    _In_ PCWSTR BootDirectory)
{
    union
    {
        FILE_DIRECTORY_INFORMATION Info;
        UCHAR Buffer[FIELD_OFFSET(FILE_DIRECTORY_INFORMATION, FileName) + MAX_PATH * sizeof(WCHAR)];
    } Entry;
    WCHAR SrcDir[MAX_PATH], DstDir[MAX_PATH];
    WCHAR SrcPath[MAX_PATH], DstPath[MAX_PATH];
    WCHAR FileName[MAX_PATH];
    OBJECT_ATTRIBUTES ObjectAttributes;
    IO_STATUS_BLOCK IoStatusBlock;
    UNICODE_STRING Name;
    HANDLE Directory;
    BOOLEAN Restart = TRUE;
    NTSTATUS Status;

    CombinePaths(SrcDir, ARRAYSIZE(SrcDir), 2, SourceRootPath->Buffer, EFI_BOOT_SOURCE_DRIVERS);
    CombinePaths(DstDir, ARRAYSIZE(DstDir), 2, BootDirectory, L"drivers");

    RtlInitUnicodeString(&Name, SrcDir);
    InitializeObjectAttributes(&ObjectAttributes, &Name, OBJ_CASE_INSENSITIVE, NULL, NULL);
    Status = NtOpenFile(&Directory,
                        FILE_LIST_DIRECTORY | SYNCHRONIZE,
                        &ObjectAttributes,
                        &IoStatusBlock,
                        FILE_SHARE_READ | FILE_SHARE_WRITE,
                        FILE_DIRECTORY_FILE | FILE_SYNCHRONOUS_IO_NONALERT);
    if (Status == STATUS_OBJECT_NAME_NOT_FOUND || Status == STATUS_OBJECT_PATH_NOT_FOUND)
        return STATUS_SUCCESS;
    if (!NT_SUCCESS(Status))
        return Status;

    Status = SetupCreateDirectory(DstDir);
    while (NT_SUCCESS(Status))
    {
        Status = NtQueryDirectoryFile(Directory, NULL, NULL, NULL, &IoStatusBlock, &Entry, sizeof(Entry),
                                      FileDirectoryInformation, TRUE, NULL, Restart);
        if (Status == STATUS_NO_MORE_FILES)
        {
            Status = STATUS_SUCCESS;
            break;
        }
        Restart = FALSE;
        if (!NT_SUCCESS(Status) || (Entry.Info.FileAttributes & FILE_ATTRIBUTE_DIRECTORY))
            continue;

        Status = RtlStringCchCopyNW(FileName, ARRAYSIZE(FileName), Entry.Info.FileName,
                                    Entry.Info.FileNameLength / sizeof(WCHAR));
        if (!NT_SUCCESS(Status))
            break;

        CombinePaths(SrcPath, ARRAYSIZE(SrcPath), 2, SrcDir, FileName);
        CombinePaths(DstPath, ARRAYSIZE(DstPath), 2, DstDir, FileName);
        DPRINT1("Copy: %S ==> %S\n", SrcPath, DstPath);
        Status = SetupCopyFile(SrcPath, DstPath, FALSE);
    }

    NtClose(Directory);
    return Status;
}

NTSTATUS
NTAPI
InstallEfiLoaderFiles(
    _In_ PCUNICODE_STRING SystemRootPath,
    _In_ PCUNICODE_STRING SourceRootPath,
    _In_ BOOLEAN KeepForeignFiles,
    _Out_opt_ PBOOLEAN ForeignFilesKept)
{
    NTSTATUS Status;
    PCWSTR FileName;
    WCHAR SrcPath[MAX_PATH];
    WCHAR DstDir[MAX_PATH];
    WCHAR DstPath[MAX_PATH];
    WCHAR OwnManagerPath[MAX_PATH];

    ASSERT(SystemRootPath->Buffer);
    ASSERT(SourceRootPath->Buffer);

    if (ForeignFilesKept)
        *ForeignFilesKept = FALSE;

    GetEfiBootManagerSource(SourceRootPath, SrcPath, ARRAYSIZE(SrcPath));
    if (!DoesFileExist(NULL, SrcPath))
        return STATUS_SUCCESS;

    FileName = GetEfiRemovableMediaFileName(SrcPath);
    if (!FileName)
        return STATUS_INVALID_IMAGE_FORMAT;

    CombinePaths(DstDir, ARRAYSIZE(DstDir), 2, SystemRootPath->Buffer, L"EFI\\BOOT");
    CombinePaths(DstPath, ARRAYSIZE(DstPath), 2, DstDir, FileName);
    CombinePaths(OwnManagerPath, ARRAYSIZE(OwnManagerPath), 2, SystemRootPath->Buffer, &EFI_BOOT_MANAGER_FILE[1]);

    if (KeepForeignFiles &&
        DoesFileExist(NULL, DstPath) &&
        !AreFilesIdentical(DstPath, OwnManagerPath))
    {
        DPRINT1("Keep %S, which belongs to another operating system\n", DstPath);
        if (ForeignFilesKept)
            *ForeignFilesKept = TRUE;
        return STATUS_SUCCESS;
    }

    Status = SetupCreateDirectory(DstDir);
    if (!NT_SUCCESS(Status))
        return Status;

    DPRINT1("Copy: %S ==> %S\n", SrcPath, DstPath);
    Status = SetupCopyFile(SrcPath, DstPath, FALSE);
    if (!NT_SUCCESS(Status))
        return Status;

    return InstallEfiNetworkDrivers(SourceRootPath, DstDir);
}
