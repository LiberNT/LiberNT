/*
 * MPR network drive dialogs: Map Network Drive and Disconnect Network Drive
 *
 * Copyright 2026 LiberNT contributors
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation; either
 * version 2.1 of the License, or (at your option) any later version.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Lesser General Public License for more details.
 *
 * You should have received a copy of the GNU Lesser General Public
 * License along with this library; if not, write to the Free
 * Software Foundation, Inc., 51 Franklin St, Fifth Floor, Boston, MA
 * 02110-1301, USA
 *
 * WNetConnectionDialog1W asks for a drive letter and a share, then calls
 * WNetUseConnectionW; WNetDisconnectDialog1W lists the connected drives and
 * cancels the selected ones with WNetCancelConnection2W. A dialog the user
 * cancels returns (DWORD)-1, as documented; otherwise the result is the
 * WNet call's own return code.
 */

#include "precomp.h"

#include "wnetdlg.h"

#include <strsafe.h>

WINE_DEFAULT_DEBUG_CHANNEL(mpr);

#define DRIVE_NAME_LENGTH 3   /* "Z:" and the terminator */

typedef struct _CONNECT_DIALOG
{
    LPCONNECTDLGSTRUCTW Connect;
    NETRESOURCEW Resource;
    WCHAR LocalName[DRIVE_NAME_LENGTH];
    WCHAR RemoteName[MAX_PATH];
} CONNECT_DIALOG, *PCONNECT_DIALOG;

typedef struct _DISCONNECT_DIALOG
{
    LPDISCDLGSTRUCTW Disconnect;
    DWORD Flags;
} DISCONNECT_DIALOG, *PDISCONNECT_DIALOG;

/* Whether a drive letter can be used for a new mapping */
static
BOOL
IsDriveFree(
    _In_ WCHAR Letter)
{
    WCHAR Root[4] = { Letter, L':', L'\\', 0 };
    UINT Type = GetDriveTypeW( Root );

    return Type == DRIVE_NO_ROOT_DIR || Type == DRIVE_UNKNOWN;
}

/* Reports a WNet failure to the user in a message box owned by the dialog */
static
VOID
ShowError(
    _In_ HWND Dialog,
    _In_z_ LPCWSTR Action,
    _In_z_ LPCWSTR Name,
    _In_ DWORD Error)
{
    WCHAR Message[1024];
    WCHAR Text[512];
    HRESULT Result;

    Text[0] = 0;
    if (!FormatMessageW( FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, NULL, Error, 0,
                         Text, _countof( Text ), NULL ))
        StringCchPrintfW( Text, _countof( Text ), L"Error %lu", Error );

    Result = StringCchPrintfW( Message, _countof( Message ), L"%s %s:\n%s", Action, Name, Text );
    if (FAILED( Result ))
        StringCchCopyW( Message, _countof( Message ), Text );
    MessageBoxW( Dialog, Message, L"Network Error", MB_ICONERROR | MB_OK );
}

/* Fills the drive list with the free letters, highest first, and selects one */
static
VOID
FillDriveList(
    _In_ HWND Dialog,
    _In_opt_z_ LPCWSTR Preferred)
{
    HWND Combo;
    WCHAR Letter[DRIVE_NAME_LENGTH];
    WCHAR Candidate;
    LRESULT Selected = CB_ERR;

    Combo = GetDlgItem( Dialog, IDC_MAP_DRIVE );
    SendMessageW( Combo, CB_RESETCONTENT, 0, 0 );
    for (Candidate = L'Z'; Candidate >= L'A'; Candidate--)
    {
        if (!IsDriveFree( Candidate ))
            continue;
        Letter[0] = Candidate;
        Letter[1] = L':';
        Letter[2] = 0;
        SendMessageW( Combo, CB_ADDSTRING, 0, (LPARAM)Letter );
        if (Preferred && Preferred[0] == Candidate)
            Selected = SendMessageW( Combo, CB_GETCOUNT, 0, 0 ) - 1;
    }
    if (Selected == CB_ERR)
        Selected = 0;
    if (SendMessageW( Combo, CB_GETCOUNT, 0, 0 ) > 0)
        SendMessageW( Combo, CB_SETCURSEL, Selected, 0 );
}

