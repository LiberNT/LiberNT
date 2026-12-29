/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later
 * PURPOSE:     Exercise the boot name snapshot before any Win32 reader runs
 */

#include <apitest.h>
#include "smss.h"
#include <debug.h>

static HKEY TestRoot;
static BOOL Writable;

static NTSTATUS
OpenName(PHANDLE Key, ACCESS_MASK Access, POBJECT_ATTRIBUTES Attributes)
{
    UNICODE_STRING Path = RTL_CONSTANT_STRING(L"\\Registry\\Machine\\System\\CurrentControlSet\\Control\\ComputerName\\ComputerName");
    UNICODE_STRING Child = RTL_CONSTANT_STRING(L"ComputerName");
    OBJECT_ATTRIBUTES Local = *Attributes;

    ok(Writable, "Queried the name before registry initialization\n");
    ok(RtlEqualUnicodeString(Attributes->ObjectName, &Path, TRUE), "Wrong configured name path\n");
    Local.RootDirectory = TestRoot;
    Local.ObjectName = &Child;
    return NtOpenKey(Key, Access, &Local);
}

static NTSTATUS
CreateName(PHANDLE Key, ACCESS_MASK Access, POBJECT_ATTRIBUTES Attributes, ULONG Index,
           PUNICODE_STRING Class, ULONG Options, PULONG Disposition)
{
    UNICODE_STRING Path = RTL_CONSTANT_STRING(L"\\Registry\\Machine\\System\\CurrentControlSet\\Control\\ComputerName\\ActiveComputerName");
    UNICODE_STRING Child = RTL_CONSTANT_STRING(L"ActiveComputerName");
    OBJECT_ATTRIBUTES Local = *Attributes;

    ok(RtlEqualUnicodeString(Attributes->ObjectName, &Path, TRUE), "Wrong active name path\n");
    ok_hex(Options, REG_OPTION_VOLATILE);
    Local.RootDirectory = TestRoot;
    Local.ObjectName = &Child;
    return NtCreateKey(Key, Access, &Local, Index, Class, Options, Disposition);
}

#define NtOpenKey OpenName
#define NtCreateKey CreateName
#include "active-name.h"
#undef NtCreateKey
#undef NtOpenKey

static void Boot(void)
{
    NTSTATUS Status;

    Writable = FALSE;
#define NtInitializeRegistry(Flags) (Writable = TRUE)
#define SmpCreateDynamicEnvironmentVariables() STATUS_SUCCESS
#include "boot-name.h"
#undef SmpCreateDynamicEnvironmentVariables
#undef NtInitializeRegistry
    ok_ntstatus(Status, STATUS_SUCCESS);
}

START_TEST(ActiveComputerName)
{
    static const WCHAR Name[] = L"TEST-COMPUTER01";
    WCHAR Path[80], Data[MAX_COMPUTERNAME_LENGTH + 1] = {0};
    UNICODE_STRING Value = RTL_CONSTANT_STRING(L"ComputerName");
    HKEY Config;
    DWORD Size = sizeof(Data), Type, Disposition;
    LSTATUS Error;

    swprintf(Path, ARRAYSIZE(Path), L"Software\\SmssNameTest%lu", GetCurrentProcessId());
    Error = RegCreateKeyExW(HKEY_CURRENT_USER, Path, 0, NULL, REG_OPTION_VOLATILE,
                            KEY_ALL_ACCESS, NULL, &TestRoot, &Disposition);
    ok_long(Error, ERROR_SUCCESS);
    if (Error)
        return;
    if (Disposition != REG_CREATED_NEW_KEY)
    {
        RegCloseKey(TestRoot);
        skip("Test key already exists\n");
        return;
    }

    Error = RegCreateKeyExW(TestRoot, L"ComputerName", 0, NULL, REG_OPTION_VOLATILE,
                            KEY_SET_VALUE, NULL, &Config, NULL);
    ok_long(Error, ERROR_SUCCESS);
    if (!Error)
    {
        ok_long(RegSetValueExW(Config, L"ComputerName", 0, REG_BINARY, (BYTE *)Name, sizeof(Name)), ERROR_SUCCESS);
        Boot();
        Error = RegGetValueW(TestRoot, L"ActiveComputerName", L"ComputerName", RRF_RT_ANY, NULL, NULL, NULL);
        ok_long(Error, ERROR_FILE_NOT_FOUND);

        /* RegSetValueExW can append the missing terminator. Write the truncated bytes directly. */
        ok_ntstatus(NtSetValueKey(Config, &Value, 0, REG_SZ, (PVOID)Name, sizeof(Name) - sizeof(WCHAR)), STATUS_SUCCESS);
        Boot();
        Error = RegGetValueW(TestRoot, L"ActiveComputerName", L"ComputerName", RRF_RT_ANY, NULL, NULL, NULL);
        ok_long(Error, ERROR_FILE_NOT_FOUND);

        ok_long(RegSetValueExW(Config, L"ComputerName", 0, REG_SZ, (BYTE *)Name, sizeof(Name)), ERROR_SUCCESS);
        Boot();
        ok_long(RegSetValueExW(Config, L"ComputerName", 0, REG_SZ, (BYTE *)L"NEXT", sizeof(L"NEXT")), ERROR_SUCCESS);
        Error = RegGetValueW(TestRoot, L"ActiveComputerName", L"ComputerName", RRF_RT_ANY, &Type, Data, &Size);
        ok_long(Error, ERROR_SUCCESS);
        if (!Error)
        {
            ok_hex(Type, REG_SZ);
            ok_long(Size, sizeof(Name));
            ok(!memcmp(Name, Data, sizeof(Name)), "A pending rename changed the active name\n");
        }
        RegCloseKey(Config);
        RegDeleteKeyW(TestRoot, L"ComputerName");
        RegDeleteKeyW(TestRoot, L"ActiveComputerName");
    }
    RegCloseKey(TestRoot);
    RegDeleteKeyW(HKEY_CURRENT_USER, Path);
}
