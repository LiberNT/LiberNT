/*
 * PROJECT:     LiberNT Radeon WDDM miniport
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     PCI resource enumeration, ROM BAR mapping (7A2000-safe), radeon_core lifecycle and escape bridge
 * COPYRIGHT:   Copyright 2026 LiberNT Contributors
 */

#include "softgpu.h"
#include "radeon_wddm.h"
#include <pseh/pseh2.h>

#define RADEON_IORESOURCE_IO        0x00000100UL
#define RADEON_IORESOURCE_MEM       0x00000200UL
#define RADEON_PCI_ROM_ADDRESS      0x30
#define RADEON_PCI_ROM_ENABLE       0x00000001UL
#define RADEON_PCI_ROM_ADDR_MASK    0xFFFFF800UL
#define RADEON_MAX_ROM_SIZE         (2UL * 1024UL * 1024UL)

static int
RadeonPciReadConfig(void *Ctx, int Where, int Size, uint32_t *Val)
{
    PRADEON_CONTEXT Context = Ctx;
    ULONG BytesRead = 0;
    ULONG Raw = 0;
    NTSTATUS Status;

    if (!Val)
        return -22;
    *Val = 0;
    if (!Context || !Context->Dxgk.DxgkCbReadDeviceSpace || Where < 0 ||
        (Size != 1 && Size != 2 && Size != 4))
    {
        return -22;
    }

    Status = Context->Dxgk.DxgkCbReadDeviceSpace(Context->Dxgk.DeviceHandle,
                                                 DXGK_WHICHSPACE_CONFIG,
                                                 &Raw,
                                                 (ULONG)Where,
                                                 (ULONG)Size,
                                                 &BytesRead);
    if (!NT_SUCCESS(Status) || BytesRead != (ULONG)Size)
        return -5;

    *Val = Raw;
    return 0;
}

static int
RadeonPciWriteConfig(void *Ctx, int Where, int Size, uint32_t Val)
{
    PRADEON_CONTEXT Context = Ctx;
    ULONG BytesWritten = 0;
    ULONG Raw = Val;
    NTSTATUS Status;

    if (!Context || !Context->Dxgk.DxgkCbWriteDeviceSpace || Where < 0 ||
        (Size != 1 && Size != 2 && Size != 4))
    {
        return -22;
    }

    Status = Context->Dxgk.DxgkCbWriteDeviceSpace(Context->Dxgk.DeviceHandle,
                                                  DXGK_WHICHSPACE_CONFIG,
                                                  &Raw,
                                                  (ULONG)Where,
                                                  (ULONG)Size,
                                                  &BytesWritten);
    if (!NT_SUCCESS(Status) || BytesWritten != (ULONG)Size)
        return -5;
    return 0;
}

typedef struct _RADEON_SYNC_CTX
{
    int (*Fn)(void *);
    void *FnCtx;
    int Result;
} RADEON_SYNC_CTX;

static BOOLEAN NTAPI
RadeonSyncThunk(
    _In_ PVOID SyncContext)
{
    RADEON_SYNC_CTX *Sync = SyncContext;

    Sync->Result = Sync->Fn(Sync->FnCtx);
    return TRUE;
}

static int
RadeonSyncExecution(void *Ctx, int (*Fn)(void *), void *FnCtx)
{
    PRADEON_CONTEXT Context = Ctx;
    RADEON_SYNC_CTX Sync;
    BOOLEAN ReturnValue = FALSE;
    NTSTATUS Status;

    if (!Context || !Fn)
        return -22;
    Sync.Fn = Fn;
    Sync.FnCtx = FnCtx;
    Sync.Result = 0;
    if (!Context->Dxgk.DxgkCbSynchronizeExecution)
        return Fn(FnCtx);
    Status = Context->Dxgk.DxgkCbSynchronizeExecution(Context->Dxgk.DeviceHandle,
                                                      RadeonSyncThunk,
                                                      &Sync,
                                                      0,
                                                      &ReturnValue);
    if (!NT_SUCCESS(Status))
        return -5;
    return Sync.Result;
}

