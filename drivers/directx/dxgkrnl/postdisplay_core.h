/*
 * PROJECT:     LiberNT DirectX Graphics Kernel
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Transaction state for POST display ownership handoff rollback
 * COPYRIGHT:   Copyright 2026 Ahmed Arif <arif.ing@outlook.com>
 */

#ifndef _DXGK_POSTDISPLAY_CORE_H_
#define _DXGK_POSTDISPLAY_CORE_H_

#include <ntddk.h>
#include <dispmprt.h>

typedef enum _DXGK_POST_DISPLAY_COMPLETION_ACTION
{
    DxgkPostDisplayCompletionNone = 0,
    DxgkPostDisplayCompletionCommit,
    DxgkPostDisplayCompletionRollback,
    DxgkPostDisplayCompletionDefer
} DXGK_POST_DISPLAY_COMPLETION_ACTION;

typedef struct _DXGK_POST_DISPLAY_HANDOFF_CORE
{
    BOOLEAN FallbackStopped;
} DXGK_POST_DISPLAY_HANDOFF_CORE, *PDXGK_POST_DISPLAY_HANDOFF_CORE;

FORCEINLINE
BOOLEAN
DxgkPostDisplayCoreArm(
    _Inout_ PDXGK_POST_DISPLAY_HANDOFF_CORE Core)
{
    if (Core->FallbackStopped)
        return FALSE;
    Core->FallbackStopped = TRUE;
    return TRUE;
}

FORCEINLINE
DXGK_POST_DISPLAY_COMPLETION_ACTION
DxgkPostDisplayCoreComplete(
    _Inout_ PDXGK_POST_DISPLAY_HANDOFF_CORE Core,
    _In_ NTSTATUS StartStatus,
    _In_ BOOLEAN Restartable)
{
    if (!Core->FallbackStopped)
        return DxgkPostDisplayCompletionNone;
    if (!NT_SUCCESS(StartStatus) && !Restartable)
        return DxgkPostDisplayCompletionDefer;
    Core->FallbackStopped = FALSE;
    if (!NT_SUCCESS(StartStatus))
        return DxgkPostDisplayCompletionRollback;
    return DxgkPostDisplayCompletionCommit;
}

FORCEINLINE
BOOLEAN
DxgkPostDisplayCoreFirmwareScanout(
    _In_ BOOLEAN DisplayOnlyDriver,
    _In_ BOOLEAN VidPnCommitted)
{
    return DisplayOnlyDriver || !VidPnCommitted;
}

/* A display-only driver that presents is committed at start even over a firmware mode; only one without PresentDisplayOnly keeps the firmware scanout */
FORCEINLINE
BOOLEAN
DxgkPostDisplayCoreDisplayOnlyCommitsAtStart(
    _In_ BOOLEAN FirmwareModeKnown,
    _In_ BOOLEAN PresentsDisplayOnly)
{
    return !FirmwareModeKnown || PresentsDisplayOnly;
}

/* Who may hold the boot display, weakest first: a holder gives way to a stronger claimant. */
typedef enum _DXGK_POST_DISPLAY_ROLE
{
    DxgkPostDisplayRoleNone = 0,
    DxgkPostDisplayRoleFallback,
    DxgkPostDisplayRoleBasicDisplay,
    DxgkPostDisplayRoleMiniport
} DXGK_POST_DISPLAY_ROLE;

typedef enum _DXGK_POST_DISPLAY_CLAIM
{
    DxgkPostDisplayClaimEmpty = 0,
    DxgkPostDisplayClaimTakeOver,
    DxgkPostDisplayClaimFramebuffer
} DXGK_POST_DISPLAY_CLAIM;

FORCEINLINE
DXGK_POST_DISPLAY_ROLE
DxgkPostDisplayCoreRole(
    _In_ BOOLEAN HasMiniport,
    _In_ BOOLEAN BasicDisplayDriver,
    _In_ BOOLEAN RootFallback)
{
    ASSERT(!BasicDisplayDriver || HasMiniport);
    ASSERT(!RootFallback || BasicDisplayDriver);

    if (!HasMiniport)
        return DxgkPostDisplayRoleNone;
    if (!BasicDisplayDriver)
        return DxgkPostDisplayRoleMiniport;
    if (RootFallback)
        return DxgkPostDisplayRoleFallback;
    return DxgkPostDisplayRoleBasicDisplay;
}

