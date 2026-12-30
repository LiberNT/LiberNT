/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The configuration beside a program chooses its .NET runtime, and a long program path stays inside its buffer
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdlib.h>
#include <string.h>

/* The interface identifiers, which the library uuid has on the target */
#define INITGUID
#include "dll/win32/monohost/metahost.c"
#include "monohostenv.h"

static WCHAR Parsed[2000];
static supported_runtime Supported;
static BOOL Listed;

void WINAPI EnterCriticalSection(CRITICAL_SECTION *Lock) { }
void WINAPI LeaveCriticalSection(CRITICAL_SECTION *Lock) { }

HRESULT parse_config_file(LPCWSTR File, parsed_config_file *Result)
{
    lstrcpyW(Parsed, File);
    memset(Result, 0, sizeof(*Result));
    list_init(&Result->supported_runtimes);
    if (!Listed)
        return E_FAIL;
    Supported.version = (WCHAR *)L"v2.0.50727";
    list_add_tail(&Result->supported_runtimes, &Supported.entry);
    return S_OK;
}
void free_parsed_config_file(parsed_config_file *Result) { }

/* The configuration names version 2, the caller version 4: without a configuration the caller decides */
static void
Choose(int Length)
{
    const WCHAR *Program = Text(L"C:\\Program\\", Length - 4, L".exe");
    ICLRRuntimeInfo *Info = NULL;
    HRESULT hr;

    Listed = TRUE;
    hr = get_runtime_info(Program, L"v4.0.30319", NULL, NULL, 0, 0, FALSE, &Info);
    HOST_CHECK_MSG(hr == S_OK && Info != NULL, "%#x", (unsigned)hr);
    HOST_CHECK(Info == &runtimes[Length < MAX_PATH ? 2 : 3].ICLRRuntimeInfo_iface);
    if (Length < MAX_PATH)
        HOST_CHECK(wcslen(Parsed) == Length + 7 && !wcsncmp(Parsed, Program, Length) && !wcscmp(Parsed + Length, L".config"));
    else
        HOST_CHECK_MSG(!Parsed[0], "a path of %d characters is opened", (int)wcslen(Parsed));
}

static void
Given(int Length)
{
    ICLRRuntimeInfo *Info = NULL;

    HOST_CHECK(get_runtime_info(Text(L"C:\\Program\\", Length - 4, L".exe"), L"v4.0.30319", L"C:\\Given.config", NULL, 0, 0, FALSE, &Info) == S_OK);
    HOST_CHECK(Info == &runtimes[3].ICLRRuntimeInfo_iface && !wcscmp(Parsed, L"C:\\Given.config"));
}

int
main(void)
{
    Run("program path of this length", Choose, 20, 20);
    Run("program path of this length", Choose, 248, 270);
    Run("program path of this length", Choose, 1000, 1000);
    Run("given configuration, program path of this length", Given, 252, 262);
    return HOST_CHECK_DONE();
}
