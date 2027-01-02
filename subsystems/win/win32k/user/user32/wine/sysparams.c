
#define WIN32_NO_STATUS
#define _INC_WINDOWS
#define COM_NO_WINDOWS_H
#include <windef.h>
#include <wingdi.h>
#include <winuser.h>
#include <winbase.h>
#include <winreg.h>
#include <d3dkmthk.h>
#include <libernt/rddm/rxgkadvcolor.h>
#include <libernt/rddm/rxgktarget.h>
#include "wine/debug.h"
#include "displaysource.h"

#ifndef NT_SUCCESS
#define NT_SUCCESS(status) ((NTSTATUS)(status) >= 0)
#endif

WINE_DEFAULT_DEBUG_CHANNEL(win);

LONG APIENTRY
NtUserSetDisplayConfig(
    UINT32 numPathArrayElements,
    DISPLAYCONFIG_PATH_INFO *pathArray,
    UINT32 numModeInfoArrayElements,
    DISPLAYCONFIG_MODE_INFO *modeInfoArray,
    UINT32 flags);

/* Only define DISPLAYCONFIG types locally when system headers do not provide them. */


/*
 * Display configuration.
 *
 * Every attached GDI display is one active path.  The WDDM adapter LUID and
 * VidPn source of a display come from D3DKMTOpenAdapterFromGdiDisplayName,
 * which is also what a user-mode driver uses when it later asks
 * DisplayConfigGetDeviceInfo about the same (adapterId, id) pair.  One target
 * per source is assumed and the target takes the source ordinal; clone and
 * multi-target topologies are not described.
 */

#define DISPLAYCONFIG_MAX_PATHS 16
#define DISPLAYCONFIG_MAX_ALL_PATHS 256

#ifndef ARRAY_SIZE
#define ARRAY_SIZE(array) (sizeof(array) / sizeof((array)[0]))
#endif

typedef struct _DISPLAYCONFIG_LOCAL_PATH
{
    WCHAR GdiDeviceName[CCHDEVICENAME];
    WCHAR AdapterDeviceId[128];
    LUID AdapterId;
    UINT32 SourceId;
    UINT32 TargetId;
    DISPLAYCONFIG_VIDEO_OUTPUT_TECHNOLOGY OutputTechnology;
    UINT32 ConnectorInstance;
    UINT32 TargetFlags;
    BYTE Edid[128];
    DEVMODEW Mode;
    BOOL Active;
} DISPLAYCONFIG_LOCAL_PATH;

static BOOL
DisplayConfigResolveAdapter(
    DISPLAYCONFIG_LOCAL_PATH *Path)
{
    D3DKMT_OPENADAPTERFROMGDIDISPLAYNAME Open;
    D3DKMT_CLOSEADAPTER Close;
    D3DKMT_ESCAPE Escape;
    RXGK_TARGET_INFO_PACKET Target;

    memset(&Open, 0, sizeof(Open));
    lstrcpynW(Open.DeviceName, Path->GdiDeviceName, ARRAY_SIZE(Open.DeviceName));
    if (!NT_SUCCESS(D3DKMTOpenAdapterFromGdiDisplayName(&Open)))
        return FALSE;
    Path->AdapterId = Open.AdapterLuid;
    Path->SourceId = Open.VidPnSourceId;

    memset(&Target, 0, sizeof(Target));
    Target.Size = sizeof(Target);
    Target.Version = RXGK_TARGET_INFO_VERSION_1;
    Target.VidPnSourceId = Open.VidPnSourceId;
    memset(&Escape, 0, sizeof(Escape));
    Escape.hAdapter = Open.hAdapter;
    Escape.Type = (D3DKMT_ESCAPETYPE)RXGK_ESCAPE_TARGET_INFO;
    Escape.pPrivateDriverData = &Target;
    Escape.PrivateDriverDataSize = sizeof(Target);
    if (NT_SUCCESS(D3DKMTEscape(&Escape)))
    {
        Path->TargetId = Target.VidPnTargetId;
        Path->OutputTechnology = (DISPLAYCONFIG_VIDEO_OUTPUT_TECHNOLOGY)Target.OutputTechnology;
        Path->ConnectorInstance = Target.ConnectorInstance;
        Path->TargetFlags = Target.Flags;
        memcpy(Path->Edid, Target.Edid, sizeof(Path->Edid));
    }
    else
    {
        /* FIXME: an adapter without a committed topology reports its source id as the target id */
        Path->TargetId = Open.VidPnSourceId;
        Path->OutputTechnology = DISPLAYCONFIG_OUTPUT_TECHNOLOGY_OTHER;
    }

    Close.hAdapter = Open.hAdapter;
    D3DKMTCloseAdapter(&Close);
    return TRUE;
}

/* Collect the attached displays; returns the count or -1 when the WDDM
 * adapter of a display cannot be resolved. */
static int
DisplayConfigCollectPaths(
    DISPLAYCONFIG_LOCAL_PATH *Paths,
    UINT32 Capacity)
{
    DISPLAYCONFIG_LOCAL_PATH Main;
    DISPLAY_DEVICEW Device;
    DWORD Index;
    UINT32 Count = 0, Primary = 0;

    for (Index = 0; Count < Capacity; Index++)
    {
        DISPLAYCONFIG_LOCAL_PATH *Path = &Paths[Count];

        memset(&Device, 0, sizeof(Device));
        Device.cb = sizeof(Device);
        if (!EnumDisplayDevicesW(NULL, Index, &Device, 0))
            break;
        if (!(Device.StateFlags & DISPLAY_DEVICE_ATTACHED_TO_DESKTOP) ||
            (Device.StateFlags & DISPLAY_DEVICE_MIRRORING_DRIVER))
            continue;

        memset(Path, 0, sizeof(*Path));
        lstrcpynW(Path->GdiDeviceName, Device.DeviceName, ARRAY_SIZE(Path->GdiDeviceName));
        lstrcpynW(Path->AdapterDeviceId, Device.DeviceID, ARRAY_SIZE(Path->AdapterDeviceId));
        Path->Mode.dmSize = sizeof(Path->Mode);
        if (!EnumDisplaySettingsW(Device.DeviceName, ENUM_CURRENT_SETTINGS, &Path->Mode))
            continue;
        if (!DisplayConfigResolveAdapter(Path))
            return -1;
        Path->Active = TRUE;
        if (Device.StateFlags & DISPLAY_DEVICE_PRIMARY_DEVICE)
            Primary = Count;
        Count++;
    }
    /* Paths come in priority order, and the main display is the most important */
    if (Primary != 0)
    {
        Main = Paths[Primary];
        memmove(&Paths[1], &Paths[0], Primary * sizeof(*Paths));
        Paths[0] = Main;
    }
    return (int)Count;
}

static BOOL
DisplayConfigTargetIsActive(
    const DISPLAYCONFIG_LOCAL_PATH *Paths,
    UINT32 ActiveCount,
    LUID AdapterId,
    UINT32 TargetId)
{
    UINT32 Index;

    for (Index = 0; Index < ActiveCount; Index++)
    {
        if (Paths[Index].AdapterId.LowPart == AdapterId.LowPart &&
            Paths[Index].AdapterId.HighPart == AdapterId.HighPart && Paths[Index].TargetId == TargetId)
        {
            return TRUE;
        }
    }
    return FALSE;
}

static VOID
DisplayConfigFindSourceDevice(
    DISPLAYCONFIG_LOCAL_PATH *Path,
    D3DKMT_HANDLE Adapter)
{
    RXGK_SOURCE_DEVICE_PACKET Source;
    D3DKMT_ESCAPE Escape;
    DISPLAY_DEVICEW Device;
    WCHAR ValueName[24], DeviceKey[ARRAY_SIZE(Device.DeviceKey)];
    DWORD Index, Size;
    HKEY Key;
    LONG Error;

    memset(&Source, 0, sizeof(Source));
    Source.Size = sizeof(Source);
    Source.Version = RXGK_SOURCE_DEVICE_VERSION_1;
    Source.VidPnSourceId = Path->SourceId;
    memset(&Escape, 0, sizeof(Escape));
    Escape.hAdapter = Adapter;
    Escape.Type = (D3DKMT_ESCAPETYPE)RXGK_ESCAPE_SOURCE_DEVICE;
    Escape.pPrivateDriverData = &Source;
    Escape.PrivateDriverDataSize = sizeof(Source);
    if (!NT_SUCCESS(D3DKMTEscape(&Escape)))
        return;
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, L"HARDWARE\\DEVICEMAP\\VIDEO", 0, KEY_QUERY_VALUE, &Key) != ERROR_SUCCESS)
        return;
    wsprintfW(ValueName, L"\\Device\\Video%u", Source.DeviceNumber);
    Size = sizeof(DeviceKey) - sizeof(WCHAR);
    memset(DeviceKey, 0, sizeof(DeviceKey));
    Error = RegQueryValueExW(Key, ValueName, NULL, NULL, (BYTE *)DeviceKey, &Size);
    RegCloseKey(Key);
    if (Error != ERROR_SUCCESS)
        return;

    for (Index = 0; ; Index++)
    {
        memset(&Device, 0, sizeof(Device));
        Device.cb = sizeof(Device);
        if (!EnumDisplayDevicesW(NULL, Index, &Device, 0))
            return;
        if (!(Device.StateFlags & DISPLAY_DEVICE_MIRRORING_DRIVER) && lstrcmpiW(Device.DeviceKey, DeviceKey) == 0)
        {
            lstrcpynW(Path->GdiDeviceName, Device.DeviceName, ARRAY_SIZE(Path->GdiDeviceName));
            lstrcpynW(Path->AdapterDeviceId, Device.DeviceID, ARRAY_SIZE(Path->AdapterDeviceId));
            return;
        }
    }
}

