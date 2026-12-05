/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     The copies of the ACPI tables under HKLM\HARDWARE\ACPI
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"

#define ACPI_PROVIDER 'ACPI'
#define ACPI_HEADER_SIZE 36
#define FADT_FIRMWARE_CTRL 36
#define FADT_FLAGS 112
#define FADT_X_FIRMWARE_CTRL 132
#define FADT_HW_REDUCED_ACPI 0x00100000

static void
OemKeyName(PCSTR Field, SIZE_T FieldSize, PWSTR Name)
{
    SIZE_T Index;

    for (Index = 0; Index < FieldSize; Index++)
    {
        Name[Index] = (Field[Index] == ' ') ? L'_' : (WCHAR)(UCHAR)Field[Index];
    }
    Name[FieldSize] = UNICODE_NULL;
}

static BOOL
OpenOnlySubKey(HKEY Key, PCWSTR Path, HKEY *SubKey)
{
    WCHAR Name[64];
    DWORD Length = ARRAYSIZE(Name);
    DWORD SubKeys = 0;
    LONG Error;

    Error = RegQueryInfoKeyW(Key, NULL, NULL, NULL, &SubKeys, NULL, NULL, NULL, NULL, NULL, NULL, NULL);
    ok(Error == ERROR_SUCCESS && SubKeys == 1, "%ls: error %ld, %lu subkeys\n", Path, Error, SubKeys);
    Error = RegEnumKeyExW(Key, 0, Name, &Length, NULL, NULL, NULL, NULL);
    ok(Error == ERROR_SUCCESS, "%ls: enumeration error %ld\n", Path, Error);
    if (Error != ERROR_SUCCESS)
    {
        return FALSE;
    }
    Error = RegOpenKeyExW(Key, Name, 0, KEY_READ, SubKey);
    ok(Error == ERROR_SUCCESS, "%ls\\%ls: open error %ld\n", Path, Name, Error);
    return Error == ERROR_SUCCESS;
}

static BYTE *
ReadRegistryTable(PCWSTR KeyName, PCSTR Signature1, PCSTR Signature2, DWORD *Size)
{
    WCHAR Path[64];
    BYTE Header[ACPI_HEADER_SIZE];
    BYTE *Data = NULL;
    HKEY Key, OemKey, TableKey, RevisionKey;
    DWORD Type, Values = 0, Length, Index;
    BYTE Sum = 0;
    LONG Error;

    _snwprintf(Path, ARRAYSIZE(Path), L"HARDWARE\\ACPI\\%ls", KeyName);
    Error = RegOpenKeyExW(HKEY_LOCAL_MACHINE, Path, 0, KEY_READ, &Key);
    ok(Error == ERROR_SUCCESS, "%ls: open error %ld\n", Path, Error);
    if (Error != ERROR_SUCCESS)
    {
        return NULL;
    }

    Error = RegQueryInfoKeyW(Key, NULL, NULL, NULL, NULL, NULL, NULL, &Values, NULL, NULL, NULL, NULL);
    ok(Error == ERROR_SUCCESS && Values == 0, "%ls: error %ld, %lu values\n", Path, Error, Values);

    if (OpenOnlySubKey(Key, Path, &OemKey))
    {
        if (OpenOnlySubKey(OemKey, Path, &TableKey))
        {
            if (OpenOnlySubKey(TableKey, Path, &RevisionKey))
            {
                Length = 0;
                Error = RegQueryValueExW(RevisionKey, L"00000000", NULL, &Type, NULL, &Length);
                ok(Error == ERROR_SUCCESS && Type == REG_BINARY && Length >= ACPI_HEADER_SIZE,
                   "%ls: value error %ld, type %lu, size %lu\n", Path, Error, Type, Length);
                if (Error == ERROR_SUCCESS && Length >= ACPI_HEADER_SIZE)
                {
                    Data = HeapAlloc(GetProcessHeap(), 0, Length);
                    ok(Data != NULL, "allocation failed\n");
                }
                if (Data != NULL)
                {
                    Error = RegQueryValueExW(RevisionKey, L"00000000", NULL, &Type, Data, &Length);
                    ok(Error == ERROR_SUCCESS, "%ls: read error %ld\n", Path, Error);
                    *Size = Length;
                }
                RegCloseKey(RevisionKey);
            }
            RegCloseKey(TableKey);
        }
        RegCloseKey(OemKey);
    }
    RegCloseKey(Key);
    if (Data == NULL)
    {
        return NULL;
    }

    RtlCopyMemory(Header, Data, sizeof(Header));
    ok(memcmp(Header, Signature1, 4) == 0 || (Signature2 && memcmp(Header, Signature2, 4) == 0),
       "%ls: signature %.4s\n", Path, (PCSTR)Header);
    ok(*(DWORD *)(Header + 4) == *Size, "%ls: header length %lu, value size %lu\n",
       Path, *(DWORD *)(Header + 4), *Size);
    for (Index = 0; Index < *Size; Index++)
    {
        Sum += Data[Index];
    }
    ok(Sum == 0, "%ls: checksum 0x%02x\n", Path, Sum);

    Error = RegOpenKeyExW(HKEY_LOCAL_MACHINE, Path, 0, KEY_READ, &Key);
    if (Error == ERROR_SUCCESS)
    {
        WCHAR Oem[7], Table[9], Revision[9], Name[64];

        OemKeyName((PCSTR)Header + 10, 6, Oem);
        OemKeyName((PCSTR)Header + 16, 8, Table);
        _snwprintf(Revision, ARRAYSIZE(Revision), L"%08lX", *(DWORD *)(Header + 24));
        _snwprintf(Name, ARRAYSIZE(Name), L"%ls\\%ls\\%ls", Oem, Table, Revision);
        Error = RegOpenKeyExW(Key, Name, 0, KEY_READ, &OemKey);
        ok(Error == ERROR_SUCCESS, "%ls\\%ls: open error %ld\n", Path, Name, Error);
        if (Error == ERROR_SUCCESS)
        {
            RegCloseKey(OemKey);
        }
        trace("%ls\\%ls: %.4s, %lu bytes\n", Path, Name, (PCSTR)Header, *Size);
        RegCloseKey(Key);
    }
    return Data;
}

