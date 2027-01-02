/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Windows-11-pinned coverage for the internal _except1 helper
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <errno.h>
#include <float.h>
#include <fpieee.h>
#include <stdint.h>
#include <string.h>
#include <windows.h>

double __cdecl _except1(unsigned long Fpe, int Operation, double Arg, double Result,
                        unsigned long ControlWord, void *Unknown);

#if defined(_M_IX86) || defined(_M_AMD64)
#ifdef _M_AMD64
/* Only the amd64 frontend translates MXCSR-format control words to x87 form. */
#define CONTROL_ALL_MASKED  0x1f80UL
#define CONTROL_MASKED_NEAREST 0x1f80UL
#define CONTROL_MASKED_DOWN 0x3f80UL
#define CONTROL_MASKED_UP   0x5f80UL
#define CONTROL_MASKED_TRUNC 0x7f80UL
#define POSTCONTROL_NEAREST 0x8001fU
#define POSTCONTROL_DOWN    0x8011fU
#define POSTCONTROL_UP      0x8021fU
#define POSTCONTROL_TRUNC   0x8031fU
/* On the SSE path masked overflow leaves only the overflow flag, and masked
 * underflow does not raise inexact either. */
#define OVERFLOW_STATUS 0x04
#define UNDERFLOW_STATUS 0x02
#define OVERFLOW_INEXACT_STATUS 0x05
/* Control-restoration rows: MXCSR rounding variants and their post-call words. */
#define RESTORE_NEAREST 0x1f80UL
#define RESTORE_DOWN    0x3f80UL
#define RESTORE_UP      0x5f80UL
#define RESTORE_TRUNC   0x7f80UL
#define RESTORE_POST_NEAREST 0x8001fU
#define RESTORE_POST_DOWN    0x8011fU
#define RESTORE_POST_UP      0x8021fU
#define RESTORE_POST_TRUNC   0x8031fU
/* Unmasked rows: all-masked MXCSR with the tested exception mask bits clear. */
#define UNMASKED_OVERFLOW  0x1b80UL
#define UNMASKED_UNDERFLOW 0x1780UL
#define UNMASKED_ZERODIV   0x1d80UL
#define UNMASKED_INVALID   0x1f00UL
#define UNMASKED_INEXACT   0x0f80UL
#define UNMASKED_OVF_INEX  0x0b80UL
/* Exception-record values validated on Windows amd64. */
#define RECORD_PRECISION 0
#define OP2V_FIRST 0
#define OP2F_FIRST 0
#define OP2V_REST 0
#define OP2F_REST 0
#else
/* Every other frontend interprets the argument as a raw x87 control word:
 * mask bits 0-5 set, 64-bit precision control, round to nearest. */
#define CONTROL_ALL_MASKED  0x037fUL
/* Rounding-mode variants exactly as probed on Windows: mask bits only,
 * rounding control in bits 10-11. */
#define CONTROL_MASKED_NEAREST 0x003fUL
#define CONTROL_MASKED_DOWN    0x043fUL
#define CONTROL_MASKED_UP      0x083fUL
#define CONTROL_MASKED_TRUNC   0x0c3fUL
#define POSTCONTROL_NEAREST 0xa001fU
#define POSTCONTROL_DOWN    0x800a011fU
#define POSTCONTROL_UP      0x800a021fU
#define POSTCONTROL_TRUNC   0x800a031fU
/* The x87 path also raises inexact together with masked overflow and with
 * masked underflow (probe-measured on Windows WoW64). */
#define OVERFLOW_STATUS 0x05
#define UNDERFLOW_STATUS 0x03
#define OVERFLOW_INEXACT_STATUS 0x05
/* Control-restoration rows: x87 rounding variants as probed on Windows. */
#define RESTORE_NEAREST 0x003fUL
#define RESTORE_DOWN    0x043fUL
#define RESTORE_UP      0x083fUL
#define RESTORE_TRUNC   0x0c3fUL
#define RESTORE_POST_NEAREST 0xa001fU
#define RESTORE_POST_DOWN    0x800a011fU
#define RESTORE_POST_UP      0x800a021fU
#define RESTORE_POST_TRUNC   0x800a031fU
/* Unmasked rows: mask-bits-only x87 word with the tested exception mask bits
 * clear (x87 bit order invalid, denormal, zerodiv, overflow, underflow,
 * inexact in bits 0-5). */