static VOID
DisplayConfigNameSource(
    DISPLAYCONFIG_LOCAL_PATH *Path,
    const DISPLAYCONFIG_LOCAL_PATH *Named,
    D3DKMT_HANDLE Adapter)
{
    for (; Named < Path; Named++)
    {
        if (Named->AdapterId.LowPart == Path->AdapterId.LowPart &&
            Named->AdapterId.HighPart == Path->AdapterId.HighPart && Named->SourceId == Path->SourceId)
        {
            memcpy(Path->GdiDeviceName, Named->GdiDeviceName, sizeof(Path->GdiDeviceName));
            memcpy(Path->AdapterDeviceId, Named->AdapterDeviceId, sizeof(Path->AdapterDeviceId));
            return;
        }
    }
    DisplayConfigFindSourceDevice(Path, Adapter);
}

static UINT32
DisplayConfigCollectInactivePaths(
    DISPLAYCONFIG_LOCAL_PATH *Paths,
    UINT32 ActiveCount,
    UINT32 Capacity,
    BOOL ActiveTargets)
{
    D3DKMT_ENUMADAPTERS2 Enum;
    D3DKMT_ADAPTERINFO *Adapters;
    D3DKMT_CLOSEADAPTER Close;
    D3DKMT_ESCAPE Escape;
    RXGK_TARGET_ENUM_PACKET Target;
    UINT32 Count = ActiveCount;
    ULONG Adapter;
    UINT32 Cursor, Source, Active;
    BOOL Driven;

    memset(&Enum, 0, sizeof(Enum));
    if (!NT_SUCCESS(D3DKMTEnumAdapters2(&Enum)) || Enum.NumAdapters == 0)
        return Count;
    Adapters = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, Enum.NumAdapters * sizeof(*Adapters));
    if (Adapters == NULL)
        return Count;
    Enum.pAdapters = Adapters;
    if (!NT_SUCCESS(D3DKMTEnumAdapters2(&Enum)))
        Enum.NumAdapters = 0;

    for (Adapter = 0; Adapter < Enum.NumAdapters; Adapter++)
    {
        for (Cursor = 0; ; Cursor = Target.VidPnTargetId + 1)
        {
            memset(&Target, 0, sizeof(Target));
            Target.Size = sizeof(Target);
            Target.Version = RXGK_TARGET_ENUM_VERSION_1;
            Target.Index = Cursor;
            memset(&Escape, 0, sizeof(Escape));
            Escape.hAdapter = Adapters[Adapter].hAdapter;
            Escape.Type = (D3DKMT_ESCAPETYPE)RXGK_ESCAPE_TARGET_ENUM;
            Escape.pPrivateDriverData = &Target;
            Escape.PrivateDriverDataSize = sizeof(Target);
            if (!NT_SUCCESS(D3DKMTEscape(&Escape)) || Target.VidPnTargetId < Cursor || Target.VidPnTargetId == ~0U)
                break;
            Driven = DisplayConfigTargetIsActive(Paths, ActiveCount, Adapters[Adapter].AdapterLuid, Target.VidPnTargetId);
            if (Driven && !ActiveTargets)
                continue;
            for (Source = 0; Source < Adapters[Adapter].NumOfSources && Count < Capacity; Source++)
            {
                DISPLAYCONFIG_LOCAL_PATH *Path;

                for (Active = 0; Driven && Active < ActiveCount; Active++)
                {
                    if (Paths[Active].AdapterId.LowPart == Adapters[Adapter].AdapterLuid.LowPart &&
                        Paths[Active].AdapterId.HighPart == Adapters[Adapter].AdapterLuid.HighPart &&
                        Paths[Active].SourceId == Source && Paths[Active].TargetId == Target.VidPnTargetId)
                    {
                        break;
                    }
                }
                if (Driven && Active < ActiveCount)
                    continue;
                Path = &Paths[Count++];
                memset(Path, 0, sizeof(*Path));
                Path->AdapterId = Adapters[Adapter].AdapterLuid;
                Path->SourceId = Source;
                Path->TargetId = Target.VidPnTargetId;
                Path->OutputTechnology = (DISPLAYCONFIG_VIDEO_OUTPUT_TECHNOLOGY)Target.OutputTechnology;
                Path->ConnectorInstance = Target.ConnectorInstance;
                Path->TargetFlags = Target.Flags;
                memcpy(Path->Edid, Target.Edid, sizeof(Path->Edid));
                DisplayConfigNameSource(Path, &Paths[ActiveCount], Adapters[Adapter].hAdapter);
            }
        }
        Close.hAdapter = Adapters[Adapter].hAdapter;
        D3DKMTCloseAdapter(&Close);
    }
    HeapFree(GetProcessHeap(), 0, Adapters);
    return Count;
}

static DISPLAYCONFIG_LOCAL_PATH *
DisplayConfigAllocatePaths(VOID)
{
    return HeapAlloc(GetProcessHeap(), 0, DISPLAYCONFIG_MAX_ALL_PATHS * sizeof(DISPLAYCONFIG_LOCAL_PATH));
}

static VOID
DisplayConfigFreePaths(
    DISPLAYCONFIG_LOCAL_PATH *Paths)
{
    HeapFree(GetProcessHeap(), 0, Paths);
}

static BOOL
DisplayConfigValidQueryFlags(
    UINT32 flags)
{
    UINT32 scope = flags & (QDC_ALL_PATHS | QDC_ONLY_ACTIVE_PATHS | QDC_DATABASE_CURRENT);

    if (scope != QDC_ALL_PATHS && scope != QDC_ONLY_ACTIVE_PATHS && scope != QDC_DATABASE_CURRENT)
        return FALSE;
    return (flags & ~(scope | QDC_VIRTUAL_MODE_AWARE | QDC_INCLUDE_HMD | QDC_VIRTUAL_REFRESH_RATE_AWARE)) == 0;
}

static DISPLAYCONFIG_PIXELFORMAT
DisplayConfigPixelFormat(
    DWORD BitsPerPel)
{
    switch (BitsPerPel)
    {
        case 8:  return DISPLAYCONFIG_PIXELFORMAT_8BPP;
        case 16: return DISPLAYCONFIG_PIXELFORMAT_16BPP;
        case 24: return DISPLAYCONFIG_PIXELFORMAT_24BPP;
        case 32: return DISPLAYCONFIG_PIXELFORMAT_32BPP;
        default: return DISPLAYCONFIG_PIXELFORMAT_NONGDI;
    }
}

static SIZE
DisplayConfigUnrotatedSize(
    const DEVMODEW *Mode)
{
    const BOOL Sideways = (Mode->dmFields & DM_DISPLAYORIENTATION) &&
                          (Mode->dmDisplayOrientation == DMDO_90 || Mode->dmDisplayOrientation == DMDO_270);
    SIZE Size;

    Size.cx = Sideways ? Mode->dmPelsHeight : Mode->dmPelsWidth;
    Size.cy = Sideways ? Mode->dmPelsWidth : Mode->dmPelsHeight;
    return Size;
}

static void
DisplayConfigFillSignal(
    const DEVMODEW *Mode,
    DISPLAYCONFIG_VIDEO_SIGNAL_INFO *Signal)
{
    UINT32 Refresh = Mode->dmDisplayFrequency > 1 ? Mode->dmDisplayFrequency : 60;
    SIZE Size = DisplayConfigUnrotatedSize(Mode);

    memset(Signal, 0, sizeof(*Signal));
    Signal->activeSize.cx = Size.cx;
    Signal->activeSize.cy = Size.cy;
    Signal->totalSize = Signal->activeSize;
    Signal->pixelRate = (UINT64)Mode->dmPelsWidth * Mode->dmPelsHeight * Refresh;
    Signal->hSyncFreq.Numerator = Signal->activeSize.cy * Refresh;
    Signal->hSyncFreq.Denominator = 1;
    Signal->vSyncFreq.Numerator = Refresh;
    Signal->vSyncFreq.Denominator = 1;
    Signal->videoStandard = 0; /* D3DKMDT_VSS_OTHER */
    Signal->scanLineOrdering = (Mode->dmDisplayFlags & DM_INTERLACED) ?
        DISPLAYCONFIG_SCANLINE_ORDERING_INTERLACED : DISPLAYCONFIG_SCANLINE_ORDERING_PROGRESSIVE;
}

