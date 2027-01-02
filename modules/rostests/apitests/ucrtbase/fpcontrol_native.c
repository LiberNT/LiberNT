/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for native control-register effects of floating-point control functions
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <float.h>
#include <xmmintrin.h>

#if defined(_M_IX86) || defined(_M_AMD64)

typedef int (__cdecl *PFN_CONTROL87_2)(unsigned int, unsigned int, unsigned int *, unsigned int *);
typedef void (__cdecl *PFN_STATUSFP2)(unsigned int *, unsigned int *);
typedef unsigned int (__cdecl *PFN_CONTROLFP)(unsigned int, unsigned int);
typedef unsigned int (__cdecl *PFN_CONTROL87)(unsigned int, unsigned int);
typedef void (__cdecl *PFN_FPRESET)(void);

static PFN_CONTROLFP p_controlfp;
static PFN_CONTROL87 p_control87;
static PFN_FPRESET p_fpreset;

static unsigned short ReadX87ControlWord(void)
{
    unsigned short ControlWord = 0;
#if defined(_MSC_VER) && defined(_M_IX86)
    __asm fstcw [ControlWord]
#else
    __asm__ __volatile__("fnstcw %0" : "=m" (ControlWord) :: "memory");
#endif
    return ControlWord;
}

static __ATTRIBUTE_SSE__ unsigned int ReadMxcsr(void)
{
    return _mm_getcsr();
}

static BOOL Init(void)
{
    HMODULE Dll = LoadLibraryA(TEST_DLL_NAME);

    ok(Dll != NULL, "LoadLibraryA(%s) failed\n", TEST_DLL_NAME);
    if (!Dll)
        return FALSE;

    p_controlfp = (PFN_CONTROLFP)GetProcAddress(Dll, "_controlfp");
    p_control87 = (PFN_CONTROL87)GetProcAddress(Dll, "_control87");
    p_fpreset = (PFN_FPRESET)GetProcAddress(Dll, "_fpreset");
    ok(p_controlfp != NULL, "_controlfp is not exported\n");
    ok(p_control87 != NULL, "_control87 is not exported\n");
    ok(p_fpreset != NULL, "_fpreset is not exported\n");
    return p_controlfp != NULL && p_control87 != NULL && p_fpreset != NULL;
}

/* Windows 11 reference values for every traced state row, captured on build
   26200.9974. The control-state rows are identical through ucrtbase.dll and
   msvcrt.dll on both architectures; the rows that depend on optional exports
   only occur where the export resolves. */
typedef struct _FPNAT_EXPECT
{
    const char *Tag;
    unsigned int Ret;
    unsigned int Abs;
    unsigned int X87;
    unsigned int Mxcsr;
} FPNAT_EXPECT;

