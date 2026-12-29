/* SPDX-License-Identifier: GPL-3.0-only */
#include <reactos/alpha/handoff.h>

#define KSEG UINT64_C(0xfffffc0000000000)
#define RAM_LIMIT (UINT64_C(1) << 40)
static int Span(uint64_t Base, uint64_t Bytes, uint64_t Limit)
{ return Bytes && Base < Limit && Bytes <= Limit - Base; }
static int Overlap(uint64_t A, uint64_t ABytes, uint64_t B, uint64_t BBytes)
{ return A <= B ? B - A < ABytes : A - B < BBytes; }
static int Owned(const AlphaMemoryRange *R, uint32_t Count, uint64_t Va, uint64_t Bytes, int Firmware)
{
    uint64_t First, Last;
    uint32_t i;
    if (Va < KSEG || !Span(Va - KSEG, Bytes, RAM_LIMIT)) return 0;
    First = (Va - KSEG) >> 13; Last = ((Va - KSEG + Bytes - 1) >> 13) + 1;
    for (i = 0; i < Count && First < Last; ++i)
    {
        uint64_t End = R[i].BasePage + R[i].PageCount;
        if (End <= First) continue;
        if (First < R[i].BasePage || (Firmware ? R[i].Kind != AlphaMemoryFirmware :
            R[i].Kind != AlphaMemoryBootstrap && R[i].Kind != AlphaMemoryKernel)) return 0;
        First = End < Last ? End : Last;
    }
    return First == Last;
}
static TYPE_OF_MEMORY KindType(uint32_t Kind)
{
    return Kind == AlphaMemoryUsable ? LoaderFree : Kind == AlphaMemoryFirmware ? LoaderFirmwarePermanent :
           Kind == AlphaMemoryKernel ? LoaderSystemCode : LoaderMemoryData;
}
static int Typed(const MEMORY_ALLOCATION_DESCRIPTOR *D, uint32_t Count, uint64_t Va, uint64_t Bytes, TYPE_OF_MEMORY Type)
{
    uint64_t First, Last;
    uint32_t i;
    if (Va < KSEG || !Span(Va - KSEG, Bytes, RAM_LIMIT)) return 0;
    First = (Va - KSEG) >> 13; Last = ((Va - KSEG + Bytes - 1) >> 13) + 1;
    for (i = 0; i < Count && First < Last; ++i)
    {
        uint64_t End = D[i].BasePage + D[i].PageCount;
        if (End <= First) continue;
        if (D[i].BasePage > First || D[i].MemoryType != Type) return 0;
        First = End < Last ? End : Last;
    }
    return First == Last;
}
static int Metadata(const MEMORY_ALLOCATION_DESCRIPTOR *D, uint32_t Count, uint64_t Va, uint64_t Bytes)
{
    uint64_t First, Last;
    uint32_t i;
    if (Va < KSEG || !Span(Va - KSEG, Bytes, RAM_LIMIT)) return 0;
    First = (Va - KSEG) >> 13; Last = ((Va - KSEG + Bytes - 1) >> 13) + 1;
    for (i = 0; i < Count && First < Last; ++i)
    {
        uint64_t End = D[i].BasePage + D[i].PageCount;
        if (End <= First) continue;
        if (D[i].BasePage > First || (D[i].MemoryType != LoaderMemoryData && D[i].MemoryType != LoaderSystemCode &&
                                    D[i].MemoryType != LoaderStartupKernelStack)) return 0;
        First = End < Last ? End : Last;
    }
    return First == Last;
}
static int FullMetadata(uint64_t Va,uint64_t Bytes,const AlphaBootInfo *I,const ALPHA_LOADER_BLOCK *A)
{
    return !Overlap(Va,Bytes,KSEG+(I->RootPfn<<13),8192)&&!Overlap(Va,Bytes,KSEG+I->PcbPa,sizeof(AlphaOsfPcb))&&
        !Overlap(Va,Bytes,I->PcrVa,ALPHA_FULL_PCR_RESERVATION)&&
        !Overlap(Va,Bytes,I->KernelStackBaseVa,I->KernelStackTopVa-I->KernelStackBaseVa)&&
        !Overlap(Va,Bytes,A->PanicStackBaseVa,16384)&&!Overlap(Va,Bytes,A->DpcStackBaseVa,16384);
}
static enum AlphaStartupError Reject(AlphaStartupReport *Report, enum AlphaStartupError Error)
{ if (Report) Report->Error = Error; return Error; }

