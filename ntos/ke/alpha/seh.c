/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Bounded native Alpha frame reconstruction and scoped dispatch
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */
#include "seh.h"

static uint32_t Read32(const unsigned char *P)
{
    return (uint32_t)P[0] | (uint32_t)P[1] << 8 | (uint32_t)P[2] << 16 | (uint32_t)P[3] << 24;
}

static int ImageSpan(const AlphaSehEnvironment *E, uint64_t Address, uint64_t Bytes)
{
    return Address >= E->Image.ImageBase && Address - E->Image.ImageBase <= E->Image.ImageSize &&
           Bytes <= E->Image.ImageSize - (Address - E->Image.ImageBase);
}

static int StackSpan(const AlphaSehEnvironment *E, uint64_t Address, uint64_t Bytes)
{
    return Address >= E->StackLow && Address <= E->StackHigh && Bytes <= E->StackHigh - Address;
}

static int Executable(const AlphaSehEnvironment *E, uint64_t Address)
{
    const unsigned char *Image = (const unsigned char *)E->Image.ImageBase;
    size_t Index;
    if ((Address & 3) || !ImageSpan(E, Address, 4)) return 0;
    for (Index = 0; Index < E->SectionCount; ++Index)
    {
        const unsigned char *S = Image + E->SectionOffset + Index * 40;
        uint64_t Start = E->Image.ImageBase + Read32(S + 12), Bytes = Read32(S + 8);
        if ((Read32(S + 36) & 0x20000000u) && Address >= Start && Address - Start < Bytes)
            return Bytes - (Address - Start) >= 4;
    }
    return 0;
}

static unsigned Bits(uint64_t Mask)
{
    unsigned Count = 0;
    while (Mask) { Mask &= Mask - 1; ++Count; }
    return Count;
}

static int RecordValid(const AlphaSehEnvironment *E, const AlphaUnwindRecord *R)
{
    const AlphaRuntimeFunction *F;
    uint64_t Allowed = (UINT64_C(1) << 26) | (UINT64_C(0x7f) << 9) | (UINT64_C(0xff) << 34);
    return R->Magic == ALPHA_UNWIND_MAGIC && !(R->FrameBytes & 15) && !(R->SaveOffset & 7) &&
        R->SaveOffset <= R->FrameBytes && 8 * Bits(R->SaveMask) <= R->FrameBytes - R->SaveOffset &&
        !(R->SaveMask & ~Allowed) && (!R->SaveMask || (R->SaveMask & (UINT64_C(1) << 26))) &&
        (R->FrameRegister == 15 || R->FrameRegister == 30) &&
        (R->FrameRegister != 15 || (R->SaveMask & (UINT64_C(1) << 15))) &&
        AlphaRuntimeLookup(&E->Image, R->Function, &F) == AlphaRuntimeSuccess && F->BeginAddress == R->Function;
}

static int PcStateValid(const AlphaSehEnvironment *E, const AlphaPcStateRecord *R)
{
    const AlphaRuntimeFunction *F;
    return R->Magic == ALPHA_PC_STATE_MAGIC && !((R->Function | R->Begin | R->End) & 3) &&
        AlphaRuntimeLookup(&E->Image, R->Function, &F) == AlphaRuntimeSuccess &&
        F->BeginAddress == R->Function && R->Begin == F->PrologEndAddress &&
        R->Begin <= R->End && R->End <= F->EndAddress;
}

static int MemoryLoadOpcode(unsigned Opcode)
{
    return Opcode == 0x0a || Opcode == 0x0c || Opcode == 0x22 || Opcode == 0x23 ||
        Opcode == 0x28 || Opcode == 0x29;
}

static int MemoryStoreOpcode(unsigned Opcode)
{
    return Opcode == 0x0d || Opcode == 0x0e || Opcode == 0x26 || Opcode == 0x27 ||
        Opcode == 0x2c || Opcode == 0x2d;
}

