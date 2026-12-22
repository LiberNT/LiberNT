/*
 * PROJECT:     LiberNT Radeon WDDM graphics (Evergreen / Northern Islands)
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Private escape interface between radeon.sys and user-mode radeonkmt / Mesa r600
 * COPYRIGHT:   Copyright 2026 LiberNT Contributors
 */

#pragma once

#define RADEON_ESCAPE_MAGIC         0x5241444EUL /* 'RADN' */
#define RADEON_ESCAPE_ABI_VERSION   1

#define RADEON_ESCAPE_QUERY_INFO    1
#define RADEON_ESCAPE_DRM_IOCTL     2
#define RADEON_ESCAPE_DRM_MMAP      3
#define RADEON_ESCAPE_DRM_MUNMAP    4
#define RADEON_ESCAPE_PRESENT_BLIT  5
#define RADEON_ESCAPE_VRAM_PRESENT  6
#define RADEON_ESCAPE_SHARED_BO     7

#define RADEON_CAP_RENDER           0x00000001UL
#define RADEON_CAP_GOP_PRESENT      0x00000002UL
#define RADEON_CAP_VRAM_PRESENT     0x00000004UL

typedef struct _RADEON_ESCAPE_HEADER
{
    ULONG Magic;
    ULONG AbiVersion;
    ULONG Command;
    ULONG Size;
    LONG Status;
    ULONG Reserved;
} RADEON_ESCAPE_HEADER;

typedef struct _RADEON_ESCAPE_INFO
{
    RADEON_ESCAPE_HEADER Header;
    USHORT VendorId;
    USHORT DeviceId;
    USHORT SubsystemVendorId;
    USHORT SubsystemDeviceId;
    UCHAR RevisionId;
    UCHAR BusNumber;
    UCHAR DeviceNumber;
    UCHAR FunctionNumber;
    ULONG DomainNumber;
    ULONG Family;
    ULONG DriverReady;
    ULONG Caps;
    ULONG ScreenWidth;
    ULONG ScreenHeight;
    ULONG ScreenPitch;
    ULONG Reserved;
    ULONG64 VramSize;
    ULONG64 VisibleVramSize;
    ULONG64 GttSize;
} RADEON_ESCAPE_INFO;

typedef struct _RADEON_DRM_IOCTL_ESCAPE
{
    RADEON_ESCAPE_HEADER Header;
    ULONG Command;
    ULONG ArgumentSize;
    ULONG64 Argument;
} RADEON_DRM_IOCTL_ESCAPE;

typedef struct _RADEON_DRM_MAP_ESCAPE
{
    RADEON_ESCAPE_HEADER Header;
    ULONG64 Offset;
    ULONG64 Length;
    ULONG64 Address;
} RADEON_DRM_MAP_ESCAPE;

typedef struct _RADEON_PRESENT_BLIT_ESCAPE
{
    RADEON_ESCAPE_HEADER Header;
    ULONG64 UserPixels;
    LONG DstX;
    LONG DstY;
    ULONG Width;
    ULONG Height;
    ULONG SrcPitch;
    ULONG WaitBoHandle;
} RADEON_PRESENT_BLIT_ESCAPE;

#define RADEON_VRAM_PRESENT_ASYNC   0x00000001UL

typedef struct _RADEON_VRAM_PRESENT_ESCAPE
{
    RADEON_ESCAPE_HEADER Header;
    ULONG BoHandle;
    ULONG Width;
    ULONG Height;
    ULONG SrcPitch;
    ULONG Flags;
    ULONG Reserved;
    ULONG64 BoOffset;
} RADEON_VRAM_PRESENT_ESCAPE;

#define RADEON_SHARED_BO_ATTACH     1UL
#define RADEON_SHARED_BO_DETACH     2UL
#define RADEON_SHARED_BO_QUERY      3UL

typedef struct _RADEON_SHARED_BO_ESCAPE
{
    RADEON_ESCAPE_HEADER Header;
    ULONG Op;
    ULONG FlinkName;
    ULONG ConsumerCount;
    ULONG Reserved;
} RADEON_SHARED_BO_ESCAPE;

/* Out-of-band GEM flink metadata appended after SOFTGPU_SWD3D_ALLOCATION_DATA
 * in WDDM allocation PrivateDriverData (never stored inside pixel memory). */
#define RADEON_SWD3D_FLINK_MAGIC    0x4B4E4C46UL /* 'FLNK' */
#define RADEON_SWD3D_FLINK_VERSION  1UL
