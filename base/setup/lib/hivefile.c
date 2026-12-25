/*
 * PROJECT:     LiberNT Setup Library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Creation of the hive files of a new installation
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include "filesup.h"
#include "hivefile.h"
#include <hivesecurity.h>

#define NDEBUG
#include <debug.h>

static
NTSTATUS
CreateTemplateKey(
    _In_ PCWSTR HiveName,
    _Out_ PHANDLE KeyHandle)
{
    UNICODE_STRING KeyName = RTL_CONSTANT_STRING(L"\\Registry\\Machine\\SYSTEM\\$$$PROTO.HIV");
    OBJECT_ATTRIBUTES ObjectAttributes;
    PSECURITY_DESCRIPTOR Descriptor;
    NTSTATUS Status;

    Descriptor = !_wcsicmp(HiveName, L"DEFAULT") ? HiveDefaultSecurity : HiveSystemSecurity;
    ASSERT(RtlValidSecurityDescriptor(Descriptor));

    InitializeObjectAttributes(&ObjectAttributes, &KeyName, OBJ_CASE_INSENSITIVE, NULL, NULL);
    Status = NtCreateKey(KeyHandle, KEY_ALL_ACCESS, &ObjectAttributes, 0, NULL, REG_OPTION_NON_VOLATILE, NULL);
    if (!NT_SUCCESS(Status))
        return Status;

    /* TODO: the keys Setup adds to the hive later still get the primary group of the user who runs it */
    Status = NtSetSecurityObject(*KeyHandle,
                                 OWNER_SECURITY_INFORMATION | GROUP_SECURITY_INFORMATION | DACL_SECURITY_INFORMATION,
                                 Descriptor);
    if (!NT_SUCCESS(Status))
    {
        NtDeleteKey(*KeyHandle);
        NtClose(*KeyHandle);
        *KeyHandle = NULL;
    }
    return Status;
}

static
NTSTATUS
SaveTemplateKey(
    _In_ HANDLE KeyHandle,
    _In_ PCWSTR Path)
{
    OBJECT_ATTRIBUTES ObjectAttributes;
    IO_STATUS_BLOCK IoStatusBlock;
    UNICODE_STRING FileName;
    HANDLE FileHandle;
    NTSTATUS Status;

    RtlInitUnicodeString(&FileName, Path);
    InitializeObjectAttributes(&ObjectAttributes, &FileName, OBJ_CASE_INSENSITIVE, NULL, NULL);
    Status = NtCreateFile(&FileHandle,
                          FILE_GENERIC_WRITE,
                          &ObjectAttributes,
                          &IoStatusBlock,
                          NULL,
                          FILE_ATTRIBUTE_NORMAL,
                          0,
                          FILE_OVERWRITE_IF,
                          FILE_SYNCHRONOUS_IO_NONALERT | FILE_NON_DIRECTORY_FILE,
                          NULL,
                          0);
    if (!NT_SUCCESS(Status))
        return Status;

    Status = NtSaveKeyEx(KeyHandle, FileHandle, REG_LATEST_FORMAT);
    NtClose(FileHandle);
    return Status;
}

NTSTATUS
CreateHiveFile(
    _In_ PCUNICODE_STRING NtSystemRoot,
    _In_ PCWSTR HiveName,
    _In_ BOOLEAN Broken)
{
    WCHAR Path[MAX_PATH], OldPath[MAX_PATH];
    HANDLE KeyHandle;
    NTSTATUS Status;

    ASSERT(NtSystemRoot != NULL);
    ASSERT(HiveName != NULL);

    Status = CombinePaths(Path, ARRAYSIZE(Path), 3, NtSystemRoot->Buffer, L"System32\\config", HiveName);
    if (!NT_SUCCESS(Status))
        return Status;

    if (DoesFileExist(NULL, Path))
    {
        Status = RtlStringCchPrintfW(OldPath, ARRAYSIZE(OldPath), L"%s.%s", Path, Broken ? L"brk" : L"old");
        if (!NT_SUCCESS(Status))
            return Status;
        Status = SetupMoveFile(Path, OldPath, MOVEFILE_REPLACE_EXISTING);
        if (!NT_SUCCESS(Status))
        {
            DPRINT1("Keeping the old hive '%S' failed, Status 0x%08lx\n", Path, Status);
            return Status;
        }
    }

    Status = CreateTemplateKey(HiveName, &KeyHandle);
    if (!NT_SUCCESS(Status))
    {
        DPRINT1("Creating the template of hive '%S' failed, Status 0x%08lx\n", HiveName, Status);
        return Status;
    }

    Status = SaveTemplateKey(KeyHandle, Path);
    if (!NT_SUCCESS(Status))
        DPRINT1("Saving hive '%S' failed, Status 0x%08lx\n", Path, Status);

    NtDeleteKey(KeyHandle);
    NtClose(KeyHandle);
    return Status;
}
