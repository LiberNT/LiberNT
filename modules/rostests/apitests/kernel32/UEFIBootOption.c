/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Create a UEFI boot option, put it in BootOrder and remove it, as setup does
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"

#include <ndk/setypes.h>
#include <ndk/sefuncs.h>
#include <ndk/obfuncs.h>

#define EFI_GLOBAL_GUID         L"{8BE4DF61-93CA-11D2-AA0D-00E098032B8C}"
#define BOOT_ATTRIBUTES         (VARIABLE_ATTRIBUTE_NON_VOLATILE | VARIABLE_ATTRIBUTE_BOOTSERVICE_ACCESS | \
                                 VARIABLE_ATTRIBUTE_RUNTIME_ACCESS)
#define LOAD_OPTION_ACTIVE      0x00000001
#define ORDER_MAX               256
#define FIRST_TEST_OPTION       0x1000
#define LAST_TEST_OPTION        0x10FF
#define TEST_FILE               L"\\EFI\\LiberNTTest\\none.efi"
#define TEST_DESCRIPTION        L"LiberNT boot option test"

static DWORD
BuildLoadOption(
    _Out_writes_bytes_(Size) PBYTE Option,
    _In_ DWORD Size)
{
    DWORD Description = sizeof(TEST_DESCRIPTION), File = sizeof(TEST_FILE), PathLength, Total;
    PBYTE Node;

    PathLength = 4 + File + 4;
    Total = sizeof(ULONG) + sizeof(USHORT) + Description + PathLength;
    if (Total > Size)
        return 0;

    ZeroMemory(Option, Total);
    *(PULONG)Option = LOAD_OPTION_ACTIVE;
    *(PUSHORT)(Option + sizeof(ULONG)) = (USHORT)PathLength;
    CopyMemory(Option + sizeof(ULONG) + sizeof(USHORT), TEST_DESCRIPTION, Description);
    Node = Option + sizeof(ULONG) + sizeof(USHORT) + Description;
    Node[0] = 0x04;
    Node[1] = 0x04;
    *(PUSHORT)(Node + 2) = (USHORT)(4 + File);
    CopyMemory(Node + 4, TEST_FILE, File);
    Node += 4 + File;
    Node[0] = 0x7F;
    Node[1] = 0xFF;
    *(PUSHORT)(Node + 2) = 4;
    return Total;
}

static BOOL
EnablePrivilege(
    _Out_ PHANDLE Token)
{
    TOKEN_PRIVILEGES Privilege;
    ULONG ReturnLength;

    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_ADJUST_PRIVILEGES, Token))
        return FALSE;
    Privilege.PrivilegeCount = 1;
    Privilege.Privileges[0].Luid = RtlConvertUlongToLuid(SE_SYSTEM_ENVIRONMENT_PRIVILEGE);
    Privilege.Privileges[0].Attributes = SE_PRIVILEGE_ENABLED;
    return NT_SUCCESS(NtAdjustPrivilegesToken(*Token, FALSE, &Privilege, sizeof(Privilege), NULL, &ReturnLength));
}

#define MISSING_NAME            L"LiberNTMissingVariable"
#define MISSING_GUID            L"{5f2a6c1e-3b7d-4e19-9a41-6c0d2e8b715a}"

static VOID
TestDeleteMissing(VOID)
{
    static const ULONG Attributes[] = { 0, 1, 2, 3, 4, 5, 6, 7 };
    UNICODE_STRING Name = RTL_CONSTANT_STRING(MISSING_NAME);
    UNICODE_STRING GuidText = RTL_CONSTANT_STRING(MISSING_GUID);
    GUID Guid;
    NTSTATUS Status;
    BOOL Result;
    DWORD Error;
    ULONG i;

    ok_hex(RtlGUIDFromString(&GuidText, &Guid), STATUS_SUCCESS);
    for (i = 0; i < ARRAYSIZE(Attributes); i++)
    {
        Status = NtSetSystemEnvironmentValueEx(&Name, &Guid, NULL, 0, Attributes[i]);
        SetLastError(0xdeadbeef);
        Result = SetFirmwareEnvironmentVariableExW(MISSING_NAME, MISSING_GUID, NULL, 0, Attributes[i]);
        Error = GetLastError();
        if (Attributes[i] & VARIABLE_ATTRIBUTE_NON_VOLATILE)
        {
            ok(Status == STATUS_VARIABLE_NOT_FOUND, "attributes %lu: status 0x%08lx\n", Attributes[i], Status);
            ok(!Result && Error == ERROR_ENVVAR_NOT_FOUND, "attributes %lu: %d/%lu\n", Attributes[i], Result, Error);
        }
        else
        {
            ok(Status == STATUS_INVALID_PARAMETER, "attributes %lu: status 0x%08lx\n", Attributes[i], Status);
            ok(!Result && Error == ERROR_INVALID_PARAMETER, "attributes %lu: %d/%lu\n", Attributes[i], Result, Error);
        }
    }
    SetLastError(0xdeadbeef);
    ok(!SetFirmwareEnvironmentVariableW(MISSING_NAME, MISSING_GUID, NULL, 0), "deleting a missing variable succeeded\n");
    ok_long(GetLastError(), ERROR_ENVVAR_NOT_FOUND);
}

