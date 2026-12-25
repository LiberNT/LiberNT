/*
 * PROJECT:     LiberNT mpr.dll API Tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The windows of WNetConnectionDialog1W and WNetDisconnectDialog1W, and what they ask about open files
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include <apitest.h>
#include <uncshare.h>

#define WIN32_NO_STATUS
#include <windef.h>
#include <winbase.h>
#include <winnetwk.h>
#include <winuser.h>
#include <winerror.h>
#include <strsafe.h>

static HHOOK Hook;

static struct
{
    HWND Wizard;
    INT Answer;     /* a button, or 0 to close the window */
    UINT Asked;
    BOOL Entered;
    UINT Marks;
    BOOL Listed;
    WCHAR Text[1024];
} Question;

static
UINT
DirectionMarks(
    _In_ PCWSTR Text)
{
    UINT Count = 0;

    for (; *Text != 0; Text++)
        Count += (*Text >= 0x202A && *Text <= 0x202E) || (*Text >= 0x2066 && *Text <= 0x2069);
    return Count;
}

static
BOOL CALLBACK
ReadControl(
    _In_ HWND Control,
    _In_ LPARAM lParam)
{
    WCHAR Class[32] = L"", Text[1024] = L"";
    LRESULT Count, i;

    GetClassNameW(Control, Class, _countof(Class));
    if (_wcsicmp(Class, L"ListBox") != 0)
    {
        SendMessageW(Control, WM_GETTEXT, _countof(Text), (LPARAM)Text);
        Question.Marks += DirectionMarks(Text);
        return TRUE;
    }
    Count = SendMessageW(Control, LB_GETCOUNT, 0, 0);
    for (i = 0; i < Count; i++)
    {
        if (SendMessageW(Control, LB_GETTEXTLEN, i, 0) >= (LRESULT)_countof(Text))
            continue;
        SendMessageW(Control, LB_GETTEXT, i, (LPARAM)Text);
        Question.Marks += DirectionMarks(Text);
        Question.Listed = TRUE;
    }
    return TRUE;
}

/* Answers every window that a call on this thread shows, as soon as it is there. Windows 11 shows a wizard to connect a
 * drive: its default button is there once its first control gets the focus. */
static
LRESULT CALLBACK
AnswerHook(
    _In_ INT Code,
    _In_ WPARAM wParam,
    _In_ LPARAM lParam)
{
    HWND Window = (HWND)wParam;
    WCHAR Class[32] = L"";
    BOOL Wizard;

    if (Code == HCBT_ACTIVATE)
    {
        GetClassNameW(Window, Class, _countof(Class));
        Wizard = wcscmp(Class, L"NativeHWNDHost") == 0;
        if ((Wizard || wcscmp(Class, L"#32770") == 0) && GetPropW(Window, L"Answered") == NULL)
        {
            SetPropW(Window, L"Answered", Window);
            Question.Asked++;
            GetDlgItemTextW(Window, 0xFFFF, Question.Text, _countof(Question.Text));
            EnumChildWindows(Window, ReadControl, 0);
            if (Question.Answer == 0)
                PostMessageW(Window, WM_CLOSE, 0, 0);
            else if (!Wizard)
                PostMessageW(Window, WM_COMMAND, GetDlgItem(Window, Question.Answer) ? Question.Answer : IDCANCEL, 0);
            if (Wizard)
                Question.Wizard = Window;
            else if (Question.Wizard != NULL)
                PostMessageW(Question.Wizard, WM_CLOSE, 0, 0);
        }
    }
    else if (Code == HCBT_SETFOCUS && Window != NULL && Question.Answer != 0 && !Question.Entered)
    {
        GetClassNameW(GetAncestor(Window, GA_ROOT), Class, _countof(Class));
        if (wcscmp(Class, L"NativeHWNDHost") == 0 && GetAncestor(Window, GA_ROOT) != Window)
        {
            Question.Entered = TRUE;
            PostMessageW(Window, WM_KEYDOWN, VK_RETURN, 0);
        }
    }
    return CallNextHookEx(Hook, Code, wParam, lParam);
}

static
VOID
AnswerWith(
    _In_ INT Answer)
{
    ZeroMemory(&Question, sizeof(Question));
    Question.Answer = Answer;
}

