/*
 * PROJECT:     LiberNT API Tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The Previous Versions page in the properties of a file on a server
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "shelltest.h"
#include <strsafe.h>
#include <commctrl.h>
#include <shellutils.h>
#include "../include/waitlimit.h"

/*
 * APITEST_UNC_SHARE names a share with the folder "versions" that UncPreviousVersions of kernel32_apitest describes:
 * the server has the previous versions "version 2 2" and "version 1" of file.txt, which now is "version 3 3 3".
 */

static const CLSID CLSID_PreviousVersionsPage =
    { 0x596ab062, 0xb4d2, 0x4215, { 0x9f, 0x74, 0xe9, 0x10, 0x9b, 0x0a, 0x81, 0x53 } };

#define IDC_OPEN        204
#define IDC_LIST_LABEL  207
#define IDC_RESTORE     209

static HPROPSHEETPAGE s_Page;
static UINT s_Pages, s_Questions, s_Reports, s_Others;
static HWND s_Sheet;

#define LIMIT 300000    /* longer than a client waits for a server, so only a test that fails gets there */
static BOOL s_Ready, s_Nothing, s_Refuse;
static WNDPROC s_ButtonProc;

static BOOL CALLBACK
AddPage(HPROPSHEETPAGE Page, LPARAM Param)
{
    s_Page = Page;
    s_Pages++;
    return TRUE;
}

static HRESULT
CreatePage(PCWSTR Path)
{
    CComPtr<IShellExtInit> Init;
    CComPtr<IShellPropSheetExt> Sheet;
    CComPtr<IShellFolder> Parent;
    CComPtr<IDataObject> Data;
    PIDLIST_ABSOLUTE Item;
    PCUITEMID_CHILD Child;
    HRESULT hr;

    s_Page = NULL;
    s_Pages = 0;
    hr = CoCreateInstance(CLSID_PreviousVersionsPage, NULL, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&Init));
    if (FAILED(hr))
        return hr;
    hr = SHParseDisplayName(Path, NULL, &Item, 0, NULL);
    if (FAILED(hr))
        return hr;
    hr = SHBindToParent(Item, IID_PPV_ARGS(&Parent), &Child);
    if (SUCCEEDED(hr))
        hr = Parent->GetUIObjectOf(NULL, 1, &Child, IID_IDataObject, NULL, reinterpret_cast<void **>(&Data));
    if (SUCCEEDED(hr))
        hr = Init->Initialize(NULL, Data, NULL);
    if (SUCCEEDED(hr))
        hr = Init->QueryInterface(IID_PPV_ARGS(&Sheet));
    if (SUCCEEDED(hr))
        hr = Sheet->AddPages(AddPage, 0);
    CoTaskMemFree(Item);
    return hr;
}

/* the button is enabled when the server has named the versions */
static LRESULT CALLBACK
ButtonProc(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam)
{
    if (Message == WM_ENABLE && wParam)
        s_Ready = TRUE;
    return CallWindowProcW(s_ButtonProc, Window, Message, wParam, lParam);
}

/* the text that comes instead of the versions */
static LRESULT CALLBACK
TextHook(int Code, WPARAM wParam, LPARAM lParam)
{
    const CWPSTRUCT *Call = reinterpret_cast<const CWPSTRUCT *>(lParam);

    if (Code == HC_ACTION && Call->message == WM_SETTEXT && Call->lParam &&
        !wcscmp(reinterpret_cast<PCWSTR>(Call->lParam), L"There are no previous versions available"))
        s_Nothing = TRUE;
    return CallNextHookEx(NULL, Code, wParam, lParam);
}

static HWND
ShowPage(PCWSTR Path)
{
    PROPSHEETHEADERW Header = { sizeof(Header) };
    HWND Sheet, Page;
    HRESULT hr;

    hr = CreatePage(Path);
    ok(hr == S_OK && s_Pages == 1, "%S: 0x%lx, %u pages\n", Path, hr, s_Pages);
    if (s_Page == NULL)
        return NULL;
    Header.dwFlags = PSH_MODELESS;
    Header.nPages = 1;
    Header.phpage = &s_Page;
    Header.pszCaption = L"versions";
    s_Ready = s_Nothing = FALSE;
    Sheet = reinterpret_cast<HWND>(PropertySheetW(&Header));
    ok(Sheet != NULL && Sheet != reinterpret_cast<HWND>(-1), "no sheet: %lu\n", GetLastError());
    if (Sheet == NULL || Sheet == reinterpret_cast<HWND>(-1))
        return NULL;
    s_Sheet = Sheet;
    Page = PropSheet_GetCurrentPageHwnd(Sheet);
    s_ButtonProc = reinterpret_cast<WNDPROC>(SetWindowLongPtrW(GetDlgItem(Page, IDC_OPEN), GWLP_WNDPROC,
                                                               reinterpret_cast<LONG_PTR>(ButtonProc)));
    s_Ready = IsWindowEnabled(GetDlgItem(Page, IDC_OPEN));
    return Sheet;
}

