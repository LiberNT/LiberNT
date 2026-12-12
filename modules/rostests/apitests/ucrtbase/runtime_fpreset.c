/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Validate floating-point reset and status behavior
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <float.h>

typedef unsigned int (__cdecl *CONTROLFP)(unsigned int, unsigned int);
typedef unsigned int (__cdecl *STATUSFP)(void);
typedef unsigned int (__cdecl *CLEARFP)(void);
typedef void (__cdecl *FPRESET)(void);

static CONTROLFP p_controlfp;
static CONTROLFP p_control87;
static STATUSFP p_statusfp;
static CLEARFP p_clearfp;
static FPRESET p_fpreset;

START_TEST(runtime_fpreset)
{
    HMODULE Ucrt = GetModuleHandleA(TEST_DLL_NAME);
    volatile double Zero = 0.0;
    volatile double One = 1.0;
    volatile double Sink;
    unsigned int InitialControl;
    unsigned int Status;
    unsigned int ClearResult;
    int Error;

    p_controlfp = (CONTROLFP)GetProcAddress(Ucrt, "_controlfp");
    p_control87 = (CONTROLFP)GetProcAddress(Ucrt, "_control87");
    p_statusfp = (STATUSFP)GetProcAddress(Ucrt, "_statusfp");
    p_clearfp = (CLEARFP)GetProcAddress(Ucrt, "_clearfp");
    p_fpreset = (FPRESET)GetProcAddress(Ucrt, "_fpreset");
    ok(p_controlfp && p_control87 && p_statusfp && p_clearfp && p_fpreset, "floating-point control exports are missing\n");
    if (!p_controlfp || !p_control87 || !p_statusfp || !p_clearfp || !p_fpreset)
        return;

    InitialControl = p_controlfp(0, 0);
    ok(InitialControl == 0x0008001fu, "initial control %x expected 0008001f\n", InitialControl);
    ok(p_control87(0, 0) == InitialControl, "initial control87 differs from controlfp\n");
    ok(p_statusfp() == 0, "initial status %x expected 0\n", p_statusfp());

    p_clearfp();
    Sink = One / Zero;
    (void)Sink;
    Status = p_statusfp();
    ok(Status == _SW_ZERODIVIDE, "divide status %x expected %x\n", Status, (unsigned int)_SW_ZERODIVIDE);

    errno = 7;
    ClearResult = p_clearfp();
    Error = errno;
    ok(ClearResult == _SW_ZERODIVIDE, "clear result %x expected %x\n", ClearResult, (unsigned int)_SW_ZERODIVIDE);
    ok(p_statusfp() == 0, "status after clear %x expected 0\n", p_statusfp());
    ok(Error == 7, "clear errno %d expected 7\n", Error);

    p_controlfp(_RC_UP, _MCW_RC);
    ok(p_controlfp(0, 0) == 0x0008021fu, "round-up control %x expected 0008021f\n", p_controlfp(0, 0));
    p_clearfp();
    Sink = One / Zero;
    (void)Sink;
    p_fpreset();
    ok(p_controlfp(0, 0) == InitialControl, "fpreset control %x expected %x\n", p_controlfp(0, 0), InitialControl);
    ok(p_control87(0, 0) == InitialControl, "fpreset control87 %x expected %x\n", p_control87(0, 0), InitialControl);
    ok(p_statusfp() == 0, "fpreset status %x expected 0\n", p_statusfp());

    p_controlfp(InitialControl, 0xffffffffu);
    p_clearfp();
}
