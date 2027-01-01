/*
 * PROJECT:     ntdll_apitest
 * LICENSE:     GPL-2.0+ (https://spdx.org/licenses/GPL-2.0+)
 * PURPOSE:     Tests for RtlQueryTimeZoneInformation
 * COPYRIGHT:   Copyright 2018 Doug Lyons
 */

#include "precomp.h"
#include <winreg.h>

static NTSTATUS (WINAPI *pRtlQueryTimeZoneInformation)( RTL_TIME_ZONE_INFORMATION *);

static void test_RtlQueryTimeZoneInformation(void)
{
    RTL_TIME_ZONE_INFORMATION tzinfo, current;
    NTSTATUS status;
    TIME_ZONE_INFORMATION tziOld, tziNew, tziTest;
    DWORD dwRet;

    // Retrieve the current time zone information

    dwRet = GetTimeZoneInformation(&tziOld);

    ok(dwRet == TIME_ZONE_ID_STANDARD || dwRet == TIME_ZONE_ID_UNKNOWN || dwRet == TIME_ZONE_ID_DAYLIGHT,
        "Get Time Zone Name failed with error = %ld.\n", GetLastError());

    // Adjust the time zone information

    ZeroMemory(&tziNew, sizeof(tziNew));
    tziNew.Bias = 360;
    wcscpy(tziNew.StandardName, L"Test Standard Zone");
    tziNew.StandardDate.wMonth = 11;
    tziNew.StandardDate.wDayOfWeek = 5;
    tziNew.StandardDate.wDay = 3;
    tziNew.StandardDate.wHour = 2;
    tziNew.StandardBias = 120;

    wcscpy(tziNew.DaylightName, L"Test Daylight Zone");
    tziNew.DaylightDate.wMonth = 4;
    tziNew.DaylightDate.wDayOfWeek = 6;
    tziNew.DaylightDate.wDay = 2;
    tziNew.DaylightDate.wHour = 2;
    tziNew.DaylightBias = -60;

    // Set up SetLastError with known value for later testing

    SetLastError(0xDEADBEEF);

    ok(SetTimeZoneInformation(&tziNew) ,
        "Set Time Zone Information failed with error = %ld.\n", GetLastError());

    // if we got an error the function failed, so there is not much else we can do

    if(GetLastError() != 0xDEADBEEF)
    {
        win_skip("SetTimeZoneInformation() is not available, so tests cannot be run.\n");
        return;
    }

    // Retrieve and display the newly set time zone information

    dwRet = GetTimeZoneInformation(&tziTest);

    ok(dwRet == TIME_ZONE_ID_STANDARD || dwRet == TIME_ZONE_ID_UNKNOWN || dwRet == TIME_ZONE_ID_DAYLIGHT,
        "Get Time Zone Information Returned failed with error = %ld.\n", GetLastError());

    ok(!wcscmp(tziTest.StandardName, tziNew.StandardName),
        "Standard Time Zone Name = %ls, expected %ls.\n", tziTest.StandardName, tziNew.StandardName);

    ok(!wcscmp(tziTest.DaylightName, tziNew.DaylightName),
        "Standard Time Zone Name = %ls, expected %ls.\n", tziTest.DaylightName, tziNew.DaylightName);

    /* test RtlQueryTimeZoneInformation returns a TIME_ZONE_INFORMATION structure */

    if (!pRtlQueryTimeZoneInformation)
    {
        win_skip("pRtlQueryTimeZoneInformation() fails, so tests cannot be run.\n");
        return;
    }

    /* Clear Time Zone Info field */
    memset(&tzinfo, 0, sizeof(tzinfo));

    /* Read Time Zone Info */
    status = pRtlQueryTimeZoneInformation(&tzinfo);
    ok(status == STATUS_SUCCESS, "pRtlQueryTimeZoneInformation failed, got %08lx\n", status);

    /* Check for the Daylight Date Info */
    ok(tzinfo.DaylightDate.Month == 4, "tzinfo.DaylightDate.wMonth expected '4', got '%d'.\n", tzinfo.DaylightDate.Month);
    ok(tzinfo.DaylightDate.Day == 2, "tzinfo.DaylightDate.wDay expected '2', got '%d'.\n", tzinfo.DaylightDate.Day);
    ok(tzinfo.DaylightDate.Weekday == 6, "tzinfo.DaylightDate.wDayOfWeek expected '6', got '%d'.\n", tzinfo.DaylightDate.Weekday);
    ok(tzinfo.DaylightDate.Year == 0, "tzinfo.DaylightDate.wYear expected '0', got '%d'.\n", tzinfo.DaylightDate.Year);

    /* Check for the Standard Data Info */
    ok(tzinfo.StandardDate.Month == 11, "tzinfo.StandardDate.wMonth expected '11', got '%d'.\n", tzinfo.StandardDate.Month);
    ok(tzinfo.StandardDate.Day == 3, "tzinfo.StandardDate.wDay expected '3', got '%d'.\n", tzinfo.StandardDate.Day);
    ok(tzinfo.StandardDate.Weekday == 5, "tzinfo.StandardDate.wDayOfWeek expected '5', got '%d'.\n", tzinfo.StandardDate.Weekday);
    ok(tzinfo.StandardDate.Year == 0, "tzinfo.StandardDate.wYear expected '0', got '%d'.\n", tzinfo.StandardDate.Year);

    /* Check for the Bias Info */
    ok(tzinfo.Bias == 360, "tzinfo.Bias expected '360', got '%ld'.\n", tzinfo.Bias);
    ok(tzinfo.DaylightBias == -60, "tzinfo.DaylightBias expected '-60', got '%ld'.\n", tzinfo.DaylightBias);
    ok(tzinfo.StandardBias == 120, "tzinfo.StandardBias expected '120', got '%ld'.\n", tzinfo.StandardBias);

    /* The kernel keeps the same order, and a program gets its own dates back */
    status = NtQuerySystemInformation(SystemCurrentTimeZoneInformation, &current, sizeof(current), NULL);
    ok(status == STATUS_SUCCESS, "NtQuerySystemInformation failed, got %08lx\n", status);
    ok(!memcmp(&current.DaylightDate, &tzinfo.DaylightDate, sizeof(TIME_FIELDS)), "The kernel has another daylight date.\n");
    ok(!memcmp(&current.StandardDate, &tzinfo.StandardDate, sizeof(TIME_FIELDS)), "The kernel has another standard date.\n");
    ok(!memcmp(&tziTest.DaylightDate, &tziNew.DaylightDate, sizeof(SYSTEMTIME)), "Another daylight date came back.\n");
    ok(!memcmp(&tziTest.StandardDate, &tziNew.StandardDate, sizeof(SYSTEMTIME)), "Another standard date came back.\n");

    // Restore the original time zone information and put things back like we found them originally
    ok(SetTimeZoneInformation(&tziOld),
        "Set Time Zone Information failed with error = %ld.\n", GetLastError());

}


