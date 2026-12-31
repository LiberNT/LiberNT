/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Tests for ProcessDeviceMap
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"

/* Declared by the WDK, not by the NDK the tests build against */
typedef struct _TEST_PROCESS_DEVICEMAP_INFORMATION_EX {
    union {
        struct { HANDLE DirectoryHandle; } Set;
        struct { ULONG DriveMap; UCHAR DriveType[32]; } Query;
    };
    ULONG Flags;
} TEST_PROCESS_DEVICEMAP_INFORMATION_EX;

static
ULONG
SystemDriveIndex(VOID)
{
    WCHAR Buffer[MAX_PATH];

    if (!GetWindowsDirectoryW(Buffer, ARRAYSIZE(Buffer))) return 2;
    return (ULONG)((Buffer[0] | 0x20) - L'a');
}

/* the type of a letter comes from its target alone: nobody is asked whether that is there */
static
VOID
TestLetterTypes(
    _In_ ULONG SystemIndex)
{
    static const struct { PCWSTR Target; ULONG Type; } Cases[] =
    {
        { L"%s",                                                                  DRIVE_FIXED },
        { L"%s\\Windows",                                                         DRIVE_FIXED },
        { L"%s\\no such folder\\at all",                                          DRIVE_FIXED },
        { L"\\Device\\LanmanRedirector",                                          DRIVE_REMOTE },
        { L"\\Device\\LanmanRedirector\\;%c:0000000000012345\\nosuchhost\\data",  DRIVE_REMOTE },
        { L"\\Device\\Mup\\nosuchhost\\data",                                     DRIVE_REMOTE },
        { L"\\??\\UNC\\nosuchhost\\data",                                         DRIVE_REMOTE },
    };
    WCHAR Letter[] = L"A:", Root[] = L"A:\\", System[] = L"A:", Volume[MAX_PATH], Target[MAX_PATH];
    PROCESS_DEVICEMAP_INFORMATION Info;
    ULONG i, Index;
    NTSTATUS Status;

    System[0] = (WCHAR)(L'A' + SystemIndex);
    ok(QueryDosDeviceW(System, Volume, ARRAYSIZE(Volume)) != 0, "QueryDosDeviceW: %lu\n", GetLastError());
    for (Index = 25; Index > 3 && (GetLogicalDrives() & (1UL << Index)); Index--);
    Letter[0] = Root[0] = (WCHAR)(L'A' + Index);

    for (i = 0; i < ARRAYSIZE(Cases); i++)
    {
        if (wcsstr(Cases[i].Target, L"%c"))
            StringCchPrintfW(Target, ARRAYSIZE(Target), Cases[i].Target, Letter[0]);
        else
            StringCchPrintfW(Target, ARRAYSIZE(Target), Cases[i].Target, Volume);
        if (!DefineDosDeviceW(DDD_RAW_TARGET_PATH | DDD_NO_BROADCAST_SYSTEM, Letter, Target))
        {
            ok(FALSE, "%ls: DefineDosDeviceW: %lu\n", Target, GetLastError());
            continue;
        }
        RtlZeroMemory(&Info, sizeof(Info));
        Status = NtQueryInformationProcess(NtCurrentProcess(), ProcessDeviceMap, &Info, sizeof(Info.Query), NULL);
        ok_hex(Status, STATUS_SUCCESS);
        ok((Info.Query.DriveMap & (1UL << Index)) != 0, "%ls: not in the drive map %lx\n", Target, Info.Query.DriveMap);
        ok(Info.Query.DriveType[Index] == Cases[i].Type, "%ls: type %u\n", Target, Info.Query.DriveType[Index]);
        ok((GetLogicalDrives() & (1UL << Index)) != 0, "%ls: not among the logical drives\n", Target);
        ok(GetDriveTypeW(Root) == Cases[i].Type, "%ls: GetDriveTypeW %u\n", Target, GetDriveTypeW(Root));
        ok(DefineDosDeviceW(DDD_RAW_TARGET_PATH | DDD_NO_BROADCAST_SYSTEM | DDD_REMOVE_DEFINITION |
                            DDD_EXACT_MATCH_ON_REMOVE, Letter, Target), "DefineDosDeviceW: %lu\n", GetLastError());
    }

    /* the folder of another letter: its type is left for the caller to work out */
    StringCchPrintfW(Target, ARRAYSIZE(Target), L"%s\\Windows", System);
    ok(DefineDosDeviceW(DDD_NO_BROADCAST_SYSTEM, Letter, Target), "DefineDosDeviceW: %lu\n", GetLastError());
    RtlZeroMemory(&Info, sizeof(Info));
    Status = NtQueryInformationProcess(NtCurrentProcess(), ProcessDeviceMap, &Info, sizeof(Info.Query), NULL);
    ok_hex(Status, STATUS_SUCCESS);
    ok((Info.Query.DriveMap & (1UL << Index)) != 0, "%ls: not in the drive map %lx\n", Target, Info.Query.DriveMap);
    ok(Info.Query.DriveType[Index] == DRIVE_NO_ROOT_DIR, "%ls: type %u\n", Target, Info.Query.DriveType[Index]);
    ok(GetDriveTypeW(Root) == DRIVE_FIXED, "%ls: GetDriveTypeW %u\n", Target, GetDriveTypeW(Root));
    ok(DefineDosDeviceW(DDD_NO_BROADCAST_SYSTEM | DDD_REMOVE_DEFINITION | DDD_EXACT_MATCH_ON_REMOVE, Letter, Target),
       "DefineDosDeviceW: %lu\n", GetLastError());
}

