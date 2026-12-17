/*
 * PROJECT:     LiberNT Display Driver Model
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     The display target a VidPN source drives, between user mode (DisplayConfig) and dxgkrnl
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#pragma once

/*
 * Carried by D3DKMTEscape on an adapter handle, with Type set to
 * RXGK_ESCAPE_TARGET_INFO and the packet as the private data.  dxgkrnl
 * answers it itself; it never reaches the miniport.  The value lies outside
 * every D3DKMT_ESCAPETYPE Windows defines.  Only fixed-width fields, laid
 * out alike on x86, amd64 and ARM64.
 */
#define RXGK_ESCAPE_TARGET_INFO             0x52580002U

#define RXGK_TARGET_INFO_VERSION_1          1U

/* RXGK_TARGET_INFO_PACKET.Flags (out) */
#define RXGK_TARGET_INFO_CONNECTED          0x00000001U /* a monitor is detected on the target */
#define RXGK_TARGET_INFO_EDID               0x00000002U /* Edid holds the monitor's base EDID block */

typedef struct _RXGK_TARGET_INFO_PACKET
{
    UINT32 Size;                    /* sizeof(RXGK_TARGET_INFO_PACKET) */
    UINT32 Version;                 /* RXGK_TARGET_INFO_VERSION_1 */
    UINT32 VidPnSourceId;           /* in */
    UINT32 VidPnTargetId;           /* out: the first target the source drives in the committed topology */
    UINT32 OutputTechnology;        /* out: D3DKMDT_VIDEO_OUTPUT_TECHNOLOGY of the target */
    UINT32 ConnectorInstance;       /* out: DISPLAYCONFIG_TARGET_DEVICE_NAME.connectorInstance */
    UINT32 Flags;                   /* out: RXGK_TARGET_INFO_* */
    UINT32 Reserved;
    UINT8 Edid[128];                /* out */
} RXGK_TARGET_INFO_PACKET;

C_ASSERT(sizeof(RXGK_TARGET_INFO_PACKET) == 160);

/*
 * RXGK_ESCAPE_TARGET_ENUM lists the adapter's video outputs one by one,
 * driven or not, so user mode can offer the monitors outside the desktop.
 * Answered by dxgkrnl itself like RXGK_ESCAPE_TARGET_INFO. Each call returns
 * the output with the lowest target id at or above Index; the next call
 * passes that id plus one. No output left returns STATUS_NO_MORE_ENTRIES.
 */
#define RXGK_ESCAPE_TARGET_ENUM             0x52580003U

#define RXGK_TARGET_ENUM_VERSION_1          1U

typedef struct _RXGK_TARGET_ENUM_PACKET
{
    UINT32 Size;                    /* sizeof(RXGK_TARGET_ENUM_PACKET) */
    UINT32 Version;                 /* RXGK_TARGET_ENUM_VERSION_1 */
    UINT32 Index;                   /* in: the lowest target id to return, 0 for the first output */
    UINT32 VidPnTargetId;           /* out */
    UINT32 VidPnSourceId;           /* out: the source driving the target in the committed topology, or D3DDDI_ID_UNINITIALIZED */
    UINT32 OutputTechnology;        /* out: D3DKMDT_VIDEO_OUTPUT_TECHNOLOGY of the target */
    UINT32 ConnectorInstance;       /* out: DISPLAYCONFIG_TARGET_DEVICE_NAME.connectorInstance */
    UINT32 Flags;                   /* out: RXGK_TARGET_INFO_* */
    UINT8 Edid[128];                /* out */
} RXGK_TARGET_ENUM_PACKET;

C_ASSERT(sizeof(RXGK_TARGET_ENUM_PACKET) == 160);

/*
 * RXGK_ESCAPE_SOURCE_DEVICE names the \Device\VideoN display device of a
 * video present source, so user mode can find the GDI display of a source
 * that is not on the desktop. Answered by dxgkrnl itself; a source without a
 * display device returns STATUS_NOT_FOUND.
 */
#define RXGK_ESCAPE_SOURCE_DEVICE           0x52580004U

#define RXGK_SOURCE_DEVICE_VERSION_1        1U

typedef struct _RXGK_SOURCE_DEVICE_PACKET
{
    UINT32 Size;                    /* sizeof(RXGK_SOURCE_DEVICE_PACKET) */
    UINT32 Version;                 /* RXGK_SOURCE_DEVICE_VERSION_1 */
    UINT32 VidPnSourceId;           /* in */
    UINT32 DeviceNumber;            /* out: N of \Device\VideoN */
} RXGK_SOURCE_DEVICE_PACKET;

C_ASSERT(sizeof(RXGK_SOURCE_DEVICE_PACKET) == 16);

/*
 * RXGK_ESCAPE_TARGET_MONITOR names the device interface of the monitor on a
 * target, whether or not a source drives it. Answered by dxgkrnl itself; a
 * target without a monitor returns STATUS_NOT_FOUND.
 */
#define RXGK_ESCAPE_TARGET_MONITOR          0x52580005U

#define RXGK_TARGET_MONITOR_VERSION_1       1U

typedef struct _RXGK_TARGET_MONITOR_PACKET
{
    UINT32 Size;                    /* sizeof(RXGK_TARGET_MONITOR_PACKET) */
    UINT32 Version;                 /* RXGK_TARGET_MONITOR_VERSION_1 */
    UINT32 VidPnTargetId;           /* in */
    UINT32 Reserved;
    WCHAR InterfaceName[128];       /* out: the user-mode form, \\?\... */
} RXGK_TARGET_MONITOR_PACKET;

C_ASSERT(sizeof(RXGK_TARGET_MONITOR_PACKET) == 272);
