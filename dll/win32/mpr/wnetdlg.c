/*
 * PROJECT:     LiberNT Multiple Provider Router
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Windows that connect and disconnect network drives
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "precomp.h"

#include <assert.h>
#include <strsafe.h>
#include <libernt/logonprompt.h>
#include "wnetdlg.h"
#include "netdrive.h"

WINE_DEFAULT_DEBUG_CHANNEL(mpr);

#define NET_PATH_CHARS  1024
#define WM_CONNECTED    (WM_APP + 1)

/* shared by the window and the thread that connects, and the last one frees it */
typedef struct _MAP_DRIVE
{
    LONG References;
    LONG Given;             /* who came first: the result, or the user who gave up */
    HWND Dialog;
    LPCONNECTDLGSTRUCTW Connect;
    BOOL Persist;
    DWORD Flags;
    DWORD Error;
    WCHAR Letter[3];
    WCHAR Path[NET_PATH_CHARS];
} MAP_DRIVE, *PMAP_DRIVE;

static HINSTANCE
MprInstance(VOID)
{
    return GetModuleHandleW(L"mpr.dll");
}

static VOID
MprText(UINT Id, PWSTR Text, DWORD Chars)
{
    if (LoadStringW(MprInstance(), Id, Text, Chars) == 0)
        Text[0] = 0;
}

static BOOL
MprFromRight(VOID)
{
    WCHAR Direction[4];

    MprText(IDS_DRIVE_DIRECTION, Direction, _countof(Direction));
    return Direction[0] == L'R';
}

static INT_PTR
MprDialog(UINT Id, HWND Owner, DLGPROC Procedure, PVOID Context)
{
    return DialogBoxParamW(MprInstance(), MAKEINTRESOURCEW(Id), Owner, Procedure, (LPARAM)Context);
}

