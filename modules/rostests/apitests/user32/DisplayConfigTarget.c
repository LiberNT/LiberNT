/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     DisplayConfig targets name the monitor the display drives
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"
#include <d3dkmthk.h>
#include <winreg.h>
#include <initguid.h>
#include <devpropdef.h>
#include <setupapi.h>
#include <math.h>

DEFINE_DEVPROPKEY(TestMonitorGpuLuid, 0xca085853, 0x16ce, 0x48aa, 0xb1, 0x14, 0xde, 0x9c, 0x72, 0x33, 0x42, 0x23, 1);
DEFINE_DEVPROPKEY(TestMonitorOutputId, 0xca085853, 0x16ce, 0x48aa, 0xb1, 0x14, 0xde, 0x9c, 0x72, 0x33, 0x42, 0x23, 2);
DEFINE_GUID(TestMonitorInterface, 0xe6f07b5f, 0xee97, 0x4a90, 0xb0, 0x76, 0x33, 0xf5, 0x7b, 0xf4, 0xea, 0xa7);

#define MAX_PATHS 16

static LONG (WINAPI *pQueryDisplayConfig)(UINT32, UINT32 *, DISPLAYCONFIG_PATH_INFO *, UINT32 *,
                                          DISPLAYCONFIG_MODE_INFO *, DISPLAYCONFIG_TOPOLOGY_ID *);
static LONG (WINAPI *pDisplayConfigGetDeviceInfo)(DISPLAYCONFIG_DEVICE_INFO_HEADER *);

static BOOL
EdidName(const BYTE *Edid, WCHAR *Name, UINT Capacity)
{
    UINT Descriptor, Length;

    for (Descriptor = 0; Descriptor < 4; Descriptor++)
    {
        const BYTE *Block = &Edid[54 + Descriptor * 18];

        if (Block[0] != 0 || Block[1] != 0 || Block[3] != 0xFC)
            continue;
        for (Length = 0; Length < 13 && Length + 1 < Capacity && Block[5 + Length] != 0 && Block[5 + Length] != 0x0A; Length++)
            Name[Length] = Block[5 + Length];
        while (Length != 0 && Name[Length - 1] == L' ')
            Length--;
        Name[Length] = 0;
        return Length != 0;
    }
    return FALSE;
}

static void
CheckPreferredTiming(const DISPLAYCONFIG_PATH_INFO *Path, const DISPLAYCONFIG_MODE_INFO *Modes, UINT32 ModeCount,
                     const BYTE *Edid)
{
    const DISPLAYCONFIG_VIDEO_SIGNAL_INFO *Signal;
    const BYTE *Timing = &Edid[54];
    UINT32 Width, Height;

    if ((Timing[0] == 0 && Timing[1] == 0) || Path->targetInfo.modeInfoIdx >= ModeCount)
        return;
    Width = Timing[2] | ((Timing[4] & 0xF0) << 4);
    Height = Timing[5] | ((Timing[7] & 0xF0) << 4);
    Signal = &Modes[Path->targetInfo.modeInfoIdx].targetMode.targetVideoSignalInfo;
    /* Windows 11 reports D3DKMDT_DIMENSION_UNINITIALIZED for a driver that gives no active size */
    if (Signal->activeSize.cx == ~0u && Signal->activeSize.cy == ~0u)
    {
        skip("target %u has no active size\n", Path->targetInfo.id);
        return;
    }
    ok(Signal->activeSize.cx == Width && Signal->activeSize.cy == Height,
       "target %u drives %ux%u, its monitor's preferred timing is %ux%u\n", Path->targetInfo.id,
       Signal->activeSize.cx, Signal->activeSize.cy, Width, Height);
}

