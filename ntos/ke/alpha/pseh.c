/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Bind bootstrap lexical filters to native frame reconstruction
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */
#include <ntifs.h>
#include <ndk/ketypes.h>
#include <reactos/alpha/pseh.h>
#include "seh-catalog.h"
#include "trap-state.h"
#include <string.h>

#if !defined(__ALPHA_NATIVE_PSEH__) || __ALPHA_NATIVE_PSEH__ != 2
#error "Alpha lexical runtime requires the qualified descriptor compiler profile"
#endif

typedef struct AlphaPsehState
{
    AlphaSehEnvironment *Environment;
    AlphaPsehRegistration *Head;
    PKTHREAD Owner;
    unsigned Cpu;
    AlphaSehLease Images;
    unsigned Retiring, SwitchKind;
    AlphaTrapStack Traps;
    const EXCEPTION_RECORD *FaultRecord;
} AlphaPsehState;

static AlphaPsehState States[64];
static AlphaPsehState ThreadStates[1024];
static AlphaSehEnvironment ThreadEnvironments[1024];
static volatile LONG PsehThreadTableLock;
static AlphaPsehState *ActiveStates[64];
static AlphaPsehState *PendingFrom[64];
static void (*PendingCompletion[64])(PKTHREAD, PKTHREAD);
extern int KiAlphaEnableSeh(const void *, size_t, uint64_t);
extern int KiAlphaValidateTrapReturn(const KTRAP_FRAME *, uint64_t);

static int Owned(const AlphaPsehState *S, uintptr_t Address, size_t Bytes)
{
    const AlphaSehEnvironment *E = S->Environment;
    return E && Address >= E->StackLow && Address <= E->StackHigh && Bytes <= E->StackHigh - Address;
}

static AlphaPsehState *Current(void)
{
    unsigned Cpu = KeGetCurrentProcessorNumber();
    AlphaPsehState *S = Cpu < 64 ? ActiveStates[Cpu] : NULL;
    if (!S || !S->Environment || S->Cpu != Cpu || KiAlphaGetSehEnvironment() != S->Environment ||
        KeGetCurrentPrcb()->CurrentThread != S->Owner) return NULL;
    if (S != States + Cpu && (!S->Owner || S->Owner->StackLimit != S->Environment->StackLow ||
        (uintptr_t)S->Owner->StackBase != S->Environment->StackHigh || !KiAlphaTrapStackBound(&S->Traps))) return NULL;
    return S;
}

static int Node(const AlphaPsehState *S, const AlphaPsehRegistration *R)
{
    return !((uintptr_t)R & 7) && Owned(S, (uintptr_t)R, sizeof(*R)) && R->Active == 1 &&
        !(R->Frame & 15) && Owned(S, R->Frame, 0);
}

static int Read(void *Opaque, uintptr_t Address, void *Output, size_t Bytes)
{
    AlphaPsehState *S = Opaque;
    if (Current() != S || !Owned(S, Address, Bytes)) return 0;
    memcpy(Output, (const void *)Address, Bytes);
    return 1;
}

static int Resolve(void *Opaque, const AlphaSehFrame *F, AlphaSehScope *Scopes, size_t *Count)
{
    AlphaPsehState *S = Opaque;
    AlphaPsehRegistration *R = S->Head;
    size_t Seen = 0, Used = 0, Capacity = *Count;
    if (Current() != S) return 0;
    while (R)
    {
        if (++Seen > ALPHA_SEH_MAX_SCOPES || !Node(S, R)) return 0;
        if (F->Unwind->FrameBytes && R->Frame == F->Base)
        {
            uintptr_t Offset = (uintptr_t)R - F->Base;
            if ((uintptr_t)R < F->Base || Offset > F->Unwind->FrameBytes ||
                sizeof(*R) > F->Unwind->FrameBytes - Offset || Used >= Capacity) return 0;
            Scopes[Used++] = (AlphaSehScope){R->Begin, R->End, R->Callback, R->Target};
        }
        R = R->Previous;
    }
    *Count = Used;
    return 1;
}

