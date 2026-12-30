/*
 * PROJECT:     LiberNT BCM2711 V3D
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Execute native V3D 4.2 queues and raster copies
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */
#pragma once

#include <stddef.h>
#include "cl_wire.h"
#ifndef NT_ASSERT
#include <assert.h>
#define NT_ASSERT assert
#endif

enum
{
    Ct1Pcs = 0x130, Ct1Bfc = 0x134, Ct1Rfc = 0x138, Ct1Qba = 0x164, Ct1Qea = 0x16c,
    Ct1SliceInvalidate = 0x24, Ct1Cache = 0x30, Ct1Start = 0x34, Ct1End = 0x38,
    Ct1IrqStatus = 0x50, Ct1IrqClear = 0x58, Ct1IrqMask = 0x5c,
    Ct1IrqMaskSet = 0x60, Ct1IrqMaskClear = 0x64, Ct1FrameDone = 1u, Ct1FlushDone = 2u,
    Ct1OutOfMemory = 4u, Ct1Bpoa = 0x308, Ct1Bpos = 0x30c,
    Ct1Cs0End = 0x108, Ct1Cs1End = 0x10c, Ct1Cs0Current = 0x110, Ct1Cs1Current = 0x114,
    Ct1Tfu = 0x400, Ct1Csd = 0x900,
    Ct1TfuIcfg = 0x408, Ct1TfuIia = 0x40c, Ct1TfuIca = 0x410, Ct1TfuIis = 0x414, Ct1TfuIua = 0x418,
    Ct1TfuIoa = 0x41c, Ct1TfuIos = 0x420, Ct1TfuCoef0 = 0x424, Ct1TfuDone = 2u,
    Ct1Mmuc = 0x1000, Ct1Mmu = 0x1200, Ct1Base = 0x1204,
    Ct1Abort = (1u << 26) | (1u << 19) | (1u << 16) | (1u << 11) | 1u,
    Ct1Faults = (1u << 27) | (1u << 20) | (1u << 12),
    Ct1TableBytes = V3D42_PT_ENTRIES * sizeof(uint32_t)
};

typedef enum
{
    Ct1Complete, Ct1Rejected, Ct1Uncertain = 3
} CT1_RESULT;

typedef struct
{
    void *Context;
    uint32_t (*Read)(void *Context, int Core, unsigned Reg);
    void (*Write)(void *Context, int Core, unsigned Reg, uint32_t Value);
    int (*Wait)(void *Context, int Core, unsigned Reg, uint32_t Mask, uint32_t Value);
    void (*Barrier)(void);
    int (*BinNext)(void *Context);
} CT1_IO;

typedef struct
{
    uint32_t Base, Start, End, Pfn, Mask;
    int Active;
} CT1_RESIDENCY;

typedef struct
{
    uint32_t Count, End;
    int Submitted;
    uint32_t Overflow;
} CT1_BIN;

typedef struct
{
    uint32_t Va, ChunkBytes, Chunks, Used;
} CT1_OVERFLOW;

/* Returns 0 when nothing is owed, 1 after handing the binner a chunk, -1 when it cannot continue. */
static inline int
V3d42ServiceOverflow(const CT1_IO *Io, CT1_OVERFLOW *Pool, uint32_t *Owner)
{
    uint32_t Status = Io->Read(Io->Context, 1, Ct1IrqStatus);
    if (Status == UINT32_MAX) return -1;
    if (!(Status & Ct1OutOfMemory) || !Owner) return 0;
    NT_ASSERT(Pool && Pool->Chunks <= 32 && !(*Owner & ~Pool->Used));
    for (uint32_t I = 0; I < Pool->Chunks; ++I)
    {
        if (Pool->Used & (1u << I)) continue;
        Pool->Used |= 1u << I;
        *Owner |= 1u << I;
        Io->Write(Io->Context, 1, Ct1Bpoa, Pool->Va + I * Pool->ChunkBytes);
        Io->Write(Io->Context, 1, Ct1Bpos, Pool->ChunkBytes);
        Io->Barrier();
        Io->Write(Io->Context, 1, Ct1IrqClear, Ct1OutOfMemory);
        return 1;
    }
    return -1;
}

static inline void
V3d42ReleaseOverflow(CT1_OVERFLOW *Pool, uint32_t *Owner)
{
    NT_ASSERT(Pool && Owner && !(*Owner & ~Pool->Used));
    Pool->Used &= ~*Owner;
    *Owner = 0;
}

