/*
 * PROJECT:     LiberNT Runtime Library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Unwinding one x64 frame from its unwind data
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <rtl.h>

#define NDEBUG
#include <debug.h>

#define UNWIND_VERSION_EPILOG_CODES 2
#define TERMINAL_STACK_LIMIT 0x10000
#define UNWIND_CHAIN_LIMIT 32
#define SLOTS_PER_FAR_UNIT 0x10000

typedef enum _X64_UNWIND_OPERATION
{
    UnwindPushRegister = 0,
    UnwindAllocateLarge = 1,
    UnwindAllocateSmall = 2,
    UnwindSetFrameRegister = 3,
    UnwindSaveRegister = 4,
    UnwindSaveRegisterFar = 5,
    UnwindEpilog = 6,
    UnwindSpare = 7,
    UnwindSaveXmm = 8,
    UnwindSaveXmmFar = 9,
    UnwindMachineFrame = 10
} X64_UNWIND_OPERATION;

typedef union _X64_UNWIND_SLOT
{
    struct
    {
        UCHAR Offset;
        UCHAR Operation : 4;
        UCHAR Info : 4;
    };
    USHORT Value;
} X64_UNWIND_SLOT, *PX64_UNWIND_SLOT;

typedef struct _X64_UNWIND_RECORD
{
    UCHAR Version : 3;
    UCHAR Flags : 5;
    UCHAR PrologSize;
    UCHAR SlotCount;
    UCHAR FrameRegister : 4;
    UCHAR FrameOffset : 4;
    X64_UNWIND_SLOT Slots[ANYSIZE_ARRAY];
} X64_UNWIND_RECORD, *PX64_UNWIND_RECORD;

C_ASSERT(sizeof(X64_UNWIND_SLOT) == 2);
C_ASSERT(FIELD_OFFSET(X64_UNWIND_RECORD, Slots) == 4);
C_ASSERT(sizeof(RUNTIME_FUNCTION) == 12);
C_ASSERT(FIELD_OFFSET(CONTEXT, R15) - FIELD_OFFSET(CONTEXT, Rax) == 15 * sizeof(ULONG64));
C_ASSERT(FIELD_OFFSET(CONTEXT, Xmm15) - FIELD_OFFSET(CONTEXT, Xmm0) == 15 * sizeof(M128A));

#define CONTEXT_REGISTER(Context, Index) ((&(Context)->Rax)[Index])
#define CONTEXT_VECTOR(Context, Index) ((&(Context)->Xmm0)[Index])
#define UNWIND_RECORD(ImageBase, Entry) ((PX64_UNWIND_RECORD)((ImageBase) + (Entry)->UnwindData))

/* The language handler or the chained entry follows an even number of slots */
#define UNWIND_RECORD_TAIL(Record) ((PVOID)&(Record)->Slots[((Record)->SlotCount + 1) & ~1])

enum
{
    X64_RSP = 4,
    X64_RBP = 5
};

PRUNTIME_FUNCTION
NTAPI
RtlpLookupDynamicFunctionEntry(
    _In_ ULONG64 ControlPc,
    _Out_ PULONG64 ImageBase,
    _In_opt_ PUNWIND_HISTORY_TABLE HistoryTable);

/* FUNCTION ENTRIES ***********************************************************/

PRUNTIME_FUNCTION
NTAPI
RtlLookupFunctionTable(
    _In_ DWORD64 ControlPc,
    _Inout_ PDWORD64 ImageBase,
    _Out_ PULONG Length)
{
    PRUNTIME_FUNCTION Table;
    PVOID Image;
    ULONG Size = 0;

    if (RtlPcToFileHeader((PVOID)ControlPc, &Image) == NULL)
        return NULL;

    *ImageBase = (DWORD64)Image;
    Table = RtlImageDirectoryEntryToData(Image, TRUE, IMAGE_DIRECTORY_ENTRY_EXCEPTION, &Size);
    *Length = Size;
    return Table;
}

FORCEINLINE
BOOLEAN
RtlpEntryContains(
    _In_ PRUNTIME_FUNCTION Entry,
    _In_ ULONG64 Rva)
{
    return Rva >= Entry->BeginAddress && Rva < Entry->EndAddress;
}

