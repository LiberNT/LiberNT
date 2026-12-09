/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Validate new handler and new mode accessors
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <new.h>
#include <stdlib.h>

typedef _PNH (__cdecl *SETNEWHANDLER)(_PNH);
typedef _PNH (__cdecl *QUERYNEWHANDLER)(void);
typedef int (__cdecl *SETNEWMODE)(int);
typedef int (__cdecl *QUERYNEWMODE)(void);
typedef int (__cdecl *CALLNEWH)(size_t);

static SETNEWHANDLER p_set_new_handler;
static QUERYNEWHANDLER p_query_new_handler;
static SETNEWMODE p_set_new_mode;
static QUERYNEWMODE p_query_new_mode;
static CALLNEWH p_callnewh;
static unsigned InvalidParameters;
static unsigned NewHandlerCalls;
static size_t LastNewHandlerSize;
static int NewHandlerResult;

static void __cdecl CountInvalidParameter(const wchar_t *Expression,
                                          const wchar_t *Function,
                                          const wchar_t *File,
                                          unsigned Line,
                                          uintptr_t Reserved)
{
    ++InvalidParameters;
}

static int __cdecl TestNewHandler(size_t Size)
{
    ++NewHandlerCalls;
    LastNewHandlerSize = Size;
    return NewHandlerResult;
}

static void CheckNewMode(const char *Name, int Value, int ExpectedResult,
                         int ExpectedErrno, int ExpectedAfter, unsigned ExpectedHandlers)
{
    int Result;
    int Error;
    int After;

    errno = 7;
    Result = p_set_new_mode(Value);
    Error = errno;
    After = p_query_new_mode();
    ok(Result == ExpectedResult, "%s result %d expected %d\n", Name, Result, ExpectedResult);
    ok(Error == ExpectedErrno, "%s errno %d expected %d\n", Name, Error, ExpectedErrno);
    ok(After == ExpectedAfter, "%s after %d expected %d\n", Name, After, ExpectedAfter);
    ok(InvalidParameters == ExpectedHandlers, "%s handlers %u expected %u\n", Name, InvalidParameters, ExpectedHandlers);
}

START_TEST(runtime_new_handler)
{
    HMODULE Ucrt = GetModuleHandleA(TEST_DLL_NAME);
    _invalid_parameter_handler OldInvalidHandler;
    _PNH InitialHandler;
    _PNH Previous;
    int Error;

    p_set_new_handler = (SETNEWHANDLER)GetProcAddress(Ucrt, "_set_new_handler");
    p_query_new_handler = (QUERYNEWHANDLER)GetProcAddress(Ucrt, "_query_new_handler");
    p_set_new_mode = (SETNEWMODE)GetProcAddress(Ucrt, "_set_new_mode");
    p_query_new_mode = (QUERYNEWMODE)GetProcAddress(Ucrt, "_query_new_mode");
    p_callnewh = (CALLNEWH)GetProcAddress(Ucrt, "_callnewh");
    ok(p_set_new_handler && p_query_new_handler, "new handler exports are missing\n");
    ok(p_set_new_mode && p_query_new_mode, "new mode exports are missing\n");
    ok(p_callnewh != NULL, "_callnewh export is missing\n");
    if (!p_set_new_handler || !p_query_new_handler || !p_set_new_mode || !p_query_new_mode || !p_callnewh)
        return;

    OldInvalidHandler = _set_invalid_parameter_handler(CountInvalidParameter);
    InitialHandler = p_query_new_handler();
    ok(InitialHandler == NULL, "initial new handler is not null\n");

    errno = 7;
    Previous = p_set_new_handler(TestNewHandler);
    Error = errno;
    ok(Previous == InitialHandler, "new handler set did not return the initial handler\n");
    ok(p_query_new_handler() == TestNewHandler, "new handler was not installed\n");
    ok(Error == 7, "new handler set errno %d expected 7\n", Error);

    errno = 7;
    Previous = p_set_new_handler(NULL);
    Error = errno;
    ok(Previous == TestNewHandler, "new handler clear did not return the previous handler\n");
    ok(p_query_new_handler() == NULL, "new handler was not cleared\n");
    ok(Error == 7, "new handler clear errno %d expected 7\n", Error);
    ok(NewHandlerCalls == 0, "new handler was called during accessor tests\n");

    errno = 7;
    ok(p_callnewh(123) == 0, "callnewh without handler did not return zero\n");
    ok(errno == 7, "callnewh without handler errno %d expected 7\n", errno);
    ok(NewHandlerCalls == 0, "callnewh invoked a missing handler\n");

    p_set_new_handler(TestNewHandler);
    NewHandlerResult = 1;
    errno = 7;
    ok(p_callnewh(123) == 1, "callnewh success did not return one\n");
    ok(NewHandlerCalls == 1, "callnewh success calls %u expected 1\n", NewHandlerCalls);
    ok(LastNewHandlerSize == 123, "callnewh size %Iu expected 123\n", LastNewHandlerSize);
    ok(errno == 7, "callnewh success errno %d expected 7\n", errno);

    ok(p_callnewh(0) == 1, "callnewh zero size did not return one\n");
    ok(LastNewHandlerSize == 0, "callnewh zero size %Iu expected 0\n", LastNewHandlerSize);
    NewHandlerResult = 0;
    ok(p_callnewh(456) == 0, "callnewh failure did not return zero\n");
    ok(NewHandlerCalls == 3, "callnewh failure calls %u expected 3\n", NewHandlerCalls);
    ok(LastNewHandlerSize == 456, "callnewh failure size %Iu expected 456\n", LastNewHandlerSize);
    p_set_new_handler(NULL);

    ok(p_query_new_mode() == 0, "initial new mode %d expected 0\n", p_query_new_mode());
    CheckNewMode("one", 1, 0, 7, 1, 0);
    CheckNewMode("zero", 0, 1, 7, 0, 0);
    CheckNewMode("two", 2, -1, EINVAL, 0, 1);
    CheckNewMode("negative", -1, -1, EINVAL, 0, 2);
    CheckNewMode("restore-zero", 0, 0, 7, 0, 2);

    p_set_new_handler(InitialHandler);
    _set_invalid_parameter_handler(OldInvalidHandler);
}
