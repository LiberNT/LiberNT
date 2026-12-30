/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that the DOS path conversions return with the PEB lock released
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

static
VOID
CheckPebLock(
    _In_ PCSTR Function,
    _In_ PCWSTR Directory,
    _In_ PCWSTR Name)
{
    PRTL_CRITICAL_SECTION PebLock = NtCurrentPeb()->FastPebLock;
    ULONG Count = 0;

    while (RtlIsCriticalSectionLockedByThread(PebLock))
    {
        RtlReleasePebLock();
        Count++;
    }

    ok(Count == 0, "%s(\"%ls\") in %ls left the PEB lock held %lu time(s)\n", Function, Name, Directory, Count);
}

static
VOID
TestName(
    _In_ PCWSTR Directory,
    _In_ PCWSTR Name)
{
    RTL_RELATIVE_NAME_U RelativeName;
    UNICODE_STRING NtName;
    WIN32_FIND_DATAW FindData;
    PCWSTR PartName;
    NTSTATUS Status;
    HANDLE Handle;

    if (RtlDosPathNameToNtPathName_U(Name, &NtName, &PartName, &RelativeName))
        RtlFreeUnicodeString(&NtName);
    CheckPebLock("RtlDosPathNameToNtPathName_U", Directory, Name);

    Status = RtlDosPathNameToNtPathName_U_WithStatus(Name, &NtName, &PartName, &RelativeName);
    if (NT_SUCCESS(Status))
        RtlFreeUnicodeString(&NtName);
    CheckPebLock("RtlDosPathNameToNtPathName_U_WithStatus", Directory, Name);

    if (RtlDosPathNameToRelativeNtPathName_U(Name, &NtName, &PartName, &RelativeName))
    {
        RtlReleaseRelativeName(&RelativeName);
        RtlFreeUnicodeString(&NtName);
    }
    CheckPebLock("RtlDosPathNameToRelativeNtPathName_U", Directory, Name);

    Handle = FindFirstFileW(Name, &FindData);
    if (Handle != INVALID_HANDLE_VALUE)
        FindClose(Handle);
    CheckPebLock("FindFirstFileW", Directory, Name);
}

START_TEST(RtlDosPathNameToNtPathName_U_PebLock)
{
    static const PCWSTR Names[] = { L".", L".\\", L"file", L".\\file", L"..", L"\\" };
    WCHAR OldDirectory[MAX_PATH], Directories[2][MAX_PATH];
    ULONG Directory, Name, Length;
    BOOL Locked, Result;

    Length = GetCurrentDirectoryW(RTL_NUMBER_OF(OldDirectory), OldDirectory);
    ok(Length != 0 && Length < RTL_NUMBER_OF(OldDirectory), "GetCurrentDirectoryW returned %lu\n", Length);
    if (Length == 0 || Length >= RTL_NUMBER_OF(OldDirectory))
        return;

    Length = GetWindowsDirectoryW(Directories[0], RTL_NUMBER_OF(Directories[0]));
    ok(Length > 3 && Length < RTL_NUMBER_OF(Directories[0]), "GetWindowsDirectoryW returned %lu\n", Length);
    if (Length <= 3 || Length >= RTL_NUMBER_OF(Directories[0]))
        return;
    StringCchCopyNW(Directories[1], RTL_NUMBER_OF(Directories[1]), Directories[0], 3);

    Locked = RtlIsCriticalSectionLockedByThread(NtCurrentPeb()->FastPebLock);
    ok(!Locked, "The PEB lock is held before the test\n");
    if (Locked)
        return;

    for (Directory = 0; Directory < RTL_NUMBER_OF(Directories); Directory++)
    {
        Result = SetCurrentDirectoryW(Directories[Directory]);
        ok(Result, "SetCurrentDirectoryW(%ls) failed with %lu\n", Directories[Directory], GetLastError());
        if (!Result)
            continue;
        for (Name = 0; Name < RTL_NUMBER_OF(Names); Name++)
            TestName(Directories[Directory], Names[Name]);
    }

    ok(SetCurrentDirectoryW(OldDirectory), "SetCurrentDirectoryW failed with %lu\n", GetLastError());
}