START_TEST(UEFIBootOption)
{
    USHORT Order[ORDER_MAX + 1], Updated[ORDER_MAX + 1], Read[ORDER_MAX + 1];
    BYTE Option[256], Back[256];
    WCHAR Name[16];
    FIRMWARE_TYPE Type = FirmwareTypeUnknown;
    DWORD OrderSize, OptionSize, Length, Attributes, Number;
    HANDLE Token;

    if (!GetFirmwareType(&Type) || Type != FirmwareTypeUefi)
    {
        skip("Not started through UEFI\n");
        return;
    }
    if (!EnablePrivilege(&Token))
    {
        skip("The system environment privilege cannot be enabled\n");
        return;
    }
    TestDeleteMissing();

    Attributes = 0;
    OrderSize = GetFirmwareEnvironmentVariableExW(L"BootOrder", EFI_GLOBAL_GUID, Order, sizeof(Order) - sizeof(USHORT),
                                                  &Attributes);
    ok(OrderSize != 0 && OrderSize % sizeof(USHORT) == 0, "BootOrder read %lu bytes, error %lu\n", OrderSize,
       GetLastError());
    ok_long(Attributes, BOOT_ATTRIBUTES);
    if (OrderSize == 0 || OrderSize > ORDER_MAX * sizeof(USHORT))
    {
        NtClose(Token);
        return;
    }

    for (Number = FIRST_TEST_OPTION; Number <= LAST_TEST_OPTION; Number++)
    {
        StringCchPrintfW(Name, ARRAYSIZE(Name), L"Boot%04X", Number);
        SetLastError(0xdeadbeef);
        if (GetFirmwareEnvironmentVariableW(Name, EFI_GLOBAL_GUID, Back, sizeof(Back)) == 0 &&
            GetLastError() == ERROR_ENVVAR_NOT_FOUND)
        {
            break;
        }
    }
    ok(Number <= LAST_TEST_OPTION, "no free boot option number\n");
    if (Number > LAST_TEST_OPTION)
    {
        NtClose(Token);
        return;
    }

    OptionSize = BuildLoadOption(Option, sizeof(Option));
    ok(SetFirmwareEnvironmentVariableExW(Name, EFI_GLOBAL_GUID, Option, OptionSize, BOOT_ATTRIBUTES),
       "Writing %ls failed: %lu\n", Name, GetLastError());
    Attributes = 0;
    Length = GetFirmwareEnvironmentVariableExW(Name, EFI_GLOBAL_GUID, Back, sizeof(Back), &Attributes);
    ok_long(Length, OptionSize);
    ok(Length == OptionSize && memcmp(Back, Option, OptionSize) == 0, "%ls reads back differently\n", Name);
    ok_long(Attributes, BOOT_ATTRIBUTES);

    CopyMemory(Updated, Order, OrderSize);
    Updated[OrderSize / sizeof(USHORT)] = (USHORT)Number;
    ok(SetFirmwareEnvironmentVariableExW(L"BootOrder", EFI_GLOBAL_GUID, Updated, OrderSize + sizeof(USHORT),
                                         BOOT_ATTRIBUTES),
       "Writing BootOrder failed: %lu\n", GetLastError());
    Length = GetFirmwareEnvironmentVariableW(L"BootOrder", EFI_GLOBAL_GUID, Read, sizeof(Read));
    ok_long(Length, OrderSize + sizeof(USHORT));
    ok(Length == OrderSize + sizeof(USHORT) && memcmp(Read, Updated, Length) == 0, "BootOrder reads back differently\n");

    ok(SetFirmwareEnvironmentVariableExW(L"BootOrder", EFI_GLOBAL_GUID, Order, OrderSize, BOOT_ATTRIBUTES),
       "Restoring BootOrder failed: %lu\n", GetLastError());
    Length = GetFirmwareEnvironmentVariableW(L"BootOrder", EFI_GLOBAL_GUID, Read, sizeof(Read));
    ok_long(Length, OrderSize);
    ok(Length == OrderSize && memcmp(Read, Order, Length) == 0, "BootOrder was not restored\n");

    ok(SetFirmwareEnvironmentVariableExW(Name, EFI_GLOBAL_GUID, NULL, 0, BOOT_ATTRIBUTES),
       "Deleting %ls failed: %lu\n", Name, GetLastError());
    SetLastError(0xdeadbeef);
    ok_long(GetFirmwareEnvironmentVariableW(Name, EFI_GLOBAL_GUID, Back, sizeof(Back)), 0);
    ok_long(GetLastError(), ERROR_ENVVAR_NOT_FOUND);
    NtClose(Token);
}
