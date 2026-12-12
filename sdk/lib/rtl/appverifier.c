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

typedef
VOID
(NTAPI *RTLP_APPLICATION_VERIFIER_STOP_ROUTINE)(
    ULONG_PTR Code,
    PCSTR Message,
    PVOID Value1,
    PCSTR Description1,
    PVOID Value2,
    PCSTR Description2,
    PVOID Value3,
    PCSTR Description3,
    PVOID Value4,
    PCSTR Description4);

RTLP_APPLICATION_VERIFIER_STOP_ROUTINE RtlpApplicationVerifierStopRoutine;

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

    if ((NtCurrentPeb()->NtGlobalFlag & (FLG_APPLICATION_VERIFIER | FLG_HEAP_PAGE_ALLOCS)) ==
        FLG_HEAP_PAGE_ALLOCS)
    {
        DbgPrint("**************************************************\n");
        DbgPrint("VERIFIER STOP %08Ix: pid %04Ix:  %s\n",
                 Code, (ULONG_PTR)Teb->ClientId.UniqueProcess, Message);
        DbgPrint("    %p : %s\n", Value1, Description1);
        DbgPrint("    %p : %s\n", Value2, Description2);
        DbgPrint("    %p : %s\n", Value3, Description3);
        DbgPrint("    %p : %s\n", Value4, Description4);
        DbgPrint("**************************************************\n");
        DbgBreakPoint();
        return;
    }

    if (RtlpApplicationVerifierStopRoutine)
    {
        RtlpApplicationVerifierStopRoutine(Code,
                                           Message,
                                           Value1, Description1,
                                           Value2, Description2,
                                           Value3, Description3,
                                           Value4, Description4);
    }
}