static inline int V3d42FlushTranslations(const CT1_IO *Io)
{
    void *C = Io->Context;
    Io->Write(C, 0, Ct1Mmuc, 3);
    if (!Io->Wait(C, 0, Ct1Mmuc, 5, 1) ||
        (Io->Read(C, 0, Ct1Mmu) & (Ct1Abort | Ct1Faults)) != Ct1Abort) return 0;
    Io->Write(C, 0, Ct1Mmu, Ct1Abort | 4);
    return Io->Wait(C, 0, Ct1Mmu, 0x80 | Ct1Faults | Ct1Abort, Ct1Abort);
}

static inline CT1_RESULT
V3d42ReleaseNative(const CT1_IO *Io, CT1_RESIDENCY *Resident)
{
    void *Context = Io->Context;
    if (!Resident->Active) return Ct1Complete;
    if (Io->Read(Context, 1, Ct1Pcs) ||
        Io->Read(Context, 1, Ct1Cs0Current) != Io->Read(Context, 1, Ct1Cs0End) ||
        Io->Read(Context, 1, Ct1Cs1Current) != Io->Read(Context, 1, Ct1Cs1End) ||
        (Io->Read(Context, 1, Ct1IrqStatus) & 4) ||
        (Io->Read(Context, 1, Ct1Cache) & 0x101) ||
        (Io->Read(Context, 0, Ct1Mmu) & (Ct1Abort | Ct1Faults | 0x80)) != Ct1Abort ||
        Io->Read(Context, 0, Ct1Base) != Resident->Pfn)
        return Ct1Uncertain;
    Io->Write(Context, 1, Ct1Start, Resident->Start);
    Io->Write(Context, 1, Ct1End, Resident->End);
    Io->Write(Context, 0, Ct1Mmuc, 0);
    Io->Write(Context, 0, Ct1Mmu, 0);
    if (Io->Read(Context, 0, Ct1Mmuc) || Io->Read(Context, 0, Ct1Mmu)) return Ct1Uncertain;
    Io->Write(Context, 0, Ct1Base, Resident->Base);
    if (Io->Read(Context, 0, Ct1Base) != Resident->Base) return Ct1Uncertain;
    Io->Write(Context, 1, Ct1IrqMaskSet, Resident->Mask & 7);
    Io->Write(Context, 1, Ct1IrqMaskClear, ~Resident->Mask & 7);
    if (Io->Read(Context, 1, Ct1IrqMask) != Resident->Mask) return Ct1Uncertain;
    Io->Barrier();
    Resident->Active = 0;
    return Ct1Complete;
}

