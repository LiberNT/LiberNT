/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests the function that converts a point between two DPI awareness contexts
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define TRANSFORM_POINT_ORDINAL 2557

typedef BOOL (WINAPI *PTRANSFORMPOINT)(POINT *, DPI_AWARENESS_CONTEXT, DPI_AWARENESS_CONTEXT);
typedef DPI_AWARENESS_CONTEXT (WINAPI *PSETTHREADDPIAWARENESSCONTEXT)(DPI_AWARENESS_CONTEXT);
typedef UINT (WINAPI *PGETDPIFORSYSTEM)(VOID);

static PTRANSFORMPOINT pTransformPoint;

#ifdef __i386__
LONG __cdecl CountStackArguments(PVOID Function, PVOID First, PVOID Second, PVOID Third);
__asm__(
    ".text\n"
    ".globl _CountStackArguments\n"
    "_CountStackArguments:\n\t"
    "pushl %ebp\n\t"
    "movl %esp, %ebp\n\t"
    "pushl %ebx\n\t"
    "pushl $0\n\t"
    "pushl $0\n\t"
    "pushl 20(%ebp)\n\t"
    "pushl 16(%ebp)\n\t"
    "pushl 12(%ebp)\n\t"
    "movl %esp, %ebx\n\t"
    "call *8(%ebp)\n\t"
    "movl %esp, %eax\n\t"
    "subl %ebx, %eax\n\t"
    "sarl $2, %eax\n\t"
    "movl -4(%ebp), %ebx\n\t"
    "leave\n\t"
    "ret\n");
#endif

static const struct
{
    DPI_AWARENESS_CONTEXT Context;
    BOOL Scaled;
    const char *Name;
} Contexts[] =
{
    {DPI_AWARENESS_CONTEXT_UNAWARE, FALSE, "unaware"},
    {DPI_AWARENESS_CONTEXT_UNAWARE_GDISCALED, FALSE, "GDI scaled"},
    {DPI_AWARENESS_CONTEXT_SYSTEM_AWARE, TRUE, "system"},
    {DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE, TRUE, "monitor"},
    {DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2, TRUE, "monitor V2"},
};

static void
TestConversions(UINT SystemDpi)
{
    static const POINT Points[] = {{0, 0}, {300, 150}, {301, 151}, {1, 1}, {-300, -151}};
    UINT To, From, Index;

    for (To = 0; To < ARRAYSIZE(Contexts); ++To)
    {
        for (From = 0; From < ARRAYSIZE(Contexts); ++From)
        {
            UINT ToDpi = Contexts[To].Scaled ? SystemDpi : USER_DEFAULT_SCREEN_DPI;
            UINT FromDpi = Contexts[From].Scaled ? SystemDpi : USER_DEFAULT_SCREEN_DPI;

            for (Index = 0; Index < ARRAYSIZE(Points); ++Index)
            {
                POINT Point = Points[Index];
                LONG X = MulDiv(Point.x, ToDpi, FromDpi), Y = MulDiv(Point.y, ToDpi, FromDpi);
                BOOL Result = pTransformPoint(&Point, Contexts[To].Context, Contexts[From].Context);

                ok(Result != FALSE, "%s to %s failed\n", Contexts[From].Name, Contexts[To].Name);
                ok(Point.x == X && Point.y == Y, "%s to %s: %ld,%ld became %ld,%ld, expected %ld,%ld\n",
                   Contexts[From].Name, Contexts[To].Name, Points[Index].x, Points[Index].y, Point.x, Point.y, X, Y);
            }
        }
    }
}

static void
TestInvalidContexts(void)
{
    static const DPI_AWARENESS_CONTEXT Invalid[] = {NULL, (DPI_AWARENESS_CONTEXT)(LONG_PTR)0x1234};
    UINT Index, Position;

    for (Index = 0; Index < ARRAYSIZE(Invalid); ++Index)
    {
        for (Position = 0; Position < 2; ++Position)
        {
            DPI_AWARENESS_CONTEXT To = Position == 0 ? Invalid[Index] : DPI_AWARENESS_CONTEXT_SYSTEM_AWARE;
            DPI_AWARENESS_CONTEXT From = Position == 1 ? Invalid[Index] : DPI_AWARENESS_CONTEXT_UNAWARE;
            POINT Point = {300, 150};
            BOOL Result;

            SetLastError(0xdeadbeef);
            Result = pTransformPoint(&Point, To, From);
            ok(Result == FALSE, "context %p at %u was accepted\n", Invalid[Index], Position);
            ok(GetLastError() == ERROR_INVALID_PARAMETER, "context %p at %u: error %lu\n",
               Invalid[Index], Position, GetLastError());
            ok(Point.x == 300 && Point.y == 150, "context %p at %u changed the point to %ld,%ld\n",
               Invalid[Index], Position, Point.x, Point.y);
        }
    }
}

START_TEST(TransformPoint)
{
    HMODULE User32 = LoadLibraryW(L"user32.dll");
    PSETTHREADDPIAWARENESSCONTEXT pSetThreadDpiAwarenessContext;
    PGETDPIFORSYSTEM pGetDpiForSystem;
    DPI_AWARENESS_CONTEXT Previous;
    UINT SystemDpi;

    pTransformPoint = (PTRANSFORMPOINT)GetProcAddress(User32, MAKEINTRESOURCEA(TRANSFORM_POINT_ORDINAL));
    pSetThreadDpiAwarenessContext =
        (PSETTHREADDPIAWARENESSCONTEXT)GetProcAddress(User32, "SetThreadDpiAwarenessContext");
    pGetDpiForSystem = (PGETDPIFORSYSTEM)GetProcAddress(User32, "GetDpiForSystem");
    if (!pTransformPoint || !pSetThreadDpiAwarenessContext || !pGetDpiForSystem)
    {
        skip("The DPI functions are not exported\n");
        return;
    }

#ifdef __i386__
    {
        POINT Point = {300, 150};
        LONG Count = CountStackArguments((PVOID)pTransformPoint, &Point, DPI_AWARENESS_CONTEXT_SYSTEM_AWARE,
                                         DPI_AWARENESS_CONTEXT_SYSTEM_AWARE);

        ok(Count == 3, "the function takes %ld arguments\n", Count);
        if (Count != 3)
            return;
    }
#endif

    Previous = pSetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    ok(Previous != NULL, "SetThreadDpiAwarenessContext failed: %lu\n", GetLastError());
    SystemDpi = pGetDpiForSystem();
    trace("system DPI %u\n", SystemDpi);
    TestConversions(SystemDpi);
    TestInvalidContexts();
    pSetThreadDpiAwarenessContext(Previous);
}