static void *
RadeonPciMapRom(void *Ctx, size_t *SizeOut)
{
    PRADEON_CONTEXT Context = Ctx;
    uint32_t OrigRom = 0, ProbeRom = 0;
    uint32_t RomBusAddr, Mask;
    SIZE_T RomSize;
    PHYSICAL_ADDRESS PhysAddr;
    PVOID IoVa = NULL;
    PVOID RomCopy = NULL;
    UCHAR Sig0 = 0, Sig1 = 0;

    if (SizeOut)
        *SizeOut = 0;
    if (!Context || Context->MappedRomCopy || !Context->HasBar2CpuOffset)
        return NULL;

    if (RadeonPciReadConfig(Context, RADEON_PCI_ROM_ADDRESS, 4, &OrigRom) != 0 ||
        OrigRom == 0xFFFFFFFFU)
        return NULL;

    /* Probe ROM BAR size while preserving original assignment. */
    if (RadeonPciWriteConfig(Context, RADEON_PCI_ROM_ADDRESS, 4, RADEON_PCI_ROM_ADDR_MASK) != 0)
        return NULL;
    if (RadeonPciReadConfig(Context, RADEON_PCI_ROM_ADDRESS, 4, &ProbeRom) != 0)
    {
        (void)RadeonPciWriteConfig(Context, RADEON_PCI_ROM_ADDRESS, 4, OrigRom);
        return NULL;
    }

    Mask = ProbeRom & RADEON_PCI_ROM_ADDR_MASK;
    if (Mask == 0 || Mask == RADEON_PCI_ROM_ADDR_MASK)
    {
        RomSize = 128 * 1024;
    }
    else
    {
        RomSize = (SIZE_T)(~Mask + 1U);
        if (RomSize < 64 * 1024)
            RomSize = 64 * 1024;
        if (RomSize > RADEON_MAX_ROM_SIZE)
            RomSize = RADEON_MAX_ROM_SIZE;
    }

    RomBusAddr = OrigRom & RADEON_PCI_ROM_ADDR_MASK;
    if (RomBusAddr == 0 || RomBusAddr == Mask)
    {
        /* Firmware left Expansion ROM BAR unassigned (e.g. 0xFFFE0000 on Loongson 7A2000).
         * Temporarily place it past BAR2 (>= +512 KiB and >= Bar2Length) inside the aligned
         * 1 MiB non-prefetchable bridge window, copy AtomBIOS into kernel memory, then
         * immediately unmap MMIO and restore OrigRom before returning. */
        uint64_t WindowBase, WindowEnd, MinStart, Candidate;
        uint64_t MinOffset = Context->Bar2Length > 0x80000ULL ? Context->Bar2Length : 0x80000ULL;

        if (Context->Bar2RawBase == 0 ||
            Context->Bar2RawBase > 0xFFFFFFFFULL - 0x100000ULL ||
            RomSize > 0x80000ULL ||
            (RomSize & (RomSize - 1)) != 0 ||
            MinOffset > 0x100000ULL - (uint64_t)RomSize)
        {
            (void)RadeonPciWriteConfig(Context, RADEON_PCI_ROM_ADDRESS, 4, OrigRom);
            return NULL;
        }
        WindowBase = Context->Bar2RawBase & ~0xFFFFFULL;
        WindowEnd = WindowBase + 0x100000ULL;
        if (Context->Bar2RawBase > WindowEnd - MinOffset)
        {
            (void)RadeonPciWriteConfig(Context, RADEON_PCI_ROM_ADDRESS, 4, OrigRom);
            return NULL;
        }
        MinStart = Context->Bar2RawBase + MinOffset;
        Candidate = (MinStart + ((uint64_t)RomSize - 1ULL)) & ~((uint64_t)RomSize - 1ULL);
        if (Candidate < MinStart || Candidate > WindowEnd ||
            (uint64_t)RomSize > WindowEnd - Candidate)
        {
            (void)RadeonPciWriteConfig(Context, RADEON_PCI_ROM_ADDRESS, 4, OrigRom);
            return NULL;
        }
        RomBusAddr = (uint32_t)Candidate;
        DPRINT1("RADEON: ROM BAR unassigned (0x%08x, mask 0x%08x); temporarily placing at bus 0x%08x (%Iu KiB)\n",
                OrigRom, Mask, RomBusAddr, RomSize >> 10);
    }

    if (RadeonPciWriteConfig(Context, RADEON_PCI_ROM_ADDRESS, 4, RomBusAddr | RADEON_PCI_ROM_ENABLE) != 0)
    {
        (void)RadeonPciWriteConfig(Context, RADEON_PCI_ROM_ADDRESS, 4, OrigRom);
        return NULL;
    }

    /* Strictly use BAR2's CPU aperture offset (never BAR0's prefetchable offset). */
    if ((ULONGLONG)RomBusAddr > MAXULONGLONG - Context->Bar2CpuOffset)
    {
        (void)RadeonPciWriteConfig(Context, RADEON_PCI_ROM_ADDRESS, 4, OrigRom);
        return NULL;
    }
    PhysAddr.QuadPart = (LONGLONG)((ULONGLONG)RomBusAddr + Context->Bar2CpuOffset);
    IoVa = MmMapIoSpace(PhysAddr, RomSize, MmNonCached);
    if (!IoVa)
    {
        (void)RadeonPciWriteConfig(Context, RADEON_PCI_ROM_ADDRESS, 4, OrigRom);
        return NULL;
    }

    Sig0 = READ_REGISTER_UCHAR((volatile UCHAR *)IoVa);
    Sig1 = READ_REGISTER_UCHAR((volatile UCHAR *)IoVa + 1);
    DPRINT1("RADEON: mapped ROM at phys 0x%I64x (%Iu KiB), sig=%02x %02x\n",
            PhysAddr.QuadPart, RomSize >> 10, Sig0, Sig1);

    if (Sig0 == 0x55 && Sig1 == 0xAA)
    {
        RomCopy = ExAllocatePoolWithTag(NonPagedPool, RomSize, RADEON_TAG);
        if (RomCopy)
        {
            READ_REGISTER_BUFFER_UCHAR((volatile UCHAR *)IoVa, (PUCHAR)RomCopy, (ULONG)RomSize);
        }
    }
    else
    {
        DPRINT1("RADEON: invalid ROM signature (%02x %02x), rejecting and restoring ROM BAR 0x%08x\n",
                Sig0, Sig1, OrigRom);
    }

    /* Always close MMIO mapping and restore original ROM BAR immediately. */
    MmUnmapIoSpace(IoVa, RomSize);
    (void)RadeonPciWriteConfig(Context, RADEON_PCI_ROM_ADDRESS, 4, OrigRom);

    if (!RomCopy)
        return NULL;

    Context->MappedRomCopy = RomCopy;
    Context->MappedRomSize = RomSize;
    if (SizeOut)
        *SizeOut = RomSize;
    return RomCopy;
}

static void
RadeonPciUnmapRom(void *Ctx, void *Rom)
{
    PRADEON_CONTEXT Context = Ctx;

    if (!Context || !Rom || Rom != Context->MappedRomCopy)
        return;

    ExFreePoolWithTag(Context->MappedRomCopy, RADEON_TAG);
    Context->MappedRomCopy = NULL;
    Context->MappedRomSize = 0;
}

