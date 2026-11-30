/*
 * PROJECT:     LiberNT
 * LICENSE:     GPL-3.0-or-later
 * PURPOSE:     WHP partition and guest-memory ownership
 */

#include <ntifs.h>
#include <wdmsec.h>
#include <pseh/pseh2.h>
#include <libernt/whpdevice.h>
#include "slat.h"
#include "vpstate.h"
#include "vpexit.h"
#include "svm.h"
#include "vmx.h"

#define WHP_RUN_IDLE 0
#define WHP_RUN_ACTIVE 1
#define WHP_RUN_CANCELLED 2

#define WHP_POOL_TAG 'PhWL'
#define WHP_PROCESSOR_COUNT 0x1fff
#define WHP_MAX_MAPPINGS 64
#define WHP_PIN_LIMIT (128ULL * 1024 * 1024)
#define WHP_GPA_LIMIT (1ULL << 32)

typedef struct
{
    ULONG64 Address;
    ULONG64 Size;
    ULONG Flags;
    PMDL Mdl;
} WHP_GPA_RANGE;

typedef struct
{
    FAST_MUTEX Lock;
    volatile LONG RunState;
    PEPROCESS Owner;
    BOOLEAN Configured;
    BOOLEAN Ready;
    volatile LONG Closing;
    BOOLEAN VpCreated;
    WHP_VP_STATE Vp;
    WHP_SVM_PAGES *Svm;
    WHP_VMX_PAGES *Vmx;
    ULONG64 Pinned;
    WHP_SLAT Translation;
    WHP_GPA_RANGE Range[WHP_MAX_MAPPINGS];
} WHP_PARTITION;

static const UNICODE_STRING WhpDeviceName = RTL_CONSTANT_STRING(L"\\Device\\LiberNTWhp");
static const UNICODE_STRING WhpLinkName = RTL_CONSTANT_STRING(L"\\DosDevices\\LiberNTWhp");
static const GUID WhpClass = {0xe867731f, 0x01a4, 0x4dd5, {0xa0, 0xe5, 0x5e, 0x5a, 0xa3, 0x24, 0x0a, 0xfa}};

static VOID
WhpReleaseRange(WHP_PARTITION *Partition, WHP_GPA_RANGE *Range)
{
    ASSERT(Range->Mdl != NULL && Partition->Pinned >= Range->Size);
    WhpSlatUnmap(&Partition->Translation, Range->Address, (ULONG)(Range->Size >> PAGE_SHIFT));
    MmUnlockPages(Range->Mdl);
    IoFreeMdl(Range->Mdl);
    Partition->Pinned -= Range->Size;
    RtlZeroMemory(Range, sizeof(*Range));
}