static DISPLAYCONFIG_ROTATION
DisplayConfigRotation(
    const DEVMODEW *Mode)
{
    C_ASSERT(DISPLAYCONFIG_ROTATION_ROTATE90 - DISPLAYCONFIG_ROTATION_IDENTITY == DMDO_90);
    C_ASSERT(DISPLAYCONFIG_ROTATION_ROTATE180 - DISPLAYCONFIG_ROTATION_IDENTITY == DMDO_180);
    C_ASSERT(DISPLAYCONFIG_ROTATION_ROTATE270 - DISPLAYCONFIG_ROTATION_IDENTITY == DMDO_270);
    if (!(Mode->dmFields & DM_DISPLAYORIENTATION) || Mode->dmDisplayOrientation > DMDO_270)
        return DISPLAYCONFIG_ROTATION_IDENTITY;
    return (DISPLAYCONFIG_ROTATION)(DISPLAYCONFIG_ROTATION_IDENTITY + Mode->dmDisplayOrientation);
}

LONG
WINAPI
GetDisplayConfigBufferSizes(
    UINT32 flags,
    UINT32 *numPathArrayElements,
    UINT32 *numModeInfoArrayElements)
{
    DISPLAYCONFIG_LOCAL_PATH *Paths;
    UINT32 Total;
    int Count;

    if (numPathArrayElements == NULL || numModeInfoArrayElements == NULL)
        return ERROR_INVALID_PARAMETER;
    *numPathArrayElements = 0;
    if (!DisplayConfigValidQueryFlags(flags))
        return ERROR_INVALID_PARAMETER;

    Paths = DisplayConfigAllocatePaths();
    if (Paths == NULL)
        return ERROR_NOT_ENOUGH_MEMORY;
    Count = DisplayConfigCollectPaths(Paths, DISPLAYCONFIG_MAX_ALL_PATHS);
    if (Count < 0)
    {
        DisplayConfigFreePaths(Paths);
        return ERROR_GEN_FAILURE;
    }
    Total = (flags & QDC_ALL_PATHS) ? DisplayConfigCollectInactivePaths(Paths, Count, DISPLAYCONFIG_MAX_ALL_PATHS, TRUE) : (UINT32)Count;
    DisplayConfigFreePaths(Paths);
    *numPathArrayElements = Total;
    *numModeInfoArrayElements = Count * ((flags & QDC_VIRTUAL_MODE_AWARE) ? 3 : 2);
    return ERROR_SUCCESS;
}

LONG
WINAPI
QueryDisplayConfig(
    UINT32                    flags,
    UINT32                    *numPathArrayElements,
    DISPLAYCONFIG_PATH_INFO   *pathArray,
    UINT32                    *numModeInfoArrayElements,
    DISPLAYCONFIG_MODE_INFO   *modeInfoArray,
    DISPLAYCONFIG_TOPOLOGY_ID *currentTopologyId)
{
    DISPLAYCONFIG_LOCAL_PATH *Paths;
    UINT32 ModesPerPath = (flags & QDC_VIRTUAL_MODE_AWARE) ? 3 : 2;
    UINT32 Total;
    LONG Result;
    int Count;
    int Index;

    if (numPathArrayElements == NULL || numModeInfoArrayElements == NULL)
        return ERROR_INVALID_PARAMETER;
    if (!*numPathArrayElements || !*numModeInfoArrayElements)
        return ERROR_INVALID_PARAMETER;
    if (pathArray == NULL || modeInfoArray == NULL)
        return ERROR_INVALID_PARAMETER;
    if (!DisplayConfigValidQueryFlags(flags))
        return ERROR_INVALID_PARAMETER;
    /* The topology id is defined only for the database query. */
    if ((flags & QDC_DATABASE_CURRENT) ? currentTopologyId == NULL : currentTopologyId != NULL)
        return ERROR_INVALID_PARAMETER;

    Paths = DisplayConfigAllocatePaths();
    if (Paths == NULL)
        return ERROR_NOT_ENOUGH_MEMORY;
    Count = DisplayConfigCollectPaths(Paths, DISPLAYCONFIG_MAX_ALL_PATHS);
    if (Count < 0)
    {
        Result = ERROR_GEN_FAILURE;
        goto Done;
    }
    Total = (flags & QDC_ALL_PATHS) ? DisplayConfigCollectInactivePaths(Paths, Count, DISPLAYCONFIG_MAX_ALL_PATHS, TRUE) : (UINT32)Count;
    if (*numPathArrayElements < Total || *numModeInfoArrayElements < (UINT32)Count * ModesPerPath)
    {
        Result = ERROR_INSUFFICIENT_BUFFER;
        goto Done;
    }

    for (Index = 0; Index < Count; Index++)
    {
        const DISPLAYCONFIG_LOCAL_PATH *Local = &Paths[Index];
        DISPLAYCONFIG_PATH_INFO *Path = &pathArray[Index];
        DISPLAYCONFIG_MODE_INFO *SourceMode = &modeInfoArray[Index * ModesPerPath];
        DISPLAYCONFIG_MODE_INFO *TargetMode = &modeInfoArray[Index * ModesPerPath + 1];
        UINT32 Refresh = Local->Mode.dmDisplayFrequency > 1 ? Local->Mode.dmDisplayFrequency : 60;

        memset(Path, 0, sizeof(*Path));
        Path->sourceInfo.adapterId = Local->AdapterId;
        Path->sourceInfo.id = Local->SourceId;
        if (flags & QDC_VIRTUAL_MODE_AWARE)
        {
            Path->sourceInfo.sourceModeInfoIdx = Index * ModesPerPath;
            Path->sourceInfo.cloneGroupId = DISPLAYCONFIG_PATH_CLONE_GROUP_INVALID;
        }
        else
        {
            Path->sourceInfo.modeInfoIdx = Index * ModesPerPath;
        }
        Path->sourceInfo.statusFlags = DISPLAYCONFIG_SOURCE_IN_USE;
        Path->targetInfo.adapterId = Local->AdapterId;
        Path->targetInfo.id = Local->TargetId;
        if (flags & QDC_VIRTUAL_MODE_AWARE)
        {
            Path->targetInfo.targetModeInfoIdx = Index * ModesPerPath + 1;
            Path->targetInfo.desktopModeInfoIdx = Index * ModesPerPath + 2;
        }
        else
        {
            Path->targetInfo.modeInfoIdx = Index * ModesPerPath + 1;
        }
        Path->targetInfo.outputTechnology = Local->OutputTechnology;
        Path->targetInfo.rotation = DisplayConfigRotation(&Local->Mode);
        Path->targetInfo.scaling = DISPLAYCONFIG_SCALING_IDENTITY;
        Path->targetInfo.refreshRate.Numerator = Refresh;
        Path->targetInfo.refreshRate.Denominator = 1;
        Path->targetInfo.scanLineOrdering = (Local->Mode.dmDisplayFlags & DM_INTERLACED) ?
            DISPLAYCONFIG_SCANLINE_ORDERING_INTERLACED : DISPLAYCONFIG_SCANLINE_ORDERING_PROGRESSIVE;
        Path->targetInfo.targetAvailable = TRUE;
        Path->targetInfo.statusFlags = DISPLAYCONFIG_TARGET_IN_USE;
        Path->flags = DISPLAYCONFIG_PATH_ACTIVE;
        if (flags & QDC_VIRTUAL_MODE_AWARE)
            Path->flags |= DISPLAYCONFIG_PATH_SUPPORT_VIRTUAL_MODE;

        memset(SourceMode, 0, sizeof(*SourceMode));
        SourceMode->infoType = DISPLAYCONFIG_MODE_INFO_TYPE_SOURCE;
        SourceMode->id = Local->SourceId;
        SourceMode->adapterId = Local->AdapterId;
        SourceMode->sourceMode.width = DisplayConfigUnrotatedSize(&Local->Mode).cx;
        SourceMode->sourceMode.height = DisplayConfigUnrotatedSize(&Local->Mode).cy;
        SourceMode->sourceMode.pixelFormat = DisplayConfigPixelFormat(Local->Mode.dmBitsPerPel);
        SourceMode->sourceMode.position.x = Local->Mode.dmPosition.x;
        SourceMode->sourceMode.position.y = Local->Mode.dmPosition.y;

        memset(TargetMode, 0, sizeof(*TargetMode));
        TargetMode->infoType = DISPLAYCONFIG_MODE_INFO_TYPE_TARGET;
        TargetMode->id = Local->TargetId;
        TargetMode->adapterId = Local->AdapterId;
        DisplayConfigFillSignal(&Local->Mode, &TargetMode->targetMode.targetVideoSignalInfo);
        if (flags & QDC_DATABASE_CURRENT)
        {
            TargetMode->targetMode.targetVideoSignalInfo.totalSize.cx = 0;
            TargetMode->targetMode.targetVideoSignalInfo.totalSize.cy = 0;
        }

        if (flags & QDC_VIRTUAL_MODE_AWARE)
        {
            DISPLAYCONFIG_MODE_INFO *DesktopMode = &modeInfoArray[Index * ModesPerPath + 2];

            memset(DesktopMode, 0, sizeof(*DesktopMode));
            DesktopMode->infoType = DISPLAYCONFIG_MODE_INFO_TYPE_DESKTOP_IMAGE;
            DesktopMode->id = Local->TargetId;
            DesktopMode->adapterId = Local->AdapterId;
            DesktopMode->desktopImageInfo.PathSourceSize.x = Local->Mode.dmPelsWidth;
            DesktopMode->desktopImageInfo.PathSourceSize.y = Local->Mode.dmPelsHeight;
            DesktopMode->desktopImageInfo.DesktopImageRegion.right = Local->Mode.dmPelsWidth;
            DesktopMode->desktopImageInfo.DesktopImageRegion.bottom = Local->Mode.dmPelsHeight;
            DesktopMode->desktopImageInfo.DesktopImageClip = DesktopMode->desktopImageInfo.DesktopImageRegion;
        }
    }

    for (Index = Count; (UINT32)Index < Total; Index++)
    {
        const DISPLAYCONFIG_LOCAL_PATH *Local = &Paths[Index];
        DISPLAYCONFIG_PATH_INFO *Path = &pathArray[Index];

        memset(Path, 0, sizeof(*Path));
        Path->sourceInfo.adapterId = Local->AdapterId;
        Path->sourceInfo.id = Local->SourceId;
        Path->targetInfo.adapterId = Local->AdapterId;
        Path->targetInfo.id = Local->TargetId;
        if (flags & QDC_VIRTUAL_MODE_AWARE)
        {
            Path->sourceInfo.sourceModeInfoIdx = DISPLAYCONFIG_PATH_SOURCE_MODE_IDX_INVALID;
            Path->sourceInfo.cloneGroupId = DISPLAYCONFIG_PATH_CLONE_GROUP_INVALID;
            Path->targetInfo.targetModeInfoIdx = DISPLAYCONFIG_PATH_TARGET_MODE_IDX_INVALID;
            Path->targetInfo.desktopModeInfoIdx = DISPLAYCONFIG_PATH_DESKTOP_IMAGE_IDX_INVALID;
            Path->flags = DISPLAYCONFIG_PATH_SUPPORT_VIRTUAL_MODE;
        }
        else
        {
            Path->sourceInfo.modeInfoIdx = DISPLAYCONFIG_PATH_MODE_IDX_INVALID;
            Path->targetInfo.modeInfoIdx = DISPLAYCONFIG_PATH_MODE_IDX_INVALID;
        }
        Path->targetInfo.outputTechnology = Local->OutputTechnology;
        Path->targetInfo.targetAvailable = (Local->TargetFlags & RXGK_TARGET_INFO_CONNECTED) != 0;
    }

    *numPathArrayElements = Total;
    *numModeInfoArrayElements = Count * ModesPerPath;
    if (currentTopologyId != NULL)
        *currentTopologyId = Count > 1 ? DISPLAYCONFIG_TOPOLOGY_EXTEND : DISPLAYCONFIG_TOPOLOGY_INTERNAL;
    Result = ERROR_SUCCESS;

Done:
    DisplayConfigFreePaths(Paths);
    return Result;
}

