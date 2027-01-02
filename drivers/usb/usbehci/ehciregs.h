/*
 * PROJECT:     LiberNT driver for USB 2.0 host controllers
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Registers and memory formats of EHCI 1.0, with the names of the specification
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#pragma once

/* 2.2: capability registers */
#define CAPLENGTH                   0x00
#define HCSPARAMS                   0x04
#define HCSPARAMS_N_PORTS(Value)    ((Value) & 15)
#define HCSPARAMS_PPC               (1u << 4)
#define HCSPARAMS_PRR               (1u << 7)
#define HCSPARAMS_N_PCC(Value)      (((Value) >> 8) & 15)
#define HCSPARAMS_N_CC(Value)       (((Value) >> 12) & 15)
#define HCSPARAMS_DEBUG_N(Value)    (((Value) >> 20) & 15)
#define HCCPARAMS                   0x08
#define HCCPARAMS_EECP(Value)       (((Value) >> 8) & 255)
#define HCSP_PORTROUTE              0x0C

/* 2.3: operational registers, CAPLENGTH bytes further on */
#define USBCMD                      0x00
#define USBCMD_RS                   (1u << 0)
#define USBCMD_HCRESET              (1u << 1)
#define USBCMD_PSE                  (1u << 4)
#define USBCMD_ASE                  (1u << 5)
#define USBCMD_IAAD                 (1u << 6)
#define USBCMD_ASPM                 (11u << 8)
#define USBCMD_ITC(Microframes)     ((Microframes) << 16)
#define USBSTS                      0x04
#define USBSTS_USBINT               (1u << 0)
#define USBSTS_USBERRINT            (1u << 1)
#define USBSTS_PCD                  (1u << 2)
#define USBSTS_FLR                  (1u << 3)
#define USBSTS_HSE                  (1u << 4)
#define USBSTS_IAA                  (1u << 5)
#define USBSTS_EVENTS               63u
#define USBSTS_HCHALTED             (1u << 12)
#define USBSTS_PSS                  (1u << 14)
#define USBSTS_ASS                  (1u << 15)
#define USBINTR                     0x08
#define FRINDEX                     0x0C
#define FRINDEX_FRAME               (1u << 3)
#define FRINDEX_FRAMES              0x7FFu
#define CTRLDSSEGMENT               0x10
#define PERIODICLISTBASE            0x14
#define ASYNCLISTADDR               0x18
#define CONFIGFLAG                  0x40
#define CONFIGFLAG_CF               (1u << 0)
#define PORTSC(Number)              (0x40 + 4 * (Number))
#define PORTSC_CCS                  (1u << 0)
#define PORTSC_CSC                  (1u << 1)
#define PORTSC_PED                  (1u << 2)
#define PORTSC_PEDC                 (1u << 3)
#define PORTSC_OCA                  (1u << 4)
#define PORTSC_OCC                  (1u << 5)
#define PORTSC_FPR                  (1u << 6)
#define PORTSC_SUSPEND              (1u << 7)
#define PORTSC_PR                   (1u << 8)
#define PORTSC_LS(Value)            (((Value) >> 10) & 3)
#define PORTSC_LS_K                 1
#define PORTSC_PP                   (1u << 12)
#define PORTSC_PO                   (1u << 13)

/* 2.1.7 and 2.1.8: the semaphores and the interrupts of the firmware, in the configuration space */
#define CAPABILITY_ID(Value)        ((Value) & 255)
#define CAPABILITY_NEXT(Value)      (((Value) >> 8) & 255)
#define USBLEGSUP_ID                1
#define USBLEGSUP_BIOS_OWNED        (1u << 16)
#define USBLEGSUP_BIOS_OWNED_BYTE   2
#define USBLEGSUP_OS_OWNED_BYTE     3
#define USBLEGCTLSTS                4
#define USBLEGCTLSTS_CLEAR          (7u << 29)

/* 3.1 and 3.6: what stands in a link of a schedule */
#define LINK_QH                     (1u << 1)
#define LINK_END                    (1u << 0)

/* 3.5.3: the token of a transfer descriptor, and of a queue head */
#define QTD_PING                    (1u << 0)
#define QTD_SPLIT                   (1u << 1)
#define QTD_MISSED                  (1u << 2)
#define QTD_BABBLE                  (1u << 4)
#define QTD_BUFFER_ERROR            (1u << 5)
#define QTD_HALTED                  (1u << 6)
#define QTD_ACTIVE                  (1u << 7)
#define QTD_OUT                     (0u << 8)
#define QTD_IN                      (1u << 8)
#define QTD_SETUP                   (2u << 8)
#define QTD_PID                     (3u << 8)
#define QTD_CERR                    (3u << 10)
#define QTD_IOC                     (1u << 15)
#define QTD_BYTES(Count)            ((Count) << 16)
#define QTD_BYTES_LEFT(Token)       (((Token) >> 16) & 0x7FFF)
#define QTD_TOGGLE                  (1u << 31)
#define QTD_PAGES                   5

/* 3.6.3: in the second and the third page of a queue head, while a split transaction is under way */
#define QTD_SPLIT_PROGRESS          0xFFu
#define QTD_SPLIT_FRAME             0xFFFu

/* 3.6.2: the endpoint that a queue head stands for */
#define QH_ENDPOINT(Number)         ((Number) << 8)
#define QH_FULL_SPEED               (0u << 12)
#define QH_LOW_SPEED                (1u << 12)
#define QH_HIGH_SPEED               (2u << 12)
#define QH_DTC                      (1u << 14)
#define QH_H                        (1u << 15)
#define QH_PACKET(Size)             ((Size) << 16)
#define QH_C                        (1u << 27)
#define QH_RL(Count)                ((Count) << 28)
#define QH_COMPLETION_MASK(Mask)    ((Mask) << 8)
#define QH_HUB(Address)             ((Address) << 16)
#define QH_PORT(Number)             ((Number) << 23)
#define QH_MULT(Count)              ((Count) << 30)

#define FRAME_LIST_LENGTH           1024

/* The part that a descriptor and a queue head have in common, the controller copies it from one to the other */
typedef struct _EHCI_WORK
{
    ULONG Next;
    ULONG Alternate;
    ULONG Token;
    ULONG Page[QTD_PAGES];
    ULONG PageHigh[QTD_PAGES];
} EHCI_WORK;

typedef struct _EHCI_QTD
{
    EHCI_WORK Work;
    /* For the driver: how much of the transfer is done behind this slot, 0 when it has no data. The controller does not look here */
    ULONG End;
    ULONG Unused[2];
} EHCI_QTD;
typedef volatile EHCI_QTD *PEHCI_QTD;

typedef struct _EHCI_QH
{
    ULONG Link;
    ULONG Endpoint;
    ULONG Schedule;
    ULONG Current;
    EHCI_WORK Work;
    ULONG Unused[15];
} EHCI_QH;
typedef volatile EHCI_QH *PEHCI_QH;

C_ASSERT(sizeof(EHCI_WORK) == 52);
C_ASSERT(sizeof(EHCI_QTD) == 64);
C_ASSERT(FIELD_OFFSET(EHCI_QH, Work) == 16);
C_ASSERT(sizeof(EHCI_QH) == 128);
