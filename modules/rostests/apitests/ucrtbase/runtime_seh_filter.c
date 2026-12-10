/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for CRT structured exception filters
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <float.h>
#include <signal.h>
#include <stdint.h>

#define XCPT_ACCESS_VIOLATION       0xC0000005ul
#define XCPT_ILLEGAL_INSTRUCTION    0xC000001Dul
#define XCPT_FLOAT_DIVIDE_BY_ZERO   0xC000008Eul
#define XCPT_FLOAT_INVALID_OPERATION 0xC0000090ul
#define XCPT_PRIVILEGED_INSTRUCTION 0xC0000096ul
#define XCPT_UNKNOWN                0xC00000FFul
#define XCPT_CPP_EXCEPTION          0xE06D7363ul

typedef int (__cdecl *SEH_FILTER_FN)(unsigned long, void *);
typedef void (__cdecl *NORMAL_HANDLER)(int);
typedef NORMAL_HANDLER (__cdecl *SIGNAL_FN)(int, NORMAL_HANDLER);
typedef void **(__cdecl *XCPTINFOPTRS_FN)(void);

static SEH_FILTER_FN FilterDll;
static SEH_FILTER_FN FilterExe;
static SIGNAL_FN SignalFn;
static XCPTINFOPTRS_FN XcptInfoPtrsFn;
static NORMAL_HANDLER const SignalIgnore = (NORMAL_HANDLER)(uintptr_t)1;
static unsigned Calls;
static int LastSignal;
static int LastFpeCode;
static void *FilterArgument;
static void *ObservedXcptInfo;

static void __cdecl NormalHandler(int Sig)
{
    void **XcptInfoSlot;

    ++Calls;
    LastSignal = Sig;
    XcptInfoSlot = XcptInfoPtrsFn ? XcptInfoPtrsFn() : NULL;
    ObservedXcptInfo = XcptInfoSlot ? *XcptInfoSlot : NULL;
}

static void __cdecl FpeHandler(int Sig, int Code)
{
    ++Calls;
    LastSignal = Sig;
    LastFpeCode = Code;
}

static void CheckFilter(SEH_FILTER_FN Filter, unsigned long Exception, int Expected,
                        unsigned ExpectedCalls, const char *Name)
{
    int Result;
    int Error;

    errno = 7;
    Calls = 0;
    LastSignal = -1;
    LastFpeCode = -1;
    ObservedXcptInfo = NULL;
    Result = Filter(Exception, FilterArgument);
    FilterArgument = NULL;
    Error = errno;
    ok(Result == Expected && Error == 7 && Calls == ExpectedCalls,
       "%s exception 0x%lx: expected result %d/errno 7/calls %u, got result %d/errno %d/calls %u\n",
       Name, Exception, Expected, ExpectedCalls, Result, Error, Calls);
}

static int ActionId(NORMAL_HANDLER Action)
{
    if (Action == SIG_ERR) return -1;
    if (Action == SIG_DFL) return 0;
    if (Action == SignalIgnore) return 1;
    if (Action == NormalHandler) return 10;
    if (Action == (NORMAL_HANDLER)FpeHandler) return 11;
    return 99;
}