static
INT_PTR CALLBACK
ConnectDialogProc(
    _In_ HWND Dialog,
    _In_ UINT Message,
    _In_ WPARAM wParam,
    _In_ LPARAM lParam)
{
    PCONNECT_DIALOG Context;
    WCHAR Path[MAX_PATH];
    WCHAR AccessName[DRIVE_NAME_LENGTH];
    DWORD Flags, AccessLength, Error;
    INT Count, i;

    switch (Message)
    {
        case WM_INITDIALOG:
            Context = (PCONNECT_DIALOG)lParam;
            SetWindowLongPtrW( Dialog, DWLP_USER, (LONG_PTR)Context );

            FillDriveList( Dialog, Context->Resource.lpLocalName );
            if (Context->Resource.lpRemoteName)
                SetDlgItemTextW( Dialog, IDC_MAP_PATH, Context->Resource.lpRemoteName );
            CheckDlgButton( Dialog, IDC_MAP_RECONNECT,
                            (Context->Connect->dwFlags & CONNECT_UPDATE_PROFILE) ? BST_CHECKED : BST_UNCHECKED );
            if (Context->Connect->dwFlags & CONNDLG_PERSIST)
                CheckDlgButton( Dialog, IDC_MAP_RECONNECT, BST_CHECKED );
            if (Context->Connect->dwFlags & CONNDLG_NOT_PERSIST)
                CheckDlgButton( Dialog, IDC_MAP_RECONNECT, BST_UNCHECKED );
            if (Context->Connect->dwFlags & CONNDLG_HIDE_BOX)
            {
                CheckDlgButton( Dialog, IDC_MAP_RECONNECT, BST_CHECKED );
                EnableWindow( GetDlgItem( Dialog, IDC_MAP_RECONNECT ), FALSE );
            }
            SetFocus( GetDlgItem( Dialog, IDC_MAP_PATH ) );
            return TRUE;

        case WM_COMMAND:
            switch (LOWORD( wParam ))
            {
                case IDOK:
                    Context = (PCONNECT_DIALOG)GetWindowLongPtrW( Dialog, DWLP_USER );
                    Count = (INT)SendDlgItemMessageW( Dialog, IDC_MAP_DRIVE, CB_GETCOUNT, 0, 0 );
                    if (Count <= 0)
                    {
                        MessageBoxW( Dialog, L"All drive letters are in use.", L"Map Network Drive", MB_ICONERROR | MB_OK );
                        return TRUE;
                    }
                    i = (INT)SendDlgItemMessageW( Dialog, IDC_MAP_DRIVE, CB_GETCURSEL, 0, 0 );
                    if (i == CB_ERR)
                        i = 0;
                    SendDlgItemMessageW( Dialog, IDC_MAP_DRIVE, CB_GETLBTEXT, i, (LPARAM)Context->LocalName );

                    Count = GetDlgItemTextW( Dialog, IDC_MAP_PATH, Path, _countof( Path ) );
                    if (Count == 0)
                    {
                        MessageBoxW( Dialog, L"Enter the folder you want to connect to.", L"Map Network Drive", MB_ICONERROR | MB_OK );
                        return TRUE;
                    }
                    /* a bare server name is completed to a UNC name */
                    if (Path[0] == L'\\' && Path[1] != L'\\')
                    {
                        StringCchCopyW( Context->RemoteName, _countof( Context->RemoteName ), L"\\" );
                        StringCchCatW( Context->RemoteName, _countof( Context->RemoteName ), Path );
                    }
                    else if (Path[0] != L'\\')
                    {
                        StringCchCopyW( Context->RemoteName, _countof( Context->RemoteName ), L"\\\\" );
                        StringCchCatW( Context->RemoteName, _countof( Context->RemoteName ), Path );
                    }
                    else
                        StringCchCopyW( Context->RemoteName, _countof( Context->RemoteName ), Path );

                    Flags = CONNECT_INTERACTIVE;
                    if (IsDlgButtonChecked( Dialog, IDC_MAP_RECONNECT ) == BST_CHECKED)
                        Flags |= CONNECT_UPDATE_PROFILE;
                    if (IsDlgButtonChecked( Dialog, IDC_MAP_CREDENTIALS ) == BST_CHECKED)
                        Flags |= CONNECT_PROMPT;

                    Context->Resource.lpRemoteName = Context->RemoteName;
                    Context->Resource.lpLocalName = Context->LocalName;
                    AccessLength = _countof( AccessName );
                    Error = WNetUseConnectionW( Context->Connect->hwndOwner, &Context->Resource, NULL, NULL, Flags,
                                               AccessName, &AccessLength, NULL );
                    if (Error != NO_ERROR)
                    {
                        TRACE( "WNetUseConnectionW(%s) failed with %lu\n", wine_dbgstr_w(Context->RemoteName), Error );
                        ShowError( Dialog, L"Cannot connect to", Context->RemoteName, Error );
                        return TRUE;
                    }
                    TRACE( "connected %s to %s\n", wine_dbgstr_w(Context->LocalName), wine_dbgstr_w(Context->RemoteName) );
                    EndDialog( Dialog, NO_ERROR );
                    return TRUE;

                case IDCANCEL:
                    EndDialog( Dialog, (INT_PTR)-1 );
                    return TRUE;

                default:
                    break;
            }
            break;

        case WM_CLOSE:
            EndDialog( Dialog, (INT_PTR)-1 );
            return TRUE;

        default:
            break;
    }
    return FALSE;
}

