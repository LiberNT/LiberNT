/*
 * PROJECT:     LiberNT CRT library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Architecture-neutral core of the internal _except1 helper
 * COPYRIGHT:   Copyright 2026 LiberNT Contributors
 */

#include <errno.h>
#include <fenv.h>
#include <float.h>
#include <fpieee.h>
#include <math.h>
#include <stdint.h>
#include <string.h>
#include <windows.h>

#define EXCEPT1_OVERFLOW   0x01
#define EXCEPT1_UNDERFLOW  0x02
#define EXCEPT1_ZERODIVIDE 0x04
#define EXCEPT1_INVALID    0x08
#define EXCEPT1_INEXACT    0x10

#define X87CW_INVALID      0x01
#define X87CW_DENORMAL     0x02
#define X87CW_ZERODIVIDE   0x04
#define X87CW_OVERFLOW     0x08
#define X87CW_UNDERFLOW    0x10
#define X87CW_INEXACT      0x20

double __cdecl __ucrt_except1_core(unsigned long Fpe, int Operation, double Arg,
                                   double Result, unsigned long X87ControlWord,
                                   unsigned long X87Behavior);

void __cdecl _set_statfp(uintptr_t Mask);
void __ucrt_except1_write_control(unsigned long X87ControlWord);

unsigned int __ucrt_except1_abstract_control(unsigned long ControlWord)
{
    unsigned int Control = 0;

    if (ControlWord & X87CW_INVALID)
        Control |= _EM_INVALID;
    if (ControlWord & X87CW_DENORMAL)
        Control |= _EM_DENORMAL;
    if (ControlWord & X87CW_ZERODIVIDE)
        Control |= _EM_ZERODIVIDE;
    if (ControlWord & X87CW_OVERFLOW)
        Control |= _EM_OVERFLOW;
    if (ControlWord & X87CW_UNDERFLOW)
        Control |= _EM_UNDERFLOW;
    if (ControlWord & X87CW_INEXACT)
        Control |= _EM_INEXACT;

    Control |= ((unsigned int)ControlWord & 0xc00) >> 2;

    switch (((unsigned int)ControlWord >> 8) & 3)
    {
        case 0: Control |= _PC_24; break;
        case 2: Control |= _PC_53; break;
        case 3: Control |= _PC_64; break;
        default: break;
    }

    if (ControlWord & 0x1000)
        Control |= _IC_AFFINE;

    return Control;
}


static uintptr_t Except1StatusMask(int RaiseFlags)
{
    uintptr_t Mask = 0;

    if (RaiseFlags & FE_INVALID)
        Mask |= 0x0001;
    if (RaiseFlags & FE_DIVBYZERO)
        Mask |= 0x0004;
    if (RaiseFlags & FE_OVERFLOW)
        Mask |= 0x0008;
    if (RaiseFlags & FE_UNDERFLOW)
        Mask |= 0x0010;
    if (RaiseFlags & FE_INEXACT)
        Mask |= 0x0020;
    return Mask;
}

static void Except1Cause(_FPIEEE_EXCEPTION_FLAGS *Flags, unsigned long Fpe,
                         int EnabledOnly, unsigned long ControlWord)
{
    memset(Flags, 0, sizeof(*Flags));
    if ((Fpe & EXCEPT1_OVERFLOW) && (!EnabledOnly || !(ControlWord & X87CW_OVERFLOW)))
        Flags->Overflow = 1;
    if ((Fpe & EXCEPT1_UNDERFLOW) && (!EnabledOnly || !(ControlWord & X87CW_UNDERFLOW)))
        Flags->Underflow = 1;
    if ((Fpe & EXCEPT1_ZERODIVIDE) && (!EnabledOnly || !(ControlWord & X87CW_ZERODIVIDE)))
        Flags->ZeroDivide = 1;
    if ((Fpe & EXCEPT1_INVALID) && (!EnabledOnly || !(ControlWord & X87CW_INVALID)))
        Flags->InvalidOperation = 1;
    if ((Fpe & EXCEPT1_INEXACT) && (!EnabledOnly || !(ControlWord & X87CW_INEXACT)))
        Flags->Inexact = 1;
}

