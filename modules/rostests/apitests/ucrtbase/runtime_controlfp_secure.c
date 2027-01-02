/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Validate secure floating-point control behavior
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <errno.h>
#include <float.h>
#include <stdlib.h>

#if defined(_M_ARM64)
/* One bit of FPCR flushes operands and results together */
#define DN_OPERANDS_CONTROL 0x0108001fu
#define DN_RESULTS_CONTROL 0x0108001fu
#else
#define DN_OPERANDS_CONTROL 0x0208001fu
#define DN_RESULTS_CONTROL 0x0308001fu
#endif

typedef int (__cdecl *CONTROLFPS)(unsigned int *, unsigned int, unsigned int);
typedef unsigned int (__cdecl *CONTROLFP)(unsigned int, unsigned int);
typedef unsigned int (__cdecl *STATUSFP)(void);
typedef unsigned int (__cdecl *CLEARFP)(void);
typedef _invalid_parameter_handler (__cdecl *IPHSET)(_invalid_parameter_handler);

static CONTROLFPS p_controlfp_s;
static CONTROLFP p_controlfp;
static STATUSFP p_statusfp;
static CLEARFP p_clearfp;
static IPHSET p_set_iph;
static unsigned int InitialControl;
static unsigned int InvalidCount;

static void __cdecl InvalidHandler(const wchar_t *Expression,
                                   const wchar_t *Function,
                                   const wchar_t *File,
                                   unsigned int Line,
                                   uintptr_t Reserved)
{
    ++InvalidCount;
}

static void ResetControl(void)
{
    p_controlfp(InitialControl, 0xffffffffu);
    p_clearfp();
    errno = 7;
    InvalidCount = 0;
}

static void CheckSuccess(const char *Name,
                         unsigned int NewValue,
                         unsigned int Mask,
                         unsigned int ExpectedControl)
{
    unsigned int Cur = 0xaaaaaaaa;
    unsigned int After;
    int Result;
    int Error;

    ResetControl();
    Result = p_controlfp_s(&Cur, NewValue, Mask);
    Error = errno;
    After = p_controlfp(0, 0);
    ok(Result == 0, "%s result %d expected 0\n", Name, Result);
    ok(Cur == ExpectedControl, "%s output %x expected %x\n", Name, Cur, ExpectedControl);
    ok(After == ExpectedControl, "%s control %x expected %x\n", Name, After, ExpectedControl);
    ok(Error == 7, "%s errno %d expected 7\n", Name, Error);
    ok(InvalidCount == 0, "%s invalid count %u expected 0\n", Name, InvalidCount);
}

static void CheckInvalid(const char *Name,
                         unsigned int NewValue,
                         unsigned int Mask,
                         int HasOutput)
{
    unsigned int Cur = 0xaaaaaaaa;
    unsigned int After;
    int Result;
    int Error;

    ResetControl();
    Result = p_controlfp_s(HasOutput ? &Cur : NULL, NewValue, Mask);
    Error = errno;
    After = p_controlfp(0, 0);
    ok(Result == EINVAL, "%s result %d expected %d\n", Name, Result, EINVAL);
    if (HasOutput)
        ok(Cur == InitialControl, "%s output %x expected %x\n", Name, Cur, InitialControl);
    ok(After == InitialControl, "%s control %x expected %x\n", Name, After, InitialControl);
    ok(Error == EINVAL, "%s errno %d expected %d\n", Name, Error, EINVAL);
    ok(InvalidCount == 1, "%s invalid count %u expected 1\n", Name, InvalidCount);
}