int AlphaSehMemoryAccess(const AlphaSehEnvironment *E, const CONTEXT *C, uint64_t Address, unsigned Access)
{
    uint32_t Instruction;
    unsigned Opcode, Base;
    if (!E || !C || Access > 1 || !Executable(E, C->Fir)) return 0;
    Instruction = Read32((const unsigned char *)(uintptr_t)C->Fir);
    Opcode = Instruction >> 26; Base = (Instruction >> 16) & 31;
    if (Access ? !MemoryStoreOpcode(Opcode) : !MemoryLoadOpcode(Opcode)) return 0;
    return Address == (Base == 31 ? 0 : C->R[Base]) + (uint64_t)(int64_t)(int16_t)Instruction;
}

static AlphaSehStatus InitializeImage(const void *Image, size_t Bytes, uint64_t Gp,
    AlphaSehEnvironment *Output)
{
    AlphaSehEnvironment E = {0};
    const unsigned char *Data = Image;
    size_t Pe, Index;
    if (!Output)
        return AlphaSehInvalidArgument;
    if (AlphaRuntimeInitialize(Image, Bytes, &E.Image) != AlphaRuntimeSuccess)
        return AlphaSehBadImage;
    E.Gp = Gp;
    Pe = Read32(Data + 60);
    E.SectionCount = (size_t)Data[Pe + 6] | (size_t)Data[Pe + 7] << 8;
    E.SectionOffset = Pe + 24 + ((size_t)Data[Pe + 20] | (size_t)Data[Pe + 21] << 8);
    for (Index = 0; Index < E.SectionCount; ++Index)
    {
        const unsigned char *S = Data + E.SectionOffset + Index * 40;
        static const unsigned char Name[8] = {'.','a','u','n','w','i','n','d'};
        size_t N;
        for (N = 0; N < 8 && S[N] == Name[N]; ++N) {}
        if (N == 8)
        {
            uint64_t Rva = Read32(S + 12), Length = Read32(S + 8);
            if (E.Records || !Length || Length % sizeof(AlphaUnwindRecord) || (Rva & 7) ||
                !ImageSpan(&E, E.Image.ImageBase + Rva, Length) || (Read32(S + 36) & 0x80000000u))
                return AlphaSehBadImage;
            E.Records = (const AlphaUnwindRecord *)(Data + Rva);
            E.RecordCount = (size_t)(Length / sizeof(AlphaUnwindRecord));
        }
        else if (S[0] == '.' && S[1] == 'a' && S[2] == 's' && S[3] == 't' &&
                 S[4] == 'a' && S[5] == 't' && S[6] == 'e' && S[7] == 0)
        {
            uint64_t Rva = Read32(S + 12), Length = Read32(S + 8);
            if (E.PcStates || !Length || Length % sizeof(AlphaPcStateRecord) || (Rva & 7) ||
                !ImageSpan(&E, E.Image.ImageBase + Rva, Length) || (Read32(S + 36) & 0x80000000u))
                return AlphaSehBadImage;
            E.PcStates = (const AlphaPcStateRecord *)(Data + Rva);
            E.PcStateCount = (size_t)(Length / sizeof(AlphaPcStateRecord));
        }
    }
    if (!E.Records || E.RecordCount > E.Image.Count) return AlphaSehUnsupported;
    for (Index = 0; Index < E.RecordCount; ++Index)
    {
        const AlphaUnwindRecord *R = E.Records + Index;
        if (!RecordValid(&E, R)) return AlphaSehBadImage;
    }
    if (E.PcStateCount > E.RecordCount) return AlphaSehBadImage;
    for (Index = 0; Index < E.PcStateCount; ++Index)
    {
        size_t Other;
        unsigned Found = 0;
        if (!PcStateValid(&E, E.PcStates + Index)) return AlphaSehBadImage;
        for (Other = 0; Other < Index; ++Other)
            if (E.PcStates[Other].Function == E.PcStates[Index].Function) return AlphaSehBadImage;
        for (Other = 0; Other < E.RecordCount; ++Other)
            if (E.Records[Other].Function == E.PcStates[Index].Function) ++Found;
        if (Found != 1) return AlphaSehBadImage;
    }
    *Output = E;
    return AlphaSehSuccess;
}