START_TEST(runtime_seh_filter)
{
    HMODULE Ucrtbase = GetModuleHandleA("ucrtbase.dll");
    NORMAL_HANDLER Previous;

    ok(Ucrtbase != NULL, "ucrtbase.dll is not loaded\n");
    if (Ucrtbase == NULL)
        return;

    FilterDll = (SEH_FILTER_FN)GetProcAddress(Ucrtbase, "_seh_filter_dll");
    FilterExe = (SEH_FILTER_FN)GetProcAddress(Ucrtbase, "_seh_filter_exe");
    SignalFn = (SIGNAL_FN)GetProcAddress(Ucrtbase, "signal");
    XcptInfoPtrsFn = (XCPTINFOPTRS_FN)GetProcAddress(Ucrtbase, "__pxcptinfoptrs");
    ok(FilterDll != NULL, "_seh_filter_dll is not exported\n");
    ok(FilterExe != NULL, "_seh_filter_exe is not exported\n");
    ok(SignalFn != NULL, "signal is not exported\n");
    ok(XcptInfoPtrsFn != NULL, "__pxcptinfoptrs is not exported\n");
    if (FilterDll == NULL || FilterExe == NULL || SignalFn == NULL || XcptInfoPtrsFn == NULL)
        return;

    {
        void **XcptInfoSlot;
        void **XcptInfoSlotAgain;
        int Error;

        errno = 7;
        XcptInfoSlot = XcptInfoPtrsFn();
        XcptInfoSlotAgain = XcptInfoPtrsFn();
        Error = errno;
        ok(XcptInfoSlot != NULL, "exception-info slot is null\n");
        ok(XcptInfoSlotAgain == XcptInfoSlot, "exception-info slot is unstable\n");
        ok(Error == 7, "exception-info accessor errno %d\n", Error);
        if (XcptInfoSlot != NULL)
            ok(*XcptInfoSlot == NULL, "initial exception-info slot is %p\n", *XcptInfoSlot);
    }

    CheckFilter(FilterExe, XCPT_UNKNOWN, 0, 0, "exe unknown");
    CheckFilter(FilterExe, XCPT_ACCESS_VIOLATION, 0, 0, "exe default access violation");
    CheckFilter(FilterExe, XCPT_ILLEGAL_INSTRUCTION, 0, 0, "exe default illegal instruction");
    CheckFilter(FilterExe, XCPT_FLOAT_DIVIDE_BY_ZERO, 0, 0, "exe default floating divide");
    CheckFilter(FilterDll, XCPT_UNKNOWN, 0, 0, "dll unknown");
    CheckFilter(FilterDll, XCPT_ACCESS_VIOLATION, 0, 0, "dll ordinary exception");
    CheckFilter(FilterDll, XCPT_CPP_EXCEPTION, 0, 0, "dll C++ exception");

    Previous = SignalFn(SIGSEGV, SignalIgnore);
    ok(ActionId(Previous) == 0, "initial SIGSEGV action id %d\n", ActionId(Previous));
    CheckFilter(FilterExe, XCPT_ACCESS_VIOLATION, -1, 0, "exe ignored access violation");
    CheckFilter(FilterExe, XCPT_ILLEGAL_INSTRUCTION, 0, 0, "exe unrelated illegal instruction");
    CheckFilter(FilterDll, XCPT_ACCESS_VIOLATION, 0, 0, "dll ignored access violation");
    Previous = SignalFn(SIGSEGV, SIG_DFL);
    ok(ActionId(Previous) == 1, "SIGSEGV ignore restore action id %d\n", ActionId(Previous));

    Previous = SignalFn(SIGILL, NormalHandler);
    ok(ActionId(Previous) == 0, "initial SIGILL action id %d\n", ActionId(Previous));
    {
        int ExceptionCookie;

        FilterArgument = &ExceptionCookie;
        CheckFilter(FilterExe, XCPT_ILLEGAL_INSTRUCTION, -1, 1, "exe custom illegal instruction");
        ok(LastSignal == SIGILL, "illegal-instruction handler signal %d expected %d\n", LastSignal, SIGILL);
        ok(ObservedXcptInfo == &ExceptionCookie, "illegal-instruction exception info %p expected %p\n", ObservedXcptInfo, &ExceptionCookie);
    }
    CheckFilter(FilterExe, XCPT_PRIVILEGED_INSTRUCTION, -1, 1, "exe custom privileged instruction");
    ok(LastSignal == SIGILL, "privileged-instruction handler signal %d expected %d\n", LastSignal, SIGILL);
    CheckFilter(FilterExe, XCPT_ILLEGAL_INSTRUCTION, 0, 0, "exe reset illegal instruction");
    Previous = SignalFn(SIGILL, SIG_DFL);
    ok(ActionId(Previous) == 0, "SIGILL first-entry reset action id %d\n", ActionId(Previous));

    Previous = SignalFn(SIGFPE, (NORMAL_HANDLER)FpeHandler);
    ok(ActionId(Previous) == 0, "initial SIGFPE action id %d\n", ActionId(Previous));
    CheckFilter(FilterExe, XCPT_FLOAT_DIVIDE_BY_ZERO, -1, 1, "exe custom floating divide");
    ok(LastSignal == SIGFPE, "floating handler signal %d expected %d\n", LastSignal, SIGFPE);
    ok(LastFpeCode == _FPE_ZERODIVIDE, "floating handler code %d expected %d\n", LastFpeCode, _FPE_ZERODIVIDE);
    CheckFilter(FilterExe, XCPT_FLOAT_INVALID_OPERATION, 0, 0, "exe reset floating invalid");
    Previous = SignalFn(SIGFPE, SIG_DFL);
    ok(ActionId(Previous) == 0, "SIGFPE reset action id %d\n", ActionId(Previous));
}