START_TEST(RtlQueryTimeZoneInformation)
{
    /* Test modeled after reactos\modules\rostests\winetests\ntdll\time.c for Vista+ */
    HMODULE mod = GetModuleHandleA("ntdll.dll");
    RTL_TIME_ZONE_INFORMATION Current;
    BOOLEAN WasEnabled = FALSE;
    BOOLEAN Ignored;
    NTSTATUS Status;

    pRtlQueryTimeZoneInformation = (void *)GetProcAddress(mod, "RtlQueryTimeZoneInformation");

    Status = NtQuerySystemInformation(SystemCurrentTimeZoneInformation, &Current, sizeof(Current), NULL);
    ok_ntstatus(Status, STATUS_SUCCESS);

    Status = RtlAdjustPrivilege(SE_TIME_ZONE_PRIVILEGE, FALSE, FALSE, &WasEnabled);
    if (!NT_SUCCESS(Status))
    {
        skip("Cannot adjust SeTimeZonePrivilege (Status 0x%08lx)\n", Status);
        return;
    }

    Status = NtSetSystemInformation(SystemCurrentTimeZoneInformation, &Current, sizeof(Current));
    ok_ntstatus(Status, STATUS_PRIVILEGE_NOT_HELD);

    RtlAdjustPrivilege(SE_TIME_ZONE_PRIVILEGE, TRUE, FALSE, &Ignored);

    test_RtlQueryTimeZoneInformation();

    RtlAdjustPrivilege(SE_TIME_ZONE_PRIVILEGE, WasEnabled, FALSE, &Ignored);
}