/*********************************************************************
 * MPR_ConnectionDialog1W
 */
DWORD WINAPI MPR_ConnectionDialog1W( LPCONNECTDLGSTRUCTW lpConnDlgStruct )
{
    CONNECT_DIALOG Context;
    INT_PTR Result;

    TRACE( "%p\n", lpConnDlgStruct );

    if (!lpConnDlgStruct)
        return WN_BAD_POINTER;
    if (lpConnDlgStruct->cbStructure < sizeof( *lpConnDlgStruct ))
        return WN_BAD_POINTER;
    if (lpConnDlgStruct->lpConnRes && lpConnDlgStruct->lpConnRes->dwType != RESOURCETYPE_DISK)
    {
        FIXME( "resource type %lu is not supported\n", lpConnDlgStruct->lpConnRes->dwType );
        return WN_NOT_SUPPORTED;
    }

    ZeroMemory( &Context, sizeof( Context ) );
    Context.Connect = lpConnDlgStruct;
    Context.Resource.dwType = RESOURCETYPE_DISK;
    Context.Resource.dwDisplayType = RESOURCEDISPLAYTYPE_SHARE;
    Context.Resource.dwUsage = RESOURCEUSAGE_CONNECTABLE;
    if (lpConnDlgStruct->lpConnRes)
    {
        Context.Resource.lpLocalName = lpConnDlgStruct->lpConnRes->lpLocalName;
        Context.Resource.lpRemoteName = lpConnDlgStruct->lpConnRes->lpRemoteName;
        Context.Resource.lpProvider = lpConnDlgStruct->lpConnRes->lpProvider;
    }

    SetLastError( 0 );
    Result = DialogBoxParamW( GetModuleHandleW( L"mpr.dll" ), MAKEINTRESOURCEW( IDD_MAPDRIVE ),
                              lpConnDlgStruct->hwndOwner, ConnectDialogProc, (LPARAM)&Context );
    if (Result == -1 && GetLastError() != 0)
    {
        ERR( "the Map Network Drive dialog could not be created: %lu\n", GetLastError() );
        return WN_OUT_OF_MEMORY;
    }
    return (DWORD)Result;
}

/* Fills the list with the connected drive letters and their remote names */
static
VOID
FillDisconnectList(
    _In_ HWND Dialog)
{
    BYTE Buffer[16384];
    LPNETRESOURCEW Resource;
    HANDLE Enumeration;
    DWORD Count, Size, i, Error;
    WCHAR Line[MAX_PATH + 16];
    HWND List;

    List = GetDlgItem( Dialog, IDC_DISC_LIST );
    SendMessageW( List, LB_RESETCONTENT, 0, 0 );
    if (WNetOpenEnumW( RESOURCE_CONNECTED, RESOURCETYPE_DISK, 0, NULL, &Enumeration ) != NO_ERROR)
        return;

    for (;;)
    {
        Size = sizeof( Buffer );
        Count = 1;
        Error = WNetEnumResourceW( Enumeration, &Count, Buffer, &Size );
        if (Error != NO_ERROR)
            break;
        Resource = (LPNETRESOURCEW)Buffer;
        for (i = 0; i < Count; i++)
        {
            if (!Resource[i].lpLocalName || Resource[i].lpLocalName[0] == 0 ||
                Resource[i].lpLocalName[1] != L':' || Resource[i].lpLocalName[2] != 0)
                continue;
            StringCchPrintfW( Line, _countof( Line ), L"%s (%s)", Resource[i].lpLocalName,
                              Resource[i].lpRemoteName ? Resource[i].lpRemoteName : L"" );
            SendMessageW( List, LB_ADDSTRING, 0, (LPARAM)Line );
            SendMessageW( List, LB_SETITEMDATA, (WPARAM)SendMessageW( List, LB_GETCOUNT, 0, 0 ) - 1,
                          (LPARAM)Resource[i].lpLocalName[0] );
        }
    }
    WNetCloseEnum( Enumeration );
}