#if defined(_M_AMD64)
static const FPNAT_EXPECT ExpectedStates[] =
{
    { "initial",                0x0,       0x8001f,   0x27f,  0x1f80 },
    { "controlfp_rc_chop",      0x8031f,   0x8031f,   0x27f,  0x7f80 },
    { "controlfp_rc_near",      0x8001f,   0x8001f,   0x27f,  0x1f80 },
    { "controlfp_pc24",         0x8001f,   0x8001f,   0x27f,  0x1f80 },
    { "controlfp_pc53",         0x8001f,   0x8001f,   0x27f,  0x1f80 },
    { "controlfp_pc64",         0x8001f,   0x8001f,   0x27f,  0x1f80 },
    { "control87_pc24",         0x8001f,   0x8001f,   0x27f,  0x1f80 },
    { "control87_pc64",         0x8001f,   0x8001f,   0x27f,  0x1f80 },
    { "controlfp_ic_projective",0x8001f,   0x8001f,   0x27f,  0x1f80 },
    { "control87_ic_affine",    0x8001f,   0x8001f,   0x27f,  0x1f80 },
    { "controlfp_em_none",      0x80000,   0x80000,   0x27f,  0x100 },
    { "controlfp_em_all",       0x8001f,   0x8001f,   0x27f,  0x1f80 },
    { "controlfp_em_unmasked",  0x80000,   0x80000,   0x27f,  0x100 },
    { "controlfp_em_denormal",  0x80000,   0x80000,   0x27f,  0x100 },
    { "control87_em_unmasked",  0x0,       0x0,       0x27f,  0x0 },
    { "control87_em_denormal",  0x80000,   0x80000,   0x27f,  0x100 },
    { "controlfp_dn_flush",     0x1080000, 0x1080000, 0x27f,  0x8140 },
    { "controlfp_dn_save",      0x80000,   0x80000,   0x27f,  0x100 },
    { "controlfp_dn_flush_ops", 0x2080000, 0x2080000, 0x27f,  0x140 },
    { "dirtied",                0x0,       0x308031f, 0x27f,  0xff80 },
    { "after_fpreset",          0x0,       0x8001f,   0x27f,  0x1f80 },
};
#else
static const FPNAT_EXPECT ExpectedStates[] =
{
    { "initial",                0x0,       0x9001f,   0x27f,  0x1f80 },
    { "controlfp_rc_chop",      0x9031f,   0x9031f,   0xe7f,  0x7f80 },
    { "controlfp_rc_near",      0x9001f,   0x9001f,   0x27f,  0x1f80 },
    { "controlfp_pc24",         0xa001f,   0xa001f,   0x7f,   0x1f80 },
    { "controlfp_pc53",         0x9001f,   0x9001f,   0x27f,  0x1f80 },
    { "controlfp_pc64",         0x8001f,   0x8001f,   0x37f,  0x1f80 },
    { "control87_pc24",         0xa001f,   0xa001f,   0x7f,   0x1f80 },
    { "control87_pc64",         0x8001f,   0x8001f,   0x37f,  0x1f80 },
    { "controlfp_ic_projective",0x8001f,   0x8001f,   0x37f,  0x1f80 },
    { "control87_ic_affine",    0xc001f,   0xc001f,   0x137f, 0x1f80 },
    { "controlfp_em_none",      0xc0000,   0xc0000,   0x1342, 0x100 },
    { "controlfp_em_all",       0xc001f,   0xc001f,   0x137f, 0x1f80 },
    { "controlfp_em_unmasked",  0xc0000,   0xc0000,   0x1342, 0x100 },
    { "controlfp_em_denormal",  0xc0000,   0xc0000,   0x1342, 0x100 },
    { "control87_em_unmasked",  0x40000,   0x40000,   0x1340, 0x0 },
    { "control87_em_denormal",  0xc0000,   0xc0000,   0x1342, 0x100 },
    { "controlfp_dn_flush",     0x10c0000, 0x10c0000, 0x1342, 0x8140 },
    { "controlfp_dn_save",      0xc0000,   0xc0000,   0x1342, 0x100 },
    { "controlfp_dn_flush_ops", 0x20c0000, 0x20c0000, 0x1342, 0x140 },
    { "dirtied",                0x0,       0x30e031f, 0x1c7f, 0xff80 },
    { "after_fpreset",          0x0,       0x9001f,   0x27f,  0x1f80 },
    { "c87two_both_hw",         0x0,       0xa031f,   0xc7f,  0x7f80 },
    { "c87two_x86only_hw",      0x0,       0x8009021f, 0xa7f, 0x1f80 },
    { "c87two_sseonly_hw",      0x0,       0x8009011f, 0x27f, 0x3f80 },
};
#endif

static void ReportState(const char *Tag, unsigned int Returned)
{
    unsigned int Abstract = p_controlfp(0, 0);
    unsigned short X87 = ReadX87ControlWord();
    unsigned int Mxcsr = ReadMxcsr();
    size_t i;

    trace("fpnat:%s:ret=%x:abs=%x:x87=%x:mxcsr=%x;\n", Tag, Returned, Abstract, X87, Mxcsr);

    for (i = 0; i < sizeof(ExpectedStates) / sizeof(ExpectedStates[0]); i++)
    {
        if (strcmp(ExpectedStates[i].Tag, Tag) == 0)
        {
            ok(Returned == ExpectedStates[i].Ret &&
               Abstract == ExpectedStates[i].Abs &&
               X87 == ExpectedStates[i].X87 &&
               Mxcsr == ExpectedStates[i].Mxcsr,
               "fpnat:%s state ret=%x (want %x) abs=%x (want %x) x87=%x (want %x) mxcsr=%x (want %x)\n",
               Tag, Returned, ExpectedStates[i].Ret, Abstract, ExpectedStates[i].Abs,
               X87, ExpectedStates[i].X87, Mxcsr, ExpectedStates[i].Mxcsr);
            return;
        }
    }
    ok(0, "fpnat:%s has no pinned expectation\n", Tag);
}