static VOID
RadeonPopulateBars(
    _Inout_ PRADEON_CONTEXT Context,
    _In_ const DXGK_DEVICE_INFO *Information,
    _Out_writes_(6) struct radeon_glue_pci_bar *Bars)
{
    PCM_PARTIAL_RESOURCE_LIST TransList;
    PCM_PARTIAL_RESOURCE_LIST RawList = NULL;
    ULONG Index;
    int Bar;

    RtlZeroMemory(Bars, 6 * sizeof(*Bars));
    Context->HasBar2CpuOffset = FALSE;
    Context->Bar2CpuOffset = 0;
    Context->Bar2RawBase = 0;
    Context->Bar2Length = 0;

    if (!Information->TranslatedResourceList || !Information->TranslatedResourceList->Count)
        return;

    TransList = &Information->TranslatedResourceList->List[0].PartialResourceList;
    if (Information->TranslatedResourceList->Count > 0)
    {
        /* DXGK_DEVICE_INFO carries TranslatedResourceList; on Loongson 7A2000 PCI memory
         * addresses in TranslatedResourceList carry the 0xe0000000000 CPU aperture prefix
         * above the raw 32-bit PCI BAR address. Match exact address first, then low-32 match. */
        RawList = NULL;
    }
    UNREFERENCED_PARAMETER(RawList);

    for (Bar = 0; Bar < 6; ++Bar)
    {
        uint32_t Low = 0, High = 0;
        uint64_t Base = 0;
        BOOLEAN IsIo, Is64 = FALSE;
        BOOLEAN Matched = FALSE;

        if (RadeonPciReadConfig(Context, 0x10 + Bar * 4, 4, &Low) != 0 || Low == 0 || Low == 0xFFFFFFFFU)
            continue;

        IsIo = (Low & 1U) != 0;
        if (IsIo)
        {
            Base = Low & ~3ULL;
        }
        else
        {
            Is64 = ((Low >> 1) & 3U) == 2U;
            Base = Low & ~0xFULL;
            if (Is64 && Bar + 1 < 6)
            {
                if (RadeonPciReadConfig(Context, 0x10 + (Bar + 1) * 4, 4, &High) == 0)
                    Base |= ((uint64_t)High << 32);
            }
        }

        if (Base != 0)
        {
            if (Bar == 2 && !IsIo)
                Context->Bar2RawBase = Base;
            /* Pass 1: exact 64-bit address match (x86_64 and 1:1 platforms) */
            for (Index = 0; Index < TransList->Count; ++Index)
            {
                PCM_PARTIAL_RESOURCE_DESCRIPTOR Desc = &TransList->PartialDescriptors[Index];
                if (!IsIo && Desc->Type == CmResourceTypeMemory &&
                    (uint64_t)Desc->u.Memory.Start.QuadPart == Base)
                {
                    Bars[Bar].start = (uint64_t)Desc->u.Memory.Start.QuadPart;
                    Bars[Bar].length = Desc->u.Memory.Length;
                    Bars[Bar].flags = RADEON_IORESOURCE_MEM;
                    if (Bar == 2)
                    {
                        Context->Bar2CpuOffset = 0;
                        Context->HasBar2CpuOffset = TRUE;
                        Context->Bar2Length = Bars[Bar].length;
                    }
                    Matched = TRUE;
                    break;
                }
                if (!IsIo && Desc->Type == CmResourceTypeMemoryLarge)
                {
                    ULONGLONG LargeLen = RtlCmDecodeMemIoResource(Desc, NULL);
                    if ((uint64_t)Desc->u.Memory.Start.QuadPart == Base)
                    {
                        Bars[Bar].start = (uint64_t)Desc->u.Memory.Start.QuadPart;
                        Bars[Bar].length = LargeLen;
                        Bars[Bar].flags = RADEON_IORESOURCE_MEM;
                        if (Bar == 2)
                        {
                            Context->Bar2CpuOffset = 0;
                            Context->HasBar2CpuOffset = TRUE;
                            Context->Bar2Length = Bars[Bar].length;
                        }
                        Matched = TRUE;
                        break;
                    }
                }
                if (IsIo && Desc->Type == CmResourceTypePort &&
                    (uint64_t)Desc->u.Port.Start.QuadPart == Base)
                {
                    Bars[Bar].start = (uint64_t)Desc->u.Port.Start.QuadPart;
                    Bars[Bar].length = Desc->u.Port.Length;
                    Bars[Bar].flags = RADEON_IORESOURCE_IO;
                    Matched = TRUE;
                    break;
                }
            }

            /* Pass 2: Loongson 7A2000 translated aperture match (TranslatedStart == Offset + RawPciBar) */
            if (!Matched && !IsIo)
            {
                for (Index = 0; Index < TransList->Count; ++Index)
                {
                    PCM_PARTIAL_RESOURCE_DESCRIPTOR Desc = &TransList->PartialDescriptors[Index];
                    uint64_t TransStart = 0;
                    uint64_t TransLen = 0;

                    if (Desc->Type == CmResourceTypeMemory)
                    {
                        TransStart = (uint64_t)Desc->u.Memory.Start.QuadPart;
                        TransLen = Desc->u.Memory.Length;
                    }
                    else if (Desc->Type == CmResourceTypeMemoryLarge)
                    {
                        TransStart = (uint64_t)Desc->u.Memory.Start.QuadPart;
                        TransLen = RtlCmDecodeMemIoResource(Desc, NULL);
                    }
                    else
                    {
                        continue;
                    }

                    if (TransStart > Base && (TransStart & 0xFFFFFFFFULL) == (Base & 0xFFFFFFFFULL))
                    {
                        Bars[Bar].start = TransStart;
                        Bars[Bar].length = TransLen;
                        Bars[Bar].flags = RADEON_IORESOURCE_MEM;
                        if (Bar == 2 && Base < 0x100000000ULL)
                        {
                            Context->Bar2CpuOffset = TransStart - Base;
                            Context->HasBar2CpuOffset = TRUE;
                            Context->Bar2Length = TransLen;
                        }
                        break;
                    }
                }
            }
        }

        if (Is64)
            Bar++;
    }
}

static PCM_PARTIAL_RESOURCE_DESCRIPTOR
RadeonFindInterrupt(
    _In_ const DXGK_DEVICE_INFO *Information)
{
    PCM_PARTIAL_RESOURCE_LIST List;
    ULONG Index;

    if (!Information->TranslatedResourceList || !Information->TranslatedResourceList->Count)
        return NULL;
    List = &Information->TranslatedResourceList->List[0].PartialResourceList;
    for (Index = 0; Index < List->Count; ++Index)
    {
        if (List->PartialDescriptors[Index].Type == CmResourceTypeInterrupt)
            return &List->PartialDescriptors[Index];
    }
    return NULL;
}

