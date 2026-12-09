/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Validate CRT application-type runtime state
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <corecrt_startup.h>
#include <errno.h>

typedef _crt_app_type (__cdecl *QUERY_APP_TYPE)(void);
typedef void (__cdecl *SET_APP_TYPE)(_crt_app_type);

static QUERY_APP_TYPE p_query_app_type;
static SET_APP_TYPE p_set_app_type;

static void CheckTransition(const char *Name, _crt_app_type Type)
{
    _crt_app_type After;
    int SetError;
    int QueryError;

    errno = 7;
    p_set_app_type(Type);
    SetError = errno;

    errno = 7;
    After = p_query_app_type();
    QueryError = errno;

    ok(After == Type, "%s query result %d expected %d\n", Name, After, Type);
    ok(SetError == 7, "%s set errno %d expected 7\n", Name, SetError);
    ok(QueryError == 7, "%s query errno %d expected 7\n", Name, QueryError);
}

START_TEST(runtime_app_type)
{
    HMODULE Ucrt = GetModuleHandleA(TEST_DLL_NAME);
    _crt_app_type Initial;
    _crt_app_type AfterRestore;
    int Error;

    p_query_app_type = (QUERY_APP_TYPE)GetProcAddress(Ucrt, "_query_app_type");
    p_set_app_type = (SET_APP_TYPE)GetProcAddress(Ucrt, "_set_app_type");
    ok(p_query_app_type != NULL, "_query_app_type export is missing\n");
    ok(p_set_app_type != NULL, "_set_app_type export is missing\n");
    if (!p_query_app_type || !p_set_app_type)
        return;

    errno = 7;
    Initial = p_query_app_type();
    Error = errno;
    ok(Initial == _crt_unknown_app || Initial == _crt_console_app || Initial == _crt_gui_app,
       "initial app type %d is not a defined value\n", Initial);
    ok(Error == 7, "initial query errno %d expected 7\n", Error);

    CheckTransition("console", _crt_console_app);
    CheckTransition("gui", _crt_gui_app);
    CheckTransition("unknown", _crt_unknown_app);
    CheckTransition("console-again", _crt_console_app);

    p_set_app_type(Initial);
    errno = 7;
    AfterRestore = p_query_app_type();
    Error = errno;
    ok(AfterRestore == Initial, "restored app type %d expected %d\n", AfterRestore, Initial);
    ok(Error == 7, "restore query errno %d expected 7\n", Error);
}
