/*
 * PROJECT:     LiberNT Native API tests
 * LICENSE:     GPL-3.0 (https://spdx.org/licenses/GPL-3.0)
 * PURPOSE:     Recover a native caller from the compiler's live LoongArch64 frame
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define WIN32_NO_STATUS
#define NTOS_MODE_USER
#include <windef.h>
#include <ndk/kefuncs.h>
#include <ndk/psfuncs.h>
#include <ndk/rtlfuncs.h>
#include "lookup.h"

BOOLEAN
CheckNativeExceptions(volatile ULONG64 *SharedFrequency)
{
    SID Sid = {SID_REVISION, 0, SECURITY_NT_AUTHORITY};
    ULONG64 Frequency = *SharedFrequency;

    if (!RtlValidSid(&Sid) || RtlValidSid(NULL) || RtlValidSid((PSID)(ULONG_PTR)0x1000))
        return FALSE;
    __try
    {
        *SharedFrequency = 0;
    }
    __except (EXCEPTION_EXECUTE_HANDLER)
    {
        return GetExceptionCode() == (ULONG)STATUS_ACCESS_VIOLATION &&
               Frequency != 0 && *SharedFrequency == Frequency;
    }
    return FALSE;
}

BOOLEAN
CheckNativeContinuation(PCONTEXT Frame)
{
    ULONG_PTR Pc = Frame->Pc;
    ULONG_PTR Sp = Frame->Sp;

    Frame->Pc = MAXULONG_PTR - 3;
    if (NtContinue(Frame, FALSE) != STATUS_ACCESS_VIOLATION)
        return FALSE;
    Frame->Pc = Pc;
    Frame->Sp = Sp + 8;
    if (NtContinue(Frame, FALSE) != STATUS_DATATYPE_MISALIGNMENT)
        return FALSE;
    Frame->Sp = Sp;
    Frame->ContextFlags |= CONTEXT_LSX;
    if (NtContinue(Frame, FALSE) != STATUS_NOT_SUPPORTED)
        return FALSE;
    Frame->ContextFlags = CONTEXT_FULL;
    return NtContinue(NULL, FALSE) == STATUS_ACCESS_VIOLATION;
}

ULONG_PTR
CheckNativeUnwind(PCONTEXT Frame, ULONG_PTR ReturnPc, ULONG_PTR CallerSp)
{
    ULONG_PTR Base = (ULONG_PTR)RtlGetCurrentPeb()->ImageBaseAddress;
    PIMAGE_DOS_HEADER Dos = (PIMAGE_DOS_HEADER)Base;
    PIMAGE_NT_HEADERS Nt = (PIMAGE_NT_HEADERS)(Base + Dos->e_lfanew);
    RTL_LA_TABLE Table;
    RTL_LA_RECORD Record;
    PRUNTIME_FUNCTION Function;
    KNONVOLATILE_CONTEXT_POINTERS Pointers = {0};
    PEXCEPTION_ROUTINE Handler = NULL;
    PVOID Data = Frame;
    ULONG_PTR Control, Low, High, Establisher = 0;
    BOOLEAN MachineFrame = TRUE;
    NTSTATUS Status;

    if (!RtlpLaOpenImage(Base, Nt, &Table))
        return 0;
    RtlCaptureContext(Frame);
    Control = Frame->Pc;
    Low = Frame->Sp;
    High = CallerSp;
    Function = RtlpLaFindFunction(&Table, Control, &Record);
    if (!Function || Record.Handler || Low >= High || RtlpLaFindFunction(&Table, ReturnPc, &Record))
        return 0;
    Status = RtlVirtualUnwind2(0,
                               Base,
                               Control,
                               Function,
                               Frame,
                               &MachineFrame,
                               &Data,
                               &Establisher,
                               &Pointers,
                               &Low,
                               &High,
                               &Handler,
                               0);
    if (!NT_SUCCESS(Status) || MachineFrame || Handler || Data || Establisher != CallerSp ||
        Frame->Sp != CallerSp || Frame->Pc != ReturnPc || Frame->Ra != ReturnPc ||
        !(Frame->ContextFlags & CONTEXT_UNWOUND_TO_CALL) || (ULONG_PTR)Pointers.Ra < Low ||
        (ULONG_PTR)Pointers.Ra > High - sizeof(ULONG64) || *Pointers.Ra != ReturnPc)
    {
        return 0;
    }
    return Control;
}
