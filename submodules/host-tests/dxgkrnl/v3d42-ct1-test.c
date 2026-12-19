/*
 * PROJECT:     LiberNT graphics host tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Exercise native CT1 residency, prefetch, overflow and copy queues
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */
#undef NDEBUG
#include <assert.h>
#include <string.h>
#include "../../../drivers/directx/rpi4v3d/ct1_clear.h"

typedef struct
{
    uint32_t Reg[2][Ct1Base / 4 + 1];
    unsigned Writes, Kicks, Stall, Waits, MmuFault, LoseRestore;
    const CL42_HEADER *Job;
    unsigned Bins, BinOom, OverflowOrder;
    unsigned CacheInvalidates, CacheCleans, CacheDrains, CacheWaitsBeforeRender;
    unsigned TranslationFlushes;
    uint32_t ExpectedPfn;
    unsigned DelayBinIrq, DelayRenderIrq, PendingBin, PendingRender;
    const CL42_HEADER *NextJob;
    CT1_BIN NextBin;
    unsigned Overlaps, NextBinOom;
} MODEL;

static uint32_t Arena[V3D42_PT_ENTRIES], Cached[V3D42_PT_ENTRIES];
static const CL42_HEADER Job = {0x20010, 0x20200, 0x20400, 0x20500, 0x40000, 8192, 0x50000};

static uint32_t Read(void *C, int Core, unsigned Reg)
{
    return ((MODEL *)C)->Reg[Core][Reg / 4];
}

static void Write(void *C, int Core, unsigned Reg, uint32_t Value)
{
    MODEL *M = C;
    ++M->Writes;
    if (!Core && Reg == Ct1Mmuc && Value == 3)
    {
        ++M->TranslationFlushes;
        M->Reg[0][Reg / 4] = 1;
        return;
    }
    if (!Core && Reg == Ct1Mmu)
    {
        M->Reg[0][Reg / 4] = Value & ~4u;
        return;
    }
    if (M->LoseRestore && !Core && Reg == Ct1Base && Value == 42) return;
    if (M->OverflowOrder && Core && Reg == Ct1IrqClear && (Value & Ct1OutOfMemory))
        assert(M->Reg[1][Ct1Bpos / 4]);
    M->Reg[Core][Reg / 4] = Value;
    if (Core && Reg == Ct1IrqMaskSet) M->Reg[Core][Ct1IrqMask / 4] |= Value;
    if (Core && Reg == Ct1IrqMaskClear) M->Reg[Core][Ct1IrqMask / 4] &= ~Value;
    if (Core && Reg == Ct1IrqClear) M->Reg[Core][Ct1IrqStatus / 4] &= ~Value;
    if (Core && Reg == Ct1Cache)
    {
        if (Value == 0x100) assert(!M->PendingRender);
        M->CacheInvalidates += Value == 1;
        M->CacheCleans += Value == 5;
        M->CacheDrains += Value == 0x100;
        M->Reg[Core][Reg / 4] &= ~0x101u;
    }
    if (Core && Reg == 0x168)
    {
        const CL42_HEADER *H = M->Job;
        assert(Read(C, 1, 0x170) == H->Qma && Read(C, 1, 0x174) == H->Qms);
        assert(Read(C, 1, 0x15c) == (H->Qts | 2) && Read(C, 1, 0x160) == H->BclStart && Value == H->BclEnd);
        assert(!memcmp(Arena, Cached, sizeof(Arena)));
        ++M->Bins;
        M->Reg[1][Ct1Bfc / 4] = (Read(C, 1, Ct1Bfc) + 1) & 255;
        M->Reg[1][Ct1Cs0Current / 4] = M->Reg[1][Ct1Cs0End / 4] = Value;
        if (M->DelayBinIrq && !M->BinOom)
        {
            M->PendingBin = 1;
            M->Reg[1][Ct1Pcs / 4] = 1;
        }
        else M->Reg[1][Ct1IrqStatus / 4] |= M->BinOom ? 4 : 2;
    }
    if (Core && Reg == Ct1Qea)
    {
        assert(!M->PendingBin);
        if (M->Job)
        {
            assert(M->Bins == M->Kicks + 1 && Read(C, 1, Ct1Qba) == M->Job->RclStart);
            assert(!memcmp(Arena, Cached, sizeof(Arena)));
        }
        assert(Read(C, 0, Ct1Base) == M->ExpectedPfn && (Read(C, 0, Ct1Mmu) & Ct1Abort) == Ct1Abort);
        ++M->Kicks;
        assert(Read(C, 1, Ct1IrqMask) & Ct1FrameDone);
        if (M->DelayRenderIrq) M->PendingRender = 1;
        else M->Reg[1][Ct1IrqStatus / 4] |= Ct1FrameDone;
        M->Reg[1][Ct1Rfc / 4] = (Read(C, 1, Ct1Rfc) + 1) & 255;
        M->Reg[1][Ct1Cs1Current / 4] = M->Reg[1][Ct1Cs1End / 4] = Value;
        if (M->MmuFault) M->Reg[0][Ct1Mmu / 4] |= 1u << 12;
    }
}

