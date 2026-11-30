/*
 * PROJECT:     LiberNT Broadcom Bluetooth UART transport
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Broadcom H4 UART Bluetooth transport definitions
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#pragma once

#include <ntddk.h>
#include <wdf.h>
#include <ntstrsafe.h>
#define RESHUB_USE_HELPER_ROUTINES
#include <reshub.h>
#include <ntddser.h>
#include <gpio.h>
#include <bthxddi.h>

#define BCMH4_TAG                   'h4cB'
#define BCMH4_UART_BAUD             115200
#define BCMH4_UART_OPER_BAUD        3000000
#define BCMH4_READ_TIMEOUT_MS       20
#define BCMH4_COMMAND_TIMEOUT_MS    3000
#define BCMH4_MINIDRIVER_DELAY_MS   50
#define BCMH4_PATCH_BOOT_DELAY_MS   250
#define BCMH4_MAX_PAYLOAD           1024
#define BCMH4_MAX_FRAME             (4 + BCMH4_MAX_PAYLOAD)
#define BCMH4_MAX_QUEUED_PACKETS    64
#define BCMH4_MAX_ACL_IN            1021

#define BCMH4_PKT_COMMAND           0x01
#define BCMH4_PKT_ACL               0x02
#define BCMH4_PKT_SCO               0x03
#define BCMH4_PKT_EVENT             0x04

#define BCMH4_OP_RESET              0x0C03
#define BCMH4_OP_READ_LOCAL_VERSION 0x1001
#define BCMH4_OP_READ_BD_ADDR       0x1009
#define BCMH4_OP_WRITE_BD_ADDR      0xFC01
#define BCMH4_BD_ADDR_LENGTH        6
#define BCMH4_OP_DOWNLOAD_MINIDRV   0xFC2E
#define BCMH4_OP_UPDATE_BAUDRATE    0xFC18

#define BCMH4_FIRMWARE_DIRECTORY    L"\\SystemRoot\\System32\\drivers\\broadcom\\"
#define BCMH4_FIRMWARE_MAX_SIZE     (256 * 1024)

#define BCMH4_PDO_HARDWARE_ID       L"BCMH4BT\\RADIO"
#define BCMH4_PDO_DESCRIPTION       L"Broadcom Bluetooth Radio"
#define BCMH4_PDO_COMPATIBLE_ID     L"MS_BTHX_BTHMINI"

typedef struct _BCMH4_PACKET
{
    LIST_ENTRY Link;
    UCHAR Type;
    ULONG Length;
    UCHAR Data[ANYSIZE_ARRAY];
} BCMH4_PACKET, *PBCMH4_PACKET;

typedef struct _BCMH4_DEVICE
{
    WDFDEVICE Device;
    LARGE_INTEGER UartConnection;
    LARGE_INTEGER GpioConnection;
    BOOLEAN HasUart;
    BOOLEAN HasGpio;
    WDFIOTARGET Uart;
    WDFIOTARGET Gpio;
    PKTHREAD Thread;
    volatile BOOLEAN StopThread;

    KSPIN_LOCK Lock;
    KMUTEX WriteLock;

    UCHAR RxType;
    UCHAR RxFrame[BCMH4_MAX_FRAME];
    ULONG RxLength;
    ULONG RxNeeded;
    BOOLEAN RxHeaderDone;

    LIST_ENTRY RxPackets;
    ULONG RxPacketCount;
    KEVENT RxEvent;
    BOOLEAN Ready;
    WDFQUEUE EventQueue;
    WDFQUEUE AclQueue;
    WDFDEVICE Child;

    USHORT LmpSubversion;
    USHORT HciRevision;
    UCHAR PlatformAddress[BCMH4_BD_ADDR_LENGTH];
    BOOLEAN HavePlatformAddress;
    ULONG ControllerBaudRate;
} BCMH4_DEVICE, *PBCMH4_DEVICE;

WDF_DECLARE_CONTEXT_TYPE_WITH_NAME(BCMH4_DEVICE, BcmH4GetDevice)

typedef struct _BCMH4_PDO
{
    PBCMH4_DEVICE Parent;
} BCMH4_PDO, *PBCMH4_PDO;

WDF_DECLARE_CONTEXT_TYPE_WITH_NAME(BCMH4_PDO, BcmH4GetPdo)

ULONGLONG
BcmH4NowMs(VOID);

VOID
BcmH4Sleep(
    _In_ ULONG Milliseconds);

NTSTATUS
BcmH4Send(
    _In_ PBCMH4_DEVICE Dev,
    _In_ UCHAR Type,
    _In_reads_bytes_(Length) const UCHAR *Data,
    _In_ ULONG Length);

NTSTATUS
BcmH4Pump(
    _In_ PBCMH4_DEVICE Dev);

PBCMH4_PACKET
BcmH4TakePacket(
    _In_ PBCMH4_DEVICE Dev);

VOID
BcmH4ResetParser(
    _In_ PBCMH4_DEVICE Dev);

NTSTATUS
BcmH4HciCommand(
    _In_ PBCMH4_DEVICE Dev,
    _In_ USHORT Opcode,
    _In_reads_bytes_opt_(ParameterLength) const UCHAR *Parameters,
    _In_ UCHAR ParameterLength,
    _Out_writes_bytes_to_opt_(ResultSize, *ResultLength) PUCHAR Result,
    _In_ ULONG ResultSize,
    _Out_opt_ PULONG ResultLength);

typedef struct _BCMH4_CHIP
{
    USHORT LmpSubversion;
    PCWSTR PatchPath;
    PCWSTR HardwareId;
    PCWSTR Description;
    UCHAR DefaultAddress[BCMH4_BD_ADDR_LENGTH];
} BCMH4_CHIP;

const BCMH4_CHIP *
BcmH4FindChip(
    _In_ USHORT LmpSubversion);

VOID
BcmH4RestoreBaudRate(
    _In_ PBCMH4_DEVICE Dev);

NTSTATUS
BcmH4InitializeController(
    _In_ PBCMH4_DEVICE Dev);

NTSTATUS
BcmH4SetHostBaudRate(
    _In_ PBCMH4_DEVICE Dev,
    _In_ ULONG BaudRate);

VOID
BcmH4DeliverPackets(
    _In_ PBCMH4_DEVICE Dev);

VOID
BcmH4FlushPackets(
    _In_ PBCMH4_DEVICE Dev);

NTSTATUS
BcmH4CreatePdo(
    _In_ PBCMH4_DEVICE Dev);
