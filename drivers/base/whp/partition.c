/*
 * PROJECT:     LiberNT
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     WHP partition and guest-memory ownership
 */

#include <ntifs.h>
#include <immintrin.h>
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
#define WHP_EXTENDED_EXITS 1
#define WHP_EXCEPTION_BITMAP 2
#define WHP_PROCESSOR_VENDOR 0x1000
#define WHP_PROCESSOR_FEATURES 0x1001
#define WHP_PROCESSOR_CLFLUSH 0x1002
#define WHP_PROCESSOR_COUNT 0x1fff
#define WHP_EXCEPTION_BITMAP_SUPPORTED ((1u << 1) | (1u << 3) | (1u << 6) | (1u << 13))
#define WHP_MAX_MAPPINGS 64
#define WHP_MAX_VPS 2
#define WHP_PIN_LIMIT (512ULL * 1024 * 1024)
/* Each MDL, including its PFN array, must fit in the signed MDL.Size field. */
#define WHP_MDL_BYTES (2048 * PAGE_SIZE)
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
    WHP_VP_STATE State;
    WHP_SVM_PAGES *Svm;
    WHP_VMX_PAGES *Vmx;
    volatile LONG RunState;
    BOOLEAN Created;
} WHP_VP;

typedef struct
{
    FAST_MUTEX Lock;
    volatile LONG ProcessorCount;
    PEPROCESS Owner;
    BOOLEAN Ready;
    volatile LONG Closing;
    BOOLEAN ReportedUnsupportedRegister;
    ULONG64 ExtendedExits;
    ULONG ExceptionBitmap;
    WHP_VP Vp[WHP_MAX_VPS];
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
    PMDL Mdl = Range->Mdl;
    ASSERT(Mdl != NULL && Partition->Pinned >= Range->Size);
    WhpSlatUnmap(&Partition->Translation, Range->Address, (ULONG)(Range->Size >> PAGE_SHIFT));
    while (Mdl)
    {
        PMDL Next = Mdl->Next;
        MmUnlockPages(Mdl);
        IoFreeMdl(Mdl);
        Mdl = Next;
    }
    Partition->Pinned -= Range->Size;
    RtlZeroMemory(Range, sizeof(*Range));
}

