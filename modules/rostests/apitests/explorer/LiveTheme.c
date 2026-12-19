/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that a folder window open across a theme change matches one opened afterwards
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <windows.h>
#include <shellapi.h>
#include <libernt/lnttheme.h>

#define MAX_PARTS 96

typedef HRESULT(WINAPI *PFN_APPLY)(PCWSTR);
typedef HRESULT(WINAPI *PFN_CLEAR)(VOID);

typedef struct _PART
{
    WCHAR Class[32];
    int Id;
    int Ordinal;
    RECT Box;
} PART;

typedef struct _PARTS
{
    HWND Root;
    POINT Origin;
    PART Part[MAX_PARTS];
    UINT Count;
} PARTS;

static HWND ShownRoot;
static PCWSTR ExpectedTitle;

static VOID CALLBACK
TitleChanged(HWINEVENTHOOK Hook, DWORD Event, HWND Window, LONG Object, LONG Child, DWORD Thread, DWORD Time)
{
    WCHAR Class[32], Title[MAX_PATH];
    INT Length = lstrlenW(ExpectedTitle);

    UNREFERENCED_PARAMETER(Hook);
    UNREFERENCED_PARAMETER(Event);
    UNREFERENCED_PARAMETER(Child);
    UNREFERENCED_PARAMETER(Thread);
    UNREFERENCED_PARAMETER(Time);
    if (ShownRoot || Object != OBJID_WINDOW || !GetClassNameW(Window, Class, _countof(Class)) ||
        lstrcmpW(Class, L"CabinetWClass") || !GetWindowTextW(Window, Title, _countof(Title)) ||
        CompareStringW(LOCALE_INVARIANT, 0, Title, min(Length, lstrlenW(Title)), ExpectedTitle, Length) != CSTR_EQUAL ||
        (Title[Length] != UNICODE_NULL && Title[Length] != L' '))
        return;
    ShownRoot = Window;
    PostThreadMessageW(GetCurrentThreadId(), WM_NULL, 0, 0);
}

static HWND
OpenFolder(PCWSTR Path, PCWSTR Name)
{
    INT_PTR Result;
    MSG Message;

    ShownRoot = NULL;
    ExpectedTitle = Name;
    Result = (INT_PTR)ShellExecuteW(NULL, L"open", L"explorer.exe", Path, NULL, SW_SHOWNORMAL);
    ok(Result > 32, "Explorer could not be started: %Id\n", Result);
    if (Result <= 32)
        return NULL;
    while (!ShownRoot && GetMessageW(&Message, NULL, 0, 0))
        DispatchMessageW(&Message);
    return ShownRoot;
}

static BOOL CALLBACK
CollectPart(HWND Window, LPARAM Param)
{
    PARTS *Parts = (PARTS *)Param;
    PART *Part;
    UINT i;

    if (!IsWindowVisible(Window) || Parts->Count >= MAX_PARTS)
        return TRUE;
    Part = &Parts->Part[Parts->Count];
    GetClassNameW(Window, Part->Class, _countof(Part->Class));
    Part->Id = GetDlgCtrlID(Window);
    Part->Ordinal = 0;
    for (i = 0; i < Parts->Count; i++)
    {
        if (Parts->Part[i].Id == Part->Id && !lstrcmpW(Parts->Part[i].Class, Part->Class))
            Part->Ordinal++;
    }
    GetWindowRect(Window, &Part->Box);
    OffsetRect(&Part->Box, -Parts->Origin.x, -Parts->Origin.y);
    Parts->Count++;
    return TRUE;
}

static VOID
CollectParts(HWND Root, PARTS *Parts)
{
    ZeroMemory(Parts, sizeof(*Parts));
    Parts->Root = Root;
    ClientToScreen(Root, &Parts->Origin);
    EnumChildWindows(Root, CollectPart, (LPARAM)Parts);
}

