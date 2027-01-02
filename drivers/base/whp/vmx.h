/*
 * PROJECT:     LiberNT
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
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

typedef struct
{
    UCHAR On[PAGE_SIZE];
    UCHAR Vmcs[PAGE_SIZE];
    UCHAR GuestFx[PAGE_SIZE];
} WHP_VMX_PAGES;

C_ASSERT(FIELD_OFFSET(WHP_VMX_PAGES, Vmcs) == PAGE_SIZE);
C_ASSERT(FIELD_OFFSET(WHP_VMX_PAGES, GuestFx) == 2 * PAGE_SIZE);

BOOLEAN WhpVmxAvailable(VOID);
WHP_VMX_PAGES *WhpVmxAllocate(VOID);
NTSTATUS WhpVmxRun(WHP_VMX_PAGES *Pages, ULONG64 NestedRoot,
                   WHP_VP_STATE *State, ULONG64 ExtendedExits, ULONG ExceptionBitmap,
                   WHP_EXIT_CONTEXT *Exit);
