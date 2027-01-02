/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The names of registry keys give the numbers of a device's own properties
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <errno.h>
#include <limits.h>

#define wcsicmp _wcsicmp

#include "dll/win32/setupapi/devinst.c"
#include <hostcheck.h>
#include "setupstubs.h"

enum { NONE, DEVICE, PROPERTIES, FIRST, SECOND, PLAIN_DEVICE, PLAIN_PROPERTIES, PLAIN, EMPTY_DEVICE };

static const struct
{
    UINT Id, Parent;
    PCWSTR Name;
} Nodes[] =
{
    { PROPERTIES, DEVICE, L"Properties" },
    { 20, PROPERTIES, L"NoGuid" },
    { 21, PROPERTIES, L"{11111111-1111-1111-1111-111111111111}+" },
    { FIRST, PROPERTIES, L"{11111111-1111-1111-1111-111111111111}" },
    { SECOND, PROPERTIES, L"{22222222-2222-2222-2222-222222222222}" },

    { 30, FIRST, L"0002" },
    { 31, FIRST, L"zz" },
    { 32, FIRST, L"001A" },
    { 33, FIRST, L"1bzz" },
    { 34, FIRST, L"12345" },
    { 35, FIRST, L"FEDCBA98" },
    { 36, FIRST, L"123456789" },
    { 37, FIRST, L"0003" },
    { 40, SECOND, L"0004" },

    { PLAIN_PROPERTIES, PLAIN_DEVICE, L"Properties" },
    { PLAIN, PLAIN_PROPERTIES, L"{33333333-3333-3333-3333-333333333333}" },
    { 50, PLAIN, L"0005" },
    { 51, PLAIN, L"zz" },
};

static const struct
{
    BYTE Format;
    DEVPROPID Number;
} Expected[] =
{
    { 0x11, 2 }, { 0x11, 0 }, { 0x11, 0x1A }, { 0x11, 0x1B }, { 0x11, 0x12345 }, { 0x11, 0xFEDCBA98 }, { 0x11, 3 }, { 0x22, 4 },
};

static UINT OpenKeys;

LONG WINAPI RegCloseKey(HKEY Key)
{
    HOST_CHECK(OpenKeys-- > 0 && Key);
    return ERROR_SUCCESS;
}

LONG WINAPI RegOpenKeyExW(HKEY Key, LPCWSTR Name, DWORD Options, REGSAM Access, PHKEY Result)
{
    UINT Index;

    (void)Options; (void)Access;
    for (Index = 0; Index < ARRAYSIZE(Nodes); Index++)
    {
        if (Nodes[Index].Parent == (ULONG_PTR)Key && !_wcsicmp(Nodes[Index].Name, Name))
        {
            OpenKeys++;
            *Result = (HKEY)(ULONG_PTR)Nodes[Index].Id;
            return ERROR_SUCCESS;
        }
    }
    return ERROR_FILE_NOT_FOUND;
}

LONG WINAPI RegEnumKeyExW(HKEY Key, DWORD Wanted, LPWSTR Name, LPDWORD Length, LPDWORD Reserved, LPWSTR Class,
                          LPDWORD ClassLength, PFILETIME Time)
{
    UINT Index;

    (void)Reserved; (void)Class; (void)ClassLength; (void)Time;
    for (Index = 0; Index < ARRAYSIZE(Nodes); Index++)
    {
        if (Nodes[Index].Parent != (ULONG_PTR)Key || Wanted--)
            continue;
        if (*Length <= wcslen(Nodes[Index].Name))
            return ERROR_MORE_DATA;
        wcscpy(Name, Nodes[Index].Name);
        *Length = (DWORD)wcslen(Name);
        return ERROR_SUCCESS;
    }
    return ERROR_NO_MORE_ITEMS;
}

unsigned long wcstoul(const wchar_t *Text, wchar_t **End, int Base)
{
    ULONG Number = 0;

    HOST_CHECK(Base == 16 && !End);
    for (; HexDigit(*Text) >= 0; Text++)
        Number = Number << 4 | HexDigit(*Text);
    return Number;
}

/* Only for "%04X" */
int swscanf(const wchar_t *Text, const wchar_t *Format, ...)
{
    ULONG Number = 0;
    UINT Digits = 0;
    va_list Arguments;

    HOST_CHECK(!_wcsicmp(Format, L"%04X"));
    for (; Digits < 4 && HexDigit(Text[Digits]) >= 0; Digits++)
        Number = Number << 4 | HexDigit(Text[Digits]);
    if (!Digits)
        return 0;
    va_start(Arguments, Format);
    *va_arg(Arguments, ULONG *) = Number;
    va_end(Arguments);
    return 1;
}

int main(void)
{
    DEVPROPKEY Keys[ARRAYSIZE(Expected) + 4];
    DWORD Needed = 0, Result, Index;

    Result = get_device_reg_properties((HKEY)DEVICE, NULL, 0, &Needed);
    HOST_CHECK_MSG(Result == ERROR_INSUFFICIENT_BUFFER, "asking for the size: error %u", (unsigned)Result);
    HOST_CHECK_MSG(Needed == ARRAYSIZE(Expected), "%u properties", (unsigned)Needed);
    HOST_CHECK(!OpenKeys);

    memset(Keys, 0xA5, sizeof(Keys));
    Result = get_device_reg_properties((HKEY)DEVICE, Keys, ARRAYSIZE(Keys), &Needed);
    HOST_CHECK_MSG(Result == ERROR_SUCCESS && Needed == ARRAYSIZE(Expected), "error %u, %u properties", (unsigned)Result, (unsigned)Needed);
    for (Index = 0; Index < ARRAYSIZE(Expected); Index++)
    {
        HOST_CHECK_MSG(Keys[Index].fmtid.Data4[0] == Expected[Index].Format && Keys[Index].pid == Expected[Index].Number,
                       "property %u is {%02x...} 0x%x, not 0x%x", (unsigned)Index, Keys[Index].fmtid.Data4[0], (unsigned)Keys[Index].pid,
                       (unsigned)Expected[Index].Number);
    }
    HOST_CHECK(!OpenKeys);

    Result = get_device_reg_properties((HKEY)PLAIN_DEVICE, Keys, ARRAYSIZE(Keys), &Needed);
    HOST_CHECK(Result == ERROR_SUCCESS && Needed == 2 && Keys[0].pid == 5);
    HOST_CHECK_MSG(Keys[1].pid == 0, "a name without a digit gives the number 0x%x", (unsigned)Keys[1].pid);

    Needed = 7;
    HOST_CHECK(get_device_reg_properties((HKEY)EMPTY_DEVICE, Keys, ARRAYSIZE(Keys), &Needed) == ERROR_SUCCESS && !Needed);
    HOST_CHECK(!OpenKeys);
    return HOST_CHECK_DONE();
}
