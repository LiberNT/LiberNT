/*
 * PROJECT:     LiberNT Setup unit tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Wine Mono installed by Setup carries the Windows Runtime contracts
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <pkgqueue.h>

#include "libernt.h"
#include "oobe.h"

static const PCWSTR Installed[] =
{
    L"mscorlib.dll",
    L"Facades\\System.Runtime.WindowsRuntime.dll",
    L"Facades\\Windows.Foundation.FoundationContract.dll",
    L"Facades\\Windows.Foundation.UniversalApiContract.dll",
};

static BOOL
CachePackage(
    _In_ const OOBE_APP* App)
{
    WCHAR Source[MAX_PATH], Path[MAX_PATH];
    PWSTR Slash;

    GetModuleFileNameW(NULL, Source, ARRAYSIZE(Source));
    Slash = wcsrchr(Source, L'\\');
    if (!Slash)
        return FALSE;
    StringCchCopyW(Slash + 1, ARRAYSIZE(Source) - (Slash + 1 - Source), App->File);
    if (GetFileAttributesW(Source) == INVALID_FILE_ATTRIBUTES)
        return FALSE;

    if (PkgqCachePath(App->Url, App->File, Path, ARRAYSIZE(Path)) != ERROR_SUCCESS)
        return FALSE;
    ok(CopyFileW(Source, Path, FALSE), "CopyFileW failed, error %lu\n", GetLastError());
    ok(PkgqCacheCommit(Path) == ERROR_SUCCESS, "PkgqCacheCommit failed\n");
    return TRUE;
}

START_TEST(MonoInstall)
{
    POOBE_APP Apps, App = NULL;
    WCHAR Path[MAX_PATH];
    ULONG Count, i;
    DWORD Error;

    ProcessHeap = GetProcessHeap();
    Count = LoadOobeApps(&Apps, TRUE);
    for (i = 0; i < Count; i++)
    {
        Apps[i].Selected = FALSE;
        if (!App && wcsncmp(Apps[i].Section, L"WineMono.", 9) == 0)
            App = &Apps[i];
    }

    if (!App || App->Present || !CachePackage(App))
    {
        skip("Wine Mono is not offered, already installed, or its package is not next to the test\n");
    }
    else
    {
        App->Selected = TRUE;
        Error = InstallOobeApps(Apps, Count, FALSE, NULL);
        ok(Error == ERROR_SUCCESS, "InstallOobeApps returned %lu\n", Error);
        ok(App->Result == ERROR_SUCCESS, "Wine Mono was not installed: %lu\n", App->Result);
        for (i = 0; i < ARRAYSIZE(Installed); i++)
        {
            GetSystemWindowsDirectoryW(Path, ARRAYSIZE(Path));
            StringCchCatW(Path, ARRAYSIZE(Path), L"\\mono\\mono-2.0\\lib\\mono\\4.5\\");
            StringCchCatW(Path, ARRAYSIZE(Path), Installed[i]);
            ok(GetFileAttributesW(Path) != INVALID_FILE_ATTRIBUTES, "%S is missing\n", Installed[i]);
        }
    }

    if (Count)
        HeapFree(ProcessHeap, 0, Apps);
}