/* The advanced colour state of the output a path's source drives, from
 * dxgkrnl (RXGK_ESCAPE_ADVANCED_COLOR). */
static NTSTATUS
DisplayConfigAdvancedColor(
    const DISPLAYCONFIG_LOCAL_PATH *Path,
    RXGK_ADVANCED_COLOR_PACKET *Packet)
{
    D3DKMT_OPENADAPTERFROMGDIDISPLAYNAME Open;
    D3DKMT_CLOSEADAPTER Close;
    D3DKMT_ESCAPE Escape;
    NTSTATUS Status;

    memset(&Open, 0, sizeof(Open));
    lstrcpynW(Open.DeviceName, Path->GdiDeviceName, ARRAY_SIZE(Open.DeviceName));
    Status = D3DKMTOpenAdapterFromGdiDisplayName(&Open);
    if (!NT_SUCCESS(Status))
        return Status;

    Packet->Size = sizeof(*Packet);
    Packet->Version = RXGK_ADVANCED_COLOR_VERSION_1;
    Packet->VidPnSourceId = Open.VidPnSourceId;
    memset(&Escape, 0, sizeof(Escape));
    Escape.hAdapter = Open.hAdapter;
    Escape.Type = (D3DKMT_ESCAPETYPE)RXGK_ESCAPE_ADVANCED_COLOR;
    Escape.pPrivateDriverData = Packet;
    Escape.PrivateDriverDataSize = sizeof(*Packet);
    Status = D3DKMTEscape(&Escape);

    Close.hAdapter = Open.hAdapter;
    D3DKMTCloseAdapter(&Close);
    return Status;
}

/* The display name descriptor (tag 0xFC) of a base EDID block, without its
 * line feed and padding. */
static BOOL
DisplayConfigEdidName(
    const BYTE *Edid,
    WCHAR *Name,
    UINT32 Capacity)
{
    UINT32 Descriptor;
    UINT32 Length;

    for (Descriptor = 0; Descriptor < 4; Descriptor++)
    {
        const BYTE *Block = &Edid[54 + Descriptor * 18];

        if (Block[0] != 0 || Block[1] != 0 || Block[3] != 0xFC)
            continue;
        for (Length = 0; Length < 13 && Length + 1 < Capacity && Block[5 + Length] != 0 &&
             Block[5 + Length] != 0x0A; Length++)
        {
            Name[Length] = Block[5 + Length];
        }
        while (Length != 0 && Name[Length - 1] == L' ')
            Length--;
        Name[Length] = 0;
        return Length != 0;
    }
    return FALSE;
}

static LONG
DisplayConfigStatusToError(
    NTSTATUS Status)
{
    if (NT_SUCCESS(Status))
        return ERROR_SUCCESS;
    if (Status == (NTSTATUS)0xC00000BBL) /* STATUS_NOT_SUPPORTED */
        return ERROR_NOT_SUPPORTED;
    if (Status == (NTSTATUS)0xC000000DL) /* STATUS_INVALID_PARAMETER */
        return ERROR_INVALID_PARAMETER;
    return ERROR_GEN_FAILURE;
}

static BOOL
DisplayConfigEdidPreferredSignal(
    const BYTE *Edid,
    DISPLAYCONFIG_VIDEO_SIGNAL_INFO *Signal)
{
    const BYTE *Timing = Edid + 54;
    UINT64 PixelRate = (UINT64)(Timing[0] | (Timing[1] << 8)) * 10000;
    UINT32 HActive = Timing[2] | ((Timing[4] & 0xF0) << 4);
    UINT32 HBlank = Timing[3] | ((Timing[4] & 0x0F) << 8);
    UINT32 VActive = Timing[5] | ((Timing[7] & 0xF0) << 4);
    UINT32 VBlank = Timing[6] | ((Timing[7] & 0x0F) << 8);

    if (PixelRate == 0 || HActive == 0 || VActive == 0 || (Timing[17] & 0x80))
        return FALSE;
    memset(Signal, 0, sizeof(*Signal));
    Signal->pixelRate = PixelRate;
    Signal->activeSize.cx = HActive;
    Signal->activeSize.cy = VActive;
    Signal->totalSize.cx = HActive + HBlank;
    Signal->totalSize.cy = VActive + VBlank;
    Signal->hSyncFreq.Numerator = (UINT32)PixelRate;
    Signal->hSyncFreq.Denominator = Signal->totalSize.cx;
    Signal->vSyncFreq.Numerator = (UINT32)PixelRate;
    Signal->vSyncFreq.Denominator = Signal->totalSize.cx * Signal->totalSize.cy;
    Signal->videoStandard = 0; /* D3DKMDT_VSS_OTHER */
    Signal->scanLineOrdering = DISPLAYCONFIG_SCANLINE_ORDERING_PROGRESSIVE;
    return TRUE;
}

