/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test ShellExecuteExW with shortcuts to programs of this computer
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "shelltest.h"
#include <shellutils.h>

/* a shortcut of this computer to something of this computer has nothing to wait for */
static BOOL CreateLocalLink(PCWSTR Path, PCWSTR Target, PCWSTR Parameters)
{
    CComPtr<IShellLinkW> Link;
    CComPtr<IPersistFile> File;

    return SUCCEEDED(CoCreateInstance(CLSID_ShellLink, NULL, CLSCTX_INPROC_SERVER, IID_PPV_ARG(IShellLinkW, &Link))) &&
           SUCCEEDED(Link->SetPath(Target)) && SUCCEEDED(Link->SetArguments(Parameters)) &&
           SUCCEEDED(Link->QueryInterface(IID_PPV_ARG(IPersistFile, &File))) && SUCCEEDED(File->Save(Path, TRUE));
}

static BOOL Execute(PCWSTR File, PCWSTR Verb, ULONG Mask, DWORD *Error)
{
    SHELLEXECUTEINFOW Info = { sizeof(Info), Mask | SEE_MASK_FLAG_NO_UI };
    BOOL Done;

    Info.lpFile = File;
    Info.lpVerb = Verb;
    SetLastError(0xdeadbeef);
    Done = ShellExecuteExW(&Info);
    *Error = Done ? ERROR_SUCCESS : GetLastError();
    return Done;
}

static void TestLocalLinks(void)
{
    static const struct { PCWSTR Target, Verb; BOOL Exists; } Cases[] =
    {
        { L"cmd.exe", NULL, TRUE },
        { L"cmd.exe", L"open", TRUE },
        { L"cmd.exe", L"runas", TRUE },
        { L"lntnowhere\\lntnothing.exe", NULL, FALSE },
        { L"lntnowhere\\lntnothing.exe", L"runas", FALSE },
        { L"cmd.exe", L"lntnoverb", FALSE },
    };
    WCHAR Link[MAX_PATH], Target[MAX_PATH];
    DWORD Direct, Error;
    BOOL Done;
    UINT i;

    GetTempPathW(_countof(Link), Link);
    PathAppendW(Link, L"lntlocal.lnk");
    for (i = 0; i < _countof(Cases); i++)
    {
        if (Cases[i].Verb && !wcscmp(Cases[i].Verb, L"runas") && !IsUserAnAdmin())
        {
            skip("%u: Windows would ask the user\n", i);
            continue;
        }
        GetSystemDirectoryW(Target, _countof(Target));
        PathAppendW(Target, Cases[i].Target);
        if (!CreateLocalLink(Link, Target, L"/c exit"))
        {
            ok(FALSE, "%u: The shortcut could not be created\n", i);
            continue;
        }
        Done = Execute(Link, Cases[i].Verb, SEE_MASK_NOASYNC, &Direct);
        ok(Done == Cases[i].Exists, "%u: ShellExecuteExW returned %d, error %lu\n", i, Done, Direct);
        if (!Cases[i].Exists)
            continue;
        Done = Execute(Link, Cases[i].Verb, SEE_MASK_ASYNCOK, &Error);
        ok(Done, "%u: With SEE_MASK_ASYNCOK ShellExecuteExW returned error %lu\n", i, Error);
    }
    DeleteFileW(Link);
}

START_TEST(ShellExecuteLocal)
{
    CCoInit Init;

    TestLocalLinks();
}
