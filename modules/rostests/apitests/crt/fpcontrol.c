/*
 * PROJECT:     ReactOS api tests
 * LICENSE:     MIT (https://spdx.org/licenses/MIT)
 * PURPOSE:     Tests for fp control functions
 * COPYRIGHT:   Copyright 2022 Timo Kreuzer <timo.kreuzer@reactos.org>
 */

#include <ntstatus.h>
#define WIN32_NO_STATUS
#include <windows.h>

#include <apitest.h>
#include <xmmintrin.h>
#include <float.h>
#include <fenv.h>
#include <stdlib.h>
#include <pseh/pseh2.h>

#if defined(_M_IX86) || defined(_M_AMD64)


unsigned int get_native_fpcw(void)
{
#ifdef _M_AMD64
    return _mm_getcsr();
#elif defined (_M_IX86)
    unsigned short fpcw;
#if defined(_MSC_VER)
    __asm fstsw[fpcw];
#else
    __asm__ __volatile__("fstsw %0" : "=m" (fpcw) : );
#endif
    return fpcw;
#else
    #error "Unsupported architecture"
    return 0;
#endif
}

void set_native_fpcw(unsigned int value)
{
#ifdef _M_AMD64
    _mm_setcsr(value);
#elif defined (_M_IX86)
    unsigned short fpcw = (unsigned short)value;
#if defined(_MSC_VER)
    __asm fldcw[fpcw];
#else
    __asm__ __volatile__("fldcw %0" : : "m" (fpcw));
#endif
#else
#error "Unsupported architecture"
#endif
}

/*
    _clear87
    _clearfp
    _controlfp_s
    _set_controlfp
    _statusfp
    __control87_2
*/

#ifdef _M_IX86
#define ON_IX86(x) x
#else
#define ON_IX86(x)
#endif

#ifdef _M_AMD64
#define ON_AMD64(x) x
#else
#define ON_AMD64(x)
#endif

#ifdef _M_ARM
#define ON_ARM(x) x
#else
#define ON_ARM(x)
#endif

struct
{
    unsigned int Value;
    unsigned int Mask;
    unsigned int Result;
    unsigned int Native;
} g_controlfp_Testcases[] =
{
    { 0xffffffff, 0xffffffff, ON_IX86(0x30e031f) ON_AMD64(0x308031f) ON_ARM(0), ON_IX86(0) ON_AMD64(0xff80) ON_ARM(0) },
    { 0, 0xffffffff, 0x80000, ON_IX86(0) ON_AMD64(0x100) ON_ARM(0) },
    { 0xffffffff, 0x14, 0x80014, ON_IX86(0) ON_AMD64(0x580) ON_ARM(0) },
    { _EM_INEXACT, 0xffffffff, _EM_INEXACT | _EM_DENORMAL, ON_IX86(0) ON_AMD64(_MM_MASK_INEXACT | _MM_MASK_DENORM) ON_ARM(0) },
    { _EM_UNDERFLOW, 0xffffffff, _EM_UNDERFLOW | _EM_DENORMAL, ON_IX86(0) ON_AMD64(_MM_MASK_UNDERFLOW | _MM_MASK_DENORM) ON_ARM(0) },
    { _EM_OVERFLOW, 0xffffffff, _EM_OVERFLOW | _EM_DENORMAL, ON_IX86(0) ON_AMD64(_MM_MASK_OVERFLOW | _MM_MASK_DENORM) ON_ARM(0) },
    { _EM_ZERODIVIDE, 0xffffffff, _EM_ZERODIVIDE | _EM_DENORMAL, ON_IX86(0) ON_AMD64(_MM_MASK_DIV_ZERO | _MM_MASK_DENORM) ON_ARM(0) },
    { _EM_INVALID, 0xffffffff, _EM_INVALID | _EM_DENORMAL, ON_IX86(0) ON_AMD64(_MM_MASK_INVALID | _MM_MASK_DENORM) ON_ARM(0) },
    { _RC_NEAR, 0xffffffff, _RC_NEAR | _EM_DENORMAL, ON_IX86(0) ON_AMD64(_MM_ROUND_NEAREST | _MM_MASK_DENORM) ON_ARM(0) },
    { _RC_DOWN, 0xffffffff, _RC_DOWN | _EM_DENORMAL, ON_IX86(0) ON_AMD64(_MM_ROUND_DOWN | _MM_MASK_DENORM) ON_ARM(0) },
    { _RC_UP, 0xffffffff, _RC_UP | _EM_DENORMAL, ON_IX86(0) ON_AMD64(_MM_ROUND_UP | _MM_MASK_DENORM) ON_ARM(0) },
    { _RC_CHOP, 0xffffffff, _RC_CHOP | _EM_DENORMAL, ON_IX86(0) ON_AMD64(_MM_ROUND_TOWARD_ZERO | _MM_MASK_DENORM) ON_ARM(0) },
    { _IC_AFFINE, 0xffffffff, _EM_DENORMAL ON_IX86(| _IC_AFFINE), ON_IX86(0) ON_AMD64(_MM_MASK_DENORM) ON_ARM(0)},
    { _IC_PROJECTIVE, 0xffffffff, _IC_PROJECTIVE | _EM_DENORMAL, ON_IX86(0) ON_AMD64(_MM_MASK_DENORM) ON_ARM(0) },
    { _DN_SAVE, 0xffffffff, _DN_SAVE | _EM_DENORMAL, ON_IX86(0) ON_AMD64(_MM_MASK_DENORM) ON_ARM(0) },
    { _DN_FLUSH, 0xffffffff, _DN_FLUSH | _EM_DENORMAL, ON_IX86(0) ON_AMD64(_MM_FLUSH_ZERO_ON | 0x40 | _MM_MASK_DENORM) ON_ARM(0) },
    { _DN_FLUSH_OPERANDS_SAVE_RESULTS, 0xffffffff, _DN_FLUSH_OPERANDS_SAVE_RESULTS | _EM_DENORMAL, ON_IX86(0) ON_AMD64(0x40 | _MM_MASK_DENORM) ON_ARM(0) },
    { _DN_SAVE_OPERANDS_FLUSH_RESULTS, 0xffffffff, _DN_SAVE_OPERANDS_FLUSH_RESULTS | _EM_DENORMAL, ON_IX86(0) ON_AMD64(_MM_FLUSH_ZERO_ON | _MM_MASK_DENORM) ON_ARM(0) },
};

void Test_controlfp(void)
{
    unsigned int i, native_fpcw, fpcw;

    for (i = 0; i < _countof(g_controlfp_Testcases); i++)
    {
        fpcw = _controlfp(g_controlfp_Testcases[i].Value, g_controlfp_Testcases[i].Mask);
        ok(fpcw == g_controlfp_Testcases[i].Result, "[%u] _controlfp failed: expected 0x%x, got 0x%x\n", i, g_controlfp_Testcases[i].Result, fpcw);
        native_fpcw = get_native_fpcw();
        ok(native_fpcw == g_controlfp_Testcases[i].Native, "[%u] wrong native_fpcw: expected 0x%x, got 0x%x\n", i, g_controlfp_Testcases[i].Native, native_fpcw);
    }

    /* Restore sane state */
    _fpreset();
}

#if defined(_M_IX86) || defined(_M_AMD64)
void Test_control87(void)
{
    unsigned int native_fpcw, fpcw;

    fpcw = _control87(0, 0xffffffff);
    ok(fpcw == 0, "_control87 failed: expected 0x%x, got 0x%x\n", 0, fpcw);
    native_fpcw = get_native_fpcw();
    ok_hex(native_fpcw, ON_IX86(0) ON_AMD64(0));

    /* Restore sane state */
    _fpreset();
}
#endif

typedef enum _FP_OP
{
    OP_Inexact,
    OP_Underflow,
    OP_Overflow,
    OP_ZeroDivide,
    OP_Invalid,
    OP_Denormal
} FP_OP;