/* The pixels of a second fill the lines of a second, and the lines of a second fill its frames */
static void
CheckSyncRates(const char *What, const DISPLAYCONFIG_VIDEO_SIGNAL_INFO *Signal)
{
    double Lines, Frames;

    if (Signal->totalSize.cx == 0 || Signal->totalSize.cx == ~0u || Signal->totalSize.cy == 0 || Signal->totalSize.cy == ~0u ||
        Signal->hSyncFreq.Denominator == 0 || Signal->vSyncFreq.Denominator == 0 ||
        Signal->hSyncFreq.Numerator == D3DKMDT_FREQUENCY_NOTSPECIFIED ||
        Signal->vSyncFreq.Numerator == D3DKMDT_FREQUENCY_NOTSPECIFIED)
    {
        skip("%s: no total size or no rates\n", What);
        return;
    }
    Lines = (double)Signal->hSyncFreq.Numerator / Signal->hSyncFreq.Denominator;
    Frames = (double)Signal->vSyncFreq.Numerator / Signal->vSyncFreq.Denominator;
    ok(fabs(Lines * Signal->totalSize.cx / Signal->pixelRate - 1) < 0.02, "%s: %f lines of %u pixels a second, pixel rate %I64u\n",
       What, Lines, Signal->totalSize.cx, Signal->pixelRate);
    ok(fabs(Frames * Signal->totalSize.cy / Lines - 1) < 0.02, "%s: %f frames of %u lines a second, %f lines\n", What, Frames,
       Signal->totalSize.cy, Lines);
}

static void
CheckMonitorDevice(const DISPLAYCONFIG_PATH_INFO *Path, const DISPLAYCONFIG_MODE_INFO *Modes, UINT32 ModeCount,
                   const DISPLAYCONFIG_TARGET_DEVICE_NAME *Name)
{
    BYTE Buffer[sizeof(SP_DEVICE_INTERFACE_DETAIL_DATA_W) + 512 * sizeof(WCHAR)];
    SP_DEVICE_INTERFACE_DETAIL_DATA_W *Detail = (SP_DEVICE_INTERFACE_DETAIL_DATA_W *)Buffer;
    SP_DEVICE_INTERFACE_DATA Iface = {sizeof(Iface)};
    SP_DEVINFO_DATA Device = {sizeof(Device)};
    BOOL Found = FALSE;
    HDEVINFO Set;
    DWORD Index;

    Set = SetupDiGetClassDevsW(&TestMonitorInterface, NULL, NULL, DIGCF_DEVICEINTERFACE | DIGCF_PRESENT);
    ok(Set != INVALID_HANDLE_VALUE, "SetupDiGetClassDevsW failed, error %lu\n", GetLastError());
    if (Set == INVALID_HANDLE_VALUE)
        return;
    for (Index = 0; !Found && SetupDiEnumDeviceInterfaces(Set, NULL, &TestMonitorInterface, Index, &Iface); Index++)
    {
        DEVPROPTYPE Type;
        LUID Luid;
        UINT32 OutputId;
        HKEY Key;

        Detail->cbSize = sizeof(*Detail);
        if (!SetupDiGetDeviceInterfaceDetailW(Set, &Iface, Detail, sizeof(Buffer), NULL, &Device) ||
            _wcsicmp(Detail->DevicePath, Name->monitorDevicePath) != 0)
        {
            continue;
        }
        Found = TRUE;

        ok(SetupDiGetDevicePropertyW(Set, &Device, &TestMonitorGpuLuid, &Type, (BYTE *)&Luid, sizeof(Luid), NULL, 0),
           "monitor GPU LUID missing, error %lu\n", GetLastError());
        ok(Luid.LowPart == Path->targetInfo.adapterId.LowPart && Luid.HighPart == Path->targetInfo.adapterId.HighPart,
           "monitor GPU LUID %08lx:%08lx, path adapter %08lx:%08lx\n", Luid.HighPart, Luid.LowPart,
           Path->targetInfo.adapterId.HighPart, Path->targetInfo.adapterId.LowPart);
        ok(SetupDiGetDevicePropertyW(Set, &Device, &TestMonitorOutputId, &Type, (BYTE *)&OutputId, sizeof(OutputId), NULL, 0),
           "monitor output id missing, error %lu\n", GetLastError());
        ok(OutputId == Path->targetInfo.id, "monitor output id %u, path target %u\n", OutputId, Path->targetInfo.id);

        Key = SetupDiOpenDevRegKey(Set, &Device, DICS_FLAG_GLOBAL, 0, DIREG_DEV, KEY_READ);
        ok(Key != INVALID_HANDLE_VALUE, "monitor device key missing, error %lu\n", GetLastError());
        if (Key != INVALID_HANDLE_VALUE)
        {
            BYTE Edid[256];
            DWORD Length = sizeof(Edid);
            WCHAR EdidMonitor[14];

            if (RegQueryValueExW(Key, L"EDID", NULL, NULL, Edid, &Length) == ERROR_SUCCESS && Length >= 128)
            {
                ok(Name->flags.edidIdsValid, "flags %#x without edidIdsValid for a monitor with an EDID\n", Name->flags.value);
                CheckPreferredTiming(Path, Modes, ModeCount, Edid);
                ok(Name->edidManufactureId == (UINT16)(Edid[8] | (Edid[9] << 8)),
                   "manufacture id %04x, EDID bytes %02x %02x\n", Name->edidManufactureId, Edid[8], Edid[9]);
                ok(Name->edidProductCodeId == (UINT16)(Edid[10] | (Edid[11] << 8)),
                   "product code %04x, EDID bytes %02x %02x\n", Name->edidProductCodeId, Edid[10], Edid[11]);
                if (EdidName(Edid, EdidMonitor, ARRAYSIZE(EdidMonitor)))
                {
                    ok(Name->flags.friendlyNameFromEdid, "flags %#x without friendlyNameFromEdid\n", Name->flags.value);
                    ok(wcscmp(Name->monitorFriendlyDeviceName, EdidMonitor) == 0, "friendly name %ls, EDID name %ls\n",
                       Name->monitorFriendlyDeviceName, EdidMonitor);
                }
            }
            else
            {
                ok(!Name->flags.edidIdsValid, "flags %#x with edidIdsValid for a monitor without an EDID\n", Name->flags.value);
            }
            RegCloseKey(Key);
        }
    }
    SetupDiDestroyDeviceInfoList(Set);
    ok(Found, "no monitor interface %ls\n", Name->monitorDevicePath);
}