AlphaSehStatus AlphaSehInitialize(const void *Image, size_t Bytes, uint64_t Gp,
    uint64_t Low, uint64_t High, const AlphaSehOps *Ops, AlphaSehEnvironment *Output)
{
    AlphaSehEnvironment E;
    AlphaSehStatus Status;
    if (!Output || !Ops || !Ops->Read || Low >= High || ((Low | High) & 15)) return AlphaSehInvalidArgument;
    Status = InitializeImage(Image, Bytes, Gp, &E);
    if (Status) return Status;
    E.StackLow = Low; E.StackHigh = High; E.Ops = *Ops;
    *Output = E;
    return AlphaSehSuccess;
}

AlphaSehStatus AlphaSehImageInitialize(const void *Image, size_t Bytes, uint64_t Gp, AlphaSehImage *Output)
{
    AlphaSehEnvironment E;
    AlphaSehStatus Status;
    if (!Output) return AlphaSehInvalidArgument;
    Status = InitializeImage(Image, Bytes, Gp, &E);
    if (Status) return Status;
    *Output = (AlphaSehImage){E.Image, E.Records, E.PcStates, E.PcStateCount,
        E.RecordCount, E.SectionOffset, E.SectionCount, E.Gp};
    return AlphaSehSuccess;
}

AlphaSehStatus AlphaSehImageFromHeader(const void *Image, size_t Bytes, AlphaSehImage *Output)
{
    const unsigned char *Data = Image;
    AlphaSehImage Candidate;
    AlphaSehStatus Status;
    size_t Optional;
    uint32_t Rva;
    if (!Output) return AlphaSehInvalidArgument;
    Status = AlphaSehImageInitialize(Image, Bytes, 0, &Candidate);
    if (Status) return Status;
    Optional = Read32(Data + 60) + 24;
    if (Read32(Data + Optional + 108) <= 8) return AlphaSehUnsupported;
    Rva = Read32(Data + Optional + 176);
    if (Read32(Data + Optional + 180) || Rva > UINTPTR_MAX - Candidate.Image.ImageBase)
        return AlphaSehBadImage;
    if (!Rva) return AlphaSehUnsupported;
    Candidate.Gp = Candidate.Image.ImageBase + Rva;
    *Output = Candidate;
    return AlphaSehSuccess;
}

