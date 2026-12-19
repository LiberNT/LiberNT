/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test signal/raise operations against Windows 11 behavior
 * COPYRIGHT:   Copyright 2026 LiberNT
 *
 * Every row pinned to black-box Windows 11 behavior harvested 2026-12-16
 * (WoW64 and native amd64, byte-identical): a first install returns SIG_DFL
 * and leaves errno untouched, a raised handler runs exactly once and then
 * resets to SIG_DFL, SIG_IGN makes raise a successful no-op, invalid signums
 * fail with EINVAL, and only raise routes invalid signums through the
 * invalid-parameter handler while signal does not.
 *
 * errno is captured into a local immediately after every CRT call: the
 * assertion helpers themselves may disturb errno, so no assertion ever
 * reads it directly.
 */
#include <apitest.h>
#include <errno.h>
#include <signal.h>

static volatile int InvokeCount;
static volatile int LastSig;
static volatile unsigned int BadParamCalls;

static void __cdecl TestBadParam(const wchar_t *Expression,
                                 const wchar_t *Function,
                                 const wchar_t *File,
                                 unsigned int Line,
                                 uintptr_t Reserved)
{
    (void)Expression;
    (void)Function;
    (void)File;
    (void)Line;
    (void)Reserved;
    BadParamCalls++;
}

static void CDECL CountingHandler(int Sig)
{
    InvokeCount++;
    LastSig = Sig;
}

static void TestInstallAndRaise(void)
{
    void (*Prev)(int);
    int Result;
    int SavedErrno;

    /* First install returns SIG_DFL and leaves errno untouched. */
    errno = 7;
    Prev = signal(SIGINT, CountingHandler);
    SavedErrno = errno;
    ok(Prev == SIG_DFL, "first install prev %p\n", (void *)Prev);
    ok(SavedErrno == 7, "first install errno %d\n", SavedErrno);
    if (Prev != SIG_DFL)
        return;

    /* raise invokes the handler exactly once, returns 0, errno untouched. */
    InvokeCount = 0;
    LastSig = 0;
    errno = 7;
    Result = raise(SIGINT);
    SavedErrno = errno;
    ok(Result == 0, "raise returned %d\n", Result);
    ok(InvokeCount == 1, "handler invocations %d\n", (int)InvokeCount);
    ok(LastSig == SIGINT, "handler signum %d\n", (int)LastSig);
    ok(SavedErrno == 7, "raise errno %d\n", SavedErrno);

    /* The handler resets to SIG_DFL after firing: reinstalling reads back
     * SIG_DFL, not the previously installed handler. */
    Prev = signal(SIGINT, CountingHandler);
    ok(Prev == SIG_DFL, "post-raise reinstall prev %p\n", (void *)Prev);

    /* Leave SIGINT at the default so this section is state-neutral. */
    signal(SIGINT, SIG_DFL);
}

static void TestIgnore(void)
{
    void (*Prev)(int);
    int Result;
    int SavedErrno;

    /* Self-contained setup: install our own handler first so the section
     * measures the same thing regardless of what ran before it. On a
     * default SIGINT disposition this install reads back SIG_DFL. */
    signal(SIGINT, SIG_DFL);
    Prev = signal(SIGINT, CountingHandler);
    ok(Prev == SIG_DFL, "ignore setup install prev %p\n", (void *)Prev);
    if (Prev != SIG_DFL)
    {
        signal(SIGINT, SIG_DFL);
        return;
    }

    /* Installing SIG_IGN over our handler reads the handler back. If the
     * install fails, the raise below must not run: the handler left in
     * place would fire and measure the wrong thing. */
    Prev = signal(SIGINT, SIG_IGN);
    ok(Prev == CountingHandler, "ignore install prev %p\n", (void *)Prev);
    if (Prev != CountingHandler)
    {
        signal(SIGINT, SIG_DFL);
        return;
    }

    InvokeCount = 0;
    errno = 7;
    Result = raise(SIGINT);
    SavedErrno = errno;
    ok(Result == 0, "raise with SIG_IGN returned %d\n", Result);
    ok(InvokeCount == 0, "SIG_IGN handler invocations %d\n", (int)InvokeCount);
    ok(SavedErrno == 7, "raise with SIG_IGN errno %d\n", SavedErrno);

    /* Restore SIG_DFL so later sections start from the default. */
    signal(SIGINT, SIG_DFL);
}