static void
CheckTargetCapabilities(const DISPLAYCONFIG_PATH_INFO *Path)
{
    DISPLAYCONFIG_SUPPORT_VIRTUAL_RESOLUTION Virtual;
    DISPLAYCONFIG_GET_ADVANCED_COLOR_INFO_2 Color;
    DISPLAYCONFIG_GET_ADVANCED_COLOR_INFO Legacy;
    DISPLAYCONFIG_DEVICE_INFO_HEADER *Headers[] = {&Virtual.header, &Color.header};
    UINT32 Index;
    LONG Status;

    C_ASSERT(sizeof(Virtual) == 24);
    C_ASSERT(sizeof(Color) == 36);
    memset(&Virtual, 0xcc, sizeof(Virtual));
    Virtual.header.type = DISPLAYCONFIG_DEVICE_INFO_GET_SUPPORT_VIRTUAL_RESOLUTION;
    Virtual.header.size = sizeof(Virtual);
    memset(&Color, 0xcc, sizeof(Color));
    Color.header.type = DISPLAYCONFIG_DEVICE_INFO_GET_ADVANCED_COLOR_INFO_2;
    Color.header.size = sizeof(Color);

    for (Index = 0; Index < ARRAYSIZE(Headers); Index++)
    {
        DISPLAYCONFIG_DEVICE_INFO_HEADER *Header = Headers[Index];
        UINT32 Size = Header->size;

        Header->adapterId = Path->targetInfo.adapterId;
        Header->id = Path->targetInfo.id;
        Header->size = Size - 1;
        Status = pDisplayConfigGetDeviceInfo(Header);
        ok(Status == ERROR_INVALID_PARAMETER, "short query %d returned %ld\n", Header->type, Status);
        Header->size = Size + 1;
        Status = pDisplayConfigGetDeviceInfo(Header);
        ok(Status == ERROR_INVALID_PARAMETER, "oversized query %d returned %ld\n", Header->type, Status);
        Header->size = Size;
        Header->adapterId.HighPart ^= 0x40000000;
        Status = pDisplayConfigGetDeviceInfo(Header);
        ok(Status == ERROR_INVALID_PARAMETER, "unknown adapter for query %d returned %ld\n", Header->type, Status);
        Header->adapterId = Path->targetInfo.adapterId;
        Status = pDisplayConfigGetDeviceInfo(Header);
        ok(Status == ERROR_SUCCESS, "target %u query %d returned %ld\n", Header->id, Header->type, Status);
    }
    ok(!(Virtual.value & ~1u), "virtual resolution flags %#x\n", Virtual.value);
    ok(!(Color.value & ~0xfbU), "advanced color flags %#x\n", Color.value);
    ok(Color.advancedColorSupported || !(Color.advancedColorActive || Color.highDynamicRangeSupported ||
                                         Color.wideColorSupported), "unsupported color flags %#x\n", Color.value);
    ok(Color.activeColorMode <= DISPLAYCONFIG_ADVANCED_COLOR_MODE_HDR, "color mode %d\n", Color.activeColorMode);
    ok(Color.advancedColorActive == (Color.activeColorMode != DISPLAYCONFIG_ADVANCED_COLOR_MODE_SDR),
       "mode %d, flags %#x\n", Color.activeColorMode, Color.value);
    ok(Color.activeColorMode != DISPLAYCONFIG_ADVANCED_COLOR_MODE_HDR || Color.highDynamicRangeSupported,
       "HDR active without HDR support, flags %#x\n", Color.value);

    memset(&Legacy, 0, sizeof(Legacy));
    Legacy.header = Color.header;
    Legacy.header.type = DISPLAYCONFIG_DEVICE_INFO_GET_ADVANCED_COLOR_INFO;
    Legacy.header.size = sizeof(Legacy);
    Status = pDisplayConfigGetDeviceInfo(&Legacy.header);
    ok(Status == ERROR_SUCCESS, "advanced color query returned %ld\n", Status);
    ok(Color.advancedColorSupported == Legacy.advancedColorSupported, "support flags %#x, legacy %#x\n",
       Color.value, Legacy.value);
    ok(Color.colorEncoding == Legacy.colorEncoding && Color.bitsPerColorChannel == Legacy.bitsPerColorChannel,
       "color encoding %d depth %u, legacy %d depth %u\n", Color.colorEncoding, Color.bitsPerColorChannel,
       Legacy.colorEncoding, Legacy.bitsPerColorChannel);

    Virtual.header.id += 1000;
    Virtual.value = ~0u;
    Status = pDisplayConfigGetDeviceInfo(&Virtual.header);
    ok(Status == ERROR_DEV_NOT_EXIST && !Virtual.value, "unknown virtual target returned %ld, flags %#x\n",
       Status, Virtual.value);
    Color.header.id += 1000;
    Color.value = ~0u;
    Status = pDisplayConfigGetDeviceInfo(&Color.header);
    ok(Status == ERROR_GEN_FAILURE && Color.value == ~0u, "unknown color target returned %ld, flags %#x\n",
       Status, Color.value);
    Color.header.id = Path->targetInfo.id;
    Color.header.type = (DISPLAYCONFIG_DEVICE_INFO_TYPE)0x4000;
    Status = pDisplayConfigGetDeviceInfo(&Color.header);
    ok(Status == ERROR_INVALID_PARAMETER, "unknown request returned %ld\n", Status);
}

