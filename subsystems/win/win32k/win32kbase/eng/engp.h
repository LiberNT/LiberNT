/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Private declarations of the GDI engine in win32kbase.sys
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#define _ENGINE_EXPORT_

#include "../w32kbasep.h"
#include <wingdi.h>
#include <winddi.h>
#include <pseh/pseh2.h>

#include "../../include/w32keng.h"

#define NDEBUG
#include <debug.h>

#define W32K_TAG_SURFACE 'bK3W'
#define W32K_TAG_ENGINE 'eK3W'

/* The display of a session that does not own the console, or whose last display device went away, has no display device */
#define W32K_STUB_DISPLAY_DRIVER L"StubDisp"
#define W32K_STUB_DISPLAY_NAME L"WinDisc"
#define W32kIsStubDisplay(Pdev) ((Pdev)->Device == NULL)

/* How long the desktop waits for a monitor to come back when the last one it was on went away */
#define W32K_UNPLUGGED_WAIT_MS 500

typedef enum _W32K_UNPLUGGED_STATE
{
    W32kPluggedIn,
    W32kUnpluggedWaits,
    W32kUnpluggedOver
} W32K_UNPLUGGED_STATE;

typedef struct _W32K_DISPLAY_SIGNALS
{
    LIST_ENTRY Link;
    KEVENT Wake;
    LONG64 Changed;
    LONG Scan;
    LONG Repaint;
    LONG Unplugged;
    KTIMER UnpluggedTimer;
    KDPC UnpluggedDpc;
    volatile LONG *Adapters;
} W32K_DISPLAY_SIGNALS, *PW32K_DISPLAY_SIGNALS;

NTSTATUS W32kInitializeDisplayLayout(VOID);
VOID W32kStartWatchingDisplays(VOID);
VOID W32kSignalDisplayScan(_Inout_ PW32K_DISPLAY_SIGNALS Signals);
VOID NTAPI W32kDisplayCallout(_In_ PVOID Params);
VOID W32kForgetDisplayChange(_In_ ULONG Number);
VOID W32kLockTopology(VOID);
VOID W32kUnlockTopology(VOID);
BOOLEAN W32kIsTopologyLocked(VOID);

NTSTATUS W32kJoinPdev(_In_ ULONG Number, _In_opt_ const DEVMODEW *Mode, _Out_ PW32K_PDEV *Pdev);
VOID W32kLeavePdev(_Inout_ PW32K_PDEV Pdev);
VOID W32kSetPrimaryPdevLocked(_In_ PW32K_PDEV Pdev);
BOOLEAN W32kSetSourceOnDesktop(_In_ PW32K_PDEV Pdev, _In_ BOOLEAN OnDesktop);
BOOLEAN W32kSourceHasMonitor(_In_ PW32K_PDEV Pdev);
BOOLEAN W32kQueryDriverMode(_In_ PW32K_PDEV Pdev, _Inout_ PDEVMODEW Mode);

BOOL APIENTRY W32kStubEnableDriver(_In_ ULONG iEngineVersion, _In_ ULONG cj, _Inout_updates_bytes_(cj) DRVENABLEDATA *pded);
ULONG W32kQueryDisplayPdevs(_Out_writes_to_(Count, return) PW32K_PDEV *Pdevs, _In_ ULONG Count);
PW32K_PDEV W32kOpenDetachedPdev(_In_ ULONG DeviceNumber);
VOID W32kCloseDetachedPdev(_In_ PW32K_PDEV Pdev);
ULONG W32kLastDisplayNumber(VOID);
VOID W32kWatchDisplayDevices(_Inout_ PW32K_DISPLAY_SIGNALS Signals);
BOOLEAN W32kUseDisplayDevice(_In_ ULONG Number);
VOID W32kFormatDisplayName(_In_ ULONG Number, _Out_writes_z_(Count) PWCHAR Name, _In_ ULONG Count);
VOID W32kReleaseDisplayDevice(_In_ ULONG Number);
BOOLEAN W32kIsDisplayDevicePresent(_In_ ULONG Number);
BOOLEAN W32kQueryOtherDisplayDevice(_In_reads_(Count) const ULONG *Known, _In_ ULONG Count, _In_ ULONG Index, _Out_ PULONG Number);
VOID W32kQueryDisplayHardwareId(_In_ ULONG Number, _Out_writes_(Count) PWCHAR HardwareId, _In_ ULONG Count);
LONG W32kEngChangePdevMode(_Inout_ PW32K_PDEV Pdev, _In_ const DEVMODEW *Mode);

#define W32K_MAX_DEVICE_NUMBER 63
/* The display in memory */
#define W32K_DISCONNECTED_DISPLAY W32K_MAX_DEVICE_NUMBER

/* The display device stays open, and its PDEV exists, until W32kCloseDisplaySnapshot */
typedef struct _W32K_DISPLAY_SNAPSHOT
{
    PW32K_PDEV Pdev;
    PFILE_OBJECT DeviceFile;
    RECT Monitor;
    ULONG Flags;
    BOOLEAN Detached;
    WCHAR Device[32];
} W32K_DISPLAY_SNAPSHOT, *PW32K_DISPLAY_SNAPSHOT;