AlphaSehStatus AlphaSehVirtualUnwind(const AlphaSehEnvironment *E, const CONTEXT *Input,
    AlphaSehFrame *Frame, CONTEXT *Output)
{
    AlphaSehFrame F = {0};
    CONTEXT C;
    size_t Index;
    uint64_t Slot, Mask;
    unsigned Register;
    uint32_t Instruction;
    if (!E || !Input || !Output || !Frame) return AlphaSehInvalidArgument;
    if (AlphaRuntimeLookup(&E->Image, Input->Fir, &F.Function) != AlphaRuntimeSuccess)
        return AlphaSehUnsupported;
    if (Input->Fir < F.Function->PrologEndAddress) return AlphaSehUnsupported;
    if (!Executable(E, Input->Fir)) return AlphaSehUnsupported;
    Instruction = Read32((const unsigned char *)(uintptr_t)Input->Fir);
    if (Instruction != 0xaa &&
        !((Instruction >> 26) == 0x34 && ((Instruction >> 21) & 31) == 26) &&
        !((Instruction >> 26) == 0x1a && ((Instruction >> 21) & 31) == 26 &&
          ((Instruction >> 14) & 3) == 1))
    {
        const AlphaPcStateRecord *State = NULL;
        unsigned Opcode = Instruction >> 26;
        if (!MemoryLoadOpcode(Opcode) && !MemoryStoreOpcode(Opcode))
            return AlphaSehUnsupported;
        for (Index = 0; Index < E->PcStateCount; ++Index)
            if (E->PcStates[Index].Function == F.Function->BeginAddress)
            {
                if (State) return AlphaSehBadImage;
                State = E->PcStates + Index;
            }
        if (!State) return AlphaSehUnsupported;
        if (!PcStateValid(E, State)) return AlphaSehBadImage;
        if (Input->Fir < State->Begin || Input->Fir >= State->End) return AlphaSehUnsupported;
    }
    for (Index = 0; Index < E->RecordCount; ++Index)
        if (E->Records[Index].Function == F.Function->BeginAddress)
        {
            if (F.Unwind) return AlphaSehBadImage;
            F.Unwind = E->Records + Index;
        }
    if (!F.Unwind) return AlphaSehUnsupported;
    if (!RecordValid(E, F.Unwind)) return AlphaSehBadImage;
    F.Base = Input->R[F.Unwind->FrameRegister]; F.Pc = Input->Fir;
    if ((Input->IntSp & 15) || (F.Base & 15) || F.Base < Input->IntSp ||
        !StackSpan(E, Input->IntSp, 0) || !StackSpan(E, F.Base, F.Unwind->FrameBytes))
        return AlphaSehBadStack;
    C = *Input; Slot = F.Base + F.Unwind->SaveOffset; Mask = F.Unwind->SaveMask;
    if (Mask)
    {
        if (!E->Ops.Read(E->Ops.Context, Slot, &C.IntRa, 8)) return AlphaSehBadStack;
        Slot += 8; Mask &= ~(UINT64_C(1) << 26);
    }
    for (Register = 0; Register < 64; ++Register)
        if (Mask & (UINT64_C(1) << Register))
        {
            uint64_t *Value = Register < 32 ? &C.R[Register] : &C.F[Register - 32];
            if (!E->Ops.Read(E->Ops.Context, Slot, Value, 8)) return AlphaSehBadStack;
            Slot += 8;
        }
    if (C.IntRa < 4 || (C.IntRa & 3)) return AlphaSehBadStack;
    C.IntSp = F.Base + F.Unwind->FrameBytes; C.Fir = C.IntRa - 4; C.IntGp = E->Gp;
    if (C.IntSp == Input->IntSp && C.Fir == Input->Fir) return AlphaSehBadStack;
    *Frame = F; *Output = C;
    return AlphaSehSuccess;
}

static AlphaSehStatus Scopes(const AlphaSehEnvironment *E, const AlphaSehFrame *F,
    AlphaSehScope *Table, size_t *Count)
{
    const AlphaSehScopeHeader *Header;
    size_t Index, Other;
    uint64_t Address = F->Function->HandlerData;
    if (F->Function->ExceptionHandler)
    {
        const AlphaSehScope *Source;
        if (F->Function->ExceptionHandler != (uintptr_t)AlphaSehPersonality || (Address & 7) ||
            !ImageSpan(E, Address, sizeof(*Header))) return AlphaSehUnsupported;
        Header = (const AlphaSehScopeHeader *)(uintptr_t)Address;
        if (Header->Magic != ALPHA_SCOPE_MAGIC || !Header->Count || Header->Count > ALPHA_SEH_MAX_SCOPES ||
            !ImageSpan(E, Address, sizeof(*Header) + Header->Count * sizeof(*Table))) return AlphaSehBadImage;
        Source = (const AlphaSehScope *)(Header + 1);
        *Count = (size_t)Header->Count;
        for (Index = 0; Index < *Count; ++Index) Table[Index] = Source[Index];
    }
    else if (E->ResolveScopes)
    {
        *Count = ALPHA_SEH_MAX_SCOPES;
        if (!E->ResolveScopes(E->ResolverContext, F, Table, Count) || *Count > ALPHA_SEH_MAX_SCOPES)
            return AlphaSehBadImage;
    }
    else *Count = 0;
    for (Index = 0; Index < *Count; ++Index)
    {
        const AlphaSehScope *S = Table + Index;
        uint64_t Callback = S->Callback;
        if (E->ResolveCallback && !E->ResolveCallback(E->ResolverContext, Callback, &Callback))
            return AlphaSehBadImage;
        if (((S->Begin | S->End) & 3) || S->Begin >= S->End ||
            S->Begin < F->Function->PrologEndAddress || S->End > F->Function->EndAddress ||
            !Executable(E, Callback) ||
            (S->Target && (S->Target < F->Function->PrologEndAddress ||
             S->Target >= F->Function->EndAddress || !Executable(E, S->Target) ||
             (S->Target >= S->Begin && S->Target < S->End)))) return AlphaSehBadImage;
        for (Other = 0; Other < Index; ++Other)
        {
            const AlphaSehScope *P = Table + Other;
            if (S->Begin < P->End && P->Begin < S->End &&
                !((S->Begin >= P->Begin && S->End <= P->End) ||
                  (P->Begin >= S->Begin && P->End <= S->End))) return AlphaSehBadImage;
        }
    }
    return AlphaSehSuccess;
}