static VOID
DisplayConfigTargetMonitorPath(
    const DISPLAYCONFIG_LOCAL_PATH *Local,
    WCHAR *Path,
    UINT32 Length)
{
    D3DKMT_OPENADAPTERFROMLUID Open;
    RXGK_TARGET_MONITOR_PACKET Target;
    D3DKMT_CLOSEADAPTER Close;
    D3DKMT_ESCAPE Escape;

    memset(&Open, 0, sizeof(Open));
    Open.AdapterLuid = Local->AdapterId;
    if (!NT_SUCCESS(D3DKMTOpenAdapterFromLuid(&Open)))
        return;
    memset(&Target, 0, sizeof(Target));
    Target.Size = sizeof(Target);
    Target.Version = RXGK_TARGET_MONITOR_VERSION_1;
    Target.VidPnTargetId = Local->TargetId;
    memset(&Escape, 0, sizeof(Escape));
    Escape.hAdapter = Open.hAdapter;
    Escape.Type = (D3DKMT_ESCAPETYPE)RXGK_ESCAPE_TARGET_MONITOR;
    Escape.pPrivateDriverData = &Target;
    Escape.PrivateDriverDataSize = sizeof(Target);
    if (NT_SUCCESS(D3DKMTEscape(&Escape)))
        lstrcpynW(Path, Target.InterfaceName, Length);
    Close.hAdapter = Open.hAdapter;
    D3DKMTCloseAdapter(&Close);
}

static const DISPLAYCONFIG_LOCAL_PATH *
DisplayConfigFindPath(
    const DISPLAYCONFIG_DEVICE_INFO_HEADER *packet,
    const DISPLAYCONFIG_LOCAL_PATH *Paths,
    int Count,
    BOOL *AdapterFound)
{
    int Index;

    *AdapterFound = FALSE;
    for (Index = 0; Index < Count; Index++)
    {
        UINT32 Id = (packet->type == DISPLAYCONFIG_DEVICE_INFO_GET_SOURCE_NAME ||
                     packet->type == DISPLAYCONFIG_DEVICE_INFO_GET_SOURCE_DPI_SCALE) ?
            Paths[Index].SourceId : Paths[Index].TargetId;

        if (Paths[Index].AdapterId.LowPart != packet->adapterId.LowPart ||
            Paths[Index].AdapterId.HighPart != packet->adapterId.HighPart)
        {
            continue;
        }
        *AdapterFound = TRUE;
        if (packet->type == DISPLAYCONFIG_DEVICE_INFO_GET_SOURCE_NAME && Paths[Index].GdiDeviceName[0] == 0)
            continue;
        if (packet->type == DISPLAYCONFIG_DEVICE_INFO_GET_ADAPTER_NAME || Id == packet->id)
            return &Paths[Index];
    }
    return NULL;
}

/***********************************************************************
 *              DisplayConfigGetDeviceInfo (USER32.@)
 */