static int Callback(void *Opaque, uint64_t Raw, uint64_t *Code)
{
    const AlphaPsehState *S = Opaque;
    if (!(Raw & 1)) { *Code = Raw; return 1; }
    Raw -= 1;
    if ((Raw & 7) || !Owned(S, Raw, 16)) return 0;
    {
        const uint64_t *Descriptor = (const uint64_t *)(uintptr_t)Raw;
        if (!Owned(S, Descriptor[0], 0)) return 0;
        *Code = Descriptor[1];
    }
    return 1;
}

static int ValidCallback(AlphaPsehState *S, uintptr_t Raw)
{
    uint64_t Code;
    const AlphaRuntimeFunction *Function;
    const AlphaRuntimeView *View = &S->Environment->Image;
    if (!Callback(S, Raw, &Code)) return 0;
    if (S->Images.Catalog)
    {
        const AlphaSehImage *Image = AlphaSehCatalogLookup(&S->Images, Code);
        if (!Image) return 0;
        View = &Image->Image;
    }
    return AlphaRuntimeLookup(View, Code, &Function) == AlphaRuntimeSuccess &&
        Function->BeginAddress == Code;
}

static long Invoke(void *Opaque, uintptr_t Function, const AlphaSehFault *Fault, uintptr_t Frame, int Unwind)
{
    AlphaPsehState *S = Opaque;
    AlphaPsehRegistration *R = S->Head;
    EXCEPTION_RECORD Record = {0};
    EXCEPTION_POINTERS Information;
    CONTEXT Context;
    unsigned Seen = 0;
    long Result;
    if (Current() != S || !S->Environment->FaultContext) __builtin_trap();
    while (R && (R->Callback != Function || R->Frame != Frame))
    {
        if (++Seen > ALPHA_SEH_MAX_SCOPES || !Node(S, R)) __builtin_trap();
        R = R->Previous;
    }
    if (!R || !Node(S, R) || !ValidCallback(S, Function)) __builtin_trap();
    if (S->FaultRecord)
    {
        Record = *S->FaultRecord;
        if (Record.NumberParameters > EXCEPTION_MAXIMUM_PARAMETERS)
            Record.NumberParameters = EXCEPTION_MAXIMUM_PARAMETERS;
        Record.ExceptionFlags |= Unwind ? EXCEPTION_UNWINDING : 0;
        R->Code = (uint32_t)Record.ExceptionCode;
    }
    else
    {
        R->Code = Fault->Code;
        Record.ExceptionCode = Fault->Code;
        Record.ExceptionFlags = Fault->Flags | (Unwind ? EXCEPTION_UNWINDING : 0);
        Record.ExceptionAddress = (PVOID)(uintptr_t)Fault->Address;
        if (Fault->Code == (uint32_t)STATUS_ACCESS_VIOLATION && !(Fault->Flags & EXCEPTION_NONCONTINUABLE))
        {
            Record.NumberParameters = 2;
            Record.ExceptionInformation[0] = Fault->Parameters[0];
            Record.ExceptionInformation[1] = Fault->Parameters[1];
        }
    }
    Context = *S->Environment->FaultContext;
    Information.ExceptionRecord = &Record;
    Information.ContextRecord = &Context;
    if (Unwind)
    {
        AlphaPsehRegistration *Last;
        do
        {
            Last = S->Head;
            if (!Last || !Node(S, Last)) __builtin_trap();
            S->Head = Last->Previous; Last->Active = 0;
        } while (Last != R);
    }
    Result = ((AlphaPsehFilter)Function)(&Information, Unwind);
    if (Result == -1 && !Unwind) *(CONTEXT *)S->Environment->FaultContext = Context;
    return Result;
}

static int Commit(void *Opaque, const CONTEXT *Target)
{
    AlphaPsehState *S = Opaque;
    AlphaPsehRegistration *R = S->Head, *Selected = NULL;
    unsigned Seen = 0;
    if (Current() != S) return 0;
    while (R)
    {
        if (++Seen > ALPHA_SEH_MAX_SCOPES || !Node(S, R)) return 0;
        if (R->Frame == Target->IntSp && R->Target == Target->Fir) { Selected = R; break; }
        R = R->Previous;
    }
    if (!Selected) return 0;
    while (S->Head)
    {
        R = S->Head; S->Head = R->Previous; R->Active = 0;
        if (R == Selected) return 1;
    }
    return 0;
}