AlphaSehStatus AlphaSehPersonality(const AlphaSehEnvironment *E, const AlphaSehFrame *F,
    const AlphaSehFault *Fault, int Unwind, uint64_t Target, AlphaSehDecision *Decision)
{
    AlphaSehScope Table[ALPHA_SEH_MAX_SCOPES];
    size_t Count = 0, Done = 0, Index;
    uint64_t Visited = 0;
    AlphaSehStatus Status = Scopes(E, F, Table, &Count);
    if (Status) return Status;
    Decision->Action = 0; Decision->Target = 0;
    while (Done < Count)
    {
        size_t Chosen = Count;
        uint64_t Length = UINT64_MAX;
        for (Index = 0; Index < Count; ++Index)
            if (!(Visited & (UINT64_C(1) << Index)) && Table[Index].End - Table[Index].Begin < Length)
            { Chosen = Index; Length = Table[Index].End - Table[Index].Begin; }
        if (Chosen == Count) return AlphaSehBadImage;
        Visited |= UINT64_C(1) << Chosen; ++Done;
        {
            const AlphaSehScope *S = Table + Chosen;
            long Result;
            if (F->Pc < S->Begin || F->Pc >= S->End || (Unwind ? S->Target != 0 : S->Target == 0)) continue;
            if (Unwind && Target >= S->Begin && Target < S->End) continue;
            if (E->Ops.Invoke)
                Result = E->Ops.Invoke(E->Ops.Context, S->Callback, Fault, F->Base, Unwind);
            else
                Result = ((long (*)(const AlphaSehFault *, uintptr_t, int))(uintptr_t)S->Callback)(Fault, F->Base, Unwind);
            if (!Unwind && Result)
            {
                if ((Result != -1 && Result != 1) || (Result < 0 && (Fault->Flags & 1)))
                    return AlphaSehUnsupported;
                Decision->Action = Result < 0 ? -1 : 1; Decision->Target = S->Target;
                return AlphaSehSuccess;
            }
        }
    }
    return AlphaSehSuccess;
}

int AlphaSehImagesValid(const AlphaSehEnvironment *const *Images, size_t Count)
{
    size_t Index, Other;
    const AlphaSehEnvironment *First;
    if (!Images || !Count || Count > SIZE_MAX / sizeof(*Images) || !Images[0]) return 0;
    First = Images[0];
    if (!First->Ops.Read || First->StackLow >= First->StackHigh ||
        ((First->StackLow | First->StackHigh) & 15)) return 0;
    for (Index = 0; Index < Count; ++Index)
    {
        const AlphaSehEnvironment *E = Images[Index];
        if (!E || !E->Image.ImageBase || !E->Image.ImageSize ||
            E->Image.ImageBase > UINTPTR_MAX - E->Image.ImageSize ||
            E->StackLow != First->StackLow || E->StackHigh != First->StackHigh ||
            E->Ops.Read != First->Ops.Read || E->Ops.Invoke != First->Ops.Invoke ||
            E->Ops.Context != First->Ops.Context || E->ResolveScopes != First->ResolveScopes ||
            E->ResolveCallback != First->ResolveCallback || E->ResolverContext != First->ResolverContext)
            return 0;
        for (Other = 0; Other < Index; ++Other)
        {
            const AlphaRuntimeView *P = &Images[Other]->Image;
            if (E->Image.ImageBase < P->ImageBase + P->ImageSize &&
                P->ImageBase < E->Image.ImageBase + E->Image.ImageSize) return 0;
        }
    }
    return 1;
}

