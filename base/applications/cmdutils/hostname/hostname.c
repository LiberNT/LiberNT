/*
 * PROJECT:     LiberNT Hostname Command
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Print the network name of this computer
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdarg.h>
#include <stdio.h>
#include <wchar.h>

#include <winsock2.h>
#include <windows.h>

#include "resource.h"

#define HOSTNAME_NAME_LENGTH 256
#define HOSTNAME_TEXT_LENGTH 1024

static WCHAR Format[HOSTNAME_TEXT_LENGTH];
static WCHAR Message[HOSTNAME_TEXT_LENGTH];
static WCHAR Reason[HOSTNAME_TEXT_LENGTH];
static CHAR Bytes[3 * HOSTNAME_TEXT_LENGTH];

static VOID
WriteText(DWORD StdHandle, PCWSTR Text, size_t Length, UINT CodePage)
{
    HANDLE Handle = GetStdHandle(StdHandle);
    DWORD Mode, Written;
    int Size;

    if (!Handle || Handle == INVALID_HANDLE_VALUE || !Length)
        return;
    if (GetConsoleMode(Handle, &Mode))
    {
        WriteConsoleW(Handle, Text, (DWORD)Length, &Written, NULL);
        return;
    }
    Size = WideCharToMultiByte(CodePage, 0, Text, (int)Length, Bytes, sizeof(Bytes), NULL, NULL);
    if (Size > 0)
        WriteFile(Handle, Bytes, (DWORD)Size, &Written, NULL);
}

static VOID
Print(DWORD StdHandle, UINT Id, ...)
{
    va_list Arguments;
    int Length;

    if (LoadStringW(GetModuleHandleW(NULL), Id, Format, ARRAYSIZE(Format)) <= 0)
        return;
    va_start(Arguments, Id);
    Length = _vsnwprintf(Message, ARRAYSIZE(Message) - 1, Format, Arguments);
    va_end(Arguments);
    if (Length < 0)
        Length = ARRAYSIZE(Message) - 1;
    Message[Length] = UNICODE_NULL;
    WriteText(StdHandle, Message, (size_t)Length, CP_ACP);
}

static PCWSTR
ErrorText(DWORD Error)
{
    DWORD Length = FormatMessageW(FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, NULL, Error, 0, Reason,
                                  ARRAYSIZE(Reason), NULL);

    while (Length && (Reason[Length - 1] == L'\r' || Reason[Length - 1] == L'\n'))
        --Length;
    if (!Length)
        _snwprintf(Reason, ARRAYSIZE(Reason) - 1, L"%lu", Error);
    else
        Reason[Length] = UNICODE_NULL;
    Reason[ARRAYSIZE(Reason) - 1] = UNICODE_NULL;
    return Reason;
}

static int
PrintHostName(VOID)
{
    WSADATA Data;
    CHAR Cluster[HOSTNAME_NAME_LENGTH + 1];
    WCHAR Name[HOSTNAME_NAME_LENGTH + 2];
    DWORD Size;
    int Error, Length;

    Error = WSAStartup(MAKEWORD(2, 2), &Data);
    if (Error)
    {
        /* FIXME: the text after the prefix was not observed; the system message for the error is used */
        Print(STD_ERROR_HANDLE, IDS_WSA_FAILED, ErrorText((DWORD)Error));
        return 1;
    }
    Size = GetEnvironmentVariableA("_CLUSTER_NETWORK_NAME_", Cluster, ARRAYSIZE(Cluster));
    if (Size >= ARRAYSIZE(Cluster))
        Error = WSAEFAULT;
    else if (Size)
    {
        if (!MultiByteToWideChar(CP_ACP, 0, Cluster, -1, Name, ARRAYSIZE(Name)))
            Error = GetLastError();
    }
    else if (GetHostNameW(Name, HOSTNAME_NAME_LENGTH + 1))
        Error = WSAGetLastError();
    WSACleanup();
    if (Error == WSAEFAULT)
    {
        Print(STD_ERROR_HANDLE, IDS_BAD_ADDRESS);
        return 1;
    }
    if (Error)
    {
        /* FIXME: the text after the prefix was not observed; the system message for the error is used */
        Print(STD_ERROR_HANDLE, IDS_GET_FAILED, ErrorText((DWORD)Error));
        return 1;
    }
    Name[HOSTNAME_NAME_LENGTH] = UNICODE_NULL;
    Length = (int)wcslen(Name);
    Name[Length++] = L'\r';
    Name[Length++] = L'\n';
    WriteText(STD_OUTPUT_HANDLE, Name, (size_t)Length, CP_OEMCP);
    return 0;
}

int
wmain(int argc, WCHAR *argv[])
{
    if (argc < 2)
        return PrintHostName();
    /* Only the first argument counts: a help switch there prints the help, anything else asks to set the name. */
    if ((argv[1][0] == L'-' || argv[1][0] == L'/') && argv[1][1] == L'?')
    {
        Print(STD_OUTPUT_HANDLE, IDS_HELP);
        return 1;
    }
    Print(STD_ERROR_HANDLE, IDS_NO_SET);
    return 1;
}