#define UNMASKED_OVERFLOW  0x0037UL
#define UNMASKED_UNDERFLOW 0x002fUL
#define UNMASKED_ZERODIV   0x003bUL
#define UNMASKED_INVALID   0x003eUL
#define UNMASKED_INEXACT   0x001fUL
#define UNMASKED_OVF_INEX  0x0017UL
/* Exception-record values measured on a complete Windows WoW64 run: the i386
 * frontend reports precision 2 and leaves operand2 fields populated. */
#define RECORD_PRECISION 2
/* The first raised row leaves operand2 memory holding prior x87 state on
 * Windows WoW64 (valid 1, format 13); later rows read back valid 0 format 8. */
#define OP2V_FIRST 1
#define OP2F_FIRST 13
#define OP2V_REST 0
#define OP2F_REST 8
#endif
#define TEST_STATUS_FLOAT_OVERFLOW 0xc0000091UL
#define TEST_STATUS_FLOAT_UNDERFLOW 0xc0000093UL
#define TEST_STATUS_FLOAT_DIVIDE_BY_ZERO 0xc000008eUL
#define TEST_STATUS_FLOAT_INVALID_OPERATION 0xc0000090UL
#define TEST_STATUS_FLOAT_INEXACT_RESULT 0xc000008fUL

static uint64_t DoubleBits(double Value)
{
    uint64_t Bits;
    memcpy(&Bits, &Value, sizeof(Bits));
    return Bits;
}

static void ResetExceptions(unsigned int *InitialControl)
{
    _clearfp();
    _control87(*InitialControl, _MCW_EM | _MCW_RC | _MCW_PC | _MCW_IC);
}

static void CheckMasked(unsigned int *InitialControl, unsigned long Fpe,
                        int Operation, double Arg, double Result,
                        uint64_t ExpectedResult, unsigned int ExpectedStatus,
                        int ExpectedErrno)
{
    double ReturnValue;
    unsigned int Status;
    unsigned int Control;
    int Error;

    ResetExceptions(InitialControl);
    _clearfp();
    errno = 7;
    ReturnValue = _except1(Fpe, Operation, Arg, Result, CONTROL_ALL_MASKED, NULL);
    Error = errno;
    Status = _statusfp();
    Control = _controlfp(0, 0);
    ok_eq_hex64(DoubleBits(ReturnValue), ExpectedResult);
    ok_eq_hex(Status, ExpectedStatus);
    ok_eq_int(Error, ExpectedErrno);
    ok_eq_hex(Control, 0x8001f);
    ResetExceptions(InitialControl);
}

static void CheckMaskedControl(unsigned int *InitialControl, unsigned long Fpe,
                               int Operation, double Arg, double Result,
                               unsigned long ControlWord, uint64_t ExpectedResult,
                               unsigned int ExpectedStatus, int ExpectedErrno,
                               unsigned int ExpectedControl)
{
    double ReturnValue;
    unsigned int Status;
    unsigned int Control;
    int Error;

    ResetExceptions(InitialControl);
    _clearfp();
    errno = 7;
    ReturnValue = _except1(Fpe, Operation, Arg, Result, ControlWord, NULL);
    Error = errno;
    Status = _statusfp();
    Control = _controlfp(0, 0);
    ok_eq_hex64(DoubleBits(ReturnValue), ExpectedResult);
    ok_eq_hex(Status, ExpectedStatus);
    ok_eq_int(Error, ExpectedErrno);
    ok_eq_hex(Control, ExpectedControl);
    ResetExceptions(InitialControl);
}

