/*
 * PROJECT:     LiberNT Intel Wi-Fi 6 AX201 Miniport
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     PCIe transport: power-up, rings, interrupts and host commands
 * COPYRIGHT:   Copyright 2026 Siddharth Upadhyay <siddharthu333@gmail.com>
 */

#include "iwlax.h"

#define NDEBUG
#include <debug.h>

ULONG
IwlRead32(
    _In_ PIWL_ADAPTER Adapter,
    _In_ ULONG Offset)
{
    ASSERT(Adapter->Regs != NULL);
    ASSERT(Offset + sizeof(ULONG) <= Adapter->RegsLength);

    return READ_REGISTER_ULONG((volatile ULONG *)(Adapter->Regs + Offset));
}

VOID
IwlWrite32(
    _In_ PIWL_ADAPTER Adapter,
    _In_ ULONG Offset,
    _In_ ULONG Value)
{
    ASSERT(Adapter->Regs != NULL);
    ASSERT(Offset + sizeof(ULONG) <= Adapter->RegsLength);

    WRITE_REGISTER_ULONG((volatile ULONG *)(Adapter->Regs + Offset), Value);
}

static
VOID
IwlSetBits(
    _In_ PIWL_ADAPTER Adapter,
    _In_ ULONG Offset,
    _In_ ULONG Bits)
{
    IwlWrite32(Adapter, Offset, IwlRead32(Adapter, Offset) | Bits);
}

static
VOID
IwlClearBits(
    _In_ PIWL_ADAPTER Adapter,
    _In_ ULONG Offset,
    _In_ ULONG Bits)
{
    IwlWrite32(Adapter, Offset, IwlRead32(Adapter, Offset) & ~Bits);
}

static
BOOLEAN
IwlPollBits(
    _In_ PIWL_ADAPTER Adapter,
    _In_ ULONG Offset,
    _In_ ULONG Bits,
    _In_ ULONG Mask,
    _In_ ULONG TimeoutUs)
{
    ULONG Elapsed;

    ASSERT((Bits & ~Mask) == 0);

    for (Elapsed = 0;; Elapsed += 10)
    {
        if ((IwlRead32(Adapter, Offset) & Mask) == Bits)
            return TRUE;
        if (Elapsed >= TimeoutUs)
            return FALSE;
        KeStallExecutionProcessor(10);
    }
}

static
ULONG
IwlReadPrphNoGrab(
    _In_ PIWL_ADAPTER Adapter,
    _In_ ULONG Address)
{
    IwlWrite32(Adapter, HBUS_TARG_PRPH_RADDR, (Address & IWL_PRPH_MASK) | (3 << 24));
    return IwlRead32(Adapter, HBUS_TARG_PRPH_RDAT);
}

static
VOID
IwlWritePrphNoGrab(
    _In_ PIWL_ADAPTER Adapter,
    _In_ ULONG Address,
    _In_ ULONG Value)
{
    IwlWrite32(Adapter, HBUS_TARG_PRPH_WADDR, (Address & IWL_PRPH_MASK) | (3 << 24));
    IwlWrite32(Adapter, HBUS_TARG_PRPH_WDAT, Value);
}

static
BOOLEAN
IwlGrabNicAccess(
    _In_ PIWL_ADAPTER Adapter)
{
    IwlSetBits(Adapter, CSR_GP_CNTRL, CSR_GP_CNTRL_REG_FLAG_MAC_ACCESS_REQ);
    if (IwlPollBits(Adapter, CSR_GP_CNTRL,
                    CSR_GP_CNTRL_REG_FLAG_MAC_CLOCK_READY,
                    CSR_GP_CNTRL_REG_FLAG_MAC_CLOCK_READY | CSR_GP_CNTRL_REG_FLAG_GOING_TO_SLEEP,
                    15000))
    {
        return TRUE;
    }

    DPRINT1("IWLAX: NIC access timed out, GP_CNTRL 0x%08lx\n", IwlRead32(Adapter, CSR_GP_CNTRL));
    IwlClearBits(Adapter, CSR_GP_CNTRL, CSR_GP_CNTRL_REG_FLAG_MAC_ACCESS_REQ);
    return FALSE;
}

static
VOID
IwlReleaseNicAccess(
    _In_ PIWL_ADAPTER Adapter)
{
    IwlClearBits(Adapter, CSR_GP_CNTRL, CSR_GP_CNTRL_REG_FLAG_MAC_ACCESS_REQ);
}

static
NTSTATUS
IwlWritePrph(
    _In_ PIWL_ADAPTER Adapter,
    _In_ ULONG Address,
    _In_ ULONG Value)
{
    if (!IwlGrabNicAccess(Adapter))
        return STATUS_IO_TIMEOUT;
    IwlWritePrphNoGrab(Adapter, Address, Value);
    IwlReleaseNicAccess(Adapter);
    return STATUS_SUCCESS;
}

static
NTSTATUS
IwlUpdatePrph(
    _In_ PIWL_ADAPTER Adapter,
    _In_ ULONG Address,
    _In_ ULONG Set,
    _In_ ULONG Clear)
{
    ULONG Value;

    ASSERT((Set & Clear) == 0);

    if (!IwlGrabNicAccess(Adapter))
        return STATUS_IO_TIMEOUT;
    Value = IwlReadPrphNoGrab(Adapter, Address);
    IwlWritePrphNoGrab(Adapter, Address, (Value & ~Clear) | Set);
    IwlReleaseNicAccess(Adapter);
    return STATUS_SUCCESS;
}