static void
CompareFirmwareTable(PCWSTR KeyName, DWORD TableId, const BYTE *Data, DWORD Size)
{
    BYTE *Table;
    UINT Length;

    Length = GetSystemFirmwareTable(ACPI_PROVIDER, TableId, NULL, 0);
    ok(Length == Size, "%ls: firmware table %u bytes, registry %lu\n", KeyName, Length, Size);
    if (Length != Size)
    {
        return;
    }
    Table = HeapAlloc(GetProcessHeap(), 0, Length);
    ok(Table != NULL, "allocation failed\n");
    if (Table == NULL)
    {
        return;
    }
    ok(GetSystemFirmwareTable(ACPI_PROVIDER, TableId, Table, Length) == Length,
       "%ls: firmware table read error %lu\n", KeyName, GetLastError());
    ok(memcmp(Table, Data, Size) == 0, "%ls: registry copy differs from the firmware table\n", KeyName);
    HeapFree(GetProcessHeap(), 0, Table);
}

START_TEST(AcpiRegistryTables)
{
    BYTE *Dsdt, *Fadt, *Root;
    DWORD DsdtSize = 0, FadtSize = 0, RootSize = 0;
    ULONGLONG Facs = 0;
    HKEY Key;
    LONG Error;

    if (GetSystemFirmwareTable(ACPI_PROVIDER, 'PCAF', NULL, 0) == 0)
    {
        skip("No ACPI firmware tables\n");
        return;
    }

    Dsdt = ReadRegistryTable(L"DSDT", "DSDT", NULL, &DsdtSize);
    if (Dsdt != NULL)
    {
        CompareFirmwareTable(L"DSDT", 'TDSD', Dsdt, DsdtSize);
        HeapFree(GetProcessHeap(), 0, Dsdt);
    }

    Fadt = ReadRegistryTable(L"FADT", "FACP", NULL, &FadtSize);
    if (Fadt != NULL)
    {
        CompareFirmwareTable(L"FADT", 'PCAF', Fadt, FadtSize);
    }

    Root = ReadRegistryTable(L"RSDT", "RSDT", "XSDT", &RootSize);
    if (Root != NULL)
    {
        ok(RootSize > ACPI_HEADER_SIZE &&
           (RootSize - ACPI_HEADER_SIZE) % (memcmp(Root, "XSDT", 4) == 0 ? 8 : 4) == 0,
           "RSDT: %lu bytes do not hold whole entries\n", RootSize);
        HeapFree(GetProcessHeap(), 0, Root);
    }

    if (Fadt == NULL)
    {
        return;
    }
    if (FadtSize >= FADT_FIRMWARE_CTRL + sizeof(DWORD))
    {
        Facs = *(DWORD *)(Fadt + FADT_FIRMWARE_CTRL);
    }
    if (FadtSize >= FADT_X_FIRMWARE_CTRL + sizeof(ULONGLONG) && Facs == 0)
    {
        Facs = *(ULONGLONG UNALIGNED *)(Fadt + FADT_X_FIRMWARE_CTRL);
    }
    Error = RegOpenKeyExW(HKEY_LOCAL_MACHINE, L"HARDWARE\\ACPI\\FACS", 0, KEY_READ, &Key);
    if (Facs == 0)
    {
        ok(Error == ERROR_FILE_NOT_FOUND, "FACS key without a FACS, error %ld\n", Error);
    }
    else if (FadtSize >= FADT_FLAGS + sizeof(DWORD) && !(*(DWORD *)(Fadt + FADT_FLAGS) & FADT_HW_REDUCED_ACPI))
    {
        ok(Error == ERROR_SUCCESS, "FACS key missing, error %ld\n", Error);
    }
    if (Error == ERROR_SUCCESS)
    {
        RegCloseKey(Key);
    }
    trace("FADT flags 0x%08lx, FACS at 0x%I64x\n",
          FadtSize >= FADT_FLAGS + sizeof(DWORD) ? *(DWORD *)(Fadt + FADT_FLAGS) : 0, Facs);
    HeapFree(GetProcessHeap(), 0, Fadt);
}
