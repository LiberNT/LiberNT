/*
 * Connecting and configuring displays: the paths and modes of QueryDisplayConfig and SetDisplayConfig
 *
 * Copyright 1994 Alexandre Julliard
 * Copyright 2019 Zhiyi Zhang for CodeWeavers
 * Copyright 2021 Jacek Caban for CodeWeavers
 * Copyright 2026 LiberNT
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation; either
 * version 2.1 of the License, or (at your option) any later version.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Lesser General Public License for more details.
 *
 * You should have received a copy of the GNU Lesser General Public
 * License along with this library; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin St, Fifth Floor, Boston, MA 02110-1301, USA
 */

#include "eng/engp.h"
#include <libernt/displayrotate.h>
#include <d3dkmthk.h>
#include "dxgk/wddm_bridge.h"

#define W32K_TAG_DISPLAY_CONFIG 'zK3W'

#define W32K_QDC_RETRIEVE_MASK (QDC_ALL_PATHS | QDC_ONLY_ACTIVE_PATHS | QDC_DATABASE_CURRENT)
#define W32K_QDC_MODIFIERS (QDC_VIRTUAL_MODE_AWARE | QDC_INCLUDE_HMD | QDC_VIRTUAL_REFRESH_RATE_AWARE)
#define W32K_SDC_TOPOLOGY_MASK (SDC_USE_DATABASE_CURRENT | SDC_TOPOLOGY_SUPPLIED)
#define W32K_SDC_VALID_FLAGS (W32K_SDC_TOPOLOGY_MASK | SDC_USE_SUPPLIED_DISPLAY_CONFIG | SDC_VALIDATE | SDC_APPLY | \
                              SDC_NO_OPTIMIZATION | SDC_SAVE_TO_DATABASE | SDC_ALLOW_CHANGES | \
                              SDC_PATH_PERSIST_IF_REQUIRED | SDC_FORCE_MODE_ENUMERATION | \
                              SDC_ALLOW_PATH_ORDER_CHANGES | SDC_VIRTUAL_MODE_AWARE | SDC_VIRTUAL_REFRESH_RATE_AWARE)
#define W32K_MODES_PER_PATH 3

static const GUID W32kDisplayAdapterInterface =
    { 0x5b45201d, 0xf2f2, 0x4f3b, { 0x85, 0xbb, 0x30, 0xff, 0x1f, 0x95, 0x35, 0x99 } };

typedef struct _W32K_DISPLAY_CONFIG
{
    ULONG Count;
    W32K_DISPLAY_PATH Paths[W32K_MAX_MONITORS];
} W32K_DISPLAY_CONFIG, *PW32K_DISPLAY_CONFIG;

typedef struct _W32K_DISPLAY_QUERY
{
    DISPLAYCONFIG_PATH_INFO Paths[W32K_MAX_MONITORS];
    DISPLAYCONFIG_MODE_INFO Modes[W32K_MODES_PER_PATH * W32K_MAX_MONITORS];
} W32K_DISPLAY_QUERY, *PW32K_DISPLAY_QUERY;

typedef struct _W32K_DISPLAY_REQUEST
{
    BOOLEAN Active[W32K_MAX_MONITORS];
    BOOLEAN Given[W32K_MAX_MONITORS];
    DEVMODEW Modes[W32K_MAX_MONITORS];
} W32K_DISPLAY_REQUEST, *PW32K_DISPLAY_REQUEST;

typedef union _W32K_DISPLAY_PACKET
{
    DISPLAYCONFIG_DEVICE_INFO_HEADER Header;
    DISPLAYCONFIG_SOURCE_DEVICE_NAME SourceName;
    DISPLAYCONFIG_TARGET_DEVICE_NAME TargetName;
    DISPLAYCONFIG_TARGET_PREFERRED_MODE PreferredMode;
    DISPLAYCONFIG_ADAPTER_NAME AdapterName;
    DISPLAYCONFIG_TARGET_BASE_TYPE BaseType;
    DISPLAYCONFIG_SET_TARGET_PERSISTENCE Persistence;
    DISPLAYCONFIG_SUPPORT_VIRTUAL_RESOLUTION VirtualResolution;
    DISPLAYCONFIG_GET_ADVANCED_COLOR_INFO ColorInfo;
    DISPLAYCONFIG_GET_ADVANCED_COLOR_INFO_2 ColorInfo2;
    DISPLAYCONFIG_SET_ADVANCED_COLOR_STATE ColorState;
    DISPLAYCONFIG_SDR_WHITE_LEVEL WhiteLevel;
    DISPLAYCONFIG_GET_MONITOR_SPECIALIZATION GetSpecialization;
    DISPLAYCONFIG_SET_MONITOR_SPECIALIZATION SetSpecialization;
    DISPLAYCONFIG_GET_SOURCE_DPI_SCALE GetDpiScale;
    DISPLAYCONFIG_SET_SOURCE_DPI_SCALE SetDpiScale;
} W32K_DISPLAY_PACKET, *PW32K_DISPLAY_PACKET;

static
VOID
W32kFreeDisplayConfig(
    _In_ _Frees_ptr_ PW32K_DISPLAY_CONFIG Config)
{
    W32kReleaseDisplayPaths(Config->Paths, Config->Count);
    ExFreePoolWithTag(Config, W32K_TAG_DISPLAY_CONFIG);
}

/* The active paths: one per display, its source the VidPn source the graphics kernel gives for its GDI name */
static
LONG
W32kCaptureDisplayConfig(
    _In_ BOOLEAN All,
    _Outptr_result_maybenull_ PW32K_DISPLAY_CONFIG *Result)
{
    PW32K_DISPLAY_CONFIG Config;
    PW32K_DISPLAY_PATH Path;
    RXGK_TARGET_INFO_PACKET Target;
    BOOLEAN OnInputDesktop;
    ULONG Index;
    NTSTATUS Status;

    PAGED_CODE();

    *Result = NULL;
    W32kEnterUserShared();
    OnInputDesktop = W32kIsOnInputDesktop();
    W32kLeaveUser();
    /* FIXME: a remote session is taken as any session that does not own the console; the remote display protocol does not mark one */
    if (!OnInputDesktop || PsGetCurrentProcessSessionId() != RtlGetActiveConsoleId())
        return ERROR_ACCESS_DENIED;
    Config = ExAllocatePoolWithTag(PagedPool, sizeof(*Config), W32K_TAG_DISPLAY_CONFIG);
    if (Config == NULL)
        return ERROR_GEN_FAILURE;
    Config->Count = W32kQueryDisplayPaths(All, Config->Paths, RTL_NUMBER_OF(Config->Paths));
    ASSERT(Config->Count <= RTL_NUMBER_OF(Config->Paths));
    for (Index = 0; Index < Config->Count; Index++)
    {
        Path = &Config->Paths[Index];
        ASSERT(Path->Pdev != NULL);
        Status = WddmBridgeQueryDisplayTarget(Path->Device, &Path->AdapterLuid, &Path->SourceId, &Target);
        if (!NT_SUCCESS(Status))
        {
            W32kFreeDisplayConfig(Config);
            return ERROR_NOT_SUPPORTED;
        }
        if (Target.Size == 0)
        {
            /* FIXME: an adapter without a committed topology gives its source id for the target */
            Path->TargetId = Path->SourceId;
            Path->OutputTechnology = (ULONG)DISPLAYCONFIG_OUTPUT_TECHNOLOGY_OTHER;
            continue;
        }
        Path->TargetId = Target.VidPnTargetId;
        Path->OutputTechnology = Target.OutputTechnology;
        Path->ConnectorInstance = Target.ConnectorInstance;
        Path->Connected = (Target.Flags & RXGK_TARGET_INFO_CONNECTED) != 0;
        Path->HasEdid = Path->Connected && (Target.Flags & RXGK_TARGET_INFO_EDID) != 0;
        C_ASSERT(sizeof(Path->Edid) == sizeof(Target.Edid));
        RtlCopyMemory(Path->Edid, Target.Edid, sizeof(Path->Edid));
    }
    *Result = Config;
    return ERROR_SUCCESS;
}

