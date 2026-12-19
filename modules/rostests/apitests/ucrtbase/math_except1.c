/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Windows-11-pinned coverage for the internal _except1 helper
 * COPYRIGHT:   Copyright 2026 LiberNT Contributors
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

#ifdef _WIN64
/* The amd64 frontend translates MXCSR-format control words to x87 form. */
#define CONTROL_ALL_MASKED  0x1f80UL
#define CONTROL_MASKED_NEAREST 0x1f80UL
#define CONTROL_MASKED_DOWN 0x3f80UL
#define CONTROL_MASKED_UP   0x5f80UL
#define CONTROL_MASKED_TRUNC 0x7f80UL
#define POSTCONTROL_NEAREST 0x8001fU
#define POSTCONTROL_DOWN    0x8011fU
#define POSTCONTROL_UP      0x8021fU
#define POSTCONTROL_TRUNC   0x8031fU
/* On the SSE path masked overflow leaves only the overflow flag. */
#define OVERFLOW_STATUS 0x04
#define OVERFLOW_INEXACT_STATUS 0x05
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
/* The x87 path also raises inexact together with masked overflow. */
#define OVERFLOW_STATUS 0x05
#define OVERFLOW_INEXACT_STATUS 0x05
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
    _control87(0, _MCW_EM);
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
    _control87(0, _MCW_EM);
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
    _control87(0, _MCW_EM);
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
                          unsigned int ExpectedCause)
{
    double ReturnValue = 0.0;
    int Returned = 0;
    int Error;

    ResetExceptions(InitialControl);
    _control87(0, _MCW_EM);
    _clearfp();
    errno = 7;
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
        ok_eq_uint(ExceptionRecordData.Precision, 0);
        ok_eq_uint(ExceptionRecordData.Operation, (unsigned int)Operation);
        ok_eq_hex(FlagBits(&ExceptionRecordData.Cause), ExpectedCause);
        ok_eq_hex(FlagBits(&ExceptionRecordData.Enable), ExpectedCause);
        ok_eq_hex(FlagBits(&ExceptionRecordData.Status), 0);
        ok_eq_uint(ExceptionRecordData.Operand1.OperandValid, 1);
        ok_eq_uint(ExceptionRecordData.Operand1.Format, _FpFormatFp64);
        ok_eq_hex64(DoubleBits(ExceptionRecordData.Operand1.Value.Fp64Value), DoubleBits(Arg));
        ok_eq_uint(ExceptionRecordData.Operand2.OperandValid, 0);
        ok_eq_uint(ExceptionRecordData.Operand2.Format, 0);
        ok_eq_uint(ExceptionRecordData.Result.OperandValid, 0);
        ok_eq_uint(ExceptionRecordData.Result.Format, 0);
    }
    ResetExceptions(InitialControl);
}

START_TEST(math_except1)
{
    unsigned int InitialControl = _controlfp(0, 0);

    CheckMasked(&InitialControl, 0x01, 0, 1.5, 2.5, 0x7ff0000000000000ULL, OVERFLOW_STATUS, ERANGE);
    CheckMasked(&InitialControl, 0x01, 20, 1.5, -2.5, 0xfff0000000000000ULL, OVERFLOW_STATUS, ERANGE);
    CheckMasked(&InitialControl, 0x02, 0, 1.5, 2.5, 0x0000000000000000ULL, 0x02, 7);
    CheckMasked(&InitialControl, 0x02, 20, 1.5, -2.5, 0x8000000000000000ULL, 0x02, 7);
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

    CheckControl(&InitialControl, 0x1f80, 0x8001f);
    CheckControl(&InitialControl, 0x3f80, 0x8011f);
    CheckControl(&InitialControl, 0x5f80, 0x8021f);
    CheckControl(&InitialControl, 0x7f80, 0x8031f);

    CheckUnmasked(&InitialControl, 0x01, 0, 1.5, 2.5, 0x1b80, TEST_STATUS_FLOAT_OVERFLOW, 0x04);
    CheckUnmasked(&InitialControl, 0x02, 1, -1.5, -2.5, 0x1780, TEST_STATUS_FLOAT_UNDERFLOW, 0x02);
    CheckUnmasked(&InitialControl, 0x04, 20, 0.0, -2.5, 0x1d80, TEST_STATUS_FLOAT_DIVIDE_BY_ZERO, 0x08);
    CheckUnmasked(&InitialControl, 0x08, 30, -1.0, 2.5, 0x1f00, TEST_STATUS_FLOAT_INVALID_OPERATION, 0x10);
    CheckUnmasked(&InitialControl, 0x10, 36, 1.5, -2.5, 0x0f80, TEST_STATUS_FLOAT_INEXACT_RESULT, 0x01);
    CheckUnmasked(&InitialControl, 0x11, 0, 1.5, -2.5, 0x0b80, TEST_STATUS_FLOAT_OVERFLOW, 0x05);

    ResetExceptions(&InitialControl);
}
