/*
 * PROJECT:     LiberNT RTL
 * LICENSE:     GPL-3.0 (https://spdx.org/licenses/GPL-3.0)
 * PURPOSE:     Enter same-frame LoongArch64 C exception handlers
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <rtl.h>
#include "dispatch.h"

EXCEPTION_DISPOSITION
NTAPI
__C_specific_handler(PEXCEPTION_RECORD Exception, PVOID Frame, PCONTEXT Context, PVOID DispatcherContext)
{
    const RTL_LA_DISPATCH_PREFIX *Dispatcher = DispatcherContext;
    RTL_LA_TABLE Table;
    RTL_LA_RECORD Record;
    PRUNTIME_FUNCTION Function;
    ULONG_PTR Target;
    CONTEXT Resume;

    ASSERT(Exception != NULL);
    ASSERT(Dispatcher != NULL);
    ASSERT(Context != NULL);
    if (Exception->ExceptionFlags || Dispatcher->ControlPc != Context->Pc ||
        Dispatcher->EstablisherFrame != (ULONG_PTR)Frame ||
        !RtlpLaDispatchImage(Dispatcher->ImageBase, &Table))
    {
        return ExceptionContinueSearch;
    }
    Function = RtlpLaFindFunction(&Table, Context->Pc, &Record);
    if (!Function || Function != Dispatcher->FunctionEntry || !Record.Handler ||
        Dispatcher->HandlerData != Record.Handler + 1 ||
        Dispatcher->LanguageHandler != (PEXCEPTION_ROUTINE)(Table.Base + *Record.Handler))
    {
        return ExceptionContinueSearch;
    }
    Target = RtlpLaCatchTarget(&Table, Function, &Record, Context->Pc);
    if (Target)
    {
        /* LLVM's landing pad uses the original frame and reads the code in A0. */
        Resume = *Context;
        Resume.Pc = Target;
        Resume.A0 = (LONG64)(NTSTATUS)Exception->ExceptionCode;
        ZwContinue(&Resume, FALSE);
    }
    return ExceptionContinueSearch;
}
