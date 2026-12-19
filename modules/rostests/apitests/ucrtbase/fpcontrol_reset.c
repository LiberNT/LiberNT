/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for _fpreset
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <float.h>

typedef unsigned int (__cdecl *PFN_CONTROLFP)(unsigned int, unsigned int);
typedef unsigned int (__cdecl *PFN_STATUSFP)(void);
typedef unsigned int (__cdecl *PFN_CLEARFP)(void);
typedef void (__cdecl *PFN_FPRESET)(void);

static PFN_CONTROLFP p_controlfp;
static PFN_STATUSFP p_statusfp;
static PFN_CLEARFP p_clearfp;
static PFN_FPRESET p_fpreset;

static BOOL Init(void)
{
    HMODULE Dll = LoadLibraryA(TEST_DLL_NAME);

    ok(Dll != NULL, "LoadLibraryA(%s) failed\n", TEST_DLL_NAME);
    if (!Dll)
        return FALSE;

    p_controlfp = (PFN_CONTROLFP)GetProcAddress(Dll, "_controlfp");
    p_statusfp = (PFN_STATUSFP)GetProcAddress(Dll, "_statusfp");
    p_clearfp = (PFN_CLEARFP)GetProcAddress(Dll, "_clearfp");
    p_fpreset = (PFN_FPRESET)GetProcAddress(Dll, "_fpreset");
    ok(p_controlfp != NULL, "_controlfp is not exported\n");
    ok(p_statusfp != NULL, "_statusfp is not exported\n");
    ok(p_clearfp != NULL, "_clearfp is not exported\n");
    ok(p_fpreset != NULL, "_fpreset is not exported\n");
    return p_controlfp != NULL && p_statusfp != NULL && p_clearfp != NULL && p_fpreset != NULL;
}

START_TEST(fpcontrol_reset)
{
    volatile double Zero = 0.0;
    volatile double One = 1.0;
    volatile double Result;
    unsigned int Initial;
    unsigned int StatusBefore;
    unsigned int StatusAfter;
    unsigned int Restored;
    int ErrorAfter;

    if (!Init())
    {
        skip("Floating-point control exports are unavailable\n");
        return;
    }

    Initial = p_controlfp(0, 0);
    p_controlfp(0xffffffff, 0xffffffff);
    p_clearfp();

    Result = One / Zero;
    (void)Result;
    StatusBefore = p_statusfp();
    ok((StatusBefore & _SW_ZERODIVIDE) != 0,
       "divide by zero produced status %x\n", StatusBefore);

    errno = 12345;
    p_fpreset();
    ErrorAfter = errno;
    StatusAfter = p_statusfp();
    Restored = p_controlfp(0, 0);

    ok(StatusAfter == 0, "_fpreset left status %x\n", StatusAfter);
    ok(Restored == Initial,
       "_fpreset restored control state %x, expected %x\n", Restored, Initial);
    ok(ErrorAfter == 12345, "_fpreset changed errno to %d\n", ErrorAfter);
}