NTSTATUS
IwlAllocateDma(
    _In_ PIWL_ADAPTER Adapter,
    _In_ ULONG Length,
    _Out_ PIWL_DMA Dma)
{
    PVOID Va = NULL;
    NDIS_PHYSICAL_ADDRESS Pa;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(Length != 0);

    RtlZeroMemory(Dma, sizeof(*Dma));
    Pa.QuadPart = 0;
    NdisMAllocateSharedMemory(Adapter->MiniportAdapterHandle, Length, FALSE, &Va, &Pa);
    if (Va == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;

    if ((Pa.QuadPart >> 32) != ((Pa.QuadPart + Length - 1) >> 32))
    {
        NdisMFreeSharedMemory(Adapter->MiniportAdapterHandle, Length, FALSE, Va, Pa);
        DPRINT1("IWLAX: DMA block of %lu bytes crosses a 4 GB boundary\n", Length);
        return STATUS_INSUFFICIENT_RESOURCES;
    }

    RtlZeroMemory(Va, Length);
    Dma->Va = Va;
    Dma->Pa = Pa;
    Dma->Length = Length;
    return STATUS_SUCCESS;
}

VOID
IwlFreeDma(
    _In_ PIWL_ADAPTER Adapter,
    _Inout_ PIWL_DMA Dma)
{
    if (Dma->Va != NULL)
        NdisMFreeSharedMemory(Adapter->MiniportAdapterHandle, Dma->Length, FALSE, Dma->Va, Dma->Pa);
    RtlZeroMemory(Dma, sizeof(*Dma));
}

static
NTSTATUS
IwlSetHwReady(
    _In_ PIWL_ADAPTER Adapter)
{
    IwlSetBits(Adapter, CSR_HW_IF_CONFIG_REG, CSR_HW_IF_CONFIG_REG_PCI_OWN_SET);
    if (!IwlPollBits(Adapter, CSR_HW_IF_CONFIG_REG,
                     CSR_HW_IF_CONFIG_REG_PCI_OWN_SET,
                     CSR_HW_IF_CONFIG_REG_PCI_OWN_SET,
                     50))
    {
        return STATUS_DEVICE_NOT_READY;
    }

    IwlSetBits(Adapter, CSR_MBOX_SET_REG, CSR_MBOX_SET_REG_OS_ALIVE);
    return STATUS_SUCCESS;
}

static
NTSTATUS
IwlPrepareCardHw(
    _In_ PIWL_ADAPTER Adapter)
{
    ULONG Iteration;
    ULONG Waited;

    if (NT_SUCCESS(IwlSetHwReady(Adapter)))
        return STATUS_SUCCESS;

    IwlSetBits(Adapter, CSR_DBG_LINK_PWR_MGMT_REG, CSR_RESET_LINK_PWR_MGMT_DISABLED);
    IwlSleepMs(2);

    for (Iteration = 0; Iteration < 10; Iteration++)
    {
        IwlSetBits(Adapter, CSR_HW_IF_CONFIG_REG, CSR_HW_IF_CONFIG_REG_WAKE_ME);
        for (Waited = 0; Waited < 150; Waited++)
        {
            if (NT_SUCCESS(IwlSetHwReady(Adapter)))
                return STATUS_SUCCESS;
            IwlSleepMs(1);
        }
        IwlSleepMs(25);
    }

    DPRINT1("IWLAX: the device did not hand ownership to the host, HW_IF_CONFIG 0x%08lx\n",
            IwlRead32(Adapter, CSR_HW_IF_CONFIG_REG));
    return STATUS_DEVICE_NOT_READY;
}

static
NTSTATUS
IwlSwReset(
    _In_ PIWL_ADAPTER Adapter,
    _In_ BOOLEAN RetakeOwnership)
{
    IwlSetBits(Adapter, CSR_RESET, CSR_RESET_REG_FLAG_SW_RESET);
    IwlSleepMs(6);
    return RetakeOwnership ? IwlPrepareCardHw(Adapter) : STATUS_SUCCESS;
}

static
NTSTATUS
IwlActivateNic(
    _In_ PIWL_ADAPTER Adapter)
{
    IwlSetBits(Adapter, CSR_GP_CNTRL, CSR_GP_CNTRL_REG_FLAG_INIT_DONE);
    if (!IwlPollBits(Adapter, CSR_GP_CNTRL,
                     CSR_GP_CNTRL_REG_FLAG_MAC_CLOCK_READY,
                     CSR_GP_CNTRL_REG_FLAG_MAC_CLOCK_READY,
                     25000))
    {
        DPRINT1("IWLAX: the MAC clock did not become ready, GP_CNTRL 0x%08lx\n",
                IwlRead32(Adapter, CSR_GP_CNTRL));
        return STATUS_IO_TIMEOUT;
    }
    return STATUS_SUCCESS;
}

static
NTSTATUS
IwlApmInit(
    _In_ PIWL_ADAPTER Adapter)
{
    NTSTATUS Status;

    IwlSetBits(Adapter, CSR_GIO_CHICKEN_BITS, CSR_GIO_CHICKEN_BITS_REG_BIT_L1A_NO_L0S_RX);
    IwlSetBits(Adapter, CSR_DBG_HPET_MEM_REG, CSR_DBG_HPET_MEM_REG_VAL);
    IwlSetBits(Adapter, CSR_HW_IF_CONFIG_REG, CSR_HW_IF_CONFIG_REG_HAP_WAKE);
    IwlSetBits(Adapter, CSR_GIO_REG, CSR_GIO_REG_VAL_L0S_DISABLED);

    Status = IwlActivateNic(Adapter);
    if (NT_SUCCESS(Status))
        Adapter->DeviceEnabled = TRUE;
    return Status;
}

static
VOID
IwlApmStop(
    _In_ PIWL_ADAPTER Adapter)
{
    Adapter->DeviceEnabled = FALSE;
    IwlSetBits(Adapter, CSR_RESET, CSR_RESET_REG_FLAG_STOP_MASTER);
    if (!IwlPollBits(Adapter, CSR_RESET,
                     CSR_RESET_REG_FLAG_MASTER_DISABLED,
                     CSR_RESET_REG_FLAG_MASTER_DISABLED,
                     100))
    {
        DPRINT1("IWLAX: bus master disable timed out\n");
    }
    IwlSwReset(Adapter, FALSE);
    IwlClearBits(Adapter, CSR_GP_CNTRL, CSR_GP_CNTRL_REG_FLAG_INIT_DONE);
}

static
VOID
IwlWrite8(
    _In_ PIWL_ADAPTER Adapter,
    _In_ ULONG Offset,
    _In_ UCHAR Value)
{
    ASSERT(Adapter->Regs != NULL);
    ASSERT(Offset < Adapter->RegsLength);

    WRITE_REGISTER_UCHAR((volatile UCHAR *)(Adapter->Regs + Offset), Value);
}

static
VOID
IwlWriteMsixMasks(
    _In_ PIWL_ADAPTER Adapter,
    _In_ ULONG Mask)
{
    ULONG FhMask = 0;
    ULONG HwMask = 0;

    ASSERT(Adapter->MsixMode);

    if (Mask == CSR_INI_SET_MASK)
    {
        FhMask = MSIX_FH_INT_CAUSES_Q0 | MSIX_FH_INT_CAUSES_NON_RX;
        HwMask = MSIX_HW_INT_CAUSES_ALL;
    }
    else
    {
        if (Mask & CSR_INT_BIT_FH_RX)
            FhMask |= MSIX_FH_INT_CAUSES_Q0 | MSIX_FH_INT_CAUSES_NON_RX;
        if (Mask & CSR_INT_BIT_ALIVE)
            HwMask |= MSIX_HW_INT_CAUSES_REG_ALIVE;
        if (Mask & CSR_INT_BIT_RF_KILL)
            HwMask |= MSIX_HW_INT_CAUSES_REG_RF_KILL;
    }

    IwlWrite32(Adapter, CSR_MSIX_FH_INT_MASK_AD, ~FhMask);
    IwlWrite32(Adapter, CSR_MSIX_HW_INT_MASK_AD, ~HwMask);
}

static
VOID
IwlDisableInterrupts(
    _In_ PIWL_ADAPTER Adapter)
{
    Adapter->InterruptMask = 0;
    if (Adapter->MsixMode)
    {
        IwlWriteMsixMasks(Adapter, 0);
        IwlWrite32(Adapter, CSR_MSIX_FH_INT_CAUSES_AD, 0xFFFFFFFF);
        IwlWrite32(Adapter, CSR_MSIX_HW_INT_CAUSES_AD, 0xFFFFFFFF);
    }
    else
    {
        IwlWrite32(Adapter, CSR_INT_MASK, 0);
    }
    IwlWrite32(Adapter, CSR_INT, 0xFFFFFFFF);
    IwlWrite32(Adapter, CSR_FH_INT_STATUS, 0xFFFFFFFF);
}

static
VOID
IwlSetInterruptMask(
    _In_ PIWL_ADAPTER Adapter,
    _In_ ULONG Mask)
{
    Adapter->InterruptMask = Mask;
    if (Adapter->MsixMode)
        IwlWriteMsixMasks(Adapter, Mask);
    else
        IwlWrite32(Adapter, CSR_INT_MASK, Mask);
}

static
NTSTATUS
IwlConfigureInterruptMode(
    _In_ PIWL_ADAPTER Adapter)
{
    static const UCHAR FhCauses[] = { 16, 17, 19, 21 };
    static const UCHAR HwCauses[] = { 0, 1, 2, 3, 6, 7, 8, 25, 26, 27, 29, 30 };
    ULONG Index;
    NTSTATUS Status;

    ASSERT(Adapter->DeviceEnabled);

    if (!Adapter->MsixMode)
        return IwlWritePrph(Adapter, UREG_CHICK, UREG_CHICK_MSI_ENABLE);

    Status = IwlWritePrph(Adapter, UREG_CHICK, UREG_CHICK_MSIX_ENABLE);
    if (!NT_SUCCESS(Status))
        return Status;

    IwlWrite8(Adapter, CSR_MSIX_RX_IVAR(0), MSIX_NON_AUTO_CLEAR_CAUSE);
    for (Index = 0; Index < RTL_NUMBER_OF(FhCauses); Index++)
        IwlWrite8(Adapter, CSR_MSIX_IVAR(FhCauses[Index] - MSIX_FH_IVAR_BASE), MSIX_NON_AUTO_CLEAR_CAUSE);
    for (Index = 0; Index < RTL_NUMBER_OF(HwCauses); Index++)
        IwlWrite8(Adapter, CSR_MSIX_IVAR(HwCauses[Index] + MSIX_HW_IVAR_BASE), MSIX_NON_AUTO_CLEAR_CAUSE);
    return STATUS_SUCCESS;
}

static
BOOLEAN
IwlRfKillAsserted(
    _In_ PIWL_ADAPTER Adapter)
{
    return (IwlRead32(Adapter, CSR_GP_CNTRL) & CSR_GP_CNTRL_REG_FLAG_HW_RF_KILL_SW) == 0;
}

static
NTSTATUS
IwlClearPersistence(
    _In_ PIWL_ADAPTER Adapter)
{
    ULONG Hpm;

    Hpm = IwlReadPrphNoGrab(Adapter, HPM_DEBUG);
    if ((Hpm & ~0xFUL) == 0xA5A5A5A0 || (Hpm & ~0xFUL) == 0x5A5A5A50 || !(Hpm & HPM_DEBUG_PERSISTENCE_BIT))
        return STATUS_SUCCESS;

    if (IwlReadPrphNoGrab(Adapter, PREG_PRPH_WPROT_22000) & PREG_WFPM_ACCESS)
    {
        DPRINT1("IWLAX: the persistence bit is write protected\n");
        return STATUS_ACCESS_DENIED;
    }

    IwlWritePrphNoGrab(Adapter, HPM_DEBUG, Hpm & ~HPM_DEBUG_PERSISTENCE_BIT);
    return STATUS_SUCCESS;
}

static
NTSTATUS
IwlForcePowerGating(
    _In_ PIWL_ADAPTER Adapter)
{
    NTSTATUS Status;

    Status = IwlActivateNic(Adapter);
    if (!NT_SUCCESS(Status))
        return Status;

    Status = IwlUpdatePrph(Adapter, HPM_HIPM_GEN_CFG, HPM_HIPM_GEN_CFG_CR_FORCE_ACTIVE, 0);
    if (!NT_SUCCESS(Status))
        return Status;
    KeStallExecutionProcessor(20);
    Status = IwlUpdatePrph(Adapter, HPM_HIPM_GEN_CFG,
                           HPM_HIPM_GEN_CFG_CR_PG_EN | HPM_HIPM_GEN_CFG_CR_SLP_EN, 0);
    if (!NT_SUCCESS(Status))
        return Status;
    KeStallExecutionProcessor(20);
    Status = IwlUpdatePrph(Adapter, HPM_HIPM_GEN_CFG, 0, HPM_HIPM_GEN_CFG_CR_FORCE_ACTIVE);
    if (!NT_SUCCESS(Status))
        return Status;

    return IwlSwReset(Adapter, TRUE);
}

NTSTATUS
IwlTransStartHardware(
    _In_ PIWL_ADAPTER Adapter)
{
    NTSTATUS Status;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);

    Status = IwlPrepareCardHw(Adapter);
    if (NT_SUCCESS(Status))
        Status = IwlClearPersistence(Adapter);
    if (NT_SUCCESS(Status))
        Status = IwlSwReset(Adapter, TRUE);
    if (NT_SUCCESS(Status))
        Status = IwlForcePowerGating(Adapter);
    if (NT_SUCCESS(Status))
        Status = IwlApmInit(Adapter);
    if (NT_SUCCESS(Status))
        Status = IwlConfigureInterruptMode(Adapter);
    if (!NT_SUCCESS(Status))
        return Status;

    IwlSetInterruptMask(Adapter, CSR_INT_BIT_RF_KILL);
    DPRINT1("IWLAX: hardware started, RF kill %s\n", IwlRfKillAsserted(Adapter) ? "asserted" : "clear");
    return STATUS_SUCCESS;
}

