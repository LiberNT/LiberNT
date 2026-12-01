#include <mm/nt/mint.h>
#include "../ksan.h"
#include "../ksanmm.h"

#ifdef KERNEL_ASAN
NTSTATUS
KasanInitializePool(ULONG Index, PVOID Base, SIZE_T Bytes)
{
    KSAN_POOL *Pool = &KasanPools[Index];
    SIZE_T Banks = (Bytes + KSAN_BANK_BYTES - 1) >> KSAN_BANK_SHIFT;
    ULONG Pages = BYTES_TO_PAGES(Banks * sizeof(*Pool->Banks));
    PMI_VAD Vad;
    ULONG64 Directory;
    NTSTATUS Status = MiSystemRegionCreate(&MiSystem, Pages, TRUE, &Vad, &Directory);
    if (!NT_SUCCESS(Status))
        return Status;
    Status = MiSystemCommitPinned(&MiSystem, Directory, Pages, MI_PROT_READWRITE);
    if (!NT_SUCCESS(Status))
        return Status;

    Pool->Base = (ULONG_PTR)Base;
    Pool->Banks = (KSAN_BYTE **)(ULONG_PTR)Directory;
    RtlZeroMemory(Pool->Banks, Banks * sizeof(*Pool->Banks));
    __atomic_store_n(&Pool->Bytes, Bytes, __ATOMIC_RELEASE);
    return STATUS_SUCCESS;
}

NTSTATUS
KasanPrepare(PVOID Base, SIZE_T Bytes)
{
    for (ULONG Index = 0; Index < RTL_NUMBER_OF(KasanPools); ++Index)
    {
        KSAN_POOL *Pool = &KasanPools[Index];
        SIZE_T Extent = __atomic_load_n(&Pool->Bytes, __ATOMIC_ACQUIRE);
        SIZE_T Offset = (ULONG_PTR)Base - Pool->Base;
        if (Offset >= Extent || !Bytes || Bytes > Extent - Offset)
            continue;
        SIZE_T Last = (Offset + Bytes - 1) >> KSAN_BANK_SHIFT;
        for (SIZE_T Bank = Offset >> KSAN_BANK_SHIFT; Bank <= Last; ++Bank)
        {
            if (__atomic_load_n(&Pool->Banks[Bank], __ATOMIC_ACQUIRE))
                continue;
            if (!MiChargeCommit(&MiSystem.SystemSpace, 1))
                return STATUS_COMMITMENT_LIMIT;
            ULONG Frame = MiPfnAllocatePage(&MiSystem.Pfn, MI_ALLOCATE_ZEROED);
            if (Frame == MI_FRAME_INVALID)
            {
                MiReturnCommit(&MiSystem.SystemSpace, 1);
                return STATUS_NO_MEMORY;
            }
            KSAN_BYTE *Expected = NULL;
            KSAN_BYTE *Page = (KSAN_BYTE *)MiArchMapFrame(Frame);
            if (!__atomic_compare_exchange_n(&Pool->Banks[Bank], &Expected, Page, FALSE,
                                             __ATOMIC_RELEASE, __ATOMIC_RELAXED))
            {
                MiPfnFreePage(&MiSystem.Pfn, Frame);
                MiReturnCommit(&MiSystem.SystemSpace, 1);
            }
        }
        return STATUS_SUCCESS;
    }
    return STATUS_INVALID_ADDRESS;
}
#endif

__declspec(dllexport) unsigned
__ksan_query_pool(const void *Address, KSAN_SIZE Size)
{
    KSAN_ADDRESS Invalid;
    return KasanFindInvalid((KSAN_ADDRESS)Address, Size, &Invalid);
}

void
KsanAddressAccess(KSAN_ADDRESS Address, KSAN_SIZE Size, unsigned Write, KSAN_ADDRESS Caller)
{
#ifdef KERNEL_ASAN
    KSAN_ADDRESS Invalid;
    KSAN_BYTE Reason = KasanFindInvalid(Address, Size, &Invalid);
    static unsigned Reporting;
    if (Reason && !__atomic_exchange_n(&Reporting, 1, __ATOMIC_RELAXED))
        KeBugCheckEx(KASAN_ILLEGAL_ACCESS, Invalid, Size, Caller, (Write << 8) | Reason);
#endif
}

#ifdef KERNEL_KCSAN
#include "../watch.h"

typedef struct
{
    LONG State;
    unsigned long long MatchSequence;
    KSAN_ADDRESS MatchAddress;
    KCSAN_ACCESS Current;
    KCSAN_ACCESS Other;
} KCSAN_REPORT;

static KCSAN_REPORT KcsanReports[16];
static KCSAN_WATCH KcsanWatch;
static unsigned KcsanActive;
static unsigned KcsanNextReport;

