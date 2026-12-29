/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests the keys in the paths of WMI objects
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "wmitest.h"

static const struct
{
    const WCHAR *Class;
    ULONG Count;
    const WCHAR *Keys[5];
} Classes[] =
{
    { L"Win32_OperatingSystem", 0 },
    { L"Win32_LocalTime", 0 },
    { L"Win32_TimeZone", 1, { L"StandardName" } },
    { L"Win32_ComputerSystem", 1, { L"Name" } },
    { L"Win32_ComputerSystemProduct", 3, { L"IdentifyingNumber", L"Name", L"Version" } },
    { L"Win32_BIOS", 5, { L"Name", L"SoftwareElementID", L"SoftwareElementState", L"TargetOperatingSystem",
                          L"Version" } },
    { L"Win32_Processor", 1, { L"DeviceID" } },
    { L"Win32_PhysicalMemory", 1, { L"Tag" } },
    { L"Win32_PhysicalMemoryArray", 1, { L"Tag" } },
    { L"Win32_PhysicalMedia", 1, { L"Tag" } },
    { L"Win32_DiskDrive", 1, { L"DeviceID" } },
    { L"Win32_LogicalDisk", 1, { L"DeviceID" } },
    { L"Win32_DesktopMonitor", 1, { L"DeviceID" } },
    { L"Win32_PnPEntity", 1, { L"DeviceID" } },
    { L"Win32_Service", 1, { L"Name" } },
    { L"Win32_Process", 1, { L"Handle" } }
};

static
IWbemClassObject *
FirstInstance(IWbemServices *Services, const WCHAR *ClassName)
{
    BSTR Name = SysAllocString(ClassName);
    IEnumWbemClassObject *Enum = NULL;
    IWbemClassObject *Object = NULL;
    ULONG Returned;

    ok_hex(IWbemServices_CreateInstanceEnum(Services, Name, WBEM_FLAG_FORWARD_ONLY, NULL, &Enum), S_OK);
    SysFreeString(Name);
    if (Enum)
    {
        IEnumWbemClassObject_Next(Enum, WBEM_INFINITE, 1, &Object, &Returned);
        IEnumWbemClassObject_Release(Enum);
    }
    return Object;
}

static
ULONG
CountKeys(const WCHAR *Keys)
{
    BOOL Quoted = FALSE;
    ULONG Count = 0;

    for (; *Keys; Keys++)
    {
        if (*Keys == L'\\' && Quoted && Keys[1])
            Keys++;
        else if (*Keys == L'"')
            Quoted = !Quoted;
        else if (*Keys == L'=' && !Quoted)
            Count++;
    }
    return Count;
}

static
VOID
CheckPath(IWbemServices *Services, ULONG Index, const WCHAR *Path)
{
    SIZE_T Length = wcslen(Classes[Index].Class);
    IWbemClassObject *Again = NULL;
    WCHAR Text[1024];
    ULONG i;

    ok(!wcsncmp(Path, Classes[Index].Class, Length), "Path '%ls'\n", Path);
    if (wcslen(Path) <= Length || !Classes[Index].Count)
    {
        ok(Classes[Index].Count == 0 && wcslen(Path) > Length && !wcscmp(Path + Length, L"=@"), "Path '%ls'\n", Path);
    }
    else
    {
        ok(Path[Length] == L'.', "Path '%ls'\n", Path);
        ok_long(CountKeys(Path + Length), Classes[Index].Count);
        for (i = 0; i < Classes[Index].Count; i++)
        {
            _snwprintf(Text, _countof(Text), L"%ls=", Classes[Index].Keys[i]);
            ok(wcsstr(Path + Length, Text) != NULL, "Path '%ls' without %ls\n", Path, Classes[Index].Keys[i]);
        }
    }
    ok_hex(WmiGetObject(Services, Path, &Again), S_OK);
    ok(Again != NULL, "No object '%ls'\n", Path);
    if (Again)
    {
        ok(WmiGetString(Again, L"__RELPATH", Text, _countof(Text)), "No path\n");
        ok_wstr(Text, Path);
        IWbemClassObject_Release(Again);
    }
}

static
VOID
TestKeyValues(IWbemServices *Services)
{
    WCHAR Name[256], Text[256];
    IWbemClassObject *Object;

    Object = FirstInstance(Services, L"Win32_BIOS");
    ok(Object != NULL, "No firmware\n");
    if (Object)
    {
        ok(WmiGetString(Object, L"Name", Name, _countof(Name)), "No name\n");
        ok(WmiGetString(Object, L"SoftwareElementID", Text, _countof(Text)), "No element\n");
        ok_wstr(Text, Name);
        ok_long(WmiGetLong(Object, L"SoftwareElementState", -1), 3);
        ok_long(WmiGetLong(Object, L"TargetOperatingSystem", -1), 0);
        IWbemClassObject_Release(Object);
    }
    Object = FirstInstance(Services, L"Win32_DesktopMonitor");
    if (Object)
    {
        ok(WmiGetString(Object, L"DeviceID", Text, _countof(Text)), "No device\n");
        ok(!wcsncmp(Text, L"DesktopMonitor", 14), "Monitor '%ls'\n", Text);
        IWbemClassObject_Release(Object);
    }
    Object = FirstInstance(Services, L"Win32_PhysicalMemoryArray");
    if (Object)
    {
        ok(WmiGetString(Object, L"Tag", Text, _countof(Text)), "No tag\n");
        ok_wstr(Text, L"Physical Memory Array 0");
        IWbemClassObject_Release(Object);
    }
}

START_TEST(ObjectPath)
{
    IWbemClassObject *Object;
    IWbemServices *Services;
    WCHAR Path[1024];
    HRESULT hr;
    ULONG i;

    ok_hex(WmiInitialize(), S_OK);
    Services = WmiConnect(L"root\\cimv2", &hr);
    ok_hex(hr, S_OK);
    if (!Services)
        return;
    for (i = 0; i < _countof(Classes); i++)
    {
        winetest_push_context("%ls", Classes[i].Class);
        Object = FirstInstance(Services, Classes[i].Class);
        if (Object)
        {
            Path[0] = UNICODE_NULL;
            ok(WmiGetString(Object, L"__RELPATH", Path, _countof(Path)), "No path\n");
            CheckPath(Services, i, Path);
            IWbemClassObject_Release(Object);
        }
        else
        {
            skip("No instance\n");
        }
        winetest_pop_context();
    }
    TestKeyValues(Services);
    IWbemServices_Release(Services);
}