NTSTATUS
RadeonStart(
    _Inout_ PRADEON_CONTEXT Context,
    _In_ const DXGK_DEVICE_INFO *Information)
{
    PCM_PARTIAL_RESOURCE_DESCRIPTOR Interrupt;
    struct radeon_glue_platform Platform;
    uint32_t IdReg = 0, SubsysReg = 0, ClassRev = 0;
    ULONG BusNum = 0, Addr = 0, ResultLen = 0;
    int Error;

    PAGED_CODE();

    if (RadeonPciReadConfig(Context, 0x00, 4, &IdReg) != 0)
    {
        DPRINT1("RADEON: failed to read PCI vendor/device ID\n");
        return STATUS_DEVICE_CONFIGURATION_ERROR;
    }
    (VOID)RadeonPciReadConfig(Context, 0x2C, 4, &SubsysReg);
    (VOID)RadeonPciReadConfig(Context, 0x08, 4, &ClassRev);

    Context->VendorId = (USHORT)(IdReg & 0xFFFFU);
    Context->DeviceId = (USHORT)(IdReg >> 16);
    Context->SubsysVendorId = (USHORT)(SubsysReg & 0xFFFFU);
    Context->SubsysDeviceId = (USHORT)(SubsysReg >> 16);
    Context->RevisionId = (UCHAR)(ClassRev & 0xFFU);

    if (NT_SUCCESS(IoGetDeviceProperty(Information->PhysicalDeviceObject,
                                       DevicePropertyBusNumber,
                                       sizeof(BusNum),
                                       &BusNum,
                                       &ResultLen)))
    {
        Context->BusNumber = (UCHAR)BusNum;
    }
    if (NT_SUCCESS(IoGetDeviceProperty(Information->PhysicalDeviceObject,
                                       DevicePropertyAddress,
                                       sizeof(Addr),
                                       &Addr,
                                       &ResultLen)))
    {
        Context->DeviceNumber = (UCHAR)((Addr >> 16) & 0x1FU);
        Context->FunctionNumber = (UCHAR)(Addr & 0x7U);
    }

    DPRINT1("RADEON: PCI %02x:%02x.%u ID %04x:%04x rev %02x subsys %04x:%04x\n",
            Context->BusNumber, Context->DeviceNumber, Context->FunctionNumber,
            Context->VendorId, Context->DeviceId, Context->RevisionId,
            Context->SubsysVendorId, Context->SubsysDeviceId);

    Interrupt = RadeonFindInterrupt(Information);
    if (!Interrupt)
    {
        DPRINT1("RADEON: no interrupt resource found\n");
        return STATUS_DEVICE_CONFIGURATION_ERROR;
    }

    if (radeon_glue_driver_init())
    {
        DPRINT1("RADEON: radeon_glue_driver_init failed\n");
        return STATUS_INSUFFICIENT_RESOURCES;
    }
    Context->DriverInitialized = TRUE;

    RtlZeroMemory(&Platform, sizeof(Platform));
    Platform.domain = Context->DomainNumber;
    Platform.bus = Context->BusNumber;
    Platform.device = Context->DeviceNumber;
    Platform.function = Context->FunctionNumber;
    RadeonPopulateBars(Context, Information, Platform.bars);
    Platform.interrupt_vector = Interrupt->u.Interrupt.Vector;
    Platform.interrupt_irql = (uint8_t)Interrupt->u.Interrupt.Level;
    Platform.interrupt_message_based = (Interrupt->Flags & CM_RESOURCE_INTERRUPT_MESSAGE) ? 1 : 0;
    Platform.interrupt_level_sensitive = Platform.interrupt_message_based ?
                                         0 : !(Interrupt->Flags & CM_RESOURCE_INTERRUPT_LATCHED);
    /* Evergreen/NI support 40-bit DMA; keep 40-bit limit to avoid exceeding GART/MC width on 64-bit hosts */
    Platform.dma_limit = (1ULL << 40) - 1ULL;
    Context->Bar0Physical.QuadPart = (LONGLONG)Platform.bars[0].start;
    Context->Bar0Length = Platform.bars[0].length;
    Context->ScanoutVramReserve = 0;
    Context->HwModesetActive = FALSE;

    if (Context->GopPhysical.QuadPart > 0 && Context->GopSize > 0 && Platform.bars[0].length > 0)
    {
        uint64_t GopPhys = (uint64_t)Context->GopPhysical.QuadPart;
        uint64_t Bar0Start = Platform.bars[0].start;
        uint64_t Bar0Len = Platform.bars[0].length;
        if (GopPhys >= Bar0Start && (GopPhys - Bar0Start) < Bar0Len)
        {
            uint64_t Offset = GopPhys - Bar0Start;
            uint64_t EndOff = (Context->GopSize <= Bar0Len - Offset) ? (Offset + Context->GopSize) : (Bar0Len / 2);
            uint64_t Aligned = (EndOff + 0xFFFFFULL) & ~0xFFFFFULL;
            if (Aligned > Bar0Len / 2)
                Aligned = Bar0Len / 2;
            Platform.gop_reserve_size = Aligned;
        }
    }
    if (Context->ScanoutShadow != NULL && Platform.bars[0].length >= (32ULL << 20))
    {
        uint64_t Desired = ((uint64_t)Context->ScanoutShadowSize + 0xFFFFFULL) & ~0xFFFFFULL;
        /* Reserve 24 MiB when BAR0 >= 64 MiB so 1920x1080 gets triple-buffered VRAM
         * direct scanout (3x 7.91 MiB) plus a 64 KiB ping-pong DCE5 hardware cursor area. */
        uint64_t MinReserve = (Platform.bars[0].length >= (64ULL << 20)) ? (24ULL << 20) : (16ULL << 20);
        if (Desired < MinReserve)
            Desired = MinReserve;
        if (Desired > Platform.bars[0].length / 2)
            Desired = Platform.bars[0].length / 2;
        if (Desired > Platform.gop_reserve_size)
            Platform.gop_reserve_size = Desired;
    }
    Context->ScanoutVramReserve = Platform.gop_reserve_size;
    Platform.pci_ctx = Context;
    Platform.pci_read_config = RadeonPciReadConfig;
    Platform.pci_write_config = RadeonPciWriteConfig;
    Platform.pci_map_rom = RadeonPciMapRom;
    Platform.pci_unmap_rom = RadeonPciUnmapRom;
    Platform.sync_execution = RadeonSyncExecution;

    DPRINT1("RADEON: BAR0=0x%I64x(0x%I64x) BAR2=0x%I64x(0x%I64x) Bar2CpuOff=0x%I64x IRQ=%lu msg=%d\n",
            Platform.bars[0].start, Platform.bars[0].length,
            Platform.bars[2].start, Platform.bars[2].length,
            Context->Bar2CpuOffset,
            (ULONG)Platform.interrupt_vector,
            Platform.interrupt_message_based);

    if (Platform.bars[0].length == 0 || Platform.bars[2].length == 0)
    {
        DPRINT1("RADEON: missing required BAR0 (VRAM) or BAR2 (MMIO) resource\n");
        RadeonStop(Context);
        return STATUS_DEVICE_CONFIGURATION_ERROR;
    }

    Error = radeon_glue_probe(&Platform, &Context->GpuCore);
    if (Error)
    {
        DPRINT1("RADEON: radeon_glue_probe failed (%d)\n", Error);
        RadeonStop(Context);
        return STATUS_DEVICE_CONFIGURATION_ERROR;
    }

    DPRINT1("RADEON: Evergreen/NI core initialized successfully!\n");

    /*
     * Phase 2: Switch DCE4/DCE5 hardware CRTC0 from UEFI GOP (often 800x600 16-bpp)
     * to native linear 32-bpp XRGB8888 at the preferred desktop mode (1920x1080)
     * inside the reserved bottom VRAM window. If modesetting fails on any board,
     * keep the original UEFI GOP mapping intact so the display never black-screens.
     */
    if (Context->ScanoutShadow != NULL &&
        Context->ModeWidth > 0 && Context->ModeHeight > 0 &&
        Context->ModeWidth <= (MAXULONG / 4UL) - 63UL &&
        Context->Bar0Physical.QuadPart > 0 &&
        Context->ScanoutVramReserve > 0 &&
        Context->ScanoutVramReserve <= MAXULONG_PTR)
    {
        ULONG HwPitch = RadeonAlignedScanoutPitch(Context->ModeWidth);
        ULONGLONG VisibleBytes = (ULONGLONG)HwPitch * Context->ModeHeight;

        if (VisibleBytes > 0 && VisibleBytes <= Context->ScanoutVramReserve)
        {
            PUCHAR NewGopVa = MmMapIoSpace(Context->Bar0Physical,
                                           (SIZE_T)Context->ScanoutVramReserve,
                                           MmWriteCombined);
            if (!NewGopVa)
            {
                NewGopVa = MmMapIoSpace(Context->Bar0Physical,
                                        (SIZE_T)Context->ScanoutVramReserve,
                                        MmNonCached);
            }
            if (NewGopVa)
            {
                ULONG Row;
                ULONG CopyBytes = Context->ModeWidth * sizeof(ULONG);
                int ModeErr;

                for (Row = 0; Row < Context->ModeHeight; ++Row)
                {
                    PUCHAR DstRow = NewGopVa + (SIZE_T)Row * HwPitch;
                    const ULONG *SrcRow = &Context->ScanoutShadow[(SIZE_T)Row * Context->ModeWidth];
                    RadeonFastCopy64(DstRow, SrcRow, CopyBytes);
                    if (HwPitch > CopyBytes)
                        RtlZeroMemory(DstRow + CopyBytes, HwPitch - CopyBytes);
                }

                ModeErr = radeon_glue_set_mode(Context->GpuCore,
                                               Context->ModeWidth,
                                               Context->ModeHeight,
                                               HwPitch,
                                               0);
                if (ModeErr == 0)
                {
                    PUCHAR OldVa;
                    ULONGLONG OldSize;
                    ULONGLONG CursorOffset = 0;
                    ULONGLONG SlotStride = 0;
                    ULONG SlotCount = 0;
                    KIRQL OldIrql;

                    RadeonComputeDirectScanoutLayout(Context->ScanoutVramReserve,
                                                     HwPitch,
                                                     Context->ModeHeight,
                                                     &CursorOffset,
                                                     &SlotStride,
                                                     &SlotCount);

                    /* Drain all active scanout writers / present blits before swapping
                     * GopVa and unmapping the previous UEFI GOP I/O window. */
                    ExWaitForRundownProtectionRelease(&Context->ScanoutRundown);

                    KeAcquireSpinLock(&Context->Device->PointerLock, &OldIrql);
                    KeAcquireSpinLockAtDpcLevel(&Context->ScanoutStateLock);
                    OldVa = Context->GopVa;
                    OldSize = Context->GopSize;
                    Context->GopPhysical = Context->Bar0Physical;
                    Context->GopVa = NewGopVa;
                    Context->GopSize = Context->ScanoutVramReserve;
                    Context->GopWidth = Context->ModeWidth;
                    Context->GopHeight = Context->ModeHeight;
                    Context->GopPitch = HwPitch;
                    Context->GopBytesPerPixel = sizeof(ULONG);
                    Context->GopDirect32 = TRUE;
                    Context->HwModesetActive = TRUE;
                    Context->DirectScanoutActive = FALSE;
                    Context->DirectScanoutOwnerFile = NULL;
                    Context->DirectScanoutSlotCount = SlotCount;
                    Context->DirectScanoutNextSlot = 0;
                    Context->DirectScanoutSlotStride = SlotStride;
                    Context->CursorVramOffset = CursorOffset;
                    Context->CursorSlot = 0;
                    Context->CursorUploadedGen = 0;
                    Context->ScanoutCommittedValid = FALSE;
                    Context->ScanoutCommittedGen++;
                    if (CursorOffset != 0)
                    {
                        Context->Device->PointerBackingValid = FALSE;
                        Context->Device->PlatformHardwarePointer = TRUE;
                    }
                    KeReleaseSpinLockFromDpcLevel(&Context->ScanoutStateLock);
                    KeReleaseSpinLock(&Context->Device->PointerLock, OldIrql);

                    if (OldVa && OldSize)
                        MmUnmapIoSpace(OldVa, (SIZE_T)OldSize);

                    ExReInitializeRundownProtection(&Context->ScanoutRundown);

                    DPRINT1("RADEON: DCE5 hardware modeset active: %lux%lu@60 32-bpp XRGB8888 (pitch=%lu, reserve=%I64u MiB, slots=%lu, hw_cursor=%u)\n",
                            Context->ModeWidth, Context->ModeHeight, HwPitch,
                            Context->ScanoutVramReserve >> 20,
                            SlotCount,
                            CursorOffset != 0 ? 1U : 0U);
                }
                else
                {
                    MmUnmapIoSpace(NewGopVa, (SIZE_T)Context->ScanoutVramReserve);
                    DPRINT1("RADEON: DCE5 hardware modeset %lux%lu returned %d; keeping UEFI GOP fallback\n",
                            Context->ModeWidth, Context->ModeHeight, ModeErr);
                }
            }
        }
    }

    return STATUS_SUCCESS;
}

