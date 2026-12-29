/*
 * PROJECT:     LiberNT RTL
 * LICENSE:     GPL-3.0 (https://spdx.org/licenses/GPL-3.0)
 * PURPOSE:     Interpret LoongArch64 C exception scopes in PE unwind data
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include "lookup.h"

/* Only the prefix shared by Microsoft's LoongArch64 crosscomp.h and palrt.h.
 * The two describe different tails. Keep this private to the scalar dispatcher. */
typedef struct _RTL_LA_DISPATCH_PREFIX
{
    ULONG64 ControlPc;
    ULONG64 ImageBase;
    PRUNTIME_FUNCTION FunctionEntry;
    ULONG64 EstablisherFrame;
    ULONG64 TargetPc;
    PCONTEXT ContextRecord;
    PEXCEPTION_ROUTINE LanguageHandler;
    PVOID HandlerData;
    PUNWIND_HISTORY_TABLE HistoryTable;
} RTL_LA_DISPATCH_PREFIX;

C_ASSERT(FIELD_OFFSET(RTL_LA_DISPATCH_PREFIX, ControlPc) == 0);
C_ASSERT(FIELD_OFFSET(RTL_LA_DISPATCH_PREFIX, ImageBase) == 8);
C_ASSERT(FIELD_OFFSET(RTL_LA_DISPATCH_PREFIX, FunctionEntry) == 16);
C_ASSERT(FIELD_OFFSET(RTL_LA_DISPATCH_PREFIX, EstablisherFrame) == 24);
C_ASSERT(FIELD_OFFSET(RTL_LA_DISPATCH_PREFIX, TargetPc) == 32);
C_ASSERT(FIELD_OFFSET(RTL_LA_DISPATCH_PREFIX, ContextRecord) == 40);
C_ASSERT(FIELD_OFFSET(RTL_LA_DISPATCH_PREFIX, LanguageHandler) == 48);
C_ASSERT(FIELD_OFFSET(RTL_LA_DISPATCH_PREFIX, HandlerData) == 56);
C_ASSERT(FIELD_OFFSET(RTL_LA_DISPATCH_PREFIX, HistoryTable) == 64);

/* LLVM WinException::emitCSpecificHandlerTable emits an image-relative
 * half-open interval, a filter (1 for unconditional) and a landing pad.
 * Never skip an intervening filter or termination handler. */
static inline ULONG_PTR
RtlpLaCatchTarget(const RTL_LA_TABLE *Table,
                  PRUNTIME_FUNCTION Function,
                  const RTL_LA_RECORD *Record,
                  ULONG_PTR Pc)
{
    const ULONG *Data;
    ULONG_PTR End, Offset;
    ULONG Start, Limit, Count;

    ASSERT(Table != NULL);
    ASSERT(Function != NULL);
    ASSERT(Record != NULL);
    ASSERT(Table->Base <= MAXULONG_PTR - Table->Size);
    if (!Record->Handler || (Pc & 3) || Pc < Table->Base || Pc - Table->Base >= Table->Size)
        return 0;
    Start = Function->BeginAddress;
    Limit = Start + 4 * Record->Length;
    Offset = Pc - Table->Base;
    End = Table->Base + Table->Size;
    Data = Record->Handler + 1;
    if ((ULONG_PTR)Data < Table->Base || (ULONG_PTR)Data > End - sizeof(ULONG))
        return 0;
    Count = *Data++;
    if (Count > (End - (ULONG_PTR)Data) / (4 * sizeof(ULONG)))
        return 0;

    for (; Count; --Count, Data += 4)
    {
        ULONG Begin = Data[0], Finish = Data[1], Filter = Data[2], Target = Data[3];

        if (((Begin | Finish) & 3) || Begin < Start || Begin >= Finish || Finish > Limit)
            return 0;
        if (Offset < Begin || Offset >= Finish)
            continue;
        if (Filter != 1 || !Target || (Target & 3) || Target < Start || Target >= Limit)
            return 0;
        return Table->Base + Target;
    }
    return 0;
}

static inline BOOLEAN
RtlpLaDispatchImage(ULONG_PTR Base, RTL_LA_TABLE *Table)
{
    PIMAGE_DOS_HEADER Dos = (PIMAGE_DOS_HEADER)Base;
    PIMAGE_NT_HEADERS Headers;

    /* The native loader validates and maps one read-only header page. */
    if (!Base || (Base & (PAGE_SIZE - 1)) || Base > MAXULONG_PTR - PAGE_SIZE ||
        Dos->e_magic != IMAGE_DOS_SIGNATURE || (ULONG)Dos->e_lfanew > PAGE_SIZE - sizeof(*Headers) ||
        (Dos->e_lfanew & 3))
    {
        return FALSE;
    }
    Headers = (PIMAGE_NT_HEADERS)(Base + Dos->e_lfanew);
    return Headers->Signature == IMAGE_NT_SIGNATURE && RtlpLaOpenImage(Base, Headers, Table);
}