static void
WaitUntilReady(HWND Sheet)
{
    ULONGLONG End = GetTickCount64() + LIMIT;
    DWORD Result = WAIT_OBJECT_0;
    MSG Message;

    while (!s_Ready && !s_Nothing && Result == WAIT_OBJECT_0)
    {
        while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
        {
            if (!PropSheet_IsDialogMessage(Sheet, &Message))
            {
                TranslateMessage(&Message);
                DispatchMessageW(&Message);
            }
        }
        if (!s_Ready && !s_Nothing)
            Result = WaitWithMessages(0, NULL, QS_ALLINPUT, End);
    }
    ok(s_Ready || s_Nothing, "the page does not say whether there are versions, %lu\n", Result);
}

struct BUTTONS
{
    HWND Restore, Cancel, Ok;
};

static BOOL CALLBACK
FindButtons(HWND Window, LPARAM lParam)
{
    BUTTONS *Buttons = reinterpret_cast<BUTTONS *>(lParam);
    WCHAR Class[20], Name[40];

    GetClassNameW(Window, Class, _countof(Class));
    if (_wcsicmp(Class, L"Button") != 0 || !GetWindowTextW(Window, Name, _countof(Name)))
        return TRUE;
    if (!wcscmp(Name, L"&Restore"))
        Buttons->Restore = Window;
    else if (!wcscmp(Name, L"Cancel") || !wcscmp(Name, L"&Cancel"))
        Buttons->Cancel = Window;
    else if (!wcscmp(Name, L"OK") || !wcscmp(Name, L"&OK"))
        Buttons->Ok = Window;
    return TRUE;
}

/* answers the question and the report that follows */
static LRESULT CALLBACK
AnswerHook(int Code, WPARAM wParam, LPARAM lParam)
{
    HWND Window = reinterpret_cast<HWND>(wParam);
    BUTTONS Buttons = { 0 };
    WCHAR Title[40] = L"", Class[20] = L"";

    if (Code == HCBT_ACTIVATE && GetWindowTextW(Window, Title, _countof(Title)) && !wcscmp(Title, L"Previous Versions"))
    {
        EnumChildWindows(Window, FindButtons, reinterpret_cast<LPARAM>(&Buttons));
        if (Buttons.Restore != NULL)
        {
            ok(Buttons.Cancel != NULL, "no Cancel button\n");
            s_Questions++;
            PostMessageW(s_Refuse ? Buttons.Cancel : Buttons.Restore, BM_CLICK, 0, 0);
        }
        else if (Buttons.Ok != NULL)
        {
            s_Reports++;
            PostMessageW(Buttons.Ok, BM_CLICK, 0, 0);
        }
    }
    else if (Code == HCBT_ACTIVATE && Window != s_Sheet && GetClassNameW(Window, Class, _countof(Class)) &&
             !wcscmp(Class, L"#32770"))
    {
        s_Others++;
        PostMessageW(Window, WM_CLOSE, 0, 0);
    }
    return CallNextHookEx(NULL, Code, wParam, lParam);
}