int AlphaPsehPush(AlphaPsehRegistration *R)
{
    AlphaPsehState *S = Current();
    if (!S || !Owned(S, (uintptr_t)R, sizeof(*R)) || R->Active || (R->Frame & 15) ||
        !Owned(S, R->Frame, 0) || R->Begin >= R->End || !ValidCallback(S, R->Callback)) return 0;
    R->Previous = S->Head; R->Active = 1; S->Head = R;
    return 1;
}

void AlphaPsehFinish(AlphaPsehRegistration *R, int Abnormal)
{
    AlphaPsehState *S = Current();
    if (!S || !Owned(S, (uintptr_t)R, sizeof(*R))) __builtin_trap();
    if (!R->Active) return;
    if (S->Head != R || !Node(S, R)) __builtin_trap();
    S->Head = R->Previous; R->Active = 0;
    if (!R->Target)
    {
        if (!ValidCallback(S, R->Callback)) __builtin_trap();
        ((AlphaPsehFilter)R->Callback)(NULL, Abnormal ? 1 : 2);
    }
}

void AlphaPsehPop(AlphaPsehRegistration *R)
{
    AlphaPsehFinish(R, 1);
}

int KiAlphaEnablePseh(const void *Image, size_t Bytes, uint64_t Gp)
{
    unsigned Cpu = KeGetCurrentProcessorNumber();
    AlphaPsehState *S;
    unsigned Index;
    if (Cpu >= 64 || (ActiveStates[Cpu] && (ActiveStates[Cpu]->Head || ActiveStates[Cpu]->Images.Catalog))) return 0;
    for (Index = 0; Index < 1024; ++Index)
        if (ThreadStates[Index].Owner && ThreadStates[Index].Cpu == Cpu) return 0;
    if (!KiAlphaEnableSeh(Image, Bytes, Gp)) return 0;
    S = States + Cpu;
    S->Environment = KiAlphaGetSehEnvironment(); S->Head = NULL;
    S->Owner = KeGetCurrentPrcb()->CurrentThread;
    S->Cpu = Cpu; ActiveStates[Cpu] = S;
    S->Environment->ResolveScopes = Resolve; S->Environment->ResolveCallback = Callback;
    S->Environment->ResolverContext = S; S->Environment->CommitUnwind = Commit;
    S->Environment->Ops.Read = Read; S->Environment->Ops.Invoke = Invoke; S->Environment->Ops.Context = S;
    return 1;
}

static AlphaPsehState *FindThread(PKTHREAD Thread)
{
    unsigned Index;
    if (!Thread) return NULL;
    for (Index = 0; Index < 1024; ++Index)
        if (ThreadStates[Index].Owner == Thread) return ThreadStates + Index;
    return NULL;
}

int KiAlphaPsehThreadRegistered(PKTHREAD Thread)
{
    return FindThread(Thread) != NULL;
}

static int ThreadBounds(PKTHREAD Thread, uint64_t *Low, uint64_t *High)
{
    uintptr_t Address = (uintptr_t)Thread;
    const uint64_t Base = UINT64_C(0xfffffc0000000000), Limit = UINT64_C(0xfffffffffffff000);
    if (!Thread || (Address & 7) || Address < Base || Address >= Limit || sizeof(*Thread) > Limit - Address ||
        (Thread->Header.Type & KOBJECT_TYPE_MASK) != ThreadObject) return 0;
    *Low = Thread->StackLimit; *High = (uintptr_t)Thread->StackBase;
    return *Low >= Base && *High <= Limit && *High > *Low &&
        *High - *Low >= KERNEL_STACK_SIZE && *High - *Low <= KERNEL_LARGE_STACK_SIZE &&
        !((*Low | *High) & 15);
}

static int InitialUserThreadValid(PKTHREAD Thread, uint64_t Low, uint64_t High)
{
    PKTRAP_FRAME Trap;
    uintptr_t ExpectedSp, Teb;
    if (High - Low < sizeof(KSWITCH_FRAME) + sizeof(KSTART_FRAME) + sizeof(KTRAP_FRAME) + 48) return 0;
    Trap = (PKTRAP_FRAME)(uintptr_t)(High - (sizeof(KTRAP_FRAME) + 48));
    ExpectedSp = (uintptr_t)Trap - (sizeof(KSWITCH_FRAME) + sizeof(KSTART_FRAME));
    Teb = (uintptr_t)Thread->Teb;
    return Thread->PreviousMode == UserMode && Thread->TrapFrame == Trap &&
        (uintptr_t)Thread->KernelStack == ExpectedSp &&
        (!Teb || (Teb >= 0x10000 && Teb < (UINT64_C(1) << 42) && !(Teb & 15))) &&
        Trap->EntryKind == AlphaSyscall && Trap->Pal.Ps == 8 && !Trap->Previous && !Trap->Flags &&
        Trap->Unique == Teb && Trap->UserSp == Trap->Context.IntSp &&
        KiAlphaValidateTrapReturn(Trap, High);
}