static void
CheckPath(const DISPLAYCONFIG_PATH_INFO *Path, const DISPLAYCONFIG_MODE_INFO *Modes, UINT32 ModeCount)
{
    DISPLAYCONFIG_SOURCE_DEVICE_NAME Source;
    DISPLAYCONFIG_TARGET_DEVICE_NAME Name;
    DISPLAYCONFIG_TARGET_BASE_TYPE Base;
    DISPLAYCONFIG_TARGET_PREFERRED_MODE Preferred;
    DISPLAY_DEVICEW Monitor;
    LONG Status;

    CheckTargetCapabilities(Path);
    ok(Path->targetInfo.modeInfoIdx < ModeCount, "target mode index %u of %u\n", Path->targetInfo.modeInfoIdx, ModeCount);
    if (Path->targetInfo.modeInfoIdx < ModeCount)
        ok(Modes[Path->targetInfo.modeInfoIdx].id == Path->targetInfo.id, "target mode id %u, path target %u\n",
           Modes[Path->targetInfo.modeInfoIdx].id, Path->targetInfo.id);
    if (Path->targetInfo.modeInfoIdx < ModeCount)
        CheckSyncRates("active mode", &Modes[Path->targetInfo.modeInfoIdx].targetMode.targetVideoSignalInfo);
    memset(&Preferred, 0, sizeof(Preferred));
    Preferred.header.type = DISPLAYCONFIG_DEVICE_INFO_GET_TARGET_PREFERRED_MODE;
    Preferred.header.size = sizeof(Preferred);
    Preferred.header.adapterId = Path->targetInfo.adapterId;
    Preferred.header.id = Path->targetInfo.id;
    Status = pDisplayConfigGetDeviceInfo(&Preferred.header);
    ok(Status == ERROR_SUCCESS, "preferred mode: %ld\n", Status);
    if (Status == ERROR_SUCCESS)
        CheckSyncRates("preferred mode", &Preferred.targetMode.targetVideoSignalInfo);

    memset(&Source, 0, sizeof(Source));
    Source.header.type = DISPLAYCONFIG_DEVICE_INFO_GET_SOURCE_NAME;
    Source.header.size = sizeof(Source);
    Source.header.adapterId = Path->sourceInfo.adapterId;
    Source.header.id = Path->sourceInfo.id;
    Status = pDisplayConfigGetDeviceInfo(&Source.header);
    ok(Status == ERROR_SUCCESS, "source name: %ld\n", Status);

    memset(&Name, 0xCC, sizeof(Name));
    Name.header.type = DISPLAYCONFIG_DEVICE_INFO_GET_TARGET_NAME;
    Name.header.size = sizeof(Name);
    Name.header.adapterId = Path->targetInfo.adapterId;
    Name.header.id = Path->targetInfo.id;
    Status = pDisplayConfigGetDeviceInfo(&Name.header);
    ok(Status == ERROR_SUCCESS, "target name: %ld\n", Status);
    if (Status != ERROR_SUCCESS)
        return;
    ok(Name.outputTechnology == Path->targetInfo.outputTechnology, "target name technology %d, path %d\n",
       Name.outputTechnology, Path->targetInfo.outputTechnology);
    ok((Name.flags.value & ~7u) == 0, "target name flags %#x\n", Name.flags.value);

    memset(&Base, 0xCC, sizeof(Base));
    Base.header.type = DISPLAYCONFIG_DEVICE_INFO_GET_TARGET_BASE_TYPE;
    Base.header.size = sizeof(Base);
    Base.header.adapterId = Path->targetInfo.adapterId;
    Base.header.id = Path->targetInfo.id;
    Status = pDisplayConfigGetDeviceInfo(&Base.header);
    ok(Status == ERROR_SUCCESS, "target base type: %ld\n", Status);
    if (Status == ERROR_SUCCESS)
        ok(Base.baseOutputTechnology == Path->targetInfo.outputTechnology, "base technology %d, path %d\n",
           Base.baseOutputTechnology, Path->targetInfo.outputTechnology);

    memset(&Monitor, 0, sizeof(Monitor));
    Monitor.cb = sizeof(Monitor);
    if (!EnumDisplayDevicesW(Source.viewGdiDeviceName, 0, &Monitor, EDD_GET_DEVICE_INTERFACE_NAME))
    {
        ok(Name.monitorDevicePath[0] == 0, "no monitor on %ls, target names %ls\n", Source.viewGdiDeviceName,
           Name.monitorDevicePath);
        ok(Name.flags.value == 2, "target without a monitor: flags %#x\n", Name.flags.value);
        ok(Name.monitorFriendlyDeviceName[0] == 0, "target without a monitor: name %ls\n", Name.monitorFriendlyDeviceName);
        return;
    }
    ok((Monitor.StateFlags & ~(DISPLAY_DEVICE_ACTIVE | DISPLAY_DEVICE_ATTACHED)) == 0, "monitor state %#lx\n", Monitor.StateFlags);
    ok(_wcsnicmp(Monitor.DeviceID, L"\\\\?\\DISPLAY#", 12) == 0, "monitor interface %ls\n", Monitor.DeviceID);
    ok(_wcsicmp(Monitor.DeviceID, Name.monitorDevicePath) == 0, "monitor interface %ls, target names %ls\n",
       Monitor.DeviceID, Name.monitorDevicePath);
    CheckMonitorDevice(Path, Modes, ModeCount, &Name);
}

