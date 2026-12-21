/*
 * PROJECT:     LiberNT Remote Desktop client
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The message shown when a connection ends with an error
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <freerdp/config.h>
#include <winpr/windows.h>
#include <freerdp/error.h>
#include <assert.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include "disconnect.h"
#include "resource.h"

#define REASON_DNS_LOOKUP_FAILED 0x104
#define REASON_SOCKET_CONNECT_FAILED 0x204
#define REASON_SOCKET_CLOSED 0x904
#define PROTOCOL_FIRST 0x1000
#define EXTENDED_LIMIT 0x8000
#define REASON_LIMIT 0x4000

BOOL RdpClientDisconnectCode(UINT32 error, BOOL connected, RDPCLIENT_DISCONNECT *disconnect)
{
    UINT32 type = GET_FREERDP_ERROR_TYPE(error);
    assert(disconnect);
    disconnect->Reason = 0;
    disconnect->Extended = 0;
    if (GET_FREERDP_ERROR_CLASS(error) == FREERDP_ERROR_ERRINFO_CLASS)
    {
        if (!type || type == ERRINFO_RPC_INITIATED_DISCONNECT_BY_USER || type == ERRINFO_LOGOFF_BY_USER)
            return FALSE;
        disconnect->Reason = REASON_SOCKET_CLOSED;
        disconnect->Extended = type;
        return TRUE;
    }
    switch (error)
    {
    case FREERDP_ERROR_DNS_ERROR:
    case FREERDP_ERROR_DNS_NAME_NOT_FOUND:
        disconnect->Reason = REASON_DNS_LOOKUP_FAILED;
        return TRUE;
    case FREERDP_ERROR_CONNECT_FAILED:
    case FREERDP_ERROR_CONNECT_TRANSPORT_FAILED:
        disconnect->Reason = connected ? REASON_SOCKET_CLOSED : REASON_SOCKET_CONNECT_FAILED;
        return TRUE;
    }
    /* TODO: the messages and the new credential prompt Remote Desktop Connection shows for logon, TLS and
       security negotiation failures */
    return FALSE;
}

static BOOL LoadText(HINSTANCE instance, UINT id, WCHAR *text, size_t count)
{
    int length;
    assert(text && count > 1);
    length = LoadStringW(instance, id, text, (int)count);
    return length > 0 && (size_t)length < count - 1;
}

static BOOL Format(WCHAR *text, size_t count, const WCHAR *format, ...)
{
    va_list arguments;
    int written;
    va_start(arguments, format);
    written = _vsnwprintf(text, count, format, arguments);
    va_end(arguments);
    if (written < 0 || (size_t)written >= count)
    {
        text[0] = L'\0';
        return FALSE;
    }
    return TRUE;
}

BOOL RdpClientDisconnectText(HINSTANCE instance, const RDPCLIENT_DISCONNECT *disconnect, WCHAR *text, size_t count)
{
    WCHAR format[2048];
    assert(disconnect && text && count);
    text[0] = L'\0';
    if (disconnect->Extended < EXTENDED_LIMIT &&
        LoadText(instance, IDS_DISCONNECT_EXTENDED + disconnect->Extended, text, count))
        return TRUE;
    if (disconnect->Extended >= PROTOCOL_FIRST && disconnect->Extended < EXTENDED_LIMIT)
        return LoadText(instance, IDS_DISCONNECT_PROTOCOL, format, ARRAYSIZE(format)) &&
               Format(text, count, format, disconnect->Extended);
    if (disconnect->Reason >= REASON_LIMIT ||
        !LoadText(instance, IDS_DISCONNECT_REASON + disconnect->Reason, format, ARRAYSIZE(format)))
        return FALSE;
    return Format(text, count, format, disconnect->Host, disconnect->Host);
}

BOOL RdpClientDisconnectDetails(HINSTANCE instance, const RDPCLIENT_DISCONNECT *disconnect, WCHAR *text,
                                size_t count)
{
    const SYSTEMTIME *time;
    WCHAR format[512], stamp[64];
    UINT hour;
    assert(disconnect && text && count);
    time = &disconnect->Time;
    hour = time->wHour % 12;
    if (!hour)
        hour = 12;
    text[0] = L'\0';
    return LoadText(instance, IDS_DISCONNECT_DETAILS, format, ARRAYSIZE(format)) &&
           Format(stamp, ARRAYSIZE(stamp), L"%02u/%02u/%02u %02u:%02u:%02u %ls", time->wMonth, time->wDay,
                  time->wYear % 100, hour, time->wMinute, time->wSecond, time->wHour < 12 ? L"AM" : L"PM") &&
           Format(text, count, format, disconnect->Reason, disconnect->Extended, stamp);
}

BOOL RdpClientDisconnectDialog(HINSTANCE instance, HWND owner, const RDPCLIENT_DISCONNECT *disconnect,
                               RDPCLIENT_DISCONNECT_DIALOG *dialog)
{
    assert(disconnect && dialog);
    ZeroMemory(dialog, sizeof(*dialog));
    if (!LoadText(instance, IDS_TITLE, dialog->Title, ARRAYSIZE(dialog->Title)) ||
        !RdpClientDisconnectText(instance, disconnect, dialog->Content, ARRAYSIZE(dialog->Content)) ||
        !RdpClientDisconnectDetails(instance, disconnect, dialog->Details, ARRAYSIZE(dialog->Details)))
        return FALSE;
    dialog->Config.cbSize = sizeof(dialog->Config);
    dialog->Config.hwndParent = owner;
    dialog->Config.hInstance = instance;
    dialog->Config.dwFlags = TDF_EXPAND_FOOTER_AREA;
    dialog->Config.dwCommonButtons = TDCBF_OK_BUTTON;
    dialog->Config.pszWindowTitle = dialog->Title;
    dialog->Config.pszMainIcon = TD_ERROR_ICON;
    dialog->Config.pszContent = dialog->Content;
    dialog->Config.pszExpandedInformation = dialog->Details;
    return TRUE;
}

void RdpClientShowDisconnect(HINSTANCE instance, HWND owner, const RDPCLIENT_DISCONNECT *disconnect)
{
    RDPCLIENT_DISCONNECT_DIALOG *dialog = calloc(1, sizeof(*dialog));
    if (dialog && RdpClientDisconnectDialog(instance, owner, disconnect, dialog))
        TaskDialogIndirect(&dialog->Config, NULL, NULL, NULL);
    free(dialog);
}