static
PRUNTIME_FUNCTION
RtlpSearchFunctionEntries(
    _In_reads_(Count) PRUNTIME_FUNCTION Table,
    _In_ ULONG Count,
    _In_ ULONG Rva)
{
    ULONG Low = 0, High = Count;

    while (Low < High)
    {
        ULONG Middle = Low + (High - Low) / 2;

        if (Rva < Table[Middle].BeginAddress)
            High = Middle;
        else if (Rva >= Table[Middle].EndAddress)
            Low = Middle + 1;
        else
            return &Table[Middle];
    }
    return NULL;
}

static
PRUNTIME_FUNCTION
RtlpFindInHistory(
    _In_ PUNWIND_HISTORY_TABLE History,
    _In_ ULONG64 ControlPc,
    _Out_ PULONG64 ImageBase)
{
    ULONG Index;

    if (History->Count > UNWIND_HISTORY_TABLE_SIZE ||
        ControlPc < History->LowAddress || ControlPc >= History->HighAddress)
    {
        return NULL;
    }

    for (Index = 0; Index < History->Count; Index++)
    {
        PUNWIND_HISTORY_TABLE_ENTRY Known = &History->Entry[Index];

        if (ControlPc >= Known->ImageBase &&
            RtlpEntryContains(Known->FunctionEntry, ControlPc - Known->ImageBase))
        {
            *ImageBase = Known->ImageBase;
            return Known->FunctionEntry;
        }
    }
    return NULL;
}

static
VOID
RtlpAddToHistory(
    _Inout_ PUNWIND_HISTORY_TABLE History,
    _In_ ULONG64 ImageBase,
    _In_ PRUNTIME_FUNCTION Entry)
{
    ULONG64 Begin = ImageBase + Entry->BeginAddress, End = ImageBase + Entry->EndAddress;
    ULONG Index = History->Count;

    if (Index >= UNWIND_HISTORY_TABLE_SIZE)
        return;

    History->Entry[Index].ImageBase = ImageBase;
    History->Entry[Index].FunctionEntry = Entry;
    if (Index == 0 || Begin < History->LowAddress)
        History->LowAddress = Begin;
    if (Index == 0 || End > History->HighAddress)
        History->HighAddress = End;
    History->Count = Index + 1;
}

PRUNTIME_FUNCTION
NTAPI
RtlLookupFunctionEntry(
    _In_ DWORD64 ControlPc,
    _Out_ PDWORD64 ImageBase,
    _Inout_opt_ PUNWIND_HISTORY_TABLE HistoryTable)
{
    PRUNTIME_FUNCTION Table, Entry;
    ULONG Size;

    if (HistoryTable != NULL)
    {
        Entry = RtlpFindInHistory(HistoryTable, ControlPc, ImageBase);
        if (Entry != NULL)
            return Entry;
    }

    Table = RtlLookupFunctionTable(ControlPc, ImageBase, &Size);
    if (Table == NULL)
        return RtlpLookupDynamicFunctionEntry(ControlPc, ImageBase, HistoryTable);

    Entry = RtlpSearchFunctionEntries(Table, Size / sizeof(*Table), (ULONG)(ControlPc - *ImageBase));
    if (Entry == NULL)
        return NULL;

    if (Entry->UnwindData & RUNTIME_FUNCTION_INDIRECT)
    {
        Entry = (PRUNTIME_FUNCTION)(*ImageBase + (Entry->UnwindData & ~RUNTIME_FUNCTION_INDIRECT));
        ASSERT(!(Entry->UnwindData & RUNTIME_FUNCTION_INDIRECT));
    }
    else if (HistoryTable != NULL)
    {
        RtlpAddToHistory(HistoryTable, *ImageBase, Entry);
    }
    return Entry;
}

ULONG
NTAPI
RtlpRuntimeFunctionLength(
    _In_ ULONG_PTR ImageBase,
    _In_ PRUNTIME_FUNCTION FunctionEntry)
{
    UNREFERENCED_PARAMETER(ImageBase);

    return FunctionEntry->EndAddress - FunctionEntry->BeginAddress;
}