struct
{
    FP_OP Operation;
    unsigned int Fpcw;
    unsigned int FpStatus;
    unsigned int ExceptionCode;
    unsigned int Native;
} g_exception_Testcases[] =
{
    { OP_Inexact, 0xffffffff, _SW_UNDERFLOW | _SW_INEXACT ON_IX86(| _SW_DENORMAL), 0, ON_IX86(0x32) ON_AMD64(0xffb0) ON_ARM(0)},
    { OP_Inexact, ~_EM_INEXACT, _SW_INEXACT ON_AMD64(| _SW_UNDERFLOW), STATUS_FLOAT_INEXACT_RESULT, ON_IX86(0x3800) ON_AMD64(0xefb0) ON_ARM(0)},
    { OP_Inexact, ~_MCW_EM, _SW_INEXACT ON_AMD64(| _SW_UNDERFLOW), ON_IX86(STATUS_FLOAT_INEXACT_RESULT) ON_AMD64(STATUS_FLOAT_UNDERFLOW) ON_ARM(STATUS_FLOAT_UNDERFLOW), ON_IX86(0x3800) ON_AMD64(0xe130) ON_ARM(0) },
    { OP_Underflow, 0xffffffff, _SW_UNDERFLOW | _SW_INEXACT, 0, ON_IX86(0x30) ON_AMD64(0xffb0) ON_ARM(0)},
    { OP_Underflow, ~_EM_UNDERFLOW, _SW_UNDERFLOW | _SW_INEXACT, STATUS_FLOAT_UNDERFLOW, ON_IX86(0x3800) ON_AMD64(0xf7b0) ON_ARM(0) },
    { OP_Underflow, ~_MCW_EM,  _SW_INEXACT ON_AMD64(| _SW_UNDERFLOW), ON_IX86(STATUS_FLOAT_INEXACT_RESULT) ON_AMD64(STATUS_FLOAT_UNDERFLOW) ON_ARM(STATUS_FLOAT_UNDERFLOW), ON_IX86(0x3800) ON_AMD64(0xe130) ON_ARM(0) },
    { OP_Overflow, 0xffffffff, _SW_OVERFLOW | _SW_INEXACT, 0, ON_IX86(0x28) ON_AMD64(0xffa8) ON_ARM(0) },
    { OP_Overflow, ~_EM_OVERFLOW, _SW_OVERFLOW | _SW_INEXACT, STATUS_FLOAT_OVERFLOW, ON_IX86(0x3800) ON_AMD64(0xfba8) ON_ARM(0) },
    { OP_Overflow, ~_MCW_EM, _SW_INEXACT ON_AMD64(| _SW_OVERFLOW), ON_IX86(STATUS_FLOAT_INEXACT_RESULT) ON_AMD64(STATUS_FLOAT_OVERFLOW) ON_ARM(STATUS_FLOAT_OVERFLOW), ON_IX86(0x3800) ON_AMD64(0xe128) ON_ARM(0)},
    { OP_ZeroDivide, 0xffffffff, _SW_ZERODIVIDE, 0, ON_IX86(0x4) ON_AMD64(0xff84) ON_ARM(0) },
    { OP_ZeroDivide, ~_EM_ZERODIVIDE, _SW_ZERODIVIDE, STATUS_FLOAT_DIVIDE_BY_ZERO, ON_IX86(0x3000) ON_AMD64(0xfd84) ON_ARM(0) },
    { OP_ZeroDivide, ~_MCW_EM, _SW_ZERODIVIDE, STATUS_FLOAT_DIVIDE_BY_ZERO, ON_IX86(0x3000) ON_AMD64(0xe104) ON_ARM(0) },
    { OP_Invalid, 0xffffffff, _SW_INVALID, 0, ON_IX86(0x1) ON_AMD64(0xff81) ON_ARM(0) },
    { OP_Invalid, ~_EM_INVALID, _SW_INVALID, STATUS_FLOAT_INVALID_OPERATION, ON_IX86(0) ON_AMD64(0xff01) ON_ARM(0) },
    { OP_Invalid, ~_MCW_EM, _SW_INVALID, STATUS_FLOAT_INVALID_OPERATION, ON_IX86(0) ON_AMD64(0xe101) ON_ARM(0) },
#if defined(_M_IX86) || defined(_M_AMD64) // || defined(_M_ARM64) ?
    { OP_Denormal, 0xffffffff, _SW_DENORMAL | _SW_INEXACT ON_AMD64(| _SW_UNDERFLOW), 0, ON_IX86(0x22) ON_AMD64(0xffb2) ON_ARM(0)},
    { OP_Denormal, ~_EM_DENORMAL, _SW_DENORMAL, STATUS_FLOAT_INVALID_OPERATION, ON_IX86(0x3000) ON_AMD64(0xfe82) ON_ARM(0) },
    { OP_Denormal, ~_MCW_EM, _SW_DENORMAL, STATUS_FLOAT_INVALID_OPERATION, ON_IX86(0x3000) ON_AMD64(0xe002) ON_ARM(0) },
#endif
};

static BOOL FpExceptionsAreDelivered(void)
{
    volatile double a, b;
    volatile BOOL Delivered = FALSE;

    _fpreset();
    _clearfp();
    _controlfp(~_EM_ZERODIVIDE, 0xffffffff);
    _SEH2_TRY
    {
        a = 0.0;
        b = 1.0 / a;
        (void)b;
        _clearfp();
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        _clearfp();
        Delivered = TRUE;
    }
    _SEH2_END;
    _fpreset();
    _clearfp();

    return Delivered;
}

static BOOL DenormalOperandIsReported(void)
{
    volatile double a, b;
    unsigned int statusfp;

    _fpreset();
    _clearfp();
    a = DBL_MIN;
    b = a - 4.9406564584124654e-324;
    (void)b;
    statusfp = _clearfp();
    _fpreset();

    return (statusfp & _SW_DENORMAL) != 0;
}

