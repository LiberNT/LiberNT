/*
 * PROJECT:     LiberNT graphics host tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Exercise the V3D 4.2 TFU job runner against a register model
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */
#undef NDEBUG
#include <assert.h>
#include <string.h>
#include "../../../drivers/directx/rpi4v3d/ct1_clear.h"

typedef struct
{
    uint32_t Reg[2][0x1240 / 4];
    uint32_t Written[2][0x1240 / 4];
    unsigned Writes, Kicks, Flushes, BusyReads, SlowKick, Hang, FaultOnKick, Polls;
    uint32_t KickPfn;
} MODEL;

static uint32_t Read(void *C, int Core, unsigned Reg)
{
    MODEL *M = C;
    if (!Core && Reg == Ct1Tfu && M->BusyReads)
    {
        --M->BusyReads;
        return M->Reg[0][Reg / 4] | 1;
    }
    return M->Reg[Core][Reg / 4];
}

static void Write(void *C, int Core, unsigned Reg, uint32_t Value)
{
    MODEL *M = C;
    ++M->Writes;
    ++M->Written[Core][Reg / 4];
    if (!Core && Reg == Ct1Mmuc && Value == 3)
    {
        ++M->Flushes;
        M->Reg[0][Reg / 4] = 1;
        return;
    }
    if (!Core && Reg == Ct1Mmu)
    {
        M->Reg[0][Reg / 4] = Value & ~4u;
        return;
    }
    if (!Core && Reg == Ct1IrqClear)
    {
        M->Reg[0][Ct1IrqStatus / 4] &= ~Value;
        return;
    }
    if (Core && Reg == Ct1IrqMaskSet) { M->Reg[1][Ct1IrqMask / 4] |= Value; return; }
    if (Core && Reg == Ct1IrqMaskClear) { M->Reg[1][Ct1IrqMask / 4] &= ~Value; return; }
    M->Reg[Core][Reg / 4] = Value;
    if (!Core && Reg == Ct1TfuIcfg)
    {
        assert(!(Value & 1));
        assert((M->Reg[0][Ct1Mmu / 4] & (Ct1Abort | Ct1Faults)) == Ct1Abort && M->Reg[0][Ct1Mmuc / 4] == 1);
        ++M->Kicks;
        M->KickPfn = M->Reg[0][Ct1Base / 4];
        M->BusyReads = M->SlowKick;
        if (M->FaultOnKick) M->Reg[0][Ct1Mmu / 4] |= 1u << 20;
        if (!M->Hang)
        {
            uint32_t Count = ((M->Reg[0][Ct1Tfu / 4] >> 16) + 1) & 255;
            M->Reg[0][Ct1Tfu / 4] = (M->Reg[0][Ct1Tfu / 4] & ~0x00ff0000u) | (Count << 16);
            if (Value & 1) M->Reg[0][Ct1IrqStatus / 4] |= Ct1TfuDone;
        }
    }
}

static int Wait(void *C, int Core, unsigned Reg, uint32_t Mask, uint32_t Value)
{
    MODEL *M = C;
    for (unsigned I = 0; I < 16; ++I)
    {
        ++M->Polls;
        if ((Read(C, Core, Reg) & Mask) == Value) return 1;
    }
    return 0;
}

static void Barrier(void) {}

static void Reset(MODEL *M)
{
    memset(M, 0, sizeof(*M));
    M->Reg[0][Ct1Tfu / 4] = (7u << 16) | (16u << 8);
    M->Reg[0][Ct1Base / 4] = 42;
    M->Reg[1][Ct1Start / 4] = 0x1111;
    M->Reg[1][Ct1End / 4] = 0x2222;
    M->Reg[1][Ct1IrqMask / 4] = 7;
}

static const uint32_t Job[12] = {0x40, 0x20001000, 0, 0x40, 0, 0, 0x20100000, (64u << 16) | 64u,
                                 0, 0x11, 0x22, 0x33};