static
BOOLEAN
W32kEqualLuid(
    _In_ const LUID *A,
    _In_ const LUID *B)
{
    return A->LowPart == B->LowPart && A->HighPart == B->HighPart;
}

static
PW32K_DISPLAY_PATH
W32kFindDisplaySource(
    _In_ PW32K_DISPLAY_CONFIG Config,
    _In_ const LUID *Adapter,
    _In_ ULONG Id)
{
    ULONG Index;

    for (Index = 0; Index < Config->Count; Index++)
    {
        if (W32kEqualLuid(&Config->Paths[Index].AdapterLuid, Adapter) && Config->Paths[Index].SourceId == Id)
            return &Config->Paths[Index];
    }
    return NULL;
}

static
PW32K_DISPLAY_PATH
W32kFindDisplayTarget(
    _In_ PW32K_DISPLAY_CONFIG Config,
    _In_ const LUID *Adapter,
    _In_ ULONG Id)
{
    ULONG Index;

    for (Index = 0; Index < Config->Count; Index++)
    {
        if (W32kEqualLuid(&Config->Paths[Index].AdapterLuid, Adapter) && Config->Paths[Index].TargetId == Id)
            return &Config->Paths[Index];
    }
    return NULL;
}

static
PW32K_DISPLAY_PATH
W32kFindDisplayAdapter(
    _In_ PW32K_DISPLAY_CONFIG Config,
    _In_ const LUID *Adapter)
{
    ULONG Index;

    for (Index = 0; Index < Config->Count; Index++)
    {
        if (W32kEqualLuid(&Config->Paths[Index].AdapterLuid, Adapter))
            return &Config->Paths[Index];
    }
    return NULL;
}

static
BOOLEAN
W32kValidQueryFlags(
    _In_ UINT32 Flags)
{
    UINT32 Retrieve = Flags & W32K_QDC_RETRIEVE_MASK;

    if (Retrieve != QDC_ALL_PATHS && Retrieve != QDC_ONLY_ACTIVE_PATHS && Retrieve != QDC_DATABASE_CURRENT)
        return FALSE;
    return (Flags & ~(W32K_QDC_RETRIEVE_MASK | W32K_QDC_MODIFIERS)) == 0;
}

static
DISPLAYCONFIG_ROTATION
W32kModeRotation(
    _In_ const DEVMODEW *Mode)
{
    if ((Mode->dmFields & DM_DISPLAYORIENTATION) && Mode->dmDisplayOrientation <= DMDO_270)
        return (DISPLAYCONFIG_ROTATION)(Mode->dmDisplayOrientation + DISPLAYCONFIG_ROTATION_IDENTITY);
    return DISPLAYCONFIG_ROTATION_IDENTITY;
}

/* The source surface and the signal of a turned display keep the size it has unturned */
static
SIZEL
W32kUnturnedModeSize(
    _In_ const DEVMODEW *Mode)
{
    const SIZEL Desktop = { (LONG)Mode->dmPelsWidth, (LONG)Mode->dmPelsHeight };
    SIZEL Size = Desktop;

    if (Mode->dmFields & DM_DISPLAYORIENTATION)
        DisplayTurnSize(Mode->dmDisplayOrientation & DISPLAY_TURN_MASK, &Desktop, &Size);
    return Size;
}

static
DISPLAYCONFIG_SCANLINE_ORDERING
W32kModeScanLineOrdering(
    _In_ const DEVMODEW *Mode)
{
    if (!(Mode->dmFields & DM_DISPLAYFLAGS))
        return DISPLAYCONFIG_SCANLINE_ORDERING_UNSPECIFIED;
    if (Mode->dmDisplayFlags & DM_INTERLACED)
        return DISPLAYCONFIG_SCANLINE_ORDERING_INTERLACED;
    return DISPLAYCONFIG_SCANLINE_ORDERING_PROGRESSIVE;
}

static
DISPLAYCONFIG_PIXELFORMAT
W32kModePixelFormat(
    _In_ ULONG BitsPerPel)
{
    if (BitsPerPel == 8 || BitsPerPel == 16 || BitsPerPel == 24 || BitsPerPel == 32)
        return (DISPLAYCONFIG_PIXELFORMAT)(BitsPerPel / 8);
    return DISPLAYCONFIG_PIXELFORMAT_NONGDI;
}

static
VOID
W32kSetSignalInfo(
    _Out_ DISPLAYCONFIG_VIDEO_SIGNAL_INFO *Signal,
    _In_ const DEVMODEW *Mode,
    _In_ BOOLEAN TotalSize)
{
    ULONG Frequency = Mode->dmDisplayFrequency;
    SIZEL Size = W32kUnturnedModeSize(Mode);

    RtlZeroMemory(Signal, sizeof(*Signal));
    /* FIXME: the blanking of the timing is not known; the active size stands for the total size */
    Signal->pixelRate = (UINT64)Frequency * Size.cx * Size.cy;
    Signal->hSyncFreq.Numerator = Frequency * Size.cy;
    Signal->hSyncFreq.Denominator = 1;
    Signal->vSyncFreq.Numerator = Frequency;
    Signal->vSyncFreq.Denominator = 1;
    Signal->activeSize.cx = Size.cx;
    Signal->activeSize.cy = Size.cy;
    if (TotalSize)
    {
        Signal->totalSize.cx = Size.cx;
        Signal->totalSize.cy = Size.cy;
    }
    Signal->videoStandard = D3DKMDT_VSS_OTHER;
    Signal->scanLineOrdering = W32kModeScanLineOrdering(Mode);
}

static
VOID
W32kSetSourceMode(
    _Out_ DISPLAYCONFIG_MODE_INFO *Info,
    _In_ const W32K_DISPLAY_PATH *Path)
{
    SIZEL Size;

    RtlZeroMemory(Info, sizeof(*Info));
    Info->infoType = DISPLAYCONFIG_MODE_INFO_TYPE_SOURCE;
    Info->adapterId = Path->AdapterLuid;
    Info->id = Path->SourceId;
    Size = W32kUnturnedModeSize(&Path->Mode);
    Info->sourceMode.width = Size.cx;
    Info->sourceMode.height = Size.cy;
    Info->sourceMode.pixelFormat = W32kModePixelFormat(Path->Mode.dmBitsPerPel);
    Info->sourceMode.position = Path->Mode.dmPosition;
}

static
VOID
W32kSetTargetMode(
    _Out_ DISPLAYCONFIG_MODE_INFO *Info,
    _In_ const W32K_DISPLAY_PATH *Path,
    _In_ UINT32 Flags)
{
    RtlZeroMemory(Info, sizeof(*Info));
    Info->infoType = DISPLAYCONFIG_MODE_INFO_TYPE_TARGET;
    Info->adapterId = Path->AdapterLuid;
    Info->id = Path->TargetId;
    W32kSetSignalInfo(&Info->targetMode.targetVideoSignalInfo, &Path->Mode,
                      (Flags & W32K_QDC_RETRIEVE_MASK) != QDC_DATABASE_CURRENT);
}

