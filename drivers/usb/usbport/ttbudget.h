/*
 * PROJECT:     LiberNT USB Port Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Budget of the transaction translators in USB 2.0 hubs
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

/* USB 2.0, chapters 5 and 11; bus times are in bytes of the speed that a name tells */
#define USB2_FRAMES          32
#define USB2_MICROFRAMES     8
#define USB2_MAX_MICROFRAMES (USB2_FRAMES * USB2_MICROFRAMES)
#define USB2_PREV_MICROFRAME 0xFF

#define USB2_MAX_MICROFRAME_ALLOCATION        7000
#define USB2_CONTROLLER_DELAY                 100
#define USB2_FS_MAX_PERIODIC_ALLOCATION       1157 /* 90% of the 1500 bytes of a frame, with bit stuffing */
#define USB2_FS_SOF_TIME                      6
#define USB2_HUB_DELAY                        30
#define USB2_MAX_FS_LS_TRANSACTIONS_IN_UFRAME 16
#define USB2_FS_RAW_BYTES_IN_MICROFRAME       188

#define USB2_LS_INTERRUPT_OVERHEAD          117
#define USB2_FS_INTERRUPT_OVERHEAD          13
#define USB2_FS_ISOCHRONOUS_OVERHEAD        9
#define USB2_HS_INTERRUPT_OUT_OVERHEAD      45
#define USB2_HS_INTERRUPT_IN_OVERHEAD       25
#define USB2_HS_ISOCHRONOUS_OUT_OVERHEAD    38
#define USB2_HS_ISOCHRONOUS_IN_OVERHEAD     18
#define USB2_HS_SS_INTERRUPT_OUT_OVERHEAD   58
#define USB2_HS_SS_INTERRUPT_IN_OVERHEAD    39
#define USB2_HS_CS_INTERRUPT_OUT_OVERHEAD   36
#define USB2_HS_CS_INTERRUPT_IN_OVERHEAD    38
#define USB2_HS_SS_ISOCHRONOUS_OUT_OVERHEAD 58
#define USB2_HS_SS_ISOCHRONOUS_IN_OVERHEAD  39
#define USB2_HS_CS_ISOCHRONOUS_IN_OVERHEAD  38

#define USB2_TT_EXTENSION_FLAG_DELETED 1

typedef union _USB2_TT_ENDPOINT_PARAMS
{
    struct
    {
        ULONG TransferType : 4;
        ULONG Direction : 1;
        ULONG DeviceSpeed : 2;
        ULONG EndpointMoved : 1;
        ULONG Reserved : 24;
    };
    ULONG AsULONG;
} USB2_TT_ENDPOINT_PARAMS;

C_ASSERT(sizeof(USB2_TT_ENDPOINT_PARAMS) == sizeof(ULONG));

typedef union _USB2_TT_ENDPOINT_NUMS
{
    struct
    {
        ULONG NumStarts : 4;
        ULONG NumCompletes : 4;
        ULONG Reserved : 24;
    };
    ULONG AsULONG;
} USB2_TT_ENDPOINT_NUMS;

C_ASSERT(sizeof(USB2_TT_ENDPOINT_NUMS) == sizeof(ULONG));

typedef struct _USB2_TT_ENDPOINT
{
    PUSB2_TT Tt;
    PUSBPORT_ENDPOINT Endpoint;
    PUSB2_TT_ENDPOINT NextTtEndpoint;
    USB2_TT_ENDPOINT_PARAMS TtEndpointParams;
    USB2_TT_ENDPOINT_NUMS Nums;
    BOOL IsPromoted;
    USHORT MaxPacketSize;
    USHORT PreviosPeriod;
    USHORT Period;
    USHORT ActualPeriod;
    USHORT CalcBusTime;
    USHORT StartTime;
    USHORT Reserved2;
    UCHAR StartFrame;
    UCHAR StartMicroframe;
} USB2_TT_ENDPOINT;

typedef struct _USB2_FRAME_BUDGET
{
    PUSB2_TT_ENDPOINT IsoEndpoint;
    PUSB2_TT_ENDPOINT IntEndpoint;
    PUSB2_TT_ENDPOINT AltEndpoint;
    USHORT TimeUsed;
    USHORT Reserved2;
} USB2_FRAME_BUDGET;

typedef struct _USB2_TT
{
    PUSB2_HC_EXTENSION HcExtension;
    ULONG DelayTime;
    ULONG MaxTime;
    USB2_TT_ENDPOINT IntEndpoint[USB2_FRAMES];
    USB2_TT_ENDPOINT IsoEndpoint[USB2_FRAMES];
    USB2_FRAME_BUDGET FrameBudget[USB2_FRAMES];
    ULONG NumStartSplits[USB2_FRAMES][USB2_MICROFRAMES];
    ULONG TimeCS[USB2_FRAMES][USB2_MICROFRAMES];
} USB2_TT;

typedef struct _USB2_TT_EXTENSION
{
    PDEVICE_OBJECT RootHubPdo;
    ULONG Flags;
    ULONG BusBandwidth;
    ULONG Bandwidth[USB2_FRAMES];
    ULONG MaxBandwidth;
    ULONG MinBandwidth;
    USHORT DeviceAddress;
    USHORT TtNumber;
    LIST_ENTRY EndpointList; /* TtLink of the endpoints, guarded by TtSpinLock */
    LIST_ENTRY Link;
    USB2_TT Tt;
} USB2_TT_EXTENSION;

typedef struct _USB2_HC_EXTENSION
{
    ULONG MaxHsBusAllocation;
    ULONG HcDelayTime;
    ULONG TimeUsed[USB2_FRAMES][USB2_MICROFRAMES];
    USB2_TT HcTt;
} USB2_HC_EXTENSION;

typedef struct _USB2_REBALANCE
{
    PUSB2_TT_ENDPOINT RebalanceEndpoint[USB2_FRAMES - 2];
} USB2_REBALANCE, *PUSB2_REBALANCE;