static void RunExceptionCase(unsigned int i)
{
    volatile double a, b;
    unsigned long long ull;
    volatile long status = 0;
    unsigned int exp_fpstatus, native_fpcw, statusfp;

    /* Start clean */
    status = 0;
    _fpreset();
    _clearfp();
    ok_hex(_statusfp(), 0);

    _controlfp(g_exception_Testcases[i].Fpcw, 0xffffffff);
#if defined(_M_IX86) || defined(_M_AMD64) // || defined(_M_ARM64) ?
    if (g_exception_Testcases[i].Operation == OP_Denormal)
        _control87(g_exception_Testcases[i].Fpcw, 0xffffffff);
#endif

    _SEH2_TRY
    {
        switch (g_exception_Testcases[i].Operation)
        {
            case OP_Inexact:
                a = 1e-40;
                b = (float)(a + 1e-40);
                break;
            case OP_Underflow:
                a = DBL_MIN;
                b = a / 3.0e16;
                break;
            case OP_Overflow:
                a = DBL_MAX;
                b = a * 3.0;
                break;
            case OP_ZeroDivide:
                a = 0.0;
                b = 1.0 / a;
                break;
            case OP_Invalid:
                ull = 0x7FF0000000000001ull;
                a = *(double*)&ull;
                b = a * 2;
                break;
            case OP_Denormal:
                a = DBL_MIN;
                b = a - 4.9406564584124654e-324;
                break;
            default:
                (void)b;
        }
        native_fpcw = get_native_fpcw();
        statusfp = _clearfp();
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
#ifdef _M_IX86
        /* On x86 we need to clear before doing any other fp operations, otherwise it will throw again */
        statusfp = _clearfp();
        native_fpcw = get_native_fpcw();
#else
        native_fpcw = get_native_fpcw();
        statusfp = _clearfp();
#endif
        status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;

    exp_fpstatus = g_exception_Testcases[i].FpStatus;
    ok(statusfp == exp_fpstatus, "[%u] Wrong value for _statusfp(). Expected 0x%x, got 0x%x\n", i, exp_fpstatus, statusfp);
    ok(status == g_exception_Testcases[i].ExceptionCode, "[%u] Wrong value for status. Expected 0x%x, got 0x%lx\n", i, g_exception_Testcases[i].ExceptionCode, status);
    ok(native_fpcw == g_exception_Testcases[i].Native, "[%u] wrong native_fpcw: expected 0x%x, got 0x%x\n", i, g_exception_Testcases[i].Native, native_fpcw);
}

#if defined(_M_IX86) || defined(_M_AMD64)
static BOOL RunFpControlChild(const char *Mode, unsigned int Case, DWORD *ExitCode)
{
    char ModulePath[MAX_PATH];
    char CommandLine[MAX_PATH + 64];
    STARTUPINFOA StartupInfo;
    PROCESS_INFORMATION ProcessInfo;
    DWORD Length, WaitResult;
    int Written;
    BOOL Success = FALSE;

    Length = GetModuleFileNameA(NULL, ModulePath, _countof(ModulePath));
    ok(Length != 0 && Length < _countof(ModulePath), "GetModuleFileNameA returned %lu, error %lu\n", Length, GetLastError());
    if (Length == 0 || Length >= _countof(ModulePath))
        return FALSE;

    Written = _snprintf(CommandLine, sizeof(CommandLine), "\"%s\" fpcontrol %s %u", ModulePath, Mode, Case);
    ok(Written > 0 && Written < (int)sizeof(CommandLine), "child command line length %d\n", Written);
    if (Written <= 0 || Written >= (int)sizeof(CommandLine))
        return FALSE;
    CommandLine[sizeof(CommandLine) - 1] = '\0';

    ZeroMemory(&StartupInfo, sizeof(StartupInfo));
    StartupInfo.cb = sizeof(StartupInfo);
    ZeroMemory(&ProcessInfo, sizeof(ProcessInfo));
    if (!CreateProcessA(ModulePath, CommandLine, NULL, NULL, TRUE, 0, NULL, NULL, &StartupInfo, &ProcessInfo))
    {
        ok(0, "CreateProcessA failed for %s, error %lu\n", Mode, GetLastError());
        return FALSE;
    }

    WaitResult = WaitForSingleObject(ProcessInfo.hProcess, 30000);
    if (WaitResult != WAIT_OBJECT_0)
    {
        ok(0, "child %s wait returned %lu, error %lu\n", Mode, WaitResult, GetLastError());
        TerminateProcess(ProcessInfo.hProcess, 1);
        WaitForSingleObject(ProcessInfo.hProcess, 5000);
    }
    else if (GetExitCodeProcess(ProcessInfo.hProcess, ExitCode))
    {
        Success = TRUE;
    }
    else
    {
        ok(0, "GetExitCodeProcess failed for %s, error %lu\n", Mode, GetLastError());
    }

    CloseHandle(ProcessInfo.hThread);
    CloseHandle(ProcessInfo.hProcess);
    return Success;
}

static int FpControlChildCase(void)
{
    char **argv;
    int argc = winetest_get_mainargs(&argv);

    if (argc >= 3 && !strcmp(argv[2], "fpcontrol-probe"))
        return -1;
    if (argc >= 4 && !strcmp(argv[2], "fpcontrol-case"))
        return atoi(argv[3]);
    if (argc >= 4 && !strcmp(argv[2], "fpcontrol-unit"))
        return 1000 + atoi(argv[3]);
    return -2;
}
#endif

#if defined(_M_IX86) || defined(_M_AMD64)
/* Raw-hardware exception-delivery probes: the child unmasks through asm/intrinsics
   and faults inside a SEH frame. Exit 0 means caught with the expected code,
   exit 3 means caught with an unexpected code, otherwise the process dies with
   the fatal exception code and the parent records that. */
static void X87WriteCw(unsigned short ControlWord)
{
#if defined(_MSC_VER) && defined(_M_IX86)
    __asm fldcw [ControlWord]
#else
    __asm__ __volatile__("fldcw %0" :: "m" (ControlWord) : "memory");
#endif
}

static unsigned short X87ReadCw(void)
{
    unsigned short ControlWord = 0;
#if defined(_MSC_VER) && defined(_M_IX86)
    __asm fstcw [ControlWord]
#else
    __asm__ __volatile__("fnstcw %0" : "=m" (ControlWord) :: "memory");
#endif
    return ControlWord;
}

#ifdef TEST_UCRTBASE
static unsigned short X87ReadSw(void)
{
    unsigned short StatusWord = 0;
#if defined(_MSC_VER) && defined(_M_IX86)
    __asm fnstsw [StatusWord]
#else
    __asm__ __volatile__("fnstsw %0" : "=m" (StatusWord) :: "memory");
#endif
    return StatusWord;
}

static void X87Divide(double Numerator, double Denominator)
{
    /* Raw asm x87 scalar division: faults or flags in the x87 unit only. */
#if defined(_MSC_VER) && defined(_M_IX86)
    __asm {
        fld qword ptr [Numerator]
        fdiv qword ptr [Denominator]
        fstp st(0)
    }
#else
    __asm__ __volatile__(
        "fldl %0\n\t"
        "fdivl %1\n\t"
        "fstp %%st(0)"
        :: "m" (Numerator), "m" (Denominator) : "memory");
#endif
}
#endif /* TEST_UCRTBASE */

static unsigned int ReadMxcsrRaw(void)
{
    unsigned int Csr = 0;
#if defined(_MSC_VER) && defined(_M_IX86)
    __asm stmxcsr [Csr]
#else
    __asm__ __volatile__("stmxcsr %0" : "=m" (Csr) :: "memory");
#endif
    return Csr;
}

static void WriteMxcsrRaw(unsigned int Csr)
{
#if defined(_MSC_VER) && defined(_M_IX86)
    __asm ldmxcsr [Csr]
#else
    __asm__ __volatile__("ldmxcsr %0" :: "m" (Csr) : "memory");
#endif
}

static __ATTRIBUTE_SSE__ void SseDivide(float Numerator, float Denominator)
{
    /* Raw asm so the probe works when the target codegen lacks the SSE feature
       flag: load both operands into xmm registers and divide packed. */
    float In1[4] = { Numerator, Numerator, Numerator, Numerator };
    float In2[4] = { Denominator, Denominator, Denominator, Denominator };
#if defined(_MSC_VER) && defined(_M_IX86)
    __asm {
        movups xmm0, [In1]
        movups xmm1, [In2]
        divps xmm0, xmm1
    }
#else
    __asm__ __volatile__(
        "movups %0, %%xmm0\n\t"
        "movups %1, %%xmm1\n\t"
        "divps %%xmm1, %%xmm0"
        :: "m" (In1[0]), "m" (In2[0]) : "memory", "xmm0", "xmm1");
#endif
}

static __ATTRIBUTE_SSE__ void SseDivideScalar(float Numerator, float Denominator)
{
    float In1[4] = { Numerator, Numerator, Numerator, Numerator };
    float In2[4] = { Denominator, Denominator, Denominator, Denominator };
#if defined(_MSC_VER) && defined(_M_IX86)
    __asm {
        movups xmm0, [In1]
        movups xmm1, [In2]
        divss xmm0, xmm1
    }
#else
    __asm__ __volatile__(
        "movups %0, %%xmm0\n\t"
        "movups %1, %%xmm1\n\t"
        "divss %%xmm1, %%xmm0"
        :: "m" (In1[0]), "m" (In2[0]) : "memory", "xmm0", "xmm1");
#endif
}

static int RunUnitCase(unsigned int Case)
{
    volatile double zero = 0.0;
    volatile double three = 3.0;
    volatile float fzero = 0.0f, fone = 1.0f;
    DWORD Expected = 0;
    DWORD Code = 0;
    int Executed = 0;

    switch (Case)
    {
        case 1: Expected = STATUS_BREAKPOINT; break;
        case 2: case 3: Expected = STATUS_FLOAT_DIVIDE_BY_ZERO; break;
        case 4: case 5: Expected = STATUS_FLOAT_INEXACT_RESULT; break;
        case 6: case 7: case 8: case 9: break;
        case 10: Expected = STATUS_FLOAT_DIVIDE_BY_ZERO; break;
        case 11: Expected = STATUS_FLOAT_INEXACT_RESULT; break;
        case 12: case 13: case 14: Expected = STATUS_FLOAT_DIVIDE_BY_ZERO; break;
        case 15: case 16: case 17: break;
        case 18: case 19: break;
        case 20: case 21: case 22: case 23: break;
        case 24: case 25: case 26: break;
        default: return 42;
    }

    if (Case >= 6)
    {
        /* CRT-level unmasking exactly as the fpcontrol exception cases do it */
        switch (Case)
        {
            case 6: _controlfp(~_EM_ZERODIVIDE, 0xffffffff); Expected = STATUS_FLOAT_DIVIDE_BY_ZERO; break;
            case 7: _controlfp(~_EM_ZERODIVIDE & 0xfffff, _MCW_EM); Expected = STATUS_FLOAT_DIVIDE_BY_ZERO; break;
            case 8: _controlfp(~_EM_ZERODIVIDE, 0xffffffff); Expected = STATUS_FLOAT_DIVIDE_BY_ZERO; break;
            case 9: Expected = STATUS_FLOAT_DIVIDE_BY_ZERO; break;
        }
    }
    if (Case >= 12)
    {
        if (Case != 14)
            _fpreset();
        _controlfp(~_EM_ZERODIVIDE, 0xffffffff);
    }
    if (Case == 9)
    {
        unsigned short Cw9 = X87ReadCw();
        Cw9 |= 0x3f;
        Cw9 &= ~(unsigned short)0x04;
        X87WriteCw(Cw9);
    }
    if (Case == 2 || Case == 4)
    {
        /* Unmask in the x87 control word only */
        unsigned short Cw = X87ReadCw();
        Cw |= 0x3f;
        Cw &= (Case == 2) ? ~(unsigned short)0x04 : ~(unsigned short)0x20;
        X87WriteCw(Cw);
    }
    else if (Case == 3 || Case == 5 || Case == 10 || Case == 11)
    {
        unsigned int Mxcsr = ReadMxcsrRaw();
        Mxcsr |= 0x1f80;
        Mxcsr &= (Case == 3 || Case == 10) ? ~0x0200u : ~0x1000u;
        WriteMxcsrRaw(Mxcsr);
    }

#ifdef TEST_UCRTBASE
    if (Case >= 24 && Case <= 26)
    {
        /* feclearexcept/feholdexcept after a caught fault: does the call itself
           survive, and does it suppress redelivery */
        volatile double az4 = 0.0;
        unsigned short Cwz4 = X87ReadCw();
        DWORD zcode4 = 0;
        fenv_t held;

        Cwz4 |= 0x3f;
        Cwz4 &= ~(unsigned short)0x04;
        X87WriteCw(Cwz4);
        _SEH2_TRY
        {
#if defined(_MSC_VER) && defined(_M_IX86)
            __asm {
                fnclex
                fld1
                fdiv qword ptr [az4]
                fnop
            }
#else
            __asm__ __volatile__(
                "fnclex\n\t"
                "fld1\n\t"
                "fdivl %0\n\t"
                "fnop"
                :: "m" (az4) : "memory");
#endif
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            zcode4 = _SEH2_GetExceptionCode();
            if (Case == 24)
                feclearexcept(FE_ALL_EXCEPT);
            else if (Case == 25)
                feholdexcept(&held);
            else
            {
                feclearexcept(FE_ALL_EXCEPT);
                volatile double q26 = az4 + 1.0;
                (void)q26;
            }
        }
        _SEH2_END;

        if (zcode4 != STATUS_FLOAT_DIVIDE_BY_ZERO)
            return (int)(0x80 | (zcode4 & 0x7f));
        return 10;
    }
#endif /* TEST_UCRTBASE */

    if (Case >= 20 && Case <= 23)
    {
        /* surgical bisect of the exact _clearfp internals after a caught fault */
        volatile double az3 = 0.0;
        unsigned short Cwz3 = X87ReadCw();
        DWORD zcode3 = 0;
        unsigned int x87env3[7];

        Cwz3 |= 0x3f;
        Cwz3 &= ~(unsigned short)0x04;
        X87WriteCw(Cwz3);
        _SEH2_TRY
        {
#if defined(_MSC_VER) && defined(_M_IX86)
            __asm {
                fnclex
                fld1
                fdiv qword ptr [az3]
                fnop
            }
#else
            __asm__ __volatile__(
                "fnclex\n\t"
                "fld1\n\t"
                "fdivl %0\n\t"
                "fnop"
                :: "m" (az3) : "memory");
#endif
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            zcode3 = _SEH2_GetExceptionCode();
            switch (Case)
            {
                case 20:
                    /* only restore the unmasked control word, nothing else */
                    X87WriteCw(Cwz3);
                    break;
                case 21:
                    /* setcw then the exact fnstenv/fldenv roundtrip with bit edit */
                    X87WriteCw(Cwz3);
#if defined(_MSC_VER) && defined(_M_IX86)
                    __asm { fnstenv x87env3 }
#else
                    __asm__ __volatile__("fnstenv %0" : "=m"(x87env3));
#endif
                    x87env3[1] &= ~(unsigned int)0x3f;
#if defined(_MSC_VER) && defined(_M_IX86)
                    __asm { fldenv x87env3 }
#else
                    __asm__ __volatile__("fldenv %0" :: "m"(x87env3));
#endif
                    break;
                case 22:
                    /* the bit-edited roundtrip WITHOUT the preceding setcw */
#if defined(_MSC_VER) && defined(_M_IX86)
                    __asm { fnstenv x87env3 }
#else
                    __asm__ __volatile__("fnstenv %0" : "=m"(x87env3));
#endif
                    x87env3[1] &= ~(unsigned int)0x3f;
#if defined(_MSC_VER) && defined(_M_IX86)
                    __asm { fldenv x87env3 }
#else
                    __asm__ __volatile__("fldenv %0" :: "m"(x87env3));
#endif
                    break;
                case 23:
                    /* full _clearfp() itself for direct comparison */
                    (void)_clearfp();
                    break;
            }
        }
        _SEH2_END;

        if (zcode3 != STATUS_FLOAT_DIVIDE_BY_ZERO)
            return (int)(0x80 | (zcode3 & 0x7f));
        return 9;
    }

    if (Case == 18 || Case == 19)
    {
        volatile double az2 = 0.0;
        unsigned short Cwz2 = X87ReadCw();
        DWORD zcode2 = 0;
        unsigned int x87env2[7];

        Cwz2 |= 0x3f;
        Cwz2 &= ~(unsigned short)0x04;
        X87WriteCw(Cwz2);
        _SEH2_TRY
        {
#if defined(_MSC_VER) && defined(_M_IX86)
            __asm {
                fnclex
                fld1
                fdiv qword ptr [az2]
                fnop
            }
#else
            __asm__ __volatile__(
                "fnclex\n\t"
                "fld1\n\t"
                "fdivl %0\n\t"
                "fnop"
                :: "m" (az2) : "memory");
#endif
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            zcode2 = _SEH2_GetExceptionCode();
            if (Case == 18)
            {
#if defined(_MSC_VER) && defined(_M_IX86)
                __asm fnclex
#else
                __asm__ __volatile__("fnclex");
#endif
            }
            else
            {
                /* the exact fnstenv/fldenv roundtrip _clearfp uses */
#if defined(_MSC_VER) && defined(_M_IX86)
                __asm {
                    fnstenv x87env2
                    fldenv x87env2
                }
#else
                __asm__ __volatile__("fnstenv %0" : "=m"(x87env2));
                __asm__ __volatile__("fldenv %0" :: "m"(x87env2));
#endif
            }
        }
        _SEH2_END;

        if (zcode2 != STATUS_FLOAT_DIVIDE_BY_ZERO)
            return (int)(0x80 | (zcode2 & 0x7f));
        if (Case == 18)
        {
            volatile double q18 = az2 + 1.0;
            (void)q18;
        }
        return 8;
    }

    if (Case >= 15 && Case <= 17)
    {
        volatile double az = 0.0, bz;
        unsigned short Cwz = X87ReadCw();
        DWORD zcode = 0;

        Cwz |= 0x3f;
        Cwz &= ~(unsigned short)0x04;
        X87WriteCw(Cwz);
        _SEH2_TRY
        {
#if defined(_MSC_VER) && defined(_M_IX86)
            __asm {
                fnclex
                fld1
                fdiv qword ptr [az]
                fnop
            }
#else
            __asm__ __volatile__(
                "fnclex\n\t"
                "fld1\n\t"
                "fdivl %0\n\t"
                "fnop"
                :: "m" (az) : "memory");
#endif
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            zcode = _SEH2_GetExceptionCode();
            if (Case == 15 || Case == 17)
                (void)_clearfp();
        }
        _SEH2_END;

        if (zcode != STATUS_FLOAT_DIVIDE_BY_ZERO)
            return (int)(0x80 | (zcode & 0x7f));
        if (Case == 15)
            return 0;
        /* cases 16/17: execute a NON-FAULTING x87 operation after the frame.
           Redelivery of the first fault can only come from sticky state. */
        bz = az + 1.0;
        (void)bz;
        return 7;
    }

    _SEH2_TRY
    {
        switch (Case)
        {
            case 1:
#if defined(_MSC_VER)
                __int3;
#else
                __asm__ __volatile__("int3");
#endif
                break;
            case 2:
                /* 1.0 / 0.0 through the x87 unit; the next x87 instruction
                   triggers the deferred fault delivery */
#if defined(_MSC_VER) && defined(_M_IX86)
                __asm {
                    fnclex
                    fld1
                    fdiv qword ptr [zero]
                    fnop
                }
#else
                __asm__ __volatile__(
                    "fnclex\n\t"
                    "fld1\n\t"
                    "fdivl %0\n\t"
                    "fnop"
                    :: "m" (zero) : "memory");
#endif
                Executed = 1;
                break;
            case 4:
#if defined(_MSC_VER) && defined(_M_IX86)
                __asm {
                    fnclex
                    fld1
                    fdiv qword ptr [three]
                    fnop
                }
#else
                __asm__ __volatile__(
                    "fnclex\n\t"
                    "fld1\n\t"
                    "fdivl %0\n\t"
                    "fnop"
                    :: "m" (three) : "memory");
#endif
                Executed = 1;
                break;
            case 12:
            case 13:
            {
                volatile double a12 = 0.0, b12;
                unsigned int nfp12;
                unsigned int st12;
                b12 = 1.0 / a12;
                (void)b12;
                if (Case == 12)
                {
                    nfp12 = get_native_fpcw();
                    st12 = _clearfp();
                    (void)nfp12;
                    (void)st12;
                }
                Executed = 1;
                break;
            }
            case 14:
            {
                volatile double a14 = 0.0, b14;
                unsigned int nfp14;
                unsigned int st14;
                b14 = 1.0 / a14;
                (void)b14;
                nfp14 = get_native_fpcw();
                st14 = _clearfp();
                (void)nfp14;
                (void)st14;
                Executed = 1;
                break;
            }
            case 6:
            case 7:
            case 9:
            {
                /* compiler-codegen division, the fpcontrol case shape */
                volatile double a6 = 0.0, b6;
                b6 = 1.0 / a6;
                (void)b6;
                Executed = 1;
                break;
            }
            case 8:
#if defined(_MSC_VER) && defined(_M_IX86)
                __asm {
                    fnclex
                    fld1
                    fdiv qword ptr [zero]
                    fnop
                }
#else
                __asm__ __volatile__(
                    "fnclex\n\t"
                    "fld1\n\t"
                    "fdivl %0\n\t"
                    "fnop"
                    :: "m" (zero) : "memory");
#endif
                Executed = 1;
                break;
            case 10:
                SseDivideScalar(fone, fzero);
                Executed = 1;
                break;
            case 11:
            {
                volatile float fthree11 = 3.0f;
                SseDivideScalar(fone, fthree11);
                Executed = 1;
                break;
            }
            case 3:
                SseDivide(fone, fzero);
                Executed = 1;
                break;
            case 5:
            {
                volatile float fthree = 3.0f;
                SseDivide(fone, fthree);
                Executed = 1;
                break;
            }
        }
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Code = _SEH2_GetExceptionCode();
    }
    _SEH2_END;

    if (Code == Expected)
        return 0;
    if (Code != 0)
        return (int)(0x80 | (Code & 0x7f));
    /* No exception delivered at all: report whether the operation even ran */
    return Executed ? 5 : 6;
}
#endif


void Test_exceptions(void)
{
    unsigned int i;
    BOOL Denormal = DenormalOperandIsReported();

#if defined(_M_IX86)
    DWORD ProbeExit = 0;
    BOOL ProbeCompleted = RunFpControlChild("fpcontrol-probe", 0, &ProbeExit);
    BOOL Delivered = FALSE;
    BOOL ProbeCrashed = FALSE;

    if (ProbeCompleted)
    {
        Delivered = ProbeExit == 0;
        ProbeCrashed = ProbeExit != 0 && ProbeExit != 2;
        ok(ProbeExit == 0 || ProbeExit == 2, "exception probe child exit 0x%lx\n", ProbeExit);
    }

    if (!Delivered && !ProbeCrashed)
        skip("The processor does not deliver unmasked floating-point exceptions\n");
    if (!Denormal)
        skip("The processor does not report denormal operands\n");

    for (i = 0; i < _countof(g_exception_Testcases); i++)
    {
        DWORD ChildExit = 0;

        if (!Delivered && !ProbeCrashed && g_exception_Testcases[i].ExceptionCode != 0)
            continue;
        if (!Denormal && (g_exception_Testcases[i].FpStatus & _SW_DENORMAL))
            continue;

        if (RunFpControlChild("fpcontrol-case", i, &ChildExit))
        {
            ok(ChildExit == 0, "[%u] exception child exit 0x%lx\n", i, ChildExit);
        }
    }
#else
    BOOL Delivered = FpExceptionsAreDelivered();

    if (!Delivered)
        skip("The processor does not deliver unmasked floating-point exceptions\n");
    if (!Denormal)
        skip("The processor does not report denormal operands\n");

    for (i = 0; i < _countof(g_exception_Testcases); i++)
    {
        if (!Delivered && g_exception_Testcases[i].ExceptionCode != 0)
            continue;
        if (!Denormal && (g_exception_Testcases[i].FpStatus & _SW_DENORMAL))
            continue;

        RunExceptionCase(i);
    }
#endif

#if defined(_M_IX86) || defined(_M_AMD64)
    /* Raw unit-delivery discrimination rows: which faulting unit in which
       architecture mode produces an SEH-catchable exception. The child exit
       is 0 when caught with the expected code, 3 when caught with a wrong
       code, 5 when no exception was delivered at all, or the fatal exception
       code when delivery bypassed the in-process handler. */
    {
        static const struct { unsigned int Case; const char *Name; } UnitProbes[] =
        {
            { 0, "control" },
            { 1, "int3" },
            { 2, "x87divzero" },
            { 3, "ssedivzero" },
            { 4, "x87inexact" },
            { 5, "sseinexact" },
            { 6, "crtfull-codegen" },
            { 7, "crtem-codegen" },
            { 8, "crtfull-asm" },
            { 9, "raw-codegen" },
            { 10, "ssedivzero1" },
            { 11, "sseinexact1" },
            { 12, "fullrepl" },
            { 13, "repl-noinner" },
            { 14, "repl-noreset" },
            { 15, "catch-clear-exit" },
            { 16, "catch-x87after" },
            { 17, "catch-clear-x87after" },
            { 18, "catch-fnclex-x87after" },
            { 19, "catch-fldenv-exit" },
            { 20, "catch-setcw-exit" },
            { 21, "catch-cwsw-exit" },
            { 22, "catch-swedit-exit" },
            { 23, "catch-realclear-exit" },
            #ifdef TEST_UCRTBASE
            { 24, "catch-clearexcept-exit" },
#endif
            #ifdef TEST_UCRTBASE
            { 25, "catch-holdexcept-exit" },
#endif
            #ifdef TEST_UCRTBASE
            { 26, "catch-clearexcept-x87after" },
#endif
        };
        unsigned int k;

        for (k = 0; k < _countof(UnitProbes); k++)
        {
            DWORD UnitExit = 0;

            if (RunFpControlChild("fpcontrol-unit", UnitProbes[k].Case, &UnitExit))
            {
                trace("fpxunit:%s:exit=%lx;\n", UnitProbes[k].Name, UnitExit);
#ifdef TEST_UCRTBASE
                if (UnitProbes[k].Case >= 24 && UnitProbes[k].Case <= 26)
                    ok(UnitExit == 10, "fpxunit:%s: exit %lx, want 10 (x87 ordering regression)\n",
                       UnitProbes[k].Name, UnitExit);
#endif
            }
            else
                trace("fpxunit:%s:exit=spawnfail;\n", UnitProbes[k].Name);
        }
    }

#ifdef TEST_UCRTBASE
    /* Environment roundtrip discrimination rows: save the environment through
       fegetenv, destroy it, restore through fesetenv and print the resulting
       hardware state. Any bit the encode/decode layer loses shows up here. */
    {
        fenv_t Saved;
        unsigned int Before, After;

        _fpreset();
        _controlfp(_PC_24 | _RC_CHOP, _MCW_PC | _MCW_RC);
        Before = (unsigned int)X87ReadCw() | ((unsigned int)ReadMxcsrRaw() << 16);
        fegetenv(&Saved);
        _fpreset();
        fesetenv(&Saved);
        After = (unsigned int)X87ReadCw() | ((unsigned int)ReadMxcsrRaw() << 16);
        trace("fenvrtt:pc24chop:before=%x;after=%x;\n", Before, After);
#if defined(_M_AMD64)
        ok(Before == 0x7f80027f && After == 0x7f80027f,
           "fenvrtt:pc24chop before=%x after=%x (want 7f80027f/7f80027f)\n", Before, After);
#else
        ok(Before == 0x7f800c7f && After == 0x7f800c7f,
           "fenvrtt:pc24chop before=%x after=%x (want 7f800c7f/7f800c7f)\n", Before, After);
#endif

        _fpreset();
        _controlfp(_PC_53 | _RC_UP | _EM_OVERFLOW | _EM_ZERODIVIDE, _MCW_PC | _MCW_RC | _MCW_EM);
        Before = (unsigned int)X87ReadCw() | ((unsigned int)ReadMxcsrRaw() << 16);
        fegetenv(&Saved);
        _fpreset();
        fesetenv(&Saved);
        After = (unsigned int)X87ReadCw() | ((unsigned int)ReadMxcsrRaw() << 16);
        trace("fenvrtt:pc53upmasks:before=%x;after=%x;\n", Before, After);
#if defined(_M_AMD64)
        ok(Before == 0x4700027f && After == 0x4700027f,
           "fenvrtt:pc53upmasks before=%x after=%x (want 4700027f/4700027f)\n", Before, After);
#else
        ok(Before == 0x47000a4e && After == 0x47000a4e,
           "fenvrtt:pc53upmasks before=%x after=%x (want 47000a4e/47000a4e)\n", Before, After);
#endif

        _fpreset();
        _controlfp(_DN_FLUSH, _MCW_DN);
        Before = (unsigned int)X87ReadCw() | ((unsigned int)ReadMxcsrRaw() << 16);
        fegetenv(&Saved);
        _fpreset();
        fesetenv(&Saved);
        After = (unsigned int)X87ReadCw() | ((unsigned int)ReadMxcsrRaw() << 16);
        trace("fenvrtt:dnflush:before=%x;after=%x;\n", Before, After);
        ok(Before == 0x9fc0027f && After == 0x9fc0027f,
           "fenvrtt:dnflush before=%x after=%x (want 9fc0027f/9fc0027f)\n", Before, After);

        /* hold/restore: feholdexcept must save the environment, leave the
           control state exactly as it is (Windows writes no control bits at
           all — not even the exception masks) and clear the status;
           fesetenv must bring it all back */
        _fpreset();
        _controlfp(~_EM_ZERODIVIDE & 0xffffffff, _MCW_EM);
        _controlfp(_RC_DOWN, _MCW_RC);
        Before = (unsigned int)X87ReadCw() | ((unsigned int)ReadMxcsrRaw() << 16);
        feholdexcept(&Saved);
        After = (unsigned int)X87ReadCw() | ((unsigned int)ReadMxcsrRaw() << 16);
        trace("fenvrtt:hold:before=%x;held=%x;\n", Before, After);
        ok(Before == After, "feholdexcept changed control state: before=%x held=%x\n", Before, After);
        fesetenv(&Saved);
        After = (unsigned int)X87ReadCw() | ((unsigned int)ReadMxcsrRaw() << 16);
        trace("fenvrtt:unhold:after=%x;\n", After);
        ok(After == Before, "fesetenv did not restore the held environment: before=%x after=%x\n", Before, After);

        /* hold with every exception unmasked: maximally discriminating for
           whether feholdexcept writes control state at all */
        _fpreset();
        _controlfp(0, _MCW_EM);
        Before = (unsigned int)X87ReadCw() | ((unsigned int)ReadMxcsrRaw() << 16);
        feholdexcept(&Saved);
        After = (unsigned int)X87ReadCw() | ((unsigned int)ReadMxcsrRaw() << 16);
        trace("fenvrtt:holdnomask:before=%x;held=%x;\n", Before, After);
        ok(Before == After, "feholdexcept masked unmasked exceptions: before=%x held=%x\n", Before, After);
        _fpreset();

        /* fesetenv control/status atomicity: restore a saved environment whose
           divide-by-zero is masked but sticky-pending while the live control
           word leaves divide-by-zero unmasked.  The restore must combine the
           saved control and status atomically — a transient application of the
           sticky status against the live unmasked control word raises inside
           fesetenv itself. */
        {
            volatile double szd = 0.0, sone = 1.0;
            fenv_t SavedEnv;
            DWORD setcode = 0;
            int trapped = 0;
            int r = -1;

            _fpreset();
            _controlfp(_EM_ZERODIVIDE, _MCW_EM);
            X87Divide(sone, szd);
            fegetenv(&SavedEnv);
            _fpreset();
            _controlfp(0, _EM_ZERODIVIDE);
            _SEH2_TRY
            {
                r = fesetenv(&SavedEnv);
            }
            _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
            {
                trapped = 1;
                setcode = _SEH2_GetExceptionCode();
            }
            _SEH2_END;
            trace("fenvrtt:setenvatomic:r=%d;trap=%d;code=%lx;cw=%x;\n",
                  r, trapped, setcode, (unsigned int)X87ReadCw());
            ok(r == 0, "fesetenv returned %d\n", r);
            ok(!trapped, "fesetenv raised inside the restore: code=%lx\n", setcode);
            _fpreset();
        }

        /* status-side roundtrips: raise masked exceptions so only status bits
           set, save the environment, clear, restore and observe whether the
           pending status comes back per unit */
        {
            volatile double dzero = 0.0, done_ = 1.0;
            unsigned short SwBefore, SwAfter;
            unsigned int MxBefore, MxAfter;
            fexcept_t Captured;

            _fpreset();
            _controlfp(_EM_ZERODIVIDE, _MCW_EM);
            X87Divide(done_, dzero);
            SwBefore = X87ReadSw();
            MxBefore = ReadMxcsrRaw();
            fegetenv(&Saved);
            _fpreset();
            _controlfp(_EM_ZERODIVIDE, _MCW_EM);
            fesetenv(&Saved);
            SwAfter = X87ReadSw();
            MxAfter = ReadMxcsrRaw();
            trace("fenvstat:x87ze:before=%x/%x;after=%x/%x;\n", SwBefore, MxBefore, SwAfter, MxAfter);
            ok(SwBefore == 0x4 && MxBefore == 0x300 && SwAfter == 0x4 && MxAfter == 0x300,
               "fenvstat:x87ze before=%x/%x after=%x/%x (want 4/300 4/300)\n",
               SwBefore, MxBefore, SwAfter, MxAfter);

            _fpreset();
            _controlfp(_EM_ZERODIVIDE, _MCW_EM);
            SseDivideScalar(1.0f, 0.0f);
            SwBefore = X87ReadSw();
            MxBefore = ReadMxcsrRaw();
            fegetenv(&Saved);
            _fpreset();
            _controlfp(_EM_ZERODIVIDE, _MCW_EM);
            fesetenv(&Saved);
            SwAfter = X87ReadSw();
            MxAfter = ReadMxcsrRaw();
            trace("fenvstat:sseze:before=%x/%x;after=%x/%x;\n", SwBefore, MxBefore, SwAfter, MxAfter);
#if defined(_M_AMD64)
            /* amd64 keeps the x87 divide sticky bit from the preceding case
               across _fpreset; the SSE flags never enter the x87 unit. */
            ok(SwBefore == 0x4 && MxBefore == 0x304 && SwAfter == 0x4 && MxAfter == 0x304,
               "fenvstat:sseze before=%x/%x after=%x/%x (want 4/304 4/304)\n",
               SwBefore, MxBefore, SwAfter, MxAfter);
#else
            ok(SwBefore == 0x0 && MxBefore == 0x304 && SwAfter == 0x0 && MxAfter == 0x304,
               "fenvstat:sseze before=%x/%x after=%x/%x (want 0/304 0/304)\n",
               SwBefore, MxBefore, SwAfter, MxAfter);
#endif

            _fpreset();
            _controlfp(_EM_ZERODIVIDE | _EM_INEXACT, _MCW_EM);
            X87Divide(done_, dzero);
            fegetexceptflag(&Captured, FE_ALL_EXCEPT);
            _fpreset();
            _controlfp(_EM_ZERODIVIDE | _EM_INEXACT, _MCW_EM);
            fesetexceptflag(&Captured, FE_ALL_EXCEPT);
            SwAfter = X87ReadSw();
            MxAfter = ReadMxcsrRaw();
            trace("fenvstat:setflag:cap=%x;after=%x/%x;\n", (unsigned int)Captured, SwAfter, MxAfter);
#if defined(_M_AMD64)
            /* On amd64 the CRT tracks the SSE unit only, so nothing abstract
               is captured from the x87 divide; the physical x87 sticky bit
               still survives the reset as on Windows 11. */
            ok((unsigned int)Captured == 0x0 && SwAfter == 0x4 && MxAfter == 0x1300,
               "fenvstat:setflag cap=%x after=%x/%x (want 0 4/1300)\n",
               (unsigned int)Captured, SwAfter, MxAfter);
#else
            ok((unsigned int)Captured == 0x80008 && SwAfter == 0x4 && MxAfter == 0x1300,
               "fenvstat:setflag cap=%x after=%x/%x (want 80008 4/1300)\n",
               (unsigned int)Captured, SwAfter, MxAfter);
#endif

            _fpreset();
        }

        /* FE_DFL_ENV: restoring the default environment must reproduce the
           process-startup control state regardless of the active state */
        _fpreset();
        _controlfp(_PC_24 | _RC_CHOP | _DN_FLUSH, _MCW_PC | _MCW_RC | _MCW_DN);
        fesetenv(FE_DFL_ENV);
        Before = (unsigned int)X87ReadCw() | ((unsigned int)ReadMxcsrRaw() << 16);
        trace("fenvrtt:dflenv:after=%x;\n", Before);
        ok(Before == 0x1f80027f,
           "fenvrtt:dflenv after=%x (want 1f80027f)\n", Before);
        _fpreset();

        /* fegetround/fesetround roundtrip across all four modes */
        {
            static const int Modes[4] = { FE_TONEAREST, FE_TOWARDZERO, FE_UPWARD, FE_DOWNWARD };
            static const char *Names[4] = { "near", "zero", "up", "down" };
            static const int Expected[4] = { 0, 768, 512, 256 };
            int mi;

            for (mi = 0; mi < 4; mi++)
            {
                int sr = fesetround(Modes[mi]);
                int gr = fegetround();
                trace("fenvrtt:round-%s:set=%d;get=%d;\n", Names[mi], sr, gr);
                ok(sr == 0 && gr == Expected[mi],
                   "fenvrtt:round-%s set=%d get=%d (want 0/%d)\n", Names[mi], sr, gr, Expected[mi]);
            }
        }
        _fpreset();

        /* fetestexcept: the one exported query-side composition left unpinned.
           Probe per-unit visibility — whether an x87-only sticky flag is
           visible through the abstract query on each architecture, how SSE
           flags map, whether multi-flag masks return exact bits and whether
           feclearexcept clears the query result */
        {
            unsigned short SwAfter;
            unsigned int MxAfter;
            volatile double tdzero = 0.0, tdone_ = 1.0;
            int tze, tall, tzein, tcl;

            /* x87 masked divide-by-zero: query result per architecture */
            _fpreset();
            _controlfp(_EM_ZERODIVIDE | _EM_INEXACT, _MCW_EM);
            X87Divide(tdone_, tdzero);
            tze = fetestexcept(FE_DIVBYZERO);
            tall = fetestexcept(FE_ALL_EXCEPT);
            tzein = fetestexcept(FE_DIVBYZERO | FE_INEXACT);
            SwAfter = X87ReadSw();
            MxAfter = ReadMxcsrRaw();
            trace("fetest:x87ze:ze=%x;all=%x;zein=%x;hw=%x/%x;\n", tze, tall, tzein, SwAfter, MxAfter);
#if defined(_M_AMD64)
            /* amd64 tracks only the SSE unit: the x87 sticky bit is set in
               hardware yet invisible through the abstract query */
            ok(tze == 0 && tall == 0 && tzein == 0 && SwAfter == 0x4 && MxAfter == 0x1300,
               "fetest:x87ze ze=%x all=%x zein=%x hw=%x/%x (want 0/0/0 4/1300)\n",
               tze, tall, tzein, SwAfter, MxAfter);
#else
            ok(tze == 8 && tall == 8 && tzein == 8 && SwAfter == 0x4 && MxAfter == 0x1300,
               "fetest:x87ze ze=%x all=%x zein=%x hw=%x/%x (want 8/8/8 4/1300)\n",
               tze, tall, tzein, SwAfter, MxAfter);
#endif

            /* clear through feclearexcept, then requery */
            tcl = feclearexcept(FE_ALL_EXCEPT);
            {
                int ClearAfter = fetestexcept(FE_ALL_EXCEPT);
                trace("fetest:clear:ret=%d;after=%x;\n", tcl, ClearAfter);
                ok(tcl == 0 && ClearAfter == 0,
                   "fetest:clear ret=%d after=%x (want 0/0)\n", tcl, ClearAfter);
            }

            /* SSE masked divide-by-zero: same queries */
            _fpreset();
            _controlfp(_EM_ZERODIVIDE | _EM_INEXACT, _MCW_EM);
            SseDivideScalar(1.0f, 0.0f);
            tze = fetestexcept(FE_DIVBYZERO);
            tall = fetestexcept(FE_ALL_EXCEPT);
            SwAfter = X87ReadSw();
            MxAfter = ReadMxcsrRaw();
            trace("fetest:sseze:ze=%x;all=%x;hw=%x/%x;\n", tze, tall, SwAfter, MxAfter);
#if defined(_M_AMD64)
            /* amd64 _fpreset leaves the physical x87 sticky bit from the
               preceding case set, exactly as on Windows 11 */
            ok(tze == 8 && tall == 8 && SwAfter == 0x4 && MxAfter == 0x1304,
               "fetest:sseze ze=%x all=%x hw=%x/%x (want 8/8 4/1304)\n",
               tze, tall, SwAfter, MxAfter);
#else
            ok(tze == 8 && tall == 8 && SwAfter == 0x0 && MxAfter == 0x1304,
               "fetest:sseze ze=%x all=%x hw=%x/%x (want 8/8 0/1304)\n",
               tze, tall, SwAfter, MxAfter);
#endif

            /* both units flagged at once: exact multi-bit readback */
            _fpreset();
            _controlfp(_EM_ZERODIVIDE | _EM_INEXACT | _EM_OVERFLOW, _MCW_EM);
            X87Divide(tdone_, tdzero);
            SseDivideScalar(1.0f, 0.0f);
            {
                int Ball = fetestexcept(FE_ALL_EXCEPT);
                int Bzein = fetestexcept(FE_DIVBYZERO | FE_INEXACT);
                int Bovf = fetestexcept(FE_OVERFLOW);
                trace("fetest:both:all=%x;zein=%x;ovf=%x;\n", Ball, Bzein, Bovf);
                ok(Ball == 8 && Bzein == 8 && Bovf == 0,
                   "fetest:both all=%x zein=%x ovf=%x (want 8/8/0)\n", Ball, Bzein, Bovf);
            }
            _fpreset();
        }

        /* feraiseexcept/feupdateenv: header-inline compositions (on Windows as
           on LiberNT these are static-inline in fenv.h, not DLL exports — the
           export rows document that parity). The compositions raise through real
           arithmetic, so the rows exercise flag setting and unmasked trap
           delivery end to end. */
        {
            unsigned short SwAfter;
            unsigned int MxAfter;
            HMODULE UcrtBase = LoadLibraryA("ucrtbase.dll");
            volatile double rdzero = 0.0, rdone_ = 1.0;
            int r;

            {
                int FeraiseExp = UcrtBase && GetProcAddress(UcrtBase, "feraiseexcept") != NULL;
                int FeupdateExp = UcrtBase && GetProcAddress(UcrtBase, "feupdateenv") != NULL;
                trace("feraise:export=%d;feupdate:export=%d;\n", FeraiseExp, FeupdateExp);
                ok(!FeraiseExp && !FeupdateExp,
                   "feraise/feupdate exports=%d/%d (want 0/0 — header-inline on Windows 11)\n",
                   FeraiseExp, FeupdateExp);
            }

            /* masked raise of ZE from a clean state: which units get the flag */
            _fpreset();
            _controlfp(_EM_ZERODIVIDE | _EM_INEXACT | _EM_OVERFLOW | _EM_UNDERFLOW, _MCW_EM);
            r = feraiseexcept(FE_DIVBYZERO);
            SwAfter = X87ReadSw();
            MxAfter = ReadMxcsrRaw();
            trace("feraise:ze:r=%d;after=%x/%x;\n", r, SwAfter, MxAfter);
#if defined(_M_AMD64)
            ok(r == 0 && SwAfter == 0x4 && MxAfter == 0x1f04,
               "feraise:ze r=%d after=%x/%x (want 0 4/1f04)\n", r, SwAfter, MxAfter);
#else
            ok(r == 0 && SwAfter == 0x4 && MxAfter == 0x1f00,
               "feraise:ze r=%d after=%x/%x (want 0 4/1f00)\n", r, SwAfter, MxAfter);
#endif

            /* multiple flags at once */
            _fpreset();
            _controlfp(_EM_ZERODIVIDE | _EM_INEXACT | _EM_OVERFLOW | _EM_UNDERFLOW, _MCW_EM);
            r = feraiseexcept(FE_DIVBYZERO | FE_INEXACT);
            SwAfter = X87ReadSw();
            MxAfter = ReadMxcsrRaw();
            trace("feraise:multi:r=%d;after=%x/%x;\n", r, SwAfter, MxAfter);
#if defined(_M_AMD64)
            ok(r == 0 && SwAfter == 0x4 && MxAfter == 0x1f24,
               "feraise:multi r=%d after=%x/%x (want 0 4/1f24)\n", r, SwAfter, MxAfter);
#else
            ok(r == 0 && SwAfter == 0x24 && MxAfter == 0x1f00,
               "feraise:multi r=%d after=%x/%x (want 0 24/1f00)\n", r, SwAfter, MxAfter);
#endif

            /* pre-existing unrelated flags must survive a raise */
            _fpreset();
            _controlfp(_EM_ZERODIVIDE | _EM_INEXACT | _EM_OVERFLOW | _EM_UNDERFLOW, _MCW_EM);
            X87Divide(rdone_, rdzero);
            {
                unsigned short SwPre = X87ReadSw();
                unsigned int MxPre = ReadMxcsrRaw();
                r = feraiseexcept(FE_OVERFLOW);
                SwAfter = X87ReadSw();
                MxAfter = ReadMxcsrRaw();
                trace("feraise:preserve:before=%x/%x;r=%d;after=%x/%x;\n", SwPre, MxPre, r, SwAfter, MxAfter);
#if defined(_M_AMD64)
                ok(SwPre == 0x4 && MxPre == 0x1f00 && r == 0 && SwAfter == 0x4 && MxAfter == 0x1f28,
                   "feraise:preserve before=%x/%x r=%d after=%x/%x (want 4/1f00 0 4/1f28)\n",
                   SwPre, MxPre, r, SwAfter, MxAfter);
#else
                ok(SwPre == 0x4 && MxPre == 0x1f00 && r == 0 && SwAfter == 0x22c && MxAfter == 0x1f00,
                   "feraise:preserve before=%x/%x r=%d after=%x/%x (want 4/1f00 0 22c/1f00)\n",
                   SwPre, MxPre, r, SwAfter, MxAfter);
#endif
            }

            /* unmasked raise: the raise is real arithmetic, so an unmasked
               exception must be delivered as a trap */
            _fpreset();
            _controlfp(0, _EM_ZERODIVIDE);
            {
                int trapped = 0;
                DWORD code = 0;
                int rr = -1;
                _SEH2_TRY
                {
                    rr = feraiseexcept(FE_DIVBYZERO);
                }
                _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
                {
                    trapped = 1;
                    code = _SEH2_GetExceptionCode();
                }
                _SEH2_END;
                trace("feraise:unmasked:r=%d;trap=%d;code=%lx;\n", rr, trapped, code);
                ok(rr == -1 && trapped == 1 && code == 0xc000008e,
                   "feraise:unmasked r=%d trap=%d code=%lx (want -1/1/c000008e)\n", rr, trapped, code);
            }
            _fpreset();
            _controlfp(_EM_ZERODIVIDE, _MCW_EM);
            _fpreset();

            /* raise ZE in a RC_UP environment, then feupdateenv into a captured
               RC_CHOP clean environment: control must install, raised flags
               must survive */
            {
                fenv_t Target;
                _fpreset();
                _controlfp(_RC_CHOP, _MCW_RC);
                fegetenv(&Target);
                _fpreset();
                _controlfp(_RC_UP | _EM_ZERODIVIDE, _MCW_RC | _MCW_EM);
                X87Divide(rdone_, rdzero);
                r = feupdateenv(&Target);
                {
                    unsigned int CwAfter = (unsigned int)X87ReadCw() | ((unsigned int)ReadMxcsrRaw() << 16);
                    SwAfter = X87ReadSw();
                    MxAfter = ReadMxcsrRaw();
                    trace("feupdate:merge:r=%d;ctl=%x;after=%x/%x;\n", r, CwAfter, SwAfter, MxAfter);
#if defined(_M_AMD64)
                    ok(r == 0 && CwAfter == 0x7f80027f && SwAfter == 0x4 && MxAfter == 0x7f80,
                       "feupdate:merge r=%d ctl=%x after=%x/%x (want 0 7f80027f 4/7f80)\n",
                       r, CwAfter, SwAfter, MxAfter);
#else
                    ok(r == 0 && CwAfter == 0x7f800e7f && SwAfter == 0x4 && MxAfter == 0x7f80,
                       "feupdate:merge r=%d ctl=%x after=%x/%x (want 0 7f800e7f 4/7f80)\n",
                       r, CwAfter, SwAfter, MxAfter);
#endif
                }
                _fpreset();
            }
        }
        _fpreset();
    }
#endif /* TEST_UCRTBASE */
#endif
}

START_TEST(fpcontrol)
{
    unsigned int native_fpcw, fpcw, fpstatus;

#if defined(_M_IX86) || defined(_M_AMD64)
    int ChildCase = FpControlChildCase();

    if (ChildCase == -1)
        ExitProcess(FpExceptionsAreDelivered() ? 0 : 2);
    if (ChildCase >= 0 && ChildCase < (int)_countof(g_exception_Testcases))
    {
        RunExceptionCase((unsigned int)ChildCase);
        return;
    }
    if (ChildCase >= 1000)
        ExitProcess(RunUnitCase((unsigned int)(ChildCase - 1000)));
#endif

    /* Test native start fpcw */
    native_fpcw = get_native_fpcw();
    ok_hex(native_fpcw, ON_IX86(0) ON_AMD64(0x1f80) ON_ARM(0) );

    /* Test start fpcw */
    fpcw = _controlfp(0, 0);
    ok_hex(fpcw, ON_IX86(0x9001f) ON_AMD64(0x8001f) ON_ARM(0));

    /* Test start status */
    fpstatus = _statusfp();
    ok_hex(fpstatus, 0);

    /* Test _fpreset */
    fpcw = _controlfp(0, 0xffffffff);
    ok_hex(fpcw, 0x80000);
    _fpreset();
    fpcw = _controlfp(0, 0);
    ok_hex(fpcw, ON_IX86(0x9001f) ON_AMD64(0x8001f) ON_ARM(0));

    Test_controlfp();
#if defined(_M_IX86) || defined(_M_AMD64)
    Test_control87();
#endif
    Test_exceptions();
}

#else

START_TEST(fpcontrol)
{
    skip("Native floating-point control expectations are x86/x64-specific\n");
}

#endif
