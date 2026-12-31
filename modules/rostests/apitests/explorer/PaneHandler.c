/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that the preview pane gives a file of this computer to its handler itself, at once and only once
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#define WIN32_NO_STATUS
#include <windows.h>
#include <shellapi.h>
#include <winnetwk.h>
#include <strsafe.h>
#include "folderkeys.h"
#include "panehandler.h"

#define FOLDER_NAME L"lntpanehandler"
#define SHARE_NAME L"lntpanehandlershare"
#define HANDLER_KEY L"Software\\Classes\\CLSID\\" PANE_HANDLER_CLSID

/* the list shows them in this order */
static const struct { int Kind; PCWSTR File, Extension; } Cases[] =
{
    { PANE_FILE, L"1.lntpanefile", L".lntpanefile" },
    { PANE_ITEM, L"2.lntpaneitem", L".lntpaneitem" },
    { PANE_STREAM, L"3.lntpanestream", L".lntpanestream" },
};

static PANE_HANDLER_DATA *Data;

static LSTATUS SetText(PCWSTR Key, PCWSTR Name, PCWSTR Text)
{
    return RegSetKeyValueW(HKEY_LOCAL_MACHINE, Key, Name, REG_SZ, Text, (lstrlenW(Text) + 1) * sizeof(WCHAR));
}

static BOOL Register(PCWSTR Module)
{
    WCHAR Key[160], Clsid[64];
    BOOL Done = TRUE;
    UINT i;

    for (i = 0; i < ARRAYSIZE(Cases); i++)
    {
        StringCchPrintfW(Key, ARRAYSIZE(Key), HANDLER_KEY L"\\InprocServer32", Cases[i].Kind);
        Done = Done && SetText(Key, NULL, Module) == ERROR_SUCCESS && SetText(Key, L"ThreadingModel", L"Apartment") == ERROR_SUCCESS;
        StringCchPrintfW(Clsid, ARRAYSIZE(Clsid), PANE_HANDLER_CLSID, Cases[i].Kind);
        StringCchPrintfW(Key, ARRAYSIZE(Key), L"Software\\Classes\\%s\\shellex\\{8895b1c6-b41f-4c1c-a562-0d564250836f}",
                         Cases[i].Extension);
        Done = Done && SetText(Key, NULL, Clsid) == ERROR_SUCCESS;
    }
    return Done;
}

static void Unregister(void)
{
    WCHAR Key[160];
    UINT i;

    for (i = 0; i < ARRAYSIZE(Cases); i++)
    {
        StringCchPrintfW(Key, ARRAYSIZE(Key), HANDLER_KEY, Cases[i].Kind);
        RegDeleteTreeW(HKEY_LOCAL_MACHINE, Key);
        StringCchPrintfW(Key, ARRAYSIZE(Key), L"Software\\Classes\\%s", Cases[i].Extension);
        RegDeleteTreeW(HKEY_LOCAL_MACHINE, Key);
    }
}

static BOOL MakeFile(PCWSTR Folder, PCWSTR Name)
{
    WCHAR Path[MAX_PATH];
    DWORD Written;
    HANDLE File;

    StringCchPrintfW(Path, ARRAYSIZE(Path), L"%s\\%s", Folder, Name);
    File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    if (File == INVALID_HANDLE_VALUE)
        return FALSE;
    WriteFile(File, "pane", 4, &Written, NULL);
    CloseHandle(File);
    return TRUE;
}

static void RemoveFiles(PCWSTR Folder)
{
    WCHAR Path[MAX_PATH];
    UINT i;

    for (i = 0; i < ARRAYSIZE(Cases); i++)
    {
        StringCchPrintfW(Path, ARRAYSIZE(Path), L"%s\\%s", Folder, Cases[i].File);
        DeleteFileW(Path);
    }
    RemoveDirectoryW(Folder);
}

static BOOL CheckShown(HWND Window, HANDLE Shown, UINT Case, PCWSTR Folder, BOOL Local)
{
    WCHAR Path[MAX_PATH];
    DWORD Process, Thread = GetWindowThreadProcessId(Window, &Process), Result = WaitWithEvents(&Shown, 1);
    int Kind = Cases[Case].Kind;

    ok(Result == WAIT_OBJECT_0, "%S: no preview, %lu\n", Cases[Case].File, Result);
    if (Result != WAIT_OBJECT_0)
        return FALSE;
    ok(Data->Created[Kind] == 1, "%S: %ld handlers\n", Cases[Case].File, Data->Created[Kind]);
    ok(Data->Initialized[Kind] == 1, "%S: the handler got its file %ld times\n", Cases[Case].File, Data->Initialized[Kind]);
    if (Data->Process == Process)
        ok(Data->Thread == Thread, "%S: thread %lu instead of %lu\n", Cases[Case].File, Data->Thread, Thread);
    else
        skip("The handler runs in a process of its own\n");
    if (Kind == PANE_STREAM)
    {
        ok(Data->Named == Local, "%S: the stream is %s\n", Cases[Case].File, Data->Named ? "the file" : "a copy");
    }
    else
    {
        StringCchPrintfW(Path, ARRAYSIZE(Path), L"%s\\%s", Folder, Cases[Case].File);
        ok(!lstrcmpiW(Data->Path, Path), "the handler got %S instead of %S\n", Data->Path, Path);
    }
    return TRUE;
}

