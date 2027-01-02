/*
 * PROJECT:     LiberNT API Tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     AVX is offered to x64 programs only with a thread context that can carry it
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <windows.h>
#include <cpuid.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define ROUNDS 100

typedef DWORD64 (WINAPI *PGET_ENABLED_XSTATE)(VOID);
typedef BOOL (WINAPI *PINITIALIZE_CONTEXT)(PVOID, DWORD, PCONTEXT *, PDWORD);
typedef BOOL (WINAPI *PSET_XSTATE_MASK)(PCONTEXT, DWORD64);
typedef VOID (NTAPI *PRESTORE_CONTEXT)(PCONTEXT, PVOID);

static PSET_XSTATE_MASK SetMask;
static PRESTORE_CONTEXT RestoreContext;
static PCONTEXT Saved;
static volatile LONG Stop, State;
static volatile LONG64 Passes, LowWrong, HighWrong;
static ULONG64 Pattern[20];
static ULONG Checks, Failures;

static void check(BOOL Ok, const char *Text)
{
    Checks++;
    if (!Ok)
    {
        Failures++;
        printf("FAIL: %s\n", Text);
    }
}

static DWORD WINAPI Worker(PVOID Argument)
{
    ULONG64 Now[20];
    ULONG i;

    while (!Stop)
    {
        __asm__ volatile("vmovdqu (%0), %%ymm0\n\t"
                         "vmovdqu 32(%0), %%ymm5\n\t"
                         "vmovdqu 64(%0), %%ymm6\n\t"
                         "vmovdqu 96(%0), %%ymm10\n\t"
                         "vmovdqu 128(%0), %%ymm15\n\t"
                         "movl $20000, %%ecx\n"
                         "1:\n\t"
                         "decl %%ecx\n\t"
                         "jnz 1b\n\t"
                         "vmovdqu %%ymm0, (%1)\n\t"
                         "vmovdqu %%ymm5, 32(%1)\n\t"
                         "vmovdqu %%ymm6, 64(%1)\n\t"
                         "vmovdqu %%ymm10, 96(%1)\n\t"
                         "vmovdqu %%ymm15, 128(%1)\n\t"
                         "vzeroupper"
                         : : "r"(Pattern), "r"(Now)
                         : "rcx", "cc", "memory", "xmm0", "xmm5", "xmm6", "xmm10", "xmm15");

        for (i = 0; i < 20; i++)
        {
            if (Now[i] != Pattern[i])
            {
                if (i & 2)
                    InterlockedIncrement64(&HighWrong);
                else
                    InterlockedIncrement64(&LowWrong);
            }
        }
        Passes++;
    }

    return 0;
}

static void Redirected(void)
{
    __asm__ volatile("vpcmpeqd %%ymm0, %%ymm0, %%ymm0\n\t"
                     "vmovdqa %%ymm0, %%ymm5\n\t"
                     "vmovdqa %%ymm0, %%ymm6\n\t"
                     "vmovdqa %%ymm0, %%ymm10\n\t"
                     "vmovdqa %%ymm0, %%ymm15"
                     : : : "xmm0", "xmm5", "xmm6", "xmm10", "xmm15");
    State = 2;
    RestoreContext(Saved, NULL);
}

static void test_Redirect(BOOL Extended, PINITIALIZE_CONTEXT InitContext)
{
    static CONTEXT Plain;
    ULONG_PTR Base = (ULONG_PTR)Worker;
    CONTEXT Go;
    HANDLE Thread;
    ULONG i, Done = 0, Start;
    DWORD Length = 0;

    Saved = &Plain;
    if (Extended)
    {
        InitContext(NULL, CONTEXT_FULL | CONTEXT_XSTATE, NULL, &Length);
        if (!InitContext(calloc(1, Length), CONTEXT_FULL | CONTEXT_XSTATE, &Saved, &Length))
        {
            check(FALSE, "an extended context can be made");
            return;
        }
    }

    for (i = 0; i < 20; i++)
        Pattern[i] = 0x0101010101010101ULL * (i + 1);

    Thread = CreateThread(NULL, 0, Worker, NULL, 0, NULL);
    Start = GetTickCount();

    while (Done < ROUNDS && GetTickCount() - Start < 15000)
    {
        Sleep(1);
        SuspendThread(Thread);
        if (State != 1)
        {
            if (Extended)
                SetMask(Saved, 4);
            Saved->ContextFlags = CONTEXT_FULL | (Extended ? CONTEXT_XSTATE : 0);
            if (GetThreadContext(Thread, Saved) && Saved->Rip - Base < 0x100)
            {
                Go = *Saved;
                Go.ContextFlags = CONTEXT_FULL;
                Go.Rsp = ((Go.Rsp - 1024) & ~15ULL) - 8;
                Go.Rip = (ULONG_PTR)Redirected;
                State = 1;
                if (SetThreadContext(Thread, &Go))
                    Done++;
            }
        }
        ResumeThread(Thread);
    }

    Sleep(50);
    Stop = 1;
    WaitForSingleObject(Thread, 5000);

    printf("%lu redirections, %lld passes, wrong values: low halves %lld, high halves %lld\n",
           Done, Passes, LowWrong, HighWrong);
    check(Done == ROUNDS, "the thread was redirected every time");
    check(LowWrong == 0, "the low halves of the vector registers survive a redirection");
    check(HighWrong == 0, "the high halves of the vector registers survive a redirection");
}

int main(void)
{
    HMODULE Kernel32 = GetModuleHandleA("kernel32.dll");
    PGET_ENABLED_XSTATE GetEnabled = (PGET_ENABLED_XSTATE)GetProcAddress(Kernel32, "GetEnabledXStateFeatures");
    PINITIALIZE_CONTEXT InitContext = (PINITIALIZE_CONTEXT)GetProcAddress(Kernel32, "InitializeContext");
    unsigned a, b, c, d, Xcr0 = 0, High = 0;
    BOOL Avx, Avx2 = FALSE, OsSave, Carried;

    SetMask = (PSET_XSTATE_MASK)GetProcAddress(Kernel32, "SetXStateFeaturesMask");
    RestoreContext = (PRESTORE_CONTEXT)GetProcAddress(GetModuleHandleA("ntdll.dll"), "RtlRestoreContext");

    __cpuid(1, a, b, c, d);
    Avx = (c >> 28) & 1;
    OsSave = (c >> 27) & 1;
    if (OsSave)
        __asm__ volatile("xgetbv" : "=a"(Xcr0), "=d"(High) : "c"(0));
    __cpuid(0, a, b, c, d);
    if (a >= 7)
    {
        __cpuid_count(7, 0, a, b, c, d);
        Avx2 = (b >> 5) & 1;
    }
    Carried = GetEnabled != NULL && (GetEnabled() & 4) != 0;

    printf("AVX %d, AVX2 %d, OSXSAVE %d, XCR0 %x, context carries AVX %d\n", Avx, Avx2, OsSave, Xcr0, Carried);

    check(IsProcessorFeaturePresent(39) == (Avx && OsSave), "IsProcessorFeaturePresent and CPUID agree on AVX");
    check(IsProcessorFeaturePresent(40) == (Avx2 && OsSave), "IsProcessorFeaturePresent and CPUID agree on AVX2");
    check(!Avx || (Xcr0 & 4), "AVX comes with its state enabled in XCR0");
    check(!(Xcr0 & 4) || Carried, "AVX state enabled in XCR0 can be carried by a thread context");

    if (Avx && (Xcr0 & 4))
        test_Redirect(Carried, InitContext);

    printf("avx_state_parity: %lu checks, %lu failures\n", Checks, Failures);
    return Failures != 0;
}