FORCEINLINE
BOOLEAN
DxgkPostDisplayCoreOutranks(
    _In_ DXGK_POST_DISPLAY_ROLE Claimant,
    _In_ DXGK_POST_DISPLAY_ROLE Owner)
{
    ASSERT(Claimant <= DxgkPostDisplayRoleMiniport);
    ASSERT(Owner <= DxgkPostDisplayRoleMiniport);
    return Claimant != DxgkPostDisplayRoleNone &&
           Owner != DxgkPostDisplayRoleNone &&
           Claimant > Owner;
}

/* Basic Display bound to the POST controller keeps that controller's display next to a full miniport of another device */
FORCEINLINE
BOOLEAN
DxgkPostDisplayCoreTakesOverFrom(
    _In_ DXGK_POST_DISPLAY_ROLE ClaimantRole,
    _In_ DXGK_POST_DISPLAY_ROLE OwnerRole)
{
    return ClaimantRole == DxgkPostDisplayRoleMiniport && OwnerRole == DxgkPostDisplayRoleFallback;
}

/* TODO: INFO_NEEDED: whether Basic Display bound to the POST controller keeps the desktop from a full adapter that lights no output */
FORCEINLINE
DXGK_POST_DISPLAY_CLAIM
DxgkPostDisplayCoreClaim(
    _In_ BOOLEAN ClaimantOwnsFramebuffer,
    _In_ DXGK_POST_DISPLAY_ROLE ClaimantRole,
    _In_ BOOLEAN OwnerExists,
    _In_ BOOLEAN OwnerIsClaimant,
    _In_ DXGK_POST_DISPLAY_ROLE OwnerRole)
{
    ASSERT(!OwnerIsClaimant || OwnerExists);
    ASSERT(OwnerExists || OwnerRole == DxgkPostDisplayRoleNone);

    if (ClaimantOwnsFramebuffer)
        return DxgkPostDisplayClaimFramebuffer;
    if (DxgkPostDisplayCoreTakesOverFrom(ClaimantRole, OwnerRole) &&
        OwnerExists &&
        !OwnerIsClaimant)
    {
        return DxgkPostDisplayClaimTakeOver;
    }
    return DxgkPostDisplayClaimEmpty;
}

/* A takeover leaves the desktop on the boot display until a monitor is connected to the claimant */
FORCEINLINE
BOOLEAN
DxgkPostDisplayCoreTakeOverReady(
    _In_ DXGK_POST_DISPLAY_CLAIM Claim,
    _In_ BOOLEAN ClaimantHasMonitor)
{
    return Claim != DxgkPostDisplayClaimTakeOver || ClaimantHasMonitor;
}

FORCEINLINE
BOOLEAN
DxgkPostDisplayCoreReportsPostDevice(
    _In_ BOOLEAN AdapterOwnsBootDisplay,
    _In_ DXGK_POST_DISPLAY_ROLE Role)
{
    return AdapterOwnsBootDisplay && Role == DxgkPostDisplayRoleMiniport;
}

/* A stop that hands the boot display over removes the adapter's client devices, whose allocations stay retained until the miniport stops */
FORCEINLINE
BOOLEAN
DxgkPostDisplayCoreStopsMiniportFirst(
    _In_ BOOLEAN TdrOwnershipUncertain,
    _In_ BOOLEAN ScanoutPinned,
    _In_ BOOLEAN ReleasesPostDisplay,
    _In_ BOOLEAN HasClientDevices)
{
    return TdrOwnershipUncertain || ScanoutPinned || (ReleasesPostDisplay && HasClientDevices);
}

typedef enum _DXGK_BOOT_SCREEN_ACTION
{
    DxgkBootScreenKeep = 0,
    DxgkBootScreenDrawToCopy,
    DxgkBootScreenRelease
} DXGK_BOOT_SCREEN_ACTION;

/* A full miniport that takes the POST frame buffer reuses that memory, so the boot screen leaves it, drawing on into a copy when its log was asked for. */
FORCEINLINE
DXGK_BOOT_SCREEN_ACTION
DxgkPostDisplayCoreBootScreenAction(
    _In_ BOOLEAN BasicDisplayFallback,
    _In_ BOOLEAN PostDisplayDevice,
    _In_ BOOLEAN ScreenLogRequested)
{
    if (!PostDisplayDevice || BasicDisplayFallback)
        return DxgkBootScreenKeep;
    return ScreenLogRequested ? DxgkBootScreenDrawToCopy : DxgkBootScreenRelease;
}