static
PRUNTIME_FUNCTION
RtlpGetPrimaryEntry(
    _In_ ULONG64 ImageBase,
    _In_ PRUNTIME_FUNCTION Entry)
{
    PX64_UNWIND_RECORD Record = UNWIND_RECORD(ImageBase, Entry);
    ULONG Links;

    for (Links = 0; (Record->Flags & UNW_FLAG_CHAININFO) && Links < UNWIND_CHAIN_LIMIT; Links++)
    {
        Entry = UNWIND_RECORD_TAIL(Record);
        Record = UNWIND_RECORD(ImageBase, Entry);
    }
    return Entry;
}

/* REGISTERS ******************************************************************/

FORCEINLINE
VOID
RtlpLoadRegister(
    _Inout_ PCONTEXT Context,
    _Inout_opt_ PKNONVOLATILE_CONTEXT_POINTERS Pointers,
    _In_ UCHAR Register,
    _In_ PULONG64 Location)
{
    CONTEXT_REGISTER(Context, Register) = *Location;
    if (Pointers != NULL)
        Pointers->IntegerContext[Register] = Location;
}

FORCEINLINE
VOID
RtlpLoadVector(
    _Inout_ PCONTEXT Context,
    _Inout_opt_ PKNONVOLATILE_CONTEXT_POINTERS Pointers,
    _In_ UCHAR Register,
    _In_ PM128A Location)
{
    CONTEXT_VECTOR(Context, Register).Low = Location->Low;
    CONTEXT_VECTOR(Context, Register).High = Location->High;
    if (Pointers != NULL)
        Pointers->FloatingContext[Register] = Location;
}

FORCEINLINE
VOID
RtlpPopRegister(
    _Inout_ PCONTEXT Context,
    _Inout_opt_ PKNONVOLATILE_CONTEXT_POINTERS Pointers,
    _In_ UCHAR Register)
{
    PULONG64 Top = (PULONG64)Context->Rsp;

    Context->Rsp += sizeof(*Top);
    RtlpLoadRegister(Context, Pointers, Register, Top);
}

FORCEINLINE
VOID
RtlpPopReturnAddress(
    _Inout_ PCONTEXT Context)
{
    Context->Rip = *(PULONG64)Context->Rsp;
    Context->Rsp += sizeof(ULONG64);
}

/* EPILOGS ********************************************************************/

static
BOOLEAN
RtlpFindDescribedEpilog(
    _In_ PX64_UNWIND_RECORD Record,
    _In_ PRUNTIME_FUNCTION Entry,
    _In_ ULONG64 Rva,
    _Out_ PULONG Position)
{
    ULONG Size, Distance, Index;

    *Position = 0;
    if (Record->Version != UNWIND_VERSION_EPILOG_CODES ||
        Record->SlotCount == 0 || Record->Slots[0].Operation != UnwindEpilog)
    {
        return FALSE;
    }

    /* The first code has the size of all epilogs, and whether one of them is at the end of the function */
    Size = Record->Slots[0].Offset;
    if ((Record->Slots[0].Info & 1) && Rva - (Entry->EndAddress - Size) < Size)
    {
        *Position = (ULONG)(Rva - (Entry->EndAddress - Size));
        return TRUE;
    }

    for (Index = 1; Index < Record->SlotCount && Record->Slots[Index].Operation == UnwindEpilog; Index++)
    {
        Distance = Record->Slots[Index].Offset + Record->Slots[Index].Info * 256;
        if (Distance == 0)
            break;
        if (Rva - (Entry->EndAddress - Distance) < Size)
        {
            *Position = (ULONG)(Rva - (Entry->EndAddress - Distance));
            return TRUE;
        }
    }
    return FALSE;
}