VOID
RadeonStop(
    _Inout_ PRADEON_CONTEXT Context)
{
    PAGED_CODE();

    Context->HwModesetActive = FALSE;
    if (Context->GpuCore)
    {
        radeon_glue_remove(Context->GpuCore);
        Context->GpuCore = NULL;
    }
    if (Context->MappedRomCopy)
    {
        RadeonPciUnmapRom(Context, Context->MappedRomCopy);
    }
    if (Context->DriverInitialized)
    {
        radeon_glue_driver_exit();
        Context->DriverInitialized = FALSE;
    }
}

static NTSTATUS
RadeonGetClientFile(
    _Inout_ PRADEON_CONTEXT Context,
    _In_ CONST DXGKARG_ESCAPE *Escape,
    _Out_ PRADEON_KMD_FILE *OutClient)
{
    PSOFTGPU_KMD_DEVICE KmdDevice = (PSOFTGPU_KMD_DEVICE)Escape->hDevice;
    PRADEON_KMD_FILE Client;
    NTSTATUS Status = STATUS_SUCCESS;

    *OutClient = NULL;
    if (!KmdDevice || KmdDevice->Magic != SOFTGPU_KMD_DEVICE_MAGIC || KmdDevice->Adapter != Context->Device)
        return STATUS_INVALID_PARAMETER;
    if (!Context->GpuCore)
        return STATUS_DEVICE_NOT_READY;

    ExAcquireFastMutex(&Context->GpuMutex);
    Client = KmdDevice->PlatformDevice;
    if (!Client)
    {
        Client = ExAllocatePoolZero(NonPagedPool, sizeof(*Client), RADEON_TAG);
        if (!Client)
        {
            Status = STATUS_INSUFFICIENT_RESOURCES;
        }
        else
        {
            int OpenErr = radeon_glue_open(Context->GpuCore, &Client->File);
            if (OpenErr)
            {
                DPRINT1("RADEON: radeon_glue_open failed (%d)\n", OpenErr);
                ExFreePoolWithTag(Client, RADEON_TAG);
                Client = NULL;
                Status = STATUS_INSUFFICIENT_RESOURCES;
            }
            else
            {
                Client->Magic = RADEON_DEVICE_MAGIC;
                ExInitializeRundownProtection(&Client->Rundown);
                KmdDevice->PlatformDevice = Client;
            }
        }
    }
    if (NT_SUCCESS(Status))
    {
        if (!ExAcquireRundownProtection(&Client->Rundown))
        {
            Client = NULL;
            Status = STATUS_DEVICE_NOT_READY;
        }
    }
    ExReleaseFastMutex(&Context->GpuMutex);
    if (!NT_SUCCESS(Status))
        return Status;
    *OutClient = Client;
    return STATUS_SUCCESS;
}