/* The boot log holds the screen only while it draws into the scanned-out frame buffer; drawing into a copy, it leaves the screen to the desktop. */
FORCEINLINE
BOOLEAN
DxgkPostDisplayCoreBootLogHoldsDisplay(
    _In_ BOOLEAN BootDriverOwnsDisplay,
    _In_ BOOLEAN BootScreenDrawsToCopy)
{
    return BootDriverOwnsDisplay && !BootScreenDrawsToCopy;
}

/* A headless desktop keeps its own mode, then the firmware one, then the size of the desktop it took over. */
FORCEINLINE
VOID
DxgkPostDisplayCoreHeadlessSize(
    _In_ ULONG CommittedWidth,
    _In_ ULONG CommittedHeight,
    _In_ ULONG PostWidth,
    _In_ ULONG PostHeight,
    _In_ ULONG InheritedWidth,
    _In_ ULONG InheritedHeight,
    _Out_ PULONG Width,
    _Out_ PULONG Height)
{
    if (CommittedWidth != 0 && CommittedHeight != 0)
    {
        *Width = CommittedWidth;
        *Height = CommittedHeight;
    }
    else if (PostWidth != 0 && PostHeight != 0)
    {
        *Width = PostWidth;
        *Height = PostHeight;
    }
    else if (InheritedWidth != 0 && InheritedHeight != 0)
    {
        *Width = InheritedWidth;
        *Height = InheritedHeight;
    }
    else
    {
        *Width = 1024;
        *Height = 768;
    }
    ASSERT(*Width != 0);
    ASSERT(*Height != 0);
}

/* A CPU host aperture run inside the window the firmware framebuffer is seen through makes that window show other memory. */
FORCEINLINE
BOOLEAN
DxgkPostDisplayCoreApertureRunTakesBootWindow(
    _In_ ULONGLONG ApertureBase,
    _In_ ULONG AperturePageSize,
    _In_ ULONG FirstPage,
    _In_ ULONG PageCount,
    _In_ ULONGLONG BootWindowBase,
    _In_ ULONGLONG BootWindowBytes)
{
    ULONGLONG RunBase;
    ULONGLONG RunBytes;

    if (AperturePageSize == 0 || PageCount == 0 || BootWindowBytes == 0)
        return FALSE;
    RunBytes = (ULONGLONG)PageCount * AperturePageSize;
    ASSERT((ULONGLONG)FirstPage * AperturePageSize <= MAXULONGLONG - ApertureBase);
    RunBase = ApertureBase + (ULONGLONG)FirstPage * AperturePageSize;
    ASSERT(RunBytes <= MAXULONGLONG - RunBase);
    ASSERT(BootWindowBytes <= MAXULONGLONG - BootWindowBase);
    return RunBase < BootWindowBase + BootWindowBytes && BootWindowBase < RunBase + RunBytes;
}

/* The firmware framebuffer ranges name a segment by its zero-based position, not by the segment id the other DDIs use. */
FORCEINLINE
USHORT
DxgkPostDisplayCoreUefiRangeSegment(
    _In_ ULONG SegmentId)
{
    ASSERT(SegmentId != 0);
    ASSERT(SegmentId - 1 <= MAXUSHORT);
    return (USHORT)(SegmentId - 1);
}

FORCEINLINE
BOOLEAN
DxgkPostDisplayCoreUefiRangeSegmentIndex(
    _In_ USHORT DriverSegmentId,
    _In_ ULONG SegmentCount,
    _Out_ PULONG SegmentIndex)
{
    *SegmentIndex = 0;
    if (DriverSegmentId >= SegmentCount)
        return FALSE;
    *SegmentIndex = DriverSegmentId;
    return TRUE;
}

/* The block a DXGK_RFVR_FIRMWARE request carries, zeroed; the driver writes what the firmware drives into it. */
typedef struct _DXGK_POST_DISPLAY_FIRMWARE_DATA
{
    D3DDDI_COLOR_SPACE_TYPE ColorSpace;
    D3DKMDT_WIRE_FORMAT_AND_PREFERENCE WireFormat;
    /* TODO: INFO_NEEDED: meaning of the two flag bytes the driver writes here */
    UCHAR Reserved[4];
} DXGK_POST_DISPLAY_FIRMWARE_DATA, *PDXGK_POST_DISPLAY_FIRMWARE_DATA;

