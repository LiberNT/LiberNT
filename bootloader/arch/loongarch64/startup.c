/*
 * PROJECT:     LiberNT boot loader
 * LICENSE:     GPL-3.0 (https://spdx.org/licenses/GPL-3.0)
 * PURPOSE:     Initialize the LoongArch64 loader memory manager
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <blefi.h>
#include "firmware.h"
#include <loongarch64/uart.h>

static PUCHAR OslUart;

#if DBG
KIRQL
NTAPI
KeGetCurrentIrql(VOID)
{
    EFI_TPL Level;

    ASSERT(!BootServicesExitedFlag);
    Level = GlobalSystemTable->BootServices->RaiseTPL(TPL_HIGH_LEVEL);
    GlobalSystemTable->BootServices->RestoreTPL(Level);
    ASSERT(Level == TPL_APPLICATION);
    return PASSIVE_LEVEL;
}
#endif

BOOLEAN
FwArchHasDirectSerial(VOID)
{
    return OslUart != NULL;
}

BOOLEAN
FwArchDebugPutChar(UCHAR Character)
{
    return La64SerialWrite(OslUart, Character);
}

PFN_NUMBER MmArchMaxLoaderPage;
const PFN_NUMBER MmArchMaxRamdiskPage = MAXULONG_PTR >> PAGE_SHIFT;

BOOLEAN
FwArchMemoryUsable(ULONGLONG Address, SIZE_T Size)
{
    ULONGLONG Limit = MmArchMaxLoaderPage << PAGE_SHIFT;

    return Size && Address < Limit && Size <= Limit - Address;
}

EFI_STATUS
OslStart(EFI_HANDLE Handle, EFI_SYSTEM_TABLE *System)
{
    ULONG Config, PhysicalBits, VirtualBits;
    ULONG64 PageSizes;
    EFI_STATUS Status;

    GlobalImageHandle = Handle;
    GlobalSystemTable = System;
    Status = System->BootServices->SetWatchdogTimer(0, 0, 0, NULL);
    if (EFI_ERROR(Status))
        return Status;

    __asm__ volatile ("cpucfg %0, %1" : "=r"(Config) : "r"(1));
    __asm__ volatile ("csrrd %0, 0x22" : "=r"(PageSizes));
    PhysicalBits = ((Config >> 4) & 0xFF) + 1;
    VirtualBits = ((Config >> 12) & 0xFF) + 1;
    if ((Config & 7) != 6 || !(PageSizes & PAGE_SIZE) ||
        PhysicalBits <= PAGE_SHIFT || PhysicalBits >= 64 || VirtualBits != 48)
    {
        return EFI_UNSUPPORTED;
    }

    MmArchMaxLoaderPage = 1ULL << (min(PhysicalBits, VirtualBits - 1) - PAGE_SHIFT);
    if (!MmInitializeMemoryManager())
        return EFI_OUT_OF_RESOURCES;

    ASSERT(PageLookupTableAddress != NULL);
    ASSERT(MmHighestPhysicalPage > MmLowestPhysicalPage);
    ASSERT(MmGetTotalPagesInLookupTable() == MmHighestPhysicalPage - MmLowestPhysicalPage);
    BlPrint(System, L"LA64 loader memory pages=");
    BlPrintHex(System, MmGetTotalPagesInLookupTable());
    BlPrint(System, L" CPUCFG1=");
    BlPrintHex(System, Config);
    BlPrint(System, L" PRCFG2=");
    BlPrintHex(System, PageSizes);
    BlPrint(System, L"\r\n");
    OslUart = La64SerialPort(OslFindAcpiTable(SPCR_SIGNATURE));
    if (OslUart)
    {
        PCSTR Text = "LA64 SPCR UART ready\r\n";

        while (*Text)
        {
            if (!FwArchDebugPutChar(*Text++))
                return EFI_DEVICE_ERROR;
        }
    }
    return OslLoadKernel(OslUart);
}
