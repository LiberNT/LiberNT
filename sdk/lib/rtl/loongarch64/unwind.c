/*
 * PROJECT:     LiberNT RTL
 * LICENSE:     GPL-3.0 (https://spdx.org/licenses/GPL-3.0)
 * PURPOSE:     Unwind scalar LoongArch64 frames described by unpacked PE records
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <rtl.h>
#include "lookup.h"

typedef struct _RTL_LA_SCOPE
{
    const UCHAR *Codes;
    const UCHAR *End;
    ULONG Skip;
    PEXCEPTION_ROUTINE Handler;
    PVOID Data;
} RTL_LA_SCOPE;

typedef struct _RTL_LA_SAVED
{
    PULONG64 Address;
    ULONG64 Value;
} RTL_LA_SAVED;

static const ULONG *
RtlpLaFunctionRecord(ULONG64 ImageBase, PRUNTIME_FUNCTION Function)
{
    ULONG Rva;

    ASSERT(Function != NULL);
    Rva = Function->UnwindData;
    if (!Rva || ((ImageBase | Rva | Function->BeginAddress) & 3) ||
        ImageBase > MAXULONG_PTR - Rva)
    {
        return NULL;
    }
    return (const ULONG *)(ImageBase + Rva);
}

ULONG64
RtlpGetFunctionEndAddress(ULONG64 ImageBase, PRUNTIME_FUNCTION FunctionEntry)
{
    const ULONG *Record = RtlpLaFunctionRecord(ImageBase, FunctionEntry);
    ULONG Instructions = Record ? RtlpLaFunctionLength(*Record) : 0;

    return FunctionEntry->BeginAddress + (ULONG64)Instructions * 4;
}

static ULONG
RtlpLaReadCode(const UCHAR *Codes, const UCHAR *End, PUCHAR Instruction)
{
    UCHAR Code;
    ULONG Length, Index;

    if (Codes >= End)
        return 0;
    Code = *Codes;
    if (Code <= 0x1f || Code == 0xe1 || Code == 0xe3 || Code == 0xe4)
        Length = 1;
    else if (Code >= 0xc0 && Code <= 0xc7)
        Length = 2;
    else if (Code == 0xd0 || Code == 0xdc || Code == 0xe2)
        Length = 3;
    else if (Code == 0xe0)
        Length = 4;
    else
        return 0;
    if ((ULONG_PTR)(End - Codes) < Length)
        return 0;
    Instruction[0] = Code;
    for (Index = 1; Index < Length; ++Index)
        Instruction[Index] = Codes[Index];
    if (Code == 0xd0 && Instruction[1] && (Instruction[1] < 21 || Instruction[1] > 30))
        return 0;
    if ((Code == 0xdc && Instruction[1] >= 128) || (Code == 0xe2 && Instruction[1] >= 32))
        return 0;
    return Length;
}

static BOOLEAN
RtlpLaCountCodes(const UCHAR *Codes, ULONG Bytes, PULONG Count)
{
    UCHAR Instruction[4];
    const UCHAR *End = Codes + Bytes;
    ULONG Length;

    *Count = 0;
    while ((Length = RtlpLaReadCode(Codes, End, Instruction)) != 0)
    {
        if (Instruction[0] == 0xe4)
            return TRUE;
        ++*Count;
        Codes += Length;
    }
    return FALSE;
}

static NTSTATUS
RtlpLaSelectScope(ULONG_PTR ImageBase,
                  ULONG_PTR ControlPc,
                  PRUNTIME_FUNCTION Function,
                  RTL_LA_SCOPE *Scope)
{
    RTL_LA_RECORD Record;
    const UCHAR *Codes;
    ULONG Length, Position, Bytes, Index, Count, Start = 0, CodeIndex;
    ULONG_PTR Available = MAXULONG_PTR - ImageBase;

    ASSERT(Function != NULL);
    ASSERT(Scope != NULL);
    if ((ControlPc & 3) || ControlPc < ImageBase || ControlPc - ImageBase > MAXULONG ||
        ControlPc - ImageBase < Function->BeginAddress ||
        !RtlpLaReadRecord(ImageBase, Available > MAXULONG ? MAXULONG : (ULONG)Available, Function, &Record))
    {
        return STATUS_BAD_FUNCTION_TABLE;
    }

    Length = Record.Length;
    Position = (ULONG)(ControlPc - ImageBase - Function->BeginAddress) / 4;
    if (Position >= Length)
        return STATUS_BAD_FUNCTION_TABLE;

    Bytes = Record.Bytes;
    Codes = Record.Codes;
    if (!RtlpLaCountCodes(Codes, Bytes, &Count) || Count > Length)
        return STATUS_BAD_FUNCTION_TABLE;
    Scope->Codes = Codes;
    Scope->End = Codes + Bytes;
    if (Position < Count)
    {
        Scope->Skip = Count - Position;
        return STATUS_SUCCESS;
    }

    for (Index = 0; Index < (Record.Single ? 1 : Record.Epilogues); ++Index)
    {
        if (Record.Single)
        {
            CodeIndex = Record.Epilogues;
        }
        else
        {
            Start = Record.Scopes[Index] & 0x3ffff;
            if (Start >= Length)
                return STATUS_BAD_FUNCTION_TABLE;
            if (Start > Position)
                break;
            CodeIndex = Record.Scopes[Index] >> 22;
        }
        if (CodeIndex >= Bytes ||
            !RtlpLaCountCodes(Codes + CodeIndex, Bytes - CodeIndex, &Count) || Count >= Length)
        {
            return STATUS_BAD_FUNCTION_TABLE;
        }
        if (Record.Single)
            Start = Length - Count - 1;
        if (Start >= Length - Count)
            return STATUS_BAD_FUNCTION_TABLE;
        if (Position >= Start && Position - Start <= Count)
        {
            Scope->Codes = Codes + CodeIndex;
            Scope->Skip = Position - Start;
            return STATUS_SUCCESS;
        }
    }

    if (Record.Handler)
    {
        Scope->Handler = (PEXCEPTION_ROUTINE)(ImageBase + *Record.Handler);
        Scope->Data = (PVOID)(Record.Handler + 1);
    }
    return STATUS_SUCCESS;
}

static NTSTATUS
RtlpLaRestoreFrame(const RTL_LA_SCOPE *Scope,
                   PCONTEXT Context,
                   PKNONVOLATILE_CONTEXT_POINTERS Pointers,
                   ULONG_PTR Low,
                   ULONG_PTR High)
{
    RTL_LA_SAVED Saved[19] = {0};
    ULONG_PTR Sp = Context->Sp, Fp = Context->Fp;
    const UCHAR *Cursor = Scope->Codes;
    ULONG Skip = Scope->Skip;
    ULONG Offset, Index, Length;
    UCHAR Code, Codes[4];

    C_ASSERT(sizeof(*Pointers) == sizeof(PULONG64) * RTL_NUMBER_OF(Saved));
    C_ASSERT(FIELD_OFFSET(KNONVOLATILE_CONTEXT_POINTERS, Fp) == 9 * sizeof(PULONG64));
    C_ASSERT(FIELD_OFFSET(KNONVOLATILE_CONTEXT_POINTERS, Ra) == 10 * sizeof(PULONG64));
    C_ASSERT(FIELD_OFFSET(KNONVOLATILE_CONTEXT_POINTERS, F24) == 11 * sizeof(PULONG64));
    C_ASSERT(FIELD_OFFSET(CONTEXT, S8) == FIELD_OFFSET(CONTEXT, S0) + 8 * sizeof(ULONG64));
    ASSERT(Sp >= Low);
    ASSERT(Sp <= High);
    while (Cursor)
    {
        Length = RtlpLaReadCode(Cursor, Scope->End, Codes);
        if (!Length)
            return STATUS_BAD_FUNCTION_TABLE;
        Code = Codes[0];
        if (Code == 0xe4)
            break;
        if (Skip)
        {
            --Skip;
        }
        else if (Code == 0xd0 || Code == 0xdc)
        {
            if (Code == 0xd0)
            {
                Index = Codes[1] == 0 ? 10 : Codes[1] == 21 ? 9 : Codes[1] - 22;
                Offset = Codes[2] * 8;
            }
            else
            {
                Index = 11 + (Codes[1] >> 4);
                Offset = (((Codes[1] & 15) << 8) | Codes[2]) * 8;
            }
            ASSERT(Index < RTL_NUMBER_OF(Saved));
            if ((Sp & 7) || !Sp || High - Sp < Offset + sizeof(ULONG64))
                return STATUS_BAD_STACK;
            Saved[Index].Address = (PULONG64)(Sp + Offset);
            Saved[Index].Value = *Saved[Index].Address;
            if (Index == 9)
                Fp = Saved[Index].Value;
        }
        else if (Code == 0xe1 || Code == 0xe2)
        {
            Offset = Code == 0xe1 ? 0 : ((Codes[1] << 8) | Codes[2]) * 8;
            if (Fp < Offset || Fp - Offset < Low || Fp - Offset > High)
                return STATUS_BAD_STACK;
            Sp = Fp - Offset;
        }
        else if (Code != 0xe3)
        {
            if (Code == 0xe0)
                Offset = (Codes[1] << 16) | (Codes[2] << 8) | Codes[3];
            else if (Code >= 0xc0)
                Offset = ((Code & 7) << 8) | Codes[1];
            else
                Offset = Code;
            if (High - Sp < (ULONG_PTR)Offset * 16)
                return STATUS_BAD_STACK;
            Sp += (ULONG_PTR)Offset * 16;
        }
        Cursor += Length;
    }
    if (Skip)
        return STATUS_BAD_FUNCTION_TABLE;
    for (Index = 0; Index < RTL_NUMBER_OF(Saved); ++Index)
    {
        if (!Saved[Index].Address)
            continue;
        if (Index < 9)
        {
            Offset = FIELD_OFFSET(CONTEXT, S0) + Index * sizeof(ULONG64);
            *(PULONG64)((PUCHAR)Context + Offset) = Saved[Index].Value;
        }
        else if (Index == 9)
            Context->Fp = Saved[Index].Value;
        else if (Index == 10)
            Context->Ra = Saved[Index].Value;
        else
            Context->F[24 + Index - 11] = Saved[Index].Value;
        if (Pointers)
            *(PULONG64 *)((PUCHAR)Pointers + Index * sizeof(PULONG64)) = Saved[Index].Address;
    }
    Context->Sp = Sp;
    Context->Pc = Context->Ra;
    Context->ContextFlags |= CONTEXT_UNWOUND_TO_CALL;
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
RtlVirtualUnwind2(ULONG HandlerType,
                  ULONG_PTR ImageBase,
                  ULONG_PTR ControlPc,
                  PRUNTIME_FUNCTION FunctionEntry,
                  PCONTEXT Context,
                  PBOOLEAN MachineFrameUnwound,
                  PVOID *HandlerData,
                  PULONG_PTR EstablisherFrame,
                  PKNONVOLATILE_CONTEXT_POINTERS ContextPointers,
                  PULONG_PTR LowLimit,
                  PULONG_PTR HighLimit,
                  PEXCEPTION_ROUTINE *HandlerRoutine,
                  ULONG UnwindFlags)
{
    RTL_LA_SCOPE Scope = {0};
    ULONG_PTR Low = LowLimit ? *LowLimit : 0;
    ULONG_PTR High = HighLimit ? *HighLimit : MAXULONG_PTR;
    NTSTATUS Status;

    UNREFERENCED_PARAMETER(HandlerType);
    if (!Context || UnwindFlags)
        return STATUS_INVALID_PARAMETER;
    if (Context->Sp < Low || Context->Sp > High)
        return STATUS_BAD_STACK;
    if (Context->ContextFlags & (CONTEXT_LSX | CONTEXT_LASX))
        return STATUS_NOT_SUPPORTED;
    if (FunctionEntry)
    {
        Status = RtlpLaSelectScope(ImageBase, ControlPc, FunctionEntry, &Scope);
        if (!NT_SUCCESS(Status))
            return Status;
    }
    Status = RtlpLaRestoreFrame(&Scope,
                                Context,
                                ContextPointers,
                                Low,
                                High);
    if (!NT_SUCCESS(Status))
        return Status;
    if (MachineFrameUnwound)
        *MachineFrameUnwound = FALSE;
    if (HandlerData)
        *HandlerData = Scope.Data;
    if (EstablisherFrame)
        *EstablisherFrame = Context->Sp;
    if (HandlerRoutine)
        *HandlerRoutine = Scope.Handler;
    return STATUS_SUCCESS;
}

PEXCEPTION_ROUTINE
NTAPI
RtlVirtualUnwind(ULONG HandlerType,
                 ULONG64 ImageBase,
                 ULONG64 ControlPc,
                 PRUNTIME_FUNCTION FunctionEntry,
                 PCONTEXT Context,
                 PVOID *HandlerData,
                 PULONG64 EstablisherFrame,
                 PKNONVOLATILE_CONTEXT_POINTERS ContextPointers)
{
    PEXCEPTION_ROUTINE Handler = NULL;

    if (!NT_SUCCESS(RtlVirtualUnwind2(HandlerType,
                                     ImageBase,
                                     ControlPc,
                                     FunctionEntry,
                                     Context,
                                     NULL,
                                     HandlerData,
                                     EstablisherFrame,
                                     ContextPointers,
                                     NULL,
                                     NULL,
                                     &Handler,
                                     0)))
    {
        return NULL;
    }
    return Handler;
}