/* Paths and drive letters are read from the left in every language */
static BOOL CALLBACK
MprMirrorControl(HWND Control, LPARAM Width)
{
    LONG_PTR Style = GetWindowLongPtrW(Control, GWL_STYLE), ExStyle = GetWindowLongPtrW(Control, GWL_EXSTYLE);
    WCHAR Class[16] = L"";
    RECT Rect;

    GetWindowRect(Control, &Rect);
    MapWindowPoints(NULL, GetParent(Control), (LPPOINT)&Rect, 2);
    GetClassNameW(Control, Class, _countof(Class));
    if (_wcsicmp(Class, L"Static") == 0)
    {
        ExStyle |= WS_EX_RTLREADING;
        Style |= SS_RIGHT;
    }
    else if (_wcsicmp(Class, L"Button") == 0)
    {
        ExStyle |= WS_EX_RTLREADING;
        if ((Style & BS_TYPEMASK) == BS_AUTOCHECKBOX)
            Style |= BS_RIGHTBUTTON | BS_RIGHT;
    }
    SetWindowLongPtrW(Control, GWL_EXSTYLE, ExStyle);
    SetWindowLongPtrW(Control, GWL_STYLE, Style);
    SetWindowPos(Control, NULL, (INT)Width - Rect.right, Rect.top, 0, 0,
                 SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
    return TRUE;
}

static VOID
MprMirror(HWND Dialog)
{
    RECT Client;

    if (!MprFromRight())
        return;
    GetClientRect(Dialog, &Client);
    EnumChildWindows(Dialog, MprMirrorControl, Client.right);
}

static VOID
MprLabel(HWND Dialog, UINT Control, UINT Id)
{
    WCHAR Text[256];

    MprText(Id, Text, _countof(Text));
    if (Control != 0)
        SetDlgItemTextW(Dialog, Control, Text);
    else
        SetWindowTextW(Dialog, Text);
}

static VOID
MprErrorText(DWORD Error, PWSTR Text, DWORD Chars)
{
    HMODULE Credui = LoadLibraryW(L"credui.dll");
    PLNT_NETWORK_ERROR NetworkError = Credui ? (PLNT_NETWORK_ERROR)GetProcAddress(Credui, LNT_NETWORK_ERROR_ENTRY) : NULL;

    if ((NetworkError == NULL || NetworkError(Error, Text, Chars) == 0) &&
        FormatMessageW(FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, NULL, Error, 0, Text, Chars, NULL) == 0)
    {
        StringCchPrintfW(Text, Chars, L"%lu", Error);
    }
    if (Credui != NULL)
        FreeLibrary(Credui);
}

/* Id can name the drive or the folder, and the error is explained below it */
static INT
MprMessage(HWND Owner, UINT TitleId, UINT Id, PCWSTR Name, DWORD Error, UINT Type)
{
    WCHAR Title[128], Format[512], Line[NET_PATH_CHARS + 512], Text[NET_PATH_CHARS + 1024], Why[512];
    WCHAR Whole[NET_PATH_CHARS + 2];
    /* FIXME: user32 ignores MB_RTLREADING, so every paragraph says itself that it is read from the right */
    PCWSTR Start = MprFromRight() ? L"\x202B" : L"";

    MprText(TitleId, Title, _countof(Title));
    MprText(Id, Format, _countof(Format));
    if (Name != NULL)
    {
        StringCchPrintfW(Whole, _countof(Whole), Start[0] != 0 ? L"\x202A%s\x202C" : L"%s", Name);
        StringCchPrintfW(Line, _countof(Line), Format, Whole);
    }
    else
        StringCchCopyW(Line, _countof(Line), Format);
    StringCchPrintfW(Text, _countof(Text), L"%s%s", Start, Line);
    if (Error != NO_ERROR)
    {
        MprErrorText(Error, Why, _countof(Why));
        StringCchPrintfW(Line, _countof(Line), L"\n\n%s%s", Start, Why);
        StringCchCatW(Text, _countof(Text), Line);
    }
    if (Start[0] != 0)
        Type |= MB_RIGHT;
    return MessageBoxW(Owner, Text, Title, Type);
}

static VOID
MapRelease(PMAP_DRIVE Map)
{
    LONG References = InterlockedDecrement(&Map->References);

    assert(References >= 0);
    if (References == 0)
        HeapFree(GetProcessHeap(), 0, Map);
}

static DWORD WINAPI
MapThread(PVOID Context)
{
    PMAP_DRIVE Map = Context;
    NETRESOURCEW Resource = { 0 };
    HMODULE Module = MprInstance();

    Resource.dwType = RESOURCETYPE_DISK;
    Resource.lpLocalName = Map->Letter;
    Resource.lpRemoteName = Map->Path;
    Map->Error = WNetUseConnectionW(Map->Dialog, &Resource, NULL, NULL, Map->Flags, NULL, NULL, NULL);
    if (InterlockedCompareExchange(&Map->Given, 1, 0) == 0)
        PostMessageW(Map->Dialog, WM_CONNECTED, 0, 0);
    else if (Map->Error == NO_ERROR)
        WNetCancelConnection2W(Map->Letter, Map->Flags & CONNECT_UPDATE_PROFILE, TRUE);
    MapRelease(Map);
    FreeLibraryAndExitThread(Module, 0);
}

static VOID
MapBusy(HWND Dialog, BOOL Busy)
{
    static const UINT Controls[] = { IDC_MAP_DRIVE, IDC_MAP_PATH, IDC_MAP_RECONNECT, IDC_MAP_CREDENTIALS, IDOK };
    PMAP_DRIVE Map = (PMAP_DRIVE)GetWindowLongPtrW(Dialog, DWLP_USER);
    UINT i;

    if (Busy)
        SetFocus(GetDlgItem(Dialog, IDCANCEL));
    for (i = 0; i < _countof(Controls); i++)
        EnableWindow(GetDlgItem(Dialog, Controls[i]), !Busy);
    if (Map->Connect->dwFlags & CONNDLG_RO_PATH)
        EnableWindow(GetDlgItem(Dialog, IDC_MAP_PATH), FALSE);
    if (Busy)
        MprLabel(Dialog, IDC_MAP_STATUS, IDS_MAP_CONNECTING);
    else
        SetDlgItemTextW(Dialog, IDC_MAP_STATUS, L"");
}

static VOID
MapStart(HWND Dialog, PMAP_DRIVE Map)
{
    WCHAR Typed[NET_PATH_CHARS];
    HMODULE Module;
    HANDLE Thread;
    LRESULT Index = SendDlgItemMessageW(Dialog, IDC_MAP_DRIVE, CB_GETCURSEL, 0, 0);

    if (Index == CB_ERR)
    {
        MprMessage(Dialog, IDS_MAP_TITLE, IDS_MAP_NO_LETTER, NULL, NO_ERROR, MB_ICONERROR);
        return;
    }
    SendDlgItemMessageW(Dialog, IDC_MAP_DRIVE, CB_GETLBTEXT, Index, (LPARAM)Map->Letter);
    GetDlgItemTextW(Dialog, IDC_MAP_PATH, Typed, _countof(Typed));
    if (NetDrivePath(Typed, Map->Path, _countof(Map->Path)) == 0)
    {
        MprMessage(Dialog, IDS_MAP_TITLE, IDS_MAP_NO_FOLDER, NULL, NO_ERROR, MB_ICONERROR);
        SetFocus(GetDlgItem(Dialog, IDC_MAP_PATH));
        return;
    }
    Map->Persist = IsDlgButtonChecked(Dialog, IDC_MAP_RECONNECT) == BST_CHECKED;
    Map->Flags = CONNECT_INTERACTIVE | (Map->Persist ? CONNECT_UPDATE_PROFILE : CONNECT_TEMPORARY);
    if (IsDlgButtonChecked(Dialog, IDC_MAP_CREDENTIALS) == BST_CHECKED)
        Map->Flags |= CONNECT_PROMPT;
    Map->Dialog = Dialog;
    Map->Given = 0;
    MapBusy(Dialog, TRUE);
    InterlockedIncrement(&Map->References);
    Thread = NULL;
    if (GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS, (PCWSTR)MapThread, &Module))
    {
        Thread = CreateThread(NULL, 0, MapThread, Map, 0, NULL);
        if (Thread == NULL)
            FreeLibrary(Module);
    }
    if (Thread == NULL)
    {
        MapRelease(Map);
        Map->Given = 1;
        Map->Error = ERROR_NOT_ENOUGH_MEMORY;
        PostMessageW(Dialog, WM_CONNECTED, 0, 0);
        return;
    }
    CloseHandle(Thread);
}