static
BOOLEAN
RtlpIsJumpWithinFunction(
    _In_ ULONG64 ImageBase,
    _In_ PRUNTIME_FUNCTION Entry,
    _In_ ULONG64 Target)
{
    PRUNTIME_FUNCTION TargetEntry;
    ULONG64 TargetBase = 0;
    ULONG Begin = RtlpGetPrimaryEntry(ImageBase, Entry)->BeginAddress;

    /* A jump to the start of the function is a tail call to itself */
    if (Target - ImageBase == Begin)
        return FALSE;
    if (RtlpEntryContains(Entry, Target - ImageBase))
        return TRUE;

    TargetEntry = RtlLookupFunctionEntry(Target, &TargetBase, NULL);
    if (TargetEntry == NULL || TargetBase != ImageBase)
        return FALSE;

    return RtlpGetPrimaryEntry(ImageBase, TargetEntry)->BeginAddress == Begin;
}

/* Whether the instruction at Code leaves the function: a return with or without prefix or operand, or a tail jump */
static
BOOLEAN
RtlpIsFunctionExit(
    _In_ ULONG64 ImageBase,
    _In_ PRUNTIME_FUNCTION Entry,
    _In_ const UCHAR *Code,
    _In_ const UCHAR *End)
{
    SIZE_T Left = End - Code;
    LONG Displacement;

    if (Left >= 2 && Code[0] == 0xF3 && Code[1] == 0xC3)
        return TRUE;

    /* Branches that check their target have this prefix */
    if (Left >= 1 && Code[0] == 0xF2)
    {
        Code++;
        Left--;
    }

    if (Left >= 1 && Code[0] == 0xC3)
        return TRUE;
    if (Left >= 3 && Code[0] == 0xC2)
        return TRUE;

    if (Left >= 5 && Code[0] == 0xE9)
    {
        RtlCopyMemory(&Displacement, Code + 1, sizeof(Displacement));
        return !RtlpIsJumpWithinFunction(ImageBase, Entry, (ULONG64)Code + 5 + Displacement);
    }
    if (Left >= 2 && Code[0] == 0xEB)
        return !RtlpIsJumpWithinFunction(ImageBase, Entry, (ULONG64)Code + 2 + (CHAR)Code[1]);

    if (Left >= 6 && Code[0] == 0xFF && Code[1] == 0x25)
        return TRUE;
    return Left >= 3 && (Code[0] & 0xF8) == 0x48 && Code[1] == 0xFF && (Code[2] & 0x38) == 0x20;
}

/* Decodes "pop Register" and returns its length, or zero */
FORCEINLINE
ULONG
RtlpDecodePop(
    _In_ const UCHAR *Code,
    _In_ const UCHAR *End,
    _Out_ PUCHAR Register)
{
    if (Code < End && (Code[0] & 0xF8) == 0x58)
    {
        *Register = Code[0] & 7;
        return 1;
    }
    if (End - Code >= 2 && (Code[0] & 0xF0) == 0x40 && (Code[1] & 0xF8) == 0x58)
    {
        *Register = (Code[1] & 7) + ((Code[0] & 1) ? 8 : 0);
        return 2;
    }
    *Register = 0;
    return 0;
}

/* Decodes the instruction that releases the fixed part of a frame and returns its length, or zero */
static
ULONG
RtlpDecodeFrameRelease(
    _In_ PCONTEXT Context,
    _In_ PX64_UNWIND_RECORD Record,
    _In_ const UCHAR *Code,
    _In_ const UCHAR *End,
    _Out_ PULONG64 StackPointer)
{
    LONG Displacement;
    UCHAR Base;

    *StackPointer = Context->Rsp;
    if (End - Code < 4)
        return 0;

    if (Code[0] == 0x48 && Code[1] == 0x83 && Code[2] == 0xC4)
    {
        *StackPointer += (CHAR)Code[3];
        return 4;
    }
    if (Code[0] == 0x48 && Code[1] == 0x81 && Code[2] == 0xC4 && End - Code >= 7)
    {
        RtlCopyMemory(&Displacement, Code + 3, sizeof(Displacement));
        *StackPointer += Displacement;
        return 7;
    }

    if ((Code[0] & 0xFE) != 0x48 || Code[1] != 0x8D || (Code[2] & 0x38) != 0x20 || Record->FrameRegister == 0)
        return 0;

    Base = (Code[2] & 7) + ((Code[0] & 1) ? 8 : 0);
    if (Base != Record->FrameRegister || (Code[2] & 7) == X64_RSP)
        return 0;

    if ((Code[2] & 0xC0) == 0x40)
    {
        *StackPointer = CONTEXT_REGISTER(Context, Base) + (CHAR)Code[3];
        return 4;
    }
    if ((Code[2] & 0xC0) == 0x80 && End - Code >= 7)
    {
        RtlCopyMemory(&Displacement, Code + 3, sizeof(Displacement));
        *StackPointer = CONTEXT_REGISTER(Context, Base) + Displacement;
        return 7;
    }
    return 0;
}