static int Wait(void *C, int Core, unsigned Reg, uint32_t Mask, uint32_t Value)
{
    MODEL *M = C;
    if (Core && Reg == Ct1IrqStatus && Mask == Ct1FlushDone && M->PendingBin)
    {
        M->PendingBin = 0;
        M->Reg[1][Ct1Pcs / 4] = 0;
        M->Reg[1][Ct1IrqStatus / 4] |= Ct1FlushDone;
    }
    if (Core && Reg == Ct1IrqStatus && Mask == Ct1FrameDone && M->PendingRender)
    {
        M->PendingRender = 0;
        M->Reg[1][Ct1IrqStatus / 4] |= Ct1FrameDone;
    }
    if (Core && Reg == Ct1Cache && !M->Kicks) ++M->CacheWaitsBeforeRender;
    return ++M->Waits != M->Stall && (Read(C, Core, Reg) & Mask) == Value;
}

static void Barrier(void) {}

static int BinNext(void *Context)
{
    MODEL *M = Context;
    if (!M->NextJob) return 0;
    if (M->NextBin.Submitted) return 1;
    assert(M->PendingRender && !M->PendingBin);
    const CL42_HEADER *Saved = M->Job;
    M->Job = M->NextJob;
    M->BinOom = M->NextBinOom;
    CT1_IO Io = {M, Read, Write, Wait, Barrier};
    int Submitted = V3d42BeginBin(&Io, M->NextJob, &M->NextBin);
    M->Job = Saved;
    M->BinOom = 0;
    M->Overlaps += Submitted;
    return Submitted;
}

static void Init(MODEL *M)
{
    memset(M, 0, sizeof(*M));
    M->ExpectedPfn = 123;
    M->Reg[0][Ct1Tfu / 4] = 0x100;
    M->Reg[0][Ct1Base / 4] = 42;
    M->Reg[1][Ct1Rfc / 4] = 255;
    M->Reg[1][Ct1Start / 4] = 0x4000;
    M->Reg[1][Ct1End / 4] = 0x8000;
}

