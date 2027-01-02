/*
 * PROJECT:     LiberNT Settings
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Apply regional formats and restore user overrides on failure
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#pragma once

#define REGIONAL_KEY L"Control Panel\\International"

static const struct
{
    LCTYPE Type;
    PCWSTR Name;
} RegionalFields[] =
{
    { LOCALE_SDECIMAL, L"sDecimal" },
    { LOCALE_STHOUSAND, L"sThousand" },
    { LOCALE_SGROUPING, L"sGrouping" },
    { LOCALE_IDIGITS, L"iDigits" },
    { LOCALE_ILZERO, L"iLZero" },
    { LOCALE_INEGNUMBER, L"iNegNumber" },
    { LOCALE_SNEGATIVESIGN, L"sNegativeSign" },
    { LOCALE_SPOSITIVESIGN, L"sPositiveSign" },
    { LOCALE_SNATIVEDIGITS, L"sNativeDigits" },
    { LOCALE_IDIGITSUBSTITUTION, L"NumShape" },
    { LOCALE_SLIST, L"sList" },
    { LOCALE_IMEASURE, L"iMeasure" },
    { LOCALE_SCURRENCY, L"sCurrency" },
    { LOCALE_SMONDECIMALSEP, L"sMonDecimalSep" },
    { LOCALE_SMONTHOUSANDSEP, L"sMonThousandSep" },
    { LOCALE_SMONGROUPING, L"sMonGrouping" },
    { LOCALE_ICURRDIGITS, L"iCurrDigits" },
    { LOCALE_ICURRENCY, L"iCurrency" },
    { LOCALE_INEGCURR, L"iNegCurr" },
    { LOCALE_S1159, L"s1159" },
    { LOCALE_S2359, L"s2359" },
    { LOCALE_SSHORTTIME, L"sShortTime" },
    { LOCALE_STIMEFORMAT, L"sTimeFormat" },
    { 0, L"iTime" },
    { 0, L"iTimePrefix" },
    { 0, L"iTLZero" },
    { 0, L"sTime" },
    { LOCALE_ICALENDARTYPE, L"iCalendarType" },
    { LOCALE_SSHORTDATE, L"sShortDate" },
    { 0, L"iDate" },
    { 0, L"sDate" },
    { LOCALE_SLONGDATE, L"sLongDate" },
    { LOCALE_SYEARMONTH, L"sYearMonth" },
    { LOCALE_IFIRSTDAYOFWEEK, L"iFirstDayOfWeek" },
    { LOCALE_IFIRSTWEEKOFYEAR, L"iFirstWeekOfYear" },
    { LOCALE_IPAPERSIZE, L"iPaperSize" },
    { 0, L"Locale" },
    { 0, L"LocaleName" }
};

typedef struct
{
    WCHAR Value[80];
    WCHAR Previous[80];
    BYTE Data[80 * sizeof(WCHAR)];
    DWORD Kind;
    DWORD Size;
    BOOL Present;
} REGIONAL_VALUE;

static DWORD
SetRegionalFormat(PCWSTR Name)
{
    REGIONAL_VALUE Values[_countof(RegionalFields)];
    LCID Id = LocaleNameToLCID(Name, 0);
    WCHAR NewId[9];
    HKEY Key;
    DWORD Error;
    SIZE_T Index, Attempted = 0;
    const SIZE_T LocaleIndex = _countof(Values) - 2;

    if (!Id || Id == LOCALE_CUSTOM_UNSPECIFIED)
        return ERROR_INVALID_PARAMETER;
    wsprintfW(NewId, L"%08lx", Id);
    Error = RegOpenKeyExW(HKEY_CURRENT_USER, REGIONAL_KEY, 0, KEY_QUERY_VALUE | KEY_SET_VALUE, &Key);
    if (Error)
        return Error;

    for (Index = 0; Index < _countof(Values); ++Index)
    {
        REGIONAL_VALUE *Value = &Values[Index];
        LCTYPE Type = RegionalFields[Index].Type;

        Value->Size = sizeof(Value->Data);
        Error = RegQueryValueExW(Key, RegionalFields[Index].Name, NULL, &Value->Kind, Value->Data, &Value->Size);
        Value->Present = (Error == ERROR_SUCCESS);
        if (Error == ERROR_FILE_NOT_FOUND)
            Error = ERROR_SUCCESS;
        if (Error)
            break;
        if (Type &&
            (!GetLocaleInfoEx(Name, Type | LOCALE_NOUSEROVERRIDE, Value->Value, _countof(Value->Value)) ||
             !GetLocaleInfoEx(LOCALE_NAME_USER_DEFAULT, Type, Value->Previous, _countof(Value->Previous))))
        {
            Error = GetLastError();
            break;
        }
    }

    while (!Error && Attempted < LocaleIndex)
    {
        Index = Attempted++;
        /* A failed date or time write may already have changed its derived values. */
        while (Attempted < LocaleIndex && !RegionalFields[Attempted].Type)
            ++Attempted;
        if (!SetLocaleInfoW(LOCALE_USER_DEFAULT, RegionalFields[Index].Type, Values[Index].Value))
            Error = GetLastError();
    }
    if (!Error)
    {
        ++Attempted;
        Error = RegSetValueExW(Key, L"Locale", 0, REG_SZ, (const BYTE *)NewId, sizeof(NewId));
        if (!Error)
        {
            ++Attempted;
            Error = RegSetValueExW(Key, L"LocaleName", 0, REG_SZ, (const BYTE *)Name,
                                   (lstrlenW(Name) + 1) * sizeof(WCHAR));
        }
    }
    if (Error)
    {
        /* Refresh the process cache before restoring exact registry data and inherited defaults. */
        for (Index = Attempted; Index; --Index)
        {
            LCTYPE Type = RegionalFields[Index - 1].Type;
            if (Type && !SetLocaleInfoW(LOCALE_USER_DEFAULT, Type, Values[Index - 1].Previous))
                Error = ERROR_CAN_NOT_COMPLETE;
        }
        while (Attempted)
        {
            REGIONAL_VALUE *Value = &Values[--Attempted];
            PCWSTR Field = RegionalFields[Attempted].Name;
            LONG Status;

            if (Value->Present)
                Status = RegSetValueExW(Key, Field, 0, Value->Kind, Value->Data, Value->Size);
            else
            {
                Status = RegDeleteValueW(Key, Field);
                if (Status == ERROR_FILE_NOT_FOUND)
                    Status = ERROR_SUCCESS;
            }
            if (Status)
                Error = ERROR_CAN_NOT_COMPLETE;
        }
    }
    RegCloseKey(Key);
    return Error;
}