START_TEST(NtProcessDeviceMap)
{
    PROCESS_DEVICEMAP_INFORMATION Info;
    TEST_PROCESS_DEVICEMAP_INFORMATION_EX InfoEx;
    ULONG Index = SystemDriveIndex();
    ULONG Length;
    NTSTATUS Status;

    RtlFillMemory(&Info, sizeof(Info), 0x55);
    Length = 0x55555555;
    Status = NtQueryInformationProcess(NtCurrentProcess(),
                                       ProcessDeviceMap,
                                       &Info,
                                       sizeof(Info.Query),
                                       &Length);
    ok_hex(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status))
    {
        ok_hex(Length, sizeof(Info.Query));
        ok(Index < 32, "system drive index %lu out of range\n", Index);
        if (Index < 32)
        {
            ok((Info.Query.DriveMap & (1UL << Index)) != 0,
               "system drive %lu missing from drive map %lx\n", Index,
               Info.Query.DriveMap);
            ok_int(Info.Query.DriveType[Index], DRIVE_FIXED);
        }
    }

    /* The query takes the base structure or the extended one, nothing else */
    Status = NtQueryInformationProcess(NtCurrentProcess(),
                                       ProcessDeviceMap,
                                       &Info,
                                       sizeof(Info.Query) - 1,
                                       &Length);
    ok_hex(Status, STATUS_INFO_LENGTH_MISMATCH);

    RtlFillMemory(&InfoEx, sizeof(InfoEx), 0x55);
    InfoEx.Flags = 2;
    Status = NtQueryInformationProcess(NtCurrentProcess(),
                                       ProcessDeviceMap,
                                       &InfoEx,
                                       sizeof(InfoEx),
                                       &Length);
    ok_hex(Status, STATUS_INVALID_PARAMETER);

    RtlZeroMemory(&InfoEx, sizeof(InfoEx));
    InfoEx.Flags = 0;
    Status = NtQueryInformationProcess(NtCurrentProcess(),
                                       ProcessDeviceMap,
                                       &InfoEx,
                                       sizeof(InfoEx),
                                       &Length);
    ok_hex(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status) && Index < 32)
    {
        ok((InfoEx.Query.DriveMap & (1UL << Index)) != 0,
           "system drive %lu missing from extended drive map %lx\n", Index,
           InfoEx.Query.DriveMap);
    }

    if (Index < 26) TestLetterTypes(Index);
}