static
VOID
TestCancel(VOID)
{
    CONNECTDLGSTRUCTW Connect;
    DISCDLGSTRUCTW Disconnect;
    NETRESOURCEW Resource;
    DWORD Error;

    ZeroMemory(&Resource, sizeof(Resource));
    Resource.dwType = RESOURCETYPE_DISK;
    ZeroMemory(&Connect, sizeof(Connect));
    Connect.cbStructure = sizeof(Connect);
    Connect.lpConnRes = &Resource;
    Connect.dwDevNum = 99;
    AnswerWith(0);
    Error = WNetConnectionDialog1W(&Connect);
    ok(Error == (DWORD)-1, "a closed window: %lu\n", Error);
    ok(Question.Asked == 1, "%u windows\n", Question.Asked);
    ok(Connect.dwDevNum == 99, "drive number %lu\n", Connect.dwDevNum);
    ok(Question.Marks == 0, "%u direction marks in a window that is read from the left\n", Question.Marks);

    ZeroMemory(&Disconnect, sizeof(Disconnect));
    Disconnect.cbStructure = sizeof(Disconnect);
    AnswerWith(0);
    Error = WNetDisconnectDialog1W(&Disconnect);
    ok(Error == ERROR_INVALID_PARAMETER, "no drive and no folder: %lu\n", Error);
    ok(Question.Asked == 0, "%u windows\n", Question.Asked);

    AnswerWith(0);
    Error = WNetDisconnectDialog(NULL, RESOURCETYPE_DISK);
    if (Question.Asked == 0)
        ok(Error == NO_ERROR, "the list on another thread: %lu\n", Error);
    else
        ok(Error == (DWORD)-1, "the closed list: %lu\n", Error);
}

