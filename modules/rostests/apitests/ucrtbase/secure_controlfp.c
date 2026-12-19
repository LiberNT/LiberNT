/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Exercise secure floating-point control validation
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <float.h>

typedef errno_t (__cdecl *ControlSecureFn)(unsigned int *, unsigned int, unsigned int);
typedef unsigned int (__cdecl *ControlFn)(unsigned int, unsigned int);

static ControlSecureFn p_controlfp_s;
static ControlFn p_controlfp;
static unsigned InvalidParameters;

static void __cdecl CountInvalidParameter(const wchar_t *Expression,
                                          const wchar_t *Function,
                                          const wchar_t *File,
                                          unsigned Line,
                                          uintptr_t Reserved)
{
    ++InvalidParameters;
}

static void RunControl(const char *Name, int NullCurrent, unsigned int NewValue,
                       unsigned int Mask, unsigned int Restore,
                       errno_t ExpectedResult, int ExpectedErrno, unsigned ExpectedHandlers,
                       unsigned int ExpectedCurrent, unsigned int ExpectedAfter)
{
    unsigned int Current = 0xaaaaaaaa;
    unsigned int After;
    errno_t Result;
    int Error;

    InvalidParameters = 0;
    errno = 7;
    Result = p_controlfp_s(NullCurrent ? NULL : &Current, NewValue, Mask);
    Error = errno;
    After = p_controlfp(0, 0);
    p_controlfp(Restore, _MCW_EM | _MCW_RC | _MCW_PC | _MCW_IC | _MCW_DN);
    ok(Result == ExpectedResult, "%s result %d expected %d\n", Name, Result, ExpectedResult);
    ok(Error == ExpectedErrno, "%s errno %d expected %d\n", Name, Error, ExpectedErrno);
    ok(InvalidParameters == ExpectedHandlers, "%s handlers %u expected %u\n", Name, InvalidParameters, ExpectedHandlers);
    ok(Current == ExpectedCurrent, "%s current %08x expected %08x\n", Name, Current, ExpectedCurrent);
    ok(After == ExpectedAfter, "%s after %08x expected %08x\n", Name, After, ExpectedAfter);
}

#if defined(_M_IX86)
#define BASE_WORD 0x0009001fu
#define PC24_WORD 0x000a001fu
#define PC64_WORD 0x0008001fu
#define AFFINE_WORD 0x000d001fu
#else
#define BASE_WORD 0x0008001fu
#define PC24_WORD BASE_WORD
#define PC64_WORD BASE_WORD
#define AFFINE_WORD BASE_WORD
#endif

/* ARM has one flush-to-zero control: every denormal setting but _DN_SAVE reads back as _DN_FLUSH */
#if defined(_M_ARM64) || defined(_M_ARM)
#define COMBINED_WORD 0x0108011fu
#else
#define COMBINED_WORD (BASE_WORD | _RC_DOWN | _DN_FLUSH_OPERANDS_SAVE_RESULTS)
#endif

#define PC(name, nullcur, value, mask, restore, result, error, handlers, current, after) \
    RunControl(name, nullcur, value, mask, restore, result, error, handlers, current, after)

START_TEST(secure_controlfp)
{
    HMODULE Ucrt = GetModuleHandleW(L"ucrtbase.dll");
    unsigned int Original;

    p_controlfp_s = (ControlSecureFn)GetProcAddress(Ucrt, "_controlfp_s");
    p_controlfp = (ControlFn)GetProcAddress(Ucrt, "_controlfp");
    ok(p_controlfp_s != NULL, "_controlfp_s export is missing\n");
    ok(p_controlfp != NULL, "_controlfp export is missing\n");
    if (!p_controlfp_s || !p_controlfp)
        return;
    _set_invalid_parameter_handler(CountInvalidParameter);
    Original = p_controlfp(0, 0);
    ok(Original == BASE_WORD, "original control word %08x expected %08x\n", Original, BASE_WORD);

    PC("query", 0, 0, 0, Original, 0, 7, 0, BASE_WORD, BASE_WORD);
    PC("nullcur-query", 1, 0, 0, Original, 0, 7, 0, 0xaaaaaaaau, BASE_WORD);
    PC("rc-chop", 0, _RC_CHOP, _MCW_RC, Original, 0, 7, 0, BASE_WORD | _RC_CHOP, BASE_WORD | _RC_CHOP);
    PC("rc-up", 0, _RC_UP, _MCW_RC, Original, 0, 7, 0, BASE_WORD | _RC_UP, BASE_WORD | _RC_UP);
    PC("pc24", 0, _PC_24, _MCW_PC, Original, 0, 7, 0, PC24_WORD, PC24_WORD);
    PC("pc64", 0, _PC_64, _MCW_PC, Original, 0, 7, 0, PC64_WORD, PC64_WORD);
    PC("unmask-invalid", 0, 0, _EM_INVALID, Original, 0, 7, 0, BASE_WORD & ~_EM_INVALID, BASE_WORD & ~_EM_INVALID);
    PC("mask-all-em", 0, _MCW_EM, _MCW_EM, Original, 0, 7, 0, BASE_WORD, BASE_WORD);
    PC("dn-flush", 0, _DN_FLUSH, _MCW_DN, Original, 0, 7, 0, BASE_WORD | _DN_FLUSH, BASE_WORD | _DN_FLUSH);
    PC("dn-save", 0, _DN_SAVE, _MCW_DN, Original, 0, 7, 0, BASE_WORD, BASE_WORD);
    PC("ic-affine", 0, _IC_AFFINE, _MCW_IC, Original, 0, 7, 0, AFFINE_WORD, AFFINE_WORD);
    PC("ic-projective", 0, _IC_PROJECTIVE, _MCW_IC, Original, 0, 7, 0, BASE_WORD, BASE_WORD);
    PC("invalid-bit", 0, 0x40, 0x40, Original, EINVAL, EINVAL, 1, BASE_WORD, BASE_WORD);
    PC("invalid-nullcur", 1, 0x40, 0x40, Original, EINVAL, EINVAL, 1, 0xaaaaaaaau, BASE_WORD);
    PC("zero-mask-newbits", 0, 0xffffffffu, 0, Original, 0, 7, 0, BASE_WORD, BASE_WORD);
    PC("combined", 0, _RC_DOWN | _DN_FLUSH_OPERANDS_SAVE_RESULTS, _MCW_RC | _MCW_DN, Original, 0, 7, 0, COMBINED_WORD, COMBINED_WORD);
    PC("final-query", 0, 0, 0, Original, 0, 7, 0, BASE_WORD, BASE_WORD);
}