static void
check_text(int Line, PCWSTR Path, const char *Expected)
{
    HANDLE File = CreateFileW(Path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    char Text[40] = "";
    DWORD Read;

    ok_(__FILE__, Line)(File != INVALID_HANDLE_VALUE, "%S: error %lu\n", Path, GetLastError());
    ReadFile(File, Text, sizeof(Text) - 1, &Read, NULL);
    CloseHandle(File);
    ok_(__FILE__, Line)(!strcmp(Text, Expected), "%S: \"%s\"\n", Path, Text);
}

/* the page looks for versions again after a restore and may have the file open */
static void
Write(PCWSTR Path, const char *Text)
{
    HANDLE File = CreateFileW(Path, GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL,
                              CREATE_ALWAYS, 0, NULL);
    DWORD Written;

    ok(File != INVALID_HANDLE_VALUE, "%S: error %lu\n", Path, GetLastError());
    ok(WriteFile(File, Text, static_cast<DWORD>(strlen(Text)), &Written, NULL), "error %lu\n", GetLastError());
    CloseHandle(File);
}

static void
Restore(HWND Sheet, BOOL Refuse, UINT Reports)
{
    HWND Page = PropSheet_GetCurrentPageHwnd(Sheet);
    HHOOK Hook = SetWindowsHookExW(WH_CBT, AnswerHook, NULL, GetCurrentThreadId());

    ok(Hook != NULL, "error %lu\n", GetLastError());
    if (Hook == NULL)
        return;
    s_Questions = s_Reports = s_Others = 0;
    s_Refuse = Refuse;
    s_Ready = s_Nothing = FALSE;
    SendMessageW(Page, WM_COMMAND, MAKEWPARAM(IDC_RESTORE, BN_CLICKED),
                 reinterpret_cast<LPARAM>(GetDlgItem(Page, IDC_RESTORE)));
    UnhookWindowsHookEx(Hook);
    ok(s_Questions == 1, "%u questions\n", s_Questions);
    ok(s_Reports == Reports, "%u reports\n", s_Reports);
    ok(s_Others == 0, "%u other windows\n", s_Others);
}

static void
check_page(int Line, HWND Sheet, PCWSTR Label)
{
    HWND Page = PropSheet_GetCurrentPageHwnd(Sheet);
    WCHAR Text[100] = L"";

    GetWindowTextW(Page, Text, _countof(Text));
    ok_(__FILE__, Line)(!wcscmp(Text, L"Previous Versions"), "title %S\n", Text);
    GetDlgItemTextW(Page, IDC_LIST_LABEL, Text, _countof(Text));
    ok_(__FILE__, Line)(!wcscmp(Text, Label), "label %S\n", Text);
    GetDlgItemTextW(Page, IDC_OPEN, Text, _countof(Text));
    ok_(__FILE__, Line)(!wcscmp(Text, L"&Open"), "button %S\n", Text);
    GetDlgItemTextW(Page, IDC_RESTORE, Text, _countof(Text));
    ok_(__FILE__, Line)(!wcscmp(Text, L"&Restore"), "button %S\n", Text);
    WaitUntilReady(Sheet);
    ok_(__FILE__, Line)(!s_Nothing && IsWindowEnabled(GetDlgItem(Page, IDC_RESTORE)), "no versions\n");
}

START_TEST(PreviousVersionsPage)
{
    WCHAR Share[MAX_PATH], Folder[MAX_PATH], File[MAX_PATH], New[MAX_PATH], Gone[MAX_PATH];
    CCoInit Init;
    CComPtr<IShellExtInit> Extension;
    HHOOK Hook;
    HWND Sheet;
    HRESULT hr;

    hr = CoCreateInstance(CLSID_PreviousVersionsPage, NULL, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&Extension));
    ok(hr == S_OK, "programs of %u bits have no page: 0x%lx\n", (UINT)sizeof(PVOID) * 8, hr);
    if (!GetEnvironmentVariableW(L"APITEST_UNC_SHARE", Share, _countof(Share)))
    {
        skip("APITEST_UNC_SHARE is not set\n");
        return;
    }
    StringCchPrintfW(Folder, _countof(Folder), L"%s\\versions", Share);
    StringCchPrintfW(File, _countof(File), L"%s\\file.txt", Folder);
    StringCchPrintfW(New, _countof(New), L"%s\\new.txt", Folder);
    StringCchPrintfW(Gone, _countof(Gone), L"%s\\gone.txt", Folder);
    if (!PathFileExistsW(File) || PathFileExistsW(Gone))
    {
        skip("The share has no folder \"versions\" for this test\n");
        return;
    }
    Hook = SetWindowsHookExW(WH_CALLWNDPROC, TextHook, NULL, GetCurrentThreadId());
    ok(Hook != NULL, "error %lu\n", GetLastError());

    Sheet = ShowPage(File);
    if (Sheet != NULL)
    {
        check_page(__LINE__, Sheet, L"&File versions:");
        Restore(Sheet, TRUE, 0);
        check_text(__LINE__, File, "version 3 3 3");
        Restore(Sheet, FALSE, 1);
        check_text(__LINE__, File, "version 2 2");
        DestroyWindow(Sheet);
    }
    Write(File, "version 3 3 3");

    /* a folder gets back what it had and keeps what is new */
    Sheet = ShowPage(Folder);
    if (Sheet != NULL)
    {
        check_page(__LINE__, Sheet, L"&Folder versions:");
        Restore(Sheet, FALSE, 1);
        check_text(__LINE__, File, "version 2 2");
        check_text(__LINE__, Gone, "gone");
        check_text(__LINE__, New, "new");
        DestroyWindow(Sheet);
    }
    Write(File, "version 3 3 3");
    ok(DeleteFileW(Gone), "error %lu\n", GetLastError());

    /* the sheet may be closed before the server has answered */
    Sheet = ShowPage(File);
    if (Sheet != NULL)
        DestroyWindow(Sheet);

    /* and after the program was told to quit, which it hears */
    Sheet = ShowPage(File);
    if (Sheet != NULL)
    {
        MSG Message = { 0 };

        PostQuitMessage(7);
        DestroyWindow(Sheet);
        ok(PeekMessageW(&Message, NULL, WM_QUIT, WM_QUIT, PM_REMOVE) && Message.message == WM_QUIT && Message.wParam == 7,
           "the page took WM_QUIT away\n");
    }
    UnhookWindowsHookEx(Hook);
}