static void CheckControl(unsigned int *InitialControl, unsigned long ControlWord,
                         unsigned int ExpectedControl)
{
    double ReturnValue;
    unsigned int Control;

    ResetExceptions(InitialControl);
    _clearfp();
    errno = 7;
    ReturnValue = _except1(0, 0, 1.5, 2.5, ControlWord, NULL);
    Control = _controlfp(0, 0);
    ok_eq_hex64(DoubleBits(ReturnValue), DoubleBits(2.5));
    ok_eq_hex(_statusfp(), 0);
    ok_eq_int(errno, 7);
    ok_eq_hex(Control, ExpectedControl);
    ResetExceptions(InitialControl);
}

static DWORD ExceptionCode;
static ULONG_PTR ExceptionInformation0;
static _FPIEEE_RECORD ExceptionRecordData;
static int HaveExceptionRecordData;

static int __cdecl ExceptionFilter(struct _EXCEPTION_POINTERS *Pointers)
{
    ExceptionCode = Pointers->ExceptionRecord->ExceptionCode;
    ExceptionInformation0 = Pointers->ExceptionRecord->NumberParameters ?
                            Pointers->ExceptionRecord->ExceptionInformation[0] : 0;
    HaveExceptionRecordData = 0;
    if (ExceptionInformation0 != 0)
    {
        memcpy(&ExceptionRecordData, (const void *)ExceptionInformation0,
               sizeof(ExceptionRecordData));
        HaveExceptionRecordData = 1;
    }
    return EXCEPTION_EXECUTE_HANDLER;
}

static unsigned int FlagBits(const _FPIEEE_EXCEPTION_FLAGS *Flags)
{
    return (unsigned int)Flags->Inexact |
           ((unsigned int)Flags->Underflow << 1) |
           ((unsigned int)Flags->Overflow << 2) |
           ((unsigned int)Flags->ZeroDivide << 3) |
           ((unsigned int)Flags->InvalidOperation << 4);
}

static void CheckUnmasked(unsigned int *InitialControl, unsigned long Fpe,
                          int Operation, double Arg, double Result,
                          unsigned long ControlWord, unsigned long ExpectedException,
                          unsigned int ExpectedCause, unsigned int ExpectedOperand2Valid,
                          unsigned int ExpectedOperand2Format)
{
    double ReturnValue = 0.0;
    int Returned = 0;
    int Error;

    ResetExceptions(InitialControl);
    _clearfp();
    errno = 7;
    (void)ExpectedOperand2Valid;
    (void)ExpectedOperand2Format;
    ExceptionCode = 0;
    ExceptionInformation0 = 0;
    HaveExceptionRecordData = 0;
    memset(&ExceptionRecordData, 0, sizeof(ExceptionRecordData));
    _SEH2_TRY
    {
        ReturnValue = _except1(Fpe, Operation, Arg, Result, ControlWord, NULL);
        Returned = 1;
    }
    _SEH2_EXCEPT(ExceptionFilter(_SEH2_GetExceptionInformation()))
    {
#ifdef _M_IX86
        /* On x86 the sticky status bits must be cleared before any further
         * fp operation, otherwise the pending exception fires again outside
         * the handler (same mechanism as the fpcontrol apitest). */
        _clearfp();
#endif
    }
    _SEH2_END;
    Error = errno;
    ok_eq_int(Returned, 0);
    ok_eq_hex64(DoubleBits(ReturnValue), 0);
    ok_eq_hex(ExceptionCode, ExpectedException);
    ok(ExceptionInformation0 != 0, "missing exception information\n");
    ok_eq_int(HaveExceptionRecordData, 1);
    ok_eq_hex(_statusfp(), 0);
    ok_eq_int(Error, 7);
    if (HaveExceptionRecordData)
    {
        ok_eq_uint(ExceptionRecordData.RoundingMode, 0);
        ok_eq_uint(ExceptionRecordData.Precision, RECORD_PRECISION);
        ok_eq_uint(ExceptionRecordData.Operation, (unsigned int)Operation);
        ok_eq_hex(FlagBits(&ExceptionRecordData.Cause), ExpectedCause);
        ok_eq_hex(FlagBits(&ExceptionRecordData.Enable), ExpectedCause);
        ok_eq_hex(FlagBits(&ExceptionRecordData.Status), 0);
        ok_eq_uint(ExceptionRecordData.Operand1.OperandValid, 1);
        ok_eq_uint(ExceptionRecordData.Operand1.Format, _FpFormatFp64);
        ok_eq_hex64(DoubleBits(ExceptionRecordData.Operand1.Value.Fp64Value), DoubleBits(Arg));
#ifdef _M_AMD64
        ok_eq_uint(ExceptionRecordData.Operand2.OperandValid, ExpectedOperand2Valid);
        ok_eq_uint(ExceptionRecordData.Operand2.Format, ExpectedOperand2Format);
#endif
        ok_eq_uint(ExceptionRecordData.Result.OperandValid, 0);
        ok_eq_uint(ExceptionRecordData.Result.Format, 0);
    }
    ResetExceptions(InitialControl);
}

