/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Tests that one Task Manager is installed and the Start menu offers only it
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>

#define WIN32_NO_STATUS
#define COBJMACROS
#include <windows.h>
#include <setupapi.h>
#include <shlobj.h>
#include <strsafe.h>

typedef struct _TASK_MANAGERS
{
    ULONG Count;
    WCHAR Target[MAX_PATH];
} TASK_MANAGERS;

static BOOL
IsTaskManager(PCWSTR Path)
{
    PCWSTR Name = wcsrchr(Path, L'\\') ? wcsrchr(Path, L'\\') + 1 : Path;

    return !_wcsnicmp(Name, L"taskmgr", 7);
}

static VOID
CountTaskManagerShortcuts(PCWSTR Directory, TASK_MANAGERS *Found)
{
    WCHAR Pattern[MAX_PATH], Path[MAX_PATH], Target[MAX_PATH];
    WIN32_FIND_DATAW Data;
    HANDLE Find;

    if (FAILED(StringCchPrintfW(Pattern, _countof(Pattern), L"%s\\*", Directory)))
        return;
    Find = FindFirstFileW(Pattern, &Data);
    if (Find == INVALID_HANDLE_VALUE)
        return;
    do
    {
        IShellLinkW *Link;
        IPersistFile *File;
        PCWSTR Extension = wcsrchr(Data.cFileName, L'.');

        if (!wcscmp(Data.cFileName, L".") || !wcscmp(Data.cFileName, L"..") ||
            FAILED(StringCchPrintfW(Path, _countof(Path), L"%s\\%s", Directory, Data.cFileName)))
        {
            continue;
        }
        if (Data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
        {
            if (!(Data.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT))
                CountTaskManagerShortcuts(Path, Found);
            continue;
        }
        if (!Extension || _wcsicmp(Extension, L".lnk") ||
            FAILED(CoCreateInstance(&CLSID_ShellLink, NULL, CLSCTX_INPROC_SERVER, &IID_IShellLinkW, (PVOID *)&Link)))
        {
            continue;
        }
        Target[0] = UNICODE_NULL;
        if (SUCCEEDED(IShellLinkW_QueryInterface(Link, &IID_IPersistFile, (PVOID *)&File)))
        {
            if (SUCCEEDED(IPersistFile_Load(File, Path, STGM_READ)) &&
                SUCCEEDED(IShellLinkW_GetPath(Link, Target, _countof(Target), NULL, 0)) &&
                IsTaskManager(Target))
            {
                trace("%ls starts %ls\n", Path, Target);
                Found->Count++;
                StringCchCopyW(Found->Target, _countof(Found->Target), Target);
            }
            IPersistFile_Release(File);
        }
        IShellLinkW_Release(Link);
    } while (FindNextFileW(Find, &Data));
    FindClose(Find);
}

static ULONG
TestInstalledShortcuts(VOID)
{
    static const int Folders[] = { CSIDL_COMMON_PROGRAMS, CSIDL_PROGRAMS };
    TASK_MANAGERS Found = { 0 };
    WCHAR Directory[MAX_PATH], Expected[MAX_PATH];
    ULONG i, Shared = 0;

    ok(SUCCEEDED(CoInitializeEx(NULL, COINIT_APARTMENTTHREADED)), "COM did not start\n");
    for (i = 0; i < _countof(Folders); i++)
    {
        if (SUCCEEDED(SHGetFolderPathW(NULL, Folders[i], NULL, SHGFP_TYPE_CURRENT, Directory)))
            CountTaskManagerShortcuts(Directory, &Found);
        if (Folders[i] == CSIDL_COMMON_PROGRAMS)
            Shared = Found.Count;
    }
    CoUninitialize();

    ok(Found.Count == 1, "the Start menu has %lu Task Manager shortcuts instead of one\n", Found.Count);
    ok(GetSystemDirectoryW(Expected, _countof(Expected)) &&
       SUCCEEDED(StringCchCatW(Expected, _countof(Expected), L"\\taskmgr.exe")),
       "the system directory is unknown\n");
    ok(!_wcsicmp(Found.Target, Expected), "the Task Manager shortcut starts \"%ls\" instead of \"%ls\"\n",
       Found.Target, Expected);

    ok(GetSystemDirectoryW(Expected, _countof(Expected)) &&
       SUCCEEDED(StringCchCatW(Expected, _countof(Expected), L"\\taskmgr11.exe")),
       "the system directory is unknown\n");
    ok(GetFileAttributesW(Expected) == INVALID_FILE_ATTRIBUTES, "a second Task Manager is installed as %ls\n", Expected);
    return Shared;
}

static VOID
TestSetupShortcuts(ULONG Shared)
{
    static const PCWSTR Groups[] =
    {
        L"ProgramShortcuts", L"AccessoriesShortcuts", L"SystemToolsShortcuts",
        L"AccessibilityShortcuts", L"CommunicationsShortcuts"
    };
    HINF Inf = SetupOpenInfFileW(L"shortcuts.inf", NULL, INF_STYLE_WIN4, NULL);
    INFCONTEXT Context;
    WCHAR Command[MAX_PATH];
    ULONG i, Count = 0;
    BOOL More;

    if (Inf == INVALID_HANDLE_VALUE)
    {
        skip("shortcuts.inf is not installed, error %lu\n", GetLastError());
        return;
    }
    ok(Shared == 1, "the shared Start menu has %lu Task Manager shortcuts\n", Shared);
    for (i = 0; i < _countof(Groups); i++)
    {
        INT Folder = -1;

        if (SetupFindFirstLineW(Inf, L"ShortcutFolders", Groups[i], &Context))
            SetupGetIntField(&Context, 1, &Folder);
        ok(Folder == CSIDL_COMMON_PROGRAMS, "%ls uses folder %d instead of Common Programs\n", Groups[i], Folder);
    }
    for (More = SetupFindFirstLineW(Inf, L"SystemToolsShortcuts", NULL, &Context);
         More;
         More = SetupFindNextLine(&Context, &Context))
    {
        if (!SetupGetStringFieldW(&Context, 1, Command, _countof(Command), NULL) || !IsTaskManager(Command))
            continue;
        Count++;
        ok(!_wcsicmp(wcsrchr(Command, L'\\') ? wcsrchr(Command, L'\\') + 1 : Command, L"taskmgr.exe"),
           "setup creates a Task Manager shortcut to %ls\n", Command);
    }
    ok(Count == 1, "setup creates %lu Task Manager shortcuts instead of one\n", Count);
    SetupCloseInfFile(Inf);
}

START_TEST(shortcuts)
{
    ULONG Shared = TestInstalledShortcuts();

    TestSetupShortcuts(Shared);
}