START_TEST(LiveTheme)
{
    HMODULE Engine = LoadLibraryW(L"lnttheme.dll");
    PFN_APPLY pApply = Engine ? (PFN_APPLY)GetProcAddress(Engine, "LntThemeApplyGlobalTheme") : NULL;
    PFN_CLEAR pClear = Engine ? (PFN_CLEAR)GetProcAddress(Engine, "LntThemeClearSelection") : NULL;
    WCHAR Previous[MAX_PATH] = L"", Temp[MAX_PATH], First[MAX_PATH], Second[MAX_PATH];
    DWORD Size = sizeof(Previous);
    HWINEVENTHOOK Hook;
    HWND Live = NULL, Fresh = NULL;
    static PARTS LiveParts, FreshParts;
    UINT Mismatch = 0, i, j;

    if (!pApply || !pClear)
    {
        skip("The theme engine is not available\n");
        return;
    }
    if (RegGetValueW(HKEY_CURRENT_USER, LNT_THEME_KEY, LNT_THEME_VALUE_GLOBAL, RRF_RT_REG_SZ, NULL, Previous, &Size) !=
        ERROR_SUCCESS)
        Previous[0] = 0;
    GetTempPathW(_countof(Temp), Temp);
    wsprintfW(First, L"%slntlive1", Temp);
    wsprintfW(Second, L"%slntlive2", Temp);
    CreateDirectoryW(First, NULL);
    CreateDirectoryW(Second, NULL);
    Hook = SetWinEventHook(EVENT_OBJECT_NAMECHANGE, EVENT_OBJECT_NAMECHANGE, NULL, TitleChanged, 0, 0,
                           WINEVENT_OUTOFCONTEXT);
    ok(Hook != NULL, "The folder windows could not be watched\n");
    if (!Hook)
        goto Done;
    ok(pClear() == S_OK, "The LiberNT theme could not be selected\n");
    Live = OpenFolder(First, L"lntlive1");
    ok(Live != NULL, "The first folder window did not open\n");
    if (!Live)
        goto Done;
    ok(pApply(L"org.libernt.earzu") == S_OK, "The Earzu global theme could not be applied\n");
    Fresh = OpenFolder(Second, L"lntlive2");
    ok(Fresh != NULL, "The second folder window did not open\n");
    if (!Live || !Fresh)
        goto Done;
    SetWindowPos(Live, NULL, 40, 40, 720, 460, SWP_NOZORDER | SWP_NOACTIVATE);
    SetWindowPos(Fresh, NULL, 60, 60, 720, 460, SWP_NOZORDER | SWP_NOACTIVATE);
    CollectParts(Live, &LiveParts);
    CollectParts(Fresh, &FreshParts);
    ok(LiveParts.Count == FreshParts.Count,
       "The window open across the theme change has %u visible parts, the one opened afterwards %u\n", LiveParts.Count,
       FreshParts.Count);
    for (i = 0; i < LiveParts.Count; i++)
    {
        const PART *Part = &LiveParts.Part[i];

        for (j = 0; j < FreshParts.Count; j++)
        {
            const PART *Other = &FreshParts.Part[j];

            if (Other->Id != Part->Id || Other->Ordinal != Part->Ordinal || lstrcmpW(Other->Class, Part->Class))
                continue;
            if (!EqualRect(&Other->Box, &Part->Box))
            {
                Mismatch++;
                trace("%ls %d.%d: live %ld,%ld-%ld,%ld fresh %ld,%ld-%ld,%ld\n", Part->Class, Part->Id, Part->Ordinal,
                      Part->Box.left, Part->Box.top, Part->Box.right, Part->Box.bottom, Other->Box.left,
                      Other->Box.top, Other->Box.right, Other->Box.bottom);
            }
            break;
        }
    }
    ok(Mismatch == 0, "%u parts of the window open across the theme change are laid out unlike a freshly opened one\n",
       Mismatch);

Done:
    if (Live)
        PostMessageW(Live, WM_CLOSE, 0, 0);
    if (Fresh)
        PostMessageW(Fresh, WM_CLOSE, 0, 0);
    if (Hook)
        UnhookWinEvent(Hook);
    if (Previous[0])
        pApply(Previous);
    else
        pClear();
    RemoveDirectoryW(First);
    RemoveDirectoryW(Second);
}