/*
 * Finishes the frame when ControlPc is inside an epilog. Nothing is changed
 * before the whole rest of the epilog has been recognized.
 */
static
BOOLEAN
RtlpUnwindEpilog(
    _In_ ULONG64 ImageBase,
    _In_ ULONG64 ControlPc,
    _In_ PRUNTIME_FUNCTION Entry,
    _In_ PX64_UNWIND_RECORD Record,
    _In_ BOOLEAN FrameIsSet,
    _Inout_ PCONTEXT Context,
    _Inout_ PULONG64 EstablisherFrame,
    _Inout_opt_ PKNONVOLATILE_CONTEXT_POINTERS Pointers)
{
    const UCHAR *Code = (const UCHAR *)ControlPc;
    const UCHAR *End = (const UCHAR *)(ImageBase + Entry->EndAddress);
    const UCHAR *Pops, *Next;
    ULONG64 StackPointer;
    ULONG Length;
    UCHAR Register;

    /* FIXME: the epilog of a function fragment is not found, it lies outside its primary part */
    if (!RtlpEntryContains(Entry, ControlPc - ImageBase))
        return FALSE;

    Pops = Code + RtlpDecodeFrameRelease(Context, Record, Code, End, &StackPointer);
    Next = Pops;
    while ((Length = RtlpDecodePop(Next, End, &Register)) != 0)
        Next += Length;
    if (!RtlpIsFunctionExit(ImageBase, Entry, Next, End))
        return FALSE;

    Context->Rsp = StackPointer;
    for (Next = Pops; (Length = RtlpDecodePop(Next, End, &Register)) != 0; Next += Length)
        RtlpPopRegister(Context, Pointers, Register);

    /* The frame register does not have the frame any more */
    if (FrameIsSet)
        *EstablisherFrame = Context->Rsp;
    RtlpPopReturnAddress(Context);
    return TRUE;
}

/* UNWIND CODES ***************************************************************/

FORCEINLINE
ULONG
RtlpGetSlotCount(
    _In_ X64_UNWIND_SLOT Slot)
{
    switch (Slot.Operation)
    {
        case UnwindAllocateLarge:
            return Slot.Info == 0 ? 2 : 3;
        case UnwindSaveRegister:
        case UnwindSaveXmm:
        case UnwindEpilog:
            return 2;
        case UnwindSpare:
        case UnwindSaveRegisterFar:
        case UnwindSaveXmmFar:
            return 3;
        default:
            return 1;
    }
}

FORCEINLINE
ULONG
RtlpGetFarOperand(
    _In_ PX64_UNWIND_SLOT Slot)
{
    return Slot[1].Value + Slot[2].Value * SLOTS_PER_FAR_UNIT;
}

FORCEINLINE
VOID
RtlpLeaveMachineFrame(
    _Inout_ PCONTEXT Context,
    _In_ BOOLEAN HasErrorCode)
{
    PULONG64 Trap = (PULONG64)Context->Rsp + HasErrorCode;

    Context->Rip = Trap[0];
    Context->Rsp = Trap[3];
}

/*
 * Finishes the frame inside an epilog that the unwind codes describe. It
 * consists of the pops of the pushed registers and the return, so the position
 * in it tells which registers are still on the stack.
 */
