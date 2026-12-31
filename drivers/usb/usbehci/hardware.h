/*
 * PROJECT:     ReactOS USB EHCI Miniport Driver
 * LICENSE:     GPL-2.0+ (https://spdx.org/licenses/GPL-2.0+)
 * PURPOSE:     USBEHCI hardware declarations
 * COPYRIGHT:   Copyright 2017-2018 Vadim Galyant <vgal@rambler.ru>
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

/* 2.2, the capability registers. All are read as dwords */
typedef struct _EHCI_CAPABILITY_REGISTERS
{
    ULONG LengthAndVersion;
    ULONG Structure;
    ULONG Capability;
    ULONG PortRoute[2];
} EHCI_CAPABILITY_REGISTERS, *PEHCI_CAPABILITY_REGISTERS;

#define EHCI_CAP_LENGTH(LengthAndVersion) ((LengthAndVersion) & 0xFF)

/* 2.2.3, HCSPARAMS */
#define EHCI_HCS_PORT_COUNT(Structure)          ((Structure) & 0xF)
#define EHCI_HCS_PORT_POWER_CONTROL             0x00000010
#define EHCI_HCS_PORT_ROUTE_RULES               0x00000080
#define EHCI_HCS_PORTS_PER_COMPANION(Structure) (((Structure) >> 8) & 0xF)
#define EHCI_HCS_COMPANION_COUNT(Structure)     (((Structure) >> 12) & 0xF)
#define EHCI_HCS_DEBUG_PORT(Structure)          (((Structure) >> 20) & 0xF)

/* 2.2.4, HCCPARAMS */
#define EHCI_HCC_EXTENDED_CAPABILITIES(Capability) (((Capability) >> 8) & 0xFF)
#define EHCI_HCC_LINK_POWER_MANAGEMENT             0x00020000

/* 2.1.7, USBLEGSUP in the configuration space */
#define EHCI_LEGACY_CAPABILITY_ID     0x00000001
#define EHCI_LEGACY_BIOS_OWNED        0x00010000
#define EHCI_LEGACY_OS_OWNED          0x01000000
#define EHCI_EXTENDED_ID(Value)       ((Value) & 0xFF)
#define EHCI_EXTENDED_NEXT(Value)     (((Value) >> 8) & 0xFF)
#define EHCI_FIRST_EXTENDED_CAPABILITY 0x40

/* 2.1.4 */
#define EHCI_FLADJ_CONFIG_OFFSET 0x61

/* 2.3, the operational registers */
typedef struct _EHCI_OPERATIONAL_REGISTERS
{
    ULONG Command;
    ULONG Status;
    ULONG InterruptEnable;
    ULONG FrameIndex;
    ULONG SegmentSelector;
    ULONG PeriodicListBase;
    ULONG AsyncListBase;
    ULONG Reserved[9];
    ULONG ConfigFlag;
    ULONG PortControl[15];
} EHCI_OPERATIONAL_REGISTERS, *PEHCI_OPERATIONAL_REGISTERS;

C_ASSERT(sizeof(EHCI_OPERATIONAL_REGISTERS) == 0x80);

/* 2.3.1, USBCMD */
#define EHCI_CMD_RUN             0x00000001
#define EHCI_CMD_RESET           0x00000002
#define EHCI_CMD_PERIODIC_ENABLE 0x00000010
#define EHCI_CMD_ASYNC_ENABLE    0x00000020
#define EHCI_CMD_DOORBELL        0x00000040
#define EHCI_CMD_LIGHT_RESET     0x00000080
#define EHCI_CMD_PARK_COUNT      0x00000300
#define EHCI_CMD_PARK_ENABLE     0x00000800
#define EHCI_CMD_THRESHOLD       0x00FF0000
#define EHCI_CMD_ONE_MICROFRAME  0x00010000

/* 2.3.2, USBSTS. The lower six bits are cleared by writing 1, and the bits of USBINTR (2.3.3) are the same */
#define EHCI_STS_INTERRUPT     0x00000001
#define EHCI_STS_ERROR         0x00000002
#define EHCI_STS_PORT_CHANGE   0x00000004
#define EHCI_STS_ROLLOVER      0x00000008
#define EHCI_STS_SYSTEM_ERROR  0x00000010
#define EHCI_STS_ASYNC_ADVANCE 0x00000020
#define EHCI_STS_INTERRUPTS    0x0000003F
#define EHCI_STS_HALTED        0x00001000
#define EHCI_STS_PERIODIC      0x00004000
#define EHCI_STS_ASYNC         0x00008000

/* 2.3.4, FRINDEX counts microframes, and the upper bits select the frame list entry */
#define EHCI_MICROFRAMES       8
#define EHCI_FRAME_LIST_LENGTH 1024
#define EHCI_FRAME_MASK        0x7FF

/* 2.3.8 */
#define EHCI_CONFIG_FLAG_CONFIGURED 0x00000001