static LONG
DisplayConfigAnswerDeviceInfo(
    DISPLAYCONFIG_DEVICE_INFO_HEADER *packet,
    const DISPLAYCONFIG_LOCAL_PATH *Paths,
    int Count)
{
    const DISPLAYCONFIG_LOCAL_PATH *Local;
    BOOL AdapterFound;
    UINT32 ExpectedSize;

    if (packet->type == DISPLAYCONFIG_DEVICE_INFO_GET_SOURCE_DPI_SCALE)
        ExpectedSize = sizeof(DISPLAYCONFIG_GET_SOURCE_DPI_SCALE);
    else switch (packet->type)
    {
        case DISPLAYCONFIG_DEVICE_INFO_GET_SOURCE_NAME:
            ExpectedSize = sizeof(DISPLAYCONFIG_SOURCE_DEVICE_NAME);
            break;
        case DISPLAYCONFIG_DEVICE_INFO_GET_TARGET_NAME:
            ExpectedSize = sizeof(DISPLAYCONFIG_TARGET_DEVICE_NAME);
            break;
        case DISPLAYCONFIG_DEVICE_INFO_GET_TARGET_PREFERRED_MODE:
            ExpectedSize = sizeof(DISPLAYCONFIG_TARGET_PREFERRED_MODE);
            break;
        case DISPLAYCONFIG_DEVICE_INFO_GET_ADAPTER_NAME:
            ExpectedSize = sizeof(DISPLAYCONFIG_ADAPTER_NAME);
            break;
        case DISPLAYCONFIG_DEVICE_INFO_GET_TARGET_BASE_TYPE:
            ExpectedSize = sizeof(DISPLAYCONFIG_TARGET_BASE_TYPE);
            break;
        case DISPLAYCONFIG_DEVICE_INFO_GET_SUPPORT_VIRTUAL_RESOLUTION:
            ExpectedSize = sizeof(DISPLAYCONFIG_SUPPORT_VIRTUAL_RESOLUTION);
            break;
        case DISPLAYCONFIG_DEVICE_INFO_GET_ADVANCED_COLOR_INFO_2:
            ExpectedSize = sizeof(DISPLAYCONFIG_GET_ADVANCED_COLOR_INFO_2);
            break;
        case DISPLAYCONFIG_DEVICE_INFO_GET_ADVANCED_COLOR_INFO:
            ExpectedSize = sizeof(DISPLAYCONFIG_GET_ADVANCED_COLOR_INFO);
            break;
        case DISPLAYCONFIG_DEVICE_INFO_GET_SDR_WHITE_LEVEL:
            ExpectedSize = sizeof(DISPLAYCONFIG_SDR_WHITE_LEVEL);
            break;
        default:
            FIXME("DisplayConfigGetDeviceInfo: type %d not supported\n", packet->type);
            return ERROR_INVALID_PARAMETER;
    }
    if (packet->size != ExpectedSize)
        return ERROR_INVALID_PARAMETER;

    Local = DisplayConfigFindPath(packet, Paths, Count, &AdapterFound);
    if (packet->type == DISPLAYCONFIG_DEVICE_INFO_GET_SUPPORT_VIRTUAL_RESOLUTION)
    {
        DISPLAYCONFIG_SUPPORT_VIRTUAL_RESOLUTION *Virtual = (DISPLAYCONFIG_SUPPORT_VIRTUAL_RESOLUTION *)packet;

        if (!AdapterFound)
            return ERROR_INVALID_PARAMETER;
        Virtual->value = 0;
        return Local ? ERROR_SUCCESS : ERROR_DEV_NOT_EXIST;
    }
    if (packet->type == DISPLAYCONFIG_DEVICE_INFO_GET_ADVANCED_COLOR_INFO_2)
    {
        if (!AdapterFound)
            return ERROR_INVALID_PARAMETER;
        /* An inactive target may share a source name with another target. */
        if (!Local || !Local->Active)
            return ERROR_GEN_FAILURE;
    }
    if (Local == NULL && AdapterFound &&
        (packet->type == DISPLAYCONFIG_DEVICE_INFO_GET_TARGET_NAME ||
         packet->type == DISPLAYCONFIG_DEVICE_INFO_GET_TARGET_BASE_TYPE))
    {
        return ERROR_INVALID_PARAMETER;
    }
    if (Local == NULL)
        return ERROR_GEN_FAILURE;

    if (packet->type == DISPLAYCONFIG_DEVICE_INFO_GET_SOURCE_DPI_SCALE)
    {
        DISPLAYCONFIG_GET_SOURCE_DPI_SCALE *Scale = (DISPLAYCONFIG_GET_SOURCE_DPI_SCALE *)packet;

        Scale->minRelativeScaleStep = 0;
        Scale->curRelativeScaleStep = 0;
        Scale->maxRelativeScaleStep = 0;
        return ERROR_SUCCESS;
    }

    switch (packet->type)
    {
        case DISPLAYCONFIG_DEVICE_INFO_GET_SOURCE_NAME:
        {
            DISPLAYCONFIG_SOURCE_DEVICE_NAME *Name = (DISPLAYCONFIG_SOURCE_DEVICE_NAME *)packet;

            lstrcpynW(Name->viewGdiDeviceName, Local->GdiDeviceName, ARRAY_SIZE(Name->viewGdiDeviceName));
            return ERROR_SUCCESS;
        }
        case DISPLAYCONFIG_DEVICE_INFO_GET_TARGET_NAME:
        {
            DISPLAYCONFIG_TARGET_DEVICE_NAME *Name = (DISPLAYCONFIG_TARGET_DEVICE_NAME *)packet;
            DISPLAY_DEVICEW Monitor;

            memset(&Name->flags, 0, (char *)(Name + 1) - (char *)&Name->flags);
            Name->outputTechnology = Local->OutputTechnology;
            Name->connectorInstance = Local->ConnectorInstance;
            if (!(Local->TargetFlags & RXGK_TARGET_INFO_CONNECTED))
                Name->flags.friendlyNameForced = 1;
            else if (Local->TargetFlags & RXGK_TARGET_INFO_EDID)
            {
                Name->edidManufactureId = (UINT16)(Local->Edid[8] | (Local->Edid[9] << 8));
                Name->edidProductCodeId = (UINT16)(Local->Edid[10] | (Local->Edid[11] << 8));
                Name->flags.edidIdsValid = 1;
                if (DisplayConfigEdidName(Local->Edid, Name->monitorFriendlyDeviceName,
                                          ARRAY_SIZE(Name->monitorFriendlyDeviceName)))
                {
                    Name->flags.friendlyNameFromEdid = 1;
                }
            }
            memset(&Monitor, 0, sizeof(Monitor));
            Monitor.cb = sizeof(Monitor);
            if (!Local->Active)
                DisplayConfigTargetMonitorPath(Local, Name->monitorDevicePath, ARRAY_SIZE(Name->monitorDevicePath));
            else if (EnumDisplayDevicesW(Local->GdiDeviceName, 0, &Monitor, EDD_GET_DEVICE_INTERFACE_NAME))
                lstrcpynW(Name->monitorDevicePath, Monitor.DeviceID, ARRAY_SIZE(Name->monitorDevicePath));
            return ERROR_SUCCESS;
        }
        case DISPLAYCONFIG_DEVICE_INFO_GET_TARGET_PREFERRED_MODE:
        {
            DISPLAYCONFIG_TARGET_PREFERRED_MODE *Preferred = (DISPLAYCONFIG_TARGET_PREFERRED_MODE *)packet;

            if ((Local->TargetFlags & (RXGK_TARGET_INFO_CONNECTED | RXGK_TARGET_INFO_EDID)) ==
                    (RXGK_TARGET_INFO_CONNECTED | RXGK_TARGET_INFO_EDID) &&
                DisplayConfigEdidPreferredSignal(Local->Edid, &Preferred->targetMode.targetVideoSignalInfo))
            {
                Preferred->width = Preferred->targetMode.targetVideoSignalInfo.activeSize.cx;
                Preferred->height = Preferred->targetMode.targetVideoSignalInfo.activeSize.cy;
                return ERROR_SUCCESS;
            }
            if (!Local->Active)
                return ERROR_NOT_SUPPORTED;
            Preferred->width = DisplayConfigUnrotatedSize(&Local->Mode).cx;
            Preferred->height = DisplayConfigUnrotatedSize(&Local->Mode).cy;
            DisplayConfigFillSignal(&Local->Mode, &Preferred->targetMode.targetVideoSignalInfo);
            return ERROR_SUCCESS;
        }
        case DISPLAYCONFIG_DEVICE_INFO_GET_ADAPTER_NAME:
        {
            DISPLAYCONFIG_ADAPTER_NAME *Name = (DISPLAYCONFIG_ADAPTER_NAME *)packet;

            lstrcpynW(Name->adapterDevicePath, Local->AdapterDeviceId, ARRAY_SIZE(Name->adapterDevicePath));
            return ERROR_SUCCESS;
        }
        case DISPLAYCONFIG_DEVICE_INFO_GET_TARGET_BASE_TYPE:
        {
            DISPLAYCONFIG_TARGET_BASE_TYPE *Base = (DISPLAYCONFIG_TARGET_BASE_TYPE *)packet;

            Base->baseOutputTechnology = Local->OutputTechnology;
            return ERROR_SUCCESS;
        }
        case DISPLAYCONFIG_DEVICE_INFO_GET_ADVANCED_COLOR_INFO:
        case DISPLAYCONFIG_DEVICE_INFO_GET_ADVANCED_COLOR_INFO_2:
        {
            DISPLAYCONFIG_GET_ADVANCED_COLOR_INFO *Info = (DISPLAYCONFIG_GET_ADVANCED_COLOR_INFO *)packet;
            RXGK_ADVANCED_COLOR_PACKET Color;
            NTSTATUS Status;

            memset(&Color, 0, sizeof(Color));
            Color.Operation = RXGK_ADVANCED_COLOR_GET;
            Status = DisplayConfigAdvancedColor(Local, &Color);
            if (!NT_SUCCESS(Status))
                return DisplayConfigStatusToError(Status);
            if (packet->type == DISPLAYCONFIG_DEVICE_INFO_GET_ADVANCED_COLOR_INFO_2)
            {
                DISPLAYCONFIG_GET_ADVANCED_COLOR_INFO_2 *Info2 = (DISPLAYCONFIG_GET_ADVANCED_COLOR_INFO_2 *)packet;

                Info2->value = 0;
                Info2->advancedColorSupported = (Color.Flags & RXGK_ADVANCED_COLOR_SUPPORTED) != 0;
                Info2->advancedColorActive = (Color.Flags & RXGK_ADVANCED_COLOR_ENABLED) != 0;
                Info2->highDynamicRangeSupported = Info2->advancedColorSupported;
                Info2->highDynamicRangeUserEnabled = (Color.Flags & RXGK_ADVANCED_COLOR_REQUESTED) != 0;
                Info2->colorEncoding = (DISPLAYCONFIG_COLOR_ENCODING)Color.ColorEncoding;
                Info2->bitsPerColorChannel = Color.BitsPerColorChannel;
                Info2->activeColorMode = Info2->advancedColorActive ? DISPLAYCONFIG_ADVANCED_COLOR_MODE_HDR :
                                                                     DISPLAYCONFIG_ADVANCED_COLOR_MODE_SDR;
                return ERROR_SUCCESS;
            }
            Info->value = 0;
            Info->advancedColorSupported = (Color.Flags & RXGK_ADVANCED_COLOR_SUPPORTED) != 0;
            Info->advancedColorEnabled = (Color.Flags & RXGK_ADVANCED_COLOR_ENABLED) != 0;
            Info->colorEncoding = (DISPLAYCONFIG_COLOR_ENCODING)Color.ColorEncoding;
            Info->bitsPerColorChannel = Color.BitsPerColorChannel;
            return ERROR_SUCCESS;
        }
        case DISPLAYCONFIG_DEVICE_INFO_GET_SDR_WHITE_LEVEL:
        {
            DISPLAYCONFIG_SDR_WHITE_LEVEL *White = (DISPLAYCONFIG_SDR_WHITE_LEVEL *)packet;
            RXGK_ADVANCED_COLOR_PACKET Color;
            NTSTATUS Status;

            memset(&Color, 0, sizeof(Color));
            Color.Operation = RXGK_ADVANCED_COLOR_GET;
            Status = DisplayConfigAdvancedColor(Local, &Color);
            if (!NT_SUCCESS(Status))
                return DisplayConfigStatusToError(Status);
            /* In thousandths of 80 nits: 1000 is 80 nits. */
            White->SDRWhiteLevel = Color.SdrWhiteLevel * 1000 / 80;
            return ERROR_SUCCESS;
        }
        default:
            return ERROR_INVALID_PARAMETER;
    }
}

LONG WINAPI DisplayConfigGetDeviceInfo(DISPLAYCONFIG_DEVICE_INFO_HEADER *packet)
{
    DISPLAYCONFIG_LOCAL_PATH *Paths;
    BOOL AdapterFound;
    LONG Result;
    int Count;

    if (packet == NULL || packet->size < sizeof(*packet))
        return ERROR_GEN_FAILURE;

    Paths = DisplayConfigAllocatePaths();
    if (Paths == NULL)
        return ERROR_NOT_ENOUGH_MEMORY;
    Count = DisplayConfigCollectPaths(Paths, DISPLAYCONFIG_MAX_ALL_PATHS);
    if (Count < 0)
    {
        DisplayConfigFreePaths(Paths);
        return ERROR_GEN_FAILURE;
    }
    if (DisplayConfigFindPath(packet, Paths, Count, &AdapterFound) == NULL)
        Count = (int)DisplayConfigCollectInactivePaths(Paths, Count, DISPLAYCONFIG_MAX_ALL_PATHS, TRUE);
    Result = DisplayConfigAnswerDeviceInfo(packet, Paths, Count);
    DisplayConfigFreePaths(Paths);
    return Result;
}

/***********************************************************************
 *              DisplayConfigSetDeviceInfo (USER32.@)
 */