static
VOID
W32kSetDesktopMode(
    _Out_ DISPLAYCONFIG_MODE_INFO *Info,
    _In_ const W32K_DISPLAY_PATH *Path)
{
    DISPLAYCONFIG_DESKTOP_IMAGE_INFO *Desktop = &Info->desktopImageInfo;
    SIZEL Size = W32kUnturnedModeSize(&Path->Mode);

    RtlZeroMemory(Info, sizeof(*Info));
    Info->infoType = DISPLAYCONFIG_MODE_INFO_TYPE_DESKTOP_IMAGE;
    Info->adapterId = Path->AdapterLuid;
    Info->id = Path->TargetId;
    Desktop->PathSourceSize.x = Size.cx;
    Desktop->PathSourceSize.y = Size.cy;
    Desktop->DesktopImageRegion.right = Size.cx;
    Desktop->DesktopImageRegion.bottom = Size.cy;
    Desktop->DesktopImageClip = Desktop->DesktopImageRegion;
}

static
VOID
W32kSetPathInfo(
    _Out_ DISPLAYCONFIG_PATH_INFO *Info,
    _In_ const W32K_DISPLAY_PATH *Path,
    _In_ UINT32 Flags,
    _In_ UINT32 SourceMode,
    _In_ UINT32 TargetMode,
    _In_ UINT32 DesktopMode)
{
    RtlZeroMemory(Info, sizeof(*Info));
    Info->flags = DISPLAYCONFIG_PATH_ACTIVE;
    Info->sourceInfo.adapterId = Path->AdapterLuid;
    Info->sourceInfo.id = Path->SourceId;
    Info->sourceInfo.statusFlags = DISPLAYCONFIG_SOURCE_IN_USE;
    Info->targetInfo.adapterId = Path->AdapterLuid;
    Info->targetInfo.id = Path->TargetId;
    if (Flags & QDC_VIRTUAL_MODE_AWARE)
    {
        ASSERT(SourceMode < DISPLAYCONFIG_PATH_SOURCE_MODE_IDX_INVALID);
        ASSERT(TargetMode < DISPLAYCONFIG_PATH_TARGET_MODE_IDX_INVALID);
        ASSERT(DesktopMode < DISPLAYCONFIG_PATH_DESKTOP_IMAGE_IDX_INVALID);
        Info->flags |= DISPLAYCONFIG_PATH_SUPPORT_VIRTUAL_MODE;
        Info->sourceInfo.cloneGroupId = DISPLAYCONFIG_PATH_CLONE_GROUP_INVALID;
        Info->sourceInfo.sourceModeInfoIdx = SourceMode;
        Info->targetInfo.targetModeInfoIdx = TargetMode;
        Info->targetInfo.desktopModeInfoIdx = DesktopMode;
    }
    else
    {
        Info->sourceInfo.modeInfoIdx = SourceMode;
        Info->targetInfo.modeInfoIdx = TargetMode;
    }
    Info->targetInfo.outputTechnology = (DISPLAYCONFIG_VIDEO_OUTPUT_TECHNOLOGY)Path->OutputTechnology;
    Info->targetInfo.rotation = W32kModeRotation(&Path->Mode);
    Info->targetInfo.scaling = DISPLAYCONFIG_SCALING_IDENTITY;
    Info->targetInfo.refreshRate.Numerator = Path->Mode.dmDisplayFrequency;
    Info->targetInfo.refreshRate.Denominator = 1;
    Info->targetInfo.scanLineOrdering = W32kModeScanLineOrdering(&Path->Mode);
    Info->targetInfo.targetAvailable = TRUE;
    Info->targetInfo.statusFlags = DISPLAYCONFIG_TARGET_IN_USE;
}

