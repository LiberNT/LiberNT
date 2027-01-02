/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for the first register context of a thread
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define UNTOUCHED ((ULONG_PTR)0xCCCCCCCCCCCCCCCCULL)
#define START_PARAMETER ((PVOID)(ULONG_PTR)0x1234)

static VOID (NTAPI *pRtlInitializeContext)(HANDLE, PCONTEXT, PVOID, PTHREAD_START_ROUTINE, PINITIAL_TEB);

static DWORD WINAPI StartRoutine(PVOID Parameter)
{
    return PtrToUlong(Parameter);
}

static VOID CheckContext(HANDLE Process, BOOLEAN StackWritten)
{
    DECLSPEC_ALIGN(16) ULONG_PTR Stack[16];
    CONTEXT Context;
    ULONG i;

    RtlFillMemory(Stack, sizeof(Stack), 0xCC);
    RtlFillMemory(&Context, sizeof(Context), 0xCC);
    pRtlInitializeContext(Process, &Context, START_PARAMETER, StartRoutine, (PINITIAL_TEB)&Stack[_countof(Stack)]);

    ok_hex(Context.ContextFlags, CONTEXT_FULL);
    ok_hex(Context.EFlags, 0x200);
#ifdef _M_AMD64
    ok_ptr((PVOID)Context.Rip, StartRoutine);
    ok_ptr((PVOID)Context.Rsp, &Stack[_countof(Stack)]);
    ok_ptr((PVOID)Context.Rcx, START_PARAMETER);
    ok_eq_hex64(Context.Rax, 0);
    ok_eq_hex64(Context.Rbx, 1);
    ok_eq_hex64(Context.Rdx, UNTOUCHED);
    ok_eq_hex64(Context.Rbp, 0);
    ok_eq_hex64(Context.Rsi, 4);
    ok_eq_hex64(Context.Rdi, 5);
    ok_eq_hex64(Context.R8, 8);
    ok_eq_hex64(Context.R9, 0xF0E0D0C0A0908070ULL);
    for (i = 10; i < 16; i++)
        ok_eq_hex64((&Context.R8)[i - 8], i);
    ok_hex(Context.MxCsr, 0x1F80);
    ok_hex(Context.FltSave.MxCsr, 0x1F80);
    ok_hex(Context.FltSave.ControlWord, 0x27F);
    ok_eq_hex64(Context.Xmm0.Low, 0);
    ok_eq_hex64(Context.Xmm15.High, 0);
    ok_hex(Context.SegCs, LOWORD(UNTOUCHED));
    ok_hex(Context.SegSs, LOWORD(UNTOUCHED));
    ok_eq_hex64(Context.Dr7, UNTOUCHED);
    ok_eq_hex64(Context.P1Home, UNTOUCHED);
    StackWritten = FALSE;
#else
    ok_ptr((PVOID)Context.Eip, StartRoutine);
    ok_ptr((PVOID)Context.Esp, &Stack[_countof(Stack) - 2]);
    ok_hex(Context.Eax, 0);
    ok_hex(Context.Ebx, 1);
    ok_hex(Context.Ecx, 2);
    ok_hex(Context.Edx, 3);
    ok_hex(Context.Esi, 4);
    ok_hex(Context.Edi, 5);
    ok_hex(Context.Ebp, 0);
    ok_hex(Context.SegCs, 0x18);
    ok_hex(Context.SegDs, 0x20);
    ok_hex(Context.SegEs, 0x20);
    ok_hex(Context.SegSs, 0x20);
    ok_hex(Context.SegFs, 0x38);
    ok_hex(Context.SegGs, 0);
    ok_hex(Context.Dr7, UNTOUCHED);
    ok_hex(Context.FloatSave.ControlWord, UNTOUCHED);
#endif

    for (i = 0; i < _countof(Stack) - 1; i++)
    {
        if (Stack[i] != UNTOUCHED)
            break;
    }
    ok(i == _countof(Stack) - 1, "The stack changed at %lu\n", i);
    ok_ptr((PVOID)Stack[i], StackWritten ? START_PARAMETER : (PVOID)UNTOUCHED);
}

START_TEST(RtlInitializeContext)
{
    pRtlInitializeContext = (PVOID)GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "RtlInitializeContext");
    if (pRtlInitializeContext == NULL)
    {
        skip("RtlInitializeContext is not exported\n");
        return;
    }

    CheckContext(NtCurrentProcess(), TRUE);
    CheckContext(NULL, FALSE);
}
