/*
 * PROJECT:     LiberNT Remote Desktop client
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The message shown when a connection ends with an error
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <windows.h>
#include <commctrl.h>

typedef struct RDPCLIENT_DISCONNECT
{
    UINT Reason;
    UINT Extended;
    SYSTEMTIME Time;
    WCHAR Host[256];
} RDPCLIENT_DISCONNECT;

typedef struct RDPCLIENT_DISCONNECT_DIALOG
{
    TASKDIALOGCONFIG Config;
    WCHAR Title[256];
    WCHAR Content[2048];
    WCHAR Details[512];
} RDPCLIENT_DISCONNECT_DIALOG;

BOOL RdpClientDisconnectCode(UINT32 error, BOOL connected, RDPCLIENT_DISCONNECT *disconnect);
BOOL RdpClientDisconnectText(HINSTANCE instance, const RDPCLIENT_DISCONNECT *disconnect, WCHAR *text, size_t count);
BOOL RdpClientDisconnectDetails(HINSTANCE instance, const RDPCLIENT_DISCONNECT *disconnect, WCHAR *text,
                                size_t count);
BOOL RdpClientDisconnectDialog(HINSTANCE instance, HWND owner, const RDPCLIENT_DISCONNECT *disconnect,
                               RDPCLIENT_DISCONNECT_DIALOG *dialog);
void RdpClientShowDisconnect(HINSTANCE instance, HWND owner, const RDPCLIENT_DISCONNECT *disconnect);
