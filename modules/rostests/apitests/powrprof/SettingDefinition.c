/*
 * PROJECT:     LiberNT powrprof API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The range and the possible values of a power setting are read back
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF
 */

#include <apitest.h>
#include <windows.h>
#include <powrprof.h>

static const GUID Video = {0x7516b95f, 0xf776, 0x4464, {0x8c, 0x53, 0x06, 0x16, 0x7f, 0x40, 0xcc, 0x99}};
static const GUID VideoIdle = {0x3c0bc021, 0xc8a8, 0x4e07, {0xa9, 0x73, 0x6b, 0x14, 0xcb, 0xcb, 0x2b, 0x7e}};
static const GUID Processor = {0x54533251, 0x82be, 0x4824, {0x96, 0xc1, 0x47, 0xb6, 0x0b, 0x74, 0x0d, 0x00}};
static const GUID Cooling = {0x94d3a615, 0xa899, 0x4ac5, {0xae, 0x2b, 0xe4, 0xd8, 0xf6, 0x34, 0x36, 0x7f}};
static const GUID UnknownSetting = {0x11111111, 0x2222, 0x3333, {0x44, 0x44, 0x55, 0x55, 0x55, 0x55, 0x55, 0x55}};
static const GUID LayoutSubgroup = {0x6d2a90c4, 0x51e7, 0x4b38, {0x9f, 0x0a, 0x2c, 0x84, 0x7e, 0x13, 0xb6, 0x59}};
static const GUID LayoutSetting = {0xc83f1b26, 0x0d94, 0x47a5, {0xb2, 0x6e, 0x95, 0x1f, 0x3a, 0x07, 0xc4, 0xd8}};

#define LAYOUT_KEY L"SYSTEM\\CurrentControlSet\\Control\\Power\\PowerSettings\\6d2a90c4-51e7-4b38-9f0a-2c847e13b659\\c83f1b26-0d94-47a5-b26e-951f3a07c4d8"

static
VOID
TestPossibleValueLayout(VOID)
{
    static const GUID Written = {0x0a1b2c3d, 0x4e5f, 0x6071, {0x82, 0x93, 0xa4, 0xb5, 0xc6, 0xd7, 0xe8, 0xf9}};
    static const GUID Stored = {0xf9e8d7c6, 0xb5a4, 0x9382, {0x71, 0x60, 0x5f, 0x4e, 0x3d, 0x2c, 0x1b, 0x0a}};
    static const WCHAR Name[] = L"Layout";
    UCHAR Buffer[64];
    DWORD Type, Size;
    ULONG ValueType;

    RegDeleteTreeW(HKEY_LOCAL_MACHINE, LAYOUT_KEY);
    ok_long(PowerCreateSetting(NULL, &LayoutSubgroup, &LayoutSetting), ERROR_SUCCESS);

    ok_long(PowerWritePossibleValue(NULL, &LayoutSubgroup, &LayoutSetting, REG_BINARY, 1, (PUCHAR)&Written, sizeof(Written)), ERROR_FILE_NOT_FOUND);
    ok_long(PowerWritePossibleFriendlyName(NULL, &LayoutSubgroup, &LayoutSetting, 1, (PUCHAR)Name, sizeof(Name)), ERROR_FILE_NOT_FOUND);
    Size = sizeof(Buffer);
    ok_long(RegGetValueW(HKEY_LOCAL_MACHINE, LAYOUT_KEY L"\\1", L"SettingValue", RRF_RT_ANY, NULL, Buffer, &Size), ERROR_FILE_NOT_FOUND);

    ok_long(PowerCreatePossibleSetting(NULL, &LayoutSubgroup, &LayoutSetting, 1), ERROR_SUCCESS);
    ok_long(PowerWritePossibleValue(NULL, &LayoutSubgroup, &LayoutSetting, REG_BINARY, 1, (PUCHAR)&Written, sizeof(Written)), ERROR_SUCCESS);
    Size = sizeof(Buffer);
    ok_long(RegGetValueW(HKEY_LOCAL_MACHINE, LAYOUT_KEY L"\\1", L"SettingValue", RRF_RT_ANY, &Type, Buffer, &Size), ERROR_SUCCESS);
    ok_long(Type, REG_BINARY);
    ok_long(Size, sizeof(GUID));
    ok(Size == sizeof(GUID) && IsEqualGUID((GUID *)Buffer, &Written), "written value is not at <setting>\\1\n");
    ok_long(PowerWritePossibleFriendlyName(NULL, &LayoutSubgroup, &LayoutSetting, 1, (PUCHAR)Name, sizeof(Name)), ERROR_SUCCESS);
    Size = sizeof(Buffer);
    ok_long(RegGetValueW(HKEY_LOCAL_MACHINE, LAYOUT_KEY L"\\1", L"FriendlyName", RRF_RT_REG_SZ, NULL, Buffer, &Size), ERROR_SUCCESS);
    ok(!wcscmp((PWSTR)Buffer, Name), "written name '%ls' is not at <setting>\\1\n", (PWSTR)Buffer);

    ok_long(RegSetKeyValueW(HKEY_LOCAL_MACHINE, LAYOUT_KEY L"\\2", L"SettingValue", REG_BINARY, &Stored, sizeof(Stored)), ERROR_SUCCESS);
    ValueType = 0xdead;
    Size = sizeof(Buffer);
    ok_long(PowerReadPossibleValue(NULL, &LayoutSubgroup, &LayoutSetting, &ValueType, 2, Buffer, &Size), ERROR_SUCCESS);
    ok_long(ValueType, REG_BINARY);
    ok_long(Size, sizeof(GUID));
    ok(Size == sizeof(GUID) && IsEqualGUID((GUID *)Buffer, &Stored), "the value stored at <setting>\\2 was not read\n");

    ok_long(PowerRemovePowerSetting(&LayoutSubgroup, &LayoutSetting), ERROR_SUCCESS);
    RegDeleteTreeW(HKEY_LOCAL_MACHINE, L"SYSTEM\\CurrentControlSet\\Control\\Power\\PowerSettings\\6d2a90c4-51e7-4b38-9f0a-2c847e13b659");
    RegDeleteKeyW(HKEY_LOCAL_MACHINE, L"SYSTEM\\CurrentControlSet\\Control\\Power\\PowerSettings\\6d2a90c4-51e7-4b38-9f0a-2c847e13b659");
}

