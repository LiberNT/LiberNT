/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The macros of the API tests, for the host
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#ifndef WIN32_NO_STATUS
#define WIN32_NO_STATUS
#endif

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windef.h>
#include <winbase.h>
#include <winnls.h>
#include <winternl.h>
#undef WIN32_NO_STATUS
#include <ntstatus.h>
#define WIN32_NO_STATUS
#include <pseh/pseh2.h>
#include <hostcheck.h>

extern ULONG BadReads;

#define START_TEST(Name) void func_##Name(void)
#define ok(Condition, ...) do { ULONG Failures = HostCheckFailures; HOST_CHECK(Condition); if (HostCheckFailures != Failures) PrintMessage(__VA_ARGS__); } while (0)
#define skip(...) ok(FALSE, __VA_ARGS__)

#define StartSeh()                                                                                  \
{                                                                                                   \
    ULONG OldBadReads = BadReads;                                                                   \
    NTSTATUS ExceptionStatus = STATUS_SUCCESS;                                                      \
    _SEH2_TRY                                                                                       \
    {

#define EndSeh(ExpectedStatus)                                                                      \
    }                                                                                               \
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)                                                         \
    {                                                                                               \
        ExceptionStatus = _SEH2_GetExceptionCode();                                                 \
    }                                                                                               \
    _SEH2_END;                                                                                      \
    HOST_CHECK_MSG(ExceptionStatus == (ExpectedStatus), "exception %#x", (ULONG)ExceptionStatus);   \
    HOST_CHECK_MSG(BadReads == OldBadReads, "%u bad reads", BadReads - OldBadReads);                \
}

int RunTest(void (*Test)(void));
void PrintMessage(const char *Format, ...);
const char *wine_dbgstr_w(const WCHAR *Wide);