int KiAlphaPsehThreadContextValid(PKTHREAD Thread)
{
    AlphaPsehState *S = FindThread(Thread);
    uint64_t Low, High;
    if (!Thread) return 0;
    if (S) return (Thread->Running ? S->Cpu == KeGetCurrentProcessorNumber() : S->Cpu < 64) && KiAlphaTrapStackValid(&S->Traps);
    if (Thread->PreviousMode == KernelMode && !Thread->TrapFrame) return 1;
    return ThreadBounds(Thread, &Low, &High) && InitialUserThreadValid(Thread, Low, High);
}

int KiAlphaPsehNeedsInitialFrame(PKTHREAD Thread)
{
    AlphaPsehState *S = FindThread(Thread);
    return !S || !S->SwitchKind;
}

static int LifecycleAllowed(const AlphaPsehState *S)
{
    register uint64_t Ps __asm__("$0");
    if (!S || S->Cpu >= 64 || KiAlphaTrapDepth() || KeGetPcr()->CurrentIrql != HIGH_LEVEL) return 0;
    __asm__ __volatile__("call_pal 0x36" : "=r"(Ps) : : "$1", "$22", "$23", "$24", "$25", "memory");
    return Ps == 7;
}

NTSTATUS KiAlphaPsehAdoptImages(AlphaSehLease *Images)
{
    AlphaPsehState *S = Current();
    AlphaSehLease Previous;
    if (!LifecycleAllowed(S)) return STATUS_NOT_SUPPORTED;
    if (S->Head || S->Environment->FaultContext) return STATUS_DEVICE_BUSY;
    if (Images && (Images == &S->Images || !Images->Catalog || !Images->Snapshot)) return STATUS_INVALID_PARAMETER;
    Previous = S->Images;
    S->Images = Images ? *Images : (AlphaSehLease){0};
    if (!KiAlphaActivateSehContext(S->Environment, S->Images.Catalog ? &S->Images : NULL,
        NULL, S == States + S->Cpu ? NULL : &S->Traps))
    { S->Images = Previous; return STATUS_NOT_SUPPORTED; }
    if (Images) *Images = (AlphaSehLease){0};
    if (Previous.Catalog && AlphaSehCatalogRelease(&Previous) != AlphaSehCatalogSuccess) __builtin_trap();
    return STATUS_SUCCESS;
}