static
VOID
RtlpUnwindDescribedEpilog(
    _In_ ULONG64 ImageBase,
    _In_ PX64_UNWIND_RECORD Record,
    _In_ ULONG Position,
    _In_ BOOLEAN FrameIsSet,
    _Inout_ PCONTEXT Context,
    _Inout_ PULONG64 EstablisherFrame,
    _Inout_opt_ PKNONVOLATILE_CONTEXT_POINTERS Pointers)
{
    BOOLEAN PopsBegan = FALSE, PopsEnded = FALSE;
    ULONG Index, PopOffset = 0, Links = 0;

    for (;;)
    {
        for (Index = 0; Index < Record->SlotCount && !PopsEnded; Index += RtlpGetSlotCount(Record->Slots[Index]))
        {
            const X64_UNWIND_SLOT Slot = Record->Slots[Index];

            if (Slot.Operation == UnwindMachineFrame)
            {
                RtlpLeaveMachineFrame(Context, Slot.Info != 0);
                return;
            }

            if (Slot.Operation == UnwindPushRegister)
            {
                PopsBegan = TRUE;
                if (PopOffset >= Position)
                    RtlpPopRegister(Context, Pointers, Slot.Info);
                PopOffset += Slot.Info < 8 ? 1 : 2;
            }
            else if (PopsBegan)
            {
                /* A prolog can also push a register only for its eight bytes */
                if (Slot.Operation == UnwindAllocateSmall && Slot.Info == 0 && PopOffset >= Position)
                    Context->Rsp += sizeof(ULONG64);
                PopsEnded = TRUE;
            }
        }

        if (PopsEnded || !(Record->Flags & UNW_FLAG_CHAININFO) || ++Links > UNWIND_CHAIN_LIMIT)
            break;
        Record = UNWIND_RECORD(ImageBase, (PRUNTIME_FUNCTION)UNWIND_RECORD_TAIL(Record));
    }

    if (FrameIsSet)
        *EstablisherFrame = Context->Rsp;
    RtlpPopReturnAddress(Context);
}

/* Undoes the prolog operations of one record that ran before CodeOffset. Returns TRUE for a machine frame. */
static
BOOLEAN
RtlpUndoProlog(
    _In_ PX64_UNWIND_RECORD Record,
    _In_ ULONG64 CodeOffset,
    _In_ ULONG64 FrameBase,
    _Inout_ PCONTEXT Context,
    _Inout_opt_ PKNONVOLATILE_CONTEXT_POINTERS Pointers)
{
    ULONG Index;

    for (Index = 0; Index < Record->SlotCount; Index += RtlpGetSlotCount(Record->Slots[Index]))
    {
        PX64_UNWIND_SLOT Slot = &Record->Slots[Index];

        if (Slot->Operation == UnwindEpilog || Slot->Offset > CodeOffset)
            continue;

        switch (Slot->Operation)
        {
            case UnwindPushRegister:
                RtlpPopRegister(Context, Pointers, Slot->Info);
                break;

            case UnwindAllocateLarge:
                Context->Rsp += Slot->Info == 0 ? Slot[1].Value * 8UL : RtlpGetFarOperand(Slot);
                break;

            case UnwindAllocateSmall:
                Context->Rsp += (Slot->Info + 1) * 8;
                break;

            case UnwindSetFrameRegister:
                Context->Rsp = FrameBase;
                break;

            case UnwindSaveRegister:
                RtlpLoadRegister(Context, Pointers, Slot->Info, (PULONG64)FrameBase + Slot[1].Value);
                break;

            case UnwindSaveRegisterFar:
                RtlpLoadRegister(Context, Pointers, Slot->Info, (PULONG64)(FrameBase + RtlpGetFarOperand(Slot)));
                break;

            case UnwindSaveXmm:
                RtlpLoadVector(Context, Pointers, Slot->Info, (PM128A)FrameBase + Slot[1].Value);
                break;

            case UnwindSaveXmmFar:
                RtlpLoadVector(Context, Pointers, Slot->Info, (PM128A)(FrameBase + RtlpGetFarOperand(Slot)));
                break;

            case UnwindMachineFrame:
                RtlpLeaveMachineFrame(Context, Slot->Info != 0);
                return TRUE;

            case UnwindSpare:
                break;

            default:
                RtlRaiseStatus(STATUS_BAD_FUNCTION_TABLE);
        }
    }
    return FALSE;
}

