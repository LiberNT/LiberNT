/*
 * PROJECT:     LiberNT Driver Library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     What the compiler puts into tables for methods that nobody has written
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntddk.h>

extern "C"
DECLSPEC_NORETURN
void
__cxa_pure_virtual(void)
{
    KeBugCheck(KMODE_EXCEPTION_NOT_HANDLED);
}
