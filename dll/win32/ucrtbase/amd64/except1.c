/*
 * PROJECT:     LiberNT CRT library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     amd64 MXCSR translation for the internal _except1 helper
 * COPYRIGHT:   Copyright 2026 LiberNT Contributors
 */

#include <float.h>

double __cdecl __ucrt_except1_core(unsigned long Fpe, int Operation, double Arg,
                                   double Result, unsigned long X87ControlWord,
                                   unsigned long X87Behavior);
unsigned int __ucrt_except1_abstract_control(unsigned long ControlWord);

void __ucrt_except1_write_control(unsigned long X87ControlWord)
{
    _control87(__ucrt_except1_abstract_control(X87ControlWord),
               _MCW_EM | _MCW_RC | _MCW_PC | _MCW_IC);
}

double __cdecl _except1(unsigned long Fpe, int Operation, double Arg, double Result,
                        unsigned long ControlWord, void *Unknown)
{
    unsigned long X87ControlWord = ((ControlWord >> 7) & 0x3f) |
                                   ((ControlWord >> 3) & 0xc00);
    (void)Unknown;
    return __ucrt_except1_core(Fpe, Operation, Arg, Result, X87ControlWord, 0);
}
