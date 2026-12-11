/*
 * PROJECT:         ReactOS Runtime Library
 * LICENSE:         BSD - See COPYING.ARM in the top level directory
 * FILE:            lib/rtl/appverifier.c
 * PURPOSE:         RTL Application Verifier Routines
 * PROGRAMMERS:     Thomas Faber <thomas.faber@reactos.org>
 */

/* INCLUDES *****************************************************************/

#include <rtl.h>
#include <libernt/verifier.h>

#define NDEBUG
#include <debug.h>

#define RTLP_VERIFIER_STOP_MAGIC 0x32725641

/* FUNCTIONS ***************************************************************/

/*
 * @implemented
 */
VOID
NTAPI
RtlApplicationVerifierStop(
    _In_ ULONG_PTR Code,
    _In_ PCSTR Message,
    _In_ PVOID Value1,
    _In_ PCSTR Description1,
    _In_ PVOID Value2,
    _In_ PCSTR Description2,
    _In_ PVOID Value3,
    _In_ PCSTR Description3,
    _In_ PVOID Value4,
    _In_ PCSTR Description4)
{
    PTEB Teb = NtCurrentTeb();
    EXCEPTION_RECORD ExceptionRecord;

    DbgPrint("**************************************************\n");
    DbgPrint("VERIFIER STOP %08Ix: pid %04Ix:  %s\n",
             Code, (ULONG_PTR)Teb->ClientId.UniqueProcess, Message);
    DbgPrint("    %p : %s\n", Value1, Description1);
    DbgPrint("    %p : %s\n", Value2, Description2);
    DbgPrint("    %p : %s\n", Value3, Description3);
    DbgPrint("    %p : %s\n", Value4, Description4);
    DbgPrint("**************************************************\n");

    RtlZeroMemory(&ExceptionRecord, sizeof(ExceptionRecord));
    ExceptionRecord.ExceptionCode = STATUS_VERIFIER_STOP;
    ExceptionRecord.NumberParameters = 6;
    ExceptionRecord.ExceptionInformation[0] = RTLP_VERIFIER_STOP_MAGIC;
    ExceptionRecord.ExceptionInformation[1] = Code;
    ExceptionRecord.ExceptionInformation[2] = (ULONG_PTR)Value1;
    ExceptionRecord.ExceptionInformation[3] = (ULONG_PTR)Value2;
    ExceptionRecord.ExceptionInformation[4] = (ULONG_PTR)Value3;
    ExceptionRecord.ExceptionInformation[5] = (ULONG_PTR)Value4;
    RtlRaiseException(&ExceptionRecord);

    if (!(Code & APPLICATION_VERIFIER_NO_BREAK) && NtCurrentPeb()->BeingDebugged)
        DbgBreakPoint();

    if (!(Code & APPLICATION_VERIFIER_CONTINUABLE_BREAK))
        NtTerminateProcess(NtCurrentProcess(), STATUS_VERIFIER_STOP);
}
