/*
 * PROJECT:     LiberNT NT Library
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     LoongArch64 function table lookup and user unwind transfers
 * COPYRIGHT:   Copyright 2026 Zhou Ji Yang <yinglanxing@gmail.com>
 */

#include <ntdll.h>
#include <rtlsupportapi.h>

PRUNTIME_FUNCTION
NTAPI
RtlpLookupDynamicFunctionEntry(
    _In_ DWORD64 ControlPc,
    _Out_ PDWORD64 ImageBase,
    _In_opt_ PUNWIND_HISTORY_TABLE HistoryTable);

PRUNTIME_FUNCTION
NTAPI
RtlLookupFunctionTable(
    _In_ DWORD64 ControlPc,
    _Out_ PDWORD64 ImageBase,
    _Out_ PULONG Length)
{
    PVOID Base;
    PIMAGE_NT_HEADERS Headers;
    PRUNTIME_FUNCTION Table;
    ULONG Size;

    *Length = 0;
    if (!RtlPcToFileHeader((PVOID)ControlPc, &Base))
        return NULL;
    *ImageBase = (ULONG_PTR)Base;
    Headers = RtlImageNtHeader(Base);
    if (!Headers || Headers->FileHeader.Machine != IMAGE_FILE_MACHINE_LOONGARCH64)
        return NULL;
    Table = RtlImageDirectoryEntryToData(Base, TRUE, IMAGE_DIRECTORY_ENTRY_EXCEPTION, &Size);
    if (!Table || Size % sizeof(*Table) || Size > Headers->OptionalHeader.SizeOfImage ||
        (ULONG_PTR)Table - *ImageBase > Headers->OptionalHeader.SizeOfImage - Size)
        return NULL;
    *Length = Size;
    return Table;
}

PRUNTIME_FUNCTION
NTAPI
RtlLookupFunctionEntry(
    _In_ DWORD64 ControlPc,
    _Out_ PDWORD64 ImageBase,
    _Inout_opt_ PUNWIND_HISTORY_TABLE HistoryTable)
{
    PRUNTIME_FUNCTION Table;
    ULONG Length, Low = 0, High, Mid;

    Table = RtlLookupFunctionTable(ControlPc, ImageBase, &Length);
    High = Length / sizeof(*Table);
    while (Low < High)
    {
        Mid = Low + (High - Low) / 2;
        if (ControlPc - *ImageBase < Table[Mid].BeginAddress)
            High = Mid;
        else if (ControlPc - *ImageBase >= Table[Mid].EndAddress)
            Low = Mid + 1;
        else
            return &Table[Mid];
    }
    return RtlpLookupDynamicFunctionEntry(ControlPc, ImageBase, HistoryTable);
}

VOID
NTAPI
RtlUnwindEx(
    _In_opt_ PVOID TargetFrame,
    _In_opt_ PVOID TargetIp,
    _In_opt_ PEXCEPTION_RECORD ExceptionRecord,
    _In_ PVOID ReturnValue,
    _Out_ PCONTEXT ContextRecord,
    _In_opt_ PUNWIND_HISTORY_TABLE HistoryTable)
{
    EXCEPTION_RECORD LocalRecord = {0};

    UNREFERENCED_PARAMETER(HistoryTable);
    RtlCaptureContext(ContextRecord);
    if (!ExceptionRecord)
    {
        LocalRecord.ExceptionCode = STATUS_UNWIND;
        LocalRecord.ExceptionAddress = (PVOID)ContextRecord->Pc;
        ExceptionRecord = &LocalRecord;
    }
    ExceptionRecord->ExceptionFlags |= EXCEPTION_UNWINDING;
    ContextRecord->A0 = (ULONG_PTR)ReturnValue;
    if (ExceptionRecord->ExceptionCode == STATUS_LONGJUMP)
        RtlRestoreContext(ContextRecord, ExceptionRecord);
    if (!TargetFrame)
    {
        ExceptionRecord->ExceptionFlags |= EXCEPTION_EXIT_UNWIND;
        RtlRaiseStatus(NtRaiseException(ExceptionRecord, ContextRecord, FALSE));
    }
    if ((ULONG_PTR)TargetFrame < ContextRecord->Sp ||
        (ULONG_PTR)TargetFrame >= (ULONG_PTR)NtCurrentTeb()->NtTib.StackBase ||
        ((ULONG_PTR)TargetFrame & 15) || !TargetIp)
        RtlRaiseStatus(STATUS_INVALID_UNWIND_TARGET);
    /* TODO: Restore nonvolatile registers for target frames once LoongArch64 PE unwind records are defined. */
    RtlRaiseStatus(STATUS_NOT_SUPPORTED);
}

VOID
NTAPI
RtlUnwind(
    _In_opt_ PVOID TargetFrame,
    _In_opt_ PVOID TargetIp,
    _In_opt_ PEXCEPTION_RECORD ExceptionRecord,
    _In_ PVOID ReturnValue)
{
    CONTEXT Context;

    RtlUnwindEx(TargetFrame, TargetIp, ExceptionRecord, ReturnValue, &Context, NULL);
}