static VOID
MapInitialize(HWND Dialog, PMAP_DRIVE Map)
{
    static const struct { UINT Control, Id; } Labels[] =
    {
        { 0, IDS_MAP_TITLE }, { IDC_MAP_DRIVE_LABEL, IDS_MAP_DRIVE }, { IDC_MAP_PATH_LABEL, IDS_MAP_FOLDER },
        { IDC_MAP_RECONNECT, IDS_MAP_RECONNECT }, { IDC_MAP_CREDENTIALS, IDS_MAP_ACCOUNT },
        { IDOK, IDS_MAP_FINISH }, { IDCANCEL, IDS_DRIVE_CANCEL },
    };
    LPNETRESOURCEW Resource = Map->Connect->lpConnRes;
    DWORD Flags = Map->Connect->dwFlags, Drives = GetLogicalDrives();
    WCHAR Letter[3] = L"Z:", Format[64], Example[128];
    LRESULT Index, Selected = 0;
    HWND Combo = GetDlgItem(Dialog, IDC_MAP_DRIVE);
    UINT i;

    SetWindowLongPtrW(Dialog, DWLP_USER, (LONG_PTR)Map);
    for (i = 0; i < _countof(Labels); i++)
        MprLabel(Dialog, Labels[i].Control, Labels[i].Id);
    MprText(IDS_MAP_EXAMPLE, Format, _countof(Format));
    /* the marks keep the name in one piece where the text around it is read from the right */
    StringCchPrintfW(Example, _countof(Example), Format,
                     MprFromRight() ? L"\x202A\\\\server\\share\x202C" : L"\\\\server\\share");
    SetDlgItemTextW(Dialog, IDC_MAP_EXAMPLE, Example);
    for (; Letter[0] >= L'A'; Letter[0]--)
    {
        if (Drives & (1u << (Letter[0] - L'A')))
            continue;
        Index = SendMessageW(Combo, CB_ADDSTRING, 0, (LPARAM)Letter);
        if (Resource->lpLocalName != NULL && towupper(Resource->lpLocalName[0]) == Letter[0])
            Selected = Index;
    }
    SendMessageW(Combo, CB_SETCURSEL, Selected, 0);
    SendDlgItemMessageW(Dialog, IDC_MAP_PATH, EM_LIMITTEXT, NET_PATH_CHARS - 4, 0);
    if (Resource->lpRemoteName != NULL)
        SetDlgItemTextW(Dialog, IDC_MAP_PATH, Resource->lpRemoteName);
    CheckDlgButton(Dialog, IDC_MAP_RECONNECT, (Flags & CONNDLG_NOT_PERSIST) ? BST_UNCHECKED : BST_CHECKED);
    if (Flags & CONNDLG_HIDE_BOX)
        ShowWindow(GetDlgItem(Dialog, IDC_MAP_RECONNECT), SW_HIDE);
    EnableWindow(GetDlgItem(Dialog, IDC_MAP_PATH), !(Flags & CONNDLG_RO_PATH));
    SetFocus(GetDlgItem(Dialog, (Flags & CONNDLG_RO_PATH) ? IDC_MAP_DRIVE : IDC_MAP_PATH));
}