START_TEST(SettingDefinition)
{
    UCHAR Buffer[256];
    DWORD Value, Size;
    ULONG Type;

    Value = 0xdead;
    ok_long(PowerReadValueMin(NULL, &Video, &VideoIdle, &Value), ERROR_SUCCESS);
    ok_long(Value, 0);
    ok_long(PowerReadValueMax(NULL, &Video, &VideoIdle, &Value), ERROR_SUCCESS);
    ok_long(Value, 0xFFFFFFFF);
    ok_long(PowerReadValueIncrement(NULL, &Video, &VideoIdle, &Value), ERROR_SUCCESS);
    ok_long(Value, 1);

    /* A size query is answered with room for the text at least */
    Size = 0;
    ok_long(PowerReadValueUnitsSpecifier(NULL, &Video, &VideoIdle, NULL, &Size), ERROR_SUCCESS);
    ok(Size >= sizeof(L"Seconds"), "units size %lu\n", Size);
    Size = sizeof(Buffer);
    ok_long(PowerReadValueUnitsSpecifier(NULL, &Video, &VideoIdle, Buffer, &Size), ERROR_SUCCESS);
    ok_long(Size, sizeof(L"Seconds"));
    ok(!wcscmp((PWSTR)Buffer, L"Seconds"), "units '%ls'\n", (PWSTR)Buffer);
    Size = 4;
    ok_long(PowerReadValueUnitsSpecifier(NULL, &Video, &VideoIdle, Buffer, &Size), ERROR_MORE_DATA);
    ok_long(Size, sizeof(L"Seconds"));

    Value = 0xdead;
    ok_long(PowerReadValueMin(NULL, &Processor, &Cooling, &Value), ERROR_FILE_NOT_FOUND);
    ok_long(Value, 0xdead);
    ok_long(PowerReadValueMin(NULL, &Video, &UnknownSetting, &Value), ERROR_FILE_NOT_FOUND);
    ok_long(PowerReadValueMin(NULL, &Video, NULL, &Value), ERROR_FILE_NOT_FOUND);

    Size = 0;
    ok_long(PowerReadPossibleFriendlyName(NULL, &Processor, &Cooling, 0, NULL, &Size), ERROR_SUCCESS);
    ok(Size >= sizeof(L"Passive"), "name size %lu\n", Size);
    Size = sizeof(Buffer);
    ok_long(PowerReadPossibleFriendlyName(NULL, &Processor, &Cooling, 0, Buffer, &Size), ERROR_SUCCESS);
    ok_long(Size, sizeof(L"Passive"));
    ok(!wcscmp((PWSTR)Buffer, L"Passive"), "name 0 '%ls'\n", (PWSTR)Buffer);
    Size = sizeof(Buffer);
    ok_long(PowerReadPossibleFriendlyName(NULL, &Processor, &Cooling, 1, Buffer, &Size), ERROR_SUCCESS);
    ok(!wcscmp((PWSTR)Buffer, L"Active"), "name 1 '%ls'\n", (PWSTR)Buffer);
    Size = sizeof(Buffer);
    ok_long(PowerReadPossibleFriendlyName(NULL, &Processor, &Cooling, 2, Buffer, &Size), ERROR_FILE_NOT_FOUND);
    Size = 4;
    ok_long(PowerReadPossibleFriendlyName(NULL, &Processor, &Cooling, 0, Buffer, &Size), ERROR_MORE_DATA);
    ok_long(Size, sizeof(L"Passive"));
    Size = sizeof(Buffer);
    ok_long(PowerReadPossibleDescription(NULL, &Processor, &Cooling, 0, Buffer, &Size), ERROR_SUCCESS);
    ok(Size > sizeof(WCHAR), "description size %lu\n", Size);

    /* The possible values are the _SCP modes: passive first, then active */
    Type = 0xdead;
    Size = sizeof(Buffer);
    ok_long(PowerReadPossibleValue(NULL, &Processor, &Cooling, &Type, 0, Buffer, &Size), ERROR_SUCCESS);
    ok_long(Type, REG_DWORD);
    ok_long(Size, sizeof(DWORD));
    ok_long(*(PDWORD)Buffer, 1);
    Size = sizeof(Buffer);
    ok_long(PowerReadPossibleValue(NULL, &Processor, &Cooling, &Type, 1, Buffer, &Size), ERROR_SUCCESS);
    ok_long(*(PDWORD)Buffer, 0);
    Type = 0xdead;
    Size = 0;
    ok_long(PowerReadPossibleValue(NULL, &Processor, &Cooling, &Type, 0, NULL, &Size), ERROR_SUCCESS);
    ok_long(Type, REG_DWORD);
    ok_long(Size, sizeof(DWORD));

    TestPossibleValueLayout();
}
