/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Call exported functions with known values in all nonvolatile registers of x64
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#define MAX_ARGUMENTS 17
#define UNUSED_ARGUMENT 0xDEADBEEFDEADBEEF

#define PTR(Value) ((ULONG_PTR)(Value))
#define LONG_ARGUMENT(Value) (0xCCCCCCCC00000000 | (ULONG)(Value))
#define BYTE_ARGUMENT(Value) (0xCCCCCCCCCCCCCC00 | (UCHAR)(Value))
#define DIRECT_CALL_FUNCTION(Module, Name, ...) \
    DirectCall(Module, Name, (const ULONG_PTR[]){ __VA_ARGS__ }, \
               sizeof((const ULONG_PTR[]){ __VA_ARGS__ }) / sizeof(ULONG_PTR))

typedef struct DECLSPEC_ALIGN(16) _DIRECT_CALL
{
    PVOID Function;
    ULONG_PTR Arguments[MAX_ARGUMENTS];
    M128A Vectors[10];
    ULONG64 Registers[8];
} DIRECT_CALL;

C_ASSERT(FIELD_OFFSET(DIRECT_CALL, Arguments) == 8);
C_ASSERT(FIELD_OFFSET(DIRECT_CALL, Vectors) == 144);
C_ASSERT(FIELD_OFFSET(DIRECT_CALL, Registers) == 304);

ULONG CallWithRegisters(_Inout_ DIRECT_CALL *Call);

static ULONG
DirectCall(
    _In_ PCWSTR Module,
    _In_ PCSTR Name,
    _In_reads_(Count) const ULONG_PTR *Arguments,
    _In_ ULONG Count)
{
    DIRECT_CALL Call, Before;
    HMODULE Library;
    ULONG Result, i;

    Library = LoadLibraryW(Module);
    Call.Function = Library ? GetProcAddress(Library, Name) : NULL;
    ok(Call.Function != NULL, "%s is not exported\n", Name);
    if (!Call.Function)
    {
        if (Library)
            FreeLibrary(Library);
        return ERROR_PROC_NOT_FOUND;
    }
    for (i = 0; i < MAX_ARGUMENTS; i++)
        Call.Arguments[i] = i < Count ? Arguments[i] : UNUSED_ARGUMENT;
    for (i = 0; i < RTL_NUMBER_OF(Call.Vectors); i++)
    {
        Call.Vectors[i].Low = 0x1111111111111111ULL * (i + 1);
        Call.Vectors[i].High = ~Call.Vectors[i].Low;
    }
    for (i = 0; i < RTL_NUMBER_OF(Call.Registers); i++)
        Call.Registers[i] = 0x0123456789ABCDEFULL + i;
    Before = Call;
    Result = CallWithRegisters(&Call);
    FreeLibrary(Library);
    for (i = 0; i < RTL_NUMBER_OF(Call.Vectors); i++)
    {
        ok(Call.Vectors[i].Low == Before.Vectors[i].Low && Call.Vectors[i].High == Before.Vectors[i].High,
           "%s changed xmm%lu to %I64x:%I64x\n", Name, i + 6, Call.Vectors[i].High, Call.Vectors[i].Low);
    }
    for (i = 0; i < RTL_NUMBER_OF(Call.Registers); i++)
        ok(Call.Registers[i] == Before.Registers[i], "%s changed register %lu to %I64x\n", Name, i, Call.Registers[i]);
    return Result;
}
