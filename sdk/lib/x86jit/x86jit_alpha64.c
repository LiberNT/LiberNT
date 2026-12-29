/*
 * PROJECT:     LiberNT Alpha64 Unified x86 DBT Library (sdk/lib/x86jit)
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     Stage 1 implementation: Alpha EV6/EV67 amask capability probing,
 *              SAS64 32 MB MMU-guarded guest RAM with A20 folding & PrepareGuestWrite,
 *              and Tier 0 fast486 execution driver.
 */

#define WIN32_NO_STATUS
#include <windef.h>
#include <winbase.h>
#include <string.h>
#include "x86jit_alpha64.h"

/* Container lookup from PFAST486_STATE -> PX86JIT_ENGINE */
#define ENGINE_FROM_CPU(CpuPtr) \
    ((PX86JIT_ENGINE)((PUCHAR)(CpuPtr) - FIELD_OFFSET(X86JIT_ENGINE, Cpu)))

VOID X86JitDetectAlphaCaps(X86JIT_ALPHA_CAPS *Caps)
{
    if (!Caps) return;
    memset(Caps, 0, sizeof(*Caps));
#if defined(__alpha__)
    ULONG64 raw = 0;
    /* Alpha amask CLEARS bits for implemented extensions (0 = supported, 1 = absent)
     * Bit 0 (0x1) = BWX, Bit 1 (0x2) = FIX, Bit 2 (0x4) = CIX, Bit 8 (0x100) = MVI */
    __asm__ __volatile__("amask %1, %0" : "=r"(raw) : "r"(0x107ULL));
    Caps->AmaskRaw = raw;
    Caps->HasBwx = ((raw & 0x001ULL) == 0) ? TRUE : FALSE;
    Caps->HasFix = ((raw & 0x002ULL) == 0) ? TRUE : FALSE;
    Caps->HasCix = ((raw & 0x004ULL) == 0) ? TRUE : FALSE;
    Caps->HasMvi = ((raw & 0x100ULL) == 0) ? TRUE : FALSE;
#else
    Caps->AmaskRaw = 0;
    Caps->HasBwx = TRUE;
    Caps->HasFix = TRUE;
    Caps->HasCix = TRUE;
    Caps->HasMvi = TRUE;
#endif
}

