/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for _set_controlfp
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <float.h>

#if defined(_M_IX86)
#define ALL_SUPPORTED_CONTROL_MASK (_MCW_EM | _MCW_RC | _MCW_PC | _MCW_IC | _MCW_DN)
#else
#define ALL_SUPPORTED_CONTROL_MASK 0xffffffffu
#endif

typedef unsigned int (__cdecl *PFN_CONTROLFP)(unsigned int, unsigned int);
typedef void (__cdecl *PFN_SET_CONTROLFP)(unsigned int, unsigned int);
typedef void (__cdecl *PFN_FPRESET)(void);

static PFN_CONTROLFP p_controlfp;
static PFN_SET_CONTROLFP p_set_controlfp;
static PFN_FPRESET p_fpreset;

static BOOL Init(void)
{
    HMODULE Dll = LoadLibraryA(TEST_DLL_NAME);

    ok(Dll != NULL, "LoadLibraryA(%s) failed\n", TEST_DLL_NAME);
    if (!Dll)
        return FALSE;

    p_controlfp = (PFN_CONTROLFP)GetProcAddress(Dll, "_controlfp");
    p_set_controlfp = (PFN_SET_CONTROLFP)GetProcAddress(Dll, "_set_controlfp");
    p_fpreset = (PFN_FPRESET)GetProcAddress(Dll, "_fpreset");
    ok(p_controlfp != NULL, "_controlfp is not exported\n");
    ok(p_set_controlfp != NULL, "_set_controlfp is not exported\n");
    ok(p_fpreset != NULL, "_fpreset is not exported\n");
    return p_controlfp != NULL && p_set_controlfp != NULL && p_fpreset != NULL;
}

static void CheckCase(unsigned int Value, unsigned int Mask)
{
    unsigned int ControlReturn;
    unsigned int ControlState;
    unsigned int SetState;
    int Error;

    p_fpreset();
    ControlReturn = p_controlfp(Value, Mask);
    ControlState = p_controlfp(0, 0);
    ok(ControlReturn == ControlState,
       "_controlfp(%x,%x) returned %x, state %x\n",
       Value, Mask, ControlReturn, ControlState);

    p_fpreset();
    errno = 12345;
    p_set_controlfp(Value, Mask);
    Error = errno;
    SetState = p_controlfp(0, 0);
    ok(SetState == ControlState,
       "_set_controlfp(%x,%x) produced state %x, expected %x\n",
       Value, Mask, SetState, ControlState);
    ok(Error == 12345,
       "_set_controlfp(%x,%x) changed errno to %d\n",
       Value, Mask, Error);
}

START_TEST(fpcontrol_set)
{
    static const struct
    {
        unsigned int Value;
        unsigned int Mask;
    } Cases[] =
    {
        { 0, 0 },
        { 0, ALL_SUPPORTED_CONTROL_MASK },
        { 0xffffffff, ALL_SUPPORTED_CONTROL_MASK },
        { _RC_CHOP, _MCW_RC },
        { _RC_UP, _MCW_RC },
        { _EM_OVERFLOW | _EM_ZERODIVIDE, _MCW_EM },
        { _DN_FLUSH, _MCW_DN },
    };
    unsigned int Index;

    if (!Init())
    {
        skip("Floating-point control exports are unavailable\n");
        return;
    }

    for (Index = 0; Index < ARRAYSIZE(Cases); Index++)
        CheckCase(Cases[Index].Value, Cases[Index].Mask);

    p_fpreset();
}