C_ASSERT(sizeof(DXGK_POST_DISPLAY_FIRMWARE_DATA) == 12);

FORCEINLINE
VOID
DxgkPostDisplayCoreFirmwareRequest(
    _Out_ PDXGKARG_RECOMMENDFUNCTIONALVIDPN Args,
    _Out_ PDXGK_POST_DISPLAY_FIRMWARE_DATA Data,
    _In_ D3DKMDT_HVIDPN VidPn)
{
    RtlZeroMemory(Data, sizeof(*Data));
    RtlZeroMemory(Args, sizeof(*Args));
    Args->hRecommendedFunctionalVidPn = VidPn;
    Args->RequestReason = DXGK_RFVR_FIRMWARE;
    Args->pPrivateDriverData = Data;
    Args->PrivateDriverDataSize = sizeof(*Data);
    ASSERT(Args->pPrivateDriverData != NULL);
}

/* A monitor's desktop starts at its preferred timing; the POST size stands in only for a monitor without one. */
FORCEINLINE
VOID
DxgkPostDisplayCoreDesktopSourceSize(
    _In_ UINT MonitorWidth,
    _In_ UINT MonitorHeight,
    _In_ BOOLEAN Rotated,
    _In_ UINT PostWidth,
    _In_ UINT PostHeight,
    _Out_ PUINT Width,
    _Out_ PUINT Height)
{
    if (MonitorWidth == 0 || MonitorHeight == 0)
    {
        *Width = PostWidth;
        *Height = PostHeight;
        return;
    }
    *Width = Rotated ? MonitorHeight : MonitorWidth;
    *Height = Rotated ? MonitorWidth : MonitorHeight;
    ASSERT(*Width != 0);
    ASSERT(*Height != 0);
}

/* The firmware's timing is kept at the hand-off only when it is the monitor's preferred raster. */
FORCEINLINE
BOOLEAN
DxgkPostDisplayCoreKeepsFirmwareTiming(
    _In_ UINT TimingWidth,
    _In_ UINT TimingHeight,
    _In_ UINT MonitorWidth,
    _In_ UINT MonitorHeight)
{
    if (MonitorWidth == 0 || MonitorHeight == 0)
        return TRUE;
    return TimingWidth == MonitorWidth && TimingHeight == MonitorHeight;
}

FORCEINLINE
BOOLEAN
DxgkPostDisplayCoreResetTakesDisplay(
    _In_ KIRQL Irql)
{
    return Irql > DISPATCH_LEVEL;
}

FORCEINLINE
BOOLEAN
DxgkPostDisplayCoreFirmwareTopologyUsable(
    _In_ SIZE_T PathCount)
{
    return PathCount == 1;
}

/* A timing record selects one encoding at one depth; any other answer names no wire format. */
FORCEINLINE
D3DKMDT_WIRE_FORMAT_AND_PREFERENCE
DxgkPostDisplayCoreFirmwareWireFormat(
    _In_ const DXGK_POST_DISPLAY_FIRMWARE_DATA *Data)
{
    D3DKMDT_WIRE_FORMAT_AND_PREFERENCE Format = Data->WireFormat;

    Format.Preference = D3DKMDT_MP_UNINITIALIZED;
    if ((Format.Value & (Format.Value - 1)) != 0)
        Format.Value = 0;
    ASSERT(Format.Preference == D3DKMDT_MP_UNINITIALIZED);
    return Format;
}

FORCEINLINE
BOOLEAN
DxgkPostDisplayCoreFirmwareWireFormatUsable(
    _In_ D3DKMDT_WIRE_FORMAT_AND_PREFERENCE Firmware,
    _In_ D3DKMDT_WIRE_FORMAT_AND_PREFERENCE Supported)
{
    ASSERT(Firmware.Preference == D3DKMDT_MP_UNINITIALIZED);
    Supported.Preference = D3DKMDT_MP_UNINITIALIZED;
    return Firmware.Value != 0 && (Firmware.Value & Supported.Value) == Firmware.Value;
}

FORCEINLINE
BOOLEAN
DxgkPostDisplayCoreUefiUnblockDeferred(
    _In_ KIRQL Irql)
{
    ASSERT(Irql <= DISPATCH_LEVEL);
    return Irql > APC_LEVEL;
}

#endif /* _DXGK_POSTDISPLAY_CORE_H_ */