static void TestTermReset(void)
{
    void (*Prev)(int);
    int Result;
    int SavedErrno;

    errno = 7;
    Prev = signal(SIGTERM, CountingHandler);
    SavedErrno = errno;
    ok(Prev == SIG_DFL, "SIGTERM first install prev %p\n", (void *)Prev);
    ok(SavedErrno == 7, "SIGTERM install errno %d\n", SavedErrno);
    if (Prev != SIG_DFL)
        return;

    InvokeCount = 0;
    LastSig = 0;
    Result = raise(SIGTERM);
    SavedErrno = errno;
    ok(Result == 0, "raise(SIGTERM) returned %d\n", Result);
    ok(InvokeCount == 1, "SIGTERM handler invocations %d\n", (int)InvokeCount);
    ok(LastSig == SIGTERM, "SIGTERM handler signum %d\n", (int)LastSig);

    /* SIGTERM handlers reset after firing as well. */
    Prev = signal(SIGTERM, CountingHandler);
    ok(Prev == SIG_DFL, "SIGTERM post-raise reinstall prev %p\n", (void *)Prev);
    signal(SIGTERM, SIG_DFL);
}

static void TestInvalidSignum(void)
{
    void (*Prev)(int);
    unsigned int Before;
    int Result;
    int SavedErrno;

    /* signal() rejects invalid signums with EINVAL and does not invoke the
     * invalid-parameter handler. */
    Before = BadParamCalls;
    errno = 7;
    Prev = signal(999, CountingHandler);
    SavedErrno = errno;
    ok(Prev == SIG_ERR, "signal(999) prev %p\n", (void *)Prev);
    ok(SavedErrno == EINVAL, "signal(999) errno %d\n", SavedErrno);
    ok(BadParamCalls == Before, "signal(999) bad-param calls %u\n", BadParamCalls);

    errno = 7;
    Prev = signal(0, CountingHandler);
    SavedErrno = errno;
    ok(Prev == SIG_ERR, "signal(0) prev %p\n", (void *)Prev);
    ok(SavedErrno == EINVAL, "signal(0) errno %d\n", SavedErrno);
    ok(BadParamCalls == Before, "signal(0) bad-param calls %u\n", BadParamCalls);

    errno = 7;
    Prev = signal(NSIG, CountingHandler);
    SavedErrno = errno;
    ok(Prev == SIG_ERR, "signal(NSIG) prev %p\n", (void *)Prev);
    ok(SavedErrno == EINVAL, "signal(NSIG) errno %d\n", SavedErrno);
    ok(BadParamCalls == Before, "signal(NSIG) bad-param calls %u\n", BadParamCalls);

    /* raise() rejects invalid signums with EINVAL and does invoke the
     * invalid-parameter handler. */
    Before = BadParamCalls;
    errno = 7;
    Result = raise(999);
    SavedErrno = errno;
    ok(Result == -1, "raise(999) returned %d\n", Result);
    ok(SavedErrno == EINVAL, "raise(999) errno %d\n", SavedErrno);
    ok(BadParamCalls == Before + 1, "raise(999) bad-param calls %u\n", BadParamCalls);

    errno = 7;
    Result = raise(0);
    SavedErrno = errno;
    ok(Result == -1, "raise(0) returned %d\n", Result);
    ok(SavedErrno == EINVAL, "raise(0) errno %d\n", SavedErrno);
    ok(BadParamCalls == Before + 2, "raise(0) bad-param calls %u\n", BadParamCalls);
}

static void TestNsigBoundary(void)
{
    void (*Prev)(int);
    int SavedErrno;

    /* NSIG - 1 is a valid signum. */
    errno = 7;
    Prev = signal(NSIG - 1, CountingHandler);
    SavedErrno = errno;
    ok(Prev == SIG_DFL, "signal(NSIG-1) prev %p\n", (void *)Prev);
    ok(SavedErrno == 7, "signal(NSIG-1) errno %d\n", SavedErrno);
    signal(NSIG - 1, SIG_DFL);

    /* SIGBREAK installs cleanly. */
    errno = 7;
    Prev = signal(SIGBREAK, CountingHandler);
    SavedErrno = errno;
    ok(Prev == SIG_DFL, "SIGBREAK install prev %p\n", (void *)Prev);
    ok(SavedErrno == 7, "SIGBREAK install errno %d\n", SavedErrno);
    signal(SIGBREAK, SIG_DFL);
}

START_TEST(sig_validation)
{
    _invalid_parameter_handler OldBadParam;

    BadParamCalls = 0;
    OldBadParam = _set_invalid_parameter_handler(TestBadParam);

    TestInstallAndRaise();
    TestIgnore();
    TestTermReset();
    TestInvalidSignum();
    TestNsigBoundary();

    _set_invalid_parameter_handler(OldBadParam);
}
