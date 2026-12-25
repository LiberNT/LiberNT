/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the default system environment variables
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <stdio.h>
#include <winbase.h>
#include <winreg.h>

#define ENVIRONMENT_KEY L"SYSTEM\\CurrentControlSet\\Control\\Session Manager\\Environment"

static const struct
{
    PCWSTR Name;
    DWORD Type;
    PCWSTR Value;
} Defaults[] =
{
    { L"ComSpec", REG_EXPAND_SZ, L"%SystemRoot%\\system32\\cmd.exe" },
    { L"PATHEXT", REG_SZ, L".COM;.EXE;.BAT;.CMD;.VBS;.VBE;.JS;.JSE;.WSF;.WSH;.MSC" },
    { L"PSModulePath", REG_EXPAND_SZ, L"%ProgramFiles%\\WindowsPowerShell\\Modules;%SystemRoot%\\system32\\WindowsPowerShell\\v1.0\\Modules" },
    { L"TEMP", REG_EXPAND_SZ, L"%SystemRoot%\\TEMP" },
    { L"TMP", REG_EXPAND_SZ, L"%SystemRoot%\\TEMP" },
    { L"windir", REG_EXPAND_SZ, L"%SystemRoot%" },
};

START_TEST(DefaultEnvironment)
{
    WCHAR Value[1024];
    DWORD Size, Type;
    LONG Error;
    HKEY Key;
    ULONG i;

    Error = RegOpenKeyExW(HKEY_LOCAL_MACHINE, ENVIRONMENT_KEY, 0, KEY_QUERY_VALUE, &Key);
    ok(Error == ERROR_SUCCESS, "RegOpenKeyExW failed: %ld\n", Error);
    if (Error != ERROR_SUCCESS)
        return;
    for (i = 0; i < ARRAYSIZE(Defaults); i++)
    {
        Size = sizeof(Value);
        Type = REG_NONE;
        Error = RegGetValueW(Key, NULL, Defaults[i].Name, RRF_RT_ANY | RRF_NOEXPAND, &Type, Value, &Size);
        ok(Error == ERROR_SUCCESS, "%ls: error %ld\n", Defaults[i].Name, Error);
        if (Error != ERROR_SUCCESS)
            continue;
        ok(Type == Defaults[i].Type, "%ls: type %lu, expected %lu\n", Defaults[i].Name, Type, Defaults[i].Type);
        ok(!_wcsicmp(Value, Defaults[i].Value), "%ls: got %ls\n", Defaults[i].Name, Value);
    }
    RegCloseKey(Key);
}