#endif

START_TEST(math_except1)
{
#if defined(_M_IX86) || defined(_M_AMD64)
    unsigned int InitialControl = _controlfp(0, 0);

    CheckMasked(&InitialControl, 0x01, 0, 1.5, 2.5, 0x7ff0000000000000ULL, OVERFLOW_STATUS, ERANGE);
    CheckMasked(&InitialControl, 0x01, 20, 1.5, -2.5, 0xfff0000000000000ULL, OVERFLOW_STATUS, ERANGE);
    CheckMasked(&InitialControl, 0x02, 0, 1.5, 2.5, 0x0000000000000000ULL, UNDERFLOW_STATUS, 7);
    CheckMasked(&InitialControl, 0x02, 20, 1.5, -2.5, 0x8000000000000000ULL, UNDERFLOW_STATUS, 7);
    CheckMasked(&InitialControl, 0x04, 0, 1.5, 2.5, DoubleBits(2.5), 0x08, ERANGE);
    CheckMasked(&InitialControl, 0x04, 20, 1.5, -2.5, DoubleBits(-2.5), 0x08, ERANGE);
    CheckMasked(&InitialControl, 0x08, 0, 1.5, 2.5, DoubleBits(2.5), 0x10, EDOM);
    CheckMasked(&InitialControl, 0x08, 20, 1.5, -2.5, DoubleBits(-2.5), 0x10, EDOM);
    CheckMasked(&InitialControl, 0x10, 0, 1.5, 2.5, DoubleBits(2.5), 0x01, 7);
    CheckMasked(&InitialControl, 0x10, 20, 1.5, -2.5, DoubleBits(-2.5), 0x01, 7);
    CheckMasked(&InitialControl, 0x11, 0, 1.5, 2.5, 0x7ff0000000000000ULL, OVERFLOW_INEXACT_STATUS, ERANGE);
    CheckMasked(&InitialControl, 0x11, 20, 1.5, -2.5, 0xfff0000000000000ULL, OVERFLOW_INEXACT_STATUS, ERANGE);
    CheckMasked(&InitialControl, 0x12, 0, 1.5, -2.5, 0x8000000000000000ULL, 0x03, 7);
    CheckMasked(&InitialControl, 0x14, 0, 1.5, -2.5, DoubleBits(-2.5), 0x09, ERANGE);
    CheckMasked(&InitialControl, 0x18, 0, 1.5, -2.5, DoubleBits(-2.5), 0x11, EDOM);

    /* Masked overflow follows the rounding direction: the result is infinity
     * only when the mode rounds away from zero, otherwise the largest finite
     * double of the result's sign.  Values pinned on Windows 11. */
    CheckMaskedControl(&InitialControl, 0x01, 0, 1.5, 2.5, CONTROL_MASKED_NEAREST,
                       0x7ff0000000000000ULL, OVERFLOW_STATUS, ERANGE, POSTCONTROL_NEAREST);
    CheckMaskedControl(&InitialControl, 0x01, 0, 1.5, 2.5, CONTROL_MASKED_DOWN,
                       0x7fefffffffffffffULL, OVERFLOW_STATUS, ERANGE, POSTCONTROL_DOWN);
    CheckMaskedControl(&InitialControl, 0x01, 0, 1.5, 2.5, CONTROL_MASKED_UP,
                       0x7ff0000000000000ULL, OVERFLOW_STATUS, ERANGE, POSTCONTROL_UP);
    CheckMaskedControl(&InitialControl, 0x01, 0, 1.5, 2.5, CONTROL_MASKED_TRUNC,
                       0x7fefffffffffffffULL, OVERFLOW_STATUS, ERANGE, POSTCONTROL_TRUNC);
    CheckMaskedControl(&InitialControl, 0x01, 0, 1.5, -2.5, CONTROL_MASKED_NEAREST,
                       0xfff0000000000000ULL, OVERFLOW_STATUS, ERANGE, POSTCONTROL_NEAREST);
    CheckMaskedControl(&InitialControl, 0x01, 0, 1.5, -2.5, CONTROL_MASKED_DOWN,
                       0xfff0000000000000ULL, OVERFLOW_STATUS, ERANGE, POSTCONTROL_DOWN);
    CheckMaskedControl(&InitialControl, 0x01, 0, 1.5, -2.5, CONTROL_MASKED_UP,
                       0xffefffffffffffffULL, OVERFLOW_STATUS, ERANGE, POSTCONTROL_UP);
    CheckMaskedControl(&InitialControl, 0x01, 0, 1.5, -2.5, CONTROL_MASKED_TRUNC,
                       0xffefffffffffffffULL, OVERFLOW_STATUS, ERANGE, POSTCONTROL_TRUNC);

    CheckControl(&InitialControl, RESTORE_NEAREST, RESTORE_POST_NEAREST);
    CheckControl(&InitialControl, RESTORE_DOWN, RESTORE_POST_DOWN);
    CheckControl(&InitialControl, RESTORE_UP, RESTORE_POST_UP);
    CheckControl(&InitialControl, RESTORE_TRUNC, RESTORE_POST_TRUNC);

    CheckUnmasked(&InitialControl, 0x01, 0, 1.5, 2.5, UNMASKED_OVERFLOW, TEST_STATUS_FLOAT_OVERFLOW, 0x04, OP2V_FIRST, OP2F_FIRST);
    CheckUnmasked(&InitialControl, 0x02, 1, -1.5, -2.5, UNMASKED_UNDERFLOW, TEST_STATUS_FLOAT_UNDERFLOW, 0x02, OP2V_REST, OP2F_REST);
    CheckUnmasked(&InitialControl, 0x04, 20, 0.0, -2.5, UNMASKED_ZERODIV, TEST_STATUS_FLOAT_DIVIDE_BY_ZERO, 0x08, OP2V_REST, OP2F_REST);
    CheckUnmasked(&InitialControl, 0x08, 30, -1.0, 2.5, UNMASKED_INVALID, TEST_STATUS_FLOAT_INVALID_OPERATION, 0x10, OP2V_REST, OP2F_REST);
    CheckUnmasked(&InitialControl, 0x10, 36, 1.5, -2.5, UNMASKED_INEXACT, TEST_STATUS_FLOAT_INEXACT_RESULT, 0x01, OP2V_REST, OP2F_REST);
    CheckUnmasked(&InitialControl, 0x11, 0, 1.5, -2.5, UNMASKED_OVF_INEX, TEST_STATUS_FLOAT_OVERFLOW, 0x05, OP2V_REST, OP2F_REST);

    ResetExceptions(&InitialControl);
#else
    skip("math_except1 inputs are scoped to measured x86 targets\n");
#endif
}
