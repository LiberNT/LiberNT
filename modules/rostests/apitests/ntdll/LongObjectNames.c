/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Paths close to the longest string, through drive letters and through symbolic links
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define LONGEST_NAME 32766
#define LONGEST_REPARSED 32760
#define FOLDER_LENGTH 200

static WCHAR LongName[LONGEST_NAME + 1];
static HANDLE Folders[LONGEST_NAME / FOLDER_LENGTH + 1];

static
VOID
InitName(
    _Out_ POBJECT_ATTRIBUTES ObjectAttributes,
    _Out_ PUNICODE_STRING String,
    _In_opt_ HANDLE Root,
    _In_ PCWSTR Name,
    _In_ ULONG Length)
{
    String->Buffer = (PWSTR)Name;
    String->Length = (USHORT)(Length * sizeof(WCHAR));
    String->MaximumLength = String->Length;
    InitializeObjectAttributes(ObjectAttributes, String, OBJ_CASE_INSENSITIVE, Root, NULL);
}

static
NTSTATUS
OpenFileName(
    _Out_ PHANDLE Handle,
    _In_opt_ HANDLE Root,
    _In_ PCWSTR Name,
    _In_ ULONG Length,
    _In_ ACCESS_MASK Access,
    _In_ ULONG Disposition,
    _In_ ULONG Options)
{
    OBJECT_ATTRIBUTES ObjectAttributes;
    IO_STATUS_BLOCK IoStatus;
    UNICODE_STRING String;

    InitName(&ObjectAttributes, &String, Root, Name, Length);
    return NtCreateFile(Handle,
                        SYNCHRONIZE | FILE_READ_ATTRIBUTES | Access,
                        &ObjectAttributes,
                        &IoStatus,
                        NULL,
                        0,
                        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                        Disposition,
                        Options | FILE_SYNCHRONOUS_IO_NONALERT,
                        NULL,
                        0);
}

static
NTSTATUS
OpenLongName(
    _In_ PCWSTR Prefix,
    _In_ ULONG Length)
{
    ULONG Used = (ULONG)wcslen(Prefix);
    NTSTATUS Status;
    HANDLE Handle;

    RtlCopyMemory(LongName, Prefix, Used * sizeof(WCHAR));
    for (; Used < Length; Used++) LongName[Used] = L'x';

    Status = OpenFileName(&Handle, NULL, LongName, Used, 0, FILE_OPEN, 0);
    if (NT_SUCCESS(Status)) NtClose(Handle);
    return Status;
}

static
NTSTATUS
CreateLink(
    _Out_ PHANDLE Handle,
    _In_opt_ HANDLE Root,
    _In_ PCWSTR Name,
    _In_ PCWSTR Target)
{
    OBJECT_ATTRIBUTES ObjectAttributes;
    UNICODE_STRING String, TargetString;

    InitName(&ObjectAttributes, &String, Root, Name, (ULONG)wcslen(Name));
    RtlInitUnicodeString(&TargetString, Target);
    return NtCreateSymbolicLinkObject(Handle, SYMBOLIC_LINK_ALL_ACCESS, &ObjectAttributes, &TargetString);
}

static
VOID
DeleteFileHandle(
    _In_ HANDLE Handle)
{
    FILE_DISPOSITION_INFORMATION Disposition = { TRUE };
    IO_STATUS_BLOCK IoStatus;

    ok_ntstatus(NtSetInformationFile(Handle, &IoStatus, &Disposition, sizeof(Disposition), FileDispositionInformation), STATUS_SUCCESS);
    NtClose(Handle);
}

/* The folders are made one below the other from open handles, so only the last opens use long names */
static
VOID
TestDeepFolders(
    _In_ WCHAR Drive)
{
    static const ULONG Lengths[] = { LONGEST_NAME - 40, LONGEST_NAME - 20, LONGEST_NAME - 12, LONGEST_NAME - 1, LONGEST_NAME };
    HANDLE File, Again;
    ULONG Used, Index, Depth;
    NTSTATUS Status;

    Used = (ULONG)swprintf(LongName, RTL_NUMBER_OF(LongName), L"\\??\\%lc:\\LntLongObjectNames", Drive);
    Status = OpenFileName(&Folders[0], NULL, LongName, Used, DELETE, FILE_CREATE, FILE_DIRECTORY_FILE);
    ok_ntstatus(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status)) return;

    for (Depth = 0; Used + FOLDER_LENGTH + 1 < LONGEST_NAME - 50; Depth++)
    {
        LongName[Used++] = OBJ_NAME_PATH_SEPARATOR;
        for (Index = 0; Index < FOLDER_LENGTH; Index++) LongName[Used + Index] = L'a';
        Status = OpenFileName(&Folders[Depth + 1], Folders[Depth], &LongName[Used], FOLDER_LENGTH, DELETE, FILE_CREATE, FILE_DIRECTORY_FILE);
        if (!NT_SUCCESS(Status)) break;
        Used += FOLDER_LENGTH;
    }

    ok_ntstatus(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status))
    {
        LongName[Used++] = OBJ_NAME_PATH_SEPARATOR;
        for (Index = Used; Index < LONGEST_NAME; Index++) LongName[Index] = L'b';

        for (Index = 0; Index < RTL_NUMBER_OF(Lengths); Index++)
        {
            Status = OpenFileName(&File, Folders[Depth], &LongName[Used], Lengths[Index] - Used, DELETE, FILE_CREATE, 0);
            ok(Status == STATUS_SUCCESS, "%lu: create below the folder 0x%08lx\n", Lengths[Index], Status);
            if (!NT_SUCCESS(Status)) continue;

            Status = OpenFileName(&Again, NULL, LongName, Lengths[Index], 0, FILE_OPEN, 0);
            ok(Status == STATUS_SUCCESS, "%lu: open by the whole name 0x%08lx\n", Lengths[Index], Status);
            if (NT_SUCCESS(Status)) NtClose(Again);
            DeleteFileHandle(File);
        }
    }

    do
    {
        DeleteFileHandle(Folders[Depth]);
    } while (Depth-- != 0);
}

