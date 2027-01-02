/* SPDX-License-Identifier: GPL-3.0-only */
#include "hardware.h"

NTSTATUS MiAlphaTryMakeLeaf(ULONG64 Frame, ULONG Protection, ULONG Flags, PMI_PTE Result)
{
    MI_PTE Pte;
    ULONG Access = Protection & MI_PROT_ACCESS_MASK;
    if (!Result || !MiAlphaPfnEncodable(Frame) || (Protection & ~MI_PROT_MASK))
        return STATUS_INVALID_PARAMETER;
    *Result = 0;
    if (!MI_PROT_IS_ACCESSIBLE(Protection) || MI_PROT_IS_GUARD(Protection) || MI_PROT_IS_NOACCESS(Protection))
        return STATUS_SUCCESS;
    if (Flags & ~(MI_LEAF_USER | MI_LEAF_GLOBAL | MI_LEAF_DIRTY | MI_LEAF_PFN_CACHE |
                  MI_LEAF_DEVICE | MI_LEAF_NOCACHE | MI_LEAF_WRITECOMBINE))
        return STATUS_NOT_SUPPORTED;
    if ((Flags & (MI_LEAF_USER | MI_LEAF_GLOBAL)) == (MI_LEAF_USER | MI_LEAF_GLOBAL))
        return STATUS_INVALID_PARAMETER;
    Pte = (Frame << 32) | MI_ALPHA_V | MI_ALPHA_LEAF | MI_ALPHA_KRE | MI_ALPHA_ACCESS;
    if (Flags & MI_LEAF_USER) Pte |= MI_ALPHA_URE;
    if (Flags & MI_LEAF_GLOBAL) Pte |= MI_ALPHA_ASM;
    if (MI_PROT_IS_WRITABLE(Access))
    {
        Pte |= MI_ALPHA_WRITE | MI_ALPHA_KWE;
        if (Flags & MI_LEAF_USER) Pte |= MI_ALPHA_UWE;
        if (Flags & MI_LEAF_DIRTY) Pte |= MI_ALPHA_DIRTY;
    }
    if (MI_PROT_IS_COPY(Access)) Pte |= MI_ALPHA_COPY;
    if (MI_PROT_IS_EXECUTE(Access)) Pte |= MI_ALPHA_EXEC;
    *Result = MiAlphaFaultBits(Pte);
    return STATUS_SUCCESS;
}

MI_PTE MiArchPteMakeLeaf(ULONG64 Frame, ULONG Protection, ULONG Flags)
{
    MI_PTE Pte = 0;
    return MiAlphaTryMakeLeaf(Frame, Protection, Flags, &Pte) == STATUS_SUCCESS ? Pte : 0;
}

MI_PTE MiArchPteMakeTable(ULONG64 Frame, ULONG Flags)
{
    UNREFERENCED_PARAMETER(Flags);
    return MiAlphaPfnEncodable(Frame) ? (Frame << 32) | MI_ALPHA_V | MI_ALPHA_KRE |
                                      MI_ALPHA_KWE | MI_ALPHA_FOE | MI_ALPHA_TABLE : 0;
}