/* LNT_SMB_SERVER is a server whose share "data" the account LNT_SMB_USER with LNT_SMB_PASSWORD can write to */
static void TestShare(HWND Window, HANDLE Shown)
{
    WCHAR Server[128], User[128], Password[128], Share[MAX_PATH], Folder[MAX_PATH];
    NETRESOURCEW Resource = { 0 };
    DWORD Result;

    if (!GetEnvironmentVariableW(L"LNT_SMB_SERVER", Server, ARRAYSIZE(Server)) ||
        !GetEnvironmentVariableW(L"LNT_SMB_USER", User, ARRAYSIZE(User)) ||
        !GetEnvironmentVariableW(L"LNT_SMB_PASSWORD", Password, ARRAYSIZE(Password)))
    {
        skip("LNT_SMB_SERVER, LNT_SMB_USER and LNT_SMB_PASSWORD name no server\n");
        return;
    }
    StringCchPrintfW(Share, ARRAYSIZE(Share), L"\\\\%s\\data", Server);
    Resource.dwType = RESOURCETYPE_DISK;
    Resource.lpRemoteName = Share;
    Result = WNetAddConnection2W(&Resource, Password, User, CONNECT_TEMPORARY);
    ok(Result == NO_ERROR, "%S: error %lu\n", Share, Result);
    if (Result != NO_ERROR)
        return;
    StringCchPrintfW(Folder, ARRAYSIZE(Folder), L"\\\\%s\\data\\" SHARE_NAME, Server);
    CreateDirectoryW(Folder, NULL);
    if (!MakeFile(Folder, Cases[2].File))
    {
        ok(FALSE, "%S cannot be written, error %lu\n", Folder, GetLastError());
        WNetCancelConnection2W(Share, 0, TRUE);
        return;
    }
    AwaitWindow(SHARE_NAME);
    TypeAddress(Folder);
    Result = WaitWithEvents(&TitleEvent, 1);
    ok(Result == WAIT_OBJECT_0, "The share does not open, %lu\n", Result);
    if (Result == WAIT_OBJECT_0 && WaitForList(Window, 1))
    {
        static const WORD First[] = { '3' };

        ZeroMemory(Data, sizeof(*Data));
        PressAll(First, ARRAYSIZE(First));
        CheckShown(Window, Shown, 2, Folder, FALSE);
    }
    RemoveFiles(Folder);
    WNetCancelConnection2W(Share, 0, TRUE);
}

START_TEST(PaneHandler)
{
    static const WORD First[] = { '1', ALT | 'P' }, Next[] = { VK_DOWN }, Close[] = { ALT | 'P' };
    WCHAR Module[MAX_PATH], Folder[MAX_PATH];
    HANDLE Section, Shown = NULL;
    HWINEVENTHOOK Hook = NULL, FocusHook = NULL;
    HWND Window = NULL;
    BOOL Ready = TRUE;
    UINT i;

    GetModuleFileNameW(NULL, Module, ARRAYSIZE(Module));
    *wcsrchr(Module, L'\\') = UNICODE_NULL;
    StringCchCatW(Module, ARRAYSIZE(Module), L"\\panehandler.dll");
    if (GetFileAttributesW(Module) == INVALID_FILE_ATTRIBUTES || !Register(Module))
    {
        skip("panehandler.dll cannot be registered\n");
        Unregister();
        return;
    }
    GetTempPathW(ARRAYSIZE(Folder), Folder);
    GetLongPathNameW(Folder, Folder, ARRAYSIZE(Folder));
    StringCchCatW(Folder, ARRAYSIZE(Folder), FOLDER_NAME);
    CreateDirectoryW(Folder, NULL);
    for (i = 0; i < ARRAYSIZE(Cases); i++)
        Ready = MakeFile(Folder, Cases[i].File) && Ready;
    ok(Ready, "The files cannot be written, error %lu\n", GetLastError());

    Section = CreateFileMappingW(INVALID_HANDLE_VALUE, NULL, PAGE_READWRITE, 0, sizeof(*Data), PANE_HANDLER_SECTION);
    Data = Section ? MapViewOfFile(Section, FILE_MAP_WRITE, 0, 0, sizeof(*Data)) : NULL;
    Shown = CreateEventW(NULL, FALSE, FALSE, PANE_HANDLER_SHOWN);
    TitleEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
    FrontEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
    FocusEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
    Hook = SetWinEventHook(EVENT_SYSTEM_FOREGROUND, EVENT_OBJECT_NAMECHANGE, NULL, OnWindowEvent, 0, 0,
                           WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS);
    FocusHook = SetWinEventHook(EVENT_OBJECT_FOCUS, EVENT_OBJECT_FOCUS, NULL, OnFocus, 0, 0, WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS);
    ok(Data && Shown && Hook && FocusHook, "The test cannot be set up, error %lu\n", GetLastError());

    if (Ready && Data && Shown && Hook && FocusHook)
        Window = OpenFolderWindow(Folder, FOLDER_NAME);
    if (Window && WaitForList(Window, ARRAYSIZE(Cases)))
    {
        PressAll(First, ARRAYSIZE(First));
        for (i = 0; i < ARRAYSIZE(Cases) && CheckShown(Window, Shown, i, Folder, TRUE); i++)
        {
            if (i + 1 < ARRAYSIZE(Cases))
                PressAll(Next, ARRAYSIZE(Next));
        }
        if (i == ARRAYSIZE(Cases))
            TestShare(Window, Shown);
        PressAll(Close, ARRAYSIZE(Close));
    }

    if (Window)
        PostMessageW(Window, WM_CLOSE, 0, 0);
    if (Hook)
        UnhookWinEvent(Hook);
    if (FocusHook)
        UnhookWinEvent(FocusHook);
    if (Data)
        UnmapViewOfFile(Data);
    if (Section)
        CloseHandle(Section);
    if (Shown)
        CloseHandle(Shown);
    CloseHandle(TitleEvent);
    CloseHandle(FrontEvent);
    CloseHandle(FocusEvent);
    RemoveFiles(Folder);
    Unregister();
}