static NTSTATUS RegisterThread(AlphaPsehState *CurrentState, PKTHREAD Thread)
{
    AlphaPsehState *S = NULL;
    uint64_t Low, High;
    unsigned Index;
    int InitialUser;
    if (!CurrentState || !CurrentState->Owner) return STATUS_NOT_SUPPORTED;
    if (!ThreadBounds(Thread, &Low, &High) || FindThread(Thread) || Thread->State == Terminated)
        return STATUS_INVALID_PARAMETER;
    InitialUser = InitialUserThreadValid(Thread, Low, High);
    if (!InitialUser && (Thread->PreviousMode != KernelMode || Thread->TrapFrame))
        return STATUS_INVALID_PARAMETER;
    if (InitialUser && Thread == CurrentState->Owner) return STATUS_INVALID_PARAMETER;
    if (Thread == CurrentState->Owner && CurrentState->Head) return STATUS_DEVICE_BUSY;
    while (__atomic_exchange_n(&PsehThreadTableLock, 1, __ATOMIC_ACQUIRE) != 0)
        __asm__ __volatile__("mb" ::: "memory");
    for (Index = 0; Index < 1024; ++Index)
    {
        AlphaPsehState *Other = ThreadStates + Index;
        if (!Other->Owner) { if (!S) S = Other; continue; }
        if (Other->Retiring) continue;
        if (Low < Other->Environment->StackHigh && Other->Environment->StackLow < High)
        {
            __atomic_store_n(&PsehThreadTableLock, 0, __ATOMIC_RELEASE);
            return STATUS_INVALID_PARAMETER;
        }
    }
    if (!S)
    {
        __atomic_store_n(&PsehThreadTableLock, 0, __ATOMIC_RELEASE);
        return STATUS_INSUFFICIENT_RESOURCES;
    }
    if (CurrentState->Images.Catalog)
    {
        const AlphaSehImage *Image;
        if (AlphaSehCatalogAcquire(CurrentState->Images.Catalog, &S->Images) != AlphaSehCatalogSuccess)
        {
            __atomic_store_n(&PsehThreadTableLock, 0, __ATOMIC_RELEASE);
            return STATUS_NOT_SUPPORTED;
        }
        Image = AlphaSehCatalogLookup(&S->Images, CurrentState->Environment->Image.ImageBase);
        if (!Image || Image->Image.ImageBase != CurrentState->Environment->Image.ImageBase ||
            Image->Image.ImageSize != CurrentState->Environment->Image.ImageSize || Image->Gp != CurrentState->Environment->Gp)
        {
            __atomic_store_n(&PsehThreadTableLock, 0, __ATOMIC_RELEASE);
            if (AlphaSehCatalogRelease(&S->Images) != AlphaSehCatalogSuccess) __builtin_trap();
            return STATUS_NOT_SUPPORTED;
        }
    }
    Index = (unsigned)(S - ThreadStates);
    ThreadEnvironments[Index] = *CurrentState->Environment;
    S->Environment = ThreadEnvironments + Index; S->Owner = Thread; S->Cpu = CurrentState->Cpu; S->Head = NULL;
    S->Environment->StackLow = Low; S->Environment->StackHigh = High;
    S->Environment->FaultContext = NULL; S->Environment->ResolverContext = S; S->Environment->Ops.Context = S;
    S->Traps.Owner = Thread; S->Traps.Low = Low; S->Traps.High = High;
    S->Traps.Depth = 0; S->Traps.ZwDepth = 0;
    if (InitialUser)
    {
        S->Traps.Depth = 1;
        S->Traps.Entries[0] = (AlphaTrapEntry){
            .Frame = Thread->TrapFrame,
            .PreviousThreadFrame = NULL,
            .Kind = AlphaSyscall,
            .Mode = UserMode,
            .PreviousMode = KernelMode,
            .Published = TRUE,
            .ContinuePending = FALSE,
            .ServiceState = AlphaServiceNormal
        };
    }
    __atomic_store_n(&PsehThreadTableLock, 0, __ATOMIC_RELEASE);
    return STATUS_SUCCESS;
}

NTSTATUS KiAlphaPsehRegisterThread(PKTHREAD Thread)
{
    AlphaPsehState *S = Current();
    return LifecycleAllowed(S) ? RegisterThread(S, Thread) : STATUS_NOT_SUPPORTED;
}

NTSTATUS KiAlphaPsehBindCurrentThread(void)
{
    AlphaPsehState *Old = Current(), *S;
    if (!LifecycleAllowed(Old)) return STATUS_NOT_SUPPORTED;
    S = FindThread(Old->Owner);
    if (!S || S->Cpu != Old->Cpu || Old->Head || Old->Environment->FaultContext) return STATUS_DEVICE_BUSY;
    if (!KiAlphaActivateSehContext(S->Environment, S->Images.Catalog ? &S->Images : NULL, NULL, &S->Traps))
        return STATUS_NOT_SUPPORTED;
    ActiveStates[Old->Cpu] = S;
    if (Old != S && Old == States + Old->Cpu && Old->Images.Catalog &&
        AlphaSehCatalogRelease(&Old->Images) != AlphaSehCatalogSuccess) __builtin_trap();
    return STATUS_SUCCESS;
}

NTSTATUS KiAlphaPsehUnregisterThread(PKTHREAD Thread)
{
    AlphaPsehState *CurrentState = Current(), *S;
    if (!LifecycleAllowed(CurrentState) || !Thread) return STATUS_NOT_SUPPORTED;
    S = FindThread(Thread);
    if (!S) return STATUS_INVALID_PARAMETER;
    if (S->Cpu != CurrentState->Cpu || S == CurrentState || S->Head || S->Retiring || PendingFrom[S->Cpu] == S ||
        S->Environment->FaultContext || S->Traps.Depth || Thread->Running)
        return STATUS_DEVICE_BUSY;
    if (S->Images.Catalog && AlphaSehCatalogRelease(&S->Images) != AlphaSehCatalogSuccess) return STATUS_NOT_SUPPORTED;
    memset(S->Environment, 0, sizeof(*S->Environment)); memset(S, 0, sizeof(*S));
    return STATUS_SUCCESS;
}