BOOLEAN MiArchPteIsValid(MI_PTE Pte) { return (Pte & MI_ALPHA_V) != 0; }
BOOLEAN MiArchPteIsLeafDescriptor(MI_PTE Pte) { return MiAlphaLeaf(Pte); }
BOOLEAN MiArchPteIsBlock(MI_PTE Pte, ULONG Level)
{
    UNREFERENCED_PARAMETER(Pte); UNREFERENCED_PARAMETER(Level);
    return FALSE;
}
MI_PTE MiArchPteMakeBlock(ULONG64 Frame, ULONG Protection, ULONG Flags)
{
    UNREFERENCED_PARAMETER(Frame); UNREFERENCED_PARAMETER(Protection); UNREFERENCED_PARAMETER(Flags);
    return 0;
}
MI_PTE MiArchPteBlockToPage(MI_PTE Pte, ULONG64 Frame)
{
    UNREFERENCED_PARAMETER(Pte); UNREFERENCED_PARAMETER(Frame);
    return 0;
}
ULONG64 MiArchPteFrame(MI_PTE Pte) { return MiArchPteIsValid(Pte) ? Pte >> 32 : 0; }
BOOLEAN MiArchPteIsWritable(MI_PTE Pte) { return MiAlphaLeaf(Pte) && (Pte & MI_ALPHA_WRITE) != 0; }
BOOLEAN MiArchPteIsHardwareWritable(MI_PTE Pte)
{
    return MiAlphaLeaf(Pte) && !(Pte & MI_ALPHA_FOW) &&
           (Pte & (Pte & MI_ALPHA_URE ? MI_ALPHA_UWE : MI_ALPHA_KWE)) != 0;
}
BOOLEAN MiArchPteIsCopyOnWrite(MI_PTE Pte) { return MiAlphaLeaf(Pte) && (Pte & MI_ALPHA_COPY) != 0; }
BOOLEAN MiArchPteIsDirty(MI_PTE Pte)
{
    return MiAlphaLeaf(Pte) && (Pte & (MI_ALPHA_WRITE | MI_ALPHA_DIRTY)) == (MI_ALPHA_WRITE | MI_ALPHA_DIRTY);
}
BOOLEAN MiArchPteIsAccessed(MI_PTE Pte) { return MiAlphaLeaf(Pte) && (Pte & MI_ALPHA_ACCESS) != 0; }
BOOLEAN MiArchPteIsUser(MI_PTE Pte) { return MiAlphaLeaf(Pte) && (Pte & MI_ALPHA_URE) != 0; }
BOOLEAN MiArchPteIsExecutable(MI_PTE Pte, BOOLEAN UserMode)
{
    return MiAlphaLeaf(Pte) && (Pte & MI_ALPHA_EXEC) && !(Pte & MI_ALPHA_REVOKED) &&
           (!UserMode || (Pte & MI_ALPHA_URE));
}
MI_PTE MiArchPteSetDirty(MI_PTE Pte, BOOLEAN Dirty)
{
    if (!MiArchPteIsWritable(Pte)) return Pte;
    return MiAlphaFaultBits(Dirty ? Pte | MI_ALPHA_DIRTY : Pte & ~MI_ALPHA_DIRTY);
}
MI_PTE MiArchPteSetAccessed(MI_PTE Pte, BOOLEAN Accessed)
{
    if (!MiAlphaLeaf(Pte)) return Pte;
    return MiAlphaFaultBits(Accessed ? Pte | MI_ALPHA_ACCESS : Pte & ~MI_ALPHA_ACCESS);
}
MI_PTE MiArchPteGrantUserExecute(MI_PTE Pte)
{
    return MiArchPteIsUser(Pte) && (Pte & MI_ALPHA_EXEC) ? MiAlphaFaultBits(Pte & ~MI_ALPHA_REVOKED) : 0;
}
MI_PTE MiArchPteRevokeUserExecute(MI_PTE Pte)
{
    /* FOE also denies kernel execution through this same user mapping. */
    return MiArchPteIsUser(Pte) ? MiAlphaFaultBits(Pte | MI_ALPHA_REVOKED) : Pte;
}
ULONG MiArchPteLeafFlags(MI_PTE Pte)
{
    UNREFERENCED_PARAMETER(Pte);
    return 0; /* This profile only supports ordinary coherent RAM. */
}
MI_PTE MiArchPteWithCache(MI_PTE Pte, ULONG Flags)
{
    /* Preserve attributes; NVS compares returned LeafFlags with the request
     * and rejects unsupported cache modes rather than creating a false alias. */
    UNREFERENCED_PARAMETER(Flags);
    return Pte;
}
BOOLEAN MiArchPteNeedsBreak(MI_PTE Old, MI_PTE New)
{
    UNREFERENCED_PARAMETER(Old); UNREFERENCED_PARAMETER(New);
    return FALSE;
}
MI_PTE MiArchPteRead(PMI_PTE Slot) { return __atomic_load_n(Slot, __ATOMIC_ACQUIRE); }
VOID MiArchPteWrite(PMI_PTE Slot, MI_PTE Value) { __atomic_store_n(Slot, Value, __ATOMIC_RELEASE); }
VOID MiArchWriteBootPte(PMI_PTE Slot, MI_PTE Value) { MiArchPteWrite(Slot, Value); }
BOOLEAN MiArchPteCompareExchange(PMI_PTE Slot, MI_PTE Expected, MI_PTE Value)
{
    return __atomic_compare_exchange_n(Slot, &Expected, Value, FALSE, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE);
}

BOOLEAN MiArchPteMayBeCached(MI_PTE Pte)
{
    return (Pte & MI_ALPHA_V) != 0;
}

VOID MiArchPteReplaceTable(PMI_PTE Slot, MI_PTE Value)
{
    __atomic_store_n(Slot, Value, __ATOMIC_RELEASE);
}