/* Regs use the RPI5VC4_DMA_PACKET TfuJob order: ICFG IIA ICA IIS IUA IOC IOA IOS COEF0..3. */
static inline CT1_RESULT
V3d42RunTfu(const CT1_IO *Io, uint32_t Pfn, const uint32_t *Regs, CT1_RESIDENCY *Resident, int Dirty)
{
    void *C = Io->Context;
    uint32_t Status, Base, Count;
    int Reuse;

    NT_ASSERT(Io && Regs && Resident);
    if (!Pfn || !Regs[1] || !Regs[6] || Regs[5] || !(Regs[7] & 0xffff) || !(Regs[7] >> 16))
        return Ct1Rejected;
    if (Resident->Active && Resident->Pfn != Pfn && V3d42ReleaseNative(Io, Resident) != Ct1Complete)
        return Ct1Uncertain;
    Reuse = Resident->Active;
    NT_ASSERT(!Reuse || Resident->Pfn == Pfn);
    Status = Io->Read(C, 0, Ct1Tfu);
    Base = Io->Read(C, 0, Ct1Base);
    if (Status == UINT32_MAX || Base == UINT32_MAX || (Status & 1) || !(Status & 0x3f00) ||
        (Reuse ? ((Io->Read(C, 0, Ct1Mmu) & (Ct1Abort | Ct1Faults | 0x80)) != Ct1Abort ||
                  (Io->Read(C, 0, Ct1Mmuc) & 5) != 1 || Base != Pfn) :
                 (Io->Read(C, 0, Ct1Mmu) || Io->Read(C, 0, Ct1Mmuc))))
        return Reuse ? Ct1Uncertain : Ct1Rejected;
    if (!Reuse)
    {
        uint32_t Start = Io->Read(C, 1, Ct1Start), End = Io->Read(C, 1, Ct1End), Mask = Io->Read(C, 1, Ct1IrqMask);
        *Resident = (CT1_RESIDENCY){Base, Start, End, Pfn, Mask, 1};
        Io->Write(C, 0, Ct1Base, Pfn);
        if (Io->Read(C, 0, Ct1Base) != Pfn) return Ct1Uncertain;
        Io->Write(C, 0, Ct1Mmu, Ct1Abort);
        if ((Io->Read(C, 0, Ct1Mmu) & (Ct1Abort | Ct1Faults)) != Ct1Abort) return Ct1Uncertain;
        Io->Write(C, 0, Ct1Mmuc, 1);
        Io->Write(C, 1, Ct1Start, 0);
        Io->Write(C, 1, Ct1End, UINT32_MAX);
    }
    if ((!Reuse || Dirty) && !V3d42FlushTranslations(Io)) return Ct1Uncertain;
    Count = (Status >> 16) & 255;
    Io->Write(C, 0, Ct1IrqClear, Ct1TfuDone);
    Io->Write(C, 0, Ct1TfuIia, Regs[1]);
    Io->Write(C, 0, Ct1TfuIca, Regs[2]);
    Io->Write(C, 0, Ct1TfuIis, Regs[3]);
    Io->Write(C, 0, Ct1TfuIua, Regs[4]);
    Io->Write(C, 0, Ct1TfuIoa, Regs[6]);
    Io->Write(C, 0, Ct1TfuIos, Regs[7]);
    Io->Write(C, 0, Ct1TfuCoef0, Regs[8]);
    /* V3D 4.x reads COEF1..3 only when COEF0 selects them. */
    if (Regs[8] & (1u << 31))
        for (unsigned I = 1; I < 4; ++I) Io->Write(C, 0, Ct1TfuCoef0 + 4 * I, Regs[8 + I]);
    Io->Barrier();
    /* IOC raises the shared hub line, which no ISR claims; completion is polled through CVTCT. */
    Io->Write(C, 0, Ct1TfuIcfg, Regs[0] & ~1u);
    if (!Io->Wait(C, 0, Ct1Tfu, 0x00ff0001u, ((Count + 1) & 255) << 16) ||
        (Io->Read(C, 0, Ct1Mmu) & (Ct1Abort | Ct1Faults)) != Ct1Abort)
        return Ct1Uncertain;
    Io->Write(C, 0, Ct1IrqClear, Ct1TfuDone);
    Io->Barrier();
    return Ct1Complete;
}

