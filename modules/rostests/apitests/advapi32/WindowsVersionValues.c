/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Test the version numbers the registry gives under Windows NT\CurrentVersion
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"

#include <winver.h>

#define CURRENT_VERSION_KEY L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion"

static
VOID
TestView(
    _In_ REGSAM View,
    _In_ PCSTR ViewName,
    _In_ ULONG Major,
    _In_ ULONG Minor,
    _In_ ULONG Revision,
    _Out_writes_(EditionCount) PWSTR Edition,
    _In_ DWORD EditionCount)
{
    WCHAR Text[16];
    DWORD Type, Data, Size;
    HKEY Key;
    LONG Error;

    Edition[0] = UNICODE_NULL;
    Error = RegOpenKeyExW(HKEY_LOCAL_MACHINE, CURRENT_VERSION_KEY, 0, KEY_QUERY_VALUE | View, &Key);
    ok(Error == ERROR_SUCCESS, "%s: RegOpenKeyExW returned %ld\n", ViewName, Error);
    if (Error != ERROR_SUCCESS)
        return;

    Data = MAXDWORD;
    Size = sizeof(Data);
    Error = RegQueryValueExW(Key, L"CurrentMajorVersionNumber", NULL, &Type, (PBYTE)&Data, &Size);
    ok(Error == ERROR_SUCCESS, "%s: CurrentMajorVersionNumber returned %ld\n", ViewName, Error);
    ok(Type == REG_DWORD && Size == sizeof(DWORD), "%s: CurrentMajorVersionNumber type %lu size %lu\n",
       ViewName, Type, Size);
    ok(Data == Major, "%s: CurrentMajorVersionNumber is %lu, expected %lu\n", ViewName, Data, Major);

    Data = MAXDWORD;
    Size = sizeof(Data);
    Error = RegQueryValueExW(Key, L"CurrentMinorVersionNumber", NULL, &Type, (PBYTE)&Data, &Size);
    ok(Error == ERROR_SUCCESS, "%s: CurrentMinorVersionNumber returned %ld\n", ViewName, Error);
    ok(Type == REG_DWORD && Size == sizeof(DWORD), "%s: CurrentMinorVersionNumber type %lu size %lu\n",
       ViewName, Type, Size);
    ok(Data == Minor, "%s: CurrentMinorVersionNumber is %lu, expected %lu\n", ViewName, Data, Minor);

    Type = REG_NONE;
    Data = MAXDWORD;
    Size = sizeof(Data);
    Error = RegQueryValueExW(Key, L"UBR", NULL, &Type, (PBYTE)&Data, &Size);
    ok(Error == ERROR_SUCCESS, "%s: UBR returned %ld\n", ViewName, Error);
    ok(Type == REG_DWORD && Size == sizeof(DWORD), "%s: UBR type %lu size %lu\n", ViewName, Type, Size);
    ok(Data == Revision, "%s: UBR is %lu, expected the kernel revision %lu\n", ViewName, Data, Revision);

    Type = REG_NONE;
    Text[0] = UNICODE_NULL;
    Size = sizeof(Text) - sizeof(WCHAR);
    Error = RegQueryValueExW(Key, L"CurrentVersion", NULL, &Type, (PBYTE)Text, &Size);
    ok(Error == ERROR_SUCCESS, "%s: CurrentVersion returned %ld\n", ViewName, Error);
    ok(Type == REG_SZ, "%s: CurrentVersion type %lu\n", ViewName, Type);
    Text[min(Size / sizeof(WCHAR), ARRAYSIZE(Text) - 1)] = UNICODE_NULL;
    ok(!wcscmp(Text, L"6.3"), "%s: CurrentVersion is %s\n", ViewName, wine_dbgstr_w(Text));

    Size = EditionCount * sizeof(WCHAR);
    Error = RegQueryValueExW(Key, L"EditionID", NULL, &Type, (PBYTE)Edition, &Size);
    ok(Error == ERROR_SUCCESS, "%s: EditionID returned %ld\n", ViewName, Error);
    if (Error == ERROR_SUCCESS)
    {
        ok(Type == REG_SZ, "%s: EditionID type %lu\n", ViewName, Type);
        ok(Size >= 2 * sizeof(WCHAR) && Size % sizeof(WCHAR) == 0 && Edition[Size / sizeof(WCHAR) - 1] == UNICODE_NULL,
           "%s: EditionID size %lu\n", ViewName, Size);
        ok(Edition[0] != UNICODE_NULL, "%s: EditionID is empty\n", ViewName);
    }
    else
    {
        Edition[0] = UNICODE_NULL;
    }

    RegCloseKey(Key);
}

static
ULONG
GetKernelRevision(VOID)
{
    VS_FIXEDFILEINFO *Info;
    WCHAR Path[MAX_PATH];
    BOOL Wow64, Success;
    ULONG Revision = MAXULONG;
    DWORD Size, Handle;
    PVOID Block;
    UINT Length;

    Success = IsWow64Process(GetCurrentProcess(), &Wow64);
    ok(Success, "IsWow64Process failed, error %lu\n", GetLastError());
    if (!Success)
        return MAXULONG;

    Size = Wow64 ? GetWindowsDirectoryW(Path, ARRAYSIZE(Path)) : GetSystemDirectoryW(Path, ARRAYSIZE(Path));
    ok(Size != 0 && Size < ARRAYSIZE(Path), "System path length is %lu\n", Size);
    if (Size == 0 || Size >= ARRAYSIZE(Path))
        return MAXULONG;

    if (FAILED(StringCchCatW(Path, ARRAYSIZE(Path), Wow64 ? L"\\Sysnative\\ntoskrnl.exe" : L"\\ntoskrnl.exe")))
    {
        ok(FALSE, "The kernel image path is too long\n");
        return MAXULONG;
    }

    Size = GetFileVersionInfoSizeW(Path, &Handle);
    ok(Size != 0, "GetFileVersionInfoSizeW failed, error %lu\n", GetLastError());
    Block = Size ? HeapAlloc(GetProcessHeap(), 0, Size) : NULL;
    if (Block && GetFileVersionInfoW(Path, 0, Size, Block) &&
        VerQueryValueW(Block, L"\\", (PVOID *)&Info, &Length) && Length >= sizeof(*Info))
    {
        Revision = LOWORD(Info->dwFileVersionLS);
    }
    ok(Revision != MAXULONG, "The kernel image has no file version\n");
    HeapFree(GetProcessHeap(), 0, Block);
    return Revision;
}

START_TEST(WindowsVersionValues)
{
    RTL_OSVERSIONINFOW Version = { sizeof(Version) };
    WCHAR NativeEdition[64], Wow64Edition[64];
    NTSTATUS Status;
    ULONG Revision;

    Status = RtlGetVersion(&Version);
    ok(Status == STATUS_SUCCESS, "RtlGetVersion returned 0x%08lx\n", Status);
    if (Status != STATUS_SUCCESS)
        return;

    Revision = GetKernelRevision();
    TestView(KEY_WOW64_64KEY, "native", Version.dwMajorVersion, Version.dwMinorVersion, Revision,
             NativeEdition, ARRAYSIZE(NativeEdition));
    TestView(KEY_WOW64_32KEY, "32-bit", Version.dwMajorVersion, Version.dwMinorVersion, Revision,
             Wow64Edition, ARRAYSIZE(Wow64Edition));
    ok(!wcscmp(NativeEdition, Wow64Edition), "EditionID is %s natively and %s in the 32-bit view\n",
       wine_dbgstr_w(NativeEdition), wine_dbgstr_w(Wow64Edition));
}
