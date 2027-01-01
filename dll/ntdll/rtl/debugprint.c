/*
 * PROJECT:     LiberNT NT User-Mode DLL
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Delivers the debug messages of a process
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntdll.h>
#include <ndk/kdtypes.h>

#define NDEBUG
#include <debug.h>

NTSTATUS
NTAPI
RtlpPrintDebugMessage(
    _In_z_ PCCH Prefix,
    _In_ ULONG ComponentId,
    _In_ ULONG Level,
    _In_z_ PCCH Format,
    _In_ va_list Arguments,
    _In_ BOOLEAN BreakOnControlC);

ULONG
NTAPI
DebugService(
    _In_ ULONG Service,
    _In_ PVOID Argument1,
    _In_ PVOID Argument2,
    _In_ PVOID Argument3,
    _In_ PVOID Argument4);

BOOLEAN
NTAPI
RtlpDebugPrintWanted(VOID)
{
    PPEB Peb = NtCurrentPeb();

    /* A message printed while another one is delivered is dropped */
    if (NtCurrentTeb()->InDebugPrint)
        return FALSE;

    /* Without a debugger only a vectored handler can see the exception of a message */
    return Peb->BeingDebugged || Peb->ProcessUsingVEH || (SharedUserData->KdDebuggerEnabled & 1);
}

NTSTATUS
NTAPI
RtlpDebugPrint(
    _In_ PSTRING DebugString,
    _In_ ULONG ComponentId,
    _In_ ULONG Level)
{
    EXCEPTION_RECORD ExceptionRecord;
    PTEB Teb = NtCurrentTeb();

    ASSERT(DebugString->Buffer[DebugString->Length] == ANSI_NULL);

    if (!NtCurrentPeb()->BeingDebugged && (SharedUserData->KdDebuggerEnabled & 1))
    {
        return DebugService(BREAKPOINT_PRINT,
                            DebugString->Buffer,
                            (PVOID)(ULONG_PTR)DebugString->Length,
                            (PVOID)(ULONG_PTR)ComponentId,
                            (PVOID)(ULONG_PTR)Level);
    }

    RtlZeroMemory(&ExceptionRecord, sizeof(ExceptionRecord));
    ExceptionRecord.ExceptionCode = DBG_PRINTEXCEPTION_C;
    ExceptionRecord.NumberParameters = 2;
    ExceptionRecord.ExceptionInformation[0] = DebugString->Length + 1;
    ExceptionRecord.ExceptionInformation[1] = (ULONG_PTR)DebugString->Buffer;

    ASSERT(!Teb->InDebugPrint);
    Teb->InDebugPrint = TRUE;
    _SEH2_TRY
    {
        RtlRaiseException(&ExceptionRecord);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
    }
    _SEH2_END;
    Teb->InDebugPrint = FALSE;

    return STATUS_SUCCESS;
}

ULONG
NTAPI
ChpeVDbgPrintReturnControlC(
    _In_z_ PCCH Format,
    _In_ va_list Arguments)
{
    return RtlpPrintDebugMessage("", MAXULONG, DPFLTR_ERROR_LEVEL, Format, Arguments, FALSE);
}