LONG WINAPI DisplayConfigSetDeviceInfo( DISPLAYCONFIG_DEVICE_INFO_HEADER *packet )
{
    DISPLAYCONFIG_LOCAL_PATH Paths[DISPLAYCONFIG_MAX_PATHS];
    const DISPLAYCONFIG_LOCAL_PATH *Local = NULL;
    int Count;
    int Index;

    if (packet == NULL || packet->size < sizeof(*packet))
        return ERROR_GEN_FAILURE;

    if (packet->type == DISPLAYCONFIG_DEVICE_INFO_SET_SOURCE_DPI_SCALE)
    {
        DISPLAYCONFIG_SET_SOURCE_DPI_SCALE *Scale = (DISPLAYCONFIG_SET_SOURCE_DPI_SCALE *)packet;

        if (packet->size != sizeof(*Scale))
            return ERROR_INVALID_PARAMETER;
        Count = DisplayConfigCollectPaths(Paths, ARRAY_SIZE(Paths));
        if (Count < 0)
            return ERROR_GEN_FAILURE;
        for (Index = 0; Index < Count; Index++)
        {
            if (Paths[Index].AdapterId.LowPart == packet->adapterId.LowPart &&
                Paths[Index].AdapterId.HighPart == packet->adapterId.HighPart &&
                Paths[Index].SourceId == packet->id)
            {
                Local = &Paths[Index];
                break;
            }
        }
        if (Local == NULL)
            return ERROR_GEN_FAILURE;
        if (Scale->relativeScaleStep != 0)
            return ERROR_INVALID_PARAMETER;
        return ERROR_SUCCESS;
    }

    switch (packet->type)
    {
        case DISPLAYCONFIG_DEVICE_INFO_SET_ADVANCED_COLOR_STATE:
        {
            DISPLAYCONFIG_SET_ADVANCED_COLOR_STATE *State = (DISPLAYCONFIG_SET_ADVANCED_COLOR_STATE *)packet;
            RXGK_ADVANCED_COLOR_PACKET Color;

            if (packet->size != sizeof(*State))
                return ERROR_INVALID_PARAMETER;
            Count = DisplayConfigCollectPaths(Paths, ARRAY_SIZE(Paths));
            if (Count < 0)
                return ERROR_GEN_FAILURE;
            for (Index = 0; Index < Count; Index++)
            {
                if (Paths[Index].AdapterId.LowPart == packet->adapterId.LowPart &&
                    Paths[Index].AdapterId.HighPart == packet->adapterId.HighPart &&
                    Paths[Index].TargetId == packet->id)
                {
                    Local = &Paths[Index];
                    break;
                }
            }
            if (Local == NULL)
                return ERROR_GEN_FAILURE;

            memset(&Color, 0, sizeof(Color));
            Color.Operation = RXGK_ADVANCED_COLOR_SET;
            Color.Enable = State->enableAdvancedColor ? 1 : 0;
            return DisplayConfigStatusToError(
                DisplayConfigAdvancedColor(Local, &Color));
        }
        default:
            FIXME("DisplayConfigSetDeviceInfo: type %d not supported\n", packet->type);
            return ERROR_NOT_SUPPORTED;
    }
}

/**********************************************************************
 *              GetDisplayAutoRotationPreferences (USER32.@)
 */
BOOL WINAPI GetDisplayAutoRotationPreferences( ORIENTATION_PREFERENCE *orientation )
{
    FIXME("(%p): stub\n", orientation);
    *orientation = ORIENTATION_PREFERENCE_NONE;
    return TRUE;
}

/***********************************************************************
 *              SetDisplayConfig (USER32.@)
 */
static LONG
DisplayConfigApplySource(
    const DISPLAYCONFIG_LOCAL_PATH *Local,
    const DISPLAYCONFIG_SOURCE_MODE *Source,
    DISPLAYCONFIG_ROTATION Rotation,
    DWORD ChangeFlags)
{
    DEVMODEW Mode;
    LONG Change;

    memset(&Mode, 0, sizeof(Mode));
    Mode.dmSize = sizeof(Mode);
    Mode.dmFields = DM_PELSWIDTH | DM_PELSHEIGHT | DM_POSITION;
    Mode.dmPelsWidth = Source->width;
    Mode.dmPelsHeight = Source->height;
    Mode.dmPosition.x = Source->position.x;
    Mode.dmPosition.y = Source->position.y;
    switch (Source->pixelFormat)
    {
        case DISPLAYCONFIG_PIXELFORMAT_8BPP:  Mode.dmBitsPerPel = 8;  break;
        case DISPLAYCONFIG_PIXELFORMAT_16BPP: Mode.dmBitsPerPel = 16; break;
        case DISPLAYCONFIG_PIXELFORMAT_24BPP: Mode.dmBitsPerPel = 24; break;
        case DISPLAYCONFIG_PIXELFORMAT_32BPP: Mode.dmBitsPerPel = 32; break;
        default: break;
    }
    if (Mode.dmBitsPerPel)
        Mode.dmFields |= DM_BITSPERPEL;
    if (Rotation >= DISPLAYCONFIG_ROTATION_IDENTITY && Rotation <= DISPLAYCONFIG_ROTATION_ROTATE270)
    {
        Mode.dmFields |= DM_DISPLAYORIENTATION;
        Mode.dmDisplayOrientation = Rotation - DISPLAYCONFIG_ROTATION_IDENTITY;
        if (Mode.dmDisplayOrientation == DMDO_90 || Mode.dmDisplayOrientation == DMDO_270)
        {
            Mode.dmPelsWidth = Source->height;
            Mode.dmPelsHeight = Source->width;
        }
    }

    Change = ChangeDisplaySettingsExW(Local->GdiDeviceName, &Mode, NULL, ChangeFlags, NULL);
    if (Change == DISP_CHANGE_SUCCESSFUL || Change == DISP_CHANGE_RESTART)
        return ERROR_SUCCESS;
    if (Change == DISP_CHANGE_BADMODE)
        return ERROR_BAD_CONFIGURATION;
    return ERROR_GEN_FAILURE;
}

static LONG
DisplayConfigDetach(
    PCWSTR GdiDeviceName,
    DWORD ChangeFlags)
{
    DEVMODEW Mode;
    LONG Change;

    memset(&Mode, 0, sizeof(Mode));
    Mode.dmSize = sizeof(Mode);
    Mode.dmFields = DM_PELSWIDTH | DM_PELSHEIGHT | DM_POSITION;
    Change = ChangeDisplaySettingsExW(GdiDeviceName, &Mode, NULL, ChangeFlags, NULL);
    if (Change == DISP_CHANGE_SUCCESSFUL || Change == DISP_CHANGE_RESTART)
        return ERROR_SUCCESS;
    return ERROR_GEN_FAILURE;
}

static LONG
DisplayConfigApplyAll(
    const DISPLAYCONFIG_LOCAL_PATH *Paths,
    int Count,
    const DISPLAYCONFIG_LOCAL_PATH **Chosen,
    const DISPLAYCONFIG_MODE_INFO **Sources,
    const DISPLAYCONFIG_PATH_INFO *Supplied,
    UINT32 path_info_count,
    DWORD ChangeFlags,
    BOOL bDetach)
{
    UINT32 Index, Pass;
    LONG Result;
    int Local;

    /* Displays join the desktop before the others move, so that the desktop never runs out of displays */
    for (Pass = 0; Pass < 2; Pass++)
    {
        for (Index = 0; Index < path_info_count; Index++)
        {
            if (Sources[Index] == NULL || Chosen[Index]->Active != (Pass != 0))
                continue;
            Result = DisplayConfigApplySource(Chosen[Index], &Sources[Index]->sourceMode, Supplied[Index].targetInfo.rotation, ChangeFlags);
            if (Result != ERROR_SUCCESS)
                return Result;
        }
    }

    for (Local = 0; bDetach && Local < Count; Local++)
    {
        BOOL Kept = FALSE;

        for (Index = 0; Index < path_info_count && !Kept; Index++)
            Kept = Chosen[Index] != NULL && lstrcmpiW(Chosen[Index]->GdiDeviceName, Paths[Local].GdiDeviceName) == 0;
        if (Kept)
            continue;
        Result = DisplayConfigDetach(Paths[Local].GdiDeviceName, ChangeFlags);
        if (Result != ERROR_SUCCESS)
            return Result;
    }
    return ERROR_SUCCESS;
}

static VOID
DisplayConfigRestore(
    const DISPLAYCONFIG_LOCAL_PATH *Paths,
    int Count,
    const DEVMODEW *Saved,
    const DISPLAYCONFIG_LOCAL_PATH **Chosen,
    UINT32 path_info_count,
    DWORD ChangeFlags)
{
    DEVMODEW Mode;
    UINT32 Index;
    int Local;

    for (Local = 0; Local < Count; Local++)
    {
        if (Saved[Local].dmSize == 0)
            continue;
        Mode = Saved[Local];
        if (ChangeDisplaySettingsExW(Paths[Local].GdiDeviceName, &Mode, NULL, ChangeFlags, NULL) != DISP_CHANGE_SUCCESSFUL)
            WARN("could not put %s back\n", debugstr_w(Paths[Local].GdiDeviceName));
    }
    for (Index = 0; Index < path_info_count; Index++)
    {
        if (Chosen[Index] != NULL && !Chosen[Index]->Active)
            (VOID)DisplayConfigDetach(Chosen[Index]->GdiDeviceName, ChangeFlags);
    }
}