static VOID NTAPI
KcsanReporter(PVOID Context)
{
    LARGE_INTEGER Interval;
    UNREFERENCED_PARAMETER(Context);
    Interval.QuadPart = -10000000;
    for (;;)
    {
        for (ULONG Index = 0; Index < RTL_NUMBER_OF(KcsanReports); ++Index)
        {
            KCSAN_REPORT *Report = &KcsanReports[Index];
            if (__atomic_load_n(&Report->State, __ATOMIC_ACQUIRE) != 2)
                continue;
            DbgPrintEx(DPFLTR_IHVDRIVER_ID, DPFLTR_ERROR_LEVEL,
                       "KCSAN: %s %Iu at %p, caller %p, overlaps %s %Iu at %p, caller %p\n",
                       Report->Current.Write ? "write" : "read", Report->Current.Size,
                       (PVOID)Report->Current.Address, (PVOID)Report->Current.Caller,
                       Report->Other.Write ? "write" : "read", Report->Other.Size,
                       (PVOID)Report->Other.Address, (PVOID)Report->Other.Caller);
            __atomic_store_n(&Report->State, 0, __ATOMIC_RELEASE);
        }
        KeDelayExecutionThread(KernelMode, FALSE, &Interval);
    }
}

void
KcsanStart(void)
{
    HANDLE Thread;
    NTSTATUS Status = PsCreateSystemThread(&Thread, THREAD_ALL_ACCESS, NULL, NULL, NULL, KcsanReporter, NULL);
    if (!NT_SUCCESS(Status))
        KeBugCheckEx(PHASE1_INITIALIZATION_FAILED, Status, 0, 0, 0);
    ZwClose(Thread);
    __atomic_store_n(&KcsanActive, 1, __ATOMIC_RELEASE);
    DbgPrint("KCSAN: kernel race sampling enabled\n");
}
#endif

void
KsanRaceAccess(KSAN_ADDRESS Address, KSAN_SIZE Size, unsigned Write, KSAN_ADDRESS Caller)
{
#ifdef KERNEL_KCSAN
    if (!__atomic_load_n(&KcsanActive, __ATOMIC_ACQUIRE) || !Size ||
        Address < (ULONG_PTR)MmSystemRangeStart ||
        (Address - (ULONG_PTR)MmSessionBase < MmSessionSize))
        return;
    unsigned long long Sequence = __atomic_load_n(&KcsanWatch.Sequence, __ATOMIC_ACQUIRE);
    KCSAN_ACCESS Current = { Address, Size, Caller, 0, Write & 1 };
    if ((Sequence & 3) == 2)
    {
        KSAN_ADDRESS Watched = __atomic_load_n(&KcsanWatch.Access.Address, __ATOMIC_RELAXED);
        KSAN_SIZE Extent = __atomic_load_n(&KcsanWatch.Access.Size, __ATOMIC_RELAXED);
        if (Address >= Watched ? Address - Watched >= Extent : Watched - Address >= Size)
            return;
        Current.Cpu = __readmsr(MSR_GS_BASE);
        KCSAN_ACCESS Other;
        if (KcsanMatch(&KcsanWatch, Sequence, &Current, &Other))
        {
            unsigned Slot = __atomic_fetch_add(&KcsanNextReport, 1, __ATOMIC_RELAXED);
            KCSAN_REPORT *Report = &KcsanReports[Slot % RTL_NUMBER_OF(KcsanReports)];
            LONG Free = 0;
            if (__atomic_compare_exchange_n(&Report->State, &Free, 1, FALSE, __ATOMIC_ACQUIRE, __ATOMIC_RELAXED))
            {
                __atomic_store_n(&Report->MatchSequence, Sequence | 1, __ATOMIC_SEQ_CST);
                __atomic_store_n(&Report->MatchAddress, max(Current.Address, Other.Address), __ATOMIC_SEQ_CST);
                __atomic_store_n(&Report->MatchSequence, Sequence, __ATOMIC_SEQ_CST);
                Report->Current = Current;
                Report->Other = Other;
                __atomic_store_n(&Report->State, 2, __ATOMIC_RELEASE);
            }
        }
        return;
    }
    if ((Write & 2) || (Sequence & 3) || (__rdtsc() & 4095) || __readcr8() != PASSIVE_LEVEL || !(__readeflags() & EFLAGS_INTERRUPT_MASK))
        return;
    _disable();
    Current.Cpu = __readmsr(MSR_GS_BASE);
    unsigned long long Armed = KcsanArm(&KcsanWatch, Sequence, &Current);
    if (Armed)
    {
        for (unsigned Delay = 0; Delay < 32; ++Delay)
            _mm_pause();
        __atomic_store_n(&KcsanWatch.Sequence, Armed + 2, __ATOMIC_RELEASE);
    }
    _enable();
#endif
}

__declspec(dllexport) unsigned long long
__ksan_last_race(const void *Address)
{
    unsigned long long Latest = 0;
#ifdef KERNEL_KCSAN
    for (unsigned Index = 0; Index < RTL_NUMBER_OF(KcsanReports); ++Index)
    {
        KCSAN_REPORT *Report = &KcsanReports[Index];
        unsigned long long Sequence = __atomic_load_n(&Report->MatchSequence, __ATOMIC_SEQ_CST);
        if (!(Sequence & 1) && Sequence > Latest &&
            __atomic_load_n(&Report->MatchAddress, __ATOMIC_SEQ_CST) == (KSAN_ADDRESS)Address &&
            __atomic_load_n(&Report->MatchSequence, __ATOMIC_SEQ_CST) == Sequence)
            Latest = Sequence;
    }
#endif
    return Latest;
}