static
VOID
IwlRxFreeRings(
    _In_ PIWL_ADAPTER Adapter)
{
    ULONG Index;

    for (Index = 0; Index < RTL_NUMBER_OF(Adapter->RxBuffers); Index++)
        IwlFreeDma(Adapter, &Adapter->RxBuffers[Index]);
    IwlFreeDma(Adapter, &Adapter->RxFree);
    IwlFreeDma(Adapter, &Adapter->RxUsed);
    IwlFreeDma(Adapter, &Adapter->RxStatus);
}

static
VOID
IwlRxPost(
    _In_ PIWL_ADAPTER Adapter,
    _In_ ULONG Vid)
{
    PULONGLONG FreeRing = Adapter->RxFree.Va;
    PIWL_DMA Buffer;

    ASSERT(Vid >= 1 && Vid < IWL_RX_QUEUE_SIZE);
    Buffer = &Adapter->RxBuffers[Vid - 1];
    ASSERT((Buffer->Pa.QuadPart & (IWL_RX_BUFFER_SIZE - 1)) == 0);

    FreeRing[Adapter->RxWrite] = (ULONGLONG)Buffer->Pa.QuadPart | Vid;
    Adapter->RxWrite = (Adapter->RxWrite + 1) & (IWL_RX_QUEUE_SIZE - 1);
}

static
NTSTATUS
IwlRxInit(
    _In_ PIWL_ADAPTER Adapter)
{
    NTSTATUS Status;
    ULONG Index;

    Status = IwlAllocateDma(Adapter, IWL_RX_QUEUE_SIZE * sizeof(ULONGLONG), &Adapter->RxFree);
    if (NT_SUCCESS(Status))
        Status = IwlAllocateDma(Adapter, IWL_RX_QUEUE_SIZE * sizeof(ULONG), &Adapter->RxUsed);
    if (NT_SUCCESS(Status))
        Status = IwlAllocateDma(Adapter, sizeof(IWL_RB_STATUS), &Adapter->RxStatus);
    for (Index = 0; NT_SUCCESS(Status) && Index < IWL_RX_QUEUE_SIZE - 1; Index++)
    {
        Status = IwlAllocateDma(Adapter, IWL_RX_BUFFER_SIZE, &Adapter->RxBuffers[Index]);
        if (NT_SUCCESS(Status) && (Adapter->RxBuffers[Index].Pa.QuadPart & (IWL_RX_BUFFER_SIZE - 1)))
        {
            DPRINT1("IWLAX: receive buffer at 0x%I64x is not 4 KB aligned\n",
                    Adapter->RxBuffers[Index].Pa.QuadPart);
            Status = STATUS_DATATYPE_MISALIGNMENT;
        }
    }
    if (!NT_SUCCESS(Status))
    {
        IwlRxFreeRings(Adapter);
        return Status;
    }

    Adapter->RxRead = 0;
    Adapter->RxWrite = 0;
    for (Index = 1; Index < IWL_RX_QUEUE_SIZE; Index++)
        IwlRxPost(Adapter, Index);
    ASSERT(Adapter->RxWrite == IWL_RX_QUEUE_SIZE - 1);

    IwlWrite32(Adapter, CSR_INT_COALESCING, 0x40);
    return STATUS_SUCCESS;
}

static
VOID
IwlTxFreeRings(
    _In_ PIWL_ADAPTER Adapter)
{
    ULONG Index;

    ASSERT(!Adapter->TxEnabled);

    IwlFreeDma(Adapter, &Adapter->CmdTfds);
    IwlFreeDma(Adapter, &Adapter->CmdFirstTbs);
    IwlFreeDma(Adapter, &Adapter->CmdBuffers);
    IwlFreeDma(Adapter, &Adapter->DataTfds);
    IwlFreeDma(Adapter, &Adapter->DataByteCounts);
    IwlFreeDma(Adapter, &Adapter->DataFirstTbs);
    for (Index = 0; Index < RTL_NUMBER_OF(Adapter->DataBuffers); Index++)
        IwlFreeDma(Adapter, &Adapter->DataBuffers[Index]);
}

static
NTSTATUS
IwlTxInit(
    _In_ PIWL_ADAPTER Adapter)
{
    NTSTATUS Status;
    ULONG Index;

    Status = IwlAllocateDma(Adapter, IWL_CMD_QUEUE_SIZE * sizeof(IWL_TFH_TFD), &Adapter->CmdTfds);
    if (NT_SUCCESS(Status))
        Status = IwlAllocateDma(Adapter, IWL_CMD_QUEUE_SIZE * IWL_FIRST_TB_STRIDE, &Adapter->CmdFirstTbs);
    if (NT_SUCCESS(Status))
        Status = IwlAllocateDma(Adapter, IWL_CMD_QUEUE_SIZE * IWL_CMD_BUFFER_SIZE, &Adapter->CmdBuffers);
    if (NT_SUCCESS(Status))
        Status = IwlAllocateDma(Adapter, IWL_DATA_QUEUE_SIZE * sizeof(IWL_TFH_TFD), &Adapter->DataTfds);
    if (NT_SUCCESS(Status))
        Status = IwlAllocateDma(Adapter, IWL_TFD_QUEUE_BC_SIZE * sizeof(USHORT), &Adapter->DataByteCounts);
    if (NT_SUCCESS(Status))
        Status = IwlAllocateDma(Adapter, IWL_DATA_QUEUE_SIZE * IWL_FIRST_TB_STRIDE, &Adapter->DataFirstTbs);
    for (Index = 0; NT_SUCCESS(Status) && Index < IWL_DATA_QUEUE_SIZE; Index++)
        Status = IwlAllocateDma(Adapter, IWL_TX_SLOT_SIZE, &Adapter->DataBuffers[Index]);
    if (NT_SUCCESS(Status) && ((Adapter->DataTfds.Pa.QuadPart & 0xFF) || (Adapter->DataByteCounts.Pa.QuadPart & 0x3F)))
        Status = STATUS_DATATYPE_MISALIGNMENT;
    if (!NT_SUCCESS(Status))
    {
        IwlTxFreeRings(Adapter);
        return Status;
    }

    Adapter->CmdWritePtr = 0;
    Adapter->CmdReadPtr = 0;
    Adapter->CmdPending = FALSE;
    return STATUS_SUCCESS;
}