static void Native(void)
{
    MODEL M;
    CT1_IO Io = {&M, Read, Write, Wait, Barrier};
    CT1_RESIDENCY Resident = {0};
    Cached[0x20] = 0x10001234;
    Cached[0x40] = 0x30005678;
    Cached[0x60] = 0x10009876;
    memcpy(Arena, Cached, sizeof(Arena));
    Init(&M);
    M.Job = &Job;
    M.DelayBinIrq = M.DelayRenderIrq = 1;
    assert(V3d42RunNativePipeline(&Io, &Job, Arena, 123 * 4096, &Resident, 1, NULL, 1) == Ct1Complete);
    assert(Resident.Active && Resident.Pfn == 123 && M.TranslationFlushes == 1);
    assert(M.CacheInvalidates == 2 && M.CacheCleans == 1 && M.CacheDrains == 1);
    assert(!M.CacheWaitsBeforeRender);
    unsigned TotalWaits = M.Waits;
    assert(V3d42RunNativePipeline(&Io, &Job, Arena, 123 * 4096, &Resident, 0, NULL, 1) == Ct1Complete);
    assert(M.TranslationFlushes == 1 && M.Bins == 2 && M.Kicks == 2);
    assert(V3d42RunNativePipeline(&Io, &Job, Arena, 123 * 4096, &Resident, 1, NULL, 1) == Ct1Complete);
    assert(M.TranslationFlushes == 2);
    M.ExpectedPfn = 124;
    assert(V3d42RunNativePipeline(&Io, &Job, Arena, 124 * 4096, &Resident, 0, NULL, 1) == Ct1Complete);
    assert(Resident.Active && Resident.Pfn == 124 && M.TranslationFlushes == 3);
    assert(V3d42ReleaseNative(&Io, &Resident) == Ct1Complete && !Resident.Active);
    assert(Read(&M, 0, Ct1Base) == 42 && !Read(&M, 0, Ct1Mmu) && !Read(&M, 0, Ct1Mmuc));
    assert(Read(&M, 1, Ct1Start) == 0x4000 && Read(&M, 1, Ct1End) == 0x8000);
    assert(!memcmp(Arena, Cached, sizeof(Arena)));
    unsigned Writes = M.Writes;
    assert(V3d42ReleaseNative(&Io, &Resident) == Ct1Complete && M.Writes == Writes);
    for (unsigned I = 1; I <= TotalWaits; ++I)
    {
        Init(&M);
        Resident = (CT1_RESIDENCY){0};
        M.Job = &Job;
        M.Stall = I;
        assert(V3d42RunNativePipeline(&Io, &Job, Arena, 123 * 4096,
                                      &Resident, 0, NULL, 1) == Ct1Uncertain);
        assert(Resident.Active && !memcmp(Arena, Cached, sizeof(Arena)));
    }
    Resident = (CT1_RESIDENCY){0};

    CL42_HEADER Next = Job;
    Next.BclStart += 4;
    Next.BclEnd += 4;
    for (unsigned Oom = 0; Oom < 2; ++Oom)
    {
        Init(&M);
        M.Job = &Job;
        M.NextJob = &Next;
        M.DelayBinIrq = M.DelayRenderIrq = 1;
        M.NextBinOom = Oom;
        Io.BinNext = BinNext;
        assert(V3d42RunNativePipeline(&Io, &Job, Arena, 123 * 4096,
                                      &Resident, 0, NULL, 0) == Ct1Complete);
        assert(M.Overlaps == 1 && M.Bins == 2 && M.Kicks == 1 && M.NextBin.Submitted);
        assert(!M.CacheCleans && !M.CacheDrains && Resident.Active);
        Writes = M.Writes;
        assert(V3d42ReleaseNative(&Io, &Resident) == Ct1Uncertain && M.Writes == Writes);
        M.Job = &Next;
        M.NextJob = NULL;
        if (!Oom)
        {
            assert(V3d42RunNativePipeline(&Io, &Next, Arena, 123 * 4096,
                                          &Resident, 1, &M.NextBin, 0) == Ct1Uncertain);
            assert(V3d42RunNativePipeline(&Io, &Next, Arena, 124 * 4096,
                                          &Resident, 0, &M.NextBin, 0) == Ct1Uncertain);
            assert(M.Writes == Writes && M.NextBin.Submitted && Resident.Pfn == 123);
        }
        assert(V3d42RunNativePipeline(&Io, &Next, Arena, 123 * 4096,
                                      &Resident, 0, &M.NextBin, 0) == (Oom ? Ct1Uncertain : Ct1Complete));
        assert(M.Bins == 2 && M.Kicks == (Oom ? 1u : 2u));
        assert(!memcmp(Arena, Cached, sizeof(Arena)));
        if (Oom)
        {
            assert(M.NextBin.Submitted && Resident.Active);
            memset(&Resident, 0, sizeof(Resident));
        }
        else
        {
            assert(!M.NextBin.Submitted && !Read(&M, 1, Ct1IrqStatus));
            assert(V3d42ReleaseNative(&Io, &Resident) == Ct1Complete && !Resident.Active);
            assert(!Read(&M, 1, Ct1IrqMask) && Read(&M, 0, Ct1Base) == 42);
        }
    }
    Init(&M);
    M.Job = &Job;
    M.NextJob = &Next;
    M.DelayBinIrq = M.DelayRenderIrq = 1;
    assert(V3d42RunNativePipeline(&Io, &Job, Arena, 123 * 4096, &Resident, 0, NULL, 1) == Ct1Complete);
    assert(!M.Overlaps && !M.NextBin.Submitted && M.Bins == 1 && M.CacheCleans == 1 && M.CacheDrains == 1);
    assert(V3d42ReleaseNative(&Io, &Resident) == Ct1Complete);
    Io.BinNext = NULL;
    Init(&M);
    M.Job = &Job;
    M.Reg[1][Ct1Bpos / 4] = 0x1000;
    assert(V3d42RunNativePipeline(&Io, &Job, Arena, 123 * 4096, &Resident, 0, NULL, 1) == Ct1Complete);
    assert(M.Bins == 1 && M.Kicks == 1 && !Read(&M, 1, Ct1Bpos));
    assert(V3d42ReleaseNative(&Io, &Resident) == Ct1Complete);
    Init(&M);
    M.Job = &Job;
    M.BinOom = 1;
    assert(V3d42RunNativePipeline(&Io, &Job, Arena, 123 * 4096, &Resident, 0, NULL, 1) == Ct1Uncertain);
    assert(Resident.Active && !M.Kicks);
    Writes = M.Writes;
    assert(V3d42ReleaseNative(&Io, &Resident) == Ct1Uncertain && Resident.Active && M.Writes == Writes);
    Init(&M);
    assert(V3d42RunNativePipeline(&Io, &Job, NULL, 123 * 4096, &Resident, 0, NULL, 1) == Ct1Rejected && !M.Writes);
    assert(V3d42RunNativePipeline(&Io, &Job, Arena, 123 * 4096 + 1, &Resident, 0, NULL, 1) == Ct1Rejected && !M.Writes);
    assert(V3d42RunNativePipeline(&Io, &Job, Arena, UINT64_C(1) << 40, &Resident, 0, NULL, 1) == Ct1Rejected && !M.Writes);
}