enum AlphaStartupError KiAlphaValidateBoot(uint64_t LoaderVa,uint64_t InfoVa,const AlphaStartupOps *Ops,
    const AlphaBootObjectLayout *Layout,AlphaValidatedBoot *Validated,AlphaStartupReport *Report)
{
    LOADER_PARAMETER_BLOCK L;
    AlphaBootInfo I;
    ALPHA_LOADER_BLOCK *A = &L.u.Alpha;
    AlphaMemoryRange R[ALPHA_MAX_MEMORY_RANGES];
    MEMORY_ALLOCATION_DESCRIPTOR D[ALPHA_BOOT_MAX_DESCRIPTORS];
    uint64_t Nodes[ALPHA_BOOT_MAX_DESCRIPTORS];
    AlphaStartupState State;
    AlphaBootPcr Pcr = {0};
    AlphaKernelObjectPlan Objects={0};
    const uint64_t PcrReservation=Layout?ALPHA_FULL_PCR_RESERVATION:8192;
    const void *Mapped;
    const uint64_t *Hwrpb;
    AlphaOsfPcb *Pcb;
    uint64_t At, Previous, Head, End = 0, Limit, Cursor, Sum = 0;
    uint32_t Count = 0, i, j, Index = 0;
    if (!Report) return AlphaStartupAddress;
    *Report = (AlphaStartupReport){0};
    if (!Validated || !Ops || !Ops->Resolve || !Ops->Capture || !Ops->WriteSysval || !Ops->ReadSysval || !Ops->WriteKgp ||
        !Ops->WriteUnique || !Ops->ReadUnique || !Ops->WriteUserSp || !Ops->ReadUserSp || (LoaderVa & 7) || (InfoVa & 7))
        return Reject(Report, AlphaStartupAddress);
    Ops->Capture(&State); Report->Phase = 1;
    Mapped = Ops->Resolve(LoaderVa, sizeof(L));
    if (!Mapped) return Reject(Report, AlphaStartupAddress);
    L = *(const LOADER_PARAMETER_BLOCK *)Mapped;
    Mapped = Ops->Resolve(InfoVa, sizeof(I));
    if (!Mapped) return Reject(Report, AlphaStartupAddress);
    I = *(const AlphaBootInfo *)Mapped;
    if (L.Size != sizeof(L) || A->Size != sizeof(*A) || A->Version != (Layout?ALPHA_NATIVE_OBJECT_LOADER_VERSION:ALPHA_NATIVE_LOADER_VERSION) ||
        I.Size != sizeof(I) || I.Version != ALPHA_BOOT_VERSION || I.Magic != ALPHA_BOOT_MAGIC)
        return Reject(Report, AlphaStartupVersion);
    if (L.OsMajorVersion != 10 || L.OsMinorVersion || L.Reserved || L.Prcb || L.Process || L.Thread || L.Extension ||
        L.NlsData || L.FirmwareInformation.FirmwareTypeEfi || A->Reserved || (!Layout && A->Reserved2) || !(A->Flags & ALPHA_LOADER_DIAGNOSTIC) ||
        (A->Flags & ~(ALPHA_LOADER_DIAGNOSTIC | ALPHA_LOADER_SYNTHETIC_MEMORY | (Layout?ALPHA_LOADER_KERNEL_OBJECTS:0))) ||
        !!(A->Flags & ALPHA_LOADER_KERNEL_OBJECTS)!=!!Layout ||
        A->BootInfoVa != InfoVa || A->BootInfoBytes != sizeof(I) || I.LoaderBlockVa != LoaderVa ||
        A->BootPcrVa != I.PcrVa || A->BootPcrBytes != (Layout?Layout->PcrBytes:sizeof(Pcr)) || I.PalInterface != ALPHA_PAL_OSF ||
        I.PageShift != 13 || I.VptbVa != UINT64_C(0xfffffffe00000000) ||
        (I.Flags & (ALPHA_BOOT_DIAGNOSTIC | ALPHA_BOOT_KSEG_IMAGE)) != (ALPHA_BOOT_DIAGNOSTIC | ALPHA_BOOT_KSEG_IMAGE) ||
        (I.Flags & ~(ALPHA_BOOT_DIAGNOSTIC | ALPHA_BOOT_PANIC_VECTORS | ALPHA_BOOT_KSEG_IMAGE | ALPHA_BOOT_SYNTHETIC_MEMORY)) ||
        !!(I.Flags & ALPHA_BOOT_SYNTHETIC_MEMORY) != !!(A->Flags & ALPHA_LOADER_SYNTHETIC_MEMORY) ||
        (I.FirmwareInterface != ALPHA_FIRMWARE_QEMU && I.FirmwareInterface != ALPHA_FIRMWARE_SRM) ||
        (I.FirmwareInterface == ALPHA_FIRMWARE_QEMU) != !!(I.Flags & ALPHA_BOOT_SYNTHETIC_MEMORY))
        return Reject(Report, AlphaStartupProfile);
    for (i = 0; i < 9; ++i) if (I.Reserved[i]) return Reject(Report, AlphaStartupProfile);
    if (A->PhysicalAddressBits < 32 || A->PhysicalAddressBits > 41 || !I.ProcessorCount || I.ProcessorCount > 64 ||
        I.PrimaryCpuId >= I.ProcessorCount ||
        !I.MemoryRangeCount || I.MemoryRangeCount > ALPHA_MAX_MEMORY_RANGES || (I.MemoryRangesVa & 7) ||
        I.MemoryRangeStride != sizeof(R[0])) return Reject(Report, AlphaStartupMemory);
    Limit = UINT64_C(1) << ((A->PhysicalAddressBits < 40 ? A->PhysicalAddressBits : 40) - 13);
    Mapped = Ops->Resolve(I.MemoryRangesVa, (uint64_t)I.MemoryRangeCount * sizeof(R[0]));
    if (!Mapped) return Reject(Report, AlphaStartupAddress);
    for (i = 0; i < I.MemoryRangeCount; ++i)
    {
        R[i] = ((const AlphaMemoryRange *)Mapped)[i];
        if (!Span(R[i].BasePage, R[i].PageCount, Limit) || R[i].BasePage < End || R[i].Flags ||
            R[i].Kind < AlphaMemoryUsable || R[i].Kind > AlphaMemoryKernel ||
            !Ops->Resolve(KSEG + (R[i].BasePage << 13), R[i].PageCount << 13))
            return Reject(Report, AlphaStartupMemory);
        End = R[i].BasePage + R[i].PageCount;
    }
    if (!Owned(R, I.MemoryRangeCount, LoaderVa, sizeof(L), 0) || !Owned(R, I.MemoryRangeCount, InfoVa, sizeof(I), 0) ||
        !Owned(R, I.MemoryRangeCount, I.MemoryRangesVa, (uint64_t)I.MemoryRangeCount * sizeof(R[0]), 0))
        return Reject(Report, AlphaStartupMemory);
#define EMPTY(f) if ((uint64_t)(uintptr_t)L.f.Flink != LoaderVa + offsetof(LOADER_PARAMETER_BLOCK, f) || \
                    L.f.Blink != L.f.Flink) return Reject(Report, AlphaStartupList)
    EMPTY(LoadOrderListHead); EMPTY(BootDriverListHead); EMPTY(EarlyLaunchListHead);
    EMPTY(CoreDriverListHead); EMPTY(CoreExtensionsDriverListHead); EMPTY(TpmCoreDriverListHead);