static
VOID
IwlFreeFirmwareDma(
    _In_ PIWL_ADAPTER Adapter)
{
    ULONG Index;

    for (Index = 0; Index < Adapter->SectionDmaCount; Index++)
        IwlFreeDma(Adapter, &Adapter->SectionDma[Index]);
    Adapter->SectionDmaCount = 0;
    IwlFreeDma(Adapter, &Adapter->ContextInfo);
}

static
ULONG
IwlCountSections(
    _In_ PIWL_FIRMWARE Firmware,
    _In_ ULONG Start)
{
    ULONG Count = 0;

    while (Start < Firmware->SectionCount &&
           Firmware->Sections[Start].Offset != IWL_CPU1_CPU2_SEPARATOR_SECTION &&
           Firmware->Sections[Start].Offset != IWL_PAGING_SEPARATOR_SECTION)
    {
        Start++;
        Count++;
    }
    return Count;
}

static
NTSTATUS
IwlCopySection(
    _In_ PIWL_ADAPTER Adapter,
    _In_ ULONG SectionIndex,
    _Out_ PULONGLONG Address)
{
    PIWL_FW_SECTION Section = &Adapter->Firmware.Sections[SectionIndex];
    PIWL_DMA Dma;
    NTSTATUS Status;

    if (Section->Length == 0)
        return STATUS_INVALID_IMAGE_FORMAT;

    ASSERT(Adapter->SectionDmaCount < RTL_NUMBER_OF(Adapter->SectionDma));
    Dma = &Adapter->SectionDma[Adapter->SectionDmaCount];
    Status = IwlAllocateDma(Adapter, Section->Length, Dma);
    if (!NT_SUCCESS(Status))
        return Status;

    RtlCopyMemory(Dma->Va, Section->Data, Section->Length);
    Adapter->SectionDmaCount++;
    *Address = (ULONGLONG)Dma->Pa.QuadPart;
    return STATUS_SUCCESS;
}

static
NTSTATUS
IwlContextInfoInit(
    _In_ PIWL_ADAPTER Adapter)
{
    PIWL_FIRMWARE Firmware = &Adapter->Firmware;
    PIWL_CONTEXT_INFO Info;
    ULONG LmacCount, UmacCount, PagingCount;
    ULONG Sep2;
    ULONG Index;
    NTSTATUS Status;

    LmacCount = IwlCountSections(Firmware, 0);
    if (LmacCount == 0 || LmacCount >= Firmware->SectionCount ||
        Firmware->Sections[LmacCount].Offset != IWL_CPU1_CPU2_SEPARATOR_SECTION)
    {
        return STATUS_INVALID_IMAGE_FORMAT;
    }

    UmacCount = IwlCountSections(Firmware, LmacCount + 1);
    Sep2 = LmacCount + 1 + UmacCount;
    if (Sep2 == Firmware->SectionCount)
    {
        PagingCount = 0;
    }
    else
    {
        if (Sep2 >= Firmware->SectionCount ||
            Firmware->Sections[Sep2].Offset != IWL_PAGING_SEPARATOR_SECTION)
        {
            return STATUS_INVALID_IMAGE_FORMAT;
        }
        PagingCount = IwlCountSections(Firmware, Sep2 + 1);
        if (Sep2 + 1 + PagingCount != Firmware->SectionCount)
            return STATUS_INVALID_IMAGE_FORMAT;
    }

    DPRINT1("IWLAX: firmware sections: %lu LMAC, %lu UMAC, %lu paging\n", LmacCount, UmacCount, PagingCount);
    if (UmacCount == 0 ||
        LmacCount > IWL_MAX_DRAM_ENTRY || UmacCount > IWL_MAX_DRAM_ENTRY || PagingCount > IWL_MAX_DRAM_ENTRY)
    {
        return STATUS_INVALID_IMAGE_FORMAT;
    }

    Status = IwlAllocateDma(Adapter, sizeof(IWL_CONTEXT_INFO), &Adapter->ContextInfo);
    if (!NT_SUCCESS(Status))
        return Status;
    Info = Adapter->ContextInfo.Va;

    Info->Version = 0;
    Info->MacId = (USHORT)Adapter->HwRev;
    Info->Size = sizeof(IWL_CONTEXT_INFO) / sizeof(ULONG);
    Info->ControlFlags = IWL_CTXT_INFO_TFD_FORMAT_LONG |
                         (IWL_RX_QUEUE_CB_SIZE << IWL_CTXT_INFO_RB_CB_SIZE_SHIFT) |
                         (IWL_CTXT_INFO_RB_SIZE_4K << IWL_CTXT_INFO_RB_SIZE_SHIFT);
    Info->FreeRbdAddress = (ULONGLONG)Adapter->RxFree.Pa.QuadPart;
    Info->UsedRbdAddress = (ULONGLONG)Adapter->RxUsed.Pa.QuadPart;
    Info->StatusWritePointer = (ULONGLONG)Adapter->RxStatus.Pa.QuadPart;
    Info->CommandQueueAddress = (ULONGLONG)Adapter->CmdTfds.Pa.QuadPart;
    Info->CommandQueueSize = IWL_CMD_QUEUE_CB_SIZE;

    for (Index = 0; NT_SUCCESS(Status) && Index < LmacCount; Index++)
        Status = IwlCopySection(Adapter, Index, &Info->LmacImage[Index]);
    for (Index = 0; NT_SUCCESS(Status) && Index < UmacCount; Index++)
        Status = IwlCopySection(Adapter, LmacCount + 1 + Index, &Info->UmacImage[Index]);
    for (Index = 0; NT_SUCCESS(Status) && Index < PagingCount; Index++)
        Status = IwlCopySection(Adapter, LmacCount + UmacCount + 2 + Index, &Info->VirtualImage[Index]);

    return Status;
}

NTSTATUS
IwlTransStartFirmware(
    _In_ PIWL_ADAPTER Adapter)
{
    NTSTATUS Status;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(!Adapter->FirmwareStarted);

    Status = IwlPrepareCardHw(Adapter);
    if (!NT_SUCCESS(Status))
        return Status;

    IwlSetInterruptMask(Adapter, CSR_INT_BIT_RF_KILL);
    IwlWrite32(Adapter, CSR_INT, 0xFFFFFFFF);
    IwlDisableInterrupts(Adapter);
    if (IwlRfKillAsserted(Adapter))
        DPRINT1("IWLAX: RF kill is asserted, starting the firmware anyway\n");

    IwlWrite32(Adapter, CSR_UCODE_DRV_GP1_CLR, CSR_UCODE_SW_BIT_RFKILL);
    IwlWrite32(Adapter, CSR_UCODE_DRV_GP1_CLR, CSR_UCODE_DRV_GP1_BIT_CMD_BLOCKED);
    IwlWrite32(Adapter, CSR_INT, 0xFFFFFFFF);

    Status = IwlApmInit(Adapter);
    if (NT_SUCCESS(Status))
        Status = IwlRxInit(Adapter);
    if (NT_SUCCESS(Status))
        Status = IwlTxInit(Adapter);
    if (!NT_SUCCESS(Status))
        return Status;
    IwlSetBits(Adapter, CSR_MAC_SHADOW_REG_CTRL, 0x800FFFFF);

    Status = IwlContextInfoInit(Adapter);
    if (!NT_SUCCESS(Status))
        return Status;

    KeMemoryBarrier();
    IwlSetInterruptMask(Adapter, CSR_INT_BIT_ALIVE | CSR_INT_BIT_FH_RX);
    IwlWrite32(Adapter, CSR_CTXT_INFO_BA, Adapter->ContextInfo.Pa.LowPart);
    IwlWrite32(Adapter, CSR_CTXT_INFO_BA + 4, (ULONG)Adapter->ContextInfo.Pa.HighPart);

    Status = IwlWritePrph(Adapter, HPM_MAC_LTR_CSR, HPM_MAC_LTR_ENABLE_ALL);
    if (NT_SUCCESS(Status))
        Status = IwlWritePrph(Adapter, HPM_UMAC_LTR, IWL_LTR_250_USEC);
    if (NT_SUCCESS(Status))
        Status = IwlWritePrph(Adapter, UREG_CPU_INIT_RUN, 1);
    if (!NT_SUCCESS(Status))
        return Status;

    Adapter->FirmwareStarted = TRUE;
    return STATUS_SUCCESS;
}