START_TEST(fpcontrol_native)
{
    unsigned int Returned;

    if (!Init())
    {
        skip("Floating-point control exports are unavailable\n");
        return;
    }

    /* Capture the process initial state before touching anything. */
    ReportState("initial", 0);

    /* Rounding-mode writes through _controlfp. */
    Returned = p_controlfp(_RC_CHOP, _MCW_RC);
    ReportState("controlfp_rc_chop", Returned);
    Returned = p_controlfp(_RC_NEAR, _MCW_RC);
    ReportState("controlfp_rc_near", Returned);

    /* Precision-control writes through both entry points. */
    Returned = p_controlfp(_PC_24, _MCW_PC);
    ReportState("controlfp_pc24", Returned);
    Returned = p_controlfp(_PC_53, _MCW_PC);
    ReportState("controlfp_pc53", Returned);
    Returned = p_controlfp(_PC_64, _MCW_PC);
    ReportState("controlfp_pc64", Returned);
    Returned = p_control87(_PC_24, _MCW_PC);
    ReportState("control87_pc24", Returned);
    Returned = p_control87(_PC_64, _MCW_PC);
    ReportState("control87_pc64", Returned);

    /* Infinity control, a legacy x87-only field. */
    Returned = p_controlfp(_IC_PROJECTIVE, _MCW_IC);
    ReportState("controlfp_ic_projective", Returned);
    Returned = p_control87(_IC_AFFINE, _MCW_IC);
    ReportState("control87_ic_affine", Returned);

    /* Exception-mask writes: all-unmasked, all-masked, denormal through both entry points. */
    Returned = p_controlfp(0, _MCW_EM);
    ReportState("controlfp_em_none", Returned);
    Returned = p_controlfp(_EM_INVALID | _EM_ZERODIVIDE | _EM_OVERFLOW |
                           _EM_UNDERFLOW | _EM_INEXACT | _EM_DENORMAL, _MCW_EM);
    ReportState("controlfp_em_all", Returned);
    Returned = p_controlfp(0, _MCW_EM);
    ReportState("controlfp_em_unmasked", Returned);
    Returned = p_controlfp(_EM_DENORMAL, _MCW_EM);
    ReportState("controlfp_em_denormal", Returned);
    Returned = p_control87(0, _MCW_EM);
    ReportState("control87_em_unmasked", Returned);
    Returned = p_control87(_EM_DENORMAL, _MCW_EM);
    ReportState("control87_em_denormal", Returned);

    /* Denormal-control writes. */
    Returned = p_controlfp(_DN_FLUSH, _MCW_DN);
    ReportState("controlfp_dn_flush", Returned);
    Returned = p_controlfp(_DN_SAVE, _MCW_DN);
    ReportState("controlfp_dn_save", Returned);
    Returned = p_controlfp(_DN_FLUSH_OPERANDS_SAVE_RESULTS, _MCW_DN);
    ReportState("controlfp_dn_flush_ops", Returned);

    /* _fpreset after a fully dirtied state. */
    p_controlfp(0xffffffff, 0xffffffff);
    ReportState("dirtied", 0);
    p_fpreset();
    ReportState("after_fpreset", 0);

    /* __fpe_flt_rounds: the FLT_ROUNDS backing export. Probe the abstract
       rounding-mode mapping after writes through _controlfp, and on dual-unit
       systems which unit the read follows when the units disagree. */
    {
        typedef int (__cdecl *PFN_FLT_ROUNDS)(void);
        HMODULE Dll = LoadLibraryA(TEST_DLL_NAME);
        PFN_FLT_ROUNDS p_rounds = (PFN_FLT_ROUNDS)(PVOID)GetProcAddress(Dll, "__fpe_flt_rounds");
        PFN_CONTROL87_2 p_c87_2r = (PFN_CONTROL87_2)(PVOID)GetProcAddress(Dll, "__control87_2");
        unsigned int X86Cw, SseCw;

        trace("fpnat:rounds_resolve:ret=%x:abs=0:x87=0:mxcsr=0;\n", p_rounds != NULL);
        /* __fpe_flt_rounds is a UCRT-era export: present in ucrtbase.dll on both
           architectures, absent from the legacy msvcrt.dll. */
#if defined(TEST_MSVCRT)
        ok(p_rounds == NULL, "__fpe_flt_rounds should not be exported from msvcrt.dll\n");
#else
        ok(p_rounds != NULL, "__fpe_flt_rounds is not exported\n");
#endif

        if (p_rounds != NULL)
        {
            int Rounds;

            p_controlfp(_RC_NEAR, _MCW_RC);
            Rounds = p_rounds();
            trace("fpnat:rounds_rc_near:ret=%x:abs=0:x87=0:mxcsr=0;\n", Rounds);
            ok(Rounds == 1, "fpnat:rounds_rc_near ret=%x (want 1)\n", Rounds);
            p_controlfp(_RC_CHOP, _MCW_RC);
            Rounds = p_rounds();
            trace("fpnat:rounds_rc_chop:ret=%x:abs=0:x87=0:mxcsr=0;\n", Rounds);
            ok(Rounds == 0, "fpnat:rounds_rc_chop ret=%x (want 0)\n", Rounds);
            p_controlfp(_RC_UP, _MCW_RC);
            Rounds = p_rounds();
            trace("fpnat:rounds_rc_up:ret=%x:abs=0:x87=0:mxcsr=0;\n", Rounds);
            ok(Rounds == 2, "fpnat:rounds_rc_up ret=%x (want 2)\n", Rounds);
            p_controlfp(_RC_DOWN, _MCW_RC);
            Rounds = p_rounds();
            trace("fpnat:rounds_rc_down:ret=%x:abs=0:x87=0:mxcsr=0;\n", Rounds);
            ok(Rounds == 3, "fpnat:rounds_rc_down ret=%x (want 3)\n", Rounds);

            if (p_c87_2r != NULL)
            {
                /* Split the units: x87 chop with SSE near, then the inverse.
                   The rounds value reveals which unit the read follows. */
                p_controlfp(_RC_NEAR, _MCW_RC);
                p_c87_2r(_RC_CHOP, _MCW_RC, &X86Cw, NULL);
                Rounds = p_rounds();
                trace("fpnat:rounds_x87only_chop:ret=%x:abs=0:x87=0:mxcsr=0;\n", Rounds);
                ok(Rounds == -1, "fpnat:rounds_x87only_chop ret=%x (want ffffffff)\n", Rounds);
                p_controlfp(_RC_NEAR, _MCW_RC);
                p_c87_2r(_RC_CHOP, _MCW_RC, NULL, &SseCw);
                Rounds = p_rounds();
                trace("fpnat:rounds_sseonly_chop:ret=%x:abs=0:x87=0:mxcsr=0;\n", Rounds);
                ok(Rounds == -1, "fpnat:rounds_sseonly_chop ret=%x (want ffffffff)\n", Rounds);
                p_controlfp(_RC_NEAR, _MCW_RC);
            }
        }
    }

    /* Dual-unit control and status exports, when present. Each call emits an
       out row with the function outputs in the abs/x87 fields and a hw row with
       the resulting raw machine state in the x87/mxcsr fields. */
    {
        HMODULE Dll = LoadLibraryA(TEST_DLL_NAME);
        PFN_CONTROL87_2 p_c87_2 = (PFN_CONTROL87_2)(PVOID)GetProcAddress(Dll, "__control87_2");
        PFN_STATUSFP2 p_sfp2 = (PFN_STATUSFP2)(PVOID)GetProcAddress(Dll, "_statusfp2");
        unsigned int X86Cw, SseCw;
        int Ok;

        trace("fpnat:c87two_resolve:ret=%x:abs=0:x87=0:mxcsr=0;\n", p_c87_2 != NULL);
        trace("fpnat:statusfp2_resolve:ret=%x:abs=0:x87=0:mxcsr=0;\n", p_sfp2 != NULL);
        /* __control87_2 and _statusfp2 are i386-only ucrtbase.dll exports:
           absent from amd64 ucrtbase.dll and from msvcrt.dll altogether. */
#if defined(TEST_MSVCRT) || defined(_M_AMD64)
        ok(p_c87_2 == NULL, "__control87_2 should not resolve here\n");
        ok(p_sfp2 == NULL, "_statusfp2 should not resolve here\n");
#else
        ok(p_c87_2 != NULL, "__control87_2 is not exported\n");
        ok(p_sfp2 != NULL, "_statusfp2 is not exported\n");
#endif

        if (p_c87_2 != NULL)
        {
            p_fpreset();
            X86Cw = SseCw = 0xdeadbeef;
            Ok = p_c87_2(_RC_CHOP | _PC_24, _MCW_RC | _MCW_PC, &X86Cw, &SseCw);
            trace("fpnat:c87two_both_out:ret=%x:abs=%x:x87=%x:mxcsr=0;\n", Ok, X86Cw, SseCw);
            ok(Ok == 1 && X86Cw == 0xa031f && SseCw == 0x8031f,
               "fpnat:c87two_both_out ret=%x (want 1) x86cw=%x (want a031f) ssecw=%x (want 8031f)\n",
               Ok, X86Cw, SseCw);
            ReportState("c87two_both_hw", 0);

            p_fpreset();
            X86Cw = SseCw = 0xdeadbeef;
            Ok = p_c87_2(_RC_UP, _MCW_RC, &X86Cw, NULL);
            trace("fpnat:c87two_x86only_out:ret=%x:abs=%x:x87=%x:mxcsr=0;\n", Ok, X86Cw, SseCw);
            ok(Ok == 1 && X86Cw == 0x9021f && SseCw == 0xdeadbeef,
               "fpnat:c87two_x86only_out ret=%x (want 1) x86cw=%x (want 9021f) ssecw=%x (want deadbeef)\n",
               Ok, X86Cw, SseCw);
            ReportState("c87two_x86only_hw", 0);

            p_fpreset();
            X86Cw = SseCw = 0xdeadbeef;
            Ok = p_c87_2(_RC_DOWN, _MCW_RC, NULL, &SseCw);
            trace("fpnat:c87two_sseonly_out:ret=%x:abs=%x:x87=%x:mxcsr=0;\n", Ok, X86Cw, SseCw);
            ok(Ok == 1 && X86Cw == 0xdeadbeef && SseCw == 0x8011f,
               "fpnat:c87two_sseonly_out ret=%x (want 1) x86cw=%x (want deadbeef) ssecw=%x (want 8011f)\n",
               Ok, X86Cw, SseCw);
            ReportState("c87two_sseonly_hw", 0);
        }

        if (p_sfp2 != NULL)
        {
            unsigned int X86Sw = 0xdeadbeef, SseSw = 0xdeadbeef;

            p_fpreset();
            p_sfp2(&X86Sw, &SseSw);
            trace("fpnat:statusfp2_reset:ret=%x:abs=%x:x87=%x:mxcsr=0;\n", X86Sw, SseSw, 0);
            ok(X86Sw == 0 && SseSw == 0,
               "fpnat:statusfp2_reset x86sw=%x (want 0) ssesw=%x (want 0)\n", X86Sw, SseSw);
        }
    }

    /* Restore sane state for later tests. */
    p_fpreset();
}
#else
START_TEST(fpcontrol_native)
{
    skip("Native control-register probing is x86/x64-only\n");
}
#endif
