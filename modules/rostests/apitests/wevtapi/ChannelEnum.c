/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Enumeration of local event channels
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <winbase.h>
#include <winevt.h>

START_TEST(ChannelEnum)
{
    EVT_HANDLE First, Second, Invalid;
    WCHAR Name[1024], Other[1024];
    DWORD Required = 0, Used, Error;
    ULONG Application = 0, Security = 0, System = 0, Parameters = 0;
    BOOL Result;

    SetLastError(0xdeadbeef);
    Invalid = EvtOpenChannelEnum(NULL, 1);
    Error = GetLastError();
    ok(!Invalid && Error == ERROR_INVALID_PARAMETER, "Reserved flags returned %p, error %lu\n", Invalid, Error);
    if (Invalid)
        EvtClose(Invalid);

    SetLastError(0xdeadbeef);
    Result = EvtClose(NULL);
    Error = GetLastError();
    ok(!Result && Error == ERROR_INVALID_HANDLE, "EvtClose(NULL) returned %d, error %lu\n", Result, Error);

    SetLastError(0xdeadbeef);
    First = EvtOpenChannelEnum(NULL, 0);
    Error = GetLastError();
    ok(First && Error == ERROR_SUCCESS, "EvtOpenChannelEnum returned %p, error %lu\n", First, Error);
    if (!First)
        return;

    Second = EvtOpenChannelEnum(NULL, 0);
    ok(Second && Second != First, "Second enumerator %p, first %p\n", Second, First);
    if (!Second || Second == First)
    {
        EvtClose(First);
        return;
    }

    Result = EvtNextChannelPath(First, 0, NULL, &Required);
    Error = GetLastError();
    ok(!Result && Error == ERROR_INSUFFICIENT_BUFFER, "Size query returned %d, error %lu\n", Result, Error);
    ok(Required > 1 && Required < ARRAYSIZE(Name), "Required %lu characters\n", Required);
    if (Required <= 1 || Required >= ARRAYSIZE(Name))
        goto Cleanup;

    Name[0] = 0xaaaa;
    Used = 0;
    Result = EvtNextChannelPath(First, Required - 1, Name, &Used);
    Error = GetLastError();
    ok(!Result && Error == ERROR_INSUFFICIENT_BUFFER, "Short buffer returned %d, error %lu\n", Result, Error);
    ok(Used == Required && Name[0] == 0xaaaa, "Used %lu of %lu, first character %04x\n", Used, Required, Name[0]);

    Name[Required] = 0xaaaa;
    Name[Required - 1] = 0xaaaa;
    Result = EvtNextChannelPath(First, Required, Name, &Used);
    Error = GetLastError();
    ok(Result && Error == ERROR_SUCCESS, "Exact buffer returned %d, error %lu\n", Result, Error);
    ok(Used == Required && !Name[Required - 1] && Name[Required] == 0xaaaa, "Incorrect termination, used %lu of %lu\n", Used, Required);
    if (!Result || Name[Required - 1])
        goto Cleanup;

    Result = EvtNextChannelPath(Second, ARRAYSIZE(Other), Other, &Used);
    ok(Result && Used == Required && !wcsncmp(Other, Name, Required), "Enumerators disagree, used %lu of %lu\n", Used, Required);
    do
    {
        if (!_wcsicmp(Name, L"Application"))
            ++Application;
        if (!_wcsicmp(Name, L"Security"))
            ++Security;
        if (!_wcsicmp(Name, L"System"))
            ++System;
        if (!_wcsicmp(Name, L"Parameters"))
            ++Parameters;
        Used = 0xdeadbeef;
        Name[0] = 0xaaaa;
        Name[ARRAYSIZE(Name) - 1] = 0;
        Result = EvtNextChannelPath(First, ARRAYSIZE(Name), Name, &Used);
        Error = GetLastError();
    } while (Result);
    ok(Error == ERROR_NO_MORE_ITEMS, "Enumeration ended with error %lu\n", Error);
    ok(Name[0] == 0xaaaa && Used == 0xdeadbeef, "End of enumeration modified output\n");
    ok(Application == 1 && Security == 1 && System == 1 && !Parameters,
       "Application %lu, Security %lu, System %lu, Parameters %lu\n", Application, Security, System, Parameters);
    Result = EvtNextChannelPath(First, 0, NULL, &Used);
    Error = GetLastError();
    ok(!Result && Error == ERROR_NO_MORE_ITEMS, "Repeated end returned %d, error %lu\n", Result, Error);

Cleanup:
    Result = EvtClose(First);
    Error = GetLastError();
    ok(Result && Error == ERROR_SUCCESS, "Close returned %d, error %lu\n", Result, Error);
    Result = EvtNextChannelPath(First, ARRAYSIZE(Name), Name, &Used);
    Error = GetLastError();
    ok(!Result && Error == ERROR_INVALID_HANDLE, "Closed handle returned %d, error %lu\n", Result, Error);
    Result = EvtClose(First);
    Error = GetLastError();
    ok(!Result && Error == ERROR_INVALID_HANDLE, "Second close returned %d, error %lu\n", Result, Error);
    Result = EvtNextChannelPath(Second, ARRAYSIZE(Other), Other, &Used);
    ok(Result, "The other enumerator stopped, error %lu\n", GetLastError());
    Result = EvtClose(Second);
    ok(Result, "Closing the second enumerator failed, error %lu\n", GetLastError());
}