int main(void)
{
    MODEL M;
    CT1_IO Io = {&M, Read, Write, Wait, Barrier, NULL};
    CT1_RESIDENCY Resident;
    uint32_t Regs[12];

    Reset(&M);
    memset(&Resident, 0, sizeof(Resident));
    assert(V3d42RunTfu(&Io, 0x1234, Job, &Resident, 0) == Ct1Complete);
    assert(M.Kicks == 1 && M.KickPfn == 0x1234 && M.Flushes == 1);
    assert(Resident.Active && Resident.Pfn == 0x1234 && Resident.Base == 42 &&
           Resident.Start == 0x1111 && Resident.End == 0x2222 && Resident.Mask == 7);
    assert(M.Reg[1][Ct1Start / 4] == 0 && M.Reg[1][Ct1End / 4] == UINT32_MAX);
    assert(M.Reg[0][Ct1TfuIia / 4] == Job[1] && M.Reg[0][Ct1TfuIca / 4] == Job[2] &&
           M.Reg[0][Ct1TfuIis / 4] == Job[3] && M.Reg[0][Ct1TfuIua / 4] == Job[4] &&
           M.Reg[0][Ct1TfuIoa / 4] == Job[6] && M.Reg[0][Ct1TfuIos / 4] == Job[7] &&
           M.Reg[0][Ct1TfuIcfg / 4] == Job[0]);
    assert(!M.Written[0][(Ct1TfuCoef0 + 4) / 4] && !M.Written[0][(Ct1TfuCoef0 + 12) / 4]);
    assert(((M.Reg[0][Ct1Tfu / 4] >> 16) & 255) == 8 && !(M.Reg[0][Ct1IrqStatus / 4] & Ct1TfuDone));

    assert(V3d42RunTfu(&Io, 0x1234, Job, &Resident, 0) == Ct1Complete);
    assert(M.Kicks == 2 && M.Flushes == 1);
    assert(V3d42RunTfu(&Io, 0x1234, Job, &Resident, 1) == Ct1Complete);
    assert(M.Kicks == 3 && M.Flushes == 2);
    memcpy(Regs, Job, sizeof(Regs));
    Regs[0] |= 1;
    assert(V3d42RunTfu(&Io, 0x1234, Regs, &Resident, 0) == Ct1Complete);
    assert(M.Kicks == 4 && M.Reg[0][Ct1TfuIcfg / 4] == Job[0] && !(M.Reg[0][Ct1IrqStatus / 4] & Ct1TfuDone));

    memcpy(Regs, Job, sizeof(Regs));
    Regs[8] = 1u << 31;
    assert(V3d42RunTfu(&Io, 0x1234, Regs, &Resident, 0) == Ct1Complete);
    assert(M.Reg[0][(Ct1TfuCoef0 + 4) / 4] == 0x11 && M.Reg[0][(Ct1TfuCoef0 + 8) / 4] == 0x22 &&
           M.Reg[0][(Ct1TfuCoef0 + 12) / 4] == 0x33);

    assert(V3d42RunTfu(&Io, 0x5678, Job, &Resident, 0) == Ct1Complete);
    assert(M.KickPfn == 0x5678 && Resident.Pfn == 0x5678 && Resident.Base == 42 && M.Flushes == 3);
    assert(V3d42ReleaseNative(&Io, &Resident) == Ct1Complete);
    assert(!Resident.Active && M.Reg[0][Ct1Base / 4] == 42 && !M.Reg[0][Ct1Mmu / 4] &&
           !M.Reg[0][Ct1Mmuc / 4] && M.Reg[1][Ct1Start / 4] == 0x1111 && M.Reg[1][Ct1End / 4] == 0x2222);

    Reset(&M);
    memset(&Resident, 0, sizeof(Resident));
    M.Reg[1][Ct1Start / 4] = 0;
    M.Reg[1][Ct1End / 4] = UINT32_MAX;
    assert(V3d42RunTfu(&Io, 0x1234, Job, &Resident, 0) == Ct1Complete);
    assert(M.Kicks == 1 && Resident.Active && !Resident.Start && Resident.End == UINT32_MAX);
    assert(V3d42ReleaseNative(&Io, &Resident) == Ct1Complete);
    assert(!M.Reg[1][Ct1Start / 4] && M.Reg[1][Ct1End / 4] == UINT32_MAX);

    Reset(&M);
    for (unsigned Field = 0; Field < 4; ++Field)
    {
        unsigned Writes = M.Writes;
        memset(&Resident, 0, sizeof(Resident));
        memcpy(Regs, Job, sizeof(Regs));
        if (Field == 0) Regs[5] = 1;
        if (Field == 1) Regs[1] = 0;
        if (Field == 2) Regs[6] = 0;
        if (Field == 3) Regs[7] = 64;
        assert(V3d42RunTfu(&Io, 0x1234, Regs, &Resident, 0) == Ct1Rejected);
        assert(M.Writes == Writes && !Resident.Active);
    }
    assert(V3d42RunTfu(&Io, 0, Job, &Resident, 0) == Ct1Rejected && !M.Writes);

    Reset(&M);
    memset(&Resident, 0, sizeof(Resident));
    M.Reg[0][Ct1Tfu / 4] |= 1;
    assert(V3d42RunTfu(&Io, 0x1234, Job, &Resident, 0) == Ct1Rejected && !M.Writes && !Resident.Active);
    M.Reg[0][Ct1Tfu / 4] &= ~0x3f01u;
    assert(V3d42RunTfu(&Io, 0x1234, Job, &Resident, 0) == Ct1Rejected && !M.Writes);
    M.Reg[0][Ct1Tfu / 4] |= 16u << 8;
    M.Reg[0][Ct1Mmu / 4] = Ct1Abort;
    assert(V3d42RunTfu(&Io, 0x1234, Job, &Resident, 0) == Ct1Rejected && !M.Writes);

    Reset(&M);
    memset(&Resident, 0, sizeof(Resident));
    assert(V3d42RunTfu(&Io, 0x1234, Job, &Resident, 0) == Ct1Complete);
    M.Reg[0][Ct1Tfu / 4] |= 1;
    assert(V3d42RunTfu(&Io, 0x1234, Job, &Resident, 0) == Ct1Uncertain && M.Kicks == 1);

    Reset(&M);
    memset(&Resident, 0, sizeof(Resident));
    M.SlowKick = 3;
    assert(V3d42RunTfu(&Io, 0x1234, Job, &Resident, 0) == Ct1Complete && M.Polls == 2 + 4);

    Reset(&M);
    memset(&Resident, 0, sizeof(Resident));
    M.Hang = 1;
    assert(V3d42RunTfu(&Io, 0x1234, Job, &Resident, 0) == Ct1Uncertain && M.Kicks == 1 && M.Polls == 2 + 16);

    Reset(&M);
    memset(&Resident, 0, sizeof(Resident));
    M.FaultOnKick = 1;
    assert(V3d42RunTfu(&Io, 0x1234, Job, &Resident, 0) == Ct1Uncertain && M.Kicks == 1);

    Reset(&M);
    memset(&Resident, 0, sizeof(Resident));
    M.Reg[0][Ct1Tfu / 4] = (255u << 16) | (16u << 8);
    assert(V3d42RunTfu(&Io, 0x1234, Job, &Resident, 0) == Ct1Complete);
    assert(!((M.Reg[0][Ct1Tfu / 4] >> 16) & 255));
    return 0;
}
