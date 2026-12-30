/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the version resources of the Visual C++ 14 runtime libraries
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"

static const WCHAR *Runtimes[] =
{
    L"msvcp140.dll", L"msvcp140_1.dll", L"msvcp140_2.dll", L"msvcp140_atomic_wait.dll",
    L"msvcp140_codecvt_ids.dll", L"vcruntime140.dll", L"vcruntime140_1.dll", L"concrt140.dll"
};

static VOID CheckRuntime(PCWSTR Name)
{
    VS_FIXEDFILEINFO *Info = NULL;
    UINT Length = 0;
    DWORD Size, Handle;
    PVOID Data;

    if (SearchPathW(NULL, Name, NULL, 0, NULL, NULL) == 0)
    {
        skip("%ls is not present\n", Name);
        return;
    }

    Size = GetFileVersionInfoSizeW(Name, &Handle);
    ok(Size != 0, "%ls: GetFileVersionInfoSizeW failed with %lu\n", Name, GetLastError());
    if (!Size)
        return;

    Data = HeapAlloc(GetProcessHeap(), 0, Size);
    ok(Data != NULL, "%ls: allocation of %lu bytes failed\n", Name, Size);
    if (!Data)
        return;

    ok(GetFileVersionInfoW(Name, 0, Size, Data), "%ls: GetFileVersionInfoW failed with %lu\n", Name, GetLastError());
    ok(VerQueryValueW(Data, L"\\", (PVOID *)&Info, &Length), "%ls: no fixed file information\n", Name);
    if (Info && Length >= sizeof(*Info))
    {
        ok(HIWORD(Info->dwFileVersionMS) == 14, "%ls: file version major %u\n", Name, HIWORD(Info->dwFileVersionMS));
        ok(LOWORD(Info->dwFileVersionMS) >= 40, "%ls: file version minor %u\n", Name, LOWORD(Info->dwFileVersionMS));
        ok(HIWORD(Info->dwProductVersionMS) == 14, "%ls: product version major %u\n", Name,
           HIWORD(Info->dwProductVersionMS));
    }
    HeapFree(GetProcessHeap(), 0, Data);
}

START_TEST(RedistributableVersion)
{
    ULONG Index;

    for (Index = 0; Index < ARRAYSIZE(Runtimes); Index++)
        CheckRuntime(Runtimes[Index]);
}