static inline CT1_RESULT
V3d42RunQueuesPipeline(const CT1_IO *Io, uint32_t Pfn, const CL42_HEADER *Bin,
                       uint32_t RclStart, uint32_t RclEnd,
                       CT1_RESIDENCY *Resident, int Dirty, CT1_BIN *Binned, int Clean)
{
    uint32_t Frame, Base, Start, End, Tfu, Mask, Pending, BinCount = 0;
    uint32_t Sources = Bin ? 7u : Ct1FrameDone;
    void *C = Io->Context;

    int WasBinned = Binned && Binned->Submitted;
    if (WasBinned)
    {
        if (!Resident || !Resident->Active || Resident->Pfn != Pfn || Dirty || !Bin ||
            Binned->End != Bin->BclEnd ||
            !Io->Wait(C, 1, Ct1IrqStatus, Ct1FlushDone, Ct1FlushDone) ||
            !Io->Wait(C, 1, Ct1Bfc, 255, (Binned->Count + 1) & 255) ||
            !Io->Wait(C, 1, Ct1Cs0Current, UINT32_MAX, Binned->End)) return Ct1Uncertain;
    }
    if (Resident && Resident->Active && Resident->Pfn != Pfn &&
        V3d42ReleaseNative(Io, Resident) != Ct1Complete) return Ct1Uncertain;
    int Reuse = Resident && Resident->Active;
    Frame = Io->Read(C, 1, Ct1Rfc);
    Base = Io->Read(C, 0, Ct1Base);
    Tfu = Io->Read(C, 0, Ct1Tfu);
    if (Frame == UINT32_MAX || Base == UINT32_MAX || (Tfu & 1) || !(Tfu & 0x3f00) ||
        (Io->Read(C, 1, Ct1Csd) & 15) || Io->Read(C, 1, Ct1Pcs) ||
        Io->Read(C, 1, Ct1Cs0Current) != Io->Read(C, 1, Ct1Cs0End) ||
        Io->Read(C, 1, Ct1Cs1Current) != Io->Read(C, 1, Ct1Cs1End) ||
        (Reuse ? ((Io->Read(C, 0, Ct1Mmu) & (Ct1Abort | Ct1Faults | 0x80)) != Ct1Abort ||
              (Io->Read(C, 0, Ct1Mmuc) & 5) != 1 || Base != Pfn) :
             (Io->Read(C, 0, Ct1Mmu) || Io->Read(C, 0, Ct1Mmuc))) ||
        (Io->Read(C, 1, Ct1Cache) & 0x101))
        return Reuse ? Ct1Uncertain : Ct1Rejected;
    Start = Io->Read(C, 1, Ct1Start);
    End = Io->Read(C, 1, Ct1End);
    Mask = Io->Read(C, 1, Ct1IrqMask);
    Pending = Io->Read(C, 1, Ct1IrqStatus);
    if (Pending == UINT32_MAX || (Pending & ~Mask)) return Ct1Rejected;
    if (Bin)
    {
        BinCount = Io->Read(C, 1, Ct1Bfc);
        if (BinCount == UINT32_MAX || (Pending & Ct1OutOfMemory))
            return Ct1Rejected;
    }
    Io->Barrier();
    if (!Reuse)
    {
        if (Resident) *Resident = (CT1_RESIDENCY){Base, Start, End, Pfn, Mask, 1};
        Io->Write(C, 0, Ct1Base, Pfn);
        if (Io->Read(C, 0, Ct1Base) != Pfn) return Ct1Uncertain;
        Io->Write(C, 0, Ct1Mmu, Ct1Abort);
        if ((Io->Read(C, 0, Ct1Mmu) & (Ct1Abort | Ct1Faults)) != Ct1Abort)
            return Ct1Uncertain;
        Io->Write(C, 0, Ct1Mmuc, 1);
        Io->Write(C, 1, Ct1Start, 0);
        Io->Write(C, 1, Ct1End, UINT32_MAX);
    }
    if ((!Reuse || Dirty) && !V3d42FlushTranslations(Io)) return Ct1Uncertain;
    Io->Write(C, 1, Ct1Cache, 1);
    Io->Write(C, 1, Ct1SliceInvalidate, 0x0f0f0f0f);
    if ((Mask & Sources) != Sources)
    {
        Io->Write(C, 1, Ct1IrqMaskSet, Sources);
        if ((Io->Read(C, 1, Ct1IrqMask) & Sources) != Sources) return Ct1Uncertain;
    }
    if (Bin && !WasBinned)
    {
        if (Resident) Io->Write(C, 1, Ct1IrqClear, Ct1FlushDone | 4);
        Io->Write(C, 1, 0x30c, 0);
        Io->Write(C, 1, 0x170, Bin->Qma);
        Io->Write(C, 1, 0x174, Bin->Qms);
        Io->Write(C, 1, 0x15c, Bin->Qts | 2);
        Io->Write(C, 1, 0x160, Bin->BclStart);
        Io->Barrier();
        Io->Write(C, 1, 0x168, Bin->BclEnd);
        if ((Resident && !Io->Wait(C, 1, Ct1IrqStatus, Ct1FlushDone, Ct1FlushDone)) ||
            !Io->Wait(C, 1, Ct1Bfc, 255, (BinCount + 1) & 255) ||
            !Io->Wait(C, 1, Ct1Cs0Current, UINT32_MAX, Bin->BclEnd) ||
            !Io->Wait(C, 1, Ct1Pcs, UINT32_MAX, 0) ||
            (Io->Read(C, 1, Ct1IrqStatus) & 4) ||
            (Io->Read(C, 0, Ct1Mmu) & (Ct1Abort | Ct1Faults)) != Ct1Abort)
            return Ct1Uncertain;
    }
    if (WasBinned) Binned->Submitted = 0;
    if (Bin)
    {
        Io->Write(C, 1, Ct1Cache, 1);
        Io->Write(C, 1, Ct1SliceInvalidate, 0x0f0f0f0f);
    }
    if (Resident) Io->Write(C, 1, Ct1IrqClear, Ct1FrameDone);
    Io->Write(C, 1, Ct1Qba, RclStart);
    Io->Barrier();
    Io->Write(C, 1, Ct1Qea, RclEnd);
    int Overlapped = Resident && !Clean && Io->BinNext && Io->BinNext(C);
    if ((Resident && !Io->Wait(C, 1, Ct1IrqStatus, Ct1FrameDone, Ct1FrameDone)) ||
        !Io->Wait(C, 1, Ct1Rfc, 255, (Frame + 1) & 255)) return Ct1Uncertain;
    if ((!Overlapped && !Io->Wait(C, 1, Ct1Pcs, UINT32_MAX, 0)) ||
        !Io->Wait(C, 1, Ct1Cs1Current, UINT32_MAX, RclEnd) ||
        (Io->Read(C, 0, Ct1Mmu) & (Ct1Abort | Ct1Faults)) != Ct1Abort)
        return Ct1Uncertain;
    if (Clean)
    {
        Io->Write(C, 1, Ct1Cache, 0x100);
        if (!Io->Wait(C, 1, Ct1Cache, 0x100, 0)) return Ct1Uncertain;
        Io->Write(C, 1, Ct1Cache, 5);
        if (!Io->Wait(C, 1, Ct1Cache, 1, 0) ||
            (Io->Read(C, 0, Ct1Mmu) & (Ct1Abort | Ct1Faults)) != Ct1Abort) return Ct1Uncertain;
    }
    if (!Resident)
    {
        Io->Write(C, 1, Ct1Start, Start);
        Io->Write(C, 1, Ct1End, End);
        Io->Write(C, 0, Ct1Mmuc, 0);
        Io->Write(C, 0, Ct1Mmu, 0);
        if (Io->Read(C, 0, Ct1Mmuc) || Io->Read(C, 0, Ct1Mmu)) return Ct1Uncertain;
        Io->Write(C, 0, Ct1Base, Base);
        if (Io->Read(C, 0, Ct1Base) != Base) return Ct1Uncertain;
    }
    Io->Write(C, 1, Ct1IrqClear, Overlapped ? Ct1FrameDone : Sources & ~(Resident ? 0u : Pending));
    if (!Resident && (Mask & Sources) != Sources)
    {
        if (Io->Read(C, 1, Ct1IrqStatus) & Sources & ~Mask) return Ct1Uncertain;
        Io->Write(C, 1, Ct1IrqMaskClear, Sources & ~Mask);
    }
    Io->Barrier();
    return Ct1Complete;
}