static void Overflow(void)
{
    MODEL M;
    CT1_IO Io = {&M, Read, Write, Wait, Barrier};
    CT1_OVERFLOW Pool = {0x1f800000u, 0x40000u, 3, 0};
    uint32_t First = 0, Second = 0;
    Init(&M);
    assert(!V3d42ServiceOverflow(&Io, &Pool, &First) && !M.Writes);
    M.Reg[1][Ct1IrqStatus / 4] = Ct1OutOfMemory | Ct1FrameDone;
    assert(!V3d42ServiceOverflow(&Io, &Pool, NULL) && !M.Writes);
    M.OverflowOrder = 1;
    assert(V3d42ServiceOverflow(&Io, &Pool, &First) == 1);
    assert(Read(&M, 1, Ct1Bpoa) == 0x1f800000u && Read(&M, 1, Ct1Bpos) == 0x40000u);
    assert(Read(&M, 1, Ct1IrqStatus) == Ct1FrameDone && Pool.Used == 1 && First == 1);
    M.Reg[1][Ct1IrqStatus / 4] |= Ct1OutOfMemory;
    assert(V3d42ServiceOverflow(&Io, &Pool, &Second) == 1);
    assert(Read(&M, 1, Ct1Bpoa) == 0x1f840000u && Pool.Used == 3 && Second == 2);
    M.Reg[1][Ct1IrqStatus / 4] |= Ct1OutOfMemory;
    assert(V3d42ServiceOverflow(&Io, &Pool, &First) == 1);
    assert(Read(&M, 1, Ct1Bpoa) == 0x1f880000u && Pool.Used == 7 && First == 5);
    M.Reg[1][Ct1IrqStatus / 4] |= Ct1OutOfMemory;
    unsigned Writes = M.Writes;
    assert(V3d42ServiceOverflow(&Io, &Pool, &Second) == -1 && M.Writes == Writes);
    assert(Read(&M, 1, Ct1IrqStatus) & Ct1OutOfMemory);
    V3d42ReleaseOverflow(&Pool, &First);
    assert(!First && Pool.Used == 2);
    assert(V3d42ServiceOverflow(&Io, &Pool, &Second) == 1);
    assert(Read(&M, 1, Ct1Bpoa) == 0x1f800000u && Pool.Used == 3 && Second == 3);
    V3d42ReleaseOverflow(&Pool, &Second);
    assert(!Second && !Pool.Used);
    M.Reg[1][Ct1IrqStatus / 4] = UINT32_MAX;
    assert(V3d42ServiceOverflow(&Io, &Pool, &First) == -1 && !First);
    CT1_OVERFLOW Empty = {0};
    M.Reg[1][Ct1IrqStatus / 4] = Ct1OutOfMemory;
    assert(V3d42ServiceOverflow(&Io, &Empty, &First) == -1 && !First);
}

static CT1_RESULT Copy(MODEL *M)
{
    CT1_IO Io = {M, Read, Write, Wait, Barrier};
    return V3d42RunQueues(&Io, 123, NULL, 0x20000, 0x20100);
}

static void CopyQueues(void)
{
    MODEL M;
    Init(&M);
    assert(Copy(&M) == Ct1Complete && M.Kicks == 1 && Read(&M, 1, Ct1Rfc) == 0);
    assert(Read(&M, 0, Ct1Base) == 42 && !Read(&M, 0, Ct1Mmu) && !Read(&M, 0, Ct1Mmuc));
    assert(Read(&M, 1, Ct1Start) == 0x4000 && Read(&M, 1, Ct1End) == 0x8000);
    unsigned TotalWaits = M.Waits;
    assert(Copy(&M) == Ct1Complete && M.Kicks == 2 && Read(&M, 1, Ct1Rfc) == 1);
    for (unsigned I = 1; I <= TotalWaits; ++I)
    {
        Init(&M);
        M.Stall = I;
        assert(Copy(&M) == Ct1Uncertain && Read(&M, 0, Ct1Base) == 123);
    }
    Init(&M);
    M.Reg[0][Ct1Mmu / 4] = 1;
    assert(Copy(&M) == Ct1Rejected && !M.Writes);
    Init(&M);
    M.MmuFault = 1;
    assert(Copy(&M) == Ct1Uncertain && (Read(&M, 0, Ct1Mmu) & Ct1Faults));
    Init(&M);
    M.LoseRestore = 1;
    assert(Copy(&M) == Ct1Uncertain && Read(&M, 0, Ct1Base) == 123);
}

int main(void)
{
    Overflow();
    Native();
    CopyQueues();
}