static
INT_PTR CALLBACK
DisconnectDialogProc(
    _In_ HWND Dialog,
    _In_ UINT Message,
    _In_ WPARAM wParam,
    _In_ LPARAM lParam)
{
    PDISCONNECT_DIALOG Context;
    HWND List;
    WCHAR Letter, LocalName[DRIVE_NAME_LENGTH];
    DWORD Error, CancelFlags;
    INT Count, i;

    switch (Message)
    {
        case WM_INITDIALOG:
            Context = (PDISCONNECT_DIALOG)lParam;
            SetWindowLongPtrW( Dialog, DWLP_USER, (LONG_PTR)Context );
            FillDisconnectList( Dialog );
            return TRUE;

        case WM_COMMAND:
            switch (LOWORD( wParam ))
            {
                case IDOK:
                    Context = (PDISCONNECT_DIALOG)GetWindowLongPtrW( Dialog, DWLP_USER );
                    List = GetDlgItem( Dialog, IDC_DISC_LIST );
                    Count = (INT)SendMessageW( List, LB_GETSELCOUNT, 0, 0 );
                    if (Count <= 0)
                    {
                        MessageBoxW( Dialog, L"Select a network drive to disconnect.", L"Disconnect Network Drives", MB_ICONINFORMATION | MB_OK );
                        return TRUE;
                    }
                    CancelFlags = 0;
                    if (Context->Flags & DISC_UPDATE_PROFILE)
                        CancelFlags |= CONNECT_UPDATE_PROFILE;
                    for (i = 0; i < (INT)SendMessageW( List, LB_GETCOUNT, 0, 0 ); i++)
                    {
                        if (SendMessageW( List, LB_GETSEL, i, 0 ) <= 0)
                            continue;
                        Letter = (WCHAR)SendMessageW( List, LB_GETITEMDATA, i, 0 );
                        LocalName[0] = Letter;
                        LocalName[1] = L':';
                        LocalName[2] = 0;
                        Error = WNetCancelConnection2W( LocalName, CancelFlags, (Context->Flags & DISC_NO_FORCE) ? FALSE : TRUE );
                        if (Error != NO_ERROR)
                        {
                            ShowError( Dialog, L"Cannot disconnect", LocalName, Error );
                            FillDisconnectList( Dialog );
                            return TRUE;
                        }
                    }
                    EndDialog( Dialog, NO_ERROR );
                    return TRUE;

                case IDCANCEL:
                    EndDialog( Dialog, (INT_PTR)-1 );
                    return TRUE;

                default:
                    break;
            }
            break;

        case WM_CLOSE:
            EndDialog( Dialog, (INT_PTR)-1 );
            return TRUE;

        default:
            break;
    }
    return FALSE;
}

/*********************************************************************
 * MPR_DisconnectDialog1W
 */
DWORD WINAPI MPR_DisconnectDialog1W( LPDISCDLGSTRUCTW lpDiscDlgStruct )
{
    DISCONNECT_DIALOG Context;
    WCHAR Text[1024];
    INT_PTR Result;
    DWORD Error, CancelFlags;

    TRACE( "%p\n", lpDiscDlgStruct );

    if (!lpDiscDlgStruct)
        return WN_BAD_POINTER;
    if (lpDiscDlgStruct->cbStructure < sizeof( *lpDiscDlgStruct ))
        return WN_BAD_POINTER;

    CancelFlags = 0;
    if (lpDiscDlgStruct->dwFlags & DISC_UPDATE_PROFILE)
        CancelFlags |= CONNECT_UPDATE_PROFILE;

    if (lpDiscDlgStruct->lpLocalName && lpDiscDlgStruct->lpLocalName[0])
    {
        /* a named drive: ask before disconnecting it */
        if (lpDiscDlgStruct->lpRemoteName)
            StringCchPrintfW( Text, _countof( Text ), L"Are you sure you want to disconnect %s (%s)?",
                              lpDiscDlgStruct->lpLocalName, lpDiscDlgStruct->lpRemoteName );
        else
            StringCchPrintfW( Text, _countof( Text ), L"Are you sure you want to disconnect %s?",
                              lpDiscDlgStruct->lpLocalName );
        if (MessageBoxW( lpDiscDlgStruct->hwndOwner, Text, L"Disconnect Network Drive", MB_ICONQUESTION | MB_YESNO ) != IDYES)
            return (DWORD)-1;

        Error = WNetCancelConnection2W( lpDiscDlgStruct->lpLocalName, CancelFlags,
                                        (lpDiscDlgStruct->dwFlags & DISC_NO_FORCE) ? FALSE : TRUE );
        if (Error != NO_ERROR)
            ShowError( lpDiscDlgStruct->hwndOwner, L"Cannot disconnect", lpDiscDlgStruct->lpLocalName, Error );
        return Error;
    }

    Context.Disconnect = lpDiscDlgStruct;
    Context.Flags = lpDiscDlgStruct->dwFlags;
    SetLastError( 0 );
    Result = DialogBoxParamW( GetModuleHandleW( L"mpr.dll" ), MAKEINTRESOURCEW( IDD_DISCONNECTDRIVE ),
                              lpDiscDlgStruct->hwndOwner, DisconnectDialogProc, (LPARAM)&Context );
    if (Result == -1 && GetLastError() != 0)
    {
        ERR( "the Disconnect Network Drive dialog could not be created: %lu\n", GetLastError() );
        return WN_OUT_OF_MEMORY;
    }
    return (DWORD)Result;
}
