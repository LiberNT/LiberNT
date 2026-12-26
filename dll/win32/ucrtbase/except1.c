/*
 * PROJECT:     LiberNT CRT library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     x87-control-word entry point of the internal _except1 helper
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

double __cdecl __ucrt_except1_core(unsigned long Fpe, int Operation, double Arg,
                                   double Result, unsigned long X87ControlWord,
                                   unsigned long X87Behavior);

/* Measured on Windows 11 WoW64: the x87 _except1 restore writes only the x87
 * control word and leaves MXCSR untouched, so a non-nearest rounding mode or a
 * differing exception mask shows up afterwards as an x87/SSE mismatch in the
 * composed _controlfp/_control87 readback.  The public control functions write
 * both units, so the restore programs the x87 control word directly. */
void __ucrt_except1_write_control(unsigned long X87ControlWord)
{
    unsigned short Current, Merged;

#ifdef _MSC_VER
    __asm { fstcw Current }
#else
    __asm__ __volatile__( "fstcw %0" : "=m" (Current) );
#endif
    Merged = (unsigned short)((Current & ~0x1f3f) |
                              ((unsigned int)X87ControlWord & 0x1f3f));
#ifdef _MSC_VER
    __asm { fldcw Merged }
#else
    __asm__ __volatile__( "fldcw %0" : : "m" (Merged) );
#endif
}

double __cdecl _except1(unsigned long Fpe, int Operation, double Arg, double Result,
                        unsigned long ControlWord, void *Unknown)
{
    (void)Unknown;
    return __ucrt_except1_core(Fpe, Operation, Arg, Result, ControlWord, 1);
}