VOID
IwlTransFirmwareAlive(
    _In_ PIWL_ADAPTER Adapter)
{
    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(Adapter->FirmwareStarted);

    IwlSetInterruptMask(Adapter, CSR_INI_SET_MASK);
    if (IwlRfKillAsserted(Adapter))
        DPRINT1("IWLAX: RF kill is asserted after ALIVE\n");
}

VOID
IwlTransStopDevice(
    _In_ PIWL_ADAPTER Adapter)
{
    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);

    if (Adapter->Regs == NULL)
        return;

    IwlDisableInterrupts(Adapter);
    if (Adapter->InterruptHandle != NULL)
        KeFlushQueuedDpcs();

    if (Adapter->DeviceEnabled)
        IwlApmStop(Adapter);
    IwlSwReset(Adapter, TRUE);
    IwlDisableInterrupts(Adapter);
    Adapter->FirmwareStarted = FALSE;

    IwlFreeFirmwareDma(Adapter);
    IwlRxFreeRings(Adapter);
    IwlTxFreeRings(Adapter);
}

static
VOID
IwlCompleteNotification(
    _In_ PIWL_ADAPTER Adapter,
    _In_ PIWL_NOTIFICATION_WAIT Wait,
    _In_ PIWL_RX_PACKET Packet,
    _In_ ULONG PayloadLength)
{
    KeAcquireSpinLockAtDpcLevel(&Adapter->NotifyLock);
    if (Wait->Armed && !Wait->Received &&
        Wait->Group == Packet->Header.Group && Wait->Command == Packet->Header.Command)
    {
        Wait->Length = min(PayloadLength, (ULONG)sizeof(Wait->Data));
        RtlCopyMemory(Wait->Data, Packet->Data, Wait->Length);
        Wait->Received = TRUE;
        KeSetEvent(&Wait->Event, IO_NETWORK_INCREMENT, FALSE);
    }
    KeReleaseSpinLockFromDpcLevel(&Adapter->NotifyLock);
}

static
VOID
IwlCompleteCommand(
    _In_ PIWL_ADAPTER Adapter,
    _In_ PIWL_RX_PACKET Packet,
    _In_ ULONG PayloadLength)
{
    USHORT Sequence = Packet->Header.Sequence;

    if (SEQ_TO_QUEUE(Sequence) != IWL_CMD_QUEUE_ID)
        return;

    KeAcquireSpinLockAtDpcLevel(&Adapter->CmdLock);
    if (Adapter->CmdPending && Sequence == Adapter->CmdPendingSequence)
    {
        Adapter->CmdResponseLength = min(PayloadLength, (ULONG)sizeof(Adapter->CmdResponse));
        RtlCopyMemory(Adapter->CmdResponse, Packet->Data, Adapter->CmdResponseLength);
        Adapter->CmdReadPtr = (Adapter->CmdReadPtr + 1) & (IWL_TFD_QUEUE_SIZE_MAX - 1);
        Adapter->CmdPending = FALSE;
        KeSetEvent(&Adapter->CmdEvent, IO_NETWORK_INCREMENT, FALSE);
    }
    else
    {
        DPRINT1("IWLAX: unexpected response %02x.%02x seq 0x%04x\n",
                Packet->Header.Group, Packet->Header.Command, Sequence);
    }
    KeReleaseSpinLockFromDpcLevel(&Adapter->CmdLock);
}

static
VOID
IwlRxHandleBuffer(
    _In_ PIWL_ADAPTER Adapter,
    _In_ PIWL_DMA Buffer)
{
    PUCHAR Base = Buffer->Va;
    ULONG Offset = 0;

    while (Offset + FIELD_OFFSET(IWL_RX_PACKET, Data) <= IWL_RX_BUFFER_SIZE)
    {
        PIWL_RX_PACKET Packet = (PIWL_RX_PACKET)(Base + Offset);
        ULONG LengthAndFlags = Packet->LengthAndFlags;
        ULONG Length;
        ULONG PayloadLength;

        if (LengthAndFlags == FH_RSCSR_FRAME_INVALID)
            break;

        Length = LengthAndFlags & FH_RSCSR_FRAME_SIZE_MSK;
        if (Length < sizeof(IWL_CMD_HEADER))
            break;
        if (Offset + sizeof(ULONG) + Length > IWL_RX_BUFFER_SIZE)
        {
            DPRINT1("IWLAX: malformed receive packet, length 0x%08lx at offset %lu\n", LengthAndFlags, Offset);
            break;
        }
        PayloadLength = Length - sizeof(IWL_CMD_HEADER);

        IwlCompleteNotification(Adapter, &Adapter->AliveWait, Packet, PayloadLength);
        IwlCompleteNotification(Adapter, &Adapter->InitCompleteWait, Packet, PayloadLength);
        IwlCompleteNotification(Adapter, &Adapter->SessionWait, Packet, PayloadLength);
        if (!(Packet->Header.Sequence & SEQ_RX_FRAME) &&
            !((Packet->Header.Group == IWL_LEGACY_GROUP || Packet->Header.Group == IWL_LONG_GROUP) &&
              (Packet->Header.Command == IWL_REPLY_RX_MPDU_CMD || Packet->Header.Command == IWL_TX_CMD)))
        {
            IwlCompleteCommand(Adapter, Packet, PayloadLength);
        }
        IwlMvmRxNotification(Adapter, Packet, PayloadLength);

        Offset += ALIGN_UP_BY(sizeof(ULONG) + Length, FH_RSCSR_FRAME_ALIGN);
    }
}

static
VOID
IwlRxProcess(
    _In_ PIWL_ADAPTER Adapter)
{
    PIWL_RB_STATUS RbStatus = Adapter->RxStatus.Va;
    volatile ULONG *UsedRing = Adapter->RxUsed.Va;
    ULONG Closed;
    BOOLEAN Restocked = FALSE;

    if (RbStatus == NULL)
        return;

    Closed = *(volatile USHORT *)&RbStatus->ClosedRbNumber & 0xFFF & (IWL_RX_QUEUE_SIZE - 1);
    KeMemoryBarrier();

    while (Adapter->RxRead != Closed)
    {
        ULONG Vid = UsedRing[Adapter->RxRead] & 0xFFF;

        if (Vid == 0 || Vid >= IWL_RX_QUEUE_SIZE || Adapter->RxBuffers[Vid - 1].Va == NULL)
        {
            DPRINT1("IWLAX: the device returned receive buffer %lu at %lu\n", Vid, Adapter->RxRead);
            InterlockedOr(&Adapter->ErrorCauses, CSR_INT_BIT_HW_ERR);
            break;
        }

        IwlRxHandleBuffer(Adapter, &Adapter->RxBuffers[Vid - 1]);
        IwlRxPost(Adapter, Vid);
        Restocked = TRUE;
        Adapter->RxRead = (Adapter->RxRead + 1) & (IWL_RX_QUEUE_SIZE - 1);
    }

    if (Restocked)
    {
        KeMemoryBarrier();
        IwlWrite32(Adapter, RFH_Q0_FRBDCB_WIDX_TRG, Adapter->RxWrite & ~7UL);
    }
}

