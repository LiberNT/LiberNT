/*
 * PROJECT:     LiberNT Setup API
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Thread log tokens and the SetupAPI text logs
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "setupapi_private.h"
#include <stdio.h>

#ifndef LOGTOKEN_TYPE_MASK
#define LOGTOKEN_TYPE_MASK        3
#define LOGTOKEN_UNSPECIFIED      0
#define LOGTOKEN_NO_LOG           1
#define LOGTOKEN_SETUPAPI_APPLOG  2
#define LOGTOKEN_SETUPAPI_DEVLOG  3
#endif

static DWORD ThreadLogTokenSlot = TLS_OUT_OF_INDEXES;

static DWORD
GetThreadLogTokenSlot(VOID)
{
    DWORD Slot = ThreadLogTokenSlot;

    if (Slot == TLS_OUT_OF_INDEXES)
    {
        Slot = TlsAlloc();
        if (Slot == TLS_OUT_OF_INDEXES)
            return Slot;
        if (InterlockedCompareExchange((LONG *)&ThreadLogTokenSlot, (LONG)Slot, (LONG)TLS_OUT_OF_INDEXES) != (LONG)TLS_OUT_OF_INDEXES)
        {
            TlsFree(Slot);
            Slot = ThreadLogTokenSlot;
        }
    }
    return Slot;
}

SP_LOG_TOKEN WINAPI
SetupGetThreadLogToken(VOID)
{
    DWORD Slot = GetThreadLogTokenSlot();
    SP_LOG_TOKEN *Token;

    if (Slot == TLS_OUT_OF_INDEXES || !(Token = TlsGetValue(Slot)))
        return LOGTOKEN_UNSPECIFIED;
    return *Token;
}

VOID WINAPI
SetupSetThreadLogToken(IN SP_LOG_TOKEN LogToken)
{
    DWORD Slot = GetThreadLogTokenSlot();
    SP_LOG_TOKEN *Token;

    if (Slot == TLS_OUT_OF_INDEXES)
        return;
    Token = TlsGetValue(Slot);
    if (!Token)
    {
        if (LogToken == LOGTOKEN_UNSPECIFIED || !(Token = HeapAlloc(GetProcessHeap(), 0, sizeof(*Token))))
            return;
        TlsSetValue(Slot, Token);
    }
    *Token = LogToken;
}

static VOID
AppendLogLine(IN SP_LOG_TOKEN LogToken, IN PCSTR Text)
{
    WCHAR Path[MAX_PATH];
    HANDLE File;
    DWORD Written, Length;
    PCWSTR Name;

    if (LogToken == LOGTOKEN_UNSPECIFIED)
        LogToken = SetupGetThreadLogToken();
    switch (LogToken & LOGTOKEN_TYPE_MASK)
    {
        case LOGTOKEN_NO_LOG:
            return;
        case LOGTOKEN_SETUPAPI_DEVLOG:
            Name = L"\\inf\\setupapi.dev.log";
            break;
        default:
            Name = L"\\inf\\setupapi.app.log";
            break;
    }

    Length = GetSystemWindowsDirectoryW(Path, ARRAY_SIZE(Path));
    if (!Length || Length + lstrlenW(Name) >= ARRAY_SIZE(Path))
        return;
    lstrcatW(Path, Name);

    File = CreateFileW(Path, FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_ALWAYS,
                       FILE_ATTRIBUTE_NORMAL, NULL);
    if (File == INVALID_HANDLE_VALUE)
        return;
    WriteFile(File, Text, lstrlenA(Text), &Written, NULL);
    WriteFile(File, "\r\n", 2, &Written, NULL);
    CloseHandle(File);
}

VOID __cdecl
SetupWriteTextLog(IN SP_LOG_TOKEN LogToken, IN DWORD Category, IN DWORD Flags, IN PCSTR MessageStr, ...)
{
    CHAR Line[1024];
    va_list Args;

    UNREFERENCED_PARAMETER(Category);
    UNREFERENCED_PARAMETER(Flags);

    if (!MessageStr)
        return;
    va_start(Args, MessageStr);
    _vsnprintf(Line, ARRAY_SIZE(Line) - 1, MessageStr, Args);
    va_end(Args);
    Line[ARRAY_SIZE(Line) - 1] = 0;
    AppendLogLine(LogToken, Line);
}

VOID __cdecl
SetupWriteTextLogError(IN SP_LOG_TOKEN LogToken, IN DWORD Category, IN DWORD LogFlags, IN DWORD Error, IN PCSTR MessageStr, ...)
{
    CHAR Line[1024];
    va_list Args;
    int Length;

    UNREFERENCED_PARAMETER(Category);
    UNREFERENCED_PARAMETER(LogFlags);

    if (!MessageStr)
        return;
    va_start(Args, MessageStr);
    Length = _vsnprintf(Line, ARRAY_SIZE(Line) - 32, MessageStr, Args);
    va_end(Args);
    if (Length < 0)
        Length = ARRAY_SIZE(Line) - 32;
    _snprintf(Line + Length, 31, " Error %lu (0x%08lx)", Error, Error);
    Line[ARRAY_SIZE(Line) - 1] = 0;
    AppendLogLine(LogToken, Line);
}

VOID WINAPI
SetupWriteTextLogInfLine(IN SP_LOG_TOKEN LogToken, IN DWORD Flags, IN HINF InfHandle, IN PINFCONTEXT Context)
{
    CHAR Line[1024];
    DWORD Size = 0;

    UNREFERENCED_PARAMETER(Flags);
    UNREFERENCED_PARAMETER(InfHandle);

    if (!Context || !SetupGetLineTextA(Context, NULL, NULL, NULL, Line, ARRAY_SIZE(Line), &Size))
        return;
    AppendLogLine(LogToken, Line);
}