static void SyncStackBounds(AlphaPsehState *S, uint64_t Low, uint64_t High)
{
    if (Low != S->Environment->StackLow || High != S->Environment->StackHigh)
    {
        int64_t Delta = (int64_t)High - (int64_t)S->Environment->StackHigh;
        unsigned i;
        for (i = 0; i < S->Traps.Depth; ++i)
        {
            if (S->Traps.Entries[i].Frame)
            {
                S->Traps.Entries[i].Frame = (PKTRAP_FRAME)((uintptr_t)S->Traps.Entries[i].Frame + Delta);
                if (S->Traps.Entries[i].Frame->Previous)
                    S->Traps.Entries[i].Frame->Previous = (PKTRAP_FRAME)((uintptr_t)S->Traps.Entries[i].Frame->Previous + Delta);
            }
            if (S->Traps.Entries[i].PreviousThreadFrame)
                S->Traps.Entries[i].PreviousThreadFrame = (PKTRAP_FRAME)((uintptr_t)S->Traps.Entries[i].PreviousThreadFrame + Delta);
        }
        S->Environment->StackLow = Low;
        S->Environment->StackHigh = High;
        S->Traps.Low = Low;
        S->Traps.High = High;
    }
}

static int PrepareSwitch(PKTHREAD From, PKTHREAD To, unsigned Kind, int Initial,
                         void (*Complete)(PKTHREAD, PKTHREAD))
{
    AlphaPsehState *S, *Next;
    uint64_t Low, High;
    unsigned Cpu = KeGetCurrentProcessorNumber();
    if (Cpu >= 64) return 0;
    if (!KiAlphaGetSehEnvironment()) return Kind == 1 && !KiAlphaTrapDepth();
    S = ActiveStates[Cpu]; Next = FindThread(To);
    if (S && From->State == Terminated)
    {
        S->Retiring = 1;
        if (S->Environment)
            S->Environment->FaultContext = NULL;
    }
    if (!S || S != FindThread(From) || S->Owner != From || S->Cpu != Cpu || PendingFrom[Cpu] ||
        S->Environment != KiAlphaGetSehEnvironment() ||
        (S->SwitchKind && S->SwitchKind != Kind) || (S->Retiring && From->State != Terminated) ||
        (!S->Retiring && From->State == Terminated) || !ThreadBounds(From, &Low, &High))
        return 0;
    SyncStackBounds(S, Low, High);
    if (!Next && Kind == 2 && Initial)
    {
        if (!NT_SUCCESS(RegisterThread(S, To)))
            return 0;
        Next = FindThread(To);
    }
    if (!Next || Next == S || Next->Retiring ||
        (Next->SwitchKind && Next->SwitchKind != Kind) ||
        !ThreadBounds(To, &Low, &High))
        return 0;
    SyncStackBounds(Next, Low, High);
    Next->Cpu = Cpu;
    if (!KiAlphaActivateSehContext(Next->Environment, Next->Images.Catalog ? &Next->Images : NULL,
        &S->Traps, &Next->Traps))
        return 0;
    S->SwitchKind = Next->SwitchKind = Kind;
    PendingFrom[Cpu] = S; PendingCompletion[Cpu] = Complete;
    ActiveStates[Cpu] = Next;
    return 1;
}

int KiAlphaPsehPrepareSwitch(PKTHREAD From, PKTHREAD To)
{
    if (KeGetCurrentThread() != From) return 0;
    return PrepareSwitch(From, To, 1, 0, NULL);
}

int KiAlphaPsehPrepareSchedulerSwitch(PKTHREAD From, PKTHREAD To, int Initial,
                                    void (*Complete)(PKTHREAD, PKTHREAD))
{
    if (!Complete || KeGetCurrentThread() != To) return 0;
    return PrepareSwitch(From, To, 2, Initial, Complete);
}