static unsigned long Except1ExceptionCode(unsigned long Fpe, unsigned long ControlWord)
{
    if ((Fpe & EXCEPT1_OVERFLOW) && !(ControlWord & X87CW_OVERFLOW))
        return STATUS_FLOAT_OVERFLOW;
    if ((Fpe & EXCEPT1_UNDERFLOW) && !(ControlWord & X87CW_UNDERFLOW))
        return STATUS_FLOAT_UNDERFLOW;
    if ((Fpe & EXCEPT1_ZERODIVIDE) && !(ControlWord & X87CW_ZERODIVIDE))
        return STATUS_FLOAT_DIVIDE_BY_ZERO;
    if ((Fpe & EXCEPT1_INVALID) && !(ControlWord & X87CW_INVALID))
        return STATUS_FLOAT_INVALID_OPERATION;
    if ((Fpe & EXCEPT1_INEXACT) && !(ControlWord & X87CW_INEXACT))
        return STATUS_FLOAT_INEXACT_RESULT;
    return 0;
}

double __cdecl __ucrt_except1_core(unsigned long Fpe, int Operation, double Arg,
                                   double Result, unsigned long X87ControlWord,
                                   unsigned long X87Behavior)
{
    unsigned long ExceptionCode = Except1ExceptionCode(Fpe, X87ControlWord);
    int RaiseFlags = 0;

    if (ExceptionCode != 0)
    {
        _FPIEEE_RECORD Record;
        ULONG_PTR ExceptionInformation[1];

        memset(&Record, 0, sizeof(Record));
        Record.RoundingMode = ((unsigned int)X87ControlWord >> 10) & 3;
        if (X87Behavior)
        {
            /* x87 reports the fpieee precision class of the control word's
             * precision control: x87 PC 0 (24-bit) is _FpPrecision24 and
             * x87 PC 2 (53-bit) is _FpPrecision53. */
            static const unsigned char PrecisionMap[4] = { 2, 0, 1, 0 };
            Record.Precision = PrecisionMap[((unsigned int)X87ControlWord >> 8) & 3];
        }
        Record.Operation = (unsigned int)Operation;
        Except1Cause(&Record.Cause, Fpe, 0, X87ControlWord);
        Except1Cause(&Record.Enable, Fpe, 1, X87ControlWord);
        memset(&Record.Status, 0, sizeof(Record.Status));
        Record.Operand1.OperandValid = 1;
        Record.Operand1.Format = _FpFormatFp64;
        Record.Operand1.Value.Fp64Value = Arg;

        ExceptionInformation[0] = (ULONG_PTR)&Record;
        RaiseException(ExceptionCode, 0, 1, ExceptionInformation);
    }

    if ((Fpe & EXCEPT1_UNDERFLOW) && (X87ControlWord & X87CW_UNDERFLOW))
    {
        Result = copysign(0.0, Result);
        RaiseFlags |= FE_UNDERFLOW;
        if (X87Behavior)
            RaiseFlags |= FE_INEXACT;
    }
    else if ((Fpe & EXCEPT1_OVERFLOW) && (X87ControlWord & X87CW_OVERFLOW))
    {
        /* Masked overflow delivers infinity only when the rounding direction
         * carries the result away from zero; every other mode clamps to the
         * largest finite double of the result's sign.  The x87 rounding
         * control sits in bits 10-11: 0 nearest, 1 toward -inf, 2 toward
         * +inf, 3 toward zero. */
        unsigned int RoundingMode = (X87ControlWord >> 10) & 3;
        double Magnitude;

        switch (RoundingMode)
        {
            case 0:
                Magnitude = INFINITY;
                break;
            case 1:
                Magnitude = signbit(Result) ? INFINITY : DBL_MAX;
                break;
            case 2:
                Magnitude = signbit(Result) ? DBL_MAX : INFINITY;
                break;
            default:
                Magnitude = DBL_MAX;
                break;
        }
        Result = copysign(Magnitude, Result);
        errno = ERANGE;
        RaiseFlags |= FE_OVERFLOW;
        if (X87Behavior)
            RaiseFlags |= FE_INEXACT;
    }

    if ((Fpe & EXCEPT1_ZERODIVIDE) && (X87ControlWord & X87CW_ZERODIVIDE))
    {
        errno = ERANGE;
        RaiseFlags |= FE_DIVBYZERO;
    }
    if ((Fpe & EXCEPT1_INVALID) && (X87ControlWord & X87CW_INVALID))
    {
        errno = EDOM;
        RaiseFlags |= FE_INVALID;
    }
    if ((Fpe & EXCEPT1_INEXACT) && (X87ControlWord & X87CW_INEXACT))
        RaiseFlags |= FE_INEXACT;

    __ucrt_except1_write_control(X87ControlWord);
    if (RaiseFlags != 0)
        _set_statfp(Except1StatusMask(RaiseFlags));
    return Result;
}
