/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Release the host returned by IUri when a compatibility setting matches
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define WIN32_LEAN_AND_MEAN
#define WINE_NO_TRACE_MSGS
#include "dll/win32/mshtml/main.c"

static BSTR Host;
static unsigned Calls, Releases, Failures;

BOOL WINAPI InitOnceExecuteOnce(PINIT_ONCE Once, PINIT_ONCE_FN Init, PVOID Param, LPVOID *Context)
{
    return TRUE;
}

INT WINAPI lstrlenW(LPCWSTR Text)
{
    INT Length = 0;
    if (!Text)
        return 0;
    while (Text[Length])
        ++Length;
    return Length;
}

UINT WINAPI SysStringLen(BSTR String)
{
    return String ? lstrlenW(String) : 0;
}

void WINAPI SysFreeString(BSTR String)
{
    if (String != Host)
        Failures++;
    if (String)
        Releases++;
}

static HRESULT WINAPI GetHost(IUri *Uri, BSTR *Result)
{
    Calls++;
    *Result = Host;
    return Host ? S_OK : S_FALSE;
}

static void Check(IUri *Uri, BSTR Name, compat_mode_t Expected)
{
    compat_mode_t Mode;

    Host = Name;
    Calls = Releases = 0;
    Mode = get_max_compat_mode(Uri);
    if (Mode != Expected || Calls != (Uri != NULL) || Releases != (Name != NULL))
    {
        fprintf(stderr, "check failed: mode %u expected %u, %u calls, %u releases\n", Mode, Expected, Calls, Releases);
        Failures++;
    }
}

int main(void)
{
    static IUriVtbl Vtable = { .GetHost = GetHost };
    IUri Uri = { &Vtable };
    static const WCHAR Exact[] = L"example.test", Domain[] = L".example.test";
    compat_config_t *Config = malloc(FIELD_OFFSET(compat_config_t, host) + sizeof(Domain));

    if (!Config)
        return 1;
    Config->max_compat_mode = COMPAT_MODE_IE9;
    memcpy(Config->host, Exact, sizeof(Exact));
    list_add_tail(&compat_config, &Config->entry);
    Check(&Uri, L"example.test", COMPAT_MODE_IE9);
    Check(&Uri, L"other.test", COMPAT_MODE_IE11);
    memcpy(Config->host, Domain, sizeof(Domain));
    Check(&Uri, L"one.example.test", COMPAT_MODE_IE9);
    Check(&Uri, L"example.test", COMPAT_MODE_IE11);
    Check(&Uri, NULL, COMPAT_MODE_IE11);
    Check(NULL, NULL, COMPAT_MODE_IE11);
    list_remove(&Config->entry);
    free(Config);
    printf("6 checks, %u failures\n", Failures);
    return Failures != 0;
}
