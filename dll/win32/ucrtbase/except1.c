/*
 * PROJECT:     LiberNT CRT library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     x87-control-word entry point of the internal _except1 helper
 * COPYRIGHT:   Copyright 2026 LiberNT Contributors
 */

double __cdecl __ucrt_except1_core(unsigned long Fpe, int Operation, double Arg,
                                   double Result, unsigned long X87ControlWord);

double __cdecl _except1(unsigned long Fpe, int Operation, double Arg, double Result,
                        unsigned long ControlWord, void *Unknown)
{
    (void)Unknown;
    return __ucrt_except1_core(Fpe, Operation, Arg, Result, ControlWord);
}