static INT_PTR CALLBACK
MapProcedure(HWND Dialog, UINT Message, WPARAM wParam, LPARAM lParam)
{
    PMAP_DRIVE Map = (PMAP_DRIVE)GetWindowLongPtrW(Dialog, DWLP_USER);

    switch (Message)
    {
        case WM_INITDIALOG:
            MapInitialize(Dialog, (PMAP_DRIVE)lParam);
            MprMirror(Dialog);
            return FALSE;

        case WM_CONNECTED:
            if (Map->Error == NO_ERROR)
            {
                EndDialog(Dialog, IDOK);
                return TRUE;
            }
            MapBusy(Dialog, FALSE);
            /* who closes the logon window comes back here, and knows why */
            if (Map->Error != ERROR_CANCELLED)
                MprMessage(Dialog, IDS_MAP_TITLE, IDS_MAP_FAILED, Map->Path, Map->Error, MB_ICONERROR);
            SetFocus(GetDlgItem(Dialog, IDC_MAP_PATH));
            return TRUE;

        case WM_COMMAND:
            if (LOWORD(wParam) == IDOK && IsWindowEnabled(GetDlgItem(Dialog, IDOK)))
                MapStart(Dialog, Map);
            else if (LOWORD(wParam) == IDCANCEL &&
                     (IsWindowEnabled(GetDlgItem(Dialog, IDOK)) || InterlockedCompareExchange(&Map->Given, 2, 0) == 0))
                EndDialog(Dialog, IDCANCEL);
            else
                return FALSE;
            return TRUE;
    }
    return FALSE;
}

/*********************************************************************
 * MPR_ConnectionDialog1W
 */
DWORD WINAPI
MPR_ConnectionDialog1W(LPCONNECTDLGSTRUCTW lpConnDlgStruct)
{
    PMAP_DRIVE Map;
    INT_PTR Result;
    DWORD Error;

    TRACE("%p\n", lpConnDlgStruct);

    if (lpConnDlgStruct == NULL || lpConnDlgStruct->cbStructure < sizeof(*lpConnDlgStruct) || lpConnDlgStruct->lpConnRes == NULL)
        return WN_BAD_POINTER;
    if (lpConnDlgStruct->lpConnRes->dwType != RESOURCETYPE_DISK)
    {
        FIXME("resource type %lu is not supported\n", lpConnDlgStruct->lpConnRes->dwType);
        return WN_NOT_SUPPORTED;
    }
    Map = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*Map));
    if (Map == NULL)
        return WN_OUT_OF_MEMORY;
    Map->References = 1;
    Map->Connect = lpConnDlgStruct;
    Result = MprDialog(IDD_MAPDRIVE, lpConnDlgStruct->hwndOwner, MapProcedure, Map);
    if (Result == IDOK)
    {
        lpConnDlgStruct->dwDevNum = Map->Letter[0] - L'A' + 1;
        Error = NO_ERROR;
    }
    else if (Result == IDCANCEL)
        Error = (DWORD)-1;
    else
    {
        ERR("no window: %lu\n", GetLastError());
        Error = WN_OUT_OF_MEMORY;
    }
    MapRelease(Map);
    return Error;
}

static DWORD
DriveDisconnect(HWND Owner, PCWSTR Name, DWORD DialogFlags)
{
    DWORD Flags = (DialogFlags & DISC_UPDATE_PROFILE) ? CONNECT_UPDATE_PROFILE : 0;
    DWORD Error = WNetCancelConnection2W(Name, Flags, FALSE);

    if (!(DialogFlags & DISC_NO_FORCE) && (Error == ERROR_OPEN_FILES || Error == ERROR_DEVICE_IN_USE))
    {
        if (MprMessage(Owner, IDS_DISC_TITLE, IDS_DISC_OPEN_FILES, Name, NO_ERROR,
                       MB_ICONWARNING | MB_YESNO | MB_DEFBUTTON2) != IDYES)
            return ERROR_CANCELLED;
        Error = WNetCancelConnection2W(Name, Flags, TRUE);
    }
    if (Error != NO_ERROR)
        MprMessage(Owner, IDS_DISC_TITLE, IDS_DISC_FAILED, Name, Error, MB_ICONERROR);
    return Error;
}