#undef EMPTY
    Head = LoaderVa + offsetof(LOADER_PARAMETER_BLOCK, MemoryDescriptorListHead);
    Previous = Head; At = (uint64_t)(uintptr_t)L.MemoryDescriptorListHead.Flink; End = 0;
    while (At != Head)
    {
        const MEMORY_ALLOCATION_DESCRIPTOR *Node;
        if (Count == ALPHA_BOOT_MAX_DESCRIPTORS || (At & 7) || !Owned(R, I.MemoryRangeCount, At, sizeof(*Node), 0))
            return Reject(Report, AlphaStartupList);
        Node = Ops->Resolve(At, sizeof(*Node));
        if (!Node || (uint64_t)(uintptr_t)Node->ListEntry.Blink != Previous ||
            !Span(Node->BasePage, Node->PageCount, Limit) || Node->BasePage < End)
            return Reject(Report, AlphaStartupList);
        Nodes[Count] = At; D[Count++] = *Node;
        End = Node->BasePage + Node->PageCount;
        Previous = At; At = (uint64_t)(uintptr_t)Node->ListEntry.Flink;
    }
    if (!Count || (uint64_t)(uintptr_t)L.MemoryDescriptorListHead.Blink != Previous)
        return Reject(Report, AlphaStartupList);
    /* Require exact coverage of the original RAM map, with no invented RAM
     * or newly free loader pages. Role reservations may only split owned RAM. */
    for (i = 0; i < I.MemoryRangeCount; ++i)
    {
        Cursor = R[i].BasePage; End = Cursor + R[i].PageCount;
        while (Cursor < End)
        {
            TYPE_OF_MEMORY T;
            if (Index == Count || D[Index].BasePage != Cursor || D[Index].PageCount > End - Cursor)
                return Reject(Report, AlphaStartupMemory);
            T = D[Index].MemoryType;
            if (T != KindType(R[i].Kind) && !((R[i].Kind == AlphaMemoryBootstrap || R[i].Kind == AlphaMemoryKernel) &&
                (T == LoaderStartupPcrPage || T == LoaderStartupKernelStack || T == LoaderStartupDpcStack || T == LoaderStartupPanicStack)))
                return Reject(Report, AlphaStartupMemory);
            if (T == LoaderFree) Report->FreePages += D[Index].PageCount;
            else Report->ReservedPages += D[Index].PageCount;
            Cursor += D[Index++].PageCount;
        }
    }
    if (Index != Count || !Metadata(D, Count, LoaderVa, sizeof(L)) || !Metadata(D, Count, InfoVa, sizeof(I)) ||
        !Metadata(D, Count, I.MemoryRangesVa, (uint64_t)I.MemoryRangeCount * sizeof(R[0])))
        return Reject(Report, AlphaStartupMemory);
    for (i = 0; i < Count; ++i)
        if (!Metadata(D, Count, Nodes[i], sizeof(D[i]))) return Reject(Report, AlphaStartupMemory);
    if ((I.PcrVa & 8191) || !Typed(D, Count, I.PcrVa, PcrReservation, LoaderStartupPcrPage))
        return Reject(Report, AlphaStartupProcessor);
    if (((A->PanicStackBaseVa | A->PanicStackTopVa | A->DpcStackBaseVa | A->DpcStackTopVa) & 8191) ||
        A->PanicStackTopVa <= A->PanicStackBaseVa || A->DpcStackTopVa <= A->DpcStackBaseVa ||
        A->PanicStackTopVa - A->PanicStackBaseVa != 16384 || A->DpcStackTopVa - A->DpcStackBaseVa != 16384 ||
        I.KernelStackTopVa <= I.KernelStackBaseVa || I.KernelStackTopVa - I.KernelStackBaseVa < 16384 ||
        I.KernelStackTopVa - I.KernelStackBaseVa > 65536 || (I.KernelStackTopVa & 15) ||
        L.KernelStack != I.KernelStackTopVa || L.KernelStackSize != I.KernelStackTopVa - I.KernelStackBaseVa ||
        !Typed(D, Count, A->PanicStackBaseVa, 16384, LoaderStartupPanicStack) ||
        !Typed(D, Count, A->DpcStackBaseVa, 16384, LoaderStartupDpcStack) ||
        !Typed(D, Count, I.KernelStackBaseVa, I.KernelStackTopVa - I.KernelStackBaseVa, LoaderStartupKernelStack))
        return Reject(Report, AlphaStartupStack);
    /* Specific role types must describe exactly their declared spans. */
    for (i = 0; i < Count; ++i)
    {
        uint64_t Base = 0, Top = 0;
        switch (D[i].MemoryType)
        {
            case LoaderStartupPcrPage: Base = I.PcrVa; Top = Base + PcrReservation; break;
            case LoaderStartupDpcStack: Base = A->DpcStackBaseVa; Top = A->DpcStackTopVa; break;
            case LoaderStartupPanicStack: Base = A->PanicStackBaseVa; Top = A->PanicStackTopVa; break;
            case LoaderStartupKernelStack: Base = I.KernelStackBaseVa & ~UINT64_C(8191); Top = (I.KernelStackTopVa + 8191) & ~UINT64_C(8191); break;
            default: break;
        }
        if (Base && (KSEG + (D[i].BasePage << 13) < Base || KSEG + ((D[i].BasePage + D[i].PageCount) << 13) > Top))
            return Reject(Report, AlphaStartupMemory);
    }
    if (!Owned(R, I.MemoryRangeCount, I.KernelBaseVa, I.KernelBytes, 0) || I.KernelEntryVa < I.KernelBaseVa ||
        I.KernelEntryVa - I.KernelBaseVa >= I.KernelBytes || (I.KernelEntryVa & 3) ||
        I.KernelGpVa < I.KernelBaseVa || I.KernelGpVa - I.KernelBaseVa >= I.KernelBytes ||
        I.RootPfn >= Limit || I.PcbPa >= (Limit << 13) || (I.PcbPa & 63) || !Metadata(D, Count, KSEG + (I.RootPfn << 13), 8192) ||
        !Metadata(D, Count, KSEG + I.PcbPa, sizeof(*Pcb))) return Reject(Report, AlphaStartupMemory);
    At = KSEG + I.PcbPa;
    if (Overlap(At, sizeof(*Pcb), LoaderVa, sizeof(L)) || Overlap(At, sizeof(*Pcb), InfoVa, sizeof(I)) ||
        Overlap(At, sizeof(*Pcb), I.MemoryRangesVa, (uint64_t)I.MemoryRangeCount * sizeof(R[0])) ||
        Overlap(At, sizeof(*Pcb), KSEG + (I.RootPfn << 13), 8192) ||
        Overlap(At, sizeof(*Pcb), I.PcrVa, PcrReservation) || Overlap(At, sizeof(*Pcb), A->PanicStackBaseVa, 16384) ||
        Overlap(At, sizeof(*Pcb), A->DpcStackBaseVa, 16384) ||
        Overlap(At, sizeof(*Pcb), I.KernelStackBaseVa, I.KernelStackTopVa - I.KernelStackBaseVa))
        return Reject(Report, AlphaStartupMemory);
    for (i = 0; i < Count; ++i)
        if (Overlap(At, sizeof(*Pcb), Nodes[i], sizeof(D[i]))) return Reject(Report, AlphaStartupMemory);
    Pcb = Ops->Resolve(KSEG + I.PcbPa, sizeof(*Pcb));
    if (!Pcb || Pcb->RootPfn != I.RootPfn || Pcb->Asn || Pcb->Fen || Pcb->Reserved[0] || Pcb->Reserved[1] ||
        State.Cpu != I.PrimaryCpuId || State.RootPfn != I.RootPfn || State.Gp != I.KernelGpVa ||
        State.Sysval != Ops->ReadSysval() || State.Ps != 7 || (State.Sp & 15) ||
        State.Sp < I.KernelStackBaseVa || State.Sp >= I.KernelStackTopVa)
        return Reject(Report, AlphaStartupStateMismatch);
    if (I.HwrpbPa >= RAM_LIMIT || I.HwrpbVa != KSEG + I.HwrpbPa || (I.HwrpbVa & 7) ||
        !Owned(R, I.MemoryRangeCount, I.HwrpbVa, 320, 1)) return Reject(Report, AlphaStartupFirmware);
    Hwrpb = Ops->Resolve(I.HwrpbVa, 320);
    if (!Hwrpb || Hwrpb[0] != I.HwrpbPa || Hwrpb[1] != UINT64_C(0x4857525042000000) || Hwrpb[3] < 320 ||
        Hwrpb[5] != 8192 || Hwrpb[6] != A->PhysicalAddressBits || Hwrpb[4] != State.Cpu ||
        Hwrpb[18] != I.ProcessorCount || Hwrpb[15] != I.VptbVa ||
        (I.FirmwareInterface == ALPHA_FIRMWARE_QEMU) != ((uint32_t)Hwrpb[8] == 0x554d4551) ||
        (I.FirmwareInterface == ALPHA_FIRMWARE_QEMU && ((uint32_t)Hwrpb[8] != 0x554d4551 || Hwrpb[10] != 34)))
        return Reject(Report, AlphaStartupFirmware);
    for (j = 0; j < 36; ++j) Sum += Hwrpb[j];
    if (Sum != Hwrpb[36] || !Owned(R, I.MemoryRangeCount, I.HwrpbVa, Hwrpb[3], 1) ||
        !Ops->Resolve(I.HwrpbVa, Hwrpb[3])) return Reject(Report, AlphaStartupFirmware);
    if(!Ops->Resolve(I.PcrVa,PcrReservation)||!Ops->Resolve(A->PanicStackBaseVa,16384)||
       !Ops->Resolve(A->DpcStackBaseVa,16384)||!Ops->Resolve(I.KernelStackBaseVa,I.KernelStackTopVa-I.KernelStackBaseVa))
        return Reject(Report,AlphaStartupAddress);
    if(Layout)
    {
        const AlphaKernelObjectPlan *Plan;
        uint64_t Addresses[2],Bytes[2]={8192,8192};
        if(Layout->PcrBytes<=8192||Layout->PcrBytes>PcrReservation||Layout->PrcbOffset>=Layout->PcrBytes||
           !Layout->ProcessBytes||Layout->ProcessBytes>8192||!Layout->ThreadBytes||Layout->ThreadBytes>8192||
           State.Cpu||I.KernelStackTopVa-I.KernelStackBaseVa!=16384||
           (Pcb->KernelSp&15)||Pcb->KernelSp<I.KernelStackBaseVa||Pcb->KernelSp>I.KernelStackTopVa||
           (I.KernelStackBaseVa&8191)||(A->KernelObjectsVa&7)||
           !Owned(R,I.MemoryRangeCount,A->KernelObjectsVa,sizeof(Objects),0)||
           !Metadata(D,Count,A->KernelObjectsVa,sizeof(Objects)))return Reject(Report,AlphaStartupProcessor);
        if(!FullMetadata(LoaderVa,sizeof(L),&I,A)||!FullMetadata(InfoVa,sizeof(I),&I,A)||
           !FullMetadata(I.MemoryRangesVa,I.MemoryRangeCount*sizeof(R[0]),&I,A)||
           !FullMetadata(A->KernelObjectsVa,sizeof(Objects),&I,A)||
           Overlap(KSEG+(I.RootPfn<<13),8192,I.KernelStackBaseVa,I.KernelStackTopVa-I.KernelStackBaseVa))
            return Reject(Report,AlphaStartupProcessor);
        for(i=0;i<Count;++i)if(!FullMetadata(Nodes[i],sizeof(D[i]),&I,A))return Reject(Report,AlphaStartupProcessor);
        Plan=Ops->Resolve(A->KernelObjectsVa,sizeof(*Plan));
        if(!Plan)return Reject(Report,AlphaStartupAddress);
        if(Overlap(A->KernelObjectsVa,sizeof(Objects),LoaderVa,sizeof(L))||
           Overlap(A->KernelObjectsVa,sizeof(Objects),InfoVa,sizeof(I))||
           Overlap(A->KernelObjectsVa,sizeof(Objects),I.MemoryRangesVa,I.MemoryRangeCount*sizeof(R[0]))||
           Overlap(A->KernelObjectsVa,sizeof(Objects),KSEG+(I.RootPfn<<13),8192)||
           Overlap(A->KernelObjectsVa,sizeof(Objects),KSEG+I.PcbPa,sizeof(*Pcb)))return Reject(Report,AlphaStartupProcessor);
        for(i=0;i<Count;++i)if(Overlap(A->KernelObjectsVa,sizeof(Objects),Nodes[i],sizeof(D[i])))
            return Reject(Report,AlphaStartupProcessor);
        Objects=*Plan;
        if(Objects.Size!=sizeof(Objects)||Objects.Version!=ALPHA_OBJECT_PLAN_VERSION||Objects.Magic!=ALPHA_OBJECT_PLAN_MAGIC||
           Objects.PcrBytes!=Layout->PcrBytes||Objects.PrcbOffset!=Layout->PrcbOffset||Objects.ProcessBytes!=Layout->ProcessBytes||
           Objects.ThreadBytes!=Layout->ThreadBytes)return Reject(Report,AlphaStartupProcessor);
        for(i=0;i<4;++i)if(Objects.Reserved[i])return Reject(Report,AlphaStartupProcessor);
        Addresses[0]=Objects.ProcessVa;Addresses[1]=Objects.ThreadVa;
        for(i=0;i<2;++i)
        {
            if((Addresses[i]&8191)||!Typed(D,Count,Addresses[i],Bytes[i],LoaderMemoryData)||
               !Ops->Resolve(Addresses[i],Bytes[i])||
               Overlap(Addresses[i],Bytes[i],LoaderVa,sizeof(L))||Overlap(Addresses[i],Bytes[i],InfoVa,sizeof(I))||
               Overlap(Addresses[i],Bytes[i],I.MemoryRangesVa,I.MemoryRangeCount*sizeof(R[0]))||
               Overlap(Addresses[i],Bytes[i],A->KernelObjectsVa,sizeof(Objects))||
               Overlap(Addresses[i],Bytes[i],KSEG+(I.RootPfn<<13),8192)||
               Overlap(Addresses[i],Bytes[i],KSEG+I.PcbPa,sizeof(*Pcb)))return Reject(Report,AlphaStartupProcessor);
            for(j=0;j<i;++j)if(Overlap(Addresses[i],Bytes[i],Addresses[j],Bytes[j]))return Reject(Report,AlphaStartupProcessor);
            for(j=0;j<Count;++j)if(Overlap(Addresses[i],Bytes[i],Nodes[j],sizeof(D[j])))return Reject(Report,AlphaStartupProcessor);
        }
    }
    Report->Phase = 2; Report->DescriptorCount = Count; Report->PhysicalBits = A->PhysicalAddressBits;
    Pcr.Self = I.PcrVa; Pcr.Magic = ALPHA_BOOT_PCR_MAGIC; Pcr.Version = 1; Pcr.Size = sizeof(Pcr);
    Pcr.HardwareId = State.Cpu; Pcr.StartupPalIpl = 7; Pcr.BootRootPfn = I.RootPfn; Pcr.KernelGpVa = State.Gp;
    Pcr.LoaderBlockVa = LoaderVa; Pcr.BootInfoVa = InfoVa;
    Pcr.PanicStackBaseVa = A->PanicStackBaseVa; Pcr.PanicStackTopVa = A->PanicStackTopVa;
    Pcr.DpcStackBaseVa = A->DpcStackBaseVa; Pcr.DpcStackTopVa = A->DpcStackTopVa;
    Pcr.KernelStackBaseVa = I.KernelStackBaseVa; Pcr.KernelStackTopVa = I.KernelStackTopVa;
    *Validated=(AlphaValidatedBoot){I,State,Pcr,Objects,LoaderVa};
    return AlphaStartupOk;
}