PEXCEPTION_ROUTINE
NTAPI
RtlVirtualUnwind(
    _In_ ULONG HandlerType,
    _In_ ULONG64 ImageBase,
    _In_ ULONG64 ControlPc,
    _In_ PRUNTIME_FUNCTION FunctionEntry,
    _Inout_ PCONTEXT Context,
    _Outptr_ PVOID *HandlerData,
    _Out_ PULONG64 EstablisherFrame,
    _Inout_opt_ PKNONVOLATILE_CONTEXT_POINTERS ContextPointers)
{
    const ULONG64 Rva = ControlPc - ImageBase;
    PX64_UNWIND_RECORD Record = UNWIND_RECORD(ImageBase, FunctionEntry);
    ULONG64 CodeOffset, FrameBase;
    BOOLEAN InEntry, InProlog, FrameIsSet, MachineFrame;
    PULONG Handler;
    ULONG Index, Position, Links = 0;

    *EstablisherFrame = Context->Rsp;

    /* A walk without handlers can start on what the end of the previous one left */
    if (HandlerType == UNW_FLAG_NHANDLER && Context->Rsp < TERMINAL_STACK_LIMIT)
        return NULL;

    /* A fragment unwinds with the entry of its primary part, which does not contain it */
    InEntry = RtlpEntryContains(FunctionEntry, Rva);
    CodeOffset = InEntry ? Rva - FunctionEntry->BeginAddress : MAXULONG;
    InProlog = InEntry && CodeOffset < Record->PrologSize;

    FrameIsSet = Record->FrameRegister != 0;
    if (InProlog && FrameIsSet)
    {
        FrameIsSet = (Record->Flags & UNW_FLAG_CHAININFO) != 0;
        for (Index = 0; Index < Record->SlotCount; Index += RtlpGetSlotCount(Record->Slots[Index]))
        {
            if (Record->Slots[Index].Operation == UnwindSetFrameRegister)
                FrameIsSet = Record->Slots[Index].Offset <= CodeOffset;
        }
    }

    if (FrameIsSet)
        *EstablisherFrame = CONTEXT_REGISTER(Context, Record->FrameRegister) - Record->FrameOffset * 16;

    if (InEntry && RtlpFindDescribedEpilog(Record, FunctionEntry, Rva, &Position))
    {
        RtlpUnwindDescribedEpilog(ImageBase, Record, Position, FrameIsSet, Context, EstablisherFrame, ContextPointers);
        return NULL;
    }
    if (InEntry && Record->Version != UNWIND_VERSION_EPILOG_CODES &&
        (Record->SlotCount != 0 || (Record->Flags & UNW_FLAG_CHAININFO)) &&
        RtlpUnwindEpilog(ImageBase, ControlPc, FunctionEntry, Record, FrameIsSet, Context, EstablisherFrame, ContextPointers))
    {
        return NULL;
    }

    for (;;)
    {
        FrameBase = Context->Rsp;
        if (Record->FrameRegister != 0 && (FrameIsSet || Links != 0))
            FrameBase = CONTEXT_REGISTER(Context, Record->FrameRegister) - Record->FrameOffset * 16;

        MachineFrame = RtlpUndoProlog(Record, CodeOffset, FrameBase, Context, ContextPointers);
        if (MachineFrame || !(Record->Flags & UNW_FLAG_CHAININFO) || ++Links > UNWIND_CHAIN_LIMIT)
            break;

        /* The prolog of the primary part ran completely before the chained part began */
        FunctionEntry = UNWIND_RECORD_TAIL(Record);
        Record = UNWIND_RECORD(ImageBase, FunctionEntry);
        CodeOffset = MAXULONG;
    }

    if (HandlerType == UNW_FLAG_NHANDLER && Context->Rsp < TERMINAL_STACK_LIMIT)
        return NULL;
    if (!MachineFrame)
        RtlpPopReturnAddress(Context);

    if (InProlog || (Record->Flags & UNW_FLAG_CHAININFO) ||
        !(Record->Flags & HandlerType & (UNW_FLAG_EHANDLER | UNW_FLAG_UHANDLER)))
    {
        return NULL;
    }

    Handler = UNWIND_RECORD_TAIL(Record);
    *HandlerData = Handler + 1;
    return (PEXCEPTION_ROUTINE)(ImageBase + *Handler);
}