static NTSTATUS
RadeonPresentBlit(
    _Inout_ PRADEON_CONTEXT Context,
    _In_ PVOID File,
    _In_ const RADEON_PRESENT_BLIT_ESCAPE *Blit)
{
    ULONG Row;
    ULONG64 CopyBytes64;
    ULONG CopyBytes;
    const UCHAR *SrcBase;
    UCHAR *DstBase;
    PUCHAR GopVa;
    ULONGLONG GopSize;
    ULONG GopWidth, GopHeight, GopPitch;
    BOOLEAN GopDirect32;
    PULONG Shadow;
    SIZE_T ShadowSize;
    ULONG ModeWidth, ModeHeight;
    BOOLEAN MirrorShadow = FALSE;
    KIRQL OldIrql;
    NTSTATUS Status = STATUS_SUCCESS;

    if (!ExAcquireRundownProtection(&Context->ScanoutRundown))
        return STATUS_DEVICE_NOT_READY;

    KeAcquireSpinLock(&Context->ScanoutStateLock, &OldIrql);
    GopVa = Context->GopVa;
    GopSize = Context->GopSize;
    GopWidth = Context->GopWidth;
    GopHeight = Context->GopHeight;
    GopPitch = Context->GopPitch;
    GopDirect32 = Context->GopDirect32;
    Shadow = Context->ScanoutShadow;
    ShadowSize = Context->ScanoutShadowSize;
    ModeWidth = Context->ModeWidth;
    ModeHeight = Context->ModeHeight;
    KeReleaseSpinLock(&Context->ScanoutStateLock, OldIrql);

    if (!GopVa || !GopDirect32 || !GopWidth || !GopHeight || !GopPitch)
    {
        Status = STATUS_NOT_SUPPORTED;
        goto Release;
    }
    if (!Blit->UserPixels || !Blit->Width || !Blit->Height || Blit->DstX < 0 || Blit->DstY < 0)
    {
        Status = STATUS_INVALID_PARAMETER;
        goto Release;
    }
    if (Blit->Width > GopWidth || Blit->Height > GopHeight ||
        (ULONG)Blit->DstX > GopWidth - Blit->Width ||
        (ULONG)Blit->DstY > GopHeight - Blit->Height)
    {
        Status = STATUS_INVALID_PARAMETER;
        goto Release;
    }
    CopyBytes64 = (ULONG64)Blit->Width * 4ULL;
    if (CopyBytes64 > MAXULONG)
    {
        Status = STATUS_INVALID_PARAMETER;
        goto Release;
    }
    CopyBytes = (ULONG)CopyBytes64;
    if (Blit->SrcPitch < CopyBytes || (ULONG64)Blit->Height * Blit->SrcPitch > (256ULL << 20))
    {
        Status = STATUS_INVALID_PARAMETER;
        goto Release;
    }
    if ((ULONG64)((ULONG)Blit->DstY + Blit->Height - 1) * GopPitch +
        (ULONG64)((ULONG)Blit->DstX + Blit->Width) * 4ULL > GopSize)
    {
        Status = STATUS_INVALID_PARAMETER;
        goto Release;
    }

    if (Shadow && ModeWidth == GopWidth && ModeHeight == GopHeight &&
        (ULONG64)((ULONG)Blit->DstY + Blit->Height - 1) * ((ULONG64)ModeWidth * 4ULL) +
        (ULONG64)((ULONG)Blit->DstX + Blit->Width) * 4ULL <= ShadowSize)
    {
        MirrorShadow = TRUE;
    }

    if (Blit->WaitBoHandle)
    {
        int WaitErr = radeon_glue_wait_bo(File, Blit->WaitBoHandle);
        if (WaitErr < 0 && WaitErr != -16 /* -EBUSY */)
        {
            Status = STATUS_DEVICE_DATA_ERROR;
            goto Release;
        }
    }

    SrcBase = (const UCHAR *)(ULONG_PTR)Blit->UserPixels;
    DstBase = GopVa + (SIZE_T)Blit->DstY * GopPitch + (SIZE_T)Blit->DstX * 4;

    /* Invalidate ScanoutCommitted BEFORE writing to GopVa (and again after, even
     * if _SEH2_TRY faults mid-copy) so concurrent SoftGpuPlatformScanoutWritten
     * can never treat stale committed pixels as matching modified VRAM. */
    KeAcquireSpinLock(&Context->ScanoutStateLock, &OldIrql);
    Context->ScanoutCommittedValid = FALSE;
    Context->ScanoutCommittedGen++;
    KeReleaseSpinLock(&Context->ScanoutStateLock, OldIrql);

    _SEH2_TRY
    {
        if (ExGetPreviousMode() != KernelMode)
        {
            ULONG64 ProbeSpan64 = (ULONG64)(Blit->Height - 1) * Blit->SrcPitch + CopyBytes;
            ProbeForRead((PVOID)SrcBase, (SIZE_T)ProbeSpan64, 1);
        }
        for (Row = 0; Row < Blit->Height; ++Row)
        {
            const UCHAR *SrcRow = SrcBase + (SIZE_T)Row * Blit->SrcPitch;
            RadeonFastCopy64(DstBase + (SIZE_T)Row * GopPitch, SrcRow, CopyBytes);
            if (MirrorShadow)
            {
                UCHAR *ShadowDst = (UCHAR *)&Shadow[((SIZE_T)Blit->DstY + Row) * ModeWidth +
                                                    (SIZE_T)Blit->DstX];
                RadeonFastCopy64(ShadowDst, SrcRow, CopyBytes);
            }
        }
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;

    KeAcquireSpinLock(&Context->ScanoutStateLock, &OldIrql);
    Context->ScanoutCommittedValid = FALSE;
    Context->ScanoutCommittedGen++;
    KeReleaseSpinLock(&Context->ScanoutStateLock, OldIrql);

Release:
    ExReleaseRundownProtection(&Context->ScanoutRundown);
    return Status;
}

static NTSTATUS
RadeonVramPresent(
    _Inout_ PRADEON_CONTEXT Context,
    _In_ PVOID File,
    _In_ const RADEON_VRAM_PRESENT_ESCAPE *Present)
{
    PVOID GpuCore;
    ULONG GopWidth, GopHeight, SlotCount, SlotIndex, ModeGen;
    ULONGLONG SlotStride, SlotOffset;
    BOOLEAN HwModeset, GopDirect32;
    KIRQL OldIrql;
    int Err;

    if (!Present->BoHandle || !Present->Width || !Present->Height || !Present->SrcPitch)
        return STATUS_INVALID_PARAMETER;
    if (Present->Width > (MAXULONG / 4UL) ||
        Present->SrcPitch < Present->Width * 4UL ||
        (Present->SrcPitch & 255UL) != 0 ||
        (Present->BoOffset & 0xFFFULL) != 0)
    {
        return STATUS_INVALID_PARAMETER;
    }

    if (!ExAcquireRundownProtection(&Context->ScanoutRundown))
        return STATUS_DEVICE_NOT_READY;

    KeAcquireSpinLock(&Context->ScanoutStateLock, &OldIrql);
    GpuCore = Context->GpuCore;
    HwModeset = Context->HwModesetActive;
    GopDirect32 = Context->GopDirect32;
    GopWidth = Context->GopWidth;
    GopHeight = Context->GopHeight;
    SlotCount = Context->DirectScanoutSlotCount;
    SlotStride = Context->DirectScanoutSlotStride;
    ModeGen = Context->DirectScanoutModeGen;
    if (!GpuCore || !HwModeset || !GopDirect32 || SlotCount < 2 || SlotStride == 0)
    {
        KeReleaseSpinLock(&Context->ScanoutStateLock, OldIrql);
        ExReleaseRundownProtection(&Context->ScanoutRundown);
        return STATUS_NOT_SUPPORTED;
    }
    if (Present->Width != GopWidth || Present->Height != GopHeight)
    {
        KeReleaseSpinLock(&Context->ScanoutStateLock, OldIrql);
        ExReleaseRundownProtection(&Context->ScanoutRundown);
        return STATUS_INVALID_PARAMETER;
    }
    SlotIndex = Context->DirectScanoutNextSlot % SlotCount;
    Context->DirectScanoutNextSlot = (SlotIndex + 1UL) % SlotCount;
    KeReleaseSpinLock(&Context->ScanoutStateLock, OldIrql);

    SlotOffset = (ULONGLONG)SlotIndex * SlotStride;
    Err = radeon_glue_vram_present(GpuCore,
                                   File,
                                   Present->BoHandle,
                                   Present->BoOffset,
                                   Present->Width,
                                   Present->Height,
                                   Present->SrcPitch,
                                   SlotOffset,
                                   SlotStride,
                                   SlotIndex,
                                   ModeGen,
                                   (Present->Flags & RADEON_VRAM_PRESENT_ASYNC) ? RADEON_GLUE_FLIP_ASYNC : 0U);
    if (Err == 0)
    {
        KeAcquireSpinLock(&Context->ScanoutStateLock, &OldIrql);
        if (Context->DirectScanoutModeGen == ModeGen && Context->HwModesetActive)
        {
            Context->DirectScanoutActive = TRUE;
            Context->DirectScanoutOwnerFile = File;
            Context->ScanoutCommittedValid = FALSE;
            Context->ScanoutCommittedGen++;
        }
        KeReleaseSpinLock(&Context->ScanoutStateLock, OldIrql);
    }

    ExReleaseRundownProtection(&Context->ScanoutRundown);
    if (Err == -22 /* -EINVAL */ || Err == -2 /* -ENOENT */)
        return STATUS_INVALID_PARAMETER;
    if (Err == -11 /* -EAGAIN */ || Err == -16 /* -EBUSY */)
        return STATUS_RETRY;
    return (Err == 0) ? STATUS_SUCCESS : STATUS_DEVICE_DATA_ERROR;
}

VOID
RadeonSharedBoCleanupClient(
    _Inout_ PRADEON_CONTEXT Context,
    _In_ PVOID ClientFile)
{
    KIRQL OldIrql;
    ULONG i;

    if (!Context || !ClientFile)
        return;

    KeAcquireSpinLock(&Context->SharedBoLock, &OldIrql);
    for (i = 0; i < RADEON_SHARED_BO_MAX_REFS; ++i)
    {
        if (Context->SharedBoRefs[i].ClientFile == ClientFile)
        {
            Context->SharedBoRefs[i].ClientFile = NULL;
            Context->SharedBoRefs[i].FlinkName = 0;
            Context->SharedBoRefs[i].RefCount = 0;
        }
    }
    KeReleaseSpinLock(&Context->SharedBoLock, OldIrql);
}

static LONG
RadeonSharedBoOp(
    _Inout_ PRADEON_CONTEXT Context,
    _In_ PVOID ClientFile,
    _Inout_ RADEON_SHARED_BO_ESCAPE *Req)
{
    KIRQL OldIrql;
    ULONG i;
    ULONG FreeIdx = RADEON_SHARED_BO_MAX_REFS;
    ULONG MatchIdx = RADEON_SHARED_BO_MAX_REFS;
    ULONG TotalConsumers = 0;
    LONG Result = STATUS_SUCCESS;

    Req->ConsumerCount = 0;
    if (!Context || !ClientFile || !Req->FlinkName)
        return STATUS_INVALID_PARAMETER;

    KeAcquireSpinLock(&Context->SharedBoLock, &OldIrql);

    for (i = 0; i < RADEON_SHARED_BO_MAX_REFS; ++i)
    {
        if (Context->SharedBoRefs[i].RefCount == 0)
        {
            if (FreeIdx == RADEON_SHARED_BO_MAX_REFS)
                FreeIdx = i;
        }
        else if (Context->SharedBoRefs[i].ClientFile == ClientFile &&
                 Context->SharedBoRefs[i].FlinkName == Req->FlinkName)
        {
            MatchIdx = i;
        }
    }

    switch (Req->Op)
    {
        case RADEON_SHARED_BO_ATTACH:
            if (MatchIdx < RADEON_SHARED_BO_MAX_REFS)
            {
                if (Context->SharedBoRefs[MatchIdx].RefCount < MAXULONG)
                    Context->SharedBoRefs[MatchIdx].RefCount++;
                else
                    Result = STATUS_INTEGER_OVERFLOW;
            }
            else if (FreeIdx < RADEON_SHARED_BO_MAX_REFS)
            {
                Context->SharedBoRefs[FreeIdx].ClientFile = ClientFile;
                Context->SharedBoRefs[FreeIdx].FlinkName = Req->FlinkName;
                Context->SharedBoRefs[FreeIdx].RefCount = 1;
            }
            else
            {
                Result = STATUS_INSUFFICIENT_RESOURCES;
            }
            break;

        case RADEON_SHARED_BO_DETACH:
            if (MatchIdx < RADEON_SHARED_BO_MAX_REFS)
            {
                if (--Context->SharedBoRefs[MatchIdx].RefCount == 0)
                {
                    Context->SharedBoRefs[MatchIdx].ClientFile = NULL;
                    Context->SharedBoRefs[MatchIdx].FlinkName = 0;
                }
            }
            break;

        case RADEON_SHARED_BO_QUERY:
            break;

        default:
            Result = STATUS_INVALID_PARAMETER;
            break;
    }

    if (Result == STATUS_SUCCESS)
    {
        for (i = 0; i < RADEON_SHARED_BO_MAX_REFS; ++i)
        {
            if (Context->SharedBoRefs[i].RefCount != 0 &&
                Context->SharedBoRefs[i].FlinkName == Req->FlinkName)
            {
                if (TotalConsumers <= MAXULONG - Context->SharedBoRefs[i].RefCount)
                    TotalConsumers += Context->SharedBoRefs[i].RefCount;
                else
                    TotalConsumers = MAXULONG;
            }
        }
        Req->ConsumerCount = TotalConsumers;
    }

    KeReleaseSpinLock(&Context->SharedBoLock, OldIrql);
    return Result;
}

NTSTATUS
RadeonHandleEscape(
    _Inout_ PRADEON_CONTEXT Context,
    _In_ CONST DXGKARG_ESCAPE *Escape)
{
    RADEON_ESCAPE_HEADER *Header;
    PRADEON_KMD_FILE Client = NULL;
    PVOID File;
    NTSTATUS Status;

    if (!Escape->pPrivateDriverData || Escape->PrivateDriverDataSize < sizeof(*Header))
        return STATUS_NOT_SUPPORTED;
    Header = Escape->pPrivateDriverData;
    if (Header->Magic != RADEON_ESCAPE_MAGIC)
        return STATUS_NOT_SUPPORTED;
    if (Header->AbiVersion != RADEON_ESCAPE_ABI_VERSION || Header->Size > Escape->PrivateDriverDataSize)
        return STATUS_INVALID_PARAMETER;

    if (!ExAcquireRundownProtection(&Context->EscapeRundown))
        return STATUS_DEVICE_NOT_READY;

    if (Header->Command == RADEON_ESCAPE_QUERY_INFO)
    {
        RADEON_ESCAPE_INFO *Info = (RADEON_ESCAPE_INFO *)Header;
        struct radeon_glue_info Core;

        if (Header->Size < sizeof(*Info))
        {
            Status = STATUS_BUFFER_TOO_SMALL;
            goto ReleaseEscape;
        }

        RtlZeroMemory((PUCHAR)Info + sizeof(RADEON_ESCAPE_HEADER),
                      sizeof(*Info) - sizeof(RADEON_ESCAPE_HEADER));
        Info->VendorId = Context->VendorId;
        Info->DeviceId = Context->DeviceId;
        Info->SubsystemVendorId = Context->SubsysVendorId;
        Info->SubsystemDeviceId = Context->SubsysDeviceId;
        Info->RevisionId = Context->RevisionId;
        Info->BusNumber = Context->BusNumber;
        Info->DeviceNumber = Context->DeviceNumber;
        Info->FunctionNumber = Context->FunctionNumber;
        Info->DomainNumber = Context->DomainNumber;
        {
            KIRQL OldIrql;
            KeAcquireSpinLock(&Context->ScanoutStateLock, &OldIrql);
            Info->Caps = (Context->GopVa && Context->GopDirect32) ? RADEON_CAP_GOP_PRESENT : 0;
            if (Context->HwModesetActive && Context->GopDirect32 &&
                Context->DirectScanoutSlotCount >= 2 && Context->GpuCore)
            {
                Info->Caps |= RADEON_CAP_VRAM_PRESENT;
            }
            Info->ScreenWidth = Context->GopWidth;
            Info->ScreenHeight = Context->GopHeight;
            Info->ScreenPitch = Context->GopPitch;
            KeReleaseSpinLock(&Context->ScanoutStateLock, OldIrql);
        }

        if (Context->GpuCore && !radeon_glue_query(Context->GpuCore, &Core))
        {
            Info->Family = Core.family;
            Info->DriverReady = Core.driver_ready;
            Info->VramSize = Core.vram_size;
            Info->VisibleVramSize = Core.visible_vram_size;
            Info->GttSize = Core.gtt_size;
            if (Core.driver_ready)
                Info->Caps |= RADEON_CAP_RENDER;
        }
        Header->Status = STATUS_SUCCESS;
        Status = STATUS_SUCCESS;
        goto ReleaseEscape;
    }

    Status = RadeonGetClientFile(Context, Escape, &Client);
    if (!NT_SUCCESS(Status))
        goto ReleaseEscape;
    File = Client->File;

    switch (Header->Command)
    {
        case RADEON_ESCAPE_DRM_IOCTL:
        {
            RADEON_DRM_IOCTL_ESCAPE *Ioctl = (RADEON_DRM_IOCTL_ESCAPE *)Header;

            if (Header->Size < sizeof(*Ioctl))
            {
                Status = STATUS_INVALID_PARAMETER;
                break;
            }
            Header->Status = (LONG)radeon_glue_ioctl(File, Ioctl->Command,
                                                     (PVOID)(ULONG_PTR)Ioctl->Argument,
                                                     Ioctl->ArgumentSize);
            Status = STATUS_SUCCESS;
            break;
        }

        case RADEON_ESCAPE_DRM_MMAP:
        case RADEON_ESCAPE_DRM_MUNMAP:
        {
            RADEON_DRM_MAP_ESCAPE *Map = (RADEON_DRM_MAP_ESCAPE *)Header;
            uint64_t Address = 0;

            if (Header->Size < sizeof(*Map))
            {
                Status = STATUS_INVALID_PARAMETER;
                break;
            }
            if (Header->Command == RADEON_ESCAPE_DRM_MMAP)
            {
                Header->Status = radeon_glue_mmap(File, Map->Offset, Map->Length, &Address);
                Map->Address = Address;
            }
            else
            {
                Header->Status = radeon_glue_munmap(File, Map->Address);
            }
            Status = STATUS_SUCCESS;
            break;
        }

        case RADEON_ESCAPE_PRESENT_BLIT:
            if (Header->Size < sizeof(RADEON_PRESENT_BLIT_ESCAPE))
            {
                Status = STATUS_INVALID_PARAMETER;
                break;
            }
            Header->Status = RadeonPresentBlit(Context, File, (const RADEON_PRESENT_BLIT_ESCAPE *)Header);
            Status = STATUS_SUCCESS;
            break;

        case RADEON_ESCAPE_VRAM_PRESENT:
            if (Header->Size < sizeof(RADEON_VRAM_PRESENT_ESCAPE))
            {
                Status = STATUS_INVALID_PARAMETER;
                break;
            }
            Header->Status = RadeonVramPresent(Context, File, (const RADEON_VRAM_PRESENT_ESCAPE *)Header);
            Status = STATUS_SUCCESS;
            break;

        case RADEON_ESCAPE_SHARED_BO:
            if (Header->Size < sizeof(RADEON_SHARED_BO_ESCAPE))
            {
                Status = STATUS_INVALID_PARAMETER;
                break;
            }
            Header->Status = RadeonSharedBoOp(Context, File, (RADEON_SHARED_BO_ESCAPE *)Header);
            Status = STATUS_SUCCESS;
            break;

        default:
            Header->Status = STATUS_NOT_SUPPORTED;
            Status = STATUS_SUCCESS;
            break;
    }

    ExReleaseRundownProtection(&Client->Rundown);

ReleaseEscape:
    ExReleaseRundownProtection(&Context->EscapeRundown);
    return Status;
}