START_TEST(runtime_controlfp_secure)
{
    HMODULE Ucrt = GetModuleHandleA(TEST_DLL_NAME);
    unsigned int Cur;
    unsigned int After;
    _invalid_parameter_handler InitialHandler;
    unsigned int Status;
    int Result;
    int Error;
    volatile double Zero = 0.0;
    volatile double One = 1.0;
    volatile double Sink;

    p_controlfp_s = (CONTROLFPS)GetProcAddress(Ucrt, "_controlfp_s");
    p_controlfp = (CONTROLFP)GetProcAddress(Ucrt, "_controlfp");
    p_statusfp = (STATUSFP)GetProcAddress(Ucrt, "_statusfp");
    p_clearfp = (CLEARFP)GetProcAddress(Ucrt, "_clearfp");
    p_set_iph = (IPHSET)GetProcAddress(Ucrt, "_set_invalid_parameter_handler");
    ok(p_controlfp_s && p_controlfp && p_statusfp && p_clearfp && p_set_iph,
       "secure floating-point control exports are missing\n");
    if (!p_controlfp_s || !p_controlfp || !p_statusfp || !p_clearfp || !p_set_iph)
        return;

    InitialControl = p_controlfp(0, 0);
    ok(InitialControl == 0x0008001fu, "initial control %x expected 0008001f\n", InitialControl);
    InitialHandler = p_set_iph(InvalidHandler);

    CheckSuccess("zero-mask", 0, 0, InitialControl);
    CheckSuccess("zero-mask-new-invalid", 0xffffffffu, 0, InitialControl);
    CheckSuccess("invalid-mask-zero-value", 0, 0x40u, InitialControl);
    CheckSuccess("invalid-value-outside-mask", 0x40u, _MCW_RC, InitialControl);

    ResetControl();
    errno = 7;
    Result = p_controlfp_s(NULL, 0, 0);
    Error = errno;
    After = p_controlfp(0, 0);
    ok(Result == 0, "null-zero result %d expected 0\n", Result);
    ok(After == InitialControl, "null-zero control %x expected %x\n", After, InitialControl);
    ok(Error == 7, "null-zero errno %d expected 7\n", Error);
    ok(InvalidCount == 0, "null-zero invalid count %u expected 0\n", InvalidCount);

    ResetControl();
    errno = 7;
    Result = p_controlfp_s(NULL, _RC_UP, _MCW_RC);
    Error = errno;
    After = p_controlfp(0, 0);
    ok(Result == 0, "null-valid result %d expected 0\n", Result);
    ok(After == 0x0008021fu, "null-valid control %x expected 0008021f\n", After);
    ok(Error == 7, "null-valid errno %d expected 7\n", Error);
    ok(InvalidCount == 0, "null-valid invalid count %u expected 0\n", InvalidCount);

    CheckInvalid("invalid-bit", 0x40u, 0x40u, 1);
    CheckInvalid("invalid-bit-null-output", 0x40u, 0x40u, 0);
    CheckInvalid("invalid-mixed-valid-mask", _RC_UP | 0x40u, _MCW_RC | 0x40u, 1);

    CheckSuccess("round-up", _RC_UP, _MCW_RC, 0x0008021fu);
    CheckSuccess("round-down", _RC_DOWN, _MCW_RC, 0x0008011fu);
    CheckSuccess("round-chop", _RC_CHOP, _MCW_RC, 0x0008031fu);
    CheckSuccess("round-near", _RC_NEAR, _MCW_RC, InitialControl);

    CheckSuccess("precision-24-ignored", _PC_24, _MCW_PC, InitialControl);
    CheckSuccess("precision-53-ignored", _PC_53, _MCW_PC, InitialControl);
    CheckSuccess("infinity-ignored", _IC_AFFINE, _MCW_IC, InitialControl);

    CheckSuccess("clear-zero-divide-mask", 0, _EM_ZERODIVIDE, 0x00080017u);
    CheckSuccess("clear-denormal-mask-ignored", 0, _EM_DENORMAL, InitialControl);

    CheckSuccess("denormal-flush", _DN_FLUSH, _MCW_DN, 0x0108001fu);
    CheckSuccess("denormal-flush-operands", _DN_FLUSH_OPERANDS_SAVE_RESULTS, _MCW_DN, DN_OPERANDS_CONTROL);
    CheckSuccess("denormal-save-operands-flush-results", _DN_SAVE_OPERANDS_FLUSH_RESULTS, _MCW_DN, DN_RESULTS_CONTROL);
    CheckSuccess("denormal-save", _DN_SAVE, _MCW_DN, InitialControl);

    ResetControl();
    Sink = One / Zero;
    (void)Sink;
    Status = p_statusfp();
    ok(Status == _SW_ZERODIVIDE, "status before secure control %x expected %x\n", Status, (unsigned int)_SW_ZERODIVIDE);
    Cur = 0xaaaaaaaa;
    errno = 7;
    Result = p_controlfp_s(&Cur, 0, 0);
    Error = errno;
    After = p_controlfp(0, 0);
    ok(Result == 0, "status-call result %d expected 0\n", Result);
    ok(Cur == InitialControl, "status-call output %x expected %x\n", Cur, InitialControl);
    ok(After == InitialControl, "status-call control %x expected %x\n", After, InitialControl);
    ok(Error == 7, "status-call errno %d expected 7\n", Error);
    ok(p_statusfp() == _SW_ZERODIVIDE, "status after secure control %x expected %x\n", p_statusfp(), (unsigned int)_SW_ZERODIVIDE);

    p_controlfp(InitialControl, 0xffffffffu);
    p_clearfp();
    p_set_iph(InitialHandler);
}