typedef const AlphaSehEnvironment *(*AlphaEnvironmentLookup)(void *, uint64_t);

static AlphaSehStatus Dispatch(AlphaEnvironmentLookup Lookup, void *Context, const AlphaSehFault *Fault,
    const CONTEXT *Input, CONTEXT *Output)
{
    AlphaSehFrame Frames[ALPHA_SEH_MAX_FRAMES];
    CONTEXT Cursor, Caller;
    AlphaSehDecision Decision;
    AlphaSehStatus Status;
    size_t Count = 0, Index;
    if (!Fault || !Input || !Output || (Fault->Flags & ~1u))
        return AlphaSehInvalidArgument;
    Cursor = *Input; Cursor.Fir = Fault->Address;
    while (Count < ALPHA_SEH_MAX_FRAMES)
    {
        AlphaSehFrame *F = Frames + Count;
        const AlphaSehEnvironment *E = Lookup(Context, Cursor.Fir);
        if (!E) return AlphaSehUnsupported;
        Cursor.IntGp = E->Gp;
        Status = AlphaSehVirtualUnwind(E, &Cursor, F, &Caller);
        if (Status) return Status;
        for (Index = 0; Index < Count; ++Index)
            if (Frames[Index].Base == F->Base && Frames[Index].Function == F->Function)
                return AlphaSehBadStack;
        ++Count;
        if (F->Function->ExceptionHandler || E->ResolveScopes)
        {
            typedef AlphaSehStatus (*Personality)(const AlphaSehEnvironment *, const AlphaSehFrame *,
                const AlphaSehFault *, int, uint64_t, AlphaSehDecision *);
            if (F->Function->ExceptionHandler && F->Function->ExceptionHandler != (uintptr_t)AlphaSehPersonality)
                return AlphaSehUnsupported;
            Status = F->Function->ExceptionHandler ?
                ((Personality)(uintptr_t)F->Function->ExceptionHandler)(E, F, Fault, 0, 0, &Decision) :
                AlphaSehPersonality(E, F, Fault, 0, 0, &Decision);
            if (Status) return Status;
            if (Decision.Action < 0) return AlphaSehContinue;
            if (Decision.Action > 0)
            {
                uint64_t Target = Decision.Target, Gp = E->Gp;
                for (Index = 0; Index < Count; ++Index)
                {
                    AlphaSehScope Table[ALPHA_SEH_MAX_SCOPES];
                    size_t ScopeCount;
                    E = Lookup(Context, Frames[Index].Pc);
                    if (!E) return AlphaSehUnsupported;
                    Status = Scopes(E, Frames + Index, Table, &ScopeCount);
                    if (Status) return Status;
                }
                for (Index = 0; Index < Count; ++Index)
                {
                    E = Lookup(Context, Frames[Index].Pc);
                    if (!E) return AlphaSehUnsupported;
                    Status = AlphaSehPersonality(E, Frames + Index, Fault, 1, Target, &Decision);
                    if (Status) return Status;
                }
                Cursor.Fir = Target; Cursor.IntSp = F->Base; Cursor.IntGp = Gp;
                *Output = Cursor;
                return AlphaSehSuccess;
            }
        }
        Cursor = Caller;
    }
    return AlphaSehUnhandled;
}

typedef struct AlphaBoundImages
{
    const AlphaSehEnvironment *const *Images;
    size_t Count;
} AlphaBoundImages;