LONG
NTAPI
NtUserGetDisplayConfigBufferSizes(
    _In_ UINT32 Flags,
    _Out_ UINT32 *UserPathCount,
    _Out_ UINT32 *UserModeCount)
{
    PW32K_DISPLAY_CONFIG Config;
    UINT32 PathCount, ModeCount;
    NTSTATUS Status = STATUS_SUCCESS;
    LONG Error;

    PAGED_CODE();

    if (UserPathCount == NULL || UserModeCount == NULL)
        return ERROR_INVALID_PARAMETER;
    _SEH2_TRY
    {
        ProbeForWrite(UserPathCount, sizeof(*UserPathCount), sizeof(UINT32));
        *UserPathCount = 0;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    if (!NT_SUCCESS(Status))
        return ERROR_INVALID_PARAMETER;
    if (!W32kValidQueryFlags(Flags))
        return ERROR_INVALID_PARAMETER;

    PathCount = 0;
    ModeCount = 0;
    if (W32kSessionHasDisplayDevices())
    {
        Error = W32kCaptureDisplayConfig(FALSE, &Config);
        if (Error != ERROR_SUCCESS)
            return Error;
        /* FIXME: QDC_ALL_PATHS and QDC_DATABASE_CURRENT size the active paths only */
        PathCount = Config->Count;
        ModeCount = PathCount * ((Flags & QDC_VIRTUAL_MODE_AWARE) ? 3 : 2);
        W32kFreeDisplayConfig(Config);
    }

    _SEH2_TRY
    {
        ProbeForWrite(UserModeCount, sizeof(*UserModeCount), sizeof(UINT32));
        *UserPathCount = PathCount;
        *UserModeCount = ModeCount;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    return NT_SUCCESS(Status) ? ERROR_SUCCESS : ERROR_INVALID_PARAMETER;
}

LONG
NTAPI
NtUserQueryDisplayConfig(
    _In_ UINT32 Flags,
    _Inout_ UINT32 *UserPathCount,
    _Out_ DISPLAYCONFIG_PATH_INFO *UserPaths,
    _Inout_ UINT32 *UserModeCount,
    _Out_ DISPLAYCONFIG_MODE_INFO *UserModes,
    _Out_opt_ DISPLAYCONFIG_TOPOLOGY_ID *UserTopology)
{
    PW32K_DISPLAY_CONFIG Config;
    PW32K_DISPLAY_QUERY Query;
    PW32K_DISPLAY_PATH Path;
    UINT32 Retrieve = Flags & W32K_QDC_RETRIEVE_MASK;
    UINT32 PathLimit = 0, ModeLimit = 0;
    UINT32 PathCount = 0, ModeCount = 0;
    UINT32 SourceMode, TargetMode, DesktopMode;
    DISPLAYCONFIG_TOPOLOGY_ID Topology;
    NTSTATUS Status = STATUS_SUCCESS;
    LONG Error;
    ULONG Index;

    PAGED_CODE();

    if (UserPathCount == NULL || UserModeCount == NULL || UserPaths == NULL || UserModes == NULL)
        return ERROR_INVALID_PARAMETER;
    _SEH2_TRY
    {
        ProbeForWrite(UserPathCount, sizeof(*UserPathCount), sizeof(UINT32));
        ProbeForWrite(UserModeCount, sizeof(*UserModeCount), sizeof(UINT32));
        PathLimit = *UserPathCount;
        ModeLimit = *UserModeCount;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    if (!NT_SUCCESS(Status) || PathLimit == 0 || ModeLimit == 0)
        return ERROR_INVALID_PARAMETER;
    if (!W32kValidQueryFlags(Flags))
        return ERROR_INVALID_PARAMETER;
    if ((Retrieve == QDC_DATABASE_CURRENT) != (UserTopology != NULL))
        return ERROR_INVALID_PARAMETER;

    Error = W32kCaptureDisplayConfig(FALSE, &Config);
    if (Error != ERROR_SUCCESS)
        return Error;
    Query = ExAllocatePoolWithTag(PagedPool, sizeof(*Query), W32K_TAG_DISPLAY_CONFIG);
    if (Query == NULL)
    {
        W32kFreeDisplayConfig(Config);
        return ERROR_GEN_FAILURE;
    }

    /* FIXME: QDC_ALL_PATHS leaves out the inactive paths, and QDC_DATABASE_CURRENT answers the active paths */
    for (Index = 0; Index < Config->Count; Index++)
    {
        Path = &Config->Paths[Index];
        ASSERT(PathCount < RTL_NUMBER_OF(Query->Paths));
        ASSERT(ModeCount + W32K_MODES_PER_PATH <= RTL_NUMBER_OF(Query->Modes));
        SourceMode = ModeCount++;
        W32kSetSourceMode(&Query->Modes[SourceMode], Path);
        TargetMode = ModeCount++;
        W32kSetTargetMode(&Query->Modes[TargetMode], Path, Flags);
        DesktopMode = DISPLAYCONFIG_PATH_DESKTOP_IMAGE_IDX_INVALID;
        if (Flags & QDC_VIRTUAL_MODE_AWARE)
        {
            DesktopMode = ModeCount++;
            W32kSetDesktopMode(&Query->Modes[DesktopMode], Path);
        }
        W32kSetPathInfo(&Query->Paths[PathCount++], Path, Flags, SourceMode, TargetMode, DesktopMode);
    }
    ASSERT(PathCount == Config->Count);
    /* FIXME: a single display is reported internal, whether it is the built-in panel or an external monitor */
    Topology = Config->Count > 1 ? DISPLAYCONFIG_TOPOLOGY_EXTEND : DISPLAYCONFIG_TOPOLOGY_INTERNAL;
    W32kFreeDisplayConfig(Config);

    if (PathCount > PathLimit || ModeCount > ModeLimit)
    {
        ExFreePoolWithTag(Query, W32K_TAG_DISPLAY_CONFIG);
        return ERROR_INSUFFICIENT_BUFFER;
    }
    _SEH2_TRY
    {
        if (PathCount != 0)
        {
            ProbeForWrite(UserPaths, PathCount * sizeof(*UserPaths), sizeof(UINT32));
            RtlCopyMemory(UserPaths, Query->Paths, PathCount * sizeof(*UserPaths));
        }
        if (ModeCount != 0)
        {
            ProbeForWrite(UserModes, ModeCount * sizeof(*UserModes), sizeof(UINT32));
            RtlCopyMemory(UserModes, Query->Modes, ModeCount * sizeof(*UserModes));
        }
        if (UserTopology != NULL)
        {
            ProbeForWrite(UserTopology, sizeof(*UserTopology), sizeof(UINT32));
            *UserTopology = Topology;
        }
        *UserPathCount = PathCount;
        *UserModeCount = ModeCount;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    ExFreePoolWithTag(Query, W32K_TAG_DISPLAY_CONFIG);
    return NT_SUCCESS(Status) ? ERROR_SUCCESS : ERROR_INVALID_PARAMETER;
}

static
ULONG
W32kDisplayPacketSize(
    _In_ DISPLAYCONFIG_DEVICE_INFO_TYPE Type,
    _In_ BOOLEAN Set)
{
    switch ((LONG)Type)
    {
        case DISPLAYCONFIG_DEVICE_INFO_GET_SOURCE_NAME:
            return Set ? 0 : sizeof(DISPLAYCONFIG_SOURCE_DEVICE_NAME);
        case DISPLAYCONFIG_DEVICE_INFO_GET_TARGET_NAME:
            return Set ? 0 : sizeof(DISPLAYCONFIG_TARGET_DEVICE_NAME);
        case DISPLAYCONFIG_DEVICE_INFO_GET_TARGET_PREFERRED_MODE:
            return Set ? 0 : sizeof(DISPLAYCONFIG_TARGET_PREFERRED_MODE);
        case DISPLAYCONFIG_DEVICE_INFO_GET_ADAPTER_NAME:
            return Set ? 0 : sizeof(DISPLAYCONFIG_ADAPTER_NAME);
        case DISPLAYCONFIG_DEVICE_INFO_GET_TARGET_BASE_TYPE:
            return Set ? 0 : sizeof(DISPLAYCONFIG_TARGET_BASE_TYPE);
        case DISPLAYCONFIG_DEVICE_INFO_GET_SUPPORT_VIRTUAL_RESOLUTION:
            return Set ? 0 : sizeof(DISPLAYCONFIG_SUPPORT_VIRTUAL_RESOLUTION);
        case DISPLAYCONFIG_DEVICE_INFO_GET_ADVANCED_COLOR_INFO:
            return Set ? 0 : sizeof(DISPLAYCONFIG_GET_ADVANCED_COLOR_INFO);
        case DISPLAYCONFIG_DEVICE_INFO_GET_ADVANCED_COLOR_INFO_2:
            return Set ? 0 : sizeof(DISPLAYCONFIG_GET_ADVANCED_COLOR_INFO_2);
        case DISPLAYCONFIG_DEVICE_INFO_GET_SDR_WHITE_LEVEL:
            return Set ? 0 : sizeof(DISPLAYCONFIG_SDR_WHITE_LEVEL);
        case DISPLAYCONFIG_DEVICE_INFO_GET_MONITOR_SPECIALIZATION:
            return Set ? 0 : sizeof(DISPLAYCONFIG_GET_MONITOR_SPECIALIZATION);
        case DISPLAYCONFIG_DEVICE_INFO_GET_SOURCE_DPI_SCALE:
            return Set ? 0 : sizeof(DISPLAYCONFIG_GET_SOURCE_DPI_SCALE);
        case DISPLAYCONFIG_DEVICE_INFO_SET_TARGET_PERSISTENCE:
            return Set ? sizeof(DISPLAYCONFIG_SET_TARGET_PERSISTENCE) : 0;
        case DISPLAYCONFIG_DEVICE_INFO_SET_SUPPORT_VIRTUAL_RESOLUTION:
            return Set ? sizeof(DISPLAYCONFIG_SUPPORT_VIRTUAL_RESOLUTION) : 0;
        case DISPLAYCONFIG_DEVICE_INFO_SET_ADVANCED_COLOR_STATE:
            return Set ? sizeof(DISPLAYCONFIG_SET_ADVANCED_COLOR_STATE) : 0;
        case DISPLAYCONFIG_DEVICE_INFO_SET_MONITOR_SPECIALIZATION:
            return Set ? sizeof(DISPLAYCONFIG_SET_MONITOR_SPECIALIZATION) : 0;
        case DISPLAYCONFIG_DEVICE_INFO_SET_SOURCE_DPI_SCALE:
            return Set ? sizeof(DISPLAYCONFIG_SET_SOURCE_DPI_SCALE) : 0;
        default:
            /* TODO: SET_HDR_STATE and SET_WCG_STATE */
            return 0;
    }
}

static
BOOLEAN
W32kDisplayPacketIsExact(
    _In_ DISPLAYCONFIG_DEVICE_INFO_TYPE Type)
{
    return Type == DISPLAYCONFIG_DEVICE_INFO_GET_SUPPORT_VIRTUAL_RESOLUTION ||
           Type == DISPLAYCONFIG_DEVICE_INFO_GET_ADVANCED_COLOR_INFO_2;
}

static
NTSTATUS
W32kCaptureDisplayPacket(
    _In_opt_ DISPLAYCONFIG_DEVICE_INFO_HEADER *UserPacket,
    _In_ BOOLEAN Set,
    _Out_ PW32K_DISPLAY_PACKET Packet,
    _Out_ PULONG Size)
{
    DISPLAYCONFIG_DEVICE_INFO_HEADER Header;
    NTSTATUS Status = STATUS_SUCCESS;
    ULONG Required;

    PAGED_CODE();

    *Size = 0;
    RtlZeroMemory(Packet, sizeof(*Packet));
    if (UserPacket == NULL)
        return STATUS_UNSUCCESSFUL;
    _SEH2_TRY
    {
        ProbeForRead(UserPacket, sizeof(Header), sizeof(UINT32));
        Header = *UserPacket;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    if (!NT_SUCCESS(Status))
        return Status;
    if (Header.size < sizeof(Header))
        return STATUS_UNSUCCESSFUL;
    Required = W32kDisplayPacketSize(Header.type, Set);
    if (Required == 0 || Header.size < Required)
        return STATUS_INVALID_PARAMETER;
    if (Header.size != Required && W32kDisplayPacketIsExact(Header.type))
        return STATUS_INVALID_PARAMETER;
    ASSERT(Required <= sizeof(*Packet));

    _SEH2_TRY
    {
        ProbeForRead(UserPacket, Required, sizeof(UINT32));
        RtlCopyMemory(Packet, UserPacket, Required);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    if (!NT_SUCCESS(Status))
        return Status;
    Packet->Header = Header;
    *Size = Required;
    return STATUS_SUCCESS;
}

/* The display adapter interface of the device under the display's \Device\VideoN */
static
NTSTATUS
W32kAdapterDevicePath(
    _In_ PW32K_PDEV Pdev,
    _Out_writes_(Count) PWCHAR Path,
    _In_ ULONG Count)
{
    PDEVICE_OBJECT Pdo;
    PWSTR List = NULL;
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(Count > 4);

    Path[0] = UNICODE_NULL;
    if (Pdev->Device == NULL)
        return STATUS_UNSUCCESSFUL;
    Pdo = IoGetDeviceAttachmentBaseRef(Pdev->Device);
    ASSERT(Pdo != NULL);
    Status = IoGetDeviceInterfaces(&W32kDisplayAdapterInterface, Pdo, 0, &List);
    ObDereferenceObject(Pdo);
    if (!NT_SUCCESS(Status))
        return STATUS_UNSUCCESSFUL;
    ASSERT(List != NULL);
    Status = List[0] != UNICODE_NULL ? RtlStringCchCopyW(Path, Count, List) : STATUS_UNSUCCESSFUL;
    ExFreePool(List);
    if (!NT_SUCCESS(Status))
    {
        Path[0] = UNICODE_NULL;
        return STATUS_UNSUCCESSFUL;
    }
    if (Path[0] == L'\\' && Path[1] == L'?' && Path[2] == L'?' && Path[3] == L'\\')
        Path[1] = L'\\';
    return STATUS_SUCCESS;
}

/* The display product name of a base EDID block: descriptor 0xFC, up to 13 characters ended by a line feed */
static
BOOLEAN
W32kReadEdidName(
    _In_reads_(128) const UCHAR *Edid,
    _Out_writes_(Count) PWCHAR Name,
    _In_ ULONG Count)
{
    const UCHAR *Descriptor;
    ULONG Index, Length;

    ASSERT(Count > 13);

    Name[0] = UNICODE_NULL;
    for (Index = 0; Index < 4; Index++)
    {
        Descriptor = &Edid[54 + Index * 18];
        if (Descriptor[0] != 0 || Descriptor[1] != 0 || Descriptor[3] != 0xFC)
            continue;
        for (Length = 0; Length < 13 && Descriptor[5 + Length] != 0 && Descriptor[5 + Length] != '\n'; Length++)
            Name[Length] = Descriptor[5 + Length];
        while (Length > 0 && Name[Length - 1] == L' ')
            Length--;
        Name[Length] = UNICODE_NULL;
        return Length != 0;
    }
    return FALSE;
}

static
VOID
W32kDescribeDisplayTarget(
    _In_ const W32K_DISPLAY_PATH *Path,
    _Inout_ DISPLAYCONFIG_TARGET_DEVICE_NAME *Name)
{
    PAGED_CODE();

    Name->outputTechnology = (DISPLAYCONFIG_VIDEO_OUTPUT_TECHNOLOGY)Path->OutputTechnology;
    Name->connectorInstance = Path->ConnectorInstance;
    if (!Path->Connected)
        Name->flags.friendlyNameForced = 1;
    if (Path->HasEdid)
    {
        ASSERT(Path->Connected);
        Name->edidManufactureId = (UINT16)(Path->Edid[8] | (Path->Edid[9] << 8));
        Name->edidProductCodeId = (UINT16)(Path->Edid[10] | (Path->Edid[11] << 8));
        Name->flags.edidIdsValid = 1;
        if (W32kReadEdidName(Path->Edid, Name->monitorFriendlyDeviceName,
                             RTL_NUMBER_OF(Name->monitorFriendlyDeviceName)))
        {
            Name->flags.friendlyNameFromEdid = 1;
        }
    }
    W32kMonitorInterfaceName(Path->Pdev, 0, Name->monitorDevicePath, RTL_NUMBER_OF(Name->monitorDevicePath));
}

static
NTSTATUS
W32kGetDisplayDeviceInfo(
    _In_ PW32K_DISPLAY_CONFIG Config,
    _Inout_ PW32K_DISPLAY_PACKET Packet)
{
    PW32K_DISPLAY_PATH Path;
    DEVMODEW Mode;
    NTSTATUS Status;
    LUID Adapter = Packet->Header.adapterId;
    ULONG Id = Packet->Header.id;
    LONG Smallest;
    LONG Current;
    LONG Largest;

    PAGED_CODE();

    switch ((LONG)Packet->Header.type)
    {
        case DISPLAYCONFIG_DEVICE_INFO_GET_SOURCE_NAME:
            Path = W32kFindDisplaySource(Config, &Adapter, Id);
            if (Path == NULL)
                return STATUS_UNSUCCESSFUL;
            Status = RtlStringCchCopyW(Packet->SourceName.viewGdiDeviceName,
                                       RTL_NUMBER_OF(Packet->SourceName.viewGdiDeviceName), Path->Device);
            ASSERT(NT_SUCCESS(Status));
            return STATUS_SUCCESS;

        case DISPLAYCONFIG_DEVICE_INFO_GET_TARGET_NAME:
            Path = W32kFindDisplayTarget(Config, &Adapter, Id);
            if (Path == NULL)
                return W32kFindDisplayAdapter(Config, &Adapter) != NULL ? STATUS_INVALID_PARAMETER : STATUS_UNSUCCESSFUL;
            W32kDescribeDisplayTarget(Path, &Packet->TargetName);
            return STATUS_SUCCESS;

        case DISPLAYCONFIG_DEVICE_INFO_GET_TARGET_PREFERRED_MODE:
            Path = W32kFindDisplayTarget(Config, &Adapter, Id);
            if (Path == NULL)
                return STATUS_UNSUCCESSFUL;
            if (!W32kPreferredDisplayMode(Path->Pdev, &Mode))
                return STATUS_UNSUCCESSFUL;
            Packet->PreferredMode.width = W32kUnturnedModeSize(&Mode).cx;
            Packet->PreferredMode.height = W32kUnturnedModeSize(&Mode).cy;
            W32kSetSignalInfo(&Packet->PreferredMode.targetMode.targetVideoSignalInfo, &Mode, TRUE);
            return STATUS_SUCCESS;

        case DISPLAYCONFIG_DEVICE_INFO_GET_ADAPTER_NAME:
            Path = W32kFindDisplayAdapter(Config, &Adapter);
            if (Path == NULL)
                return STATUS_UNSUCCESSFUL;
            return W32kAdapterDevicePath(Path->Pdev, Packet->AdapterName.adapterDevicePath,
                                         RTL_NUMBER_OF(Packet->AdapterName.adapterDevicePath));

        case DISPLAYCONFIG_DEVICE_INFO_GET_TARGET_BASE_TYPE:
            Path = W32kFindDisplayTarget(Config, &Adapter, Id);
            if (Path == NULL)
                return W32kFindDisplayAdapter(Config, &Adapter) != NULL ? STATUS_INVALID_PARAMETER : STATUS_UNSUCCESSFUL;
            Packet->BaseType.baseOutputTechnology = (DISPLAYCONFIG_VIDEO_OUTPUT_TECHNOLOGY)Path->OutputTechnology;
            return STATUS_SUCCESS;

        case DISPLAYCONFIG_DEVICE_INFO_GET_SUPPORT_VIRTUAL_RESOLUTION:
            if (W32kFindDisplayAdapter(Config, &Adapter) == NULL)
                return STATUS_INVALID_PARAMETER;
            Packet->VirtualResolution.value = 0;
            return W32kFindDisplayTarget(Config, &Adapter, Id) != NULL ? STATUS_SUCCESS : STATUS_DEVICE_DOES_NOT_EXIST;

        case DISPLAYCONFIG_DEVICE_INFO_GET_ADVANCED_COLOR_INFO:
            if (W32kFindDisplayTarget(Config, &Adapter, Id) == NULL)
                return STATUS_UNSUCCESSFUL;
            /* TODO: advanced color for HDR and wide color gamut displays */
            Packet->ColorInfo.value = 0;
            Packet->ColorInfo.colorEncoding = DISPLAYCONFIG_COLOR_ENCODING_RGB;
            Packet->ColorInfo.bitsPerColorChannel = 8;
            return STATUS_SUCCESS;

        case DISPLAYCONFIG_DEVICE_INFO_GET_ADVANCED_COLOR_INFO_2:
            if (W32kFindDisplayAdapter(Config, &Adapter) == NULL)
                return STATUS_INVALID_PARAMETER;
            if (W32kFindDisplayTarget(Config, &Adapter, Id) == NULL)
                return STATUS_UNSUCCESSFUL;
            Packet->ColorInfo2.value = 0;
            Packet->ColorInfo2.colorEncoding = DISPLAYCONFIG_COLOR_ENCODING_RGB;
            Packet->ColorInfo2.bitsPerColorChannel = 8;
            Packet->ColorInfo2.activeColorMode = DISPLAYCONFIG_ADVANCED_COLOR_MODE_SDR;
            return STATUS_SUCCESS;

        case DISPLAYCONFIG_DEVICE_INFO_GET_SDR_WHITE_LEVEL:
            if (W32kFindDisplayTarget(Config, &Adapter, Id) == NULL)
                return STATUS_UNSUCCESSFUL;
            Packet->WhiteLevel.SDRWhiteLevel = 1000;
            return STATUS_SUCCESS;

        case DISPLAYCONFIG_DEVICE_INFO_GET_MONITOR_SPECIALIZATION:
            if (W32kFindDisplayTarget(Config, &Adapter, Id) == NULL)
                return STATUS_UNSUCCESSFUL;
            Packet->GetSpecialization.value = 0;
            return STATUS_SUCCESS;

        case DISPLAYCONFIG_DEVICE_INFO_GET_SOURCE_DPI_SCALE:
            Path = W32kFindDisplaySource(Config, &Adapter, Id);
            if (Path == NULL || !W32kGetDisplayScale(Path->Pdev, &Smallest, &Current, &Largest))
                return STATUS_INVALID_PARAMETER;
            Packet->GetDpiScale.minRelativeScaleStep = Smallest;
            Packet->GetDpiScale.curRelativeScaleStep = Current;
            Packet->GetDpiScale.maxRelativeScaleStep = Largest;
            return STATUS_SUCCESS;

        default:
            ASSERT(FALSE);
            return STATUS_INVALID_PARAMETER;
    }
}

NTSTATUS
NTAPI
NtUserDisplayConfigGetDeviceInfo(
    _Inout_ DISPLAYCONFIG_DEVICE_INFO_HEADER *UserPacket)
{
    PW32K_DISPLAY_CONFIG Config;
    W32K_DISPLAY_PACKET Packet;
    ULONG Size;
    LONG Error;
    NTSTATUS Status;

    PAGED_CODE();

    Status = W32kCaptureDisplayPacket(UserPacket, FALSE, &Packet, &Size);
    if (!NT_SUCCESS(Status))
        return Status;
    ASSERT(Size >= sizeof(Packet.Header));
    Error = W32kCaptureDisplayConfig(FALSE, &Config);
    if (Error != ERROR_SUCCESS)
        return (Error == ERROR_ACCESS_DENIED) ? STATUS_ACCESS_DENIED : STATUS_NOT_SUPPORTED;
    RtlZeroMemory((PUCHAR)&Packet + sizeof(Packet.Header), sizeof(Packet) - sizeof(Packet.Header));
    Status = W32kGetDisplayDeviceInfo(Config, &Packet);
    W32kFreeDisplayConfig(Config);
    /* A target that is gone has an answer all the same: no virtual resolution */
    if (!NT_SUCCESS(Status) && Status != STATUS_DEVICE_DOES_NOT_EXIST)
        return Status;

    _SEH2_TRY
    {
        ProbeForWrite(UserPacket, Size, sizeof(UINT32));
        RtlCopyMemory((PUCHAR)UserPacket + sizeof(Packet.Header), (PUCHAR)&Packet + sizeof(Packet.Header),
                      Size - sizeof(Packet.Header));
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    return Status;
}

NTSTATUS
NTAPI
NtUserDisplayConfigSetDeviceInfo(
    _In_ DISPLAYCONFIG_DEVICE_INFO_HEADER *UserPacket)
{
    PW32K_DISPLAY_CONFIG Config;
    W32K_DISPLAY_PACKET Packet;
    PW32K_DISPLAY_PATH Path;
    ULONG Size;
    LONG Error;
    NTSTATUS Status;

    PAGED_CODE();

    Status = W32kCaptureDisplayPacket(UserPacket, TRUE, &Packet, &Size);
    if (!NT_SUCCESS(Status))
        return Status;
    ASSERT(Size >= sizeof(Packet.Header));
    Error = W32kCaptureDisplayConfig(FALSE, &Config);
    if (Error != ERROR_SUCCESS)
        return (Error == ERROR_ACCESS_DENIED) ? STATUS_ACCESS_DENIED : STATUS_NOT_SUPPORTED;
    if ((LONG)Packet.Header.type == DISPLAYCONFIG_DEVICE_INFO_SET_SOURCE_DPI_SCALE)
    {
        Path = W32kFindDisplaySource(Config, &Packet.Header.adapterId, Packet.Header.id);
        Status = STATUS_INVALID_PARAMETER;
        if (Path != NULL)
            Status = W32kSetDisplayScale(Path->Pdev, Path->Device, Packet.SetDpiScale.relativeScaleStep);
        W32kFreeDisplayConfig(Config);
        return Status;
    }
    Path = W32kFindDisplayTarget(Config, &Packet.Header.adapterId, Packet.Header.id);
    W32kFreeDisplayConfig(Config);
    if (Path == NULL)
        return STATUS_UNSUCCESSFUL;

    switch ((LONG)Packet.Header.type)
    {
        case DISPLAYCONFIG_DEVICE_INFO_SET_ADVANCED_COLOR_STATE:
            return Packet.ColorState.value == 0 ? STATUS_SUCCESS : STATUS_NOT_SUPPORTED;

        case DISPLAYCONFIG_DEVICE_INFO_SET_TARGET_PERSISTENCE:
            /* FIXME: no target is analog, so boot persistence of a forced target is not offered */
            return STATUS_NOT_SUPPORTED;

        case DISPLAYCONFIG_DEVICE_INFO_SET_SUPPORT_VIRTUAL_RESOLUTION:
            /* TODO: turning off the virtual resolution support of a monitor */
            return Packet.VirtualResolution.value == 0 ? STATUS_SUCCESS : STATUS_NOT_SUPPORTED;

        case DISPLAYCONFIG_DEVICE_INFO_SET_MONITOR_SPECIALIZATION:
            return STATUS_NOT_SUPPORTED;

        default:
            ASSERT(FALSE);
            return STATUS_INVALID_PARAMETER;
    }
}

static
LONG
W32kDisplayChangeError(
    _In_ LONG Result)
{
    switch (Result)
    {
        case DISP_CHANGE_SUCCESSFUL:
            return ERROR_SUCCESS;
        case DISP_CHANGE_BADMODE:
            return ERROR_BAD_CONFIGURATION;
        case DISP_CHANGE_BADPARAM:
            return ERROR_INVALID_PARAMETER;
        default:
            return ERROR_GEN_FAILURE;
    }
}

static
BOOLEAN
W32kValidSetFlags(
    _In_ UINT32 Flags)
{
    UINT32 Topology = Flags & W32K_SDC_TOPOLOGY_MASK;
    BOOLEAN Supplied = (Flags & SDC_USE_SUPPLIED_DISPLAY_CONFIG) != 0;
    BOOLEAN Apply = (Flags & SDC_APPLY) != 0;

    if (Flags == 0 || (Flags & ~W32K_SDC_VALID_FLAGS) != 0)
        return FALSE;
    if (Apply == ((Flags & SDC_VALIDATE) != 0))
        return FALSE;
    if (Supplied == (Topology != 0))
        return FALSE;
    if ((Flags & SDC_NO_OPTIMIZATION) && !Apply)
        return FALSE;
    if ((Flags & SDC_SAVE_TO_DATABASE) && !Supplied)
        return FALSE;
    if ((Flags & SDC_PATH_PERSIST_IF_REQUIRED) && (Supplied || (Flags & SDC_TOPOLOGY_SUPPLIED)))
        return FALSE;
    if ((Flags & SDC_FORCE_MODE_ENUMERATION) && !(Apply && Supplied))
        return FALSE;
    if ((Flags & SDC_ALLOW_PATH_ORDER_CHANGES) && !(Flags & SDC_TOPOLOGY_SUPPLIED))
        return FALSE;
    return TRUE;
}

/* The DEVMODE an active supplied path asks for: the size, position and format of its source mode, the refresh rate of its target mode */
static
LONG
W32kCaptureSuppliedPath(
    _In_ PW32K_DISPLAY_CONFIG Config,
    _In_ const DISPLAYCONFIG_PATH_INFO *Info,
    _In_ UINT32 ModeCount,
    _In_reads_opt_(ModeCount) const DISPLAYCONFIG_MODE_INFO *UserModes,
    _In_ UINT32 Flags,
    _Inout_ PW32K_DISPLAY_REQUEST Request)
{
    DISPLAYCONFIG_MODE_INFO Source, Target;
    PW32K_DISPLAY_PATH Path;
    PDEVMODEW Mode;
    UINT32 SourceIndex, TargetIndex;
    NTSTATUS Status = STATUS_SUCCESS;
    ULONG Slot;

    PAGED_CODE();

    Path = W32kFindDisplaySource(Config, &Info->sourceInfo.adapterId, Info->sourceInfo.id);
    if (Path == NULL)
        return ERROR_INVALID_PARAMETER;
    /* The driver chooses the target of a display that is off */
    if (!W32kEqualLuid(&Info->targetInfo.adapterId, &Path->AdapterLuid) ||
        (Info->targetInfo.id != Path->TargetId && !Path->Detached))
    {
        /* FIXME: only the source-to-target path of each display is set; clone paths and other targets are refused */
        return ERROR_BAD_CONFIGURATION;
    }
    Slot = (ULONG)(Path - Config->Paths);
    ASSERT(Slot < Config->Count);
    if (Request->Active[Slot])
        return ERROR_INVALID_PARAMETER;
    Request->Active[Slot] = TRUE;

    if (Flags & SDC_VIRTUAL_MODE_AWARE)
    {
        SourceIndex = Info->sourceInfo.sourceModeInfoIdx;
        TargetIndex = Info->targetInfo.targetModeInfoIdx;
        if (SourceIndex == DISPLAYCONFIG_PATH_SOURCE_MODE_IDX_INVALID)
            SourceIndex = DISPLAYCONFIG_PATH_MODE_IDX_INVALID;
        if (TargetIndex == DISPLAYCONFIG_PATH_TARGET_MODE_IDX_INVALID)
            TargetIndex = DISPLAYCONFIG_PATH_MODE_IDX_INVALID;
    }
    else
    {
        SourceIndex = Info->sourceInfo.modeInfoIdx;
        TargetIndex = Info->targetInfo.modeInfoIdx;
    }
    if (SourceIndex == DISPLAYCONFIG_PATH_MODE_IDX_INVALID)
        return TargetIndex == DISPLAYCONFIG_PATH_MODE_IDX_INVALID ? ERROR_SUCCESS : ERROR_INVALID_PARAMETER;
    if (UserModes == NULL || SourceIndex >= ModeCount ||
        (TargetIndex != DISPLAYCONFIG_PATH_MODE_IDX_INVALID && TargetIndex >= ModeCount))
        return ERROR_INVALID_PARAMETER;

    RtlZeroMemory(&Source, sizeof(Source));
    RtlZeroMemory(&Target, sizeof(Target));
    _SEH2_TRY
    {
        Source = UserModes[SourceIndex];
        if (TargetIndex != DISPLAYCONFIG_PATH_MODE_IDX_INVALID)
            Target = UserModes[TargetIndex];
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    if (!NT_SUCCESS(Status))
        return ERROR_INVALID_PARAMETER;
    if (Source.infoType != DISPLAYCONFIG_MODE_INFO_TYPE_SOURCE || Source.id != Path->SourceId ||
        !W32kEqualLuid(&Source.adapterId, &Path->AdapterLuid))
        return ERROR_INVALID_PARAMETER;
    if (TargetIndex != DISPLAYCONFIG_PATH_MODE_IDX_INVALID &&
        (Target.infoType != DISPLAYCONFIG_MODE_INFO_TYPE_TARGET || (Target.id != Path->TargetId && !Path->Detached) ||
         !W32kEqualLuid(&Target.adapterId, &Path->AdapterLuid)))
        return ERROR_INVALID_PARAMETER;

    Mode = &Request->Modes[Slot];
    RtlZeroMemory(Mode, sizeof(*Mode));
    Mode->dmSize = sizeof(*Mode);
    Mode->dmFields = DM_PELSWIDTH | DM_PELSHEIGHT | DM_POSITION;
    Mode->dmPelsWidth = Source.sourceMode.width;
    Mode->dmPelsHeight = Source.sourceMode.height;
    Mode->dmPosition = Source.sourceMode.position;
    if (Source.sourceMode.pixelFormat >= DISPLAYCONFIG_PIXELFORMAT_8BPP &&
        Source.sourceMode.pixelFormat <= DISPLAYCONFIG_PIXELFORMAT_32BPP)
    {
        Mode->dmFields |= DM_BITSPERPEL;
        Mode->dmBitsPerPel = Source.sourceMode.pixelFormat * 8;
    }
    if (Info->targetInfo.rotation >= DISPLAYCONFIG_ROTATION_IDENTITY &&
        Info->targetInfo.rotation <= DISPLAYCONFIG_ROTATION_ROTATE270)
    {
        Mode->dmFields |= DM_DISPLAYORIENTATION;
        Mode->dmDisplayOrientation = Info->targetInfo.rotation - DISPLAYCONFIG_ROTATION_IDENTITY;
        if (DisplayTurnSwapsSize(Mode->dmDisplayOrientation))
        {
            Mode->dmPelsWidth = Source.sourceMode.height;
            Mode->dmPelsHeight = Source.sourceMode.width;
        }
    }
    if (TargetIndex != DISPLAYCONFIG_PATH_MODE_IDX_INVALID &&
        Target.targetMode.targetVideoSignalInfo.vSyncFreq.Denominator != 0)
    {
        Mode->dmFields |= DM_DISPLAYFREQUENCY;
        Mode->dmDisplayFrequency = Target.targetMode.targetVideoSignalInfo.vSyncFreq.Numerator /
                                   Target.targetMode.targetVideoSignalInfo.vSyncFreq.Denominator;
    }
    Request->Given[Slot] = TRUE;
    return ERROR_SUCCESS;
}

static
LONG
W32kCaptureSuppliedConfig(
    _In_ PW32K_DISPLAY_CONFIG Config,
    _In_ UINT32 PathCount,
    _In_reads_opt_(PathCount) const DISPLAYCONFIG_PATH_INFO *UserPaths,
    _In_ UINT32 ModeCount,
    _In_reads_opt_(ModeCount) const DISPLAYCONFIG_MODE_INFO *UserModes,
    _In_ UINT32 Flags,
    _Out_ PW32K_DISPLAY_REQUEST Request)
{
    DISPLAYCONFIG_PATH_INFO Info;
    NTSTATUS Status = STATUS_SUCCESS;
    ULONG Active = 0;
    LONG Error;
    ULONG Index;

    PAGED_CODE();

    RtlZeroMemory(Request, sizeof(*Request));
    if (PathCount == 0 || UserPaths == NULL || (ModeCount != 0 && UserModes == NULL))
        return ERROR_INVALID_PARAMETER;
    if (PathCount > MAXULONG / sizeof(*UserPaths) || ModeCount > MAXULONG / sizeof(*UserModes))
        return ERROR_INVALID_PARAMETER;
    _SEH2_TRY
    {
        ProbeForRead(UserPaths, PathCount * sizeof(*UserPaths), sizeof(UINT32));
        if (ModeCount != 0)
            ProbeForRead(UserModes, ModeCount * sizeof(*UserModes), sizeof(UINT32));
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    if (!NT_SUCCESS(Status))
        return ERROR_INVALID_PARAMETER;

    for (Index = 0; Index < PathCount; Index++)
    {
        _SEH2_TRY
        {
            Info = UserPaths[Index];
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            Status = _SEH2_GetExceptionCode();
        }
        _SEH2_END;
        if (!NT_SUCCESS(Status))
            return ERROR_INVALID_PARAMETER;
        if (!(Info.flags & DISPLAYCONFIG_PATH_ACTIVE))
            continue;
        Error = W32kCaptureSuppliedPath(Config, &Info, ModeCount, UserModes, Flags, Request);
        if (Error != ERROR_SUCCESS)
            return Error;
    }
    for (Index = 0; Index < Config->Count; Index++)
        Active += Request->Active[Index] ? 1 : 0;
    /* FIXME: a topology of some of the displays is not looked up in the database */
    if (Active == 0 || ((Flags & SDC_TOPOLOGY_SUPPLIED) && Active != Config->Count))
        return ERROR_BAD_CONFIGURATION;
    return ERROR_SUCCESS;
}

static
LONG
W32kSetSuppliedConfig(
    _In_ PW32K_DISPLAY_CONFIG Config,
    _In_ PW32K_DISPLAY_REQUEST Request,
    _In_ DWORD ChangeFlags)
{
    W32K_DISPLAY_CHOICE Choices[W32K_MAX_MONITORS];
    ULONG Count = 0;
    ULONG Index;

    PAGED_CODE();

    for (Index = 0; Index < Config->Count; Index++)
    {
        if (!Request->Active[Index])
            continue;
        Choices[Count].Device = Config->Paths[Index].Device;
        if (Request->Given[Index])
            Choices[Count].Mode = &Request->Modes[Index];
        else
            Choices[Count].Mode = Config->Paths[Index].Detached ? NULL : &Config->Paths[Index].Mode;
        Count++;
    }
    return W32kDisplayChangeError(W32kChangeDisplaySet(Choices, Count, ChangeFlags));
}

LONG
NTAPI
NtUserSetDisplayConfig(
    _In_ UINT32 PathCount,
    _In_reads_opt_(PathCount) DISPLAYCONFIG_PATH_INFO *UserPaths,
    _In_ UINT32 ModeCount,
    _In_reads_opt_(ModeCount) DISPLAYCONFIG_MODE_INFO *UserModes,
    _In_ UINT32 Flags)
{
    PW32K_DISPLAY_CONFIG Config;
    PW32K_DISPLAY_REQUEST Request;
    UNICODE_STRING Empty = { 0 };
    BOOLEAN Stored = TRUE;
    UINT32 Topology;
    LONG Error;

    PAGED_CODE();

    if (!W32kValidSetFlags(Flags))
        return ERROR_INVALID_PARAMETER;
    if ((Flags & SDC_TOPOLOGY_SUPPLIED) && (Flags & SDC_USE_DATABASE_CURRENT))
        Flags &= ~SDC_TOPOLOGY_SUPPLIED;
    Topology = Flags & W32K_SDC_TOPOLOGY_MASK;
    if ((Topology & SDC_USE_DATABASE_CURRENT) && (PathCount != 0 || UserPaths != NULL || ModeCount != 0 || UserModes != NULL))
        return ERROR_INVALID_PARAMETER;
    if ((Topology & SDC_TOPOLOGY_SUPPLIED) && (PathCount == 0 || UserPaths == NULL || ModeCount != 0 || UserModes != NULL))
        return ERROR_INVALID_PARAMETER;

    Error = W32kCaptureDisplayConfig((Flags & SDC_USE_SUPPLIED_DISPLAY_CONFIG) != 0, &Config);
    if (Error != ERROR_SUCCESS)
        return Error;
    Request = ExAllocatePoolWithTag(PagedPool, sizeof(*Request), W32K_TAG_DISPLAY_CONFIG);
    if (Request == NULL)
    {
        W32kFreeDisplayConfig(Config);
        return ERROR_GEN_FAILURE;
    }

    if (Flags & SDC_USE_SUPPLIED_DISPLAY_CONFIG)
    {
        /* TODO: SDC_FORCE_MODE_ENUMERATION and SDC_VIRTUAL_REFRESH_RATE_AWARE */
        Error = W32kCaptureSuppliedConfig(Config, PathCount, UserPaths, ModeCount, UserModes, Flags, Request);
        if (Error == ERROR_SUCCESS)
            Error = W32kSetSuppliedConfig(Config, Request, CDS_TEST);
        if (Error == ERROR_SUCCESS && (Flags & SDC_APPLY))
            Error = W32kSetSuppliedConfig(Config, Request, ((Flags & SDC_SAVE_TO_DATABASE) ? CDS_UPDATEREGISTRY : 0) |
                                                           ((Flags & SDC_NO_OPTIMIZATION) ? CDS_RESET : 0));
    }
    else
    {
        Error = ERROR_SUCCESS;
        if (Topology & SDC_TOPOLOGY_SUPPLIED)
        {
            Error = W32kCaptureSuppliedConfig(Config, PathCount, UserPaths, 0, NULL, Flags, Request);
        }
        else if (Topology != 0 && (Topology & (Topology - 1)) == 0)
        {
            /* TODO: SDC_SAVE_TO_DATABASE */
            Error = W32kSetDisplayTopology(Topology, (Flags & SDC_APPLY) != 0, (Flags & SDC_NO_OPTIMIZATION) != 0);
            Stored = FALSE;
        }
        /* FIXME: of several topologies the one the database holds is taken to be the current one */
        if (Error == ERROR_SUCCESS && (Flags & SDC_APPLY) && Stored)
            Error = W32kDisplayChangeError(W32kChangeDisplayMode(&Empty, NULL, (Flags & SDC_NO_OPTIMIZATION) ? CDS_RESET : 0));
    }

    ExFreePoolWithTag(Request, W32K_TAG_DISPLAY_CONFIG);
    W32kFreeDisplayConfig(Config);
    return Error;
}
