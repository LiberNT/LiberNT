/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests where the machine's firmware components appear in the registry
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

static LONG QueryType(HKEY Key, PCWSTR Name, PDWORD Type)
{
    *Type = REG_NONE;
    return RegQueryValueExW(Key, Name, NULL, Type, NULL, NULL);
}

static VOID CheckAdapter(HKEY Adapters, PCWSTR Name, PDWORD AcpiAdapters)
{
    WCHAR Identifier[128] = L"";
    DWORD Length = sizeof(Identifier), Type;
    HKEY Adapter;
    LONG Error;

    Error = RegOpenKeyExW(Adapters, Name, 0, KEY_READ, &Adapter);
    ok(Error == ERROR_SUCCESS, "Adapter %ls could not be opened: %ld\n", Name, Error);
    if (Error != ERROR_SUCCESS)
        return;

    Error = QueryType(Adapter, L"Component Information", &Type);
    ok(Error == ERROR_SUCCESS && Type == REG_BINARY, "Adapter %ls: component information error %ld, type %lu\n", Name, Error, Type);
    Error = RegGetValueW(Adapter, NULL, L"Identifier", RRF_RT_REG_SZ, NULL, Identifier, &Length);
    ok(Error == ERROR_SUCCESS, "Adapter %ls: identifier error %ld\n", Name, Error);

    if (Error == ERROR_SUCCESS && wcscmp(Identifier, L"ACPI BIOS") == 0)
    {
        ++*AcpiAdapters;
        Error = QueryType(Adapter, L"Configuration Data", &Type);
        ok(Error == ERROR_SUCCESS && Type == REG_FULL_RESOURCE_DESCRIPTOR,
           "Adapter %ls: configuration data error %ld, type %lu\n", Name, Error, Type);
    }
    RegCloseKey(Adapter);
}

START_TEST(HardwareDescription)
{
    DWORD Index, Length, Type, AcpiAdapters = 0;
    WCHAR Name[32], Expected[16];
    HKEY System, Unknown, Adapters;
    BOOL Acpi;
    LONG Error;

    Error = RegOpenKeyExW(HKEY_LOCAL_MACHINE, L"HARDWARE\\DESCRIPTION\\System", 0, KEY_READ, &System);
    ok(Error == ERROR_SUCCESS, "HARDWARE\\DESCRIPTION\\System could not be opened: %ld\n", Error);
    if (Error != ERROR_SUCCESS)
        return;

    /* The root of the firmware's component tree is the System key itself */
    Error = QueryType(System, L"Component Information", &Type);
    ok(Error == ERROR_SUCCESS && Type == REG_BINARY, "System: component information error %ld, type %lu\n", Error, Type);
    Error = RegOpenKeyExW(System, L"Unknown", 0, KEY_READ, &Unknown);
    ok(Error == ERROR_FILE_NOT_FOUND, "System\\Unknown: error %ld\n", Error);
    if (Error == ERROR_SUCCESS)
        RegCloseKey(Unknown);

    Error = RegOpenKeyExW(System, L"MultifunctionAdapter", 0, KEY_READ, &Adapters);
    ok(Error == ERROR_SUCCESS, "System\\MultifunctionAdapter could not be opened: %ld\n", Error);
    if (Error == ERROR_SUCCESS)
    {
        for (Index = 0;; Index++)
        {
            Length = _countof(Name);
            Error = RegEnumKeyExW(Adapters, Index, Name, &Length, NULL, NULL, NULL, NULL);
            if (Error != ERROR_SUCCESS)
                break;
            StringCchPrintfW(Expected, _countof(Expected), L"%lu", Index);
            ok(wcscmp(Name, Expected) == 0, "Adapter %lu is named %ls\n", Index, Name);
            CheckAdapter(Adapters, Name, &AcpiAdapters);
        }
        ok(Error == ERROR_NO_MORE_ITEMS, "Enumerating the adapters ended with %ld\n", Error);
        ok(Index != 0, "There is no adapter\n");
        RegCloseKey(Adapters);
    }

    Acpi = EnumSystemFirmwareTables('ACPI', NULL, 0) != 0;
    trace("The firmware has %s tables\n", Acpi ? "ACPI" : "no ACPI");
    ok(AcpiAdapters == (Acpi ? 1 : 0), "%lu \"ACPI BIOS\" adapters\n", AcpiAdapters);
    RegCloseKey(System);
}