static NTSTATUS
WhpMap(WHP_PARTITION *Partition, const LNT_WHP_MAP *Map)
{
    WHP_GPA_RANGE *Slot = NULL;
    ULONG Index;
    ULONG64 End;
    PMDL Mdl, *Tail;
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

    /* Track each installed chunk immediately so failure uses ordinary unmap. */
    Slot->Address = Map->GuestAddress;
    Slot->Flags = Map->Flags;
    Tail = &Slot->Mdl;
    while (Slot->Size < Map->Size)
    {
        ULONG Bytes = (ULONG)min(Map->Size - Slot->Size, WHP_MDL_BYTES);
        Mdl = IoAllocateMdl((PVOID)(Source + Slot->Size), Bytes, FALSE, FALSE, NULL);
        if (!Mdl)
        {
            Status = STATUS_INSUFFICIENT_RESOURCES;
            break;
        }

        _SEH2_TRY
        {
            MmProbeAndLockPages(Mdl, UserMode, (Map->Flags & WHP_GPA_WRITE) ? IoWriteAccess : IoReadAccess);
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            Status = _SEH2_GetExceptionCode();
        }
        _SEH2_END;
        if (NT_SUCCESS(Status))
        {
            Status = WhpSlatMap(&Partition->Translation, Slot->Address + Slot->Size, Mdl, Map->Flags);
            if (!NT_SUCCESS(Status))
                MmUnlockPages(Mdl);
        }
        if (!NT_SUCCESS(Status))
        {
            IoFreeMdl(Mdl);
            break;
        }
        *Tail = Mdl;
        Tail = &Mdl->Next;
        Slot->Size += Bytes;
        Partition->Pinned += Bytes;
    }
    if (!NT_SUCCESS(Status))
    {
        if (Slot->Mdl)
            WhpReleaseRange(Partition, Slot);
        else
            RtlZeroMemory(Slot, sizeof(*Slot));
        return Status;
    }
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

ULONG64
WhpGuestCr4Mask(VOID)
{
    const ULONG64 LegacyControls = 0x7ff;
    const ULONG64 Fsgsbase = 1ULL << 16;
    INT Cpu[4];

    __cpuid(Cpu, 0);
    if ((ULONG)Cpu[0] < 7)
        return LegacyControls;
    __cpuidex(Cpu, 7, 0);
    /* Both hardware backends save and restore the guest FS/GS bases. */
    return LegacyControls | ((Cpu[1] & 1) ? Fsgsbase : 0);
}

VOID
WhpCpuidDefaults(ULONG Leaf, INT Cpu[4])
{
    RtlZeroMemory(Cpu, 4 * sizeof(*Cpu));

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
}

VOID
WhpEmulateCpuid(WHP_VP_STATE *State, UCHAR Length)
{
    WHP_REGISTER_VALUE *Reg = State->Registers;
    INT Cpu[4];

    WhpCpuidDefaults((ULONG)Reg[WhpRax].Scalar, Cpu);
    Reg[WhpRax].Scalar = (ULONG)Cpu[0];
    Reg[WhpRbx].Scalar = (ULONG)Cpu[1];
    Reg[WhpRcx].Scalar = (ULONG)Cpu[2];
    Reg[WhpRdx].Scalar = (ULONG)Cpu[3];
    Reg[WhpRip].Scalar += Length;
}

/* With hardware breakpoints disabled, guest MOV DR uses the private vCPU state. */
BOOLEAN
WhpMoveDebugRegister(WHP_VP_STATE *State, ULONG DebugRegister,
                     ULONG GeneralRegister, BOOLEAN Read)
{
    WHP_REGISTER_VALUE *Reg = State->Registers;
    ULONG Slot;
    ULONG64 Value = Reg[GeneralRegister].Scalar;

    if (Reg[WhpSs].Segment.Attributes & 0x60)
        return FALSE; /* The caller cannot emulate privileged MOV DR here. */

    if (DebugRegister == 4 || DebugRegister == 5)
    {
        if (Reg[WhpCr4].Scalar & (1u << 3))
            return FALSE;
        DebugRegister += 2; /* DR4/DR5 aliases with CR4.DE clear. */
    }

    Slot = DebugRegister <= 3 ? WhpDr0 + DebugRegister : WhpDr6 + DebugRegister - 6;
    if (Read)
        Reg[GeneralRegister].Scalar = Reg[Slot].Scalar;
    else
    {
        if (Slot == WhpDr7)
        {
            if (Value & (WHP_DR7_BREAKPOINT_ENABLES | WHP_DR7_GENERAL_DETECT))
                return FALSE;
            Value |= WHP_DR7_RESERVED_ONE;
        }
        Reg[Slot].Scalar = (ULONG)Value;
    }

    return TRUE;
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
    Reg[WhpDr6].Scalar = 0xffff0ff0;
    Reg[WhpDr7].Scalar = WHP_DR7_RESERVED_ONE;
    Reg[WhpPat].Scalar = WHP_RESET_PAT;
}

/* 64-bit FXSAVE has two 16-byte headers followed by ST/MM and XMM slots. */
#define WHP_FX_HEADER_SIZE 16
#define WHP_FX_MXCSR 24
#define WHP_FX_MXCSR_MASK 28
#define WHP_FX_ST0 32
#define WHP_FX_XMM0 160
#define WHP_REGISTER_XMM0 0x1000
#define WHP_REGISTER_FPMMX0 0x1010
#define WHP_REGISTER_FP_CONTROL 0x1018
#define WHP_REGISTER_XMM_CONTROL 0x1019
#define WHP_FX_REGISTER_SLOT_BASE WhpRegisterCount

static ULONG
WhpFxOffset(UCHAR Slot)
{
    ULONG Name = WHP_REGISTER_XMM0 + Slot - WHP_FX_REGISTER_SLOT_BASE;

    if (Name < WHP_REGISTER_FPMMX0)
        return WHP_FX_XMM0 + (Name - WHP_REGISTER_XMM0) * LNT_WHP_REGISTER_VALUE_SIZE;
    if (Name < WHP_REGISTER_FP_CONTROL)
        return WHP_FX_ST0 + (Name - WHP_REGISTER_FPMMX0) * LNT_WHP_REGISTER_VALUE_SIZE;
    return Name == WHP_REGISTER_FP_CONTROL ? 0 : WHP_FX_HEADER_SIZE;
}

static VOID
WhpInitializeFxMask(UCHAR *GuestFx)
{
    DECLSPEC_ALIGN(16) UCHAR HostFx[512];
    ULONG Mask;

    _fxsave64(HostFx);
    RtlCopyMemory(&Mask, HostFx + WHP_FX_MXCSR_MASK, sizeof(Mask));
    if (Mask == 0)
        Mask = 0xffbf; /* Architectural fallback when FXSAVE reports no mask. */
    RtlCopyMemory(GuestFx + WHP_FX_MXCSR_MASK, &Mask, sizeof(Mask));
}

static VOID
WhpSetFxRegister(UCHAR *GuestFx, UCHAR Slot, const UCHAR *Source)
{
    ULONG Offset = WhpFxOffset(Slot);
    ULONG Used = LNT_WHP_REGISTER_VALUE_SIZE;

    if (Offset == WHP_FX_HEADER_SIZE)
        Used = WHP_FX_MXCSR_MASK - WHP_FX_HEADER_SIZE; /* Keep the hardware mask. */
    else if (Offset >= WHP_FX_ST0 && Offset < WHP_FX_XMM0)
        Used = 10; /* The other six bytes of an x87 slot are reserved. */

    RtlCopyMemory(GuestFx + Offset, Source, Used);
    if (Offset == 0)
    {
        GuestFx[5] = 0; /* Reserved following FTW. */
        GuestFx[7] &= 7; /* Only 11 bits make up the x87 opcode. */
    }
}

static BOOLEAN
WhpValidMemoryTypes(ULONG64 Value, ULONG MaximumType)
{
    ULONG Index;

    for (Index = 0; Index < 8; Index++, Value >>= 8)
    {
        ULONG Type = (UCHAR)Value;
        if (Type > MaximumType || Type == 2 || Type == 3)
            return FALSE;
    }
    return TRUE;
}

static BOOLEAN
WhpCanonicalAddress(ULONG64 Value)
{
    return Value >> 47 == 0 || Value >> 47 == 0x1ffff;
}

static NTSTATUS
WhpRegisters(WHP_PARTITION *Partition, ULONG Code, PVOID Buffer,
             ULONG InputSize, ULONG OutputSize, PULONG_PTR Written)
{
    const LNT_WHP_REGISTERS *Request = Buffer;
    const UCHAR *Payload;
    WHP_VP *Vp;
    UCHAR Slots[LNT_WHP_MAX_REGISTERS];
    UCHAR *GuestFx;
    ULONG MxcsrMask;
    ULONG NamesSize, ValuesSize, Count, Index;
    BOOLEAN Set = Code == IOCTL_WHP_SET_REGS;

    if (InputSize < sizeof(*Request) || Request->Index >= (ULONG)Partition->ProcessorCount ||
        !Request->Count || Request->Count > LNT_WHP_MAX_REGISTERS)
        return STATUS_INVALID_PARAMETER;

    Vp = &Partition->Vp[Request->Index];
    if (!Vp->Created)
        return STATUS_INVALID_DEVICE_STATE;

    GuestFx = Vp->Vmx ? Vp->Vmx->GuestFx : Vp->Svm->GuestFx;
    RtlCopyMemory(&MxcsrMask, GuestFx + WHP_FX_MXCSR_MASK, sizeof(MxcsrMask));
    if (MxcsrMask == 0)
        MxcsrMask = 0xffbf;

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
        if (Name <= WhpCr8 ||
            (Name >= WhpDr0 && Name <= WhpDr7))
            Slots[Index] = (UCHAR)Name;
        else if (Name >= WHP_REGISTER_XMM0 && Name <= WHP_REGISTER_XMM_CONTROL)
            Slots[Index] = (UCHAR)(WHP_FX_REGISTER_SLOT_BASE + Name - WHP_REGISTER_XMM0);
        else if (Name == WHP_REGISTER_EFER)
            Slots[Index] = WhpEfer;
        else if (Name == WHP_REGISTER_APIC_BASE)
            Slots[Index] = WhpApicBase;
        else if (Name == WHP_REGISTER_TSC)
            Slots[Index] = WhpTsc;
        else if (Name == WHP_REGISTER_TSC_AUX && (Vp->Vmx || WhpSvmHasNextRip()))
            Slots[Index] = WhpTscAux;
        else if (Name == WHP_REGISTER_KERNEL_GS_BASE)
            Slots[Index] = WhpKernelGsBase;
        else if (Name >= WHP_REGISTER_PAT && Name <= WHP_REGISTER_SFMASK)
            Slots[Index] = (UCHAR)(WhpPat + Name - WHP_REGISTER_PAT);
        /* Preserve VMM-managed MTRR state. SLAT retains its host RAM policy. */
        else if (Name == WHP_REGISTER_MTRR_DEF_TYPE)
            Slots[Index] = WhpMtrrDefType;
        else if (Name >= WHP_REGISTER_MTRR_FIXED_FIRST &&
                 Name <= WHP_REGISTER_MTRR_FIXED_LAST)
            Slots[Index] = (UCHAR)(WhpMtrrFixedFirst + Name - WHP_REGISTER_MTRR_FIXED_FIRST);
        else if (Name == WHP_REGISTER_PENDING_INTERRUPTION)
            Slots[Index] = WhpPendingInterruption;
        else if (Name == WHP_REGISTER_INTERRUPT_STATE)
            Slots[Index] = WhpInterruptState;
        /* Queued event injection is separate from RequestInterrupt and is not implemented. */
        else if (Name == WHP_REGISTER_PENDING_EVENT && !Set)
            Slots[Index] = WhpPendingEvent;
        else if (Name == WHP_REGISTER_DELIVERABILITY)
            Slots[Index] = WhpDeliverability;
        else
        {
            if (!Partition->ReportedUnsupportedRegister)
            {
                DbgPrint("lntwhp: unsupported VP register %#lx in %s request (%lu registers)\n",
                         Name, Set ? "set" : "get", Count);
                Partition->ReportedUnsupportedRegister = TRUE;
            }
            return STATUS_NOT_SUPPORTED;
        }

        if (Set && Name == WHP_REGISTER_XMM_CONTROL)
        {
            ULONG Mxcsr;
            const UCHAR *Source = Payload + NamesSize + Index * LNT_WHP_REGISTER_VALUE_SIZE;

            RtlCopyMemory(&Mxcsr, Source + WHP_FX_MXCSR - WHP_FX_HEADER_SIZE, sizeof(Mxcsr));
            if (Mxcsr & ~MxcsrMask)
                return STATUS_INVALID_PARAMETER;
        }

        if (Set)
        {
            const UCHAR *Source = Payload + NamesSize + Index * LNT_WHP_REGISTER_VALUE_SIZE;
            ULONG64 Value;

            RtlCopyMemory(&Value, Source, sizeof(Value));
            if (Slots[Index] >= WhpMtrrFixedFirst && Slots[Index] <= WhpMtrrFixedLast &&
                !WhpValidMemoryTypes(Value, 6))
                return STATUS_INVALID_PARAMETER;

            switch (Slots[Index])
            {
                case WhpPendingInterruption:
                    if (Value)
                        return STATUS_NOT_SUPPORTED;
                    break;
                case WhpInterruptState:
                    if (Value > 1)
                        return STATUS_NOT_SUPPORTED;
                    break;
                case WhpDeliverability:
                    if (Value & ~(ULONG64)(WHP_NOTIFY_EXTERNAL_INTERRUPT |
                                          (Vp->Svm ? WHP_NOTIFY_INTERRUPT_PRIORITY : 0)))
                        return STATUS_NOT_SUPPORTED;
                    break;
                case WhpDr7:
                    if (Value & (WHP_DR7_BREAKPOINT_ENABLES | WHP_DR7_GENERAL_DETECT))
                        return STATUS_NOT_SUPPORTED;
                    break;
                case WhpPat:
                    if (!WhpValidMemoryTypes(Value, 7))
                        return STATUS_INVALID_PARAMETER;
                    break;
                case WhpMtrrDefType:
                    if ((Value & ~0xcffULL) || !WhpValidMemoryTypes(Value & 0xff, 6))
                        return STATUS_INVALID_PARAMETER;
                    break;
                case WhpSysenterCs:
                case WhpSfmask:
                    if (Value > MAXULONG)
                        return STATUS_INVALID_PARAMETER;
                    break;
                case WhpKernelGsBase:
                case WhpSysenterEip:
                case WhpSysenterEsp:
                case WhpLstar:
                case WhpCstar:
                    if (!WhpCanonicalAddress(Value))
                        return STATUS_INVALID_PARAMETER;
                    break;
            }
        }
    }

    if (Set)
    {
        for (Index = 0; Index < Count; Index++)
        {
            const UCHAR *Source = Payload + NamesSize + Index * LNT_WHP_REGISTER_VALUE_SIZE;
            WHP_REGISTER_VALUE *Value;

            if (Slots[Index] >= WHP_FX_REGISTER_SLOT_BASE)
            {
                WhpSetFxRegister(GuestFx, Slots[Index], Source);
                continue;
            }

            Value = &Vp->State.Registers[Slots[Index]];
            RtlCopyMemory(Value, Source, sizeof(*Value));
            if (Slots[Index] == WhpPendingInterruption)
                Vp->State.InterruptPending = FALSE;
            else if (Slots[Index] == WhpInterruptState)
            {
                /* WHP combines VMX's STI and MOV SS inhibition bits. */
                if (!Value->Scalar)
                    Vp->State.Interruptibility &= ~3u;
                else if (!(Vp->State.Interruptibility & 3))
                    Vp->State.Interruptibility |= 2;
            }
            else if (Slots[Index] == WhpTsc)
                Value->Scalar -= __rdtsc(); /* Store the guest-to-host TSC offset. */
            else if (Slots[Index] == WhpTscAux)
                Value->Scalar = (ULONG)Value->Scalar;
            else if (Slots[Index] == WhpDr7)
                Value->Scalar = (ULONG)Value->Scalar | WHP_DR7_RESERVED_ONE;
        }
    }
    else
    {
        for (Index = 0; Index < Count; Index++)
        {
            PUCHAR Destination = (PUCHAR)Buffer + Index * LNT_WHP_REGISTER_VALUE_SIZE;
            WHP_REGISTER_VALUE Value;

            if (Slots[Index] >= WHP_FX_REGISTER_SLOT_BASE)
            {
                ULONG Offset = WhpFxOffset(Slots[Index]);
                RtlZeroMemory(&Value, sizeof(Value));
                RtlCopyMemory(&Value, GuestFx + Offset,
                              Offset >= WHP_FX_ST0 && Offset < WHP_FX_XMM0 ? 10 : sizeof(Value));
            }
            else
            {
                Value = Vp->State.Registers[Slots[Index]];
                if (Slots[Index] == WhpPendingInterruption)
                {
                    Value.Scalar = Vp->State.InterruptPending ?
                        1 | ((ULONG64)Vp->State.PendingVector << 16) : 0;
                }
                else if (Slots[Index] == WhpInterruptState)
                    Value.Scalar = !!(Vp->State.Interruptibility & 3);
                else if (Slots[Index] == WhpTsc)
                    Value.Scalar += __rdtsc();
            }
            RtlCopyMemory(Destination, &Value, sizeof(Value));
        }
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
        PMDL Mdl;

        if (!Range->Mdl || (Range->Flags & RequiredFlags) != RequiredFlags ||
            Address < Range->Address)
            continue;
        Offset = Address - Range->Address;
        if (Offset >= Range->Size || Size > Range->Size - Offset)
            continue;
        for (Mdl = Range->Mdl; Mdl && Size; Mdl = Mdl->Next)
        {
            ULONG Count, Length = MmGetMdlByteCount(Mdl);
            PUCHAR Bytes;

            if (Offset >= Length)
            {
                Offset -= Length;
                continue;
            }
            Bytes = MmGetSystemAddressForMdlSafe(Mdl, NormalPagePriority |
                                                 MdlMappingNoWrite | MdlMappingNoExecute);
            if (!Bytes)
                return FALSE;
            Count = min(Size, Length - (ULONG)Offset);
            RtlCopyMemory(Buffer, Bytes + Offset, Count);
            Buffer = (PUCHAR)Buffer + Count;
            Size -= Count;
            Offset = 0;
        }
        ASSERT(!Size);
        return TRUE;
    }
    return FALSE;
}

