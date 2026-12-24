/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     IP Helper error messages and buffer lengths
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <iphlpapi.h>
#include <winnls.h>

typedef DWORD (WINAPI *GetIpErrorStringFunc)(IP_STATUS, PWSTR, PDWORD);

static const DWORD LastErrorMarker = 0x1234;
static const WCHAR BufferMarker = L'~';

static void
CheckLength(GetIpErrorStringFunc GetString, IP_STATUS Code, PCWSTR Expected, BOOL English)
{
    WCHAR Buffer[128];
    DWORD Size, Required, Result, LastError;
    UINT Index;

    for (Index = 0; Index < ARRAY_SIZE(Buffer); ++Index)
        Buffer[Index] = BufferMarker;
    Size = 0;
    SetLastError(LastErrorMarker);
    Result = GetString(Code, Buffer, &Size);
    LastError = GetLastError();
    ok(Result == ERROR_INSUFFICIENT_BUFFER, "Status %lu sizing returned %lu\n", Code, Result);
    ok(LastError == LastErrorMarker, "Status %lu sizing changed last error to %lu\n", Code, LastError);
    ok(Buffer[0] == BufferMarker, "Status %lu sizing changed the buffer\n", Code);
    ok(Size > 0 && Size < ARRAY_SIZE(Buffer) - 1, "Status %lu requires %lu characters\n", Code, Size);
    if (Result != ERROR_INSUFFICIENT_BUFFER || !Size || Size >= ARRAY_SIZE(Buffer) - 1)
        return;
    Required = Size;
    if (English)
        ok(Required == (DWORD)lstrlenW(Expected), "Status %lu requires %lu characters, expected %d\n",
           Code, Required, lstrlenW(Expected));

    Size = Required - 1;
    Result = GetString(Code, Buffer, &Size);
    ok(Result == ERROR_INSUFFICIENT_BUFFER, "Status %lu one-short result is %lu\n", Code, Result);
    ok(Size == Required, "Status %lu one-short size is %lu, expected %lu\n", Code, Size, Required);
    ok(Buffer[0] == BufferMarker, "Status %lu one-short call changed the buffer\n", Code);

    Size = Required;
    SetLastError(LastErrorMarker);
    Result = GetString(Code, Buffer, &Size);
    LastError = GetLastError();
    ok(Result == NO_ERROR, "Status %lu exact-size result is %lu\n", Code, Result);
    ok(Size == Required, "Status %lu exact-size call changed size to %lu\n", Code, Size);
    ok(LastError == LastErrorMarker, "Status %lu exact-size call changed last error to %lu\n", Code, LastError);
    ok(Buffer[Required] == 0, "Status %lu has no terminator at offset %lu\n", Code, Required);
    ok(Buffer[Required + 1] == BufferMarker, "Status %lu wrote beyond the terminator\n", Code);
    if (English && Buffer[Required] == 0)
        ok(!lstrcmpW(Buffer, Expected), "Status %lu returned %s, expected %s\n",
           Code, wine_dbgstr_w(Buffer), wine_dbgstr_w(Expected));
}

START_TEST(GetIpErrorString)
{
    static const struct
    {
        IP_STATUS Code;
        PCWSTR Text;
    } Cases[] =
    {
        {IP_BUF_TOO_SMALL, L"Buffer too small. "},
        {IP_DEST_NO_ROUTE, L"No route to destination. "},
        {IP_DEST_ADDR_UNREACHABLE, L"Destination address unreachable. "},
        {IP_DEST_PROHIBITED, L"Communication prohibited. "},
        {IP_PACKET_TOO_BIG, L"Packet too big and can't fragment. "},
        {IP_REQ_TIMED_OUT, L"Request timed out. "},
        {IP_HOP_LIMIT_EXCEEDED, L"Hop limit exceeded. "},
        {IP_DEST_SCOPE_MISMATCH, L"Source address scope too small. "},
        {IP_SUCCESS, L"General failure. "},
        {IP_GENERAL_FAILURE, L"General failure. "},
        {IP_UNLOAD, L"General failure. "},
        {1234, L"General failure. "},
    };
    HMODULE Module = GetModuleHandleW(L"iphlpapi.dll");
    GetIpErrorStringFunc GetString;
    BOOL English = PRIMARYLANGID(GetUserDefaultUILanguage()) == LANG_ENGLISH;
    WCHAR Buffer[128];
    DWORD Size = ARRAY_SIZE(Buffer) - 1, Result;
    UINT Index;

    ok(Module != NULL, "iphlpapi is not loaded\n");
    if (!Module)
        return;
    GetString = (GetIpErrorStringFunc)GetProcAddress(Module, "GetIpErrorString");
    ok(GetString != NULL, "Missing iphlpapi GetIpErrorString export\n");
    if (!GetString)
        return;

    for (Index = 0; Index < ARRAY_SIZE(Cases); ++Index)
        CheckLength(GetString, Cases[Index].Code, Cases[Index].Text, English);

    Result = GetString(IP_REQ_TIMED_OUT, Buffer, &Size);
    ok(Result == NO_ERROR, "With spare capacity the result is %lu\n", Result);
    ok(Size == ARRAY_SIZE(Buffer) - 1, "With spare capacity size became %lu\n", Size);
}