typedef NTSTATUS (NTAPI *TIME_CONVERSION)(PLARGE_INTEGER, PLARGE_INTEGER);

START_TEST(RtlTimeZoneConversion)
{
    static const LONGLONG Times[] = {116444736001234567LL, 132537600000000001LL};
    HMODULE Ntdll = GetModuleHandleW(L"ntdll.dll");
    TIME_CONVERSION LocalToSystem = (TIME_CONVERSION)GetProcAddress(Ntdll, "RtlLocalTimeToSystemTime");
    TIME_CONVERSION SystemToLocal = (TIME_CONVERSION)GetProcAddress(Ntdll, "RtlSystemTimeToLocalTime");
    TIME_ZONE_INFORMATION Zone;
    DWORD ZoneId;
    LONGLONG Bias;

    if (!LocalToSystem || !SystemToLocal)
    {
        skip("NTDLL time zone conversion functions are unavailable\n");
        return;
    }

    ZoneId = GetTimeZoneInformation(&Zone);
    if (ZoneId == TIME_ZONE_ID_INVALID)
    {
        skip("Current time zone is unavailable\n");
        return;
    }

    Bias = Zone.Bias;
    if (ZoneId == TIME_ZONE_ID_STANDARD)
        Bias += Zone.StandardBias;
    else if (ZoneId == TIME_ZONE_ID_DAYLIGHT)
        Bias += Zone.DaylightBias;
    Bias *= 600000000LL;

    for (unsigned int Index = 0; Index < ARRAY_SIZE(Times); ++Index)
    {
        LARGE_INTEGER SystemTime, LocalTime, Result;
        NTSTATUS Status;

        SystemTime.QuadPart = Times[Index];
        LocalTime.QuadPart = Times[Index] - Bias;
        Result.QuadPart = -1;
        Status = SystemToLocal(&SystemTime, &Result);
        ok(Status == STATUS_SUCCESS && Result.QuadPart == LocalTime.QuadPart,
           "Case %u: SystemToLocal returned %#lx and %lld ticks, expected %lld ticks\n",
           Index, (ULONG)Status, Result.QuadPart, LocalTime.QuadPart);

        Result.QuadPart = -1;
        Status = LocalToSystem(&LocalTime, &Result);
        ok(Status == STATUS_SUCCESS && Result.QuadPart == SystemTime.QuadPart,
           "Case %u: LocalToSystem returned %#lx and %lld ticks, expected %lld ticks\n",
           Index, (ULONG)Status, Result.QuadPart, SystemTime.QuadPart);
    }
}