/* 2.3.9, PORTSC. Writing 1 clears a change bit */
#define EHCI_PORT_CONNECTED          0x00000001
#define EHCI_PORT_CONNECT_CHANGE     0x00000002
#define EHCI_PORT_ENABLED            0x00000004
#define EHCI_PORT_ENABLE_CHANGE      0x00000008
#define EHCI_PORT_OVERCURRENT        0x00000010
#define EHCI_PORT_OVERCURRENT_CHANGE 0x00000020
#define EHCI_PORT_RESUME             0x00000040
#define EHCI_PORT_SUSPENDED          0x00000080
#define EHCI_PORT_RESET              0x00000100
#define EHCI_PORT_LINE_STATUS        0x00000C00
#define EHCI_PORT_LINE_K             0x00000400
#define EHCI_PORT_POWER              0x00001000
#define EHCI_PORT_COMPANION          0x00002000
#define EHCI_PORT_CHANGES (EHCI_PORT_CONNECT_CHANGE | EHCI_PORT_ENABLE_CHANGE | EHCI_PORT_OVERCURRENT_CHANGE)

/* Hosts with an integrated transaction translator, see tdi.h */
#define EHCI_TDI_PORTSC_SPEED_SHIFT 26
#define EHCI_TDI_PORTSC_SPEED_MASK  3
#define EHCI_TDI_PORT_SPEED_FULL    0
#define EHCI_TDI_PORT_SPEED_LOW     1
#define EHCI_TDI_PORT_SPEED_HIGH    2

#define EHCI_TDI_USBMODE            0x68
#define EHCI_TDI_LPM_USBMODE        0xC8
#define EHCI_TDI_LPM_HOSTPC         0x84
#define EHCI_TDI_HOSTPC_SPEED_SHIFT 25
#define EHCI_TDI_USBMODE_CM_MASK    3
#define EHCI_TDI_USBMODE_CM_HOST    3

/* 3.1, the link pointers of the schedules and of the queues */
#define EHCI_LINK_TERMINATE 0x00000001
#define EHCI_LINK_QUEUE     0x00000002
#define EHCI_LINK_ADDRESS   0xFFFFFFE0

/* 3.5, a queue element transfer descriptor. The upper halves of the addresses are read only by 64-bit controllers */
#define EHCI_TD_PAGES 5

typedef struct _EHCI_QUEUE_TD EHCI_QUEUE_TD, *PEHCI_QUEUE_TD;
struct _EHCI_QUEUE_TD
{
    ULONG NextTD;
    ULONG AlternateNextTD;
    ULONG Token;
    ULONG Buffer[EHCI_TD_PAGES];
    ULONG BufferHigh[EHCI_TD_PAGES];
};

C_ASSERT(sizeof(EHCI_QUEUE_TD) == 13 * sizeof(ULONG));

/* 3.5.3, the token */
#define EHCI_TOKEN_PING              0x00000001
#define EHCI_TOKEN_MISSED_MICROFRAME 0x00000004
#define EHCI_TOKEN_TRANSACTION_ERROR 0x00000008
#define EHCI_TOKEN_BABBLE            0x00000010
#define EHCI_TOKEN_BUFFER_ERROR      0x00000020
#define EHCI_TOKEN_HALTED            0x00000040
#define EHCI_TOKEN_ACTIVE            0x00000080
#define EHCI_TOKEN_OUT               0x00000000
#define EHCI_TOKEN_IN                0x00000100
#define EHCI_TOKEN_SETUP             0x00000200
#define EHCI_TOKEN_THREE_ERRORS      0x00000C00
#define EHCI_TOKEN_INTERRUPT         0x00008000
#define EHCI_TOKEN_LENGTH(Bytes)     ((ULONG)(Bytes) << 16)
#define EHCI_TOKEN_BYTES(Token)      (((Token) >> 16) & 0x7FFF)
#define EHCI_TOKEN_DATA1             0x80000000

/* 3.6, a queue head: the endpoint, and a copy of the descriptor that the controller works on */
typedef struct _EHCI_QUEUE_HEAD EHCI_QUEUE_HEAD, *PEHCI_QUEUE_HEAD;
struct _EHCI_QUEUE_HEAD
{
    ULONG HorizontalLink;
    ULONG Endpoint;
    ULONG Capabilities;
    ULONG CurrentTD;
    EHCI_QUEUE_TD Overlay;
};

C_ASSERT(sizeof(EHCI_QUEUE_HEAD) == 17 * sizeof(ULONG));

/* 3.6.1, the endpoint */
#define EHCI_QH_DEVICE_ADDRESS(Address) ((ULONG)(Address) & 0x7F)
#define EHCI_QH_ENDPOINT_NUMBER(Number) (((ULONG)(Number) & 0xF) << 8)
#define EHCI_QH_FULL_SPEED              0x00000000
#define EHCI_QH_LOW_SPEED               0x00001000
#define EHCI_QH_HIGH_SPEED              0x00002000
#define EHCI_QH_TOGGLE_FROM_TD          0x00004000
#define EHCI_QH_LIST_HEAD               0x00008000
#define EHCI_QH_MAX_PACKET(Length)      (((ULONG)(Length) & 0x7FF) << 16)
#define EHCI_QH_SPLIT_CONTROL           0x08000000

/* 3.6.2, its capabilities */
#define EHCI_QH_START_MASK(Mask)    ((ULONG)(Mask) & 0xFF)
#define EHCI_QH_COMPLETE_MASK(Mask) (((ULONG)(Mask) & 0xFF) << 8)
#define EHCI_QH_HUB(Address)        (((ULONG)(Address) & 0x7F) << 16)
#define EHCI_QH_PORT(Number)        (((ULONG)(Number) & 0x7F) << 23)
#define EHCI_QH_ONE_TRANSACTION     0x40000000