static
VOID
IwlFailWaiters(
    _In_ PIWL_ADAPTER Adapter)
{
    KeAcquireSpinLockAtDpcLevel(&Adapter->CmdLock);
    if (Adapter->CmdPending)
    {
        Adapter->CmdFailed = TRUE;
        KeSetEvent(&Adapter->CmdEvent, IO_NETWORK_INCREMENT, FALSE);
    }
    KeReleaseSpinLockFromDpcLevel(&Adapter->CmdLock);

    KeAcquireSpinLockAtDpcLevel(&Adapter->NotifyLock);
    if (Adapter->AliveWait.Armed)
        KeSetEvent(&Adapter->AliveWait.Event, IO_NETWORK_INCREMENT, FALSE);
    if (Adapter->InitCompleteWait.Armed)
        KeSetEvent(&Adapter->InitCompleteWait.Event, IO_NETWORK_INCREMENT, FALSE);
    if (Adapter->SessionWait.Armed)
        KeSetEvent(&Adapter->SessionWait.Event, IO_NETWORK_INCREMENT, FALSE);
    KeReleaseSpinLockFromDpcLevel(&Adapter->NotifyLock);
    KeSetEvent(&Adapter->MlmeEvent, IO_NETWORK_INCREMENT, FALSE);

    KeAcquireSpinLockAtDpcLevel(&Adapter->StateLock);
    if (Adapter->ScanInProgress)
        KeSetEvent(&Adapter->ScanCompleteEvent, IO_NETWORK_INCREMENT, FALSE);
    KeReleaseSpinLockFromDpcLevel(&Adapter->StateLock);
}

static
BOOLEAN
NTAPI
IwlIsr(
    _In_ NDIS_HANDLE MiniportInterruptContext,
    _Out_ PBOOLEAN QueueDefaultInterruptDpc,
    _Out_ PULONG TargetProcessors)
{
    PIWL_ADAPTER Adapter = MiniportInterruptContext;
    ULONG Causes;

    *QueueDefaultInterruptDpc = FALSE;
    *TargetProcessors = 0;

    if (Adapter->MsixMode)
    {
        ULONG FhCauses = IwlRead32(Adapter, CSR_MSIX_FH_INT_CAUSES_AD);
        ULONG HwCauses = IwlRead32(Adapter, CSR_MSIX_HW_INT_CAUSES_AD);

        if ((FhCauses | HwCauses) == 0 || FhCauses == 0xFFFFFFFF)
            return FALSE;

        IwlWrite32(Adapter, CSR_MSIX_FH_INT_CAUSES_AD, FhCauses);
        IwlWrite32(Adapter, CSR_MSIX_HW_INT_CAUSES_AD, HwCauses);
        InterlockedOr(&Adapter->MsixFhCauses, (LONG)FhCauses);
        InterlockedOr(&Adapter->MsixHwCauses, (LONG)HwCauses);
        *QueueDefaultInterruptDpc = TRUE;
        return TRUE;
    }

    Causes = IwlRead32(Adapter, CSR_INT);
    if (Causes == 0 || Causes == 0xFFFFFFFF || (Causes & Adapter->InterruptMask) == 0)
        return FALSE;

    IwlWrite32(Adapter, CSR_INT_MASK, 0);
    *QueueDefaultInterruptDpc = TRUE;
    return TRUE;
}

static
ULONG
IwlTakeMsixCauses(
    _In_ PIWL_ADAPTER Adapter,
    _Out_ PULONG FhCauses)
{
    ULONG Fh = (ULONG)InterlockedExchange(&Adapter->MsixFhCauses, 0);
    ULONG Hw = (ULONG)InterlockedExchange(&Adapter->MsixHwCauses, 0);
    ULONG Causes = 0;

    *FhCauses = Fh;
    if (Fh & MSIX_FH_INT_CAUSES_Q0)
        Causes |= CSR_INT_BIT_FH_RX;
    if (Fh & MSIX_FH_INT_CAUSES_FH_ERR)
        Causes |= CSR_INT_BIT_HW_ERR;
    if (Hw & MSIX_HW_INT_CAUSES_REG_ALIVE)
        Causes |= CSR_INT_BIT_ALIVE;
    if (Hw & MSIX_HW_INT_CAUSES_REG_WAKEUP)
        Causes |= CSR_INT_BIT_WAKEUP;
    if (Hw & MSIX_HW_INT_CAUSES_REG_RESET_DONE)
        Causes |= CSR_INT_BIT_RESET_DONE;
    if (Hw & MSIX_HW_INT_CAUSES_REG_RF_KILL)
        Causes |= CSR_INT_BIT_RF_KILL;
    if (Hw & MSIX_HW_INT_CAUSES_REG_PERIODIC)
        Causes |= CSR_INT_BIT_RX_PERIODIC;
    if (Hw & MSIX_HW_INT_CAUSES_REG_SW_ERR)
        Causes |= CSR_INT_BIT_SW_ERR;
    if (Hw & (MSIX_HW_INT_CAUSES_REG_HW_ERR | MSIX_HW_INT_CAUSES_REG_TOP_FATAL_ERR))
        Causes |= CSR_INT_BIT_HW_ERR;
    if (Hw & MSIX_HW_INT_CAUSES_REG_FH_TX)
        Causes |= CSR_INT_BIT_FH_TX;
    return Causes;
}

static
VOID
NTAPI
IwlInterruptDpc(
    _In_ NDIS_HANDLE MiniportInterruptContext,
    _In_ PVOID MiniportDpcContext,
    _In_ PVOID ReceiveThrottleParameters,
    _In_ PVOID NdisReserved2)
{
    PIWL_ADAPTER Adapter = MiniportInterruptContext;
    ULONG Causes;
    ULONG FhCauses;

    UNREFERENCED_PARAMETER(MiniportDpcContext);
    UNREFERENCED_PARAMETER(ReceiveThrottleParameters);
    UNREFERENCED_PARAMETER(NdisReserved2);

    if (Adapter->MsixMode)
    {
        Causes = IwlTakeMsixCauses(Adapter, &FhCauses);
    }
    else
    {
        Causes = IwlRead32(Adapter, CSR_INT);
        FhCauses = IwlRead32(Adapter, CSR_FH_INT_STATUS);
        if (Causes == 0xFFFFFFFF)
        {
            DPRINT1("IWLAX: the device stopped responding\n");
            InterlockedOr(&Adapter->ErrorCauses, CSR_INT_BIT_HW_ERR);
            IwlFailWaiters(Adapter);
            return;
        }
        IwlWrite32(Adapter, CSR_INT, Causes);
        IwlWrite32(Adapter, CSR_FH_INT_STATUS, FhCauses);
    }
    InterlockedOr(&Adapter->PendingCauses, (LONG)Causes);

    if (Causes & CSR_INT_BIT_ALIVE)
    {
        KeMemoryBarrier();
        IwlWrite32(Adapter, RFH_Q0_FRBDCB_WIDX_TRG, Adapter->RxWrite & ~7UL);
    }

    if (Causes & (CSR_INT_BIT_SW_ERR | CSR_INT_BIT_HW_ERR))
    {
        DPRINT1("IWLAX: %s error interrupt, CSR_INT 0x%08lx FH 0x%08lx GP_CNTRL 0x%08lx\n",
                (Causes & CSR_INT_BIT_SW_ERR) ? "firmware" : "hardware",
                Causes, FhCauses, IwlRead32(Adapter, CSR_GP_CNTRL));
        InterlockedOr(&Adapter->ErrorCauses, (LONG)(Causes & (CSR_INT_BIT_SW_ERR | CSR_INT_BIT_HW_ERR)));
        IwlFailWaiters(Adapter);
    }
    if (Causes & CSR_INT_BIT_RF_KILL)
        DPRINT1("IWLAX: RF kill is now %s\n", IwlRfKillAsserted(Adapter) ? "asserted" : "clear");
    if (Causes & (CSR_INT_BIT_FH_RX | CSR_INT_BIT_SW_RX | CSR_INT_BIT_RX_PERIODIC | CSR_INT_BIT_ALIVE))
        IwlRxProcess(Adapter);

    if (Adapter->MsixMode)
        IwlWrite32(Adapter, CSR_MSIX_AUTOMASK_ST_AD, 1);
    else if (Adapter->InterruptMask != 0)
        IwlWrite32(Adapter, CSR_INT_MASK, Adapter->InterruptMask);
}

static
VOID
NTAPI
IwlDisableInterrupt(
    _In_ NDIS_HANDLE MiniportInterruptContext)
{
    PIWL_ADAPTER Adapter = MiniportInterruptContext;

    if (Adapter->MsixMode)
        IwlWriteMsixMasks(Adapter, 0);
    else
        IwlWrite32(Adapter, CSR_INT_MASK, 0);
}