START_TEST(RtlCutoverTimeToSystemTime)
{
    static const struct
    {
        TIME_FIELDS Fields;
        LONGLONG CurrentTicks;
        LONGLONG CutoverTicks;
    } Cases[] =
    {
        {{2023, 1, 1, 0, 0, 0, 0, 0}, 133485408000000000LL, 133170048000000000LL},
        {{2024, 2, 29, 1, 2, 3, 4, 4}, 133485408000000000LL, 133536421230040000LL},
        {{0, 3, 2, 2, 3, 4, 5, 0}, 133485408000000000LL, 133545097840050000LL},
        {{0, 10, 5, 0, 30, 0, 1, 4}, 133801632000000000LL, 134062578000010000LL},
    };

    for (unsigned int Index = 0; Index < ARRAY_SIZE(Cases); ++Index)
    {
        TIME_FIELDS Fields = Cases[Index].Fields;
        LARGE_INTEGER Current, Result;
        BOOLEAN Success;

        Current.QuadPart = Cases[Index].CurrentTicks;
        Result.QuadPart = -1;
        Success = RtlCutoverTimeToSystemTime(&Fields, &Result, &Current, TRUE);
        ok(Success && Result.QuadPart == Cases[Index].CutoverTicks,
           "Case %u: returned %u and %lld ticks, expected %lld ticks\n",
           Index, (unsigned int)Success, Result.QuadPart, Cases[Index].CutoverTicks);
    }

    {
        TIME_FIELDS Fixed = {2023, 1, 1, 0, 0, 0, 0, 0};
        TIME_FIELDS LastSunday = {0, 3, 5, 1, 0, 0, 0, 0};
        LARGE_INTEGER Current, Result;
        BOOLEAN Success;

        Current.QuadPart = 133564896000000000LL; /* 2024-04-02 */
        Result.QuadPart = -1;
        Success = RtlCutoverTimeToSystemTime(&Fixed, &Result, &Current, FALSE);
        ok(!Success && Result.QuadPart == 133170048000000000LL,
           "Past fixed transition returned %u, %lld ticks\n", (unsigned int)Success, Result.QuadPart);
        Success = RtlCutoverTimeToSystemTime(&LastSunday, &Result, &Current, FALSE);
        ok(Success && Result.QuadPart == 133877700000000000LL,
           "Next last Sunday returned %u, %lld ticks\n", (unsigned int)Success, Result.QuadPart);
    }
}

static LSTATUS
SetZoneValue(_In_ HKEY Key, _In_ PCWSTR Name, _In_ ULONG Type, _In_ LPCVOID Data, _In_ ULONG Size)
{
    return RegSetValueExW(Key, Name, 0, Type, Data, Size);
}

