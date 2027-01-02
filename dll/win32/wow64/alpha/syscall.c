/*
 * PROJECT:     LiberNT WoW64 layer
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     Alpha64 SEH/syscall helpers for wow64/syscall.c
 */

#include "ntstatus.h"
#define WIN32_NO_STATUS
#include "windef.h"
#include "winbase.h"
#include "winnt.h"
#include "winternl.h"
#include <pseh/pseh2.h>

typedef NTSTATUS (WINAPI *wow64_syscall_thunk_t)(UINT *args);

extern void (WINAPI *pBTCpuSimulate)(void);
extern void WINAPI call_user_exception_dispatcher(EXCEPTION_RECORD32 *rec32, void *ctx32, CONTEXT *ctx);
extern void WINAPI call_raise_user_exception_dispatcher(void);

void WINAPI raise_exception(EXCEPTION_RECORD32 *rec32, void *ctx32,
                            BOOL first_chance, EXCEPTION_RECORD *rec)
{
    CONTEXT ctx;

    RtlCaptureContext(&ctx);
    _SEH2_TRY
    {
        NtRaiseException(rec, &ctx, (BOOLEAN)first_chance);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        call_user_exception_dispatcher(rec32, ctx32, &ctx);
    }
    _SEH2_END;
}

NTSTATUS wow64_syscall(UINT *args, ULONG_PTR thunk)
{
    NTSTATUS status = STATUS_SUCCESS;

    _SEH2_TRY
    {
        status = ((wow64_syscall_thunk_t)thunk)(args);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        status = _SEH2_GetExceptionCode();
        if (status == STATUS_INVALID_HANDLE)
            call_raise_user_exception_dispatcher();
    }
    _SEH2_END;

    return status;
}

static LONG cpu_simulate_filter(EXCEPTION_POINTERS *ptrs)
{
    Wow64PassExceptionToGuest(ptrs);
    return EXCEPTION_EXECUTE_HANDLER;
}

void DECLSPEC_NORETURN cpu_simulate(void)
{
    for (;;)
    {
        _SEH2_TRY
        {
            pBTCpuSimulate();
        }
        _SEH2_EXCEPT(cpu_simulate_filter(_SEH2_GetExceptionInformation()))
        {
        }
        _SEH2_END;
    }
}

__asm__(
    ".text\n\t"
    ".align 4\n\t"
    ".globl wow64_alpha_setjmp\n"
    "wow64_alpha_setjmp:\n\t"
    "stq $9,   0($16)\n\t"
    "stq $10,  8($16)\n\t"
    "stq $11, 16($16)\n\t"
    "stq $12, 24($16)\n\t"
    "stq $13, 32($16)\n\t"
    "stq $14, 40($16)\n\t"
    "stq $15, 48($16)\n\t"
    "stq $26, 56($16)\n\t"
    "stq $29, 64($16)\n\t"
    "stq $30, 72($16)\n\t"
    "stt $f2, 80($16)\n\t"
    "stt $f3, 88($16)\n\t"
    "stt $f4, 96($16)\n\t"
    "stt $f5, 104($16)\n\t"
    "stt $f6, 112($16)\n\t"
    "stt $f7, 120($16)\n\t"
    "stt $f8, 128($16)\n\t"
    "stt $f9, 136($16)\n\t"
    "mov $31, $0\n\t"
    "ret $31, ($26), 1\n\t"
    ".align 4\n\t"
    ".globl wow64_alpha_longjmp\n"
    "wow64_alpha_longjmp:\n\t"
    "cmoveq $17, 1, $17\n\t"
    "mov $17, $0\n\t"
    "ldq $9,   0($16)\n\t"
    "ldq $10,  8($16)\n\t"
    "ldq $11, 16($16)\n\t"
    "ldq $12, 24($16)\n\t"
    "ldq $13, 32($16)\n\t"
    "ldq $14, 40($16)\n\t"
    "ldq $15, 48($16)\n\t"
    "ldq $26, 56($16)\n\t"
    "ldq $29, 64($16)\n\t"
    "ldq $30, 72($16)\n\t"
    "ldt $f2, 80($16)\n\t"
    "ldt $f3, 88($16)\n\t"
    "ldt $f4, 96($16)\n\t"
    "ldt $f5, 104($16)\n\t"
    "ldt $f6, 112($16)\n\t"
    "ldt $f7, 120($16)\n\t"
    "ldt $f8, 128($16)\n\t"
    "ldt $f9, 136($16)\n\t"
    "ret $31, ($26), 1\n\t"
);