START_TEST(DisplayConfigTarget)
{
    DISPLAYCONFIG_PATH_INFO Paths[MAX_PATHS];
    DISPLAYCONFIG_MODE_INFO Modes[MAX_PATHS * 2];
    DISPLAYCONFIG_TARGET_DEVICE_NAME Name;
    DISPLAYCONFIG_TARGET_BASE_TYPE Base;
    DISPLAYCONFIG_TARGET_PREFERRED_MODE Preferred;
    UINT32 PathCount = MAX_PATHS, ModeCount = MAX_PATHS * 2, Index;
    LONG Status;

    pQueryDisplayConfig = (void *)GetProcAddress(GetModuleHandleW(L"user32.dll"), "QueryDisplayConfig");
    pDisplayConfigGetDeviceInfo = (void *)GetProcAddress(GetModuleHandleW(L"user32.dll"), "DisplayConfigGetDeviceInfo");
    if (pQueryDisplayConfig == NULL || pDisplayConfigGetDeviceInfo == NULL)
    {
        skip("QueryDisplayConfig is not available\n");
        return;
    }

    Status = pQueryDisplayConfig(QDC_ONLY_ACTIVE_PATHS, &PathCount, Paths, &ModeCount, Modes, NULL);
    ok(Status == ERROR_SUCCESS, "QueryDisplayConfig: %ld\n", Status);
    if (Status != ERROR_SUCCESS)
        return;
    ok(PathCount != 0, "no active path\n");
    for (Index = 0; Index < PathCount; Index++)
        CheckPath(&Paths[Index], Modes, ModeCount);
    if (PathCount == 0)
        return;

    memset(&Name, 0, sizeof(Name));
    Name.header.type = DISPLAYCONFIG_DEVICE_INFO_GET_TARGET_NAME;
    Name.header.size = sizeof(Name);
    Name.header.adapterId = Paths[0].targetInfo.adapterId;
    Name.header.id = Paths[0].targetInfo.id + 1000;
    Status = pDisplayConfigGetDeviceInfo(&Name.header);
    ok(Status == ERROR_INVALID_PARAMETER, "target name of an unknown target: %ld\n", Status);

    memset(&Base, 0, sizeof(Base));
    Base.header.type = DISPLAYCONFIG_DEVICE_INFO_GET_TARGET_BASE_TYPE;
    Base.header.size = sizeof(Base);
    Base.header.adapterId = Paths[0].targetInfo.adapterId;
    Base.header.id = Paths[0].targetInfo.id + 1000;
    Status = pDisplayConfigGetDeviceInfo(&Base.header);
    ok(Status == ERROR_INVALID_PARAMETER, "base type of an unknown target: %ld\n", Status);

    memset(&Preferred, 0, sizeof(Preferred));
    Preferred.header.type = DISPLAYCONFIG_DEVICE_INFO_GET_TARGET_PREFERRED_MODE;
    Preferred.header.size = sizeof(Preferred);
    Preferred.header.adapterId = Paths[0].targetInfo.adapterId;
    Preferred.header.id = Paths[0].targetInfo.id + 1000;
    Status = pDisplayConfigGetDeviceInfo(&Preferred.header);
    ok(Status == ERROR_GEN_FAILURE, "preferred mode of an unknown target: %ld\n", Status);
}
