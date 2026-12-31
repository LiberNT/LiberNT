/*
 *  ReactOS kernel
 *  Copyright (C) 2004 ReactOS Team
 *
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation; either version 2 of the License, or
 *  (at your option) any later version.
 *
 *  This program is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *  GNU General Public License for more details.
 *
 *  You should have received a copy of the GNU General Public License along
 *  with this program; if not, write to the Free Software Foundation, Inc.,
 *  51 Franklin Street, Fifth Floor, Boston, MA 02110-1301 USA.
 */
/*
 * COPYRIGHT:       See COPYING in the top level directory
 * PROJECT:         ReactOS system libraries
 * FILE:            dll/win32/userenv/misc.c
 * PURPOSE:         User profile code
 * PROGRAMMER:      Eric Kohl
 * COPYRIGHT:       Copyright 2026 LiberNT
 */

#include "precomp.h"
#include <sddl.h>

#include "resources.h"

#define NDEBUG
#include <debug.h>

#define COUNTDOWN_TIMER 1
#define DEFAULT_WAIT_SECONDS 30
#define MAX_WAIT_SECONDS 600
#define MAX_REPORT_LENGTH 1024

typedef struct _ERROR_BOX
{
    PCWSTR Message;
    DWORD SecondsLeft;
} ERROR_BOX, *PERROR_BOX;

SID_IDENTIFIER_AUTHORITY LocalSystemAuthority = { SECURITY_NT_AUTHORITY };

PWSTR
AppendBackslash(
    _Inout_ PWSTR Path)
{
    PWSTR End = Path + wcslen(Path);

    if (End != Path && End[-1] != L'\\')
    {
        *End++ = L'\\';
        *End = UNICODE_NULL;
    }
    return End;
}

PSECURITY_DESCRIPTOR
CreateDefaultSecurityDescriptor(VOID)
{
    PSECURITY_DESCRIPTOR Descriptor;

    if (!ConvertStringSecurityDescriptorToSecurityDescriptorW(L"D:(A;;GA;;;SY)(A;;GA;;;BA)(A;;GX;;;WD)",
                                                              SDDL_REVISION_1, &Descriptor, NULL))
    {
        return NULL;
    }
    return Descriptor;
}

static
DWORD
GetErrorBoxWait(VOID)
{
    static const PCWSTR Keys[] =
    {
        L"Software\\Policies\\Microsoft\\Windows\\System",
        L"Software\\Microsoft\\Windows NT\\CurrentVersion\\Winlogon"
    };
    DWORD Seconds, Size;
    UINT Index;

    for (Index = 0; Index < _countof(Keys); Index++)
    {
        Size = sizeof(Seconds);
        if (RegGetValueW(HKEY_LOCAL_MACHINE, Keys[Index], L"ProfileDlgTimeOut", RRF_RT_REG_DWORD,
                         NULL, &Seconds, &Size) == ERROR_SUCCESS && Size == sizeof(Seconds))
        {
            return min(Seconds, MAX_WAIT_SECONDS);
        }
    }
    return DEFAULT_WAIT_SECONDS;
}

static
VOID
CloseErrorBox(
    _In_ HWND Window)
{
    KillTimer(Window, COUNTDOWN_TIMER);
    EndDialog(Window, 0);
}

static
INT_PTR
CALLBACK
ErrorBoxProc(
    _In_ HWND Window,
    _In_ UINT Message,
    _In_ WPARAM wParam,
    _In_ LPARAM lParam)
{
    PERROR_BOX Box;

    if (Message == WM_INITDIALOG)
    {
        Box = (PERROR_BOX)lParam;
        SetWindowLongPtrW(Window, DWLP_USER, lParam);
        SetForegroundWindow(Window);
        SetDlgItemTextW(Window, IDC_ERRORDESC, Box->Message);
        SetDlgItemInt(Window, IDC_TIMEOUT, Box->SecondsLeft, FALSE);
        SetTimer(Window, COUNTDOWN_TIMER, 1000, NULL);
        return TRUE;
    }

    Box = (PERROR_BOX)GetWindowLongPtrW(Window, DWLP_USER);
    if (Box == NULL)
        return FALSE;

    if (Message == WM_TIMER && Box->SecondsLeft != 0)
    {
        if (--Box->SecondsLeft == 0)
            CloseErrorBox(Window);
        else
            SetDlgItemInt(Window, IDC_TIMEOUT, Box->SecondsLeft, FALSE);
        return TRUE;
    }

    if (Message == WM_COMMAND)
    {
        if (LOWORD(wParam) == IDCANCEL || wParam == MAKEWPARAM(IDOK, BN_CLICKED))
        {
            CloseErrorBox(Window);
            return TRUE;
        }
        if (wParam == MAKEWPARAM(IDOK, BN_KILLFOCUS))
        {
            Box->SecondsLeft = 0;
            KillTimer(Window, COUNTDOWN_TIMER);
            ShowWindow(GetDlgItem(Window, IDC_TIMEOUT), SW_HIDE);
            ShowWindow(GetDlgItem(Window, IDC_TIMEOUTSTATIC), SW_HIDE);
            return TRUE;
        }
    }
    return FALSE;
}

VOID
__cdecl
ReportError(
    _In_ DWORD dwFlags,
    _In_ PCWSTR Format,
    ...)
{
    WCHAR Message[MAX_REPORT_LENGTH];
    ERROR_BOX Box;
    va_list Arguments;

    va_start(Arguments, Format);
    StringCchVPrintfW(Message, _countof(Message), Format, Arguments);
    va_end(Arguments);

    /* TODO: write the message to the Application event log */
    DPRINT1("%S", Message);
    if (dwFlags & PI_NOUI)
        return;

    Box.Message = Message;
    Box.SecondsLeft = GetErrorBoxWait();
    if (Box.SecondsLeft != 0)
        DialogBoxParamW(hInstance, MAKEINTRESOURCEW(IDD_ERRORDLG), NULL, ErrorBoxProc, (LPARAM)&Box);
}
