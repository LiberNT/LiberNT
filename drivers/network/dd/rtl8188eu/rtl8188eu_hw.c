/*
 * PROJECT:     LiberNT Realtek RTL8188EU USB Native 802.11 Miniport
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     RTL8188EU hardware bring-up, calibration, channel and key programming
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "rtl8188eu.h"

#define NDEBUG
#include <debug.h>

#define R8E_FW_HEADER_SIZE          32
#define R8E_LLT_TOTAL_PAGES         0xa9
#define R8E_LLT_HIGH_PAGES          0x29
#define R8E_LLT_LAST_ENTRY          175
#define R8E_EFUSE_ACCESS_ENABLE     0x69
#define R8E_EFUSE_ACCESS_DISABLE    0x00
#define R8E_TX_POWER_DEFAULT_CCK    0x22
#define R8E_TX_POWER_DEFAULT_HT40   0x27

static
VOID
Rtl8StallUs(
    _In_ ULONG Microseconds)
{
    KeStallExecutionProcessor(Microseconds);
}

static
VOID
Rtl8Modify(
    _In_ PR8E_ADAPTER Adapter,
    _In_ USHORT Offset,
    _In_ ULONG Clear,
    _In_ ULONG Set)
{
    Rtl8Write32(Adapter, Offset, (Rtl8Read32(Adapter, Offset) & ~Clear) | Set);
}

static
VOID
Rtl8SetRf(
    _In_ PR8E_ADAPTER Adapter,
    _In_ UCHAR Reg,
    _In_ ULONG Value)
{
    Rtl8Write32(Adapter, R8E_REG_FPGA0_XA_LSSI_PARM,
                (((ULONG)Reg) << R8E_FPGA0_LSSI_PARM_ADDR_SHIFT) |
                (Value & R8E_FPGA0_LSSI_PARM_DATA_MASK));
    Rtl8StallUs(1);
}

ULONG
Rtl8ReadRf(
    _In_ PR8E_ADAPTER Adapter,
    _In_ UCHAR Reg)
{
    ULONG HssiA, Val, Ret;

    HssiA = Rtl8Read32(Adapter, R8E_REG_FPGA0_XA_HSSI_PARM2);
    Val = HssiA & ~R8E_FPGA0_HSSI_PARM2_ADDR_MASK;
    Val |= ((ULONG)Reg << R8E_FPGA0_HSSI_PARM2_ADDR_SHIFT) |
           R8E_FPGA0_HSSI_PARM2_EDGE_READ;
    HssiA &= ~R8E_FPGA0_HSSI_PARM2_EDGE_READ;
    Rtl8Write32(Adapter, R8E_REG_FPGA0_XA_HSSI_PARM2, HssiA);
    Rtl8StallUs(10);
    Rtl8Write32(Adapter, R8E_REG_FPGA0_XA_HSSI_PARM2, Val);
    Rtl8StallUs(100);
    HssiA |= R8E_FPGA0_HSSI_PARM2_EDGE_READ;
    Rtl8Write32(Adapter, R8E_REG_FPGA0_XA_HSSI_PARM2, HssiA);
    Rtl8StallUs(10);

    Val = Rtl8Read32(Adapter, R8E_REG_FPGA0_XA_HSSI_PARM1);
    if (Val & R8E_FPGA0_HSSI_PARM1_PI)
        Ret = Rtl8Read32(Adapter, R8E_REG_HSPI_XA_READBACK);
    else
        Ret = Rtl8Read32(Adapter, R8E_REG_FPGA0_XA_LSSI_READBACK);
    return Ret & 0xfffff;
}

VOID
Rtl8WriteRf(
    _In_ PR8E_ADAPTER Adapter,
    _In_ UCHAR Reg,
    _In_ ULONG Value)
{
    Rtl8SetRf(Adapter, Reg, Value);
}

static
NTSTATUS
Rtl8ReadEfuse8(
    _In_ PR8E_ADAPTER Adapter,
    _In_ USHORT Offset,
    _Out_ PUCHAR Data)
{
    UCHAR Val8;
    ULONG Val32, i;

    Rtl8Write8(Adapter, R8E_REG_EFUSE_CTRL + 1, (UCHAR)(Offset & 0xff));
    Val8 = Rtl8Read8(Adapter, R8E_REG_EFUSE_CTRL + 2);
    Val8 &= 0xfc;
    Val8 |= (UCHAR)((Offset >> 8) & 0x03);
    Rtl8Write8(Adapter, R8E_REG_EFUSE_CTRL + 2, Val8);

    Val8 = Rtl8Read8(Adapter, R8E_REG_EFUSE_CTRL + 3);
    Rtl8Write8(Adapter, R8E_REG_EFUSE_CTRL + 3, (UCHAR)(Val8 & 0x7f));

    for (i = 0; i < R8E_BUSY_COUNT; i++)
    {
        Val32 = Rtl8Read32(Adapter, R8E_REG_EFUSE_CTRL);
        if (Val32 & (1UL << 31))
            break;
    }
    if (i == R8E_BUSY_COUNT)
        return STATUS_DEVICE_NOT_READY;

    Rtl8StallUs(50);
    Val32 = Rtl8Read32(Adapter, R8E_REG_EFUSE_CTRL);
    *Data = (UCHAR)(Val32 & 0xff);
    return STATUS_SUCCESS;
}

static
NTSTATUS
Rtl8ReadEfuse(
    _In_ PR8E_ADAPTER Adapter)
{
    USHORT EfuseAddr = 0;
    USHORT Offset, MapAddr;
    UCHAR Header, ExtHeader, Val8;
    ULONG i;
    NTSTATUS Status = STATUS_SUCCESS;
    USHORT Val16;

    Rtl8Write8(Adapter, R8E_REG_EFUSE_ACCESS, R8E_EFUSE_ACCESS_ENABLE);

    Val16 = Rtl8Read16(Adapter, R8E_REG_SYS_ISO_CTRL);
    if (!(Val16 & R8E_SYS_ISO_PWC_EV12V))
        Rtl8Write16(Adapter, R8E_REG_SYS_ISO_CTRL, (USHORT)(Val16 | R8E_SYS_ISO_PWC_EV12V));

    Val16 = Rtl8Read16(Adapter, R8E_REG_SYS_FUNC);
    if (!(Val16 & R8E_SYS_FUNC_ELDR))
        Rtl8Write16(Adapter, R8E_REG_SYS_FUNC, (USHORT)(Val16 | R8E_SYS_FUNC_ELDR));

    Val16 = Rtl8Read16(Adapter, R8E_REG_SYS_CLKR);
    if (!(Val16 & R8E_SYS_CLK_LOADER_ENABLE) || !(Val16 & R8E_SYS_CLK_ANA8M))
    {
        Val16 |= R8E_SYS_CLK_LOADER_ENABLE | R8E_SYS_CLK_ANA8M;
        Rtl8Write16(Adapter, R8E_REG_SYS_CLKR, Val16);
    }

    RtlFillMemory(Adapter->EfuseRaw, sizeof(Adapter->EfuseRaw), 0xff);

    while (EfuseAddr < R8E_EFUSE_REAL_CONTENT_LEN)
    {
        Status = Rtl8ReadEfuse8(Adapter, EfuseAddr++, &Header);
        if (!NT_SUCCESS(Status) || Header == 0xff)
            goto Exit;

        if ((Header & 0x1f) == 0x0f)
        {
            Offset = (Header & 0xe0) >> 5;
            Status = Rtl8ReadEfuse8(Adapter, EfuseAddr++, &ExtHeader);
            if (!NT_SUCCESS(Status))
                goto Exit;
            if ((ExtHeader & 0x0f) == 0x0f)
                continue;
            Offset |= (ExtHeader & 0xf0) >> 1;
            Header = ExtHeader;
        }
        else
        {
            Offset = (Header >> 4) & 0x0f;
            Header &= 0x0f;
        }

        MapAddr = Offset * 8;
        for (i = 0; i < 4; i++)
        {
            if (Header & (1U << i))
            {
                MapAddr += 2;
                continue;
            }

            Status = Rtl8ReadEfuse8(Adapter, EfuseAddr++, &Val8);
            if (!NT_SUCCESS(Status))
                goto Exit;
            if (MapAddr >= R8E_EFUSE_MAP_LEN - 1)
            {
                Status = STATUS_DEVICE_DATA_ERROR;
                goto Exit;
            }
            Adapter->EfuseRaw[MapAddr++] = Val8;

            Status = Rtl8ReadEfuse8(Adapter, EfuseAddr++, &Val8);
            if (!NT_SUCCESS(Status))
                goto Exit;
            Adapter->EfuseRaw[MapAddr++] = Val8;
        }
    }

Exit:
    Rtl8Write8(Adapter, R8E_REG_EFUSE_ACCESS, R8E_EFUSE_ACCESS_DISABLE);
    return Status;
}

static
VOID
Rtl8ParseEfuse(
    _In_ PR8E_ADAPTER Adapter)
{
    USHORT Id;
    ULONG i;

    Id = Adapter->EfuseRaw[0] | ((USHORT)Adapter->EfuseRaw[1] << 8);
    if (Id != 0x8129)
    {
        DPRINT1("RTL8188EU: invalid efuse id 0x%04x, using defaults\n", Id);
        Adapter->PermanentAddress[0] = 0x02;
        Adapter->PermanentAddress[1] = 0x52;
        Adapter->PermanentAddress[2] = 0x54;
        Adapter->PermanentAddress[3] = 0x32;
        Adapter->PermanentAddress[4] = 0x81;
        Adapter->PermanentAddress[5] = 0x88;
        for (i = 0; i < RTL_NUMBER_OF(Adapter->CckTxPower); i++)
            Adapter->CckTxPower[i] = R8E_TX_POWER_DEFAULT_CCK;
        for (i = 0; i < RTL_NUMBER_OF(Adapter->Ht40TxPower); i++)
            Adapter->Ht40TxPower[i] = R8E_TX_POWER_DEFAULT_HT40;
        Adapter->DefaultCrystalCap = 0;
        return;
    }

    RtlCopyMemory(Adapter->PermanentAddress, Adapter->EfuseRaw + 0xd7, R8E_ADDRESS_LENGTH);
    for (i = 0; i < 6; i++)
        Adapter->CckTxPower[i] = Adapter->EfuseRaw[0x10 + i] > 0x3f ?
                                 R8E_TX_POWER_DEFAULT_CCK : Adapter->EfuseRaw[0x10 + i];
    for (i = 0; i < 5; i++)
        Adapter->Ht40TxPower[i] = Adapter->EfuseRaw[0x16 + i] > 0x3f ?
                                  R8E_TX_POWER_DEFAULT_HT40 : Adapter->EfuseRaw[0x16 + i];
    Adapter->DefaultCrystalCap = Adapter->EfuseRaw[0xb9] & 0x3f;

    if ((Adapter->PermanentAddress[0] & 1) ||
        RtlCompareMemory(Adapter->PermanentAddress, "\0\0\0\0\0\0", R8E_ADDRESS_LENGTH) == R8E_ADDRESS_LENGTH)
    {
        Adapter->PermanentAddress[0] = 0x02;
    }
    RtlCopyMemory(Adapter->CurrentAddress, Adapter->PermanentAddress, R8E_ADDRESS_LENGTH);
}

static
VOID
Rtl8Reset8051(
    _In_ PR8E_ADAPTER Adapter)
{
    USHORT SysFunc;

    SysFunc = Rtl8Read16(Adapter, R8E_REG_SYS_FUNC);
    SysFunc &= (USHORT)~R8E_SYS_FUNC_CPU_ENABLE;
    Rtl8Write16(Adapter, R8E_REG_SYS_FUNC, SysFunc);
    SysFunc |= R8E_SYS_FUNC_CPU_ENABLE;
    Rtl8Write16(Adapter, R8E_REG_SYS_FUNC, SysFunc);
}

static
NTSTATUS
Rtl8ReadFirmwareFile(
    _Out_ PUCHAR* Data,
    _Out_ PULONG Length)
{
    FILE_STANDARD_INFORMATION FileInfo;
    OBJECT_ATTRIBUTES Attributes;
    IO_STATUS_BLOCK IoStatus;
    UNICODE_STRING Path;
    HANDLE Handle;
    NTSTATUS Status;
    PUCHAR Buffer;
    ULONG Size;
    USHORT Signature;

    *Data = NULL;
    *Length = 0;

    RtlInitUnicodeString(&Path, R8E_FIRMWARE_PATH);
    InitializeObjectAttributes(&Attributes, &Path, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, NULL, NULL);
    Status = ZwCreateFile(&Handle,
                          GENERIC_READ | SYNCHRONIZE,
                          &Attributes,
                          &IoStatus,
                          NULL,
                          FILE_ATTRIBUTE_NORMAL,
                          FILE_SHARE_READ,
                          FILE_OPEN,
                          FILE_SYNCHRONOUS_IO_NONALERT | FILE_NON_DIRECTORY_FILE,
                          NULL,
                          0);
    if (!NT_SUCCESS(Status))
        return Status;

    Status = ZwQueryInformationFile(Handle, &IoStatus, &FileInfo, sizeof(FileInfo), FileStandardInformation);
    if (!NT_SUCCESS(Status) || FileInfo.EndOfFile.QuadPart <= R8E_FW_HEADER_SIZE ||
        FileInfo.EndOfFile.QuadPart > 0x10000)
    {
        ZwClose(Handle);
        return NT_SUCCESS(Status) ? STATUS_INVALID_IMAGE_FORMAT : Status;
    }

    Size = (ULONG)FileInfo.EndOfFile.QuadPart;
    Buffer = Rtl8Allocate(Size);
    if (!Buffer)
    {
        ZwClose(Handle);
        return STATUS_INSUFFICIENT_RESOURCES;
    }

    Status = ZwReadFile(Handle, NULL, NULL, NULL, &IoStatus, Buffer, Size, NULL, NULL);
    ZwClose(Handle);
    if (!NT_SUCCESS(Status) || IoStatus.Information != Size)
    {
        Rtl8Free(Buffer);
        return NT_SUCCESS(Status) ? STATUS_END_OF_FILE : Status;
    }

    Signature = Buffer[0] | ((USHORT)Buffer[1] << 8);
    switch (Signature & 0xfff0)
    {
        case 0x92e0:
        case 0x92c0:
        case 0x88e0:
        case 0x88c0:
        case 0x5300:
        case 0x2300:
        case 0x88f0:
        case 0x10b0:
        case 0x92f0:
            break;
        default:
            DPRINT1("RTL8188EU: invalid firmware signature 0x%04x\n", Signature);
            Rtl8Free(Buffer);
            return STATUS_INVALID_IMAGE_FORMAT;
    }

    *Data = Buffer;
    *Length = Size;
    return STATUS_SUCCESS;
}

static
NTSTATUS
Rtl8DownloadFirmware(
    _In_ PR8E_ADAPTER Adapter,
    _In_ PUCHAR Firmware)
{
    ULONG Pages, Remainder, i;
    USHORT Val16;
    UCHAR Val8;
    NTSTATUS Status = STATUS_SUCCESS;

    Val8 = Rtl8Read8(Adapter, R8E_REG_SYS_FUNC + 1);
    Val8 |= 4;
    Rtl8Write8(Adapter, R8E_REG_SYS_FUNC + 1, Val8);
    Val16 = Rtl8Read16(Adapter, R8E_REG_SYS_FUNC);
    Val16 |= R8E_SYS_FUNC_CPU_ENABLE;
    Rtl8Write16(Adapter, R8E_REG_SYS_FUNC, Val16);

    Val8 = Rtl8Read8(Adapter, R8E_REG_MCU_FW_DL);
    if (Val8 & R8E_MCU_FW_RAM_SEL)
    {
        Rtl8Write8(Adapter, R8E_REG_MCU_FW_DL, 0x00);
        Rtl8Reset8051(Adapter);
    }

    Val8 = Rtl8Read8(Adapter, R8E_REG_MCU_FW_DL);
    Val8 |= R8E_MCU_FW_DL_ENABLE;
    Rtl8Write8(Adapter, R8E_REG_MCU_FW_DL, Val8);

    Rtl8Modify(Adapter, R8E_REG_MCU_FW_DL, 1UL << 19, 0);

    Val8 = Rtl8Read8(Adapter, R8E_REG_MCU_FW_DL);
    Val8 |= R8E_MCU_FW_DL_CSUM_REPORT;
    Rtl8Write8(Adapter, R8E_REG_MCU_FW_DL, Val8);

    Pages = Adapter->FirmwareSize / R8E_FW_PAGE_SIZE;
    Remainder = Adapter->FirmwareSize % R8E_FW_PAGE_SIZE;

    for (i = 0; i < Pages; i++)
    {
        Val8 = Rtl8Read8(Adapter, R8E_REG_MCU_FW_DL + 2) & 0xF8;
        Val8 |= (UCHAR)i;
        Rtl8Write8(Adapter, R8E_REG_MCU_FW_DL + 2, Val8);
        Status = Rtl8WriteBlock(Adapter, R8E_REG_FW_START_ADDRESS,
                                Firmware + (SIZE_T)i * R8E_FW_PAGE_SIZE, R8E_FW_PAGE_SIZE);
        if (!NT_SUCCESS(Status))
            goto Abort;
    }

    if (Remainder)
    {
        Val8 = Rtl8Read8(Adapter, R8E_REG_MCU_FW_DL + 2) & 0xF8;
        Val8 |= (UCHAR)i;
        Rtl8Write8(Adapter, R8E_REG_MCU_FW_DL + 2, Val8);
        Status = Rtl8WriteBlock(Adapter, R8E_REG_FW_START_ADDRESS,
                                Firmware + (SIZE_T)Pages * R8E_FW_PAGE_SIZE, Remainder);
        if (!NT_SUCCESS(Status))
            goto Abort;
    }

Abort:
    Val16 = Rtl8Read16(Adapter, R8E_REG_MCU_FW_DL);
    Val16 &= (USHORT)~R8E_MCU_FW_DL_ENABLE;
    Rtl8Write16(Adapter, R8E_REG_MCU_FW_DL, Val16);
    return Status;
}

static
NTSTATUS
Rtl8StartFirmware(
    _In_ PR8E_ADAPTER Adapter)
{
    ULONG Val32, i;

    for (i = 0; i < R8E_FIRMWARE_POLL_COUNT; i++)
    {
        Val32 = Rtl8Read32(Adapter, R8E_REG_MCU_FW_DL);
        if (Val32 & R8E_MCU_FW_DL_CSUM_REPORT)
            break;
    }
    if (i == R8E_FIRMWARE_POLL_COUNT)
        return STATUS_DEVICE_NOT_READY;

    Val32 = Rtl8Read32(Adapter, R8E_REG_MCU_FW_DL);
    Val32 |= R8E_MCU_FW_DL_READY;
    Val32 &= ~R8E_MCU_WINT_INIT_READY;
    Rtl8Write32(Adapter, R8E_REG_MCU_FW_DL, Val32);

    Rtl8Reset8051(Adapter);

    for (i = 0; i < R8E_FIRMWARE_POLL_COUNT; i++)
    {
        Val32 = Rtl8Read32(Adapter, R8E_REG_MCU_FW_DL);
        if (Val32 & R8E_MCU_WINT_INIT_READY)
            return STATUS_SUCCESS;
        Rtl8StallUs(100);
    }
    return STATUS_DEVICE_NOT_READY;
}

static
NTSTATUS
Rtl8LoadFirmware(
    _In_ PR8E_ADAPTER Adapter)
{
    PUCHAR Firmware;
    ULONG Length;
    NTSTATUS Status;
    ULONG i;

    Status = Rtl8ReadFirmwareFile(&Firmware, &Length);
    if (!NT_SUCCESS(Status))
    {
        DPRINT1("RTL8188EU: firmware unavailable 0x%08lx\n", Status);
        return Status;
    }

    Adapter->FirmwareSize = Length - R8E_FW_HEADER_SIZE;
    for (i = 0; i < 6; i++)
    {
        Status = Rtl8DownloadFirmware(Adapter, Firmware + R8E_FW_HEADER_SIZE);
        if (NT_SUCCESS(Status) || Status != STATUS_DEVICE_BUSY)
            break;
    }
    Rtl8Free(Firmware);
    if (!NT_SUCCESS(Status))
        return Status;

    return Rtl8StartFirmware(Adapter);
}

static
NTSTATUS
Rtl8PowerOn(
    _In_ PR8E_ADAPTER Adapter)
{
    USHORT Val16;
    ULONG Val32, i;
    UCHAR Val8;

    Val16 = Rtl8Read16(Adapter, R8E_REG_APS_FSMCO);
    Val16 &= (USHORT)~(R8E_APS_FSMCO_HW_SUSPEND | R8E_APS_FSMCO_PCIE);
    Rtl8Write16(Adapter, R8E_REG_APS_FSMCO, Val16);

    for (i = 0; i < R8E_BUSY_COUNT; i++)
    {
        Val32 = Rtl8Read32(Adapter, R8E_REG_APS_FSMCO);
        if (Val32 & (1UL << 17))
            break;
        Rtl8StallUs(10);
    }
    if (i == R8E_BUSY_COUNT)
        return STATUS_DEVICE_NOT_READY;

    Val8 = Rtl8Read8(Adapter, R8E_REG_SYS_FUNC);
    Val8 &= (UCHAR)~(R8E_SYS_FUNC_BBRSTB | R8E_SYS_FUNC_BB_GLB_RSTN);
    Rtl8Write8(Adapter, R8E_REG_SYS_FUNC, Val8);

    Val32 = Rtl8Read32(Adapter, R8E_REG_AFE_XTAL_CTRL);
    Val32 |= (1UL << 23);
    Rtl8Write32(Adapter, R8E_REG_AFE_XTAL_CTRL, Val32);

    Val16 = Rtl8Read16(Adapter, R8E_REG_APS_FSMCO);
    Val16 &= (USHORT)~R8E_APS_FSMCO_HW_POWERDOWN;
    Rtl8Write16(Adapter, R8E_REG_APS_FSMCO, Val16);

    Val16 = Rtl8Read16(Adapter, R8E_REG_APS_FSMCO);
    Val16 &= (USHORT)~(R8E_APS_FSMCO_HW_SUSPEND | R8E_APS_FSMCO_PCIE);
    Rtl8Write16(Adapter, R8E_REG_APS_FSMCO, Val16);

    Val32 = Rtl8Read32(Adapter, R8E_REG_APS_FSMCO);
    Val32 |= R8E_APS_FSMCO_MAC_ENABLE;
    Rtl8Write32(Adapter, R8E_REG_APS_FSMCO, Val32);

    for (i = 0; i < R8E_BUSY_COUNT; i++)
    {
        Val32 = Rtl8Read32(Adapter, R8E_REG_APS_FSMCO);
        if ((Val32 & R8E_APS_FSMCO_MAC_ENABLE) == 0)
            break;
        Rtl8StallUs(10);
    }
    if (i == R8E_BUSY_COUNT)
        return STATUS_DEVICE_NOT_READY;

    Val8 = Rtl8Read8(Adapter, R8E_REG_LPLDO_CTRL);
    Val8 &= (UCHAR)~0x10;
    Rtl8Write8(Adapter, R8E_REG_LPLDO_CTRL, Val8);

    Val16 = (USHORT)(R8E_CR_HCI_TXDMA_ENABLE | R8E_CR_HCI_RXDMA_ENABLE |
                     R8E_CR_TXDMA_ENABLE | R8E_CR_RXDMA_ENABLE |
                     R8E_CR_PROTOCOL_ENABLE | R8E_CR_SCHEDULE_ENABLE |
                     R8E_CR_SECURITY_ENABLE | R8E_CR_CALTIMER_ENABLE);
    Rtl8Write16(Adapter, R8E_REG_CR, Val16);
    return STATUS_SUCCESS;
}

static
VOID
Rtl8FlushFifo(
    _In_ PR8E_ADAPTER Adapter)
{
    ULONG Val32, i;

    Rtl8Write8(Adapter, R8E_REG_TXPAUSE, 0xff);
    Val32 = Rtl8Read32(Adapter, R8E_REG_RXPKT_NUM);
    Val32 |= R8E_RXPKT_NUM_RW_RELEASE_EN;
    Rtl8Write32(Adapter, R8E_REG_RXPKT_NUM, Val32);

    for (i = 0; i < 100; i++)
    {
        Val32 = Rtl8Read32(Adapter, R8E_REG_RXPKT_NUM);
        if (Val32 & R8E_RXPKT_NUM_RXDMA_IDLE)
            break;
    }
    Rtl8Write16(Adapter, R8E_REG_RQPN_NPQ, 0);
    Rtl8Write32(Adapter, R8E_REG_RQPN, R8E_RQPN_LOAD);
    Rtl8Sleep(2);
}

static
VOID
Rtl8PowerOff(
    _In_ PR8E_ADAPTER Adapter)
{
    UCHAR Val8;
    USHORT Val16;

    Rtl8FlushFifo(Adapter);

    Val8 = Rtl8Read8(Adapter, R8E_REG_TX_REPORT_CTRL);
    Val8 &= (UCHAR)~R8E_TX_REPORT_CTRL_TIMER_ENABLE;
    Rtl8Write8(Adapter, R8E_REG_TX_REPORT_CTRL, Val8);

    Rtl8Write8(Adapter, R8E_REG_RF_CTRL, 0x00);

    Rtl8Write8(Adapter, R8E_REG_TXPAUSE, 0x7f);
    Val8 = Rtl8Read8(Adapter, R8E_REG_SYS_FUNC);
    Val8 &= (UCHAR)~R8E_SYS_FUNC_BBRSTB;
    Rtl8Write8(Adapter, R8E_REG_SYS_FUNC, Val8);
    Rtl8StallUs(2);

    Val16 = Rtl8Read16(Adapter, R8E_REG_CR);
    Val16 |= 0xff;
    Val16 &= (USHORT)~(R8E_CR_MAC_TX_ENABLE | R8E_CR_MAC_RX_ENABLE | R8E_CR_SECURITY_ENABLE);
    Rtl8Write16(Adapter, R8E_REG_CR, Val16);

    Val8 = Rtl8Read8(Adapter, R8E_REG_DUAL_TSF_RST);
    Val8 |= R8E_DUAL_TSF_TX_OK;
    Rtl8Write8(Adapter, R8E_REG_DUAL_TSF_RST, Val8);

    if (Rtl8Read8(Adapter, R8E_REG_MCU_FW_DL) & R8E_MCU_FW_RAM_SEL)
    {
        Rtl8Write8(Adapter, R8E_REG_HMTFR + 3, 0x20);
        Rtl8StallUs(5000);
    }

    Val16 = Rtl8Read16(Adapter, R8E_REG_SYS_FUNC);
    Val16 &= (USHORT)~R8E_SYS_FUNC_CPU_ENABLE;
    Rtl8Write16(Adapter, R8E_REG_SYS_FUNC, Val16);
    Rtl8Write8(Adapter, R8E_REG_MCU_FW_DL, 0x00);

    Val8 = Rtl8Read8(Adapter, R8E_REG_RF_CTRL);
    Val8 &= (UCHAR)~R8E_RF_ENABLE;
    Rtl8Write8(Adapter, R8E_REG_RF_CTRL, Val8);

    Val8 = Rtl8Read8(Adapter, R8E_REG_APS_FSMCO + 1);
    Val8 &= (UCHAR)~(R8E_APS_FSMCO_HW_SUSPEND >> 8);
    Val8 |= (UCHAR)(R8E_APS_FSMCO_HW_SUSPEND >> 8);
    Rtl8Write8(Adapter, R8E_REG_APS_FSMCO + 1, Val8);

    Rtl8Write8(Adapter, R8E_REG_PAD_CTRL1, 0x08);
    Rtl8Write8(Adapter, R8E_REG_PAD_CTRL1 + 1, 0x08);
    Rtl8Write8(Adapter, R8E_REG_PAD_CTRL1 + 2, 0x08);
}

static
VOID
Rtl8EnableRf(
    _In_ PR8E_ADAPTER Adapter)
{
    ULONG Val32;

    Rtl8Write8(Adapter, R8E_REG_RF_CTRL, R8E_RF_ENABLE | R8E_RF_RSTB | R8E_RF_SDMRSTB);
    Val32 = Rtl8Read32(Adapter, R8E_REG_OFDM0_TRX_PATH_ENABLE);
    Val32 &= ~(R8E_OFDM_RF_PATH_RX_MASK | R8E_OFDM_RF_PATH_TX_MASK);
    Val32 |= R8E_OFDM_RF_PATH_RX_A | R8E_OFDM_RF_PATH_TX_A;
    Rtl8Write32(Adapter, R8E_REG_OFDM0_TRX_PATH_ENABLE, Val32);
    Rtl8Write8(Adapter, R8E_REG_TXPAUSE, 0x00);
}

static
VOID
Rtl8DisableRf(
    _In_ PR8E_ADAPTER Adapter)
{
    ULONG Val32;

    Val32 = Rtl8Read32(Adapter, R8E_REG_OFDM0_TRX_PATH_ENABLE);
    Val32 &= ~R8E_OFDM_RF_PATH_TX_MASK;
    Rtl8Write32(Adapter, R8E_REG_OFDM0_TRX_PATH_ENABLE, Val32);
    Rtl8WriteRf(Adapter, R8E_RF6052_REG_AC, 0);
    Rtl8Write8(Adapter, R8E_REG_RF_CTRL, 0);
}

static
NTSTATUS
Rtl8InitMac(
    _In_ PR8E_ADAPTER Adapter)
{
    ULONG i;

    for (i = 0; i < RTL_NUMBER_OF(Rtl8188MacInitTable); i++)
    {
        if (Rtl8188MacInitTable[i].Reg == 0xffff && Rtl8188MacInitTable[i].Val == 0xff)
            break;
        Rtl8Write8(Adapter, Rtl8188MacInitTable[i].Reg, Rtl8188MacInitTable[i].Val);
    }
    Rtl8Write16(Adapter, R8E_REG_MAX_AGGR_NUM, 0x0707);
    return STATUS_SUCCESS;
}

static
NTSTATUS
Rtl8InitPhyBb(
    _In_ PR8E_ADAPTER Adapter)
{
    USHORT Val16;
    UCHAR Val8;
    ULONG i;

    Val16 = Rtl8Read16(Adapter, R8E_REG_SYS_FUNC);
    Val16 |= (USHORT)(R8E_SYS_FUNC_BB_GLB_RSTN | R8E_SYS_FUNC_BBRSTB | R8E_SYS_FUNC_DIO_RF);
    Rtl8Write16(Adapter, R8E_REG_SYS_FUNC, Val16);

    Val8 = (UCHAR)(R8E_RF_ENABLE | R8E_RF_RSTB | R8E_RF_SDMRSTB);
    Rtl8Write8(Adapter, R8E_REG_RF_CTRL, Val8);

    Val8 = (UCHAR)(R8E_SYS_FUNC_USBA | R8E_SYS_FUNC_USBD |
                   R8E_SYS_FUNC_BB_GLB_RSTN | R8E_SYS_FUNC_BBRSTB);
    Rtl8Write8(Adapter, R8E_REG_SYS_FUNC, Val8);

    for (i = 0; i < RTL_NUMBER_OF(Rtl8188PhyInitTable); i++)
    {
        if (Rtl8188PhyInitTable[i].Reg == 0xffff && Rtl8188PhyInitTable[i].Val == 0xffffffff)
            break;
        Rtl8Write32(Adapter, Rtl8188PhyInitTable[i].Reg, Rtl8188PhyInitTable[i].Val);
        Rtl8StallUs(1);
    }
    for (i = 0; i < RTL_NUMBER_OF(Rtl8188AgcTable); i++)
    {
        if (Rtl8188AgcTable[i].Reg == 0xffff && Rtl8188AgcTable[i].Val == 0xffffffff)
            break;
        Rtl8Write32(Adapter, Rtl8188AgcTable[i].Reg, Rtl8188AgcTable[i].Val);
        Rtl8StallUs(1);
    }
    return STATUS_SUCCESS;
}

static
VOID
Rtl8SetCrystalCap(
    _In_ PR8E_ADAPTER Adapter,
    _In_ UCHAR CrystalCap)
{
    ULONG Val32;

    Val32 = Rtl8Read32(Adapter, R8E_REG_AFE_XTAL_CTRL);
    Val32 &= ~((0x3fUL << 11) | (0x3fUL << 17));
    Val32 |= ((ULONG)CrystalCap << 11) | ((ULONG)CrystalCap << 17);
    Rtl8Write32(Adapter, R8E_REG_AFE_XTAL_CTRL, Val32);
}

static
NTSTATUS
Rtl8InitPhyRf(
    _In_ PR8E_ADAPTER Adapter)
{
    ULONG Val32, i;
    USHORT Val16, RfSiRfEnv;

    RfSiRfEnv = Rtl8Read16(Adapter, R8E_REG_FPGA0_XA_RF_SW_CTRL) & R8E_FPGA0_RF_RFENV;
    Val32 = Rtl8Read32(Adapter, R8E_REG_FPGA0_XA_RF_INT_OE);
    Val32 |= (1UL << 20);
    Rtl8Write32(Adapter, R8E_REG_FPGA0_XA_RF_INT_OE, Val32);
    Rtl8StallUs(1);
    Val32 = Rtl8Read32(Adapter, R8E_REG_FPGA0_XA_RF_INT_OE);
    Val32 |= (1UL << 4);
    Rtl8Write32(Adapter, R8E_REG_FPGA0_XA_RF_INT_OE, Val32);
    Rtl8StallUs(1);

    Val32 = Rtl8Read32(Adapter, R8E_REG_FPGA0_XA_HSSI_PARM2);
    Val32 &= ~R8E_FPGA0_HSSI_3WIRE_ADDR_LEN;
    Rtl8Write32(Adapter, R8E_REG_FPGA0_XA_HSSI_PARM2, Val32);
    Rtl8StallUs(1);
    Val32 = Rtl8Read32(Adapter, R8E_REG_FPGA0_XA_HSSI_PARM2);
    Val32 &= ~R8E_FPGA0_HSSI_3WIRE_DATA_LEN;
    Rtl8Write32(Adapter, R8E_REG_FPGA0_XA_HSSI_PARM2, Val32);
    Rtl8StallUs(1);

    for (i = 0; i < RTL_NUMBER_OF(Rtl8188RadioAInitTable); i++)
    {
        UCHAR Reg = Rtl8188RadioAInitTable[i].Reg;
        ULONG Val = Rtl8188RadioAInitTable[i].Val;

        if (Reg == 0xff && Val == 0xffffffff)
            break;
        if (Reg == 0xfe)
        {
            Rtl8Sleep(50);
            continue;
        }
        if (Reg == 0xfd)
        {
            Rtl8Sleep(5);
            continue;
        }
        if (Reg == 0xfc)
        {
            Rtl8Sleep(1);
            continue;
        }
        if (Reg == 0xfb)
        {
            Rtl8StallUs(50);
            continue;
        }
        if (Reg == 0xfa)
        {
            Rtl8StallUs(5);
            continue;
        }
        if (Reg == 0xf9)
        {
            Rtl8StallUs(1);
            continue;
        }
        Rtl8WriteRf(Adapter, Reg, Val);
        Rtl8StallUs(1);
    }

    Val16 = Rtl8Read16(Adapter, R8E_REG_FPGA0_XA_RF_SW_CTRL);
    Val16 &= (USHORT)~R8E_FPGA0_RF_RFENV;
    Val16 |= RfSiRfEnv;
    Rtl8Write16(Adapter, R8E_REG_FPGA0_XA_RF_SW_CTRL, Val16);
    return STATUS_SUCCESS;
}

static
NTSTATUS
Rtl8LltWrite(
    _In_ PR8E_ADAPTER Adapter,
    _In_ UCHAR Address,
    _In_ UCHAR Data)
{
    ULONG Value, i;

    Value = R8E_LLT_OP_WRITE | ((ULONG)Address << 8) | Data;
    Rtl8Write32(Adapter, R8E_REG_LLT_INIT, Value);
    for (i = 0; i < 50; i++)
    {
        Value = Rtl8Read32(Adapter, R8E_REG_LLT_INIT);
        if ((Value & R8E_LLT_OP_MASK) == R8E_LLT_OP_INACTIVE)
            return STATUS_SUCCESS;
        Rtl8StallUs(10);
    }
    return STATUS_DEVICE_BUSY;
}

static
NTSTATUS
Rtl8InitLlt(
    _In_ PR8E_ADAPTER Adapter)
{
    ULONG i;
    NTSTATUS Status;

    for (i = 0; i < R8E_LLT_TOTAL_PAGES; i++)
    {
        Status = Rtl8LltWrite(Adapter, (UCHAR)i, (UCHAR)(i + 1));
        if (!NT_SUCCESS(Status))
            return Status;
    }
    Status = Rtl8LltWrite(Adapter, R8E_LLT_TOTAL_PAGES, 0xff);
    if (!NT_SUCCESS(Status))
        return Status;
    for (i = R8E_LLT_TOTAL_PAGES + 1; i < R8E_LLT_LAST_ENTRY; i++)
    {
        Status = Rtl8LltWrite(Adapter, (UCHAR)i, (UCHAR)(i + 1));
        if (!NT_SUCCESS(Status))
            return Status;
    }
    return Rtl8LltWrite(Adapter, R8E_LLT_LAST_ENTRY, (UCHAR)(R8E_LLT_TOTAL_PAGES + 1));
}

static
VOID
Rtl8InitQueueReservedPage(
    _In_ PR8E_ADAPTER Adapter)
{
    ULONG Hi = R8E_LLT_HIGH_PAGES;
    ULONG Pub = R8E_LLT_TOTAL_PAGES - Hi - 1;
    ULONG Val32;

    Rtl8Write32(Adapter, R8E_REG_RQPN_NPQ, 0);
    Val32 = R8E_RQPN_LOAD |
            (Hi << R8E_RQPN_HI_PQ_SHIFT) |
            (Pub << R8E_RQPN_PUB_PQ_SHIFT);
    Rtl8Write32(Adapter, R8E_REG_RQPN, Val32);
}

static
VOID
Rtl8InitQueuePriority(
    _In_ PR8E_ADAPTER Adapter)
{
    USHORT Val16;

    Val16 = Rtl8Read16(Adapter, R8E_REG_TRXDMA_CTRL);
    Val16 &= 0x7;
    Val16 |= (USHORT)((R8E_TRXDMA_QUEUE_HIGH << R8E_TRXDMA_CTRL_VOQ_SHIFT) |
                      (R8E_TRXDMA_QUEUE_HIGH << R8E_TRXDMA_CTRL_VIQ_SHIFT) |
                      (R8E_TRXDMA_QUEUE_HIGH << R8E_TRXDMA_CTRL_BEQ_SHIFT) |
                      (R8E_TRXDMA_QUEUE_HIGH << R8E_TRXDMA_CTRL_BKQ_SHIFT) |
                      (R8E_TRXDMA_QUEUE_HIGH << R8E_TRXDMA_CTRL_MGQ_SHIFT) |
                      (R8E_TRXDMA_QUEUE_HIGH << R8E_TRXDMA_CTRL_HIQ_SHIFT));
    Rtl8Write16(Adapter, R8E_REG_TRXDMA_CTRL, Val16);
}

static
VOID
Rtl8UsbQuirks(
    _In_ PR8E_ADAPTER Adapter)
{
    Rtl8Modify(Adapter, R8E_REG_CR, 0, R8E_CR_MAC_TX_ENABLE | R8E_CR_MAC_RX_ENABLE);
    Rtl8Modify(Adapter, R8E_REG_TXDMA_OFFSET_CHK, 0, R8E_TXDMA_OFFSET_DROP_DATA_EN);
    Rtl8Write8(Adapter, R8E_REG_EARLY_MODE_CONTROL_8188E + 3, 0x01);
}

static
VOID
Rtl8SetTxPower(
    _In_ PR8E_ADAPTER Adapter,
    _In_ ULONG Channel)
{
    ULONG Group, CckGroup, Val32, Ofdm, Mcs;
    UCHAR Cck, Base;

    if (Channel < 3)
        Group = 0;
    else if (Channel < 6)
        Group = 1;
    else if (Channel < 9)
        Group = 2;
    else if (Channel < 12)
        Group = 3;
    else
        Group = 4;
    CckGroup = Channel == 14 ? 5 : Group;
    if (CckGroup >= RTL_NUMBER_OF(Adapter->CckTxPower))
        CckGroup = 0;
    if (Group >= RTL_NUMBER_OF(Adapter->Ht40TxPower))
        Group = 0;

    Cck = Adapter->CckTxPower[CckGroup];
    Val32 = Rtl8Read32(Adapter, R8E_REG_TX_AGC_A_CCK1_MCS32);
    Val32 &= 0xffff00ff;
    Val32 |= ((ULONG)Cck << 8);
    Rtl8Write32(Adapter, R8E_REG_TX_AGC_A_CCK1_MCS32, Val32);

    Val32 = Rtl8Read32(Adapter, R8E_REG_TX_AGC_B_CCK11_A_CCK2_11);
    Val32 &= 0xff;
    Val32 |= ((ULONG)Cck << 8) | ((ULONG)Cck << 16) | ((ULONG)Cck << 24);
    Rtl8Write32(Adapter, R8E_REG_TX_AGC_B_CCK11_A_CCK2_11, Val32);

    Base = Adapter->Ht40TxPower[Group];
    Ofdm = Base | ((ULONG)Base << 8) | ((ULONG)Base << 16) | ((ULONG)Base << 24);
    Rtl8Write32(Adapter, R8E_REG_TX_AGC_A_RATE18_06, Ofdm);
    Rtl8Write32(Adapter, R8E_REG_TX_AGC_A_RATE54_24, Ofdm);

    Mcs = Ofdm;
    Rtl8Write32(Adapter, R8E_REG_TX_AGC_A_MCS03_MCS00, Mcs);
    Rtl8Write32(Adapter, R8E_REG_TX_AGC_A_MCS07_MCS04, Mcs);
    Rtl8Write32(Adapter, R8E_REG_TX_AGC_A_MCS11_MCS08, Mcs);
    Rtl8Write32(Adapter, R8E_REG_TX_AGC_A_MCS15_MCS12, Mcs);
}

static
VOID
Rtl8LcCalibrate(
    _In_ PR8E_ADAPTER Adapter)
{
    ULONG Lstf, Val32, RfAMode;

    Lstf = Rtl8Read32(Adapter, R8E_REG_OFDM1_LSTF);
    if (Lstf & R8E_OFDM_LSTF_MASK)
    {
        Rtl8Write32(Adapter, R8E_REG_OFDM1_LSTF, Lstf & ~R8E_OFDM_LSTF_MASK);
        RfAMode = Rtl8ReadRf(Adapter, R8E_RF6052_REG_AC);
        Rtl8WriteRf(Adapter, R8E_RF6052_REG_AC, (RfAMode & 0x8ffff) | 0x10000);
    }
    else
    {
        Rtl8Write8(Adapter, R8E_REG_TXPAUSE, 0xff);
    }

    Val32 = Rtl8ReadRf(Adapter, R8E_RF6052_REG_MODE_AG);
    Val32 |= 0x08000;
    Rtl8WriteRf(Adapter, R8E_RF6052_REG_MODE_AG, Val32);
    Rtl8Sleep(100);

    if (Lstf & R8E_OFDM_LSTF_MASK)
    {
        Rtl8Write32(Adapter, R8E_REG_OFDM1_LSTF, Lstf);
        Rtl8WriteRf(Adapter, R8E_RF6052_REG_AC, RfAMode);
    }
    else
    {
        Rtl8Write8(Adapter, R8E_REG_TXPAUSE, 0x00);
    }
}

static
ULONG
Rtl8IqkPathA(
    _In_ PR8E_ADAPTER Adapter)
{
    ULONG RegEac, RegE94, RegE9c;

    Rtl8Write32(Adapter, R8E_REG_TX_IQK_TONE_A, 0x10008c1c);
    Rtl8Write32(Adapter, R8E_REG_RX_IQK_TONE_A, 0x30008c1c);
    Rtl8Write32(Adapter, R8E_REG_TX_IQK_PI_A, 0x8214032a);
    Rtl8Write32(Adapter, R8E_REG_RX_IQK_PI_A, 0x28160000);
    Rtl8Write32(Adapter, R8E_REG_IQK_AGC_RSP, 0x00462911);
    Rtl8Write32(Adapter, R8E_REG_IQK_AGC_PTS, 0xf9000000);
    Rtl8Write32(Adapter, R8E_REG_IQK_AGC_PTS, 0xf8000000);
    Rtl8Sleep(10);

    RegEac = Rtl8Read32(Adapter, R8E_REG_RX_POWER_AFTER_IQK_A_2);
    RegE94 = Rtl8Read32(Adapter, R8E_REG_TX_POWER_BEFORE_IQK_A);
    RegE9c = Rtl8Read32(Adapter, R8E_REG_TX_POWER_AFTER_IQK_A);
    if (!(RegEac & (1UL << 28)) &&
        (RegE94 & 0x03ff0000) != 0x01420000 &&
        (RegE9c & 0x03ff0000) != 0x00420000)
    {
        return 0x01;
    }
    return 0;
}

static
ULONG
Rtl8RxIqkPathA(
    _In_ PR8E_ADAPTER Adapter)
{
    ULONG RegEa4, RegEac, RegE94, RegE9c, Val32;

    Rtl8Modify(Adapter, R8E_REG_FPGA0_IQK, 0xffffff00, 0);
    Rtl8WriteRf(Adapter, R8E_RF6052_REG_WE_LUT, 0x800a0);
    Rtl8WriteRf(Adapter, R8E_RF6052_REG_RCK_OS, 0x30000);
    Rtl8WriteRf(Adapter, R8E_RF6052_REG_TXPA_G1, 0x0000f);
    Rtl8WriteRf(Adapter, R8E_RF6052_REG_TXPA_G2, 0xf117b);
    Rtl8Modify(Adapter, R8E_REG_FPGA0_IQK, 0xffffff00, 0x808000);
    Rtl8Write32(Adapter, R8E_REG_TX_IQK, 0x01007c00);
    Rtl8Write32(Adapter, R8E_REG_RX_IQK, 0x81004800);

    Rtl8Write32(Adapter, R8E_REG_TX_IQK_TONE_A, 0x10008c1c);
    Rtl8Write32(Adapter, R8E_REG_RX_IQK_TONE_A, 0x30008c1c);
    Rtl8Write32(Adapter, R8E_REG_TX_IQK_PI_A, 0x82160804);
    Rtl8Write32(Adapter, R8E_REG_RX_IQK_PI_A, 0x28160000);
    Rtl8Write32(Adapter, R8E_REG_IQK_AGC_RSP, 0x0046a911);
    Rtl8Write32(Adapter, R8E_REG_IQK_AGC_PTS, 0xf9000000);
    Rtl8Write32(Adapter, R8E_REG_IQK_AGC_PTS, 0xf8000000);
    Rtl8Sleep(10);

    RegEac = Rtl8Read32(Adapter, R8E_REG_RX_POWER_AFTER_IQK_A_2);
    RegE94 = Rtl8Read32(Adapter, R8E_REG_TX_POWER_BEFORE_IQK_A);
    RegE9c = Rtl8Read32(Adapter, R8E_REG_TX_POWER_AFTER_IQK_A);
    if (!(RegEac & (1UL << 28)) &&
        (RegE94 & 0x03ff0000) != 0x01420000 &&
        (RegE9c & 0x03ff0000) != 0x00420000)
    {
        ULONG Result = 0x01;
        Val32 = 0x80007c00 | (RegE94 & 0x03ff0000) | ((RegE9c >> 16) & 0x03ff);
        Rtl8Write32(Adapter, R8E_REG_TX_IQK, Val32);

        Rtl8Modify(Adapter, R8E_REG_FPGA0_IQK, 0xffffff00, 0);
        Rtl8WriteRf(Adapter, R8E_RF6052_REG_WE_LUT, 0x800a0);
        Rtl8WriteRf(Adapter, R8E_RF6052_REG_RCK_OS, 0x30000);
        Rtl8WriteRf(Adapter, R8E_RF6052_REG_TXPA_G1, 0x0000f);
        Rtl8WriteRf(Adapter, R8E_RF6052_REG_TXPA_G2, 0xf7ffa);
        Rtl8Modify(Adapter, R8E_REG_FPGA0_IQK, 0xffffff00, 0x808000);
        Rtl8Write32(Adapter, R8E_REG_RX_IQK, 0x01004800);
        Rtl8Write32(Adapter, R8E_REG_TX_IQK_TONE_A, 0x30008c1c);
        Rtl8Write32(Adapter, R8E_REG_RX_IQK_TONE_A, 0x10008c1c);
        Rtl8Write32(Adapter, R8E_REG_TX_IQK_PI_A, 0x82160c05);
        Rtl8Write32(Adapter, R8E_REG_RX_IQK_PI_A, 0x28160c05);
        Rtl8Write32(Adapter, R8E_REG_IQK_AGC_RSP, 0x0046a911);
        Rtl8Write32(Adapter, R8E_REG_IQK_AGC_PTS, 0xf9000000);
        Rtl8Write32(Adapter, R8E_REG_IQK_AGC_PTS, 0xf8000000);
        Rtl8Sleep(10);

        RegEac = Rtl8Read32(Adapter, R8E_REG_RX_POWER_AFTER_IQK_A_2);
        RegEa4 = Rtl8Read32(Adapter, R8E_REG_RX_POWER_BEFORE_IQK_A_2);
        if (!(RegEac & (1UL << 27)) &&
            (RegEa4 & 0x03ff0000) != 0x01320000 &&
            (RegEac & 0x03ff0000) != 0x00360000)
        {
            Result |= 0x02;
        }
        return Result;
    }
    return 0;
}

static
VOID
Rtl8IqkCalibrateOnce(
    _In_ PR8E_ADAPTER Adapter,
    _In_ int Result[4][8],
    _In_ ULONG T)
{
    static const USHORT AddaRegs[16] =
    {
        0x085c, 0x0e6c, 0x0e70, 0x0e74, 0x0e78, 0x0e7c, 0x0e80, 0x0e84,
        0x0e88, 0x0e8c, 0x0ed0, 0x0ed4, 0x0ed8, 0x0edc, 0x0ee0, 0x0eec
    };
    static const USHORT MacRegs[4] = { 0x0522, 0x0550, 0x0551, 0x0040 };
    static const USHORT BbRegs[9] =
    {
        0x0c04, 0x0c08, 0x0874, 0x0b68, 0x0b6c, 0x0870, 0x0860, 0x0864, 0x0a04
    };
    ULONG i, Val32, PathOk = 0;

    if (T == 0)
    {
        for (i = 0; i < 16; i++)
            Adapter->AddBackup[i] = Rtl8Read32(Adapter, AddaRegs[i]);
        for (i = 0; i < 4; i++)
            Adapter->MacBackup[i] = i == 3 ? Rtl8Read32(Adapter, MacRegs[i]) :
                                            Rtl8Read8(Adapter, MacRegs[i]);
        for (i = 0; i < 9; i++)
            Adapter->BbBackup[i] = Rtl8Read32(Adapter, BbRegs[i]);
    }

    Rtl8Write32(Adapter, AddaRegs[0], 0x0b1b25a0);
    for (i = 1; i < 16; i++)
        Rtl8Write32(Adapter, AddaRegs[i], 0x0bdb25a0);

    if (T == 0)
        Adapter->PiEnabled = (Rtl8Read32(Adapter, R8E_REG_FPGA0_XA_HSSI_PARM1) & R8E_FPGA0_HSSI_PARM1_PI) != 0;
    if (!Adapter->PiEnabled)
    {
        Rtl8Write32(Adapter, R8E_REG_FPGA0_XA_HSSI_PARM1, 0x01000100);
        Rtl8Write32(Adapter, R8E_REG_FPGA0_XB_HSSI_PARM1, 0x01000100);
    }

    Rtl8Write8(Adapter, MacRegs[0], 0x3f);
    Rtl8Write8(Adapter, MacRegs[1], (UCHAR)(Adapter->MacBackup[1] & ~(1UL << 3)));
    Rtl8Write8(Adapter, MacRegs[2], (UCHAR)(Adapter->MacBackup[2] & ~(1UL << 3)));
    Rtl8Write8(Adapter, MacRegs[3], (UCHAR)(Adapter->MacBackup[3] & ~(1UL << 5)));

    Val32 = Rtl8Read32(Adapter, R8E_REG_CCK0_AFE_SETTING);
    Val32 &= ~0x0f000000;
    Val32 |= 0x0f000000;
    Rtl8Write32(Adapter, R8E_REG_CCK0_AFE_SETTING, Val32);

    Rtl8Write32(Adapter, R8E_REG_OFDM0_TRX_PATH_ENABLE, 0x03a05600);
    Rtl8Write32(Adapter, R8E_REG_OFDM0_TR_MUX_PAR, 0x000800e4);
    Rtl8Write32(Adapter, R8E_REG_FPGA0_XCD_RF_SW_CTRL, 0x22204000);
    Val32 = Rtl8Read32(Adapter, R8E_REG_FPGA0_XAB_RF_SW_CTRL);
    Val32 |= R8E_FPGA0_RF_PAPE | (R8E_FPGA0_RF_PAPE << R8E_FPGA0_RF_BD_CTRL_SHIFT);
    Rtl8Write32(Adapter, R8E_REG_FPGA0_XAB_RF_SW_CTRL, Val32);
    Val32 = Rtl8Read32(Adapter, R8E_REG_FPGA0_XA_RF_INT_OE);
    Val32 &= ~(1UL << 10);
    Rtl8Write32(Adapter, R8E_REG_FPGA0_XA_RF_INT_OE, Val32);
    Val32 = Rtl8Read32(Adapter, R8E_REG_FPGA0_XB_RF_INT_OE);
    Val32 &= ~(1UL << 10);
    Rtl8Write32(Adapter, R8E_REG_FPGA0_XB_RF_INT_OE, Val32);
    Rtl8Write32(Adapter, R8E_REG_CONFIG_ANT_A, 0x0f600000);

    Rtl8Modify(Adapter, R8E_REG_FPGA0_IQK, 0xffffff00, 0x808000);
    Rtl8Write32(Adapter, R8E_REG_TX_IQK, 0x01007c00);
    Rtl8Write32(Adapter, R8E_REG_RX_IQK, 0x81004800);

    for (i = 0; i < 2; i++)
    {
        PathOk = Rtl8IqkPathA(Adapter);
        if (PathOk == 0x01)
        {
            Val32 = Rtl8Read32(Adapter, R8E_REG_TX_POWER_BEFORE_IQK_A);
            Result[T][0] = (int)((Val32 >> 16) & 0x3ff);
            Val32 = Rtl8Read32(Adapter, R8E_REG_TX_POWER_AFTER_IQK_A);
            Result[T][1] = (int)((Val32 >> 16) & 0x3ff);
            break;
        }
    }

    for (i = 0; i < 2; i++)
    {
        PathOk = Rtl8RxIqkPathA(Adapter);
        if (PathOk == 0x03)
        {
            Val32 = Rtl8Read32(Adapter, R8E_REG_RX_POWER_BEFORE_IQK_A_2);
            Result[T][2] = (int)((Val32 >> 16) & 0x3ff);
            Val32 = Rtl8Read32(Adapter, R8E_REG_RX_POWER_AFTER_IQK_A_2);
            Result[T][3] = (int)((Val32 >> 16) & 0x3ff);
            break;
        }
    }

    Rtl8Modify(Adapter, R8E_REG_FPGA0_IQK, 0xffffff00, 0);
    if (T == 0)
        return;

    if (!Adapter->PiEnabled)
    {
        Rtl8Write32(Adapter, R8E_REG_FPGA0_XA_HSSI_PARM1, 0x01000000);
        Rtl8Write32(Adapter, R8E_REG_FPGA0_XB_HSSI_PARM1, 0x01000000);
    }

    for (i = 0; i < 16; i++)
        Rtl8Write32(Adapter, AddaRegs[i], Adapter->AddBackup[i]);
    for (i = 0; i < 4; i++)
    {
        if (i < 3)
            Rtl8Write8(Adapter, MacRegs[i], (UCHAR)Adapter->MacBackup[i]);
        else
            Rtl8Write32(Adapter, MacRegs[i], Adapter->MacBackup[i]);
    }
    for (i = 0; i < 9; i++)
        Rtl8Write32(Adapter, BbRegs[i], Adapter->BbBackup[i]);

    Rtl8Write32(Adapter, R8E_REG_FPGA0_XA_LSSI_PARM, 0x00032ed3);
    Rtl8Write32(Adapter, R8E_REG_TX_IQK_TONE_A, 0x01008c00);
    Rtl8Write32(Adapter, R8E_REG_RX_IQK_TONE_A, 0x01008c00);
}

static
VOID
Rtl8FillIqkMatrixA(
    _In_ PR8E_ADAPTER Adapter,
    _In_ int Result[4][8],
    _In_ int Candidate,
    _In_ BOOLEAN TxOnly)
{
    ULONG OldVal, Val32, Reg;
    int X, Y;
    LONG Tmp;

    Val32 = Rtl8Read32(Adapter, R8E_REG_OFDM0_XA_TX_IQ_IMBALANCE);
    OldVal = Val32 >> 22;
    X = Result[Candidate][0];
    if (X & 0x200)
        X |= ~0x3ff;
    Tmp = (LONG)((X * OldVal) >> 8);
    Val32 = Rtl8Read32(Adapter, R8E_REG_OFDM0_XA_TX_IQ_IMBALANCE);
    Val32 &= ~0x3ffUL;
    Val32 |= (ULONG)Tmp & 0x3ff;
    Rtl8Write32(Adapter, R8E_REG_OFDM0_XA_TX_IQ_IMBALANCE, Val32);

    Val32 = Rtl8Read32(Adapter, R8E_REG_OFDM0_ENERGY_CCA_THRES);
    Val32 &= ~(1UL << 31);
    if (((X * OldVal) >> 7) & 0x1)
        Val32 |= (1UL << 31);
    Rtl8Write32(Adapter, R8E_REG_OFDM0_ENERGY_CCA_THRES, Val32);

    Y = Result[Candidate][1];
    if (Y & 0x200)
        Y |= ~0x3ff;
    Tmp = (LONG)((Y * OldVal) >> 8);
    Val32 = Rtl8Read32(Adapter, R8E_REG_OFDM0_XC_TX_AFE);
    Val32 &= ~0xf0000000UL;
    Val32 |= (((ULONG)Tmp & 0x3c0) >> 6) << 28;
    Rtl8Write32(Adapter, R8E_REG_OFDM0_XC_TX_AFE, Val32);

    Val32 = Rtl8Read32(Adapter, R8E_REG_OFDM0_XA_TX_IQ_IMBALANCE);
    Val32 &= ~0x003f0000UL;
    Val32 |= ((ULONG)Tmp & 0x3f) << 16;
    Rtl8Write32(Adapter, R8E_REG_OFDM0_XA_TX_IQ_IMBALANCE, Val32);

    Val32 = Rtl8Read32(Adapter, R8E_REG_OFDM0_ENERGY_CCA_THRES);
    Val32 &= ~(1UL << 29);
    if (((Y * OldVal) >> 7) & 0x1)
        Val32 |= (1UL << 29);
    Rtl8Write32(Adapter, R8E_REG_OFDM0_ENERGY_CCA_THRES, Val32);

    if (TxOnly)
        return;

    Reg = (ULONG)Result[Candidate][2];
    Val32 = Rtl8Read32(Adapter, R8E_REG_OFDM0_XA_RX_IQ_IMBALANCE);
    Val32 &= ~0x3ffUL;
    Val32 |= Reg & 0x3ff;
    Rtl8Write32(Adapter, R8E_REG_OFDM0_XA_RX_IQ_IMBALANCE, Val32);

    Reg = (ULONG)Result[Candidate][3] & 0x3f;
    Val32 = Rtl8Read32(Adapter, R8E_REG_OFDM0_XA_RX_IQ_IMBALANCE);
    Val32 &= ~0xfc00UL;
    Val32 |= (Reg << 10) & 0xfc00;
    Rtl8Write32(Adapter, R8E_REG_OFDM0_XA_RX_IQ_IMBALANCE, Val32);

    Reg = ((ULONG)Result[Candidate][3] >> 6) & 0xf;
    Val32 = Rtl8Read32(Adapter, R8E_REG_OFDM0_RX_IQ_EXT_ANTA);
    Val32 &= ~0xf0000000UL;
    Val32 |= Reg << 28;
    Rtl8Write32(Adapter, R8E_REG_OFDM0_RX_IQ_EXT_ANTA, Val32);
}

static
VOID
Rtl8IqkCalibrate(
    _In_ PR8E_ADAPTER Adapter)
{
    static const USHORT BbRecoveryRegs[9] =
    {
        0x0c14, 0x0c1c, 0x0c4c, 0x0c78, 0x0c80, 0x0c88, 0x0c94, 0x0c9c, 0x0ca0
    };
    int Result[4][8];
    int Candidate = 0;
    ULONG i;

    RtlZeroMemory(Result, sizeof(Result));
    Rtl8IqkCalibrateOnce(Adapter, Result, 0);
    Rtl8IqkCalibrateOnce(Adapter, Result, 1);

    if (Result[1][0] == 0 && Result[1][2] == 0)
        Candidate = 0;
    else
        Candidate = 1;

    if (Result[Candidate][0] != 0)
        Rtl8FillIqkMatrixA(Adapter, Result, Candidate, Result[Candidate][2] == 0);

    for (i = 0; i < 9; i++)
        Adapter->BbRecoveryBackup[i] = Rtl8Read32(Adapter, BbRecoveryRegs[i]);
}

static
VOID
Rtl8InitAggregation(
    _In_ PR8E_ADAPTER Adapter)
{
    UCHAR AggCtrl, UsbSpec;

    UsbSpec = Rtl8Read8(Adapter, R8E_REG_USB_SPECIAL_OPTION);
    UsbSpec &= (UCHAR)~R8E_USB_SPEC_USB_AGG_ENABLE;
    Rtl8Write8(Adapter, R8E_REG_USB_SPECIAL_OPTION, UsbSpec);

    AggCtrl = Rtl8Read8(Adapter, R8E_REG_TRXDMA_CTRL);
    AggCtrl &= (UCHAR)~R8E_TRXDMA_CTRL_RXDMA_AGG_EN;
    Rtl8Write8(Adapter, R8E_REG_TRXDMA_CTRL, AggCtrl);
}

static
VOID
Rtl8SetMacAddress(
    _In_ PR8E_ADAPTER Adapter)
{
    ULONG i;

    for (i = 0; i < R8E_ADDRESS_LENGTH; i++)
        Rtl8Write8(Adapter, (USHORT)(R8E_REG_MACID + i), Adapter->CurrentAddress[i]);
}

VOID
Rtl8SetBssid(
    _In_ PR8E_ADAPTER Adapter,
    _In_reads_bytes_opt_(R8E_ADDRESS_LENGTH) const UCHAR* Bssid)
{
    static const UCHAR Zero[R8E_ADDRESS_LENGTH] = { 0 };
    ULONG i;

    if (!Bssid)
        Bssid = Zero;

    KeWaitForSingleObject(&Adapter->RegisterLock, Executive, KernelMode, FALSE, NULL);
    for (i = 0; i < R8E_ADDRESS_LENGTH; i++)
        Rtl8Write8(Adapter, (USHORT)(R8E_REG_BSSID + i), Bssid[i]);
    KeReleaseMutex(&Adapter->RegisterLock, FALSE);
}

static
VOID
Rtl8H2cMediaStatus(
    _In_ PR8E_ADAPTER Adapter,
    _In_ BOOLEAN Connected)
{
    ULONG Mbox, Retry, Data = 0;
    UCHAR Val8;

    KeWaitForSingleObject(&Adapter->RegisterLock, Executive, KernelMode, FALSE, NULL);
    Mbox = 0;
    for (Retry = 0; Retry < 100; Retry++)
    {
        Val8 = Rtl8Read8(Adapter, R8E_REG_HMTFR);
        if ((Val8 & (1U << Mbox)) == 0)
            break;
    }
    if (Retry < 100)
    {
        Data = 0x01;
        Data |= (Connected ? 1UL : 0UL) << 8;
        Data |= 0UL << 16;
        Rtl8Write32(Adapter, (USHORT)(R8E_REG_HMBOX_0 + Mbox * 4), Data);
    }
    KeReleaseMutex(&Adapter->RegisterLock, FALSE);
}

VOID
Rtl8SetAssociated(
    _In_ PR8E_ADAPTER Adapter,
    _In_ BOOLEAN Associated,
    _In_ USHORT BeaconInterval)
{
    UCHAR Val8;

    KeWaitForSingleObject(&Adapter->RegisterLock, Executive, KernelMode, FALSE, NULL);
    if (Associated)
    {
        Rtl8Write8(Adapter, R8E_REG_BCN_MAX_ERR, 0xff);
        Rtl8Write16(Adapter, R8E_REG_BCN_PSR_RPT,
                    (USHORT)(0xc000 | (Adapter->AssociationId & 0x3fff)));
    }
    else
    {
        Val8 = Rtl8Read8(Adapter, R8E_REG_BEACON_CTRL);
        Val8 |= R8E_BEACON_DISABLE_TSF_UPDATE;
        Rtl8Write8(Adapter, R8E_REG_BEACON_CTRL, Val8);
    }
    KeReleaseMutex(&Adapter->RegisterLock, FALSE);
    Rtl8H2cMediaStatus(Adapter, Associated);
    UNREFERENCED_PARAMETER(BeaconInterval);
}

static
VOID
Rtl8SetTxPause(
    _In_ PR8E_ADAPTER Adapter,
    _In_ BOOLEAN Pause)
{
    Rtl8Write8(Adapter, R8E_REG_TXPAUSE, Pause ? 0xff : 0x00);
}

VOID
Rtl8SetChannel(
    _In_ PR8E_ADAPTER Adapter,
    _In_ ULONG Channel)
{
    ULONG Val32;
    UCHAR OpMode;

    if (Channel < 1 || Channel > 14)
        return;

    KeWaitForSingleObject(&Adapter->RegisterLock, Executive, KernelMode, FALSE, NULL);
    Rtl8SetTxPause(Adapter, TRUE);

    OpMode = Rtl8Read8(Adapter, R8E_REG_BW_OPMODE);
    OpMode |= R8E_BW_OPMODE_20MHZ;
    Rtl8Write8(Adapter, R8E_REG_BW_OPMODE, OpMode);

    Val32 = Rtl8Read32(Adapter, R8E_REG_FPGA0_RF_MODE);
    Val32 &= ~R8E_FPGA_RF_MODE;
    Rtl8Write32(Adapter, R8E_REG_FPGA0_RF_MODE, Val32);
    Val32 = Rtl8Read32(Adapter, R8E_REG_FPGA1_RF_MODE);
    Val32 &= ~R8E_FPGA_RF_MODE;
    Rtl8Write32(Adapter, R8E_REG_FPGA1_RF_MODE, Val32);

    Val32 = Rtl8Read32(Adapter, R8E_REG_CCK0_SYSTEM);
    Val32 &= ~R8E_CCK0_SIDEBAND;
    Rtl8Write32(Adapter, R8E_REG_CCK0_SYSTEM, Val32);

    Val32 = Rtl8Read32(Adapter, R8E_REG_OFDM1_LSTF);
    Val32 &= ~R8E_OFDM_LSTF_PRIME_CH_MASK;
    Rtl8Write32(Adapter, R8E_REG_OFDM1_LSTF, Val32);

    Val32 = Rtl8Read32(Adapter, R8E_REG_FPGA0_POWER_SAVE);
    Val32 &= ~(R8E_FPGA0_PS_LOWER_CHANNEL | R8E_FPGA0_PS_UPPER_CHANNEL);
    Rtl8Write32(Adapter, R8E_REG_FPGA0_POWER_SAVE, Val32);

    Val32 = Rtl8ReadRf(Adapter, R8E_RF6052_REG_MODE_AG);
    Val32 &= ~R8E_MODE_AG_CHANNEL_MASK;
    Val32 |= Channel;
    Val32 &= ~R8E_MODE_AG_BW_MASK;
    Val32 |= R8E_MODE_AG_BW_20MHZ;
    Rtl8WriteRf(Adapter, R8E_RF6052_REG_MODE_AG, Val32);

    Rtl8SetTxPower(Adapter, Channel);
    Adapter->CurrentChannel = Channel;
    Rtl8SetTxPause(Adapter, FALSE);
    KeReleaseMutex(&Adapter->RegisterLock, FALSE);
    Rtl8Sleep(1);
}

VOID
Rtl8SetRxFilter(
    _In_ PR8E_ADAPTER Adapter,
    _In_ BOOLEAN Scanning)
{
    ULONG Rcr;

    UNREFERENCED_PARAMETER(Scanning);
    Rcr = R8E_RCR_ACCEPT_PHYS_MATCH |
          R8E_RCR_ACCEPT_MCAST |
          R8E_RCR_ACCEPT_BCAST |
          R8E_RCR_ACCEPT_MGMT_FRAME |
          R8E_RCR_ACCEPT_DATA_FRAME |
          R8E_RCR_HTC_LOC_CTRL |
          R8E_RCR_APPEND_PHYSTAT |
          R8E_RCR_APPEND_ICV |
          R8E_RCR_APPEND_MIC;
    KeWaitForSingleObject(&Adapter->RegisterLock, Executive, KernelMode, FALSE, NULL);
    Rtl8Write32(Adapter, R8E_REG_RCR, Rcr);
    Rtl8Write16(Adapter, R8E_REG_RXFLTMAP0, 0xffff);
    Rtl8Write16(Adapter, R8E_REG_RXFLTMAP1, 0x0400);
    Rtl8Write16(Adapter, R8E_REG_RXFLTMAP2, 0xffff);
    KeReleaseMutex(&Adapter->RegisterLock, FALSE);
}

static
VOID
Rtl8CamWriteEntry(
    _In_ PR8E_ADAPTER Adapter,
    _In_ ULONG CamIndex,
    _In_ UCHAR CipherSuite,
    _In_ UCHAR KeyIndex,
    _In_ BOOLEAN GroupKey,
    _In_reads_bytes_(R8E_ADDRESS_LENGTH) const UCHAR* Mac,
    _In_reads_bytes_(16) const UCHAR* Key)
{
    ULONG Ctrl, Val32, Cmd, Addr;
    int j, i;

    Addr = CamIndex << R8E_CAM_CMD_KEY_SHIFT;
    Ctrl = ((ULONG)CipherSuite << 2) | (KeyIndex & 3) | R8E_CAM_WRITE_VALID;
    if (GroupKey)
        Ctrl |= (1UL << 6);

    for (j = 5; j >= 0; j--)
    {
        if (j == 0)
        {
            Val32 = Ctrl | ((ULONG)Mac[0] << 16) | ((ULONG)Mac[1] << 24);
        }
        else if (j == 1)
        {
            Val32 = Mac[2] | ((ULONG)Mac[3] << 8) |
                    ((ULONG)Mac[4] << 16) | ((ULONG)Mac[5] << 24);
        }
        else
        {
            i = (j - 2) << 2;
            Val32 = Key[i] | ((ULONG)Key[i + 1] << 8) |
                    ((ULONG)Key[i + 2] << 16) | ((ULONG)Key[i + 3] << 24);
        }
        Rtl8Write32(Adapter, R8E_REG_CAM_WRITE, Val32);
        Cmd = R8E_CAM_CMD_POLLING | R8E_CAM_CMD_WRITE | (Addr + (ULONG)j);
        Rtl8Write32(Adapter, R8E_REG_CAM_CMD, Cmd);
        Rtl8StallUs(100);
    }
}

NTSTATUS
Rtl8InstallKey(
    _In_ PR8E_ADAPTER Adapter,
    _In_ BOOLEAN Pairwise,
    _In_ ULONG KeyIndex,
    _In_ ULONG Cipher,
    _In_reads_bytes_(KeyLength) const UCHAR* Key,
    _In_ ULONG KeyLength,
    _In_reads_bytes_opt_(R8E_ADDRESS_LENGTH) const UCHAR* Peer)
{
    static const UCHAR ZeroMac[R8E_ADDRESS_LENGTH] = { 0 };
    UCHAR CamKey[16], Suite, Mac[R8E_ADDRESS_LENGTH];
    ULONG Slot = MAXULONG, i;
    USHORT Cr;

    if (KeyIndex > 3 || KeyLength > 32)
        return STATUS_INVALID_PARAMETER;

    if (Cipher == R8E_CIPHER_AES)
        Suite = 4;
    else if (Cipher == R8E_CIPHER_TKIP)
        Suite = 2;
    else if (Cipher == R8E_CIPHER_WEP64)
        Suite = 1;
    else if (Cipher == R8E_CIPHER_WEP128)
        Suite = 5;
    else
        return STATUS_NOT_SUPPORTED;

    RtlZeroMemory(CamKey, sizeof(CamKey));
    RtlCopyMemory(CamKey, Key, min(KeyLength, sizeof(CamKey)));
    if (Pairwise)
        RtlCopyMemory(Mac, Peer ? Peer : Adapter->ConnectedBssid, R8E_ADDRESS_LENGTH);
    else
        RtlCopyMemory(Mac, Peer ? Peer : Adapter->ConnectedBssid, R8E_ADDRESS_LENGTH);
    if (RtlCompareMemory(Mac, ZeroMac, R8E_ADDRESS_LENGTH) == R8E_ADDRESS_LENGTH)
        RtlCopyMemory(Mac, Adapter->CurrentAddress, R8E_ADDRESS_LENGTH);

    KeWaitForSingleObject(&Adapter->RegisterLock, Executive, KernelMode, FALSE, NULL);
    for (i = 0; i < 32; i++)
    {
        if ((Adapter->CamMap & (1UL << i)) == 0)
        {
            Slot = i;
            break;
        }
    }
    if (Slot == MAXULONG)
    {
        KeReleaseMutex(&Adapter->RegisterLock, FALSE);
        return STATUS_INSUFFICIENT_RESOURCES;
    }

    Adapter->CamMap |= (1UL << Slot);
    Rtl8CamWriteEntry(Adapter, Slot, Suite, (UCHAR)(Pairwise ? 0 : KeyIndex),
                      !Pairwise, Mac, CamKey);

    Cr = Rtl8Read16(Adapter, R8E_REG_CR);
    Cr |= (USHORT)R8E_CR_SECURITY_ENABLE;
    Rtl8Write16(Adapter, R8E_REG_CR, Cr);
    Rtl8Write8(Adapter, R8E_REG_SECURITY_CFG,
               (UCHAR)(R8E_SEC_CFG_TX_SEC_ENABLE | R8E_SEC_CFG_RX_SEC_ENABLE |
                       R8E_SEC_CFG_TX_USE_DEFKEY | R8E_SEC_CFG_RX_USE_DEFKEY |
                       R8E_SEC_CFG_TXBC_USE_DEFKEY | R8E_SEC_CFG_RXBC_USE_DEFKEY));
    KeReleaseMutex(&Adapter->RegisterLock, FALSE);

    NdisAcquireSpinLock(&Adapter->Lock);
    if (Pairwise)
    {
        Adapter->PairwiseCamIndex = Slot;
        Adapter->PairwiseKeyIndex = KeyIndex;
        Adapter->PairwiseTxPn = 0;
        Adapter->PairwiseCipher = Cipher;
        Adapter->PairwiseKeyInstalled = TRUE;
    }
    else
    {
        Adapter->GroupCamIndex[KeyIndex] = Slot;
        Adapter->GroupKeyIndex = KeyIndex;
        Adapter->GroupTxPn[KeyIndex] = 0;
        Adapter->GroupCipher = Cipher;
        Adapter->GroupKeyInstalled = TRUE;
    }
    NdisReleaseSpinLock(&Adapter->Lock);

    RtlSecureZeroMemory(CamKey, sizeof(CamKey));
    return STATUS_SUCCESS;
}

VOID
Rtl8RemoveKeys(
    _In_ PR8E_ADAPTER Adapter)
{
    ULONG i;

    NdisAcquireSpinLock(&Adapter->Lock);
    Adapter->PairwiseKeyInstalled = FALSE;
    Adapter->PairwiseTxPn = 0;
    Adapter->GroupKeyInstalled = FALSE;
    Adapter->GroupKeyIndex = 0;
    RtlZeroMemory(Adapter->GroupTxPn, sizeof(Adapter->GroupTxPn));
    Adapter->MgmtKeyValid = FALSE;
    NdisReleaseSpinLock(&Adapter->Lock);
    Adapter->IgtkValid = FALSE;
    RtlSecureZeroMemory(Adapter->MgmtTk, sizeof(Adapter->MgmtTk));
    RtlSecureZeroMemory(Adapter->Igtk, sizeof(Adapter->Igtk));
    RtlZeroMemory(Adapter->GroupKeyValid, sizeof(Adapter->GroupKeyValid));
    RtlSecureZeroMemory(Adapter->GroupKey, sizeof(Adapter->GroupKey));

    KeWaitForSingleObject(&Adapter->RegisterLock, Executive, KernelMode, FALSE, NULL);
    for (i = 0; i < 32; i++)
    {
        if (Adapter->CamMap & (1UL << i))
        {
            Rtl8Write32(Adapter, R8E_REG_CAM_WRITE, 0);
            Rtl8Write32(Adapter, R8E_REG_CAM_CMD,
                        R8E_CAM_CMD_POLLING | R8E_CAM_CMD_WRITE |
                        (i << R8E_CAM_CMD_KEY_SHIFT));
            Rtl8StallUs(100);
        }
    }
    Adapter->CamMap = 0;
    Rtl8Write32(Adapter, R8E_REG_CAM_WRITE, 0);
    Rtl8Write32(Adapter, R8E_REG_CAM_CMD, R8E_CAM_CMD_POLLING | R8E_CAM_CMD_WRITE | (1UL << 30));
    KeReleaseMutex(&Adapter->RegisterLock, FALSE);

}

static
VOID
Rtl8ConfigRcr(
    _In_ PR8E_ADAPTER Adapter)
{
    ULONG Val32;

    Val32 = R8E_RCR_ACCEPT_PHYS_MATCH | R8E_RCR_ACCEPT_MCAST | R8E_RCR_ACCEPT_BCAST |
            R8E_RCR_ACCEPT_MGMT_FRAME | R8E_RCR_HTC_LOC_CTRL |
            R8E_RCR_APPEND_PHYSTAT | R8E_RCR_APPEND_ICV |
            R8E_RCR_APPEND_MIC;
    Rtl8Write32(Adapter, R8E_REG_RCR, Val32);
    Rtl8Write32(Adapter, R8E_REG_MAR, 0xffffffff);
    Rtl8Write32(Adapter, R8E_REG_MAR + 4, 0xffffffff);
    Rtl8Write16(Adapter, R8E_REG_RXFLTMAP0, 0xffff);
    Rtl8Write16(Adapter, R8E_REG_RXFLTMAP1, 0x0400);
    Rtl8Write16(Adapter, R8E_REG_RXFLTMAP2, 0xffff);
}

NTSTATUS
Rtl8HardwareInitialize(
    _In_ PR8E_ADAPTER Adapter)
{
    ULONG SysCfg, Val32;
    UCHAR Val8;
    USHORT Val16;
    NTSTATUS Status;
    BOOLEAN MacPower;

    SysCfg = Rtl8Read32(Adapter, R8E_REG_SYS_CFG);
    Adapter->ChipCut = (SysCfg >> 12) & 0xf;
    if ((SysCfg & (1UL << 23)) || Adapter->ChipCut == 8)
    {
        DPRINT1("RTL8188EU: unsupported chip revision 0x%08lx\n", SysCfg);
        return STATUS_NOT_SUPPORTED;
    }

    Status = Rtl8ReadEfuse(Adapter);
    if (!NT_SUCCESS(Status))
    {
        DPRINT1("RTL8188EU: efuse read failed 0x%08lx\n", Status);
        return Status;
    }
    Rtl8ParseEfuse(Adapter);

    Val8 = Rtl8Read8(Adapter, R8E_REG_CR);
    Val16 = Rtl8Read16(Adapter, R8E_REG_SYS_CLKR);
    MacPower = (Val8 != 0xea) && (Val16 & R8E_SYS_CLK_MAC_CLK_ENABLE);

    Status = Rtl8PowerOn(Adapter);
    if (!NT_SUCCESS(Status))
    {
        DPRINT1("RTL8188EU: power on failed 0x%08lx\n", Status);
        return Status;
    }

    if (!MacPower)
        Rtl8InitQueueReservedPage(Adapter);
    Rtl8InitQueuePriority(Adapter);

    Rtl8Write16(Adapter, R8E_REG_TRXFF_BNDY + 2, 0x25ff);

    Status = Rtl8LoadFirmware(Adapter);
    if (!NT_SUCCESS(Status))
    {
        DPRINT1("RTL8188EU: firmware load failed 0x%08lx\n", Status);
        return Status;
    }

    Rtl8InitMac(Adapter);
    Rtl8InitPhyBb(Adapter);
    Rtl8InitPhyRf(Adapter);
    Rtl8SetCrystalCap(Adapter, Adapter->DefaultCrystalCap);

    Val32 = R8E_FPGA0_RF_TRSW | R8E_FPGA0_RF_TRSWB |
            R8E_FPGA0_RF_ANTSW | R8E_FPGA0_RF_ANTSWB |
            ((R8E_FPGA0_RF_ANTSW | R8E_FPGA0_RF_ANTSWB) << R8E_FPGA0_RF_BD_CTRL_SHIFT) |
            R8E_FPGA0_RF_PAPE |
            (R8E_FPGA0_RF_PAPE << R8E_FPGA0_RF_BD_CTRL_SHIFT);
    Rtl8Write32(Adapter, R8E_REG_FPGA0_XAB_RF_SW_CTRL, Val32);

    if (!MacPower)
    {
        Val8 = (UCHAR)(R8E_LLT_TOTAL_PAGES + 1);
        Rtl8Write8(Adapter, R8E_REG_TXPKTBUF_BCNQ_BDNY, Val8);
        Rtl8Write8(Adapter, R8E_REG_TXPKTBUF_MGQ_BDNY, Val8);
        Rtl8Write8(Adapter, R8E_REG_TXPKTBUF_WMAC_LBK_BF_HD, Val8);
        Rtl8Write8(Adapter, R8E_REG_TRXFF_BNDY, Val8);
        Rtl8Write8(Adapter, R8E_REG_TDECTRL + 1, Val8);

        Rtl8Write8(Adapter, R8E_REG_PBP, 0x11);

        Status = Rtl8InitLlt(Adapter);
        if (!NT_SUCCESS(Status))
            return Status;

        Rtl8UsbQuirks(Adapter);
    }

    Rtl8Write8(Adapter, R8E_REG_RX_DRVINFO_SZ, 4);
    Rtl8Write32(Adapter, R8E_REG_HISR0, 0xffffffff);
    Rtl8Write32(Adapter, R8E_REG_HIMR0, R8E_IMR0_PSTIMEOUT | R8E_IMR0_TBDER |
                R8E_IMR0_CPWM | R8E_IMR0_CPWM2);
    Rtl8Write32(Adapter, R8E_REG_HIMR1, R8E_IMR1_TXERR | R8E_IMR1_RXERR |
                R8E_IMR1_TXFOVW | R8E_IMR1_RXFOVW);
    Val8 = Rtl8Read8(Adapter, R8E_REG_USB_SPECIAL_OPTION);
    Val8 |= R8E_USB_SPEC_INT_BULK_SELECT;
    Rtl8Write8(Adapter, R8E_REG_USB_SPECIAL_OPTION, Val8);

    Rtl8ConfigRcr(Adapter);

    Val32 = Rtl8Read32(Adapter, R8E_REG_RESPONSE_RATE_SET);
    Val32 &= ~R8E_RESPONSE_RATE_BITMAP_ALL;
    Val32 |= R8E_RESPONSE_RATE_RRSR_CCK_1M;
    Rtl8Write32(Adapter, R8E_REG_RESPONSE_RATE_SET, Val32);

    Rtl8Write16(Adapter, R8E_REG_SPEC_SIFS, 0x0a10);
    Rtl8Write16(Adapter, R8E_REG_RETRY_LIMIT, 0x3030);
    Rtl8Write16(Adapter, R8E_REG_MAC_SPEC_SIFS, 0x100a);
    Rtl8Write16(Adapter, R8E_REG_SIFS_CCK, 0x100a);
    Rtl8Write16(Adapter, R8E_REG_SIFS_OFDM, 0x100a);
    Rtl8Write32(Adapter, R8E_REG_EDCA_BE_PARAM, 0x005ea42b);
    Rtl8Write32(Adapter, R8E_REG_EDCA_BK_PARAM, 0x0000a44f);
    Rtl8Write32(Adapter, R8E_REG_EDCA_VI_PARAM, 0x005ea324);
    Rtl8Write32(Adapter, R8E_REG_EDCA_VO_PARAM, 0x002fa226);
    Rtl8Write32(Adapter, R8E_REG_DARFRC, 0x00000000);
    Rtl8Write32(Adapter, R8E_REG_DARFRC + 4, 0x10080404);
    Rtl8Write32(Adapter, R8E_REG_RARFRC, 0x04030201);
    Rtl8Write32(Adapter, R8E_REG_RARFRC + 4, 0x08070605);
    Rtl8Write32(Adapter, R8E_REG_FWHW_TXQ_CTRL,
                Rtl8Read32(Adapter, R8E_REG_FWHW_TXQ_CTRL) | R8E_FWHW_TXQ_CTRL_AMPDU_RETRY);
    Rtl8Write8(Adapter, R8E_REG_ACKTO, 0x40);
    Rtl8Write16(Adapter, R8E_REG_BEACON_CTRL,
                (USHORT)(R8E_BEACON_DISABLE_TSF_UPDATE | (R8E_BEACON_DISABLE_TSF_UPDATE << 8)));
    Rtl8Write16(Adapter, R8E_REG_TBTT_PROHIBIT, 0x6404);
    Rtl8Write8(Adapter, R8E_REG_DRIVER_EARLY_INT, 5);
    Rtl8Write8(Adapter, R8E_REG_BEACON_DMA_TIME, 2);
    Rtl8Write16(Adapter, R8E_REG_BEACON_TCFG, 0x660f);
    Rtl8InitAggregation(Adapter);
    Rtl8Write16(Adapter, R8E_REG_PKT_VO_VI_LIFE_TIME, 0x0400);
    Rtl8Write16(Adapter, R8E_REG_PKT_BE_BK_LIFE_TIME, 0x0400);
    Val32 = Rtl8Read32(Adapter, R8E_REG_FPGA0_RF_MODE);
    Val32 |= R8E_FPGA_RF_MODE_CCK | R8E_FPGA_RF_MODE_OFDM;
    Rtl8Write32(Adapter, R8E_REG_FPGA0_RF_MODE, Val32);
    Rtl8Write32(Adapter, R8E_REG_CAM_CMD, R8E_CAM_CMD_POLLING | (1UL << 30));

    Rtl8SetTxPower(Adapter, 1);
    Val8 = Rtl8Read8(Adapter, R8E_REG_LEDCFG2);
    Val8 |= R8E_LEDCFG2_DPDT_SELECT;
    Rtl8Write8(Adapter, R8E_REG_LEDCFG2, Val8);
    Rtl8Write8(Adapter, R8E_REG_HWSEQ_CTRL, 0xff);
    Rtl8Write32(Adapter, R8E_REG_BAR_MODE_CTRL, 0x0201ffff);
    Val8 = Rtl8Read8(Adapter, R8E_REG_GPIO_MUXCFG);
    Val8 &= (UCHAR)~0x20;
    Rtl8Write8(Adapter, R8E_REG_GPIO_MUXCFG, Val8);

    Rtl8LcCalibrate(Adapter);
    Rtl8IqkCalibrate(Adapter);
    Rtl8WriteRf(Adapter, R8E_RF6052_REG_T_METER_8723B, 0x37cf8);
    Rtl8Write8(Adapter, R8E_REG_NAV_UPPER, (UCHAR)((30000 + 127) / 128));
    Rtl8Write8(Adapter, 0xfe58, 0x00);
    Rtl8Write32(Adapter, R8E_REG_FWHW_TXQ_CTRL,
                Rtl8Read32(Adapter, R8E_REG_FWHW_TXQ_CTRL) | R8E_FWHW_TXQ_CTRL_XMIT_MGMT_ACK);

    Val8 = Rtl8Read8(Adapter, R8E_REG_MSR);
    Val8 &= 0xfc;
    Val8 |= 2;
    Rtl8Write8(Adapter, R8E_REG_MSR, Val8);

    Rtl8SetMacAddress(Adapter);
    Rtl8SetBssid(Adapter, NULL);
    Rtl8SetChannel(Adapter, 1);
    Rtl8SetRxFilter(Adapter, FALSE);
    Rtl8EnableRf(Adapter);
    Adapter->HardwareReady = TRUE;
    DPRINT1("RTL8188EU: hardware ready, cut %lu, MAC %02x:%02x:%02x:%02x:%02x:%02x\n",
            Adapter->ChipCut,
            Adapter->CurrentAddress[0], Adapter->CurrentAddress[1],
            Adapter->CurrentAddress[2], Adapter->CurrentAddress[3],
            Adapter->CurrentAddress[4], Adapter->CurrentAddress[5]);
    return STATUS_SUCCESS;
}

VOID
Rtl8HardwareShutdown(
    _In_ PR8E_ADAPTER Adapter)
{
    if (!Adapter->HardwareReady)
        return;

    Rtl8DisableRf(Adapter);
    Rtl8PowerOff(Adapter);
    Adapter->HardwareReady = FALSE;
}