BOOL X86JitSasInit(PX86JIT_SAS64 Sas)
{
    SIZE_T totalSize;
    PUCHAR base;
    DWORD oldProt = 0;

    if (!Sas) return FALSE;
    memset(Sas, 0, sizeof(*Sas));

    totalSize = X86JIT_SAS64_GUARD_SIZE + X86JIT_SAS64_SIZE + X86JIT_SAS64_GUARD_SIZE;
    base = (PUCHAR)VirtualAlloc(NULL, totalSize, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
    if (!base) return FALSE;

    /* Lock lower and upper 64 KB guard bands as PAGE_NOACCESS */
    VirtualProtect(base, X86JIT_SAS64_GUARD_SIZE, PAGE_NOACCESS, &oldProt);
    VirtualProtect(base + X86JIT_SAS64_GUARD_SIZE + X86JIT_SAS64_SIZE,
                   X86JIT_SAS64_GUARD_SIZE, PAGE_NOACCESS, &oldProt);

    Sas->RawAlloc   = base;
    Sas->GuestBase  = base + X86JIT_SAS64_GUARD_SIZE;
    Sas->GuestSize  = X86JIT_SAS64_SIZE;
    Sas->A20Enabled = TRUE;
    Sas->PlanarVga  = FALSE;
    return TRUE;
}

VOID X86JitSasDestroy(PX86JIT_SAS64 Sas)
{
    if (!Sas) return;
    if (Sas->RawAlloc)
    {
        VirtualFree(Sas->RawAlloc, 0, MEM_RELEASE);
        Sas->RawAlloc = NULL;
        Sas->GuestBase = NULL;
    }
}

VOID X86JitSasSetA20(PX86JIT_SAS64 Sas, BOOLEAN Enabled)
{
    if (!Sas) return;
    Sas->A20Enabled = Enabled ? TRUE : FALSE;
}

VOID X86JitSetA20(PX86JIT_ENGINE Engine, BOOLEAN Enabled)
{
    BOOLEAN prev;
    if (!Engine) return;
    prev = Engine->Sas.A20Enabled;
    Engine->Sas.A20Enabled = Enabled ? TRUE : FALSE;
    if (prev != Engine->Sas.A20Enabled)
    {
        /* Flush any compiled JIT blocks in HMA alias window 0x100000..0x10FFFF */
        X86JitTier1InvalidateRange(Engine, X86JIT_SAS64_HMA_START, X86JIT_SAS64_HMA_SIZE);
    }
}

VOID X86JitUnprotectPages(PX86JIT_ENGINE Engine, ULONG NormAddr, ULONG Length)
{
    PX86JIT_SAS64 sas;
    ULONG pStart, pEnd, p;
    DWORD oldProt = 0;

    if (!Engine || !Engine->Sas.GuestBase || Length == 0) return;
    sas = &Engine->Sas;
    if (NormAddr >= sas->GuestSize) return;
    if (Length > sas->GuestSize - NormAddr) Length = sas->GuestSize - NormAddr;

    pStart = NormAddr / X86JIT_SAS64_PAGE_SIZE;
    pEnd   = (NormAddr + Length - 1) / X86JIT_SAS64_PAGE_SIZE;
    for (p = pStart; p <= pEnd && p < X86JIT_SAS64_NUM_PAGES; p++)
    {
        if (sas->PageProtected[p])
        {
            VirtualProtect(sas->GuestBase + p * X86JIT_SAS64_PAGE_SIZE,
                           X86JIT_SAS64_PAGE_SIZE, PAGE_READWRITE, &oldProt);
            sas->PageProtected[p] = 0;
            /* Also unprotect A20=0 alias view at 0x100000+ if p < 8 (first 64 KB) */
            if (p < 8)
            {
                VirtualProtect(sas->GuestBase + X86JIT_SAS64_HMA_START + p * X86JIT_SAS64_PAGE_SIZE,
                               X86JIT_SAS64_PAGE_SIZE, PAGE_READWRITE, &oldProt);
            }
        }
    }
}

ULONG X86JitSasNormalizeAddr(const X86JIT_SAS64 *Sas, ULONG PhysAddr)
{
    if (Sas && !Sas->A20Enabled)
        PhysAddr &= ~(1U << 20);
    return PhysAddr;
}

BOOL X86JitPrepareGuestWrite(PX86JIT_ENGINE Engine, ULONG PhysAddr, ULONG Length)
{
    ULONG norm;
    if (!Engine || !Engine->Sas.GuestBase) return FALSE;
    if (Length == 0) return TRUE;

    norm = X86JitSasNormalizeAddr(&Engine->Sas, PhysAddr);
    if (norm >= Engine->Sas.GuestSize || Length > Engine->Sas.GuestSize - norm)
        return FALSE;

    /* Unprotect PAGE_READONLY pages & invalidate overlapping JIT blocks before host write */
    X86JitUnprotectPages(Engine, norm, Length);
    X86JitTier1InvalidateRange(Engine, norm, Length);
    return TRUE;
}

VOID X86JitSasRead(const X86JIT_SAS64 *Sas, ULONG PhysAddr, PVOID Buffer, ULONG Size)
{
    PUCHAR dst = (PUCHAR)Buffer;
    ULONG addr;

    if (!Sas || !Sas->GuestBase || !Buffer || Size == 0) return;

    if (Sas->A20Enabled && PhysAddr < Sas->GuestSize && Size <= Sas->GuestSize - PhysAddr)
    {
        memcpy(dst, Sas->GuestBase + PhysAddr, Size);
        return;
    }

    for (ULONG i = 0; i < Size; i++)
    {
        addr = X86JitSasNormalizeAddr(Sas, PhysAddr + i);
        dst[i] = (addr < Sas->GuestSize) ? Sas->GuestBase[addr] : 0xFF;
    }
}

VOID X86JitSasWrite(PX86JIT_ENGINE Engine, ULONG PhysAddr, LPCVOID Buffer, ULONG Size)
{
    const UCHAR *src = (const UCHAR *)Buffer;
    PX86JIT_SAS64 sas;
    ULONG addr;

    if (!Engine || !Engine->Sas.GuestBase || !Buffer || Size == 0) return;
    sas = &Engine->Sas;

    if (sas->A20Enabled && PhysAddr < sas->GuestSize && Size <= sas->GuestSize - PhysAddr)
    {
        ULONG p0 = PhysAddr / X86JIT_SAS64_PAGE_SIZE;
        ULONG p1 = (PhysAddr + Size - 1) / X86JIT_SAS64_PAGE_SIZE;
        if (sas->PageProtected[p0] || (p1 != p0 && sas->PageProtected[p1]))
            X86JitUnprotectPages(Engine, PhysAddr, Size);
        if (sas->PageHasJit[p0] || (p1 != p0 && sas->PageHasJit[p1]))
            X86JitTier1InvalidateRange(Engine, PhysAddr, Size);
        memcpy(sas->GuestBase + PhysAddr, src, Size);
        return;
    }

    for (ULONG i = 0; i < Size; i++)
    {
        addr = X86JitSasNormalizeAddr(sas, PhysAddr + i);
        if (addr < sas->GuestSize)
        {
            if (sas->PageProtected[addr / X86JIT_SAS64_PAGE_SIZE])
                X86JitUnprotectPages(Engine, addr, 1);
            if (sas->PageHasJit[addr / X86JIT_SAS64_PAGE_SIZE])
                X86JitTier1InvalidateRange(Engine, addr, 1);
            sas->GuestBase[addr] = src[i];
        }
    }
}

/* -------------------------------------------------------------------------
 * fast486 Tier 0 Callbacks
 * ------------------------------------------------------------------------- */
static VOID FASTCALL X86JitFast486MemRead(PFAST486_STATE State, ULONG Address, PVOID Buffer, ULONG Size)
{
    PX86JIT_ENGINE eng = ENGINE_FROM_CPU(State);
    X86JitSasRead(&eng->Sas, Address, Buffer, Size);
}

static VOID FASTCALL X86JitFast486MemWrite(PFAST486_STATE State, ULONG Address, PVOID Buffer, ULONG Size)
{
    PX86JIT_ENGINE eng = ENGINE_FROM_CPU(State);
    X86JitSasWrite(eng, Address, Buffer, Size);
}

static VOID FASTCALL X86JitFast486IoRead(PFAST486_STATE State, USHORT Port, PVOID Buffer, ULONG DataCount, UCHAR DataSize)
{
    PX86JIT_ENGINE eng = ENGINE_FROM_CPU(State);
    if (eng->OnIoRead)
        eng->OnIoRead(eng, Port, Buffer, DataCount, DataSize);
    else if (Buffer && DataCount && DataSize)
        memset(Buffer, 0xFF, (SIZE_T)DataCount * DataSize);
}

static VOID FASTCALL X86JitFast486IoWrite(PFAST486_STATE State, USHORT Port, PVOID Buffer, ULONG DataCount, UCHAR DataSize)
{
    PX86JIT_ENGINE eng = ENGINE_FROM_CPU(State);
    if (eng->OnIoWrite)
        eng->OnIoWrite(eng, Port, Buffer, DataCount, DataSize);
}

static VOID FASTCALL X86JitFast486Bop(PFAST486_STATE State, UCHAR BopCode)
{
    PX86JIT_ENGINE eng = ENGINE_FROM_CPU(State);
    eng->BopCount++;
    if (eng->OnBop)
        eng->OnBop(eng, BopCode);
}

static UCHAR FASTCALL X86JitFast486IntAck(PFAST486_STATE State)
{
    PX86JIT_ENGINE eng = ENGINE_FROM_CPU(State);
    if (eng->OnIntAck)
        return eng->OnIntAck(eng);
    return 0;
}

BOOL X86JitInit(PX86JIT_ENGINE Engine,
                X86JIT_CPU_MODE Mode,
                X86JIT_MEM_POLICY MemPolicy,
                X86JIT_BOP_HANDLER OnBop,
                X86JIT_IO_READ_HANDLER OnIoRead,
                X86JIT_IO_WRITE_HANDLER OnIoWrite,
                X86JIT_INT_ACK_HANDLER OnIntAck,
                PVOID UserContext)
{
    if (!Engine) return FALSE;
    memset(Engine, 0, sizeof(*Engine));

    Engine->Mode        = Mode;
    Engine->MemPolicy   = MemPolicy;
    Engine->OnBop       = OnBop;
    Engine->OnIoRead    = OnIoRead;
    Engine->OnIoWrite   = OnIoWrite;
    Engine->OnIntAck    = OnIntAck;
    Engine->UserContext = UserContext;

    X86JitDetectAlphaCaps(&Engine->AlphaCaps);
    if (!X86JitSasInit(&Engine->Sas))
        return FALSE;

    Fast486Initialize(&Engine->Cpu,
                      X86JitFast486MemRead,
                      X86JitFast486MemWrite,
                      X86JitFast486IoRead,
                      X86JitFast486IoWrite,
                      X86JitFast486Bop,
                      X86JitFast486IntAck,
                      NULL,
                      NULL);
    Engine->JitEnabled = X86JitTier1Init(Engine) ? TRUE : FALSE;
    return TRUE;
}

VOID X86JitDestroy(PX86JIT_ENGINE Engine)
{
    if (!Engine) return;
    X86JitTier1Destroy(Engine);
    X86JitSasDestroy(&Engine->Sas);
}

VOID X86JitReset(PX86JIT_ENGINE Engine)
{
    if (!Engine) return;
    Fast486Reset(&Engine->Cpu);
}

VOID X86JitStep(PX86JIT_ENGINE Engine)
{
    if (!Engine) return;
    Fast486StepInto(&Engine->Cpu);
    Engine->StepsExecuted++;
}

VOID X86JitRun(PX86JIT_ENGINE Engine, ULONG64 MaxSteps)
{
    if (!Engine) return;
    Engine->Running = TRUE;
    while (Engine->Running && !Engine->Cpu.Halted)
    {
        if (Engine->JitEnabled && X86JitTier1TryExec(Engine))
        {
            if (MaxSteps && Engine->StepsExecuted >= MaxSteps)
                break;
            continue;
        }
        Fast486StepInto(&Engine->Cpu);
        Engine->StepsExecuted++;
        Engine->Tier1.Tier0FallbackInstrs++;
        if (MaxSteps && Engine->StepsExecuted >= MaxSteps)
            break;
    }
}

VOID X86JitStop(PX86JIT_ENGINE Engine)
{
    if (!Engine) return;
    Engine->Running = FALSE;
}