int KiAlphaPsehRundownThread(PKTHREAD Thread)
{
    AlphaPsehState *S = Current();
    if (!S || S != FindThread(Thread) || S->Owner != Thread || S->Cpu >= 64 ||
        S->Retiring || Thread->State != Terminated) return 0;
    if (S->Environment)
        S->Environment->FaultContext = NULL;
    S->Retiring = 1;
    return 1;
}

void KiAlphaPsehCompleteSwitch(PKTHREAD From)
{
    unsigned Cpu = KeGetCurrentProcessorNumber();
    AlphaPsehState *S, *Old;
    void (*Complete)(PKTHREAD, PKTHREAD);
    uintptr_t Sp;
    if (!KiAlphaGetSehEnvironment()) return;
    S = Current(); Old = Cpu < 64 ? PendingFrom[Cpu] : NULL;
    __asm__ __volatile__("mov $30,%0" : "=r"(Sp) : : "memory");
    if (!S || !Old || S == Old || Old->Owner != From || S->Cpu != Cpu || Old->Cpu != Cpu ||
        !Owned(S, Sp, 1) || Owned(Old, Sp, 1) || !KiAlphaTrapStackBound(&S->Traps) || S->Environment->FaultContext)
        __builtin_trap();
    Complete = PendingCompletion[Cpu];
    PendingFrom[Cpu] = NULL; PendingCompletion[Cpu] = NULL;
    if (Old->Retiring)
    {
        if (From->State != Terminated || !Complete) __builtin_trap();
        if (Old->Images.Catalog && AlphaSehCatalogRelease(&Old->Images) != AlphaSehCatalogSuccess)
            __builtin_trap();
        From->TrapFrame = NULL;
        memset(Old->Environment, 0, sizeof(*Old->Environment)); memset(Old, 0, sizeof(*Old));
    }
    if (Complete) Complete(From, S->Owner);
}

int KiAlphaPsehEmpty(void)
{
    AlphaPsehState *S = Current();
    return S && !S->Head;
}

AlphaSehStatus KiAlphaPsehDispatchRecord(AlphaSehEnvironment *E, const AlphaSehLease *Images,
    uint64_t StartPc, const EXCEPTION_RECORD *Record, CONTEXT *InOutContext, int *Unwound)
{
    AlphaPsehState *S = Current();
    const CONTEXT *PrevContext;
    const EXCEPTION_RECORD *PrevRecord = NULL;
    AlphaSehFault Fault = {0};
    CONTEXT Target;
    AlphaSehStatus Status;
    if (!E || !Record || !InOutContext || !Unwound) return AlphaSehInvalidArgument;
    *Unwound = 0;
    if (S && S->Environment != E) S = NULL;
    Fault.Address = StartPc;
    Fault.Code = (uint32_t)Record->ExceptionCode;
    Fault.Flags = (Record->ExceptionFlags & EXCEPTION_NONCONTINUABLE) ? 1u : 0u;
    if (Record->NumberParameters > 0) Fault.Parameters[0] = Record->ExceptionInformation[0];
    if (Record->NumberParameters > 1) Fault.Parameters[1] = Record->ExceptionInformation[1];
    if (Record->NumberParameters > 2) Fault.Parameters[2] = Record->ExceptionInformation[2];
    PrevContext = E->FaultContext;
    E->FaultContext = InOutContext;
    if (S) { PrevRecord = S->FaultRecord; S->FaultRecord = Record; }
    if (Images)
    {
        AlphaSehThread Thread = {E->StackLow, E->StackHigh, E->Ops, E->ResolveScopes,
            E->ResolveCallback, E->ResolverContext, E->FaultContext, E->CommitUnwind};
        Status = AlphaSehCatalogDispatch(Images, &Thread, &Fault, InOutContext, &Target);
    }
    else Status = AlphaSehDispatch(E, &Fault, InOutContext, &Target);
    if (S) S->FaultRecord = PrevRecord;
    E->FaultContext = PrevContext;
    if (Status == AlphaSehContinue) return AlphaSehContinue;
    if (Status != AlphaSehSuccess) return Status;
    if (E->CommitUnwind && !E->CommitUnwind(E->ResolverContext, &Target)) return AlphaSehBadStack;
    *InOutContext = Target;
    *Unwound = 1;
    return AlphaSehSuccess;
}