static
VOID
NTAPI
IwlEnableInterrupt(
    _In_ NDIS_HANDLE MiniportInterruptContext)
{
    PIWL_ADAPTER Adapter = MiniportInterruptContext;

    if (Adapter->MsixMode)
        IwlWriteMsixMasks(Adapter, Adapter->InterruptMask);
    else
        IwlWrite32(Adapter, CSR_INT_MASK, Adapter->InterruptMask);
}

static
BOOLEAN
NTAPI
IwlMessageIsr(
    _In_ NDIS_HANDLE MiniportInterruptContext,
    _In_ ULONG MessageId,
    _Out_ PBOOLEAN QueueDefaultInterruptDpc,
    _Out_ PULONG TargetProcessors)
{
    UNREFERENCED_PARAMETER(MessageId);
    return IwlIsr(MiniportInterruptContext, QueueDefaultInterruptDpc, TargetProcessors);
}

static
VOID
NTAPI
IwlMessageDpc(
    _In_ NDIS_HANDLE MiniportInterruptContext,
    _In_ ULONG MessageId,
    _In_ PVOID MiniportDpcContext,
    _In_ PVOID ReceiveThrottleParameters,
    _In_ PVOID NdisReserved2)
{
    UNREFERENCED_PARAMETER(MessageId);
    IwlInterruptDpc(MiniportInterruptContext, MiniportDpcContext, ReceiveThrottleParameters, NdisReserved2);
}

static
VOID
NTAPI
IwlDisableMessageInterrupt(
    _In_ NDIS_HANDLE MiniportInterruptContext,
    _In_ ULONG MessageId)
{
    UNREFERENCED_PARAMETER(MessageId);
    IwlDisableInterrupt(MiniportInterruptContext);
}

static
VOID
NTAPI
IwlEnableMessageInterrupt(
    _In_ NDIS_HANDLE MiniportInterruptContext,
    _In_ ULONG MessageId)
{
    UNREFERENCED_PARAMETER(MessageId);
    IwlEnableInterrupt(MiniportInterruptContext);
}

static
BOOLEAN
IwlMsixEnabled(
    _In_ PIWL_ADAPTER Adapter)
{
    UCHAR Config[256];
    ULONG Offset;
    ULONG Guard;

    if (NdisMGetBusData(Adapter->MiniportAdapterHandle, PCI_WHICHSPACE_CONFIG, 0, Config, sizeof(Config)) != sizeof(Config))
        return FALSE;
    if (!(((PPCI_COMMON_CONFIG)Config)->Status & PCI_STATUS_CAPABILITIES_LIST))
        return FALSE;

    Offset = ((PPCI_COMMON_CONFIG)Config)->u.type0.CapabilitiesPtr & 0xFC;
    for (Guard = 0; Offset >= sizeof(PCI_COMMON_HEADER) && Offset <= sizeof(Config) - 4 && Guard < 48; Guard++)
    {
        if (Config[Offset] == PCI_CAPABILITY_ID_MSIX)
            return (*(PUSHORT)&Config[Offset + 2] & IWL_PCI_MSIX_ENABLE) != 0;
        Offset = Config[Offset + 1] & 0xFC;
    }
    return FALSE;
}

NTSTATUS
IwlTransOpen(
    _In_ PIWL_ADAPTER Adapter,
    _In_ PNDIS_RESOURCE_LIST Resources)
{
    NDIS_MINIPORT_INTERRUPT_CHARACTERISTICS Interrupt;
    NDIS_SG_DMA_DESCRIPTION DmaDescription;
    PCM_PARTIAL_RESOURCE_DESCRIPTOR Bar = NULL;
    NDIS_STATUS Status;
    ULONG Index;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);

    for (Index = 0; Resources != NULL && Index < Resources->Count; Index++)
    {
        if (Resources->PartialDescriptors[Index].Type == CmResourceTypeMemory)
        {
            Bar = &Resources->PartialDescriptors[Index];
            break;
        }
    }
    if (Bar == NULL || Bar->u.Memory.Length < CSR_MSIX_IVAR_END)
    {
        DPRINT1("IWLAX: no usable register window\n");
        return STATUS_DEVICE_CONFIGURATION_ERROR;
    }

    Adapter->RegsLength = Bar->u.Memory.Length;
    Status = NdisMMapIoSpace((PVOID *)&Adapter->Regs, Adapter->MiniportAdapterHandle,
                             Bar->u.Memory.Start, Adapter->RegsLength);
    if (Status != NDIS_STATUS_SUCCESS)
    {
        Adapter->Regs = NULL;
        return STATUS_INSUFFICIENT_RESOURCES;
    }

    RtlZeroMemory(&DmaDescription, sizeof(DmaDescription));
    DmaDescription.Header.Type = NDIS_OBJECT_TYPE_SG_DMA_DESCRIPTION;
    DmaDescription.Header.Revision = NDIS_SG_DMA_DESCRIPTION_REVISION_1;
    DmaDescription.Header.Size = NDIS_SIZEOF_SG_DMA_DESCRIPTION_REVISION_1;
    DmaDescription.Flags = NDIS_SG_DMA_64_BIT_ADDRESS;
    DmaDescription.MaximumPhysicalMapping = 0x10000;
    Status = NdisMRegisterScatterGatherDma(Adapter->MiniportAdapterHandle, &DmaDescription, &Adapter->DmaHandle);
    if (Status != NDIS_STATUS_SUCCESS)
    {
        DPRINT1("IWLAX: registering DMA failed 0x%08lx\n", Status);
        Adapter->DmaHandle = NULL;
        return STATUS_INSUFFICIENT_RESOURCES;
    }

    RtlZeroMemory(&Interrupt, sizeof(Interrupt));
    Interrupt.Header.Type = NDIS_OBJECT_TYPE_MINIPORT_INTERRUPT;
    Interrupt.Header.Revision = NDIS_MINIPORT_INTERRUPT_REVISION_1;
    Interrupt.Header.Size = NDIS_SIZEOF_MINIPORT_INTERRUPT_CHARACTERISTICS_REVISION_1;
    Interrupt.InterruptHandler = IwlIsr;
    Interrupt.InterruptDpcHandler = IwlInterruptDpc;
    Interrupt.DisableInterruptHandler = IwlDisableInterrupt;
    Interrupt.EnableInterruptHandler = IwlEnableInterrupt;
    Interrupt.MsiSupported = TRUE;
    Interrupt.MessageInterruptHandler = IwlMessageIsr;
    Interrupt.MessageInterruptDpcHandler = IwlMessageDpc;
    Interrupt.DisableMessageInterruptHandler = IwlDisableMessageInterrupt;
    Interrupt.EnableMessageInterruptHandler = IwlEnableMessageInterrupt;

    IwlDisableInterrupts(Adapter);
    Status = NdisMRegisterInterruptEx(Adapter->MiniportAdapterHandle, Adapter, &Interrupt, &Adapter->InterruptHandle);
    if (Status != NDIS_STATUS_SUCCESS)
    {
        DPRINT1("IWLAX: registering the interrupt failed 0x%08lx\n", Status);
        Adapter->InterruptHandle = NULL;
        return STATUS_UNSUCCESSFUL;
    }
    Adapter->MessageInterrupt = (Interrupt.InterruptType == NDIS_CONNECT_MESSAGE_BASED);
    Adapter->MsixMode = Adapter->MessageInterrupt && IwlMsixEnabled(Adapter);

    Adapter->HwRev = IwlRead32(Adapter, CSR_HW_REV);
    Adapter->HwRfId = IwlRead32(Adapter, CSR_HW_RF_ID);
    DPRINT1("IWLAX: %s interrupt, HW_REV 0x%08lx (type 0x%03lx step %lu), RF_ID 0x%08lx (type 0x%03lx)\n",
            Adapter->MsixMode ? "MSI-X" : Adapter->MessageInterrupt ? "MSI" : "line",
            Adapter->HwRev, CSR_HW_REV_TYPE(Adapter->HwRev), CSR_HW_REV_STEP(Adapter->HwRev),
            Adapter->HwRfId, CSR_HW_RFID_TYPE(Adapter->HwRfId));
    return STATUS_SUCCESS;
}

