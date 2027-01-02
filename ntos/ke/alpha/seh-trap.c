/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Bind bounded native exception dispatch to real OSF trap frames
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */
#include <ntifs.h>
#include <ndk/ketypes.h>
#include <internal/alpha/interrupt.h>
#include "seh-catalog.h"
#include "trap-state.h"
#include <string.h>

static AlphaSehEnvironment Environments[64];
static AlphaSehEnvironment *ActiveEnvironments[64];
static const AlphaSehLease *ActiveImages[64];
static unsigned SehReady[64];
static AlphaMemoryFaultResolver MemoryResolvers[64];
static void *MemoryResolverContexts[64];
static AlphaExceptionDispatchHook ExceptionHooks[64];
extern void KiAlphaSetTrapHandler(int (*)(KTRAP_FRAME *, void *), void *);
extern void KiAlphaRaiseStatusTrap(void);

static int ReadStack(void *Context, uintptr_t Address, void *Output, size_t Bytes)
{
    const AlphaSehEnvironment *E = Context;
    if (Address < E->StackLow || Address > E->StackHigh || Bytes > E->StackHigh - Address) return 0;
    memcpy(Output, (const void *)Address, Bytes);
    return 1;
}

static int Dispatch(KTRAP_FRAME *Frame, void *Context)
{
    unsigned Cpu = KeGetCurrentProcessorNumber();
    AlphaSehFault Fault = {0};
    AlphaSehStatus Status;
    AlphaSehEnvironment *E;
    const AlphaSehLease *Images;
    const CONTEXT *Previous;
    CONTEXT Target;
    int64_t Code = (int64_t)Frame->Context.IntA0;
    (void)Context;
    if (Cpu >= 64 || !__atomic_load_n(&SehReady[Cpu], __ATOMIC_ACQUIRE)) return 0;
    E = ActiveEnvironments[Cpu];
    Images = ActiveImages[Cpu];
    if (!E) return 0;
    if (ExceptionHooks[Cpu]) return ExceptionHooks[Cpu](Frame, E, Images);
    if (Frame->Pal.Ps & 8) return 0;
    if (Frame->EntryKind == AlphaInstruction)
    {
        if (Frame->Arguments[0] != 2 || Frame->Context.Fir < 4) return 0;
        if (Frame->Context.Fir - 4 == (uintptr_t)KiAlphaRaiseStatusTrap)
        {
            if (Code != (int64_t)(int32_t)Code) return 0;
            Fault.Code = (uint32_t)(int32_t)Code;
            Fault.Flags = 1u;
        }
        else if (Code == -1) Fault.Code = (uint32_t)STATUS_INTEGER_OVERFLOW;
        else if (Code == -2) Fault.Code = (uint32_t)STATUS_INTEGER_DIVIDE_BY_ZERO;
        else if (Code == (int64_t)(int32_t)STATUS_ASSERTION_FAILURE) Fault.Code = (uint32_t)STATUS_ASSERTION_FAILURE;
        else return 0;
        Fault.Address = Frame->Context.Fir - 4;
        if (!Fault.Flags) memcpy(Fault.Parameters, Frame->Arguments, sizeof(Fault.Parameters));
    }
    else if (Frame->EntryKind == AlphaMemory)
    {
        uint64_t Csr = Frame->Arguments[1], Access = Frame->Arguments[2];
        int32_t Result;
        if (!MemoryResolvers[Cpu] || Access > 1 || Csr > 4 || Csr == 3 ||
            (Csr == 2 && Access != 0) || (Csr == 4 && Access != 1) ||
            !(Images ? AlphaSehCatalogMemoryAccess(Images, &Frame->Context, Frame->Arguments[0], (unsigned)Access) :
                AlphaSehMemoryAccess(E, &Frame->Context, Frame->Arguments[0], (unsigned)Access))) return 0;
        Result = MemoryResolvers[Cpu](MemoryResolverContexts[Cpu], Frame->Arguments[0], (unsigned)Access);
        if (Result == STATUS_SUCCESS) return 1;
        if (Result != STATUS_ACCESS_VIOLATION) return 0;
        Fault.Address = Frame->Context.Fir;
        Fault.Code = (uint32_t)STATUS_ACCESS_VIOLATION;
        Fault.Parameters[0] = Access; Fault.Parameters[1] = Frame->Arguments[0];
    }
    else return 0;
    Previous = E->FaultContext;
    E->FaultContext = &Frame->Context;
    if (Images)
    {
        AlphaSehThread Thread = {E->StackLow, E->StackHigh, E->Ops, E->ResolveScopes,
            E->ResolveCallback, E->ResolverContext, E->FaultContext, E->CommitUnwind};
        Status = AlphaSehCatalogDispatch(Images, &Thread, &Fault, &Frame->Context, &Target);
    }
    else Status = AlphaSehDispatch(E, &Fault, &Frame->Context, &Target);
    E->FaultContext = Previous;
    if (Status == AlphaSehContinue) return 1;
    if (Status != AlphaSehSuccess) return 0;
    if (E->CommitUnwind && !E->CommitUnwind(E->ResolverContext, &Target)) return 0;
    if (Target.Psr != Frame->Pal.Ps) return 0;
    {
        KI_ALPHA_INTERRUPT_STATE ReturnState = KiAlphaSaveAndDisableInterrupts();
        Target.Psr = (Target.Psr & ~7u) | (ULONG)ReturnState.Ipl;
        Frame->Pal.Ps = Target.Psr;
    }
    Frame->Context = Target;
    Frame->Flags = ALPHA_UNWIND_TRAP;
    return 1;
}