static inline int
V3d42BeginBin(const CT1_IO *Io, const CL42_HEADER *Bin, CT1_BIN *State)
{
    void *Context = Io->Context;
    uint32_t Count = Io->Read(Context, 1, Ct1Bfc);
    if (State->Submitted || !Bin->Qms || Bin->BclStart == Bin->BclEnd || Count == UINT32_MAX ||
        Io->Read(Context, 1, Ct1Cs0Current) != Io->Read(Context, 1, Ct1Cs0End) ||
        (Io->Read(Context, 1, Ct1IrqStatus) & 4) ||
        (Io->Read(Context, 0, Ct1Mmu) & (Ct1Abort | Ct1Faults)) != Ct1Abort) return 0;
    *State = (CT1_BIN){Count, Bin->BclEnd, 1};
    Io->Write(Context, 1, Ct1IrqClear, Ct1FlushDone | 4);
    Io->Write(Context, 1, 0x30c, 0);
    Io->Write(Context, 1, Ct1Cache, 1);
    Io->Write(Context, 1, Ct1SliceInvalidate, 0x0f0f0f0f);
    Io->Write(Context, 1, 0x170, Bin->Qma);
    Io->Write(Context, 1, 0x174, Bin->Qms);
    Io->Write(Context, 1, 0x15c, Bin->Qts | 2);
    Io->Write(Context, 1, 0x160, Bin->BclStart);
    Io->Barrier();
    Io->Write(Context, 1, 0x168, Bin->BclEnd);
    return 1;
}

static inline CT1_RESULT
V3d42RunNativePipeline(const CT1_IO *Io, const CL42_HEADER *Bin, uint32_t *Table,
                       uint64_t TableBus, CT1_RESIDENCY *Resident, int Dirty, CT1_BIN *Binned, int Clean)
{
    if (!Table || (TableBus & 4095) || TableBus >= (UINT64_C(1) << 40)) return Ct1Rejected;
    return V3d42RunQueuesPipeline(Io, (uint32_t)(TableBus >> 12), Bin,
                                  Bin->RclStart, Bin->RclEnd, Resident, Dirty, Binned, Clean);
}

static inline CT1_RESULT
V3d42RunQueues(const CT1_IO *Io, uint32_t Pfn, const CL42_HEADER *Bin,
               uint32_t RclStart, uint32_t RclEnd)
{
    return V3d42RunQueuesPipeline(Io, Pfn, Bin, RclStart, RclEnd, NULL, 0, NULL, 1);
}