static BOOLEAN
WhpInstructionGpa(const WHP_PARTITION *Partition, const WHP_VP_STATE *State,
                  ULONG Linear, PULONG64 Address)
{
    const WHP_REGISTER_VALUE *Reg = State->Registers;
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
WhpTranslateAddress(const WHP_PARTITION *Partition, const WHP_VP_STATE *State,
                    ULONG64 Address, PULONG64 Physical)
{
    const WHP_REGISTER_VALUE *Reg = State->Registers;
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
        if (!WhpInstructionGpa(Partition, State, (ULONG)Address, &Translated))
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

static ULONG
WhpReadInstruction(const WHP_PARTITION *Partition, const WHP_VP_STATE *State,
                   const WHP_EXIT_VP *Vp, UCHAR Bytes[15])
{
    ULONG Count;

    for (Count = 0; Count < 15; Count++)
    {
        ULONG64 Address;
        ULONG64 Offset = Vp->Rip + Count;

        if (Offset > Vp->Cs.Limit ||
            !WhpInstructionGpa(Partition, State, (ULONG)(Vp->Cs.Base + Offset), &Address) ||
            !WhpReadGpa(Partition, Address, &Bytes[Count], 1, WHP_GPA_EXECUTE))
            break;
    }

    return Count;
}

static VOID
WhpCompleteSvmRegisterExit(const WHP_PARTITION *Partition, WHP_VP *Vp,
                          WHP_EXIT_CONTEXT *Exit)
{
    WHP_VP_STATE *State = &Vp->State;
    ULONG64 Reason = Exit->Detail.Unsupported.FeatureParameter;
    ULONG64 Length = Vp->Svm->Guest.NextRip - Exit->Vp.Rip;
    UCHAR Bytes[15];
    ULONG Index = 0, Operation, ModRm, GeneralRegister, Register;
    BOOLEAN Read;

    if (Reason != 0x14 && !(Reason >= 0x20 && Reason <= 0x27) &&
        !(Reason >= 0x30 && Reason <= 0x37))
        return;
    if (Vp->Svm->Guest.Cpl || Length < 3 || Length > sizeof(Bytes) ||
        WhpReadInstruction(Partition, State, &Exit->Vp, Bytes) < Length)
        return;

    /* Only decode the legacy MOV form when hardware identified the
     * same register and direction. Guests using REX require Decode Assist. */
    while (Index < Length - 3)
    {
        switch (Bytes[Index++])
        {
            case 0x26: case 0x2e: case 0x36: case 0x3e:
            case 0x64: case 0x65: case 0x66: case 0x67:
                break;
            default:
                return;
        }
    }
    if (Bytes[Index++] != 0x0f)
        return;
    Operation = Bytes[Index++];
    ModRm = Bytes[Index];
    if ((ModRm & 0xc0) != 0xc0)
        return;
    GeneralRegister = ModRm & 7;
    Register = (ModRm >> 3) & 7;

    if (Reason == 0x14)
    {
        ULONG64 Value = State->Registers[GeneralRegister].Scalar;
        if (Operation != 0x22 || Register != 4 || (Value & ~WhpGuestCr4Mask()))
            return;
        State->Registers[WhpCr4].Scalar = Value;
    }
    else
    {
        Read = Reason < 0x30;
        if (Operation != (Read ? 0x21 : 0x23) || Register != (Reason & 7) ||
            !WhpMoveDebugRegister(State, Register, GeneralRegister, Read))
            return;
    }
    State->Registers[WhpRip].Scalar = Vp->Svm->Guest.NextRip;
    Exit->Reason = WhpExitNone;
}

static VOID
WhpCompleteMemoryExit(const WHP_PARTITION *Partition, const WHP_VP_STATE *State,
                      WHP_EXIT_CONTEXT *Exit)
{
    WHP_EXIT_MEMORY *Memory = &Exit->Detail.Memory;
    BOOLEAN Default32 = (Exit->Vp.Cs.Attributes & 0x4000) != 0;
    ULONG Count = WhpReadInstruction(Partition, State, &Exit->Vp, Memory->Bytes);
    UCHAR Length;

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
WhpProcessorVendor(PULONG Vendor)
{
    INT Cpu[4];

    __cpuid(Cpu, 0);
    if (Cpu[1] == 0x756e6547 && Cpu[3] == 0x49656e69 && Cpu[2] == 0x6c65746e)
        *Vendor = 1; /* Intel */
    else if (Cpu[1] == 0x68747541 && Cpu[3] == 0x69746e65 && Cpu[2] == 0x444d4163)
        *Vendor = 0; /* AMD */
    else
        return STATUS_NOT_SUPPORTED;
    return STATUS_SUCCESS;
}

static UCHAR
WhpClFlushShift(VOID)
{
    INT Cpu[4];
    ULONG Line;
    UCHAR Shift;

    __cpuid(Cpu, 1);
    if (!(Cpu[3] & (1u << 19)))
        return 0;
    Line = ((ULONG)Cpu[1] >> 8) & 0xff;
    if (!Line || (Line & (Line - 1)))
        return 0;
    for (Shift = 3; Line > 1; Line >>= 1)
        Shift++;
    return Shift;
}

static ULONG64
WhpExtendedExitCapabilities(VOID)
{
    if (WhpVmxAvailable())
        return WHP_VMX_EXTENDED_EXITS;
    if (WhpSvmHasNextRip())
        return WHP_EXTENDED_EXIT_CPUID | WHP_EXTENDED_EXIT_MSR | WHP_EXTENDED_EXIT_EXCEPTION;
    return 0;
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
            ULONG Vendor;

            if (InputSize != sizeof(ULONG))
                return STATUS_INVALID_PARAMETER;
            switch (*(PULONG)Buffer)
            {
                case 0: /* HypervisorPresent */
                    Size = sizeof(ULONG);
                    Value = WhpSvmAvailable() || WhpVmxAvailable();
                    break;
                case 2: /* ExtendedVmExits */
                    Size = sizeof(ULONG64);
                    Value = WhpExtendedExitCapabilities();
                    break;
                case 3: /* ExceptionExitBitmap */
                    Size = sizeof(ULONG64);
                    if (WhpExtendedExitCapabilities() & WHP_EXTENDED_EXIT_EXCEPTION)
                        Value = WHP_EXCEPTION_BITMAP_SUPPORTED;
                    break;
                case 1: /* Features */
                case WHP_PROCESSOR_FEATURES: /* ProcessorFeatures */
                    Size = sizeof(ULONG64);
                    break;
                case WHP_PROCESSOR_VENDOR:
                    if (!NT_SUCCESS(WhpProcessorVendor(&Vendor)))
                        return STATUS_NOT_SUPPORTED;
                    Size = sizeof(ULONG);
                    Value = Vendor;
                    break;
                case WHP_PROCESSOR_CLFLUSH:
                    Size = sizeof(UCHAR);
                    Value = WhpClFlushShift();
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

            if (InputSize != sizeof(*Request) || Request->Index >= (ULONG)Partition->ProcessorCount)
                return STATUS_INVALID_PARAMETER;
            if (Request->Flags)
                return STATUS_NOT_SUPPORTED;
            if (!Partition->Vp[Request->Index].Created)
                return STATUS_INVALID_DEVICE_STATE;
            if (OutputSize < sizeof(Result))
                return STATUS_BUFFER_TOO_SMALL;
            Result.Code = WhpTranslateAddress(Partition, &Partition->Vp[Request->Index].State,
                                              Request->GuestVirtualAddress,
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
            if (!Partition->ProcessorCount)
                return STATUS_INVALID_DEVICE_STATE;
            if (OutputSize < sizeof(ULONG))
                return STATUS_BUFFER_TOO_SMALL;
            *(PULONG)Buffer = Partition->ProcessorCount;
            *Written = sizeof(ULONG);
            return STATUS_SUCCESS;

        case IOCTL_WHP_PROPERTY:
        {
            const LNT_WHP_PROPERTY *Property = Buffer;
            ULONG64 Value;
            ULONG ProcessorCount;

            if (Partition->Ready || InputSize <= sizeof(*Property) ||
                InputSize > sizeof(*Property) + LNT_WHP_MAX_PROPERTY ||
                Property->Size != InputSize - sizeof(*Property))
                return STATUS_INVALID_PARAMETER;

            if (Property->Code == WHP_EXTENDED_EXITS || Property->Code == WHP_EXCEPTION_BITMAP)
            {
                if (Property->Size < sizeof(Value))
                    return STATUS_INVALID_PARAMETER;

                RtlCopyMemory(&Value, Property + 1, sizeof(Value));
                if (Property->Code == WHP_EXTENDED_EXITS)
                {
                    if (Value & ~WhpExtendedExitCapabilities())
                        return STATUS_NOT_SUPPORTED;
                    Partition->ExtendedExits = Value;
                }
                else
                {
                    if (Value & ~(ULONG64)WHP_EXCEPTION_BITMAP_SUPPORTED ||
                        (Value && !(WhpExtendedExitCapabilities() & WHP_EXTENDED_EXIT_EXCEPTION)))
                        return STATUS_NOT_SUPPORTED;
                    Partition->ExceptionBitmap = (ULONG)Value;
                }
                return STATUS_SUCCESS;
            }

            if (Property->Code == WHP_PROCESSOR_VENDOR)
            {
                ULONG Vendor;
                if (Property->Size < sizeof(Vendor))
                    return STATUS_INVALID_PARAMETER;
                if (!NT_SUCCESS(WhpProcessorVendor(&Vendor)) ||
                    *(const ULONG *)(Property + 1) != Vendor)
                    return STATUS_NOT_SUPPORTED;
                return STATUS_SUCCESS;
            }
            if (Property->Code == WHP_PROCESSOR_CLFLUSH)
                return *(const UCHAR *)(Property + 1) == WhpClFlushShift() ?
                       STATUS_SUCCESS : STATUS_NOT_SUPPORTED;
            if (Property->Code == WHP_PROCESSOR_FEATURES)
            {
                if (Property->Size < sizeof(Value))
                    return STATUS_INVALID_PARAMETER;
                RtlCopyMemory(&Value, Property + 1, sizeof(Value));
                return Value == 0 ? STATUS_SUCCESS : STATUS_NOT_SUPPORTED;
            }

            /* WHP clients can supply the full property union. */
            if (Property->Code != WHP_PROCESSOR_COUNT ||
                Property->Size < sizeof(ULONG))
                return STATUS_INVALID_PARAMETER;
            RtlCopyMemory(&ProcessorCount, Property + 1, sizeof(ProcessorCount));
            if (ProcessorCount < 1 || ProcessorCount > WHP_MAX_VPS)
                return STATUS_INVALID_PARAMETER;
            if (ProcessorCount > 1 && !WhpVmxAvailable() &&
                !WhpSvmHasNextRip())
                return STATUS_NOT_SUPPORTED;
            InterlockedExchange(&Partition->ProcessorCount, ProcessorCount);
            return STATUS_SUCCESS;
        }

        case IOCTL_WHP_SETUP:
        {
            NTSTATUS Status;
            if (InputSize || Partition->Ready || !Partition->ProcessorCount)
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
            const LNT_WHP_VP *Request = Buffer;
            WHP_VP *Vp;
            BOOLEAN Create = Code == IOCTL_WHP_CREATE_VP;
            if (InputSize != sizeof(*Request) || Request->Flags ||
                Request->Index >= (ULONG)Partition->ProcessorCount)
                return STATUS_INVALID_PARAMETER;
            Vp = &Partition->Vp[Request->Index];
            if (!Partition->Ready || Vp->Created == Create)
                return STATUS_INVALID_DEVICE_STATE;
            if (Vp->RunState != WHP_RUN_IDLE)
                return STATUS_DEVICE_BUSY;
            if (Create && Partition->Translation.Intel)
            {
                Vp->Vmx = WhpVmxAllocate();
                if (!Vp->Vmx)
                    return STATUS_INSUFFICIENT_RESOURCES;
            }
            if (Create && !Partition->Translation.Intel)
            {
                Vp->Svm = WhpSvmAllocate(Partition->Translation.RootPhysical);
                if (!Vp->Svm)
                    return STATUS_INSUFFICIENT_RESOURCES;
            }
            if (!Create && Vp->Vmx)
            {
                MmFreeContiguousMemory(Vp->Vmx);
                Vp->Vmx = NULL;
            }
            if (!Create && Vp->Svm)
            {
                MmFreeContiguousMemory(Vp->Svm);
                Vp->Svm = NULL;
            }
            if (Create)
            {
                WhpResetVp(&Vp->State);
                WhpInitializeFxMask(Vp->Vmx ? Vp->Vmx->GuestFx : Vp->Svm->GuestFx);
            }
            Vp->Created = Create;
            return STATUS_SUCCESS;
        }

        case IOCTL_WHP_RUN_VP:
        {
            NTSTATUS Status;
            ULONG Index;
            WHP_VP *Vp;
            WHP_EXIT_CONTEXT *Exit = Buffer;

            if (InputSize != sizeof(Index))
                return STATUS_INVALID_PARAMETER;
            Index = *(PULONG)Buffer;
            if (Index >= (ULONG)Partition->ProcessorCount)
                return STATUS_INVALID_PARAMETER;
            Vp = &Partition->Vp[Index];
            if (!Vp->Created)
                return STATUS_INVALID_DEVICE_STATE;
            if (OutputSize < sizeof(*Exit))
                return STATUS_BUFFER_TOO_SMALL;
            if (InterlockedCompareExchange(&Vp->RunState, WHP_RUN_ACTIVE,
                                           WHP_RUN_IDLE) != WHP_RUN_IDLE)
                return STATUS_DEVICE_BUSY;

            for (;;)
            {
                if (Vp->Vmx)
                    Status = WhpVmxRun(Vp->Vmx, Partition->Translation.RootPhysical,
                                       &Vp->State, Partition->ExtendedExits,
                                       Partition->ExceptionBitmap, Exit);
                else
                {
                    Status = WhpSvmRun(Vp->Svm, &Vp->State, Partition->ExtendedExits,
                                       Partition->ExceptionBitmap, Exit);
                    if (NT_SUCCESS(Status) && Exit->Reason == WhpExitUnsupported)
                        WhpCompleteSvmRegisterExit(Partition, Vp, Exit);
                    if (NT_SUCCESS(Status) && Exit->Reason == WhpExitException)
                    {
                        WHP_EXIT_EXCEPTION *Exception = &Exit->Detail.Exception;
                        Exception->ByteCount = WhpReadInstruction(Partition, &Vp->State, &Exit->Vp,
                                                                   Exception->Bytes);
                        if (Exception->Vector == 3 && Exception->ByteCount &&
                            Exception->Bytes[0] == 0xcc)
                        {
                            Exception->ExceptionInfo |= 2; /* INT3 software exception. */
                            Exit->Vp.LengthCr8 |= 1;
                        }
                    }
                }
                if (!NT_SUCCESS(Status) || Exit->Reason != WhpExitNone)
                    break;

                /* A hardware slice has ended. Let the other
                 * VP and mapping requests take the partition lock. */
                if (Partition->ProcessorCount > 1)
                {
                    ExReleaseFastMutex(&Partition->Lock);
                    ExAcquireFastMutex(&Partition->Lock);
                }
                if (Partition->Closing || Vp->RunState != WHP_RUN_ACTIVE)
                    break;
            }

            InterlockedExchange(&Vp->RunState, WHP_RUN_IDLE);
            if (NT_SUCCESS(Status))
            {
                if (Exit->Reason == WhpExitNone)
                    Exit->Reason = WhpExitCancelled;
                if (Exit->Reason == WhpExitMemory && !Exit->Detail.Memory.ByteCount)
                    WhpCompleteMemoryExit(Partition, &Vp->State, Exit);
                *Written = sizeof(*Exit);
            }
            return Status;
        }

        case IOCTL_WHP_INTERRUPT:
        {
            const LNT_WHP_INTERRUPT *Request = Buffer;

            WHP_VP *Vp;

            /* Real-mode PIC interrupts use vectors below 0x10. */
            if (InputSize != sizeof(*Request) || Request->Flags ||
                Request->Destination >= (ULONG)Partition->ProcessorCount || Request->Vector > 0xff)
                return STATUS_INVALID_PARAMETER;
            Vp = &Partition->Vp[Request->Destination];
            if (!Vp->Created)
                return STATUS_INVALID_DEVICE_STATE;
            if (Vp->State.InterruptPending &&
                Vp->State.PendingVector != Request->Vector)
                return STATUS_DEVICE_BUSY;
            Vp->State.PendingVector = (UCHAR)Request->Vector;
            Vp->State.InterruptPending = TRUE;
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
    for (Index = 0; Index < RTL_NUMBER_OF(Partition->Vp); Index++)
    {
        WHP_VP *Vp = &Partition->Vp[Index];
        if (Vp->Svm)
            MmFreeContiguousMemory(Vp->Svm);
        if (Vp->Vmx)
            MmFreeContiguousMemory(Vp->Vmx);
        Vp->Svm = NULL;
        Vp->Vmx = NULL;
        Vp->Created = FALSE;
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
                         Vp->Index >= (ULONG)Partition->ProcessorCount || Vp->Flags)
                    Status = STATUS_INVALID_PARAMETER;
                else
                    InterlockedCompareExchange(&Partition->Vp[Vp->Index].RunState, WHP_RUN_CANCELLED, WHP_RUN_ACTIVE);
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