static NTSTATUS
WhpMap(WHP_PARTITION *Partition, const LNT_WHP_MAP *Map)
{
    WHP_GPA_RANGE *Slot = NULL;
    ULONG Index;
    ULONG64 End;
    PMDL Mdl;
    NTSTATUS Status = STATUS_SUCCESS;
    ULONG_PTR Source = (ULONG_PTR)Map->SourceAddress;

    if (!Map->Size || Map->Size > WHP_PIN_LIMIT || Map->Reserved ||
        ((Map->GuestAddress | Map->Size | Source) & (PAGE_SIZE - 1)) ||
        !Source || Source > (ULONG_PTR)MmHighestUserAddress ||
        Map->Size - 1 > (ULONG_PTR)MmHighestUserAddress - Source ||
        Map->GuestAddress >= WHP_GPA_LIMIT ||
        Map->Size > WHP_GPA_LIMIT - Map->GuestAddress ||
        !(Map->Flags & WHP_GPA_READ) ||
        (Map->Flags & ~(WHP_GPA_READ | WHP_GPA_WRITE | WHP_GPA_EXECUTE)))
        return STATUS_INVALID_PARAMETER;

    if (Map->Size > WHP_PIN_LIMIT - Partition->Pinned)
        return STATUS_QUOTA_EXCEEDED;

    End = Map->GuestAddress + Map->Size;
    for (Index = 0; Index < RTL_NUMBER_OF(Partition->Range); Index++)
    {
        WHP_GPA_RANGE *Range = &Partition->Range[Index];

        if (!Range->Mdl)
        {
            if (!Slot)
                Slot = Range;
        }
        else if (Map->GuestAddress < Range->Address + Range->Size && Range->Address < End)
        {
            return STATUS_CONFLICTING_ADDRESSES;
        }
    }
    if (!Slot)
        return STATUS_INSUFFICIENT_RESOURCES;

    Mdl = IoAllocateMdl((PVOID)Source, (ULONG)Map->Size, FALSE, FALSE, NULL);
    if (!Mdl)
        return STATUS_INSUFFICIENT_RESOURCES;

    _SEH2_TRY
    {
        MmProbeAndLockPages(Mdl, UserMode, (Map->Flags & WHP_GPA_WRITE) ? IoWriteAccess : IoReadAccess);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    if (!NT_SUCCESS(Status))
    {
        IoFreeMdl(Mdl);
        return Status;
    }

    Status = WhpSlatMap(&Partition->Translation, Map->GuestAddress, Mdl, Map->Flags);
    if (!NT_SUCCESS(Status))
    {
        MmUnlockPages(Mdl);
        IoFreeMdl(Mdl);
        return Status;
    }

    Slot->Address = Map->GuestAddress;
    Slot->Size = Map->Size;
    Slot->Flags = Map->Flags;
    Slot->Mdl = Mdl;
    Partition->Pinned += Map->Size;
    return STATUS_SUCCESS;
}

static NTSTATUS
WhpUnmap(WHP_PARTITION *Partition, const LNT_WHP_MAP *Map)
{
    ULONG Index;

    if (!Map->Size || Map->SourceAddress || Map->Flags || Map->Reserved)
        return STATUS_INVALID_PARAMETER;

    for (Index = 0; Index < RTL_NUMBER_OF(Partition->Range); Index++)
    {
        WHP_GPA_RANGE *Range = &Partition->Range[Index];
        if (Range->Mdl && Range->Address == Map->GuestAddress && Range->Size == Map->Size)
        {
            WhpReleaseRange(Partition, Range);
            return STATUS_SUCCESS;
        }
    }
    return STATUS_NOT_FOUND;
}

VOID
WhpEmulateCpuid(WHP_VP_STATE *State, UCHAR Length)
{
    WHP_REGISTER_VALUE *Reg = State->Registers;
    ULONG Leaf = (ULONG)Reg[WhpRax].Scalar;
    INT Cpu[4] = {0};

    switch (Leaf)
    {
        case 0:
            __cpuid(Cpu, 0);
            Cpu[0] = 1;
            break;
        case 1:
            __cpuid(Cpu, 1);
            Cpu[1] = 0;
            Cpu[2] = 0;
            /* FPU, PSE, TSC, CX8, CMOV and MMX are usable by this guest. */
            Cpu[3] &= (1u << 0) | (1u << 3) | (1u << 4) |
                      (1u << 8) | (1u << 15) | (1u << 23);
            break;
        case 0x80000000:
            Cpu[0] = (INT)0x80000000;
            break;
    }

    Reg[WhpRax].Scalar = (ULONG)Cpu[0];
    Reg[WhpRbx].Scalar = (ULONG)Cpu[1];
    Reg[WhpRcx].Scalar = (ULONG)Cpu[2];
    Reg[WhpRdx].Scalar = (ULONG)Cpu[3];
    Reg[WhpRip].Scalar += Length;
}

static VOID
WhpResetVp(WHP_VP_STATE *State)
{
    WHP_REGISTER_VALUE *Reg = State->Registers;
    ULONG Index;

    RtlZeroMemory(State, sizeof(*State));
    for (Index = WhpEs; Index <= WhpGs; Index++)
    {
        Reg[Index].Segment.Limit = 0xffff;
        Reg[Index].Segment.Attributes = 0x93;
    }
    Reg[WhpCs].Segment.Selector = 0xf000;
    Reg[WhpCs].Segment.Base = 0xffff0000;
    Reg[WhpCs].Segment.Attributes = 0x9b;
    Reg[WhpLdtr].Segment.Limit = 0xffff;
    Reg[WhpLdtr].Segment.Attributes = 0x82;
    Reg[WhpTr].Segment.Limit = 0xffff;
    Reg[WhpTr].Segment.Attributes = 0x8b;
    Reg[WhpGdtr].Table.Limit = 0xffff;
    Reg[WhpIdtr].Table.Limit = 0xffff;
    Reg[WhpRip].Scalar = 0xfff0;
    Reg[WhpRflags].Scalar = 2;
    Reg[WhpCr0].Scalar = 0x60000010;
}

static NTSTATUS
WhpRegisters(WHP_PARTITION *Partition, ULONG Code, PVOID Buffer,
             ULONG InputSize, ULONG OutputSize, PULONG_PTR Written)
{
    const LNT_WHP_REGISTERS *Request = Buffer;
    const UCHAR *Payload;
    UCHAR Slots[LNT_WHP_MAX_REGISTERS];
    ULONG NamesSize, ValuesSize, Count, Index;
    BOOLEAN Set = Code == IOCTL_WHP_SET_REGS;

    if (!Partition->VpCreated)
        return STATUS_INVALID_DEVICE_STATE;
    if (InputSize < sizeof(*Request) || Request->Index != 0 ||
        !Request->Count || Request->Count > LNT_WHP_MAX_REGISTERS)
        return STATUS_INVALID_PARAMETER;

    Payload = (const UCHAR *)(Request + 1);
    Count = Request->Count;
    NamesSize = Count * sizeof(ULONG);
    ValuesSize = Count * LNT_WHP_REGISTER_VALUE_SIZE;
    if (InputSize != sizeof(*Request) + NamesSize + (Set ? ValuesSize : 0))
        return STATUS_INVALID_PARAMETER;
    if (!Set && OutputSize < ValuesSize)
        return STATUS_BUFFER_TOO_SMALL;

    /* Validate the whole request first. For GET, the output shares the
     * METHOD_BUFFERED input storage, so save slot numbers before writing. */
    for (Index = 0; Index < Count; Index++)
    {
        ULONG Name;
        RtlCopyMemory(&Name, Payload + Index * sizeof(Name), sizeof(Name));
        if (Name <= WhpCr8)
            Slots[Index] = (UCHAR)Name;
        else if (Name == WHP_REGISTER_EFER)
            Slots[Index] = WhpEfer;
        else if (Name == WHP_REGISTER_APIC_BASE)
            Slots[Index] = WhpApicBase;
        else
            return STATUS_NOT_SUPPORTED;
    }

    if (Set)
    {
        for (Index = 0; Index < Count; Index++)
            RtlCopyMemory(&Partition->Vp.Registers[Slots[Index]],
                          Payload + NamesSize + Index * LNT_WHP_REGISTER_VALUE_SIZE,
                          LNT_WHP_REGISTER_VALUE_SIZE);
    }
    else
    {
        for (Index = 0; Index < Count; Index++)
            RtlCopyMemory((PUCHAR)Buffer + Index * LNT_WHP_REGISTER_VALUE_SIZE,
                          &Partition->Vp.Registers[Slots[Index]], LNT_WHP_REGISTER_VALUE_SIZE);
        *Written = ValuesSize;
    }
    return STATUS_SUCCESS;
}

/* Reads are confined to ranges pinned by this partition. The system mapping
 * stays valid until the MDL is unlocked, under the same partition mutex. */
static BOOLEAN
WhpReadGpa(const WHP_PARTITION *Partition, ULONG64 Address,
           PVOID Buffer, ULONG Size, ULONG RequiredFlags)
{
    ULONG Index;

    for (Index = 0; Index < RTL_NUMBER_OF(Partition->Range); Index++)
    {
        const WHP_GPA_RANGE *Range = &Partition->Range[Index];
        ULONG64 Offset;
        PUCHAR Bytes;

        if (!Range->Mdl || (Range->Flags & RequiredFlags) != RequiredFlags ||
            Address < Range->Address)
            continue;
        Offset = Address - Range->Address;
        if (Offset >= Range->Size || Size > Range->Size - Offset)
            continue;
        Bytes = MmGetSystemAddressForMdlSafe(Range->Mdl, NormalPagePriority |
                                           MdlMappingNoWrite | MdlMappingNoExecute);
        if (!Bytes)
            return FALSE;
        RtlCopyMemory(Buffer, Bytes + Offset, Size);
        return TRUE;
    }
    return FALSE;
}

static BOOLEAN
WhpInstructionGpa(const WHP_PARTITION *Partition, ULONG Linear, PULONG64 Address)
{
    const WHP_REGISTER_VALUE *Reg = Partition->Vp.Registers;
    const ULONG64 Mask = 0x000ffffffffff000ULL;
    ULONG64 Table = Reg[WhpCr3].Scalar;
    ULONG64 Entry;
    ULONG Entry32;

    if (!(Reg[WhpCr0].Scalar & (1u << 31)))
    {
        *Address = Linear;
        return TRUE;
    }
    if (Reg[WhpCr4].Scalar & (1u << 5)) /* PAE */
    {
        Table &= ~31ULL;
        if (!WhpReadGpa(Partition, Table + 8 * (Linear >> 30),
                       &Entry, sizeof(Entry), WHP_GPA_READ) || !(Entry & 1))
            return FALSE;
        Table = Entry & Mask;
        if (!WhpReadGpa(Partition, Table + 8 * ((Linear >> 21) & 511),
                       &Entry, sizeof(Entry), WHP_GPA_READ) || !(Entry & 1))
            return FALSE;
        if (Entry & (1u << 7))
        {
            *Address = (Entry & Mask & ~0x1fffffULL) | (Linear & 0x1fffff);
            return TRUE;
        }
        Table = Entry & Mask;
        if (!WhpReadGpa(Partition, Table + 8 * ((Linear >> 12) & 511),
                       &Entry, sizeof(Entry), WHP_GPA_READ) || !(Entry & 1))
            return FALSE;
        *Address = (Entry & Mask) | (Linear & 0xfff);
        return TRUE;
    }

    Table &= 0xfffff000ULL;
    if (!WhpReadGpa(Partition, Table + 4 * (Linear >> 22),
                   &Entry32, sizeof(Entry32), WHP_GPA_READ) || !(Entry32 & 1))
        return FALSE;
    if ((Reg[WhpCr4].Scalar & (1u << 4)) && (Entry32 & (1u << 7)))
    {
        *Address = (Entry32 & 0xffc00000) | (Linear & 0x3fffff) |
                   ((ULONG64)(Entry32 & 0x001fe000) << 19);
        return TRUE;
    }
    Table = Entry32 & 0xfffff000;
    if (!WhpReadGpa(Partition, Table + 4 * ((Linear >> 12) & 1023),
                   &Entry32, sizeof(Entry32), WHP_GPA_READ) || !(Entry32 & 1))
        return FALSE;
    *Address = (Entry32 & 0xfffff000) | (Linear & 0xfff);
    return TRUE;
}

/* Return the WHV_TRANSLATE_GVA_RESULT_CODE. This walk does not modify
 * guest page table entries. */
static ULONG
WhpTranslateAddress(const WHP_PARTITION *Partition, ULONG64 Address, PULONG64 Physical)
{
    const WHP_REGISTER_VALUE *Reg = Partition->Vp.Registers;
    ULONG64 Translated;
    ULONG Index;

    if (Reg[WhpEfer].Scalar & (1ULL << 10))
    {
        const ULONG64 Frame = 0x000ffffffffff000ULL;
        ULONG64 Table = Reg[WhpCr3].Scalar & Frame;
        ULONG Shift;

        if ((Reg[WhpCr4].Scalar & (1u << 12)) ||
            (Address >> 47 && Address >> 47 != 0x1ffff))
            return 3; /* InvalidPageTableFlags */
        for (Shift = 39; ; Shift -= 9)
        {
            ULONG64 Entry, Mask;
            if (!WhpReadGpa(Partition, Table + 8 * ((Address >> Shift) & 511),
                            &Entry, sizeof(Entry), WHP_GPA_READ))
                return 4; /* GpaUnmapped */
            if (!(Entry & 1))
                return 1; /* PageNotPresent */
            Table = Entry & Frame;
            if (Shift == 12 || (Entry & 0x80))
            {
                if (Shift == 39)
                    return 3;
                Mask = (1ULL << Shift) - 1;
                if (Shift != 12 && (Table & Mask & ~(1ULL << 12)))
                    return 3;
                Translated = (Table & ~Mask) | (Address & Mask);
                break;
            }
        }
    }
    else
    {
        if (Address > MAXULONG)
            return 3;
        if (!WhpInstructionGpa(Partition, (ULONG)Address, &Translated))
            return 1;
    }

    *Physical = Translated;
    for (Index = 0; Index < RTL_NUMBER_OF(Partition->Range); Index++)
    {
        const WHP_GPA_RANGE *Range = &Partition->Range[Index];
        if (Range->Mdl && Translated >= Range->Address &&
            Translated - Range->Address < Range->Size)
            return 0; /* Success */
    }
    return 4;
}

static VOID
WhpCompleteMemoryExit(const WHP_PARTITION *Partition, WHP_EXIT_CONTEXT *Exit)
{
    WHP_EXIT_MEMORY *Memory = &Exit->Detail.Memory;
    BOOLEAN Default32 = (Exit->Vp.Cs.Attributes & 0x4000) != 0;
    ULONG Count;
    UCHAR Length;

    for (Count = 0; Count < 15; Count++)
    {
        ULONG64 Address;
        ULONG64 Offset = Exit->Vp.Rip + Count;

        if (Offset > Exit->Vp.Cs.Limit ||
            !WhpInstructionGpa(Partition, (ULONG)(Exit->Vp.Cs.Base + Offset), &Address) ||
            !WhpReadGpa(Partition, Address, &Memory->Bytes[Count], 1, WHP_GPA_EXECUTE))
            break;
    }

    Length = WhpMmioInstructionLength(Memory->Bytes, Count, Default32);
    if (!Length)
    {
        RtlZeroMemory(Memory, sizeof(*Memory));
        Exit->Reason = WhpExitUnsupported;
        return;
    }
    Memory->ByteCount = Length;
    RtlZeroMemory(Memory->Bytes + Length, sizeof(Memory->Bytes) - Length);
    Exit->Vp.LengthCr8 |= Length;
}

static NTSTATUS
WhpDispatchRequest(WHP_PARTITION *Partition, ULONG Code, PVOID Buffer,
                   ULONG InputSize, ULONG OutputSize, PULONG_PTR Written)
{
    if (Partition->Closing)
        return STATUS_FILE_CLOSED;
    if (PsGetCurrentProcess() != Partition->Owner)
        return STATUS_ACCESS_DENIED;

    switch (Code)
    {
        case IOCTL_WHP_CAPABILITY:
        {
            /* Capability codes and payload sizes follow WinHvPlatformDefs.h. */
            ULONG64 Value = 0;
            ULONG Size;
            INT Cpu[4];

            if (InputSize != sizeof(ULONG))
                return STATUS_INVALID_PARAMETER;
            switch (*(PULONG)Buffer)
            {
                case 0: /* HypervisorPresent */
                    Size = sizeof(ULONG);
                    Value = WhpSvmAvailable() || WhpVmxAvailable();
                    break;
                case 1: /* Features */
                case 2: /* ExtendedVmExits */
                case 3: /* ExceptionExitBitmap */
                case 0x1001: /* ProcessorFeatures */
                    Size = sizeof(ULONG64);
                    break;
                case 0x1000: /* ProcessorVendor */
                    Size = sizeof(ULONG);
                    __cpuid(Cpu, 0);
                    if (Cpu[1] == 0x756e6547 && Cpu[3] == 0x49656e69 && Cpu[2] == 0x6c65746e)
                        Value = 1; /* Intel */
                    else if (Cpu[1] != 0x68747541 || Cpu[3] != 0x69746e65 || Cpu[2] != 0x444d4163)
                        return STATUS_NOT_SUPPORTED;
                    break;
                case 0x1002: /* ProcessorClFlushSize, log2(bytes) */
                    Size = sizeof(UCHAR);
                    __cpuid(Cpu, 1);
                    if (Cpu[3] & (1u << 19))
                    {
                        ULONG Line = ((ULONG)Cpu[1] >> 8) & 0xff;
                        if (Line && !(Line & (Line - 1)))
                        {
                            for (Value = 3; Line > 1; Line >>= 1)
                                Value++;
                        }
                    }
                    break;
                default:
                    return STATUS_NOT_SUPPORTED;
            }
            if (OutputSize < Size)
                return STATUS_BUFFER_TOO_SMALL;
            RtlCopyMemory(Buffer, &Value, Size);
            *Written = Size;
            return STATUS_SUCCESS;
        }

        case IOCTL_WHP_TRANSLATE:
        {
            const LNT_WHP_TRANSLATE *Request = Buffer;
            LNT_WHP_TRANSLATION Result = {0};

            if (InputSize != sizeof(*Request) || Request->Index)
                return STATUS_INVALID_PARAMETER;
            if (Request->Flags)
                return STATUS_NOT_SUPPORTED;
            if (!Partition->VpCreated)
                return STATUS_INVALID_DEVICE_STATE;
            if (OutputSize < sizeof(Result))
                return STATUS_BUFFER_TOO_SMALL;
            Result.Code = WhpTranslateAddress(Partition, Request->GuestVirtualAddress,
                                              &Result.GuestPhysicalAddress);
            RtlCopyMemory(Buffer, &Result, sizeof(Result));
            *Written = sizeof(Result);
            return STATUS_SUCCESS;
        }

        case IOCTL_WHP_GET_PROPERTY:
            if (InputSize != sizeof(ULONG))
                return STATUS_INVALID_PARAMETER;
            if (*(PULONG)Buffer != WHP_PROCESSOR_COUNT)
                return STATUS_NOT_SUPPORTED;
            if (!Partition->Configured)
                return STATUS_INVALID_DEVICE_STATE;
            if (OutputSize < sizeof(ULONG))
                return STATUS_BUFFER_TOO_SMALL;
            *(PULONG)Buffer = 1;
            *Written = sizeof(ULONG);
            return STATUS_SUCCESS;

        case IOCTL_WHP_PROPERTY:
        {
            LNT_WHP_PROPERTY *Property = Buffer;
            /* KvikDOS supplies a zero-extended 64-bit processor count. The
             * documented value occupies its low 32 bits. */
            if (Partition->Ready || InputSize < sizeof(*Property) + sizeof(ULONG) ||
                InputSize > sizeof(*Property) + LNT_WHP_MAX_PROPERTY ||
                Property->Code != WHP_PROCESSOR_COUNT ||
                Property->Size != InputSize - sizeof(*Property) ||
                *(PULONG)(Property + 1) != 1)
                return STATUS_INVALID_PARAMETER;
            Partition->Configured = TRUE;
            return STATUS_SUCCESS;
        }

        case IOCTL_WHP_SETUP:
        {
            NTSTATUS Status;
            if (InputSize || Partition->Ready || !Partition->Configured)
                return STATUS_INVALID_DEVICE_STATE;
            Status = WhpSlatInitialize(&Partition->Translation);
            if (NT_SUCCESS(Status))
                Partition->Ready = TRUE;
            return Status;
        }

        case IOCTL_WHP_MAP:
        case IOCTL_WHP_UNMAP:
            if (!Partition->Ready)
                return STATUS_INVALID_DEVICE_STATE;
            if (InputSize != sizeof(LNT_WHP_MAP))
                return STATUS_INVALID_PARAMETER;
            return Code == IOCTL_WHP_MAP ? WhpMap(Partition, Buffer) : WhpUnmap(Partition, Buffer);

        case IOCTL_WHP_CREATE_VP:
        case IOCTL_WHP_DELETE_VP:
        {
            const LNT_WHP_VP *Vp = Buffer;
            BOOLEAN Create = Code == IOCTL_WHP_CREATE_VP;
            if (!Partition->Ready || Partition->VpCreated == Create)
                return STATUS_INVALID_DEVICE_STATE;
            if (InputSize != sizeof(*Vp) || Vp->Index || Vp->Flags)
                return STATUS_INVALID_PARAMETER;
            if (Create && Partition->Translation.Intel)
            {
                Partition->Vmx = WhpVmxAllocate();
                if (!Partition->Vmx)
                    return STATUS_INSUFFICIENT_RESOURCES;
            }
            if (Create && !Partition->Translation.Intel)
            {
                Partition->Svm = WhpSvmAllocate(Partition->Translation.RootPhysical);
                if (!Partition->Svm)
                    return STATUS_INSUFFICIENT_RESOURCES;
            }
            if (!Create && Partition->Vmx)
            {
                MmFreeContiguousMemory(Partition->Vmx);
                Partition->Vmx = NULL;
            }
            if (!Create && Partition->Svm)
            {
                MmFreeContiguousMemory(Partition->Svm);
                Partition->Svm = NULL;
            }
            if (Create)
                WhpResetVp(&Partition->Vp);
            Partition->VpCreated = Create;
            return STATUS_SUCCESS;
        }

        case IOCTL_WHP_RUN_VP:
        {
            NTSTATUS Status;

            if (InputSize != sizeof(ULONG) || *(PULONG)Buffer != 0)
                return STATUS_INVALID_PARAMETER;
            if (!Partition->VpCreated)
                return STATUS_INVALID_DEVICE_STATE;
            if (OutputSize < sizeof(WHP_EXIT_CONTEXT))
                return STATUS_BUFFER_TOO_SMALL;
            InterlockedExchange(&Partition->RunState, WHP_RUN_ACTIVE);
            do
            {
                if (Partition->Vmx)
                    Status = WhpVmxRun(Partition->Vmx, Partition->Translation.RootPhysical,
                                       &Partition->Vp, Buffer);
                else
                    Status = WhpSvmRun(Partition->Svm, &Partition->Vp, Buffer);
            } while (NT_SUCCESS(Status) &&
                     ((WHP_EXIT_CONTEXT *)Buffer)->Reason == WhpExitNone &&
                     !InterlockedCompareExchange(&Partition->Closing, 0, 0) &&
                     InterlockedCompareExchange(&Partition->RunState, 0, 0) == WHP_RUN_ACTIVE);
            InterlockedExchange(&Partition->RunState, WHP_RUN_IDLE);
            if (NT_SUCCESS(Status))
            {
                WHP_EXIT_CONTEXT *Exit = Buffer;
                if (Exit->Reason == WhpExitNone)
                    Exit->Reason = WhpExitCancelled;
                if (Exit->Reason == WhpExitMemory && !Exit->Detail.Memory.ByteCount)
                    WhpCompleteMemoryExit(Partition, Exit);
                *Written = sizeof(*Exit);
            }
            return Status;
        }

        case IOCTL_WHP_INTERRUPT:
        {
            const LNT_WHP_INTERRUPT *Request = Buffer;

            /* Real-mode PIC interrupts use vectors below 0x10. */
            if (InputSize != sizeof(*Request) || Request->Flags ||
                Request->Destination || Request->Vector > 0xff)
                return STATUS_INVALID_PARAMETER;
            if (!Partition->VpCreated)
                return STATUS_INVALID_DEVICE_STATE;
            if (Partition->Vp.InterruptPending &&
                Partition->Vp.PendingVector != Request->Vector)
                return STATUS_DEVICE_BUSY;
            Partition->Vp.PendingVector = (UCHAR)Request->Vector;
            Partition->Vp.InterruptPending = TRUE;
            return STATUS_SUCCESS;
        }

        case IOCTL_WHP_GET_REGS:
        case IOCTL_WHP_SET_REGS:
            return WhpRegisters(Partition, Code, Buffer, InputSize, OutputSize, Written);

        default:
            return STATUS_NOT_SUPPORTED;
    }
}

static VOID
WhpCleanup(WHP_PARTITION *Partition)
{
    ULONG Index;

    InterlockedExchange(&Partition->Closing, TRUE);
    ExAcquireFastMutex(&Partition->Lock);
    for (Index = 0; Index < RTL_NUMBER_OF(Partition->Range); Index++)
    {
        if (Partition->Range[Index].Mdl)
            WhpReleaseRange(Partition, &Partition->Range[Index]);
    }
    ASSERT(Partition->Pinned == 0);
    if (Partition->Svm)
    {
        MmFreeContiguousMemory(Partition->Svm);
        Partition->Svm = NULL;
    }
    if (Partition->Vmx)
    {
        MmFreeContiguousMemory(Partition->Vmx);
        Partition->Vmx = NULL;
    }
    WhpSlatDestroy(&Partition->Translation);
    ExReleaseFastMutex(&Partition->Lock);
}

static NTSTATUS NTAPI
WhpDispatch(PDEVICE_OBJECT Device, PIRP Irp)
{
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    PFILE_OBJECT File = Stack->FileObject;
    WHP_PARTITION *Partition = File->FsContext;
    NTSTATUS Status = STATUS_SUCCESS;
    ULONG_PTR Written = 0;

    UNREFERENCED_PARAMETER(Device);
    PAGED_CODE();

    if (Stack->MajorFunction != IRP_MJ_CREATE && !Partition)
    {
        Status = STATUS_INVALID_HANDLE;
        goto Complete;
    }

    switch (Stack->MajorFunction)
    {
        case IRP_MJ_CREATE:
            if (File->FileName.Length)
            {
                Status = STATUS_OBJECT_NAME_NOT_FOUND;
                break;
            }
            Partition = ExAllocatePoolZero(NonPagedPoolNx, sizeof(*Partition), WHP_POOL_TAG);
            if (!Partition)
            {
                Status = STATUS_INSUFFICIENT_RESOURCES;
                break;
            }
            ExInitializeFastMutex(&Partition->Lock);
            Partition->Owner = PsGetCurrentProcess();
            ObReferenceObject(Partition->Owner);
            File->FsContext = Partition;
            break;

        case IRP_MJ_CLEANUP:
            WhpCleanup(Partition);
            break;

        case IRP_MJ_CLOSE:
            ASSERT(Partition->Closing);
            File->FsContext = NULL;
            ObDereferenceObject(Partition->Owner);
            ExFreePoolWithTag(Partition, WHP_POOL_TAG);
            break;

        case IRP_MJ_DEVICE_CONTROL:
            if (Stack->Parameters.DeviceIoControl.IoControlCode == IOCTL_WHP_CANCEL_VP)
            {
                const LNT_WHP_VP *Vp = Irp->AssociatedIrp.SystemBuffer;
                if (PsGetCurrentProcess() != Partition->Owner)
                    Status = STATUS_ACCESS_DENIED;
                else if (Stack->Parameters.DeviceIoControl.InputBufferLength != sizeof(*Vp) ||
                         Vp->Index || Vp->Flags)
                    Status = STATUS_INVALID_PARAMETER;
                else
                    InterlockedCompareExchange(&Partition->RunState, WHP_RUN_CANCELLED, WHP_RUN_ACTIVE);
                break;
            }
            ExAcquireFastMutex(&Partition->Lock);
            Status = WhpDispatchRequest(Partition, Stack->Parameters.DeviceIoControl.IoControlCode,
                                        Irp->AssociatedIrp.SystemBuffer,
                                        Stack->Parameters.DeviceIoControl.InputBufferLength,
                                        Stack->Parameters.DeviceIoControl.OutputBufferLength, &Written);
            ExReleaseFastMutex(&Partition->Lock);
            break;

        default:
            Status = STATUS_INVALID_DEVICE_REQUEST;
            break;
    }

Complete:
    Irp->IoStatus.Status = Status;
    Irp->IoStatus.Information = Written;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return Status;
}

/*
 * Read-only preflight. CPUID tells us whether the instructions exist, but the
 * firmware and the outer hypervisor can still withhold the required controls.
 */
static const char *
WhpProbeHost(VOID)
{
    INT Cpu[4];
    const ULONG VmxSecondary = (1u << 1) | (1u << 7); /* EPT, unrestricted guest */
    const ULONG64 EptRequired = (1ULL << 6) | (1ULL << 14) |
                                (1ULL << 20) | (1ULL << 25);

    __cpuid(Cpu, 0);
    _SEH2_TRY
    {
        if (Cpu[1] == 0x756e6547 && Cpu[3] == 0x49656e69 && Cpu[2] == 0x6c65746e)
        {
            __cpuid(Cpu, 1);
            if (!(Cpu[2] & (1 << 5)))
                _SEH2_YIELD(return "VMX is absent from CPUID");
            if ((__readmsr(0x3a) & 5) != 5)
                _SEH2_YIELD(return "VMX is not enabled and locked by firmware");
            if (!(__readmsr(0x482) & (1ULL << 63)) ||
                ((__readmsr(0x48b) >> 32) & VmxSecondary) != VmxSecondary ||
                (__readmsr(0x48c) & EptRequired) != EptRequired)
                _SEH2_YIELD(return "VMX lacks required EPT or unrestricted guest controls");
            _SEH2_YIELD(return "VMX and EPT controls available");
        }
        if (Cpu[1] == 0x68747541 && Cpu[3] == 0x69746e65 && Cpu[2] == 0x444d4163)
        {
            __cpuid(Cpu, 0x80000000);
            if ((ULONG)Cpu[0] < 0x8000000a)
                _SEH2_YIELD(return "SVM capability leaf is absent");
            __cpuid(Cpu, 0x80000001);
            if (!(Cpu[2] & (1 << 2)) || !(Cpu[3] & (1 << 20)))
                _SEH2_YIELD(return "SVM or NX is absent from CPUID");
            if (__readmsr(0xc0010114) & (1ULL << 4))
                _SEH2_YIELD(return "SVM is disabled by firmware");
            __cpuid(Cpu, 0x8000000a);
            if (!(Cpu[3] & 1) || (ULONG)Cpu[1] <= 1)
                _SEH2_YIELD(return "SVM lacks nested paging or guest ASIDs");
            _SEH2_YIELD(return "SVM and nested paging controls available");
        }
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        _SEH2_YIELD(return "virtualization capability MSR is inaccessible");
    }
    _SEH2_END;
    return "unsupported processor vendor";
}

static VOID NTAPI
WhpUnload(PDRIVER_OBJECT Driver)
{
    IoDeleteSymbolicLink((PUNICODE_STRING)&WhpLinkName);
    IoDeleteDevice(Driver->DeviceObject);
}

NTSTATUS NTAPI
DriverEntry(PDRIVER_OBJECT Driver, PUNICODE_STRING RegistryPath)
{
    PDEVICE_OBJECT Device;
    NTSTATUS Status;

    UNREFERENCED_PARAMETER(RegistryPath);

    Status = IoCreateDeviceSecure(Driver, 0, (PUNICODE_STRING)&WhpDeviceName,
                                  FILE_DEVICE_UNKNOWN, FILE_DEVICE_SECURE_OPEN, FALSE,
                                  &SDDL_DEVOBJ_SYS_ALL_ADM_ALL, &WhpClass, &Device);
    if (!NT_SUCCESS(Status))
        return Status;

    Status = IoCreateSymbolicLink((PUNICODE_STRING)&WhpLinkName, (PUNICODE_STRING)&WhpDeviceName);
    if (!NT_SUCCESS(Status))
    {
        IoDeleteDevice(Device);
        return Status;
    }

    Driver->MajorFunction[IRP_MJ_CREATE] = WhpDispatch;
    Driver->MajorFunction[IRP_MJ_CLEANUP] = WhpDispatch;
    Driver->MajorFunction[IRP_MJ_CLOSE] = WhpDispatch;
    Driver->MajorFunction[IRP_MJ_DEVICE_CONTROL] = WhpDispatch;
    Driver->DriverUnload = WhpUnload;
    DbgPrint("lntwhp: %s\n", WhpProbeHost());
    Device->Flags &= ~DO_DEVICE_INITIALIZING;
    return STATUS_SUCCESS;
}