enum AlphaStartupError KiAlphaStartBoot(uint64_t LoaderVa,uint64_t InfoVa,
    const AlphaStartupOps *Ops,AlphaStartupReport *Report)
{
    AlphaValidatedBoot Boot;
    AlphaBootPcr *Target;
    AlphaOsfPcb *Pcb;
    enum AlphaStartupError Error=KiAlphaValidateBoot(LoaderVa,InfoVa,Ops,NULL,&Boot,Report);
    if(Error)return Error;
    Target=Ops->Resolve(Boot.Info.PcrVa,sizeof(*Target));Pcb=Ops->Resolve(KSEG+Boot.Info.PcbPa,sizeof(*Pcb));
    if(!Target||!Pcb)return Reject(Report,AlphaStartupAddress);
    Report->Phase=3;
    *Target=Boot.Prefix;Pcb->Unique=0;Pcb->UserSp=0;
    __atomic_thread_fence(__ATOMIC_SEQ_CST);
    Ops->WriteKgp(Boot.State.Gp);Ops->WriteSysval(Boot.Info.PcrVa);Ops->WriteUnique(0);Ops->WriteUserSp(0);
    if(Ops->ReadSysval()!=Boot.Info.PcrVa||Ops->ReadUnique()||Ops->ReadUserSp())return Reject(Report,AlphaStartupPublication);
    Report->Phase=4;
    return AlphaStartupOk;
}