int KiAlphaSetMemoryFaultResolver(AlphaMemoryFaultResolver Resolver, void *Context)
{
    unsigned Cpu = KeGetCurrentProcessorNumber();
    register uint64_t Ps __asm__("$0");
    if (Cpu || KiAlphaTrapDepth() || KeGetPcr()->CurrentIrql != HIGH_LEVEL ||
        !__atomic_load_n(&SehReady[Cpu], __ATOMIC_ACQUIRE)) return 0;
    __asm__ __volatile__("call_pal 0x36" : "=r"(Ps) : : "$1", "$22", "$23", "$24", "$25", "memory");
    if (Ps != 7) return 0;
    MemoryResolverContexts[Cpu] = Context;
    MemoryResolvers[Cpu] = Resolver;
    return 1;
}

AlphaMemoryFaultResolver KiAlphaGetMemoryFaultResolver(void **Context)
{
    unsigned Cpu = KeGetCurrentProcessorNumber();
    if (Cpu >= 64 || !__atomic_load_n(&SehReady[Cpu], __ATOMIC_ACQUIRE))
    {
        if (Context) *Context = NULL;
        return NULL;
    }
    if (Context) *Context = MemoryResolverContexts[Cpu];
    return MemoryResolvers[Cpu];
}

const AlphaSehLease *KiAlphaGetSehImages(void)
{
    unsigned Cpu = KeGetCurrentProcessorNumber();
    return Cpu < 64 && __atomic_load_n(&SehReady[Cpu], __ATOMIC_ACQUIRE) ? ActiveImages[Cpu] : NULL;
}

int KiAlphaSetExceptionDispatchHook(AlphaExceptionDispatchHook Hook)
{
    unsigned Cpu = KeGetCurrentProcessorNumber();
    register uint64_t Ps __asm__("$0");
    if (Cpu >= 64 || !Hook || KiAlphaTrapDepth() || KeGetPcr()->CurrentIrql != HIGH_LEVEL ||
        !__atomic_load_n(&SehReady[Cpu], __ATOMIC_ACQUIRE)) return 0;
    __asm__ __volatile__("call_pal 0x36" : "=r"(Ps) : : "$1", "$22", "$23", "$24", "$25", "memory");
    if (Ps != 7) return 0;
    ExceptionHooks[Cpu] = Hook;
    return 1;
}

AlphaSehEnvironment *KiAlphaGetSehEnvironment(void)
{
    unsigned Cpu = KeGetCurrentProcessorNumber();
    return Cpu < 64 && __atomic_load_n(&SehReady[Cpu], __ATOMIC_ACQUIRE) ? ActiveEnvironments[Cpu] : NULL;
}

int KiAlphaActivateSehContext(AlphaSehEnvironment *E, const AlphaSehLease *Images,
                             AlphaTrapStack *From, AlphaTrapStack *To)
{
    unsigned Cpu = KeGetCurrentProcessorNumber();
    AlphaSehEnvironment *Base;
    if (Cpu >= 64 || !E || !__atomic_load_n(&SehReady[Cpu], __ATOMIC_ACQUIRE)) return 0;
    Base = Environments + Cpu;
    if (E->Image.ImageBase != Base->Image.ImageBase || E->Image.ImageSize != Base->Image.ImageSize ||
        E->Records != Base->Records || E->PcStates != Base->PcStates || E->PcStateCount != Base->PcStateCount ||
        E->Gp != Base->Gp || E->FaultContext ||
        E->StackLow >= E->StackHigh || ((E->StackLow | E->StackHigh) & 15)) return 0;
    if (To && (To->Low != E->StackLow || To->High != E->StackHigh)) return 0;
    if (Images)
    {
        const AlphaSehImage *Image = AlphaSehCatalogLookup(Images, E->Image.ImageBase);
        if (!Image || Image->Image.ImageBase != E->Image.ImageBase ||
            Image->Image.ImageSize != E->Image.ImageSize || Image->Gp != E->Gp) return 0;
    }
    if (!KiAlphaSelectTrapStack(From, To)) return 0;
    ActiveImages[Cpu] = Images;
    ActiveEnvironments[Cpu] = E;
    return 1;
}

int KiAlphaActivateSehEnvironment(AlphaSehEnvironment *E)
{
    return KiAlphaActivateSehContext(E, NULL, NULL, NULL);
}

int KiAlphaEnableSeh(const void *Image, size_t Bytes, uint64_t Gp)
{
    unsigned Cpu = KeGetCurrentProcessorNumber();
    const KPCR *Pcr = KeGetPcr();
    AlphaSehOps Ops = {ReadStack, NULL, NULL};
    if (Cpu >= 64 || KiAlphaTrapDepth() || Pcr->Boot.Self != (uintptr_t)Pcr || Pcr->Boot.Magic != ALPHA_BOOT_PCR_MAGIC ||
        Pcr->Boot.Version != 1 || Pcr->Boot.Size != sizeof(Pcr->Boot)) return 0;
    __atomic_store_n(&SehReady[Cpu], 0, __ATOMIC_RELEASE);
    MemoryResolvers[Cpu] = NULL; MemoryResolverContexts[Cpu] = NULL;
    ExceptionHooks[Cpu] = NULL;
    Ops.Context = Environments + Cpu;
    if (AlphaSehInitialize(Image, Bytes, Gp, Pcr->Boot.KernelStackBaseVa,
        Pcr->Boot.KernelStackTopVa, &Ops, Environments + Cpu) != AlphaSehSuccess) return 0;
    ActiveEnvironments[Cpu] = Environments + Cpu;
    ActiveImages[Cpu] = NULL;
    __atomic_store_n(&SehReady[Cpu], 1, __ATOMIC_RELEASE);
    KiAlphaSetTrapHandler(Dispatch, NULL);
    return 1;
}