VOID
IwlTransClose(
    _In_ PIWL_ADAPTER Adapter)
{
    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);

    IwlTransStopDevice(Adapter);
    if (Adapter->InterruptHandle != NULL)
    {
        NdisMDeregisterInterruptEx(Adapter->InterruptHandle);
        Adapter->InterruptHandle = NULL;
    }
    if (Adapter->DmaHandle != NULL)
    {
        NdisMDeregisterScatterGatherDma(Adapter->DmaHandle);
        Adapter->DmaHandle = NULL;
    }
    if (Adapter->Regs != NULL)
    {
        NdisMUnmapIoSpace(Adapter->MiniportAdapterHandle, (PVOID)Adapter->Regs, Adapter->RegsLength);
        Adapter->Regs = NULL;
    }
}

VOID
IwlArmNotification(
    _In_ PIWL_ADAPTER Adapter,
    _Inout_ PIWL_NOTIFICATION_WAIT Wait,
    _In_ UCHAR Group,
    _In_ UCHAR Command)
{
    KIRQL OldIrql;

    KeAcquireSpinLock(&Adapter->NotifyLock, &OldIrql);
    Wait->Group = Group;
    Wait->Command = Command;
    Wait->Received = FALSE;
    Wait->Length = 0;
    KeClearEvent(&Wait->Event);
    Wait->Armed = TRUE;
    KeReleaseSpinLock(&Adapter->NotifyLock, OldIrql);
}

NTSTATUS
IwlWaitNotification(
    _In_ PIWL_ADAPTER Adapter,
    _Inout_ PIWL_NOTIFICATION_WAIT Wait,
    _In_ ULONG TimeoutMs)
{
    LARGE_INTEGER Timeout;
    NTSTATUS Status;
    KIRQL OldIrql;
    BOOLEAN Received;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(Wait->Armed);

    Timeout.QuadPart = -(LONGLONG)TimeoutMs * 10000;
    Status = KeWaitForSingleObject(&Wait->Event, Executive, KernelMode, FALSE, &Timeout);

    KeAcquireSpinLock(&Adapter->NotifyLock, &OldIrql);
    Wait->Armed = FALSE;
    Received = Wait->Received;
    KeReleaseSpinLock(&Adapter->NotifyLock, OldIrql);

    if (Received)
        return STATUS_SUCCESS;
    if (Status == STATUS_TIMEOUT)
        return STATUS_IO_TIMEOUT;
    return STATUS_DEVICE_HARDWARE_ERROR;
}

NTSTATUS
IwlTransSendCommand(
    _In_ PIWL_ADAPTER Adapter,
    _In_ UCHAR Group,
    _In_ UCHAR Command,
    _In_ UCHAR Version,
    _In_reads_bytes_opt_(Length) const VOID *Data,
    _In_ USHORT Length,
    _Out_writes_bytes_opt_(ResponseLength) PVOID Response,
    _In_ ULONG ResponseLength,
    _Out_opt_ PULONG ReturnedLength)
{
    PIWL_TFH_TFD Tfd;
    PUCHAR Buffer;
    PUCHAR FirstTb;
    ULONG Index;
    ULONG HeaderLength;
    ULONG Total;
    ULONG FirstLength;
    ULONGLONG BufferPa;
    USHORT Sequence;
    LARGE_INTEGER Timeout;
    NTSTATUS Status;
    KIRQL OldIrql;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(Data != NULL || Length == 0);

    if (Length > IWL_CMD_MAX_PAYLOAD || !Adapter->FirmwareStarted)
        return STATUS_INVALID_PARAMETER;
    if (Adapter->ErrorCauses != 0)
        return STATUS_DEVICE_HARDWARE_ERROR;

    KeWaitForSingleObject(&Adapter->CmdSerialize, Executive, KernelMode, FALSE, NULL);

    KeAcquireSpinLock(&Adapter->CmdLock, &OldIrql);
    if (!Adapter->FirmwareStarted || Adapter->ErrorCauses != 0)
    {
        Status = !Adapter->FirmwareStarted ? STATUS_INVALID_PARAMETER : STATUS_DEVICE_HARDWARE_ERROR;
        KeReleaseSpinLock(&Adapter->CmdLock, OldIrql);
        KeSetEvent(&Adapter->CmdSerialize, IO_NO_INCREMENT, FALSE);
        return Status;
    }
    ASSERT(!Adapter->CmdPending);
    ASSERT(Adapter->CmdReadPtr == Adapter->CmdWritePtr);

    Index = Adapter->CmdWritePtr & (IWL_CMD_QUEUE_SIZE - 1);
    Buffer = (PUCHAR)Adapter->CmdBuffers.Va + Index * IWL_CMD_BUFFER_SIZE;
    BufferPa = (ULONGLONG)Adapter->CmdBuffers.Pa.QuadPart + Index * IWL_CMD_BUFFER_SIZE;
    FirstTb = (PUCHAR)Adapter->CmdFirstTbs.Va + Index * IWL_FIRST_TB_STRIDE;
    Tfd = (PIWL_TFH_TFD)Adapter->CmdTfds.Va + Index;
    Sequence = QUEUE_TO_SEQ(IWL_CMD_QUEUE_ID) | INDEX_TO_SEQ(Adapter->CmdWritePtr);

    {
        PIWL_CMD_HEADER_WIDE Header = (PIWL_CMD_HEADER_WIDE)Buffer;

        Header->Command = Command;
        Header->Group = Group;
        Header->Sequence = Sequence;
        Header->Length = Length;
        Header->Reserved = 0;
        Header->Version = Version;
        HeaderLength = sizeof(*Header);
    }
    if (Length != 0)
        RtlCopyMemory(Buffer + HeaderLength, Data, Length);
    Total = HeaderLength + Length;
    FirstLength = min(Total, (ULONG)IWL_FIRST_TB_SIZE);
    RtlCopyMemory(FirstTb, Buffer, FirstLength);

    RtlZeroMemory(Tfd, sizeof(*Tfd));
    Tfd->Tbs[0].Length = (USHORT)FirstLength;
    Tfd->Tbs[0].Address = (ULONGLONG)Adapter->CmdFirstTbs.Pa.QuadPart + Index * IWL_FIRST_TB_STRIDE;
    Tfd->NumberOfTbs = 1;
    if (Total > FirstLength)
    {
        Tfd->Tbs[1].Length = (USHORT)(Total - FirstLength);
        Tfd->Tbs[1].Address = BufferPa + FirstLength;
        Tfd->NumberOfTbs = 2;
    }

    Adapter->CmdPendingSequence = Sequence;
    Adapter->CmdPending = TRUE;
    Adapter->CmdFailed = FALSE;
    Adapter->CmdResponseLength = 0;
    KeClearEvent(&Adapter->CmdEvent);
    Adapter->CmdWritePtr = (Adapter->CmdWritePtr + 1) & (IWL_TFD_QUEUE_SIZE_MAX - 1);

    KeMemoryBarrier();
    IwlWrite32(Adapter, HBUS_TARG_WRPTR, Adapter->CmdWritePtr | (IWL_CMD_QUEUE_ID << 16));
    KeReleaseSpinLock(&Adapter->CmdLock, OldIrql);

    Timeout.QuadPart = -20000000LL;
    Status = KeWaitForSingleObject(&Adapter->CmdEvent, Executive, KernelMode, FALSE, &Timeout);

    KeAcquireSpinLock(&Adapter->CmdLock, &OldIrql);
    if (Adapter->CmdPending)
    {
        Adapter->CmdPending = FALSE;
        Status = Adapter->CmdFailed ? STATUS_DEVICE_HARDWARE_ERROR : STATUS_IO_TIMEOUT;
        InterlockedOr(&Adapter->ErrorCauses, CSR_INT_BIT_SW_ERR);
        DPRINT1("IWLAX: command %02x.%02x seq 0x%04x %s\n", Group, Command, Sequence,
                Status == STATUS_IO_TIMEOUT ? "timed out" : "failed");
    }
    else
    {
        Status = STATUS_SUCCESS;
        if (Response != NULL)
            RtlCopyMemory(Response, Adapter->CmdResponse, min(ResponseLength, Adapter->CmdResponseLength));
        if (ReturnedLength != NULL)
            *ReturnedLength = Adapter->CmdResponseLength;
    }
    KeReleaseSpinLock(&Adapter->CmdLock, OldIrql);

    KeSetEvent(&Adapter->CmdSerialize, IO_NO_INCREMENT, FALSE);
    return Status;
}