BOOLEAN W32kSnapshotDisplay(_In_ PCUNICODE_STRING Name, _In_ ULONG Index, _Out_ PW32K_DISPLAY_SNAPSHOT Snapshot);
VOID W32kCloseDisplaySnapshot(_Inout_ PW32K_DISPLAY_SNAPSHOT Snapshot);
VOID W32kInitDisplayMode(_In_ PW32K_PDEV Pdev, _Out_ PDEVMODEW Mode);
VOID W32kCurrentDisplaySettings(_In_ PW32K_DISPLAY_SNAPSHOT Snapshot, _Inout_ PDEVMODEW Mode);
BOOLEAN W32kMatchDisplayMode(_In_ PW32K_PDEV Pdev, _Inout_ PDEVMODEW Mode);
BOOLEAN W32kStoredDisplayMode(_In_ PW32K_PDEV Pdev, _Out_ PDEVMODEW Mode);
VOID W32kPdevSize(_In_ PW32K_PDEV Pdev, _Out_ PLONG Width, _Out_ PLONG Height);
NTSTATUS W32kReplaceMonitors(_In_reads_(Count) PW32K_PDEV *Pdevs, _In_reads_(Count) const RECTL *Rects, _In_ ULONG Count, _Outptr_result_maybenull_ PW32K_OLD_MONITORS *OldMonitors);

typedef struct _W32K_LAYOUT_DISPLAY
{
    ULONG Number;
    BOOLEAN Force;
    BOOLEAN Place;
    BOOLEAN Default;
    DEVMODEW Mode;
} W32K_LAYOUT_DISPLAY, *PW32K_LAYOUT_DISPLAY;

/* The displays the desktop is to have, the main one first */
typedef struct _W32K_DISPLAY_LAYOUT
{
    ULONG Count;
    W32K_LAYOUT_DISPLAY Displays[W32K_MAX_MONITORS];
} W32K_DISPLAY_LAYOUT, *PW32K_DISPLAY_LAYOUT;

typedef struct _W32K_LAYOUT_CHANGE
{
    ULONG OldDepth;
    BOOLEAN ModesSet;
    /* The monitors before the change when displays joined, left or moved */
    PW32K_OLD_MONITORS Old;
} W32K_LAYOUT_CHANGE, *PW32K_LAYOUT_CHANGE;

VOID W32kFinishLayoutChange(_Inout_ PW32K_LAYOUT_CHANGE Change);

PW32K_DISPLAY_LAYOUT W32kCaptureDisplayLayout(VOID);
VOID W32kFreeDisplayLayout(_In_ PW32K_DISPLAY_LAYOUT Layout);
ULONG W32kFindLayoutDisplay(_In_ const W32K_DISPLAY_LAYOUT *Layout, _In_ ULONG Number);
VOID W32kRemoveLayoutDisplay(_Inout_ PW32K_DISPLAY_LAYOUT Layout, _In_ ULONG Index);
LONG W32kApplyDisplayLayout(_In_ const W32K_DISPLAY_LAYOUT *Layout, _Out_ PW32K_LAYOUT_CHANGE Change);
LONG W32kSetDisplayTopology(_In_ UINT32 Topology, _In_ BOOLEAN Apply, _In_ BOOLEAN Reset);
VOID W32kForgetConnectedLayout(VOID);
ULONG W32kQueryConnectedDisplays(_In_ const W32K_DISPLAY_LAYOUT *Layout, _Out_writes_to_(Count, return) PULONG Numbers, _In_ ULONG Count);
VOID W32kKeepDisplayOff(_In_ ULONG Number, _In_ BOOLEAN Off);
BOOLEAN W32kStoredDisplayAttach(_In_ ULONG Number, _Out_ PBOOLEAN Attached);

typedef struct _W32K_DISPLAY_PATH
{
    PW32K_PDEV Pdev;
    PFILE_OBJECT DeviceFile;
    /* A connected display that is not on the desktop; it has no device file */
    BOOLEAN Detached;
    ULONG Flags;
    DEVMODEW Mode;
    WCHAR Device[32];
    LUID AdapterLuid;
    ULONG SourceId;
    ULONG TargetId;
    ULONG OutputTechnology;
    ULONG ConnectorInstance;
    BOOLEAN Connected;
    BOOLEAN HasEdid;
    UCHAR Edid[128];
} W32K_DISPLAY_PATH, *PW32K_DISPLAY_PATH;

ULONG W32kQueryDisplayPaths(_In_ BOOLEAN All, _Out_writes_to_(Count, return) PW32K_DISPLAY_PATH Paths, _In_ ULONG Count);
VOID W32kReleaseDisplayPaths(_Inout_updates_(Count) PW32K_DISPLAY_PATH Paths, _In_ ULONG Count);
BOOLEAN W32kMonitorInterfaceName(_In_ PW32K_PDEV Pdev, _In_ ULONG Index, _Out_writes_(Count) PWCHAR Name, _In_ ULONG Count);
BOOLEAN W32kGetDisplayScale(_In_ PW32K_PDEV Pdev, _Out_ PLONG Smallest, _Out_ PLONG Current, _Out_ PLONG Largest);
NTSTATUS W32kSetDisplayScale(_In_ PW32K_PDEV Pdev, _In_ PCWSTR Device, _In_ LONG Step);
BOOLEAN W32kPreferredDisplayMode(_In_ PW32K_PDEV Pdev, _Out_ PDEVMODEW Mode);

typedef struct _W32K_DISPLAY_CHOICE
{
    PCWSTR Device;
    const DEVMODEW *Mode;
} W32K_DISPLAY_CHOICE, *PW32K_DISPLAY_CHOICE;

LONG W32kChangeDisplaySet(_In_reads_(Count) const W32K_DISPLAY_CHOICE *Choices, _In_ ULONG Count, _In_ DWORD Flags);
LONG W32kChangeDisplayMode(_In_ PCUNICODE_STRING Name, _In_opt_ const DEVMODEW *Requested, _In_ DWORD Flags);
