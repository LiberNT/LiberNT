/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for signal and raise
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <float.h>
#include <signal.h>

typedef void (__cdecl *SIGNAL_HANDLER)(int);
typedef SIGNAL_HANDLER (__cdecl *SIGNAL_FN)(int, SIGNAL_HANDLER);
typedef int (__cdecl *RAISE_FN)(int);

static SIGNAL_FN SignalFn;
static RAISE_FN RaiseFn;
static int Calls;
static int LastSignal;
static int LastFpeCode;

static void __cdecl NormalHandler(int Sig)
{
    ++Calls;
    LastSignal = Sig;
}

static void __cdecl FpeHandler(int Sig, int Code)
{
    ++Calls;
    LastSignal = Sig;
    LastFpeCode = Code;
}

static int ActionId(SIGNAL_HANDLER Action)
{
    if (Action == SIG_ERR) return -1;
    if (Action == SIG_DFL) return 0;
    if (Action == SIG_IGN) return 1;
    if (Action == SIG_GET) return 2;
    if (Action == SIG_SGE) return 3;
    if (Action == SIG_ACK) return 4;
    if (Action == NormalHandler) return 10;
    if (Action == (SIGNAL_HANDLER)FpeHandler) return 11;
    return 99;
}

static void CheckSignal(int Sig, SIGNAL_HANDLER Action, int ExpectedResult, int ExpectedErrno, const char *Name)
{
    SIGNAL_HANDLER Result;
    int Error;

    errno = 7;
    Result = SignalFn(Sig, Action);
    Error = errno;
    ok(ActionId(Result) == ExpectedResult && Error == ExpectedErrno,
       "%s signal(%d, action %d): expected result %d/errno %d, got result %d/errno %d\n",
       Name, Sig, ActionId(Action), ExpectedResult, ExpectedErrno, ActionId(Result), Error);
}

static void CheckRaise(int Sig, int ExpectedResult, int ExpectedErrno, int ExpectedCalls,
                       int ExpectedLast, int ExpectedFpeCode, const char *Name)
{
    int Result;
    int Error;

    errno = 7;
    Calls = 0;
    LastSignal = -1;
    LastFpeCode = -1;
    Result = RaiseFn(Sig);
    Error = errno;
    ok(Result == ExpectedResult && Error == ExpectedErrno && Calls == ExpectedCalls &&
       LastSignal == ExpectedLast && LastFpeCode == ExpectedFpeCode,
       "%s raise(%d): expected result %d/errno %d/calls %d/last %d/fpecode %d, got result %d/errno %d/calls %d/last %d/fpecode %d\n",
       Name, Sig, ExpectedResult, ExpectedErrno, ExpectedCalls, ExpectedLast, ExpectedFpeCode,
       Result, Error, Calls, LastSignal, LastFpeCode);
}

static void CheckOrdinarySignal(int Sig, const char *Name)
{
    SIGNAL_HANDLER Handler = Sig == SIGFPE ? (SIGNAL_HANDLER)FpeHandler : NormalHandler;
    int ExpectedHandler = Sig == SIGFPE ? 11 : 10;
    int ExpectedAfterRaise = (Sig == SIGILL || Sig == SIGSEGV) ? 99 : 0;
    int ExpectedFpeCode = Sig == SIGFPE ? _FPE_EXPLICITGEN : -1;

    CheckSignal(Sig, SIG_IGN, 0, 7, Name);
    CheckSignal(Sig, SIG_GET, 1, 7, Name);
    CheckRaise(Sig, 0, 7, 0, -1, -1, Name);
    CheckSignal(Sig, Handler, 1, 7, Name);
    CheckSignal(Sig, SIG_GET, ExpectedHandler, 7, Name);
    CheckRaise(Sig, 0, 7, 1, Sig, ExpectedFpeCode, Name);
    CheckSignal(Sig, SIG_GET, ExpectedAfterRaise, 7, Name);
    SignalFn(Sig, SIG_DFL);
}

START_TEST(runtime_signal)
{
    static const int Supported[] = { SIGINT, SIGBREAK, SIGTERM, SIGFPE, SIGILL, SIGSEGV };
    static const int Invalid[] = { -1, 0, 1, 3, 5, 7, 9, 10, 13, 16, 17, 23, 100 };
    HMODULE Ucrtbase = GetModuleHandleA("ucrtbase.dll");
    size_t Index;

    ok(Ucrtbase != NULL, "ucrtbase.dll is not loaded\n");
    if (Ucrtbase == NULL)
        return;

    SignalFn = (SIGNAL_FN)GetProcAddress(Ucrtbase, "signal");
    RaiseFn = (RAISE_FN)GetProcAddress(Ucrtbase, "raise");
    ok(SignalFn != NULL, "signal is not exported\n");
    ok(RaiseFn != NULL, "raise is not exported\n");
    if (SignalFn == NULL || RaiseFn == NULL)
        return;

    for (Index = 0; Index < ARRAYSIZE(Supported); ++Index)
        CheckSignal(Supported[Index], SIG_GET, 0, 7, "initial");
    CheckSignal(SIGABRT, SIG_GET, 0, 7, "initial-abort");
    CheckSignal(SIGABRT_COMPAT, SIG_GET, 0, 7, "initial-abort-compat");

    for (Index = 0; Index < ARRAYSIZE(Invalid); ++Index)
    {
        int ExpectedErrno = (Invalid[Index] == 1 || Invalid[Index] == 3 || Invalid[Index] == 13 ||
                             Invalid[Index] == 16 || Invalid[Index] == 17) ? 7 : EINVAL;
        CheckSignal(Invalid[Index], SIG_GET, -1, ExpectedErrno, "invalid-get");
        CheckSignal(Invalid[Index], NormalHandler, -1, ExpectedErrno, "invalid-custom");
    }

    CheckSignal(SIGTERM, SIG_SGE, -1, EINVAL, "bad-action");
    CheckSignal(SIGTERM, SIG_ACK, -1, EINVAL, "bad-action");
    CheckSignal(SIGFPE, SIG_SGE, -1, EINVAL, "bad-action");
    CheckSignal(SIGINT, SIG_ACK, -1, EINVAL, "bad-action");

    for (Index = 0; Index < ARRAYSIZE(Supported); ++Index)
        CheckOrdinarySignal(Supported[Index], "ordinary");

    CheckSignal(SIGTERM, NormalHandler, 0, 7, "explicit-default");
    CheckSignal(SIGTERM, SIG_DFL, 10, 7, "explicit-default");
    CheckSignal(SIGTERM, SIG_GET, 0, 7, "explicit-default");

    CheckSignal(SIGABRT, NormalHandler, 0, 7, "abort-set");
    CheckSignal(SIGABRT_COMPAT, SIG_GET, 10, 7, "abort-compat-get");
    CheckRaise(SIGABRT_COMPAT, 0, 7, 1, SIGABRT_COMPAT, -1, "abort-compat");
    CheckSignal(SIGABRT, SIG_GET, 0, 7, "abort-after");

    CheckSignal(SIGABRT_COMPAT, NormalHandler, 0, 7, "abort-compat-set");
    CheckSignal(SIGABRT, SIG_GET, 10, 7, "abort-get");
    CheckRaise(SIGABRT, 0, 7, 1, SIGABRT, -1, "abort");
    CheckSignal(SIGABRT_COMPAT, SIG_GET, 0, 7, "abort-compat-after");
}