static const AlphaSehEnvironment *LookupBound(void *Context, uint64_t Pc)
{
    const AlphaBoundImages *Set = Context;
    size_t Index;
    for (Index = 0; Index < Set->Count; ++Index)
    {
        const AlphaSehEnvironment *E = Set->Images[Index];
        if (Pc >= E->Image.ImageBase && Pc - E->Image.ImageBase < E->Image.ImageSize) return E;
    }
    return NULL;
}

AlphaSehStatus AlphaSehDispatchImages(const AlphaSehEnvironment *const *Images, size_t ImageCount,
    const AlphaSehFault *Fault, const CONTEXT *Input, CONTEXT *Output)
{
    AlphaBoundImages Set = {Images, ImageCount};
    if (!Fault || !Input || !Output || (Fault->Flags & ~1u) || !AlphaSehImagesValid(Images, ImageCount))
        return AlphaSehInvalidArgument;
    return Dispatch(LookupBound, &Set, Fault, Input, Output);
}

int AlphaSehModulesValid(const AlphaSehImage *const *Images, size_t Count)
{
    size_t Index, Other;
    if (!Images || !Count || Count > SIZE_MAX / sizeof(*Images)) return 0;
    for (Index = 0; Index < Count; ++Index)
    {
        const AlphaSehImage *I = Images[Index];
        if (!I || !I->Image.ImageBase || !I->Image.ImageSize ||
            I->Image.ImageBase > UINTPTR_MAX - I->Image.ImageSize) return 0;
        for (Other = 0; Other < Index; ++Other)
        {
            const AlphaRuntimeView *P = &Images[Other]->Image;
            if (I->Image.ImageBase < P->ImageBase + P->ImageSize &&
                P->ImageBase < I->Image.ImageBase + I->Image.ImageSize) return 0;
        }
    }
    return 1;
}

typedef struct AlphaModuleImages
{
    const AlphaSehImage *const *Images;
    size_t Count;
    AlphaSehThread Thread;
    AlphaSehEnvironment View;
} AlphaModuleImages;

static const AlphaSehEnvironment *LookupModule(void *Context, uint64_t Pc)
{
    AlphaModuleImages *Set = Context;
    const AlphaSehThread *T = &Set->Thread;
    size_t Index;
    for (Index = 0; Index < Set->Count; ++Index)
    {
        const AlphaSehImage *I = Set->Images[Index];
        if (Pc < I->Image.ImageBase || Pc - I->Image.ImageBase >= I->Image.ImageSize) continue;
        Set->View = (AlphaSehEnvironment){I->Image, I->Records, I->PcStates, I->PcStateCount,
            I->RecordCount, I->SectionOffset, I->SectionCount, I->Gp, T->StackLow, T->StackHigh,
            T->Ops, T->ResolveScopes, T->ResolveCallback, T->ResolverContext, T->FaultContext, T->CommitUnwind};
        return &Set->View;
    }
    return NULL;
}

AlphaSehStatus AlphaSehDispatchModules(const AlphaSehImage *const *Images, size_t ImageCount,
    const AlphaSehThread *Thread, const AlphaSehFault *Fault, const CONTEXT *Input, CONTEXT *Output)
{
    AlphaModuleImages Set;
    if (!Fault || !Input || !Output || (Fault->Flags & ~1u) ||
        !Thread || !Thread->Ops.Read || Thread->StackLow >= Thread->StackHigh ||
        ((Thread->StackLow | Thread->StackHigh) & 15) || !AlphaSehModulesValid(Images, ImageCount))
        return AlphaSehInvalidArgument;
    Set.Images = Images; Set.Count = ImageCount; Set.Thread = *Thread;
    return Dispatch(LookupModule, &Set, Fault, Input, Output);
}

AlphaSehStatus AlphaSehDispatch(const AlphaSehEnvironment *E, const AlphaSehFault *Fault,
    const CONTEXT *Input, CONTEXT *Output)
{
    return AlphaSehDispatchImages(&E, 1, Fault, Input, Output);
}
