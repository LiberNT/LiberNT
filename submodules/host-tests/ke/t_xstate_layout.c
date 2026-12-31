/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     AMD64 extended-state layout regression
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntos/ke/amd64/xstate.c"
#include <hostrt.h>

static ULONG UserMask, SupervisorMask;
static BOOLEAN Compacted;
static struct { ULONG Size, Offset; BOOLEAN Aligned; } Components[MAXIMUM_XSTATE_FEATURES];

VOID __cpuidex(int Registers[4], int Leaf, int Subleaf)
{
    HOST_CHECK(Leaf == CPUID_EXTENDED_STATE);
    memset(Registers, 0, 4 * sizeof(*Registers));
    if (Subleaf == CPUID_EXTENDED_STATE_MAIN_LEAF)
        Registers[0] = UserMask;
    else if (Subleaf == CPUID_EXTENDED_STATE_SUB_LEAF)
    {
        Registers[0] = (Compacted ? 2 : 0) | (SupervisorMask ? 8 : 0);
        Registers[2] = SupervisorMask;
    }
    else
    {
        Registers[0] = Components[Subleaf].Size;
        Registers[1] = Components[Subleaf].Offset;
        Registers[2] = Components[Subleaf].Aligned ? 2 : 0;
    }
}

static VOID CheckLayout(ULONG Feature, ULONG Offset, ULONG Size, ULONG AllSize)
{
    XSTATE_CONFIGURATION State;
    ULONG64 Usable = UserMask & XSTATE_MASK_ALLOWED & ~XSTATE_MASK_LARGE_FEATURES;

    KiGetXStateConfiguration(&State);
    HOST_CHECK(State.EnabledFeatures == Usable && State.EnabledSupervisorFeatures == SupervisorMask);
    HOST_CHECK_MSG(State.Features[Feature].Offset == Offset, "component %u at %u", Feature, State.Features[Feature].Offset);
    HOST_CHECK_MSG(State.Size == Size && State.AllFeatureSize == AllSize, "size %u, with supervisor state %u", State.Size, State.AllFeatureSize);
}

int main(void)
{
    /* An aligned component starts on 64 bytes in the compacted form */
    UserMask = XSTATE_MASK_LEGACY | XSTATE_MASK_AVX | XSTATE_MASK_AVX512;
    Components[XSTATE_AVX].Size = 10;
    Components[XSTATE_AVX].Offset = 576;
    Components[XSTATE_AVX512_KMASK].Size = 16;
    Components[XSTATE_AVX512_KMASK].Offset = 640;
    Components[XSTATE_AVX512_KMASK].Aligned = TRUE;
    Compacted = TRUE;
    CheckLayout(XSTATE_AVX512_KMASK, 640, 656, 656);

    /* Supervisor state behind the user state counts only in the size of everything */
    SupervisorMask = XSTATE_MASK_CET_U;
    Components[XSTATE_CET_U].Size = 20;
    CheckLayout(XSTATE_AVX512_KMASK, 640, 656, 676);

    /* And supervisor state in front of a user component does not move it */
    Components[XSTATE_AVX512_KMASK].Size = 0;
    Components[XSTATE_AMX_TILE_CONFIG].Size = 16;
    Components[XSTATE_AMX_TILE_CONFIG].Offset = 640;
    Components[XSTATE_AMX_TILE_CONFIG].Aligned = TRUE;
    UserMask = XSTATE_MASK_LEGACY | XSTATE_MASK_AVX | XSTATE_MASK_AMX_TILE_CONFIG;
    CheckLayout(XSTATE_AMX_TILE_CONFIG, 640, 656, 656);

    /* The standard form keeps the offsets of the processor */
    Compacted = FALSE;
    SupervisorMask = 0;
    Components[XSTATE_CET_U].Size = 0;
    CheckLayout(XSTATE_AMX_TILE_CONFIG, 640, 656, 656);

    /* Nor does a component of the processor that Windows leaves off take room, in either form */
    UserMask |= XSTATE_MASK_PKRU | XSTATE_MASK_AMX_TILE_DATA;
    Components[XSTATE_PKRU].Size = 8;
    Components[XSTATE_PKRU].Offset = 2688;
    Components[XSTATE_AMX_TILE_DATA].Size = 8192;
    Components[XSTATE_AMX_TILE_DATA].Offset = 2816;
    CheckLayout(XSTATE_AMX_TILE_CONFIG, 640, 656, 656);
    Compacted = TRUE;
    CheckLayout(XSTATE_AMX_TILE_CONFIG, 640, 656, 656);
    return HOST_CHECK_DONE();
}
