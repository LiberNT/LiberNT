/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Tests that RtlRestoreContext restores the extended state of the context
 */

#include "precomp.h"
#include <immintrin.h>

/* Offset of the AVX component in the standard XSAVE layout */
#define AVX_STATE_OFFSET 576
#define YMM_COUNT 16

typedef struct _TEST_CONTEXT_CHUNK
{
    LONG Offset;
    ULONG Length;
} TEST_CONTEXT_CHUNK;

typedef struct _TEST_CONTEXT_EX
{
    TEST_CONTEXT_CHUNK All;
    TEST_CONTEXT_CHUNK Legacy;
    TEST_CONTEXT_CHUNK XState;
} TEST_CONTEXT_EX;

static DECLSPEC_ALIGN(64) UCHAR SaveArea[AVX_STATE_OFFSET + YMM_COUNT * sizeof(M128A)];

#ifdef __GNUC__
__attribute__((target("xsave")))
#endif
static DECLSPEC_NOINLINE VOID
SaveAvxState(VOID)
{
    _xsave64(SaveArea, XSTATE_MASK_AVX);
}

static DECLSPEC_NOINLINE BOOLEAN
RestoreContext(
    _Inout_ PCONTEXT Context)
{
    volatile LONG Pass = 0;

    RtlCaptureContext(Context);
    if (InterlockedIncrement(&Pass) == 1)
    {
        Context->ContextFlags |= CONTEXT_XSTATE;
        RtlRestoreContext(Context, NULL);
        return FALSE;
    }

    SaveAvxState();
    return TRUE;
}

START_TEST(RtlRestoreContextXState)
{
    PCONTEXT Context;
    TEST_CONTEXT_EX *ContextEx;
    PVOID Buffer;
    PM128A Upper, Restored = (PM128A)(SaveArea + AVX_STATE_OFFSET);
    DWORD Length = 0, i;

    if (!(GetEnabledXStateFeatures() & XSTATE_MASK_AVX))
    {
        skip("AVX is not enabled\n");
        return;
    }

    InitializeContext2(NULL, CONTEXT_FULL | CONTEXT_XSTATE, NULL, &Length, XSTATE_MASK_AVX);
    Buffer = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, Length);
    ok(Buffer != NULL, "Could not allocate %lu bytes\n", Length);
    if (!Buffer)
        return;

    if (!InitializeContext2(Buffer, CONTEXT_FULL | CONTEXT_XSTATE, &Context, &Length, XSTATE_MASK_AVX) ||
        !SetXStateFeaturesMask(Context, XSTATE_MASK_AVX))
    {
        ok(FALSE, "Could not set up the context: %lu\n", GetLastError());
        goto Cleanup;
    }

    Length = 0;
    Upper = LocateXStateFeature(Context, XSTATE_AVX, &Length);
    ok(Upper != NULL, "No AVX state in the context\n");
    ok_long(Length, YMM_COUNT * sizeof(M128A));
    if (!Upper || Length != YMM_COUNT * sizeof(M128A))
        goto Cleanup;

    for (i = 0; i < YMM_COUNT; i++)
    {
        Upper[i].Low = 0xA500000000000000ULL + i;
        Upper[i].High = 0x5A00000000000000LL + i;
    }

    ok(RestoreContext(Context), "RtlRestoreContext returned\n");
    for (i = 0; i < YMM_COUNT; i++)
    {
        ok(Restored[i].Low == Upper[i].Low && Restored[i].High == Upper[i].High,
           "ymm%lu: upper half is %I64x %I64x\n", i, Restored[i].High, Restored[i].Low);
    }

    /* The rest of the context is still restored when the extended state is not usable */
    ContextEx = (TEST_CONTEXT_EX *)(Context + 1);
    ContextEx->XState.Length = 0;
    ok(RestoreContext(Context), "RtlRestoreContext returned\n");

Cleanup:
    HeapFree(GetProcessHeap(), 0, Buffer);
}