static
VOID
TestOpenFiles(VOID)
{
    static const struct
    {
        DWORD Flags;
        BOOL Open;
        INT Answer;
        UINT Asked;
        DWORD Result;
        BOOL Gone;
    } Cases[] =
    {
        { DISC_NO_FORCE, FALSE, IDNO, 0, NO_ERROR, TRUE },
        { DISC_NO_FORCE, TRUE, IDYES, 1, ERROR_OPEN_FILES, FALSE },
        { 0, FALSE, IDNO, 0, NO_ERROR, TRUE },
        { 0, TRUE, IDNO, 1, ERROR_CANCELLED, FALSE },
        { 0, TRUE, IDYES, 1, NO_ERROR, TRUE },
    };
    WCHAR Share[MAX_PATH], File[MAX_PATH], Remote[MAX_PATH], Letter[3] = L"Z:";
    DWORD Error, Chars, Read, i;
    DISCDLGSTRUCTW Disconnect;
    NETRESOURCEW Resource;
    CHAR Data[8];
    HANDLE Handle;

    if (!UncShareRoot(Share, _countof(Share)))
    {
        skip("APITEST_UNC_SHARE is not set\n");
        return;
    }
    Letter[0] = UncFreeLetter();
    if (Letter[0] == UNICODE_NULL)
    {
        skip("No letter is free\n");
        return;
    }
    for (i = 0; i < _countof(Cases); i++)
    {
        winetest_push_context("flags %lu, %s, answer %d", Cases[i].Flags, Cases[i].Open ? "open" : "closed", Cases[i].Answer);
        ZeroMemory(&Resource, sizeof(Resource));
        Resource.dwType = RESOURCETYPE_DISK;
        Resource.lpLocalName = Letter;
        Resource.lpRemoteName = Share;
        Error = WNetAddConnection2W(&Resource, NULL, NULL, CONNECT_TEMPORARY);
        ok(Error == NO_ERROR, "WNetAddConnection2W: %lu\n", Error);
        Handle = INVALID_HANDLE_VALUE;
        if (Cases[i].Open)
        {
            StringCchPrintfW(File, _countof(File), L"%s\\hello.txt", Letter);
            Handle = CreateFileW(File, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
            ok(Handle != INVALID_HANDLE_VALUE, "CreateFileW: %lu\n", GetLastError());
        }
        ZeroMemory(&Disconnect, sizeof(Disconnect));
        Disconnect.cbStructure = sizeof(Disconnect);
        Disconnect.lpLocalName = Letter;
        Disconnect.dwFlags = Cases[i].Flags;
        AnswerWith(Cases[i].Answer);
        Error = WNetDisconnectDialog1W(&Disconnect);
        trace("%u questions, result %lu: %ls\n", Question.Asked, Error, Question.Text);
        ok(Question.Asked == Cases[i].Asked, "%u questions\n", Question.Asked);
        ok(Error == Cases[i].Result, "result %lu\n", Error);
        Chars = _countof(Remote);
        Error = WNetGetConnectionW(Letter, Remote, &Chars);
        ok((Error != NO_ERROR) == Cases[i].Gone, "the drive: %lu\n", Error);
        if (Handle != INVALID_HANDLE_VALUE)
        {
            if (!Cases[i].Gone)
                ok(ReadFile(Handle, Data, sizeof(Data), &Read, NULL) && Read == sizeof(Data),
                   "the open file: %lu\n", GetLastError());
            CloseHandle(Handle);
        }
        WNetCancelConnection2W(Letter, 0, TRUE);
        winetest_pop_context();
    }
}

static
VOID
TestConnect(VOID)
{
    static const DWORD Flags[] = { CONNDLG_NOT_PERSIST, CONNDLG_RO_PATH | CONNDLG_NOT_PERSIST };
    WCHAR Share[MAX_PATH], Remote[MAX_PATH], Letter[3] = L"Z:";
    DWORD Error, Chars, i;
    CONNECTDLGSTRUCTW Connect;
    NETRESOURCEW Resource;

    if (!UncShareRoot(Share, _countof(Share)))
    {
        skip("APITEST_UNC_SHARE is not set\n");
        return;
    }
    Letter[0] = UncFreeLetter();
    if (Letter[0] == UNICODE_NULL)
    {
        skip("No letter is free\n");
        return;
    }
    for (i = 0; i < _countof(Flags); i++)
    {
        winetest_push_context("flags %lu", Flags[i]);
        ZeroMemory(&Resource, sizeof(Resource));
        Resource.dwType = RESOURCETYPE_DISK;
        Resource.lpLocalName = Letter;
        Resource.lpRemoteName = Share;
        ZeroMemory(&Connect, sizeof(Connect));
        Connect.cbStructure = sizeof(Connect);
        Connect.lpConnRes = &Resource;
        Connect.dwFlags = Flags[i];
        Connect.dwDevNum = 99;
        AnswerWith(IDOK);
        Error = WNetConnectionDialog1W(&Connect);
        ok(Error == NO_ERROR, "result %lu\n", Error);
        ok(Question.Asked == 1, "%u windows\n", Question.Asked);
        ok(Connect.dwDevNum >= 1 && Connect.dwDevNum <= 26, "drive number %lu\n", Connect.dwDevNum);
        if (Error == NO_ERROR && Connect.dwDevNum >= 1 && Connect.dwDevNum <= 26)
        {
            WCHAR Got[3] = { (WCHAR)(L'A' + Connect.dwDevNum - 1), L':', 0 };

            trace("asked for %ls, got %ls\n", Letter, Got);
            Chars = _countof(Remote);
            Error = WNetGetConnectionW(Got, Remote, &Chars);
            ok(Error == NO_ERROR, "WNetGetConnectionW: %lu\n", Error);
            if (Error == NO_ERROR)
                ok(_wcsicmp(Remote, Share) == 0, "%ls instead of %ls\n", Remote, Share);
            WNetCancelConnection2W(Got, 0, TRUE);
        }
        winetest_pop_context();
    }
}

/* a letter keeps its colon in a sentence that is read from the right */
static
VOID
TestList(VOID)
{
    WCHAR Share[MAX_PATH], Letter[3] = L"Z:";
    DWORD Error;
    NETRESOURCEW Resource;

    if (!UncShareRoot(Share, _countof(Share)))
    {
        skip("APITEST_UNC_SHARE is not set\n");
        return;
    }
    Letter[0] = UncFreeLetter();
    if (Letter[0] == UNICODE_NULL)
    {
        skip("No letter is free\n");
        return;
    }
    ZeroMemory(&Resource, sizeof(Resource));
    Resource.dwType = RESOURCETYPE_DISK;
    Resource.lpLocalName = Letter;
    Resource.lpRemoteName = Share;
    Error = WNetAddConnection2W(&Resource, NULL, NULL, CONNECT_TEMPORARY);
    ok(Error == NO_ERROR, "WNetAddConnection2W: %lu\n", Error);
    AnswerWith(0);
    WNetDisconnectDialog(NULL, RESOURCETYPE_DISK);
    ok(Question.Listed || Question.Asked == 0, "the list is empty\n");
    ok(Question.Marks == 0, "%u direction marks in a list that is read from the left\n", Question.Marks);
    Error = WNetCancelConnection2W(Letter, 0, TRUE);
    ok(Error == NO_ERROR, "WNetCancelConnection2W: %lu\n", Error);
}

static
VOID
TestLetterInText(VOID)
{
    static const LANGID Languages[] =
    {
        MAKELANGID(LANG_HEBREW, SUBLANG_DEFAULT),
        MAKELANGID(LANG_ARABIC, SUBLANG_DEFAULT),
    };
    WCHAR Share[MAX_PATH], File[MAX_PATH], Letter[3] = L"Z:";
    DWORD Error, i;
    HMODULE Kernel32 = GetModuleHandleW(L"kernel32.dll");
    LANGID (WINAPI *GetLanguage)(VOID) = (PVOID)GetProcAddress(Kernel32, "GetThreadUILanguage");
    LANGID (WINAPI *SetLanguage)(LANGID) = (PVOID)GetProcAddress(Kernel32, "SetThreadUILanguage");
    LANGID Before;
    DISCDLGSTRUCTW Disconnect;
    NETRESOURCEW Resource;
    HANDLE Handle;
    PWSTR Found;

    if (!UncShareRoot(Share, _countof(Share)))
    {
        skip("APITEST_UNC_SHARE is not set\n");
        return;
    }
    ok(GetLanguage != NULL && SetLanguage != NULL, "the language of a thread cannot be set\n");
    if (GetLanguage == NULL || SetLanguage == NULL)
        return;
    Before = GetLanguage();
    Letter[0] = UncFreeLetter();
    if (Letter[0] == UNICODE_NULL)
    {
        skip("No letter is free\n");
        return;
    }
    ZeroMemory(&Resource, sizeof(Resource));
    Resource.dwType = RESOURCETYPE_DISK;
    Resource.lpLocalName = Letter;
    Resource.lpRemoteName = Share;
    Error = WNetAddConnection2W(&Resource, NULL, NULL, CONNECT_TEMPORARY);
    ok(Error == NO_ERROR, "WNetAddConnection2W: %lu\n", Error);
    StringCchPrintfW(File, _countof(File), L"%s\\hello.txt", Letter);
    Handle = CreateFileW(File, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    ok(Handle != INVALID_HANDLE_VALUE, "CreateFileW: %lu\n", GetLastError());
    for (i = 0; i < _countof(Languages); i++)
    {
        winetest_push_context("language %04x", Languages[i]);
        SetLanguage(Languages[i]);
        ZeroMemory(&Disconnect, sizeof(Disconnect));
        Disconnect.cbStructure = sizeof(Disconnect);
        Disconnect.lpLocalName = Letter;
        AnswerWith(IDNO);
        Error = WNetDisconnectDialog1W(&Disconnect);
        SetLanguage(Before);
        ok(Error == ERROR_CANCELLED, "result %lu\n", Error);
        Found = wcsstr(Question.Text, Letter);
        ok(Found != NULL, "no drive in %s\n", wine_dbgstr_w(Question.Text));
        if (Found != NULL && wcspbrk(Question.Text, L"\x5D0\x5DD\x627\x644") != NULL)
        {
            ok(Found != Question.Text && Found[-1] == 0x202A && Found[2] == 0x202C, "the drive in %s\n",
               wine_dbgstr_w(Question.Text));
        }
        winetest_pop_context();
    }
    if (Handle != INVALID_HANDLE_VALUE)
        CloseHandle(Handle);
    WNetCancelConnection2W(Letter, 0, TRUE);
}

/* who closed the window that asked for a drive is not asked for an account any more */
static
VOID
TestGoneOwner(VOID)
{
    WCHAR Share[MAX_PATH];
    NETRESOURCEW Resource;
    HWND Owner;
    DWORD Error;

    if (!UncShareRoot(Share, _countof(Share)))
        return;
    ZeroMemory(&Resource, sizeof(Resource));
    Resource.dwType = RESOURCETYPE_DISK;
    Resource.lpRemoteName = Share;
    Owner = CreateWindowExW(0, L"Static", L"", WS_OVERLAPPED, 0, 0, 0, 0, NULL, NULL, NULL, NULL);
    ok(Owner != NULL && DestroyWindow(Owner), "no window: %lu\n", GetLastError());
    AnswerWith(0);
    Error = WNetAddConnection3W(Owner, &Resource, NULL, NULL, CONNECT_INTERACTIVE | CONNECT_PROMPT | CONNECT_TEMPORARY);
    ok(Error != NO_ERROR, "connected\n");
    trace("%lu\n", Error);
    ok(Question.Asked == 0, "%u windows\n", Question.Asked);
}

START_TEST(WNetDialog)
{
    Hook = SetWindowsHookExW(WH_CBT, AnswerHook, NULL, GetCurrentThreadId());
    ok(Hook != NULL, "SetWindowsHookExW: %lu\n", GetLastError());
    if (Hook == NULL)
        return;
    TestCancel();
    TestConnect();
    TestOpenFiles();
    TestList();
    TestLetterInText();
    TestGoneOwner();
    UnhookWindowsHookEx(Hook);
}
