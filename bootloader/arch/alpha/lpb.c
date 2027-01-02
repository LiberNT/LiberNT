/* SPDX-License-Identifier: GPL-3.0-only */
#include <reactos/alpha/handoff.h>

static int Split(AlphaLoaderPacket *P, uint64_t Va, uint64_t Bytes, TYPE_OF_MEMORY Type)
{
    uint64_t Base, End;
    uint32_t i, j, Extra;
    MEMORY_ALLOCATION_DESCRIPTOR Old, Parts[3];
    if (Va < UINT64_C(0xfffffc0000000000) || !Bytes || Bytes - 1 > UINT64_MAX - Va) return 0;
    Base = (Va - UINT64_C(0xfffffc0000000000)) >> 13;
    End = ((Va - UINT64_C(0xfffffc0000000000) + Bytes - 1) >> 13) + 1;
    for (i = 0; i < P->DescriptorCount; ++i)
    {
        Old = P->Descriptors[i];
        if (Base < Old.BasePage || End > Old.BasePage + Old.PageCount) continue;
        if (Old.MemoryType != LoaderMemoryData && Old.MemoryType != LoaderSystemCode) return 0;
        Extra = 0;
        if (Base > Old.BasePage)
        { Parts[Extra] = Old; Parts[Extra++].PageCount = Base - Old.BasePage; }
        Parts[Extra] = Old; Parts[Extra].BasePage = Base; Parts[Extra].PageCount = End - Base;
        Parts[Extra++].MemoryType = Type;
        if (End < Old.BasePage + Old.PageCount)
        { Parts[Extra] = Old; Parts[Extra].BasePage = End; Parts[Extra++].PageCount = Old.BasePage + Old.PageCount - End; }
        if (P->DescriptorCount + Extra - 1 > ALPHA_BOOT_MAX_DESCRIPTORS) return 0;
        for (j = P->DescriptorCount; j > i + 1; --j) P->Descriptors[j + Extra - 2] = P->Descriptors[j - 1];
        for (j = 0; j < Extra; ++j) P->Descriptors[i + j] = Parts[j];
        P->DescriptorCount += Extra - 1;
        return 1;
    }
    return 0;
}
static void Empty(LIST_ENTRY *Head, uint64_t Address)
{
    Head->Flink = Head->Blink = (PLIST_ENTRY)(uintptr_t)Address;
}
static int Build(AlphaLoaderPacket *Packet, uint64_t PacketVa,
                          const AlphaBootInfo *Info, uint64_t InfoVa,
                          const AlphaMemoryRange *Ranges, uint32_t PhysicalBits,
                          uint64_t PcrVa, uint64_t PanicBase, uint64_t PanicTop,
                          uint64_t DpcBase, uint64_t DpcTop,
                          const AlphaKernelObjectPlan *Objects,uint64_t ObjectsVa)
{
    AlphaLoaderPacket P = {0};
    ALPHA_LOADER_BLOCK *A = &P.Loader.u.Alpha;
    uint64_t End = 0, Head;
    uint32_t i;
    if (!Packet || !Info || !Ranges || !Info->MemoryRangeCount || Info->MemoryRangeCount > ALPHA_MAX_MEMORY_RANGES ||
        PhysicalBits < 32 || PhysicalBits > 41 || Info->LoaderBlockVa != PacketVa || Info->PcrVa != PcrVa ||
        !PacketVa || (PacketVa & 7) || !InfoVa || (InfoVa & 7) ||
        PacketVa < UINT64_C(0xfffffc0000000000) || PacketVa - UINT64_C(0xfffffc0000000000) >= (UINT64_C(1) << 40) ||
        sizeof(P) > (UINT64_C(1) << 40) - (PacketVa - UINT64_C(0xfffffc0000000000)) ||
        InfoVa < UINT64_C(0xfffffc0000000000) || InfoVa - UINT64_C(0xfffffc0000000000) >= (UINT64_C(1) << 40) ||
        sizeof(*Info) > (UINT64_C(1) << 40) - (InfoVa - UINT64_C(0xfffffc0000000000)) ||
        PanicTop <= PanicBase || DpcTop <= DpcBase || Info->KernelStackTopVa <= Info->KernelStackBaseVa)
        return 0;
    if (Info->KernelStackTopVa - Info->KernelStackBaseVa > 65536) return 0;
    for (i = 0; i < Info->MemoryRangeCount; ++i)
    {
        MEMORY_ALLOCATION_DESCRIPTOR *D = &P.Descriptors[i];
        const AlphaMemoryRange *R = &Ranges[i];
        uint64_t Limit = UINT64_C(1) << ((PhysicalBits < 40 ? PhysicalBits : 40) - 13);
        if (!R->PageCount || R->BasePage < End || R->BasePage >= Limit ||
            R->PageCount > Limit - R->BasePage || R->Flags ||
            R->Kind < AlphaMemoryUsable || R->Kind > AlphaMemoryKernel) return 0;
        D->BasePage = R->BasePage; D->PageCount = R->PageCount;
        D->MemoryType = R->Kind == AlphaMemoryUsable ? LoaderFree :
                        R->Kind == AlphaMemoryFirmware ? LoaderFirmwarePermanent :
                        R->Kind == AlphaMemoryKernel ? LoaderSystemCode : LoaderMemoryData;
        End = R->BasePage + R->PageCount;
    }
    P.DescriptorCount = Info->MemoryRangeCount;
    if(Objects)
    {
        if(Objects->Size!=sizeof(*Objects)||Objects->Version!=ALPHA_OBJECT_PLAN_VERSION||Objects->Magic!=ALPHA_OBJECT_PLAN_MAGIC||
           Objects->PcrBytes<=8192||Objects->PcrBytes>ALPHA_FULL_PCR_RESERVATION||Objects->PrcbOffset>=Objects->PcrBytes||
           !Objects->ProcessBytes||Objects->ProcessBytes>8192||!Objects->ThreadBytes||Objects->ThreadBytes>8192||
           ((Objects->ProcessVa|Objects->ThreadVa)&8191)||Objects->ProcessVa==Objects->ThreadVa||
           !ObjectsVa||(ObjectsVa&7)||Info->KernelStackTopVa-Info->KernelStackBaseVa!=16384)return 0;
        uint64_t B[]={PcrVa,PanicBase,DpcBase,Info->KernelStackBaseVa,Objects->ProcessVa,Objects->ThreadVa};
        uint64_t N[]={ALPHA_FULL_PCR_RESERVATION,PanicTop-PanicBase,DpcTop-DpcBase,
                      Info->KernelStackTopVa-Info->KernelStackBaseVa,8192,8192};
        uint32_t j;
        for(i=0;i<4;++i)if(Objects->Reserved[i])return 0;
        for(i=0;i<6;++i)
        {
            if((B[i]&8191)||B[i]<UINT64_C(0xfffffc0000000000)||
               B[i]-UINT64_C(0xfffffc0000000000)>=(UINT64_C(1)<<40)||
               N[i]>(UINT64_C(1)<<40)-(B[i]-UINT64_C(0xfffffc0000000000)))return 0;
            for(j=0;j<i;++j)if(B[i]<=B[j]?B[j]-B[i]<N[i]:B[i]-B[j]<N[j])return 0;
        }
        if(!Split(&P,Objects->ProcessVa,8192,LoaderMemoryData)||!Split(&P,Objects->ThreadVa,8192,LoaderMemoryData))return 0;
    }
    if ((PcrVa & 8191) || ((PanicBase | PanicTop | DpcBase | DpcTop) & 8191) ||
        !Split(&P, PcrVa, Objects?ALPHA_FULL_PCR_RESERVATION:8192, LoaderStartupPcrPage) ||
        !Split(&P, PanicBase, PanicTop - PanicBase, LoaderStartupPanicStack) ||
        !Split(&P, DpcBase, DpcTop - DpcBase, LoaderStartupDpcStack) ||
        !Split(&P, Info->KernelStackBaseVa, Info->KernelStackTopVa - Info->KernelStackBaseVa, LoaderStartupKernelStack))
        return 0;
    P.Loader.OsMajorVersion = 10; P.Loader.Size = sizeof(P.Loader);
    P.Loader.KernelStack = Info->KernelStackTopVa;
    P.Loader.KernelStackSize = (ULONG)(Info->KernelStackTopVa - Info->KernelStackBaseVa);
#define EMPTY(f) Empty(&P.Loader.f, PacketVa + offsetof(LOADER_PARAMETER_BLOCK, f))
    EMPTY(LoadOrderListHead); EMPTY(BootDriverListHead); EMPTY(EarlyLaunchListHead);
    EMPTY(CoreDriverListHead); EMPTY(CoreExtensionsDriverListHead); EMPTY(TpmCoreDriverListHead);
#undef EMPTY
    Head = PacketVa + offsetof(LOADER_PARAMETER_BLOCK, MemoryDescriptorListHead);
    P.Loader.MemoryDescriptorListHead.Flink = (PLIST_ENTRY)(uintptr_t)(PacketVa + offsetof(AlphaLoaderPacket, Descriptors));
    P.Loader.MemoryDescriptorListHead.Blink = (PLIST_ENTRY)(uintptr_t)(PacketVa + offsetof(AlphaLoaderPacket, Descriptors) + (P.DescriptorCount - 1) * sizeof(P.Descriptors[0]));
    for (i = 0; i < P.DescriptorCount; ++i)
    {
        uint64_t At = PacketVa + offsetof(AlphaLoaderPacket, Descriptors) + i * sizeof(P.Descriptors[0]);
        P.Descriptors[i].ListEntry.Blink = (PLIST_ENTRY)(uintptr_t)(i ? At - sizeof(P.Descriptors[0]) : Head);
        P.Descriptors[i].ListEntry.Flink = (PLIST_ENTRY)(uintptr_t)(i + 1 < P.DescriptorCount ? At + sizeof(P.Descriptors[0]) : Head);
    }
    A->Version = Objects?ALPHA_NATIVE_OBJECT_LOADER_VERSION:ALPHA_NATIVE_LOADER_VERSION; A->Size = sizeof(*A);
    A->Flags = ALPHA_LOADER_DIAGNOSTIC | ((Info->Flags & ALPHA_BOOT_SYNTHETIC_MEMORY) ? ALPHA_LOADER_SYNTHETIC_MEMORY : 0);
    A->BootInfoVa = InfoVa; A->BootInfoBytes = sizeof(*Info); A->PhysicalAddressBits = PhysicalBits;
    if(Objects){A->Flags|=ALPHA_LOADER_KERNEL_OBJECTS;A->KernelObjectsVa=ObjectsVa;}
    A->BootPcrVa = PcrVa; A->BootPcrBytes = Objects?Objects->PcrBytes:sizeof(AlphaBootPcr);
    A->PanicStackBaseVa = PanicBase; A->PanicStackTopVa = PanicTop;
    A->DpcStackBaseVa = DpcBase; A->DpcStackTopVa = DpcTop;
    *Packet = P;
    return 1;
}

int AlphaBuildLoaderPacket(AlphaLoaderPacket *P,uint64_t Va,const AlphaBootInfo *I,uint64_t Iv,
    const AlphaMemoryRange *R,uint32_t Bits,uint64_t Pcr,uint64_t Pb,uint64_t Pt,uint64_t Db,uint64_t Dt)
{return Build(P,Va,I,Iv,R,Bits,Pcr,Pb,Pt,Db,Dt,NULL,0);}
int AlphaBuildKernelLoaderPacket(AlphaLoaderPacket *P,uint64_t Va,const AlphaBootInfo *I,uint64_t Iv,
    const AlphaMemoryRange *R,uint32_t Bits,uint64_t Pcr,uint64_t Pb,uint64_t Pt,uint64_t Db,uint64_t Dt,
    const AlphaKernelObjectPlan *O,uint64_t Ov)
{if(!O)return 0;return Build(P,Va,I,Iv,R,Bits,Pcr,Pb,Pt,Db,Dt,O,Ov);}