START_TEST(RtlSetTimeZoneInformation)
{
    static const WCHAR LongName[] = L"0123456789012345678901234567890123456789";
    static const PCWSTR Names[] =
    {
        L"Bias", L"StandardName", L"StandardBias", L"StandardStart", L"DaylightName", L"DaylightBias", L"DaylightStart",
        L"TimeZoneKeyName", L"DynamicDaylightTimeDisabled", L"ActiveTimeBias"
    };
    struct
    {
        LSTATUS Error;
        ULONG Type;
        ULONG Size;
        BYTE Data[512];
    } Saved[RTL_NUMBER_OF(Names)];
    NTSTATUS (NTAPI *SetDynamic)(PRTL_DYNAMIC_TIME_ZONE_INFORMATION);
    RTL_DYNAMIC_TIME_ZONE_INFORMATION Dynamic, Source;
    RTL_TIME_ZONE_INFORMATION Zone, Read;
    ULONG Index, Type, Size, Value;
    WCHAR Text[128];
    NTSTATUS Status;
    LSTATUS Error;
    HKEY Key;

    Error = RegOpenKeyExW(HKEY_LOCAL_MACHINE, L"SYSTEM\\CurrentControlSet\\Control\\TimeZoneInformation", 0,
                          KEY_QUERY_VALUE | KEY_SET_VALUE, &Key);
    if (Error)
    {
        skip("Cannot write the time zone key (error %ld)\n", Error);
        return;
    }

    for (Index = 0; Index < RTL_NUMBER_OF(Names); ++Index)
    {
        Saved[Index].Size = sizeof(Saved[Index].Data);
        Saved[Index].Error = RegQueryValueExW(Key, Names[Index], NULL, &Saved[Index].Type, Saved[Index].Data, &Saved[Index].Size);
    }

    ZeroMemory(&Zone, sizeof(Zone));
    Zone.Bias = -60;
    Zone.StandardBias = 5;
    Zone.DaylightBias = -65;
    wcscpy(Zone.StandardName, L"Test standard");
    wcscpy(Zone.DaylightName, L"Test daylight");
    Zone.StandardDate.Month = 10;
    Zone.StandardDate.Day = 5;
    Zone.StandardDate.Hour = 3;
    Zone.DaylightDate.Month = 3;
    Zone.DaylightDate.Day = 5;
    Zone.DaylightDate.Hour = 2;
    Zone.DaylightDate.Weekday = 6;

    SetZoneValue(Key, L"TimeZoneKeyName", REG_SZ, L"Some key", sizeof(L"Some key"));
    Value = 0;
    SetZoneValue(Key, L"DynamicDaylightTimeDisabled", REG_DWORD, &Value, sizeof(Value));

    /* Windows 11 reads the field after the plain structure too, as SetTimeZoneInformation passes both. */
    ZeroMemory(&Source, sizeof(Source));
    CopyMemory(&Source, &Zone, sizeof(Zone));
    Source.DynamicDaylightTimeDisabled = TRUE;
    Status = RtlSetTimeZoneInformation((PRTL_TIME_ZONE_INFORMATION)&Source);
    ok_ntstatus(Status, STATUS_SUCCESS);

    Size = sizeof(Text);
    Error = RegQueryValueExW(Key, L"TimeZoneKeyName", NULL, &Type, (PBYTE)Text, &Size);
    ok_long(Error, ERROR_SUCCESS);
    ok_eq_ulong(Type, REG_SZ);
    ok_eq_ulong(Size, sizeof(WCHAR));
    Size = sizeof(Value);
    Error = RegQueryValueExW(Key, L"DynamicDaylightTimeDisabled", NULL, &Type, (PBYTE)&Value, &Size);
    ok_long(Error, ERROR_SUCCESS);
    ok_eq_ulong(Type, REG_DWORD);
    ok_eq_ulong(Value, 1);

    FillMemory(&Read, sizeof(Read), 0xcc);
    Status = RtlQueryTimeZoneInformation(&Read);
    ok_ntstatus(Status, STATUS_SUCCESS);
    ok_long(Read.Bias, Zone.Bias);
    ok_long(Read.StandardBias, Zone.StandardBias);
    ok_long(Read.DaylightBias, Zone.DaylightBias);
    ok_wstr(Read.StandardName, Zone.StandardName);
    ok_wstr(Read.DaylightName, Zone.DaylightName);
    ok(!memcmp(&Read.StandardDate, &Zone.StandardDate, sizeof(TIME_FIELDS)), "The standard date changed\n");
    ok(!memcmp(&Read.DaylightDate, &Zone.DaylightDate, sizeof(TIME_FIELDS)), "The daylight date changed\n");

    SetZoneValue(Key, L"TimeZoneKeyName", REG_SZ, L"Some key", sizeof(L"Some key"));
    FillMemory(&Dynamic, sizeof(Dynamic), 0xcc);
    Status = RtlQueryDynamicTimeZoneInformation(&Dynamic);
    ok_ntstatus(Status, STATUS_SUCCESS);
    ok_long(Dynamic.Bias, Zone.Bias);
    ok_wstr(Dynamic.DaylightName, Zone.DaylightName);
    ok_wstr(Dynamic.TimeZoneKeyName, L"Some key");
    ok_int(Dynamic.DynamicDaylightTimeDisabled, TRUE);

    RegDeleteValueW(Key, L"Bias");
    RegDeleteValueW(Key, L"StandardName");
    RegDeleteValueW(Key, L"TimeZoneKeyName");
    RegDeleteValueW(Key, L"DynamicDaylightTimeDisabled");
    SetZoneValue(Key, L"DaylightName", REG_SZ, LongName, sizeof(LongName));
    FillMemory(&Dynamic, sizeof(Dynamic), 0xcc);
    Status = RtlQueryDynamicTimeZoneInformation(&Dynamic);
    ok_ntstatus(Status, STATUS_SUCCESS);
    ok_long(Dynamic.Bias, 0);
    ok_long(Dynamic.StandardBias, Zone.StandardBias);
    ok_wstr(Dynamic.StandardName, L"");
    ok_wstr(Dynamic.DaylightName, L"");
    ok_wstr(Dynamic.TimeZoneKeyName, L"");
    ok_int(Dynamic.DynamicDaylightTimeDisabled, FALSE);

    SetZoneValue(Key, L"Bias", REG_SZ, L"7", sizeof(L"7"));
    Status = RtlQueryTimeZoneInformation(&Read);
    ok_ntstatus(Status, STATUS_OBJECT_TYPE_MISMATCH);

    Status = RtlSetTimeZoneInformation(&Zone);
    ok_ntstatus(Status, STATUS_SUCCESS);
    Read = Zone;
    Read.Bias = 1;
    for (Index = 0; Index < RTL_NUMBER_OF(Read.StandardName); ++Index)
        Read.StandardName[Index] = L'A';
    Status = RtlSetTimeZoneInformation(&Read);
    ok_ntstatus(Status, STATUS_INVALID_PARAMETER);
    wcscpy(Read.StandardName, L"A");
    for (Index = 0; Index < RTL_NUMBER_OF(Read.DaylightName); ++Index)
        Read.DaylightName[Index] = L'B';
    Status = RtlSetTimeZoneInformation(&Read);
    ok_ntstatus(Status, STATUS_INVALID_PARAMETER);
    Status = RtlQueryTimeZoneInformation(&Read);
    ok_ntstatus(Status, STATUS_SUCCESS);
    ok_long(Read.Bias, Zone.Bias);

    SetDynamic = (PVOID)GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "RtlSetDynamicTimeZoneInformation");
    ok(SetDynamic != NULL, "RtlSetDynamicTimeZoneInformation is not exported\n");
    if (SetDynamic)
    {
        Source.Bias = 90;
        Source.DynamicDaylightTimeDisabled = FALSE;
        wcscpy(Source.TimeZoneKeyName, L"Another key");
        Status = SetDynamic(&Source);
        ok_ntstatus(Status, STATUS_SUCCESS);
        FillMemory(&Dynamic, sizeof(Dynamic), 0xcc);
        Status = RtlQueryDynamicTimeZoneInformation(&Dynamic);
        ok_ntstatus(Status, STATUS_SUCCESS);
        ok_long(Dynamic.Bias, 90);
        ok_wstr(Dynamic.StandardName, Zone.StandardName);
        ok_wstr(Dynamic.TimeZoneKeyName, L"Another key");
        ok_int(Dynamic.DynamicDaylightTimeDisabled, FALSE);

        Source.Bias = 91;
        for (Index = 0; Index < RTL_NUMBER_OF(Source.TimeZoneKeyName); ++Index)
            Source.TimeZoneKeyName[Index] = L'K';
        Status = SetDynamic(&Source);
        ok_ntstatus(Status, STATUS_INVALID_PARAMETER);
        Status = RtlQueryTimeZoneInformation(&Read);
        ok_ntstatus(Status, STATUS_SUCCESS);
        ok_long(Read.Bias, 90);
    }

    for (Index = 0; Index < RTL_NUMBER_OF(Names); ++Index)
    {
        if (Saved[Index].Error)
            RegDeleteValueW(Key, Names[Index]);
        else
            SetZoneValue(Key, Names[Index], Saved[Index].Type, Saved[Index].Data, Saved[Index].Size);
    }
    RegCloseKey(Key);
}