LONG WINAPI SetDisplayConfig(UINT32 path_info_count, DISPLAYCONFIG_PATH_INFO *path_info, UINT32 mode_info_count,
        DISPLAYCONFIG_MODE_INFO *mode_info, UINT32 flags)
{
    DISPLAYCONFIG_LOCAL_PATH *Paths;
    const DISPLAYCONFIG_LOCAL_PATH **Chosen = NULL;
    const DISPLAYCONFIG_MODE_INFO **Sources = NULL;
    DISPLAYCONFIG_PATH_INFO *Supplied = NULL;
    DISPLAY_SOURCE_PATH *Choices = NULL, Wanted;
    ULONG *ChosenIndex = NULL;
    DEVMODEW *Saved = NULL;
    DWORD ChangeFlags;
    UINT32 Index, ModeIndex, Total;
    LONG Result = ERROR_SUCCESS;
    BOOL bJoinsWithoutMode = FALSE;
    int Count, Local;

    TRACE("path_info_count %u, path_info %p, mode_info_count %u, mode_info %p, flags %#x\n",
          path_info_count, path_info, mode_info_count, mode_info, flags);

    if (!(flags & (SDC_APPLY | SDC_VALIDATE)))
        return ERROR_INVALID_PARAMETER;

    if (!(flags & SDC_USE_SUPPLIED_DISPLAY_CONFIG))
    {
        UINT32 Topology = flags & SDC_USE_DATABASE_CURRENT;

        if (!(flags & SDC_TOPOLOGY_SUPPLIED) && (path_info_count || path_info || mode_info_count || mode_info))
            return ERROR_INVALID_PARAMETER;
        if (!Topology || (Topology & (Topology - 1)) || (flags & SDC_TOPOLOGY_SUPPLIED))
            return ERROR_SUCCESS;
        return NtUserSetDisplayConfig(0, NULL, 0, NULL, Topology | (flags & (SDC_APPLY | SDC_VALIDATE)));
    }

    if (!path_info_count || !path_info || (mode_info_count && !mode_info))
        return ERROR_INVALID_PARAMETER;

    Paths = DisplayConfigAllocatePaths();
    Chosen = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, path_info_count * sizeof(*Chosen));
    Sources = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, path_info_count * sizeof(*Sources));
    Supplied = HeapAlloc(GetProcessHeap(), 0, path_info_count * sizeof(*Supplied));
    if (Paths == NULL || Chosen == NULL || Sources == NULL || Supplied == NULL)
    {
        Result = ERROR_NOT_ENOUGH_MEMORY;
        goto Done;
    }
    memcpy(Supplied, path_info, path_info_count * sizeof(*Supplied));
    Count = DisplayConfigCollectPaths(Paths, DISPLAYCONFIG_MAX_ALL_PATHS);
    if (Count < 0)
    {
        Result = ERROR_GEN_FAILURE;
        goto Done;
    }
    Total = DisplayConfigCollectInactivePaths(Paths, Count, DISPLAYCONFIG_MAX_ALL_PATHS, FALSE);
    Choices = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, max(Total, 1) * sizeof(*Choices));
    ChosenIndex = HeapAlloc(GetProcessHeap(), 0, path_info_count * sizeof(*ChosenIndex));
    if (Choices == NULL || ChosenIndex == NULL)
    {
        Result = ERROR_NOT_ENOUGH_MEMORY;
        goto Done;
    }
    for (Index = 0; Index < Total; Index++)
    {
        Choices[Index].AdapterId = Paths[Index].AdapterId;
        Choices[Index].SourceId = Paths[Index].SourceId;
        Choices[Index].TargetId = Paths[Index].TargetId;
        Choices[Index].Active = Paths[Index].Active;
        Choices[Index].Usable = Paths[Index].GdiDeviceName[0] != 0;
    }
    for (Index = 0; Index < path_info_count; Index++)
        ChosenIndex[Index] = DISPLAY_SOURCE_NONE;

    if (flags & SDC_VALIDATE)
        ChangeFlags = CDS_TEST;
    else
        ChangeFlags = (flags & SDC_SAVE_TO_DATABASE) ? CDS_UPDATEREGISTRY : 0;

    for (Index = 0; Index < path_info_count; Index++)
    {
        const DISPLAYCONFIG_PATH_INFO *Path = &Supplied[Index];

        if (!(Path->flags & DISPLAYCONFIG_PATH_ACTIVE))
            continue;
        if (Path->sourceInfo.adapterId.LowPart != Path->targetInfo.adapterId.LowPart ||
            Path->sourceInfo.adapterId.HighPart != Path->targetInfo.adapterId.HighPart)
        {
            Result = ERROR_INVALID_PARAMETER;
            goto Done;
        }
        Wanted.AdapterId = Path->sourceInfo.adapterId;
        Wanted.SourceId = Path->sourceInfo.id;
        Wanted.TargetId = Path->targetInfo.id;
        Result = DisplaySourceChoose(Choices, Total, &Wanted, ChosenIndex, Index, &ChosenIndex[Index]);
        if (Result != ERROR_SUCCESS)
            goto Done;
        Chosen[Index] = &Paths[ChosenIndex[Index]];
        Supplied[Index].sourceInfo.id = Chosen[Index]->SourceId;

        ModeIndex = (flags & SDC_VIRTUAL_MODE_AWARE) ? Path->sourceInfo.sourceModeInfoIdx : Path->sourceInfo.modeInfoIdx;
        if (ModeIndex == ((flags & SDC_VIRTUAL_MODE_AWARE) ? DISPLAYCONFIG_PATH_SOURCE_MODE_IDX_INVALID : DISPLAYCONFIG_PATH_MODE_IDX_INVALID))
        {
            if (!Chosen[Index]->Active)
                bJoinsWithoutMode = TRUE;
            continue;
        }
        if (ModeIndex >= mode_info_count)
        {
            Result = ERROR_INVALID_PARAMETER;
            goto Done;
        }
        Sources[Index] = &mode_info[ModeIndex];
        if (Sources[Index]->infoType != DISPLAYCONFIG_MODE_INFO_TYPE_SOURCE)
        {
            Result = ERROR_INVALID_PARAMETER;
            goto Done;
        }
    }

    if (flags & SDC_VALIDATE)
    {
        if (bJoinsWithoutMode)
            Result = NtUserSetDisplayConfig(path_info_count, Supplied, mode_info_count, mode_info, flags);
        else
            Result = DisplayConfigApplyAll(Paths, Count, Chosen, Sources, Supplied, path_info_count, ChangeFlags, TRUE);
        goto Done;
    }
    Result = DisplayConfigApplyAll(Paths, Count, Chosen, Sources, Supplied, path_info_count, CDS_TEST, FALSE);
    if (Result != ERROR_SUCCESS)
        goto Done;
    Saved = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, max(Count, 1) * sizeof(*Saved));
    if (Saved == NULL)
    {
        Result = ERROR_NOT_ENOUGH_MEMORY;
        goto Done;
    }
    for (Local = 0; Local < Count; Local++)
    {
        Saved[Local].dmSize = sizeof(Saved[Local]);
        if (!EnumDisplaySettingsExW(Paths[Local].GdiDeviceName, ENUM_CURRENT_SETTINGS, &Saved[Local], 0))
            Saved[Local].dmSize = 0;
        else
            Saved[Local].dmFields |= DM_POSITION;
    }
    Result = NtUserSetDisplayConfig(path_info_count, Supplied, mode_info_count, mode_info, flags);
    if (Result != ERROR_SUCCESS)
        DisplayConfigRestore(Paths, Count, Saved, Chosen, path_info_count, ChangeFlags);

Done:
    HeapFree(GetProcessHeap(), 0, Saved);
    HeapFree(GetProcessHeap(), 0, Supplied);
    HeapFree(GetProcessHeap(), 0, ChosenIndex);
    HeapFree(GetProcessHeap(), 0, Choices);
    HeapFree(GetProcessHeap(), 0, Sources);
    HeapFree(GetProcessHeap(), 0, Chosen);
    DisplayConfigFreePaths(Paths);
    return Result;
}

/**********************************************************************
 *              SetDisplayAutoRotationPreferences (USER32.@)
 */
BOOL WINAPI SetDisplayAutoRotationPreferences( ORIENTATION_PREFERENCE orientation )
{
    FIXME("(%d): stub\n", orientation);
    return TRUE;
}