static VOID
DisconnectFill(HWND Dialog)
{
    HWND List = GetDlgItem(Dialog, IDC_DISC_LIST);
    PCWSTR Format = MprFromRight() ? L"\x202A%s  %s\x202C" : L"%s  %s";
    WCHAR Letter[3] = L"A:", Remote[NET_PATH_CHARS], Line[NET_PATH_CHARS + 16];
    DWORD Chars, Error;
    LRESULT Index;

    SendMessageW(List, LB_RESETCONTENT, 0, 0);
    for (; Letter[0] <= L'Z'; Letter[0]++)
    {
        Chars = _countof(Remote);
        Error = WNetGetConnectionW(Letter, Remote, &Chars);
        if (Error != NO_ERROR && Error != ERROR_CONNECTION_UNAVAIL)
            continue;
        StringCchPrintfW(Line, _countof(Line), Format, Letter, Remote);
        Index = SendMessageW(List, LB_ADDSTRING, 0, (LPARAM)Line);
        SendMessageW(List, LB_SETITEMDATA, Index, Letter[0]);
    }
    EnableWindow(GetDlgItem(Dialog, IDOK), SendMessageW(List, LB_GETCOUNT, 0, 0) > 0);
}

static INT_PTR CALLBACK
DisconnectProcedure(HWND Dialog, UINT Message, WPARAM wParam, LPARAM lParam)
{
    HWND List = GetDlgItem(Dialog, IDC_DISC_LIST);
    WCHAR Letter[3] = L"?:";
    LRESULT Count, i;

    switch (Message)
    {
        case WM_INITDIALOG:
            MprLabel(Dialog, 0, IDS_DISC_TITLE);
            MprLabel(Dialog, IDC_DISC_LABEL, IDS_DISC_LIST);
            MprLabel(Dialog, IDOK, IDS_DRIVE_OK);
            MprLabel(Dialog, IDCANCEL, IDS_DRIVE_CANCEL);
            DisconnectFill(Dialog);
            MprMirror(Dialog);
            return TRUE;

        case WM_COMMAND:
            if (LOWORD(wParam) == IDCANCEL)
            {
                EndDialog(Dialog, IDCANCEL);
                return TRUE;
            }
            if (LOWORD(wParam) != IDOK)
                return FALSE;
            if (SendMessageW(List, LB_GETSELCOUNT, 0, 0) <= 0)
            {
                MprMessage(Dialog, IDS_DISC_TITLE, IDS_DISC_NONE, NULL, NO_ERROR, MB_ICONINFORMATION);
                return TRUE;
            }
            Count = SendMessageW(List, LB_GETCOUNT, 0, 0);
            for (i = 0; i < Count; i++)
            {
                if (SendMessageW(List, LB_GETSEL, i, 0) <= 0)
                    continue;
                Letter[0] = (WCHAR)SendMessageW(List, LB_GETITEMDATA, i, 0);
                if (DriveDisconnect(Dialog, Letter, DISC_UPDATE_PROFILE) != NO_ERROR)
                {
                    DisconnectFill(Dialog);
                    return TRUE;
                }
            }
            EndDialog(Dialog, IDOK);
            return TRUE;
    }
    return FALSE;
}

/*********************************************************************
 * MPR_DisconnectDialog1W
 */
DWORD WINAPI
MPR_DisconnectDialog1W(LPDISCDLGSTRUCTW lpDiscDlgStruct)
{
    PCWSTR Name;

    TRACE("%p\n", lpDiscDlgStruct);

    if (lpDiscDlgStruct == NULL || lpDiscDlgStruct->cbStructure < sizeof(*lpDiscDlgStruct))
        return WN_BAD_POINTER;
    Name = lpDiscDlgStruct->lpLocalName;
    if (Name == NULL || Name[0] == 0)
        Name = lpDiscDlgStruct->lpRemoteName;
    if (Name == NULL || Name[0] == 0)
        return ERROR_INVALID_PARAMETER;
    return DriveDisconnect(lpDiscDlgStruct->hwndOwner, Name, lpDiscDlgStruct->dwFlags);
}

/*********************************************************************
 * MPR_DisconnectDialog
 */
DWORD WINAPI
MPR_DisconnectDialog(HWND hwndOwner)
{
    INT_PTR Result = MprDialog(IDD_DISCONNECTDRIVE, hwndOwner, DisconnectProcedure, NULL);

    if (Result == IDCANCEL)
        return (DWORD)-1;
    if (Result != IDOK)
    {
        ERR("no window: %lu\n", GetLastError());
        return WN_OUT_OF_MEMORY;
    }
    return NO_ERROR;
}
