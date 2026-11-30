/*
 * PROJECT:     LiberNT
 * LICENSE:     GPL-3.0-or-later
 * PURPOSE:     Intel VMX guest-state interface
 */

#pragma once

typedef struct
{
    ULONG64 Cr0Fixed0, Cr0Fixed1;
    ULONG64 Cr4Fixed0, Cr4Fixed1;
} WHP_VMX_FIXED_BITS;

BOOLEAN WhpVmxWrite(ULONG_PTR Field, ULONG_PTR Value);
BOOLEAN WhpVmxRead(ULONG_PTR Field, ULONG_PTR *Value);
BOOLEAN WhpVmxLoadState(const WHP_VP_STATE *State, const WHP_VMX_FIXED_BITS *Fixed);
BOOLEAN WhpVmxSaveState(WHP_VP_STATE *State);