/* \Device\Null opens whatever follows its name */
static
VOID
TestOwnLinks(
    _In_ WCHAR Letter)
{
    WCHAR Link[] = L"\\??\\Q:", Below[] = L"\\??\\Q:\\";
    NTSTATUS Status;
    HANDLE Handle;

    Link[4] = Below[4] = Letter;
    Status = CreateLink(&Handle, NULL, Link, L"\\Device\\Null");
    ok_ntstatus(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status))
    {
        ok_ntstatus(OpenLongName(Below, LONGEST_REPARSED - 6), STATUS_SUCCESS);
        ok_ntstatus(OpenLongName(Below, LONGEST_REPARSED - 5), STATUS_NAME_TOO_LONG);
        ok_ntstatus(OpenLongName(Below, LONGEST_NAME), STATUS_NAME_TOO_LONG);
        NtClose(Handle);
    }

    Status = CreateLink(&Handle, NULL, L"\\BaseNamedObjects\\LntLongNames", L"\\Device\\Null");
    ok_ntstatus(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status))
    {
        ok_ntstatus(OpenLongName(L"\\BaseNamedObjects\\LntLongNames\\", LONGEST_NAME), STATUS_SUCCESS);
        NtClose(Handle);
    }

    Status = CreateLink(&Handle, NULL, L"\\??\\LntDrive", L"\\Device\\Null");
    ok_ntstatus(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status))
    {
        ok_ntstatus(OpenLongName(L"\\??\\LntDrive\\", LONGEST_REPARSED), STATUS_SUCCESS);
        ok_ntstatus(OpenLongName(L"\\??\\LntDrive\\", LONGEST_REPARSED + 1), STATUS_NAME_TOO_LONG);
        NtClose(Handle);
    }
}

/* A process with a device map of its own reaches the drives it does not define itself */
static
VOID
TestPrivateDeviceMap(
    _In_ WCHAR Drive)
{
    WCHAR Below[] = L"\\??\\C:\\", Folder[] = L"\\??\\C:\\Windows", Name[] = L"C:";
    OBJECT_ATTRIBUTES ObjectAttributes;
    HANDLE Directory, Handle;
    UNICODE_STRING String;
    NTSTATUS Status;

    Below[4] = Folder[4] = Name[0] = Drive;
    InitializeObjectAttributes(&ObjectAttributes, NULL, 0, NULL, NULL);
    Status = NtCreateDirectoryObject(&Directory, DIRECTORY_ALL_ACCESS, &ObjectAttributes);
    ok_ntstatus(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status)) return;

    Status = NtSetInformationProcess(NtCurrentProcess(), ProcessDeviceMap, &Directory, sizeof(Directory));
    ok_ntstatus(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status))
    {
        ok_ntstatus(OpenLongName(Folder, 0), STATUS_SUCCESS);
        Status = OpenLongName(Below, LONGEST_NAME);
        ok(Status != STATUS_NAME_TOO_LONG, "Drive of the system: 0x%08lx\n", Status);

        ok_ntstatus(CreateLink(&Handle, Directory, Name, L"\\Device\\Null"), STATUS_SUCCESS);
        ok_ntstatus(OpenLongName(Below, LONGEST_REPARSED - 6), STATUS_SUCCESS);
        ok_ntstatus(OpenLongName(Below, LONGEST_REPARSED - 5), STATUS_NAME_TOO_LONG);
        NtClose(Handle);

        ok_ntstatus(OpenLongName(Folder, 0), STATUS_SUCCESS);

        /* Something else under the name of a drive does not hide it */
        InitName(&ObjectAttributes, &String, Directory, Name, 2);
        ok_ntstatus(NtCreateDirectoryObject(&Handle, DIRECTORY_ALL_ACCESS, &ObjectAttributes), STATUS_SUCCESS);
        ok_ntstatus(OpenLongName(Folder, 0), STATUS_SUCCESS);
        NtClose(Handle);
    }

    NtClose(Directory);
}

START_TEST(LongObjectNames)
{
    WCHAR Drive, Letter, Root[] = L"Z:\\";

    Drive = SharedUserData->NtSystemRoot[0];
    for (Letter = L'Z'; Letter > L'D'; Letter--)
    {
        Root[0] = Letter;
        if (GetDriveTypeW(Root) == DRIVE_NO_ROOT_DIR) break;
    }

    TestDeepFolders(Drive);
    TestOwnLinks(Letter);
    TestPrivateDeviceMap(Drive);
}
