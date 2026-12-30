/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that saving a processor's state disarms its hardware breakpoints
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <kmt_test.h>

NTKERNELAPI
VOID
__cdecl
KeSaveStateForHibernate(
    _Out_ PKPROCESSOR_STATE State);

C_ASSERT(FIELD_OFFSET(KPROCESSOR_STATE, SpecialRegisters.KernelDr0) == 0x20);
C_ASSERT(FIELD_OFFSET(KPROCESSOR_STATE, SpecialRegisters.KernelDr7) == 0x48);
C_ASSERT(FIELD_OFFSET(KPROCESSOR_STATE, ContextFrame) == 0xF0);
C_ASSERT(sizeof(KPROCESSOR_STATE) == 0x5C0);

#define DR7_ENABLE_BITS 0xFFULL
#define DR7_LOCAL_ENABLE_0 0x1ULL
#define DR7_CONDITION_0 (0xFULL << 16)
#define DR7_WRITE_8_BYTES_0 (0xDULL << 16)

static volatile ULONG64 Watched;

START_TEST(KeSaveDebugRegisters)
{
    PKPROCESSOR_STATE State;
    KIRQL OldIrql;
    ULONG64 Dr0Before;
    ULONG64 Dr7Before;
    ULONG64 Dr7Armed;
    ULONG64 Dr0AfterSave;
    ULONG64 Dr7AfterSave;

    State = ExAllocatePoolZero(NonPagedPoolNx, sizeof(*State), 'rDeK');
    if (skip(State != NULL, "No memory\n"))
        return;

    KeRaiseIrql(DISPATCH_LEVEL, &OldIrql);

    Dr0Before = __readdr(0);
    Dr7Before = __readdr(7);
    Dr7Armed = (Dr7Before & ~(DR7_ENABLE_BITS | DR7_CONDITION_0)) | DR7_LOCAL_ENABLE_0 | DR7_WRITE_8_BYTES_0;

    __writedr(0, (ULONG_PTR)&Watched);
    __writedr(7, Dr7Armed);

    KeSaveStateForHibernate(State);

    Dr0AfterSave = __readdr(0);
    Dr7AfterSave = __readdr(7);

    __writedr(7, Dr7Before);
    __writedr(0, Dr0Before);

    KeLowerIrql(OldIrql);

    ok((Dr7Before & DR7_ENABLE_BITS) == 0, "A breakpoint was armed before the test: DR7 0x%I64x\n", Dr7Before);
    ok_eq_hex64(State->SpecialRegisters.KernelDr7 & (DR7_ENABLE_BITS | DR7_CONDITION_0),
                DR7_LOCAL_ENABLE_0 | DR7_WRITE_8_BYTES_0);
    ok_eq_hex64(State->SpecialRegisters.KernelDr0, (ULONG64)(ULONG_PTR)&Watched);
    ok_eq_hex64(Dr7AfterSave & DR7_ENABLE_BITS, 0ULL);
    ok_eq_hex64(Dr0AfterSave, (ULONG64)(ULONG_PTR)&Watched);

    ExFreePoolWithTag(State, 'rDeK');
}
