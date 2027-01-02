/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test for the record that RaiseException makes
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#include <pseh/pseh2.h>

#define RESERVED_CODE_BIT 0x10000000

static EXCEPTION_RECORD Record;

static LONG
Keep(PEXCEPTION_POINTERS Pointers)
{
    Record = *Pointers->ExceptionRecord;
    return EXCEPTION_EXECUTE_HANDLER;
}

static void
Raise(DWORD Code, DWORD Flags, DWORD Count, const ULONG_PTR *Arguments)
{
    memset(&Record, 0xcc, sizeof(Record));
    _SEH2_TRY
    {
        RaiseException(Code, Flags, Count, Arguments);
        ok(0, "RaiseException returned\n");
    }
    _SEH2_EXCEPT(Keep(_SEH2_GetExceptionInformation()))
    {
    }
    _SEH2_END;
    /* Windows 11 on ARM64 clears the bit in a 32-bit process, x64 has not been measured */
    if (sizeof(PVOID) == sizeof(ULONG))
        ok_hex(Record.ExceptionCode & ~RESERVED_CODE_BIT, Code & ~RESERVED_CODE_BIT);
    else
        ok_hex(Record.ExceptionCode, Code);
    ok(Record.ExceptionRecord == NULL, "record %p\n", Record.ExceptionRecord);
}

START_TEST(RaiseExceptionRecord)
{
    static const DWORD Flags[] = { 0, 1, 2, 4, 0x10, 0x80, 0xff, 0x100, ~0u }, Codes[] = { 0, 1, 0xc0000005, 0xf0000000, ~0u };
    static const DWORD Counts[] = { 0, 1, 14, 15, 16, 100, ~0u };
    ULONG_PTR Arguments[EXCEPTION_MAXIMUM_PARAMETERS];
    HMODULE Module;
    ULONG i, k;

    for (i = 0; i < RTL_NUMBER_OF(Arguments); i++)
        Arguments[i] = i + 100;
    for (i = 0; i < RTL_NUMBER_OF(Codes); i++)
        Raise(Codes[i], 0, 0, NULL);

    ok(GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, Record.ExceptionAddress,
                          &Module), "address %p\n", Record.ExceptionAddress);
    ok(Module == GetModuleHandleW(L"kernelbase.dll"), "module %p of address %p\n", Module, Record.ExceptionAddress);

    for (i = 0; i < RTL_NUMBER_OF(Flags); i++)
    {
        Raise(0xe0001234, Flags[i], 1, Arguments);
        ok((Record.ExceptionFlags & 0x7f) == (Flags[i] & EXCEPTION_NONCONTINUABLE), "%lx: flags %lx\n", Flags[i], Record.ExceptionFlags);
    }
    for (i = 0; i < RTL_NUMBER_OF(Counts); i++)
    {
        Raise(0xe0001234, 0, Counts[i], NULL);
        ok_long(Record.NumberParameters, 0);
        Raise(0xe0001234, 0, Counts[i], Arguments);
        ok_long(Record.NumberParameters, min(Counts[i], EXCEPTION_MAXIMUM_PARAMETERS));
        for (k = 0; k < Record.NumberParameters && k < EXCEPTION_MAXIMUM_PARAMETERS; k++)
            ok(Record.ExceptionInformation[k] == Arguments[k], "%lu: argument %lu is %Iu\n",
               Counts[i], k, (size_t)Record.ExceptionInformation[k]);
    }
}
