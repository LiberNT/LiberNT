/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests the floating-point state that SwitchToFiber switches
 * COPYRIGHT:   Copyright 2026 Anton Gerber <cagerber@gmail.com>
 */

#include "precomp.h"

#if defined(_M_IX86) || defined(_M_AMD64)

#include <xmmintrin.h>

#define CW_MASK 0x1f3f

#if defined(__GNUC__) && defined(_M_IX86)
#define SSE_TARGET __attribute__((__target__("sse")))
#else
#define SSE_TARGET
#endif

typedef struct _FP_STATE
{
    USHORT ControlWord;
    ULONG Mxcsr;
} FP_STATE;

typedef struct _FIBER_CASE
{
    DWORD ThreadFlags;
    DWORD FiberFlags;
    FP_STATE InFiber;
    FP_STATE Back;
} FIBER_CASE;

static LPVOID g_MainFiber;
static FP_STATE g_InFiber;

static USHORT
GetControlWord(VOID)
{
    USHORT ControlWord;
#if defined(_MSC_VER) && !defined(__clang__)
    __asm fnstcw ControlWord;
#else
    __asm__ __volatile__("fnstcw %0" : "=m"(ControlWord));
#endif
    return ControlWord & CW_MASK;
}

static VOID
SetControlWord(USHORT ControlWord)
{
#if defined(_MSC_VER) && !defined(__clang__)
    __asm fldcw ControlWord;
#else
    __asm__ __volatile__("fldcw %0" : : "m"(ControlWord));
#endif
}

static VOID
SSE_TARGET
GetState(FP_STATE *State)
{
    State->ControlWord = GetControlWord();
    State->Mxcsr = _mm_getcsr();
}

static VOID CALLBACK
SSE_TARGET
FiberProc(LPVOID Parameter)
{
    GetState(&g_InFiber);
    SetControlWord(0x0e7f);
    _mm_setcsr(0x7f80);
    SwitchToFiber(g_MainFiber);
}

static DWORD WINAPI
SSE_TARGET
CaseThread(LPVOID Parameter)
{
    const FIBER_CASE *Case = Parameter;
    FP_STATE Back;
    LPVOID Fiber;

    SetControlWord(0x0a7f);
    _mm_setcsr(0x5f80);

    g_MainFiber = ConvertThreadToFiberEx(NULL, Case->ThreadFlags);
    ok(g_MainFiber != NULL, "ConvertThreadToFiberEx failed with %lu\n", GetLastError());
    if (!g_MainFiber)
        return 0;

    Fiber = CreateFiberEx(0, 0, Case->FiberFlags, FiberProc, NULL);
    ok(Fiber != NULL, "CreateFiberEx failed with %lu\n", GetLastError());
    if (Fiber)
    {
        ZeroMemory(&g_InFiber, sizeof(g_InFiber));
        SwitchToFiber(Fiber);
        GetState(&Back);

        ok(g_InFiber.ControlWord == Case->InFiber.ControlWord,
           "Thread 0x%lx, fiber 0x%lx: control word in the fiber 0x%04x, expected 0x%04x\n",
           Case->ThreadFlags, Case->FiberFlags, g_InFiber.ControlWord, Case->InFiber.ControlWord);
        ok(g_InFiber.Mxcsr == Case->InFiber.Mxcsr,
           "Thread 0x%lx, fiber 0x%lx: MXCSR in the fiber 0x%04lx, expected 0x%04lx\n",
           Case->ThreadFlags, Case->FiberFlags, g_InFiber.Mxcsr, Case->InFiber.Mxcsr);
        ok(Back.ControlWord == Case->Back.ControlWord,
           "Thread 0x%lx, fiber 0x%lx: control word after the switch back 0x%04x, expected 0x%04x\n",
           Case->ThreadFlags, Case->FiberFlags, Back.ControlWord, Case->Back.ControlWord);
        ok(Back.Mxcsr == Case->Back.Mxcsr,
           "Thread 0x%lx, fiber 0x%lx: MXCSR after the switch back 0x%04lx, expected 0x%04lx\n",
           Case->ThreadFlags, Case->FiberFlags, Back.Mxcsr, Case->Back.Mxcsr);

        DeleteFiber(Fiber);
    }

    ok(ConvertFiberToThread(), "ConvertFiberToThread failed with %lu\n", GetLastError());
    return 0;
}

START_TEST(FiberFloatSwitch)
{
    static const FIBER_CASE Cases[] =
    {
#if defined(_M_IX86)
        { 0, 0, { 0x0a3f, 0x5f80 }, { 0x0e3f, 0x7f80 } },
        { FIBER_FLAG_FLOAT_SWITCH, 0, { 0x0a3f, 0x5f80 }, { 0x0a3f, 0x5f80 } },
        { 0, FIBER_FLAG_FLOAT_SWITCH, { 0x023f, 0x1f80 }, { 0x0e3f, 0x7f80 } },
        { FIBER_FLAG_FLOAT_SWITCH, FIBER_FLAG_FLOAT_SWITCH, { 0x023f, 0x1f80 }, { 0x0a3f, 0x5f80 } },
#else
        { 0, 0, { 0x023f, 0x1f80 }, { 0x0a3f, 0x5f80 } },
        { FIBER_FLAG_FLOAT_SWITCH, 0, { 0x023f, 0x1f80 }, { 0x0a3f, 0x5f80 } },
        { 0, FIBER_FLAG_FLOAT_SWITCH, { 0x023f, 0x1f80 }, { 0x0a3f, 0x5f80 } },
        { FIBER_FLAG_FLOAT_SWITCH, FIBER_FLAG_FLOAT_SWITCH, { 0x023f, 0x1f80 }, { 0x0a3f, 0x5f80 } },
#endif
    };
    HANDLE Thread;
    ULONG i;

    for (i = 0; i < ARRAYSIZE(Cases); i++)
    {
        Thread = CreateThread(NULL, 0, CaseThread, (LPVOID)&Cases[i], 0, NULL);
        ok(Thread != NULL, "CreateThread failed with %lu\n", GetLastError());
        if (!Thread)
            continue;
        WaitForSingleObject(Thread, INFINITE);
        CloseHandle(Thread);
    }
}

#else

START_TEST(FiberFloatSwitch)
{
    skip("The x87 and SSE state exists only on x86 and x64\n");
}

#endif
