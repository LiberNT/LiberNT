#include <mm/nt/mint.h>

typedef struct _MI_I386_TLB_REQUEST
{
    ULONG_PTR Address;
    SIZE_T Size;
} MI_I386_TLB_REQUEST, *PMI_I386_TLB_REQUEST;

static VOID
MiI386FlushLocalAll(VOID)
{
    ULONG Cr4 = __readcr4();

    if (Cr4 & CR4_PGE)
    {
        __writecr4(Cr4 & ~CR4_PGE);
        __writecr3(__readcr3());
        __writecr4(Cr4);
    }
    else
    {
        __writecr3(__readcr3());
    }
}

static VOID
MiI386FlushLocal(_In_ PMI_I386_TLB_REQUEST Request)
{
    ULONG_PTR Address = Request->Address;
    ULONG_PTR End;

    if (Request->Size == 0)
    {
        MiI386FlushLocalAll();
        return;
    }

    End = Address + Request->Size - PAGE_SIZE;
    for (;;)
    {
        __invlpg((PVOID)Address);
        if (Address == End)
            break;
        Address += PAGE_SIZE;
    }
}

static VOID
NTAPI
MiI386TlbWorker(
    _Inout_ PKIPI_CONTEXT PacketContext,
    _In_opt_ PVOID Parameter1,
    _In_opt_ PVOID Parameter2,
    _In_opt_ PVOID Parameter3)
{
    UNREFERENCED_PARAMETER(Parameter1);
    UNREFERENCED_PARAMETER(Parameter3);

    ASSERT(KeGetCurrentIrql() == IPI_LEVEL);
    MiI386FlushLocal((PMI_I386_TLB_REQUEST)Parameter2);
    KiIpiSignalPacketDone(PacketContext);
}

static VOID
MiI386Flush(_In_ PMI_I386_TLB_REQUEST Request, _In_ MI_TLB_SCOPE Scope)
{
    KIRQL OldIrql;
    KAFFINITY Targets;

    if (Scope == MiTlbLocal)
    {
        MiI386FlushLocal(Request);
        return;
    }

    ASSERT(KeGetCurrentIrql() < IPI_LEVEL);
    OldIrql = KeGetCurrentIrql();
    if (OldIrql < DISPATCH_LEVEL)
        KeRaiseIrql(DISPATCH_LEVEL, &OldIrql);

    MiI386FlushLocal(Request);
    Targets = KeActiveProcessors.Bitmap[0] & ~KeGetCurrentPrcb()->SetMember;
    if (Targets != 0)
        KiIpiSendPacket(Targets, MiI386TlbWorker, NULL, (ULONG_PTR)Request, NULL);

    if (OldIrql < DISPATCH_LEVEL)
        KeLowerIrql(OldIrql);
}

VOID
MiArchInvalidateTlbSingle(PVOID VirtualAddress, MI_TLB_SCOPE Scope)
{
    MI_I386_TLB_REQUEST Request;

    Request.Address = (ULONG_PTR)VirtualAddress & ~(ULONG_PTR)(PAGE_SIZE - 1);
    Request.Size = PAGE_SIZE;
    MiI386Flush(&Request, Scope);
}

VOID
MiArchInvalidateTlbRange(PVOID BaseAddress, SIZE_T Size, MI_TLB_SCOPE Scope)
{
    MI_I386_TLB_REQUEST Request;
    ULONG_PTR Address = (ULONG_PTR)BaseAddress & ~(ULONG_PTR)(PAGE_SIZE - 1);
    ULONG_PTR End;

    if (Size == 0)
        return;
    if (Size > (SIZE_T)-1 - (ULONG_PTR)BaseAddress || Size > 256 * PAGE_SIZE)
    {
        MiArchInvalidateTlbAll(Scope);
        return;
    }
    End = ((ULONG_PTR)BaseAddress + Size - 1) & ~(ULONG_PTR)(PAGE_SIZE - 1);
    Request.Address = Address;
    Request.Size = End - Address + PAGE_SIZE;
    MiI386Flush(&Request, Scope);
}

VOID
MiArchInvalidateTlbAll(MI_TLB_SCOPE Scope)
{
    MI_I386_TLB_REQUEST Request;

    Request.Address = 0;
    Request.Size = 0;
    MiI386Flush(&Request, Scope);
}

VOID
MiArchTlbInvalidate(ULONG64 VirtualAddress, ULONG64 PageCount, BOOLEAN AllProcessors)
{
    MI_TLB_SCOPE Scope = AllProcessors ? MiTlbAllProcessors : MiTlbLocal;

    if (PageCount > ((SIZE_T)-1 >> PAGE_SHIFT))
        MiArchInvalidateTlbAll(Scope);
    else
        MiArchInvalidateTlbRange((PVOID)(ULONG_PTR)VirtualAddress,
                                 (SIZE_T)(PageCount << PAGE_SHIFT), Scope);
}

VOID
MiArchTlbInvalidateProcessors(ULONG64 VirtualAddress, ULONG64 PageCount, ULONG64 Processors)
{
    UNREFERENCED_PARAMETER(Processors);
    MiArchTlbInvalidate(VirtualAddress, PageCount, TRUE);
}

VOID
MiArchTlbInvalidateAll(BOOLEAN AllProcessors)
{
    MiArchInvalidateTlbAll(AllProcessors ? MiTlbAllProcessors : MiTlbLocal);
}
