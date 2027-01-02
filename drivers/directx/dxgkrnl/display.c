/*
 * PROJECT:     LiberNT WDDM DirectX Graphics Kernel
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     WDDM display device registration for win32k integration
 * COPYRIGHT:   Copyright 2024-2025 LiberNT WDDM Team
 *
 * Overview
 * --------
 * This file bridges the gap between dxgkrnl's WDDM adapter lifecycle and
 * the win32k display subsystem (win32k) which discovers display adapters
 * through the XPDM-era \Device\VideoN device objects and the
 * HARDWARE\DEVICEMAP\VIDEO registry key.
 *
 * After DxgkAdapterStart succeeds we:
 *   1. Create a \Device\Video0 device object owned by dxgkrnl
 *   2. Write the DEVICEMAP\VIDEO registry entries that win32k reads
 *   3. Write InstalledDisplayDrivers=cdd
 *   4. Handle IOCTL_VIDEO_* requests from the display driver/win32k
 *
 * GPU scanout pipeline:
 *   SET_CURRENT_MODE  -> CommitVidPn (creates GPU resource, sets scanout)
 *   MAP_VIDEO_MEMORY  -> Allocate the display-only system-memory source
 *   CDD completed flush -> DxgkDdiPresentDisplayOnly (push pixels to GPU)
 *
 * win32k then enumerates the WDDM adapter as a graphics device.
 *
 * x86/amd64 notes
 * ---------------
 * All code in this file runs at PASSIVE_LEVEL (registry operations, IRP
 * handling) except the display-only VBlank timer DPC.
 */

#include "dxgkrnl_private.h"
#include "vidmm.h"
#include "present.h"
#include "presenttrace.h"
#include "vidpn.h"
#include "display_core.h"
#include <libernt/displayrotate.h>
#include "child_core.h"
#include "hotplug_work_core.h"
#include "pnp.h"
#include "d3dkmt.h"
#include <ntddvdeo.h>
#include <ndk/inbvfuncs.h>
#include <ndk/psfuncs.h>
#include <devpkey.h>
#include <ntstrsafe.h>
/* IOCTL_VIDEO_DXGK_* present-path contract, shared with cdd/win32k. */
#include <libernt/dwmframe.h>
#include <libernt/rddm/rxgkpresent.h>
#include <libernt/rddm/rxgkadvcolor.h>
#include <libernt/rddm/rxgktarget.h>
#include <libernt/drivers/directx/dxgkdispbridge.h>

/* TAG_DXGK_DISPLAY is now in dxgkrnl_private.h */

/* DXGK_CB is now in dxgkrnl_private.h */

#define DXGK_PRESENT_TRACE_LOG_LIMIT  32
#define DXGK_PRESENT_TRACE_SLOW_US    20000ULL

/* ========================================================================
 * Module-local state
 * ====================================================================== */

#define DXGKP_DISPLAY_BRIDGE_SIGNATURE  0x56786744UL  /* 'DgxV' */

typedef struct _DXGKP_DISPLAY_BRIDGE
{
    ULONG                       Signature;
    PDEVICE_OBJECT              DeviceObject;
    PDXGKRNL_ADAPTER            Adapter;
    EX_RUNDOWN_REF              Rundown;
    volatile LONG               RemovePending;
    ULONG                       DeviceNumber;
    BOOLEAN                     InitialModePending;
    BOOLEAN                     PersistentSettings;
    PVOID                       Win32kPhysDisp;
    PVIDEO_WIN32K_CALLOUT       Win32kCallout;
    ULONG                       Win32kSessionId;
    ULONG64                     Win32kGeneration;
    ULONG                       UseSessionId;
    KSPIN_LOCK                  DetachLock;
    PVOID                       DetachedFb;
    ULONG                       DetachedFbSize;
    LONG                        DetachedFbMapCount;
    BOOLEAN                     DetachPending;
    PDXGKRNL_ADAPTER            DetachOwner;
    /* Held while the adapter goes; guards the screen memory that win32k still maps then */
    KMUTEX                      LeaveMutex;
    PDXGKP_RETIRED_SHADOW_FB    LeftFbs;
} DXGKP_DISPLAY_BRIDGE, *PDXGKP_DISPLAY_BRIDGE;

static KSPIN_LOCK g_DisplayBridgeLock;
static PDXGKP_DISPLAY_BRIDGE g_DisplayDetachBridge;
static PDXGKP_DISPLAY_BRIDGE g_DisplayParkedBridge;

static
BOOLEAN
DxgkpSourceDisplaysSetRemovePending(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ BOOLEAN RemovePending);

static
PDXGKP_DISPLAY_BRIDGE
DxgkpAcquireDisplayBridge(
    _In_ PDXGKRNL_ADAPTER Adapter)
{
    PDXGKP_DISPLAY_BRIDGE Bridge;
    KIRQL OldIrql;

    KeAcquireSpinLock(&g_DisplayBridgeLock, &OldIrql);
    Bridge = Adapter->DisplayBridge;
    if (Bridge != NULL && !ExAcquireRundownProtection(&Bridge->Rundown))
        Bridge = NULL;
    KeReleaseSpinLock(&g_DisplayBridgeLock, OldIrql);
    return Bridge;
}

static
PDXGKP_DISPLAY_BRIDGE
DxgkpDisplayBridgeFromDevice(
    _In_opt_ PDEVICE_OBJECT DeviceObject)
{
    PDXGKP_DISPLAY_BRIDGE Bridge;

    if (DeviceObject == NULL || DeviceObject->DeviceType != FILE_DEVICE_VIDEO)
        return NULL;
    Bridge = (PDXGKP_DISPLAY_BRIDGE)DeviceObject->DeviceExtension;
    if (Bridge == NULL || Bridge->Signature != DXGKP_DISPLAY_BRIDGE_SIGNATURE ||
        Bridge->DeviceObject != DeviceObject)
        return NULL;
    return Bridge;
}

BOOLEAN
DxgkIsDisplayBridgeDevice(
    _In_opt_ PDEVICE_OBJECT DeviceObject)
{
    return DxgkpDisplayBridgeFromDevice(DeviceObject) != NULL;
}

BOOLEAN
DxgkDisplayBeginRemove(
    _In_ PDXGKRNL_ADAPTER Adapter)
{
    PDXGKP_DISPLAY_BRIDGE Bridge;
    BOOLEAN Removable = TRUE;

    Bridge = DxgkpAcquireDisplayBridge(Adapter);
    if (Bridge != NULL)
    {
        InterlockedExchange(&Bridge->RemovePending, 1);
        if (Bridge->DeviceObject->ReferenceCount != 0)
        {
            InterlockedExchange(&Bridge->RemovePending, 0);
            Removable = FALSE;
        }
        ExReleaseRundownProtection(&Bridge->Rundown);
    }
    if (Removable)
        (VOID)DxgkpSourceDisplaysSetRemovePending(Adapter, TRUE);
    else
        DxgkNotifyDesktopDisplaysAdded(); /* win32k can have let go of other outputs, which stay */
    return Removable;
}

VOID
DxgkDisplaySetRemovePending(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ BOOLEAN RemovePending)
{
    PDXGKP_DISPLAY_BRIDGE Bridge;
    BOOLEAN Changed;

    Changed = DxgkpSourceDisplaysSetRemovePending(Adapter, RemovePending);
    Bridge = DxgkpAcquireDisplayBridge(Adapter);
    if (Bridge != NULL)
    {
        if ((InterlockedExchange(&Bridge->RemovePending, RemovePending) != 0) != (RemovePending != FALSE))
            Changed = TRUE;
        ExReleaseRundownProtection(&Bridge->Rundown);
    }
    /* win32k let go of the outputs for the removal that does not take place */
    if (Changed && !RemovePending)
        DxgkNotifyDesktopDisplaysAdded();
}

static
PCWSTR
DxgkpSelectDisplayDriver(
    _In_ PDXGKRNL_ADAPTER Adapter)
{
    /* cdd is the GDI display driver of every WDDM adapter, display-only miniports included */
    UNREFERENCED_PARAMETER(Adapter);
    return L"cdd";
}

typedef struct _DXGKP_WIN32K_SESSION
{
    LIST_ENTRY Entry;
    ULONG SessionId;
    ULONG64 Generation;
    PEPROCESS Process;
    PVIDEO_WIN32K_CALLOUT Callout;
    EX_RUNDOWN_REF Rundown;
} DXGKP_WIN32K_SESSION, *PDXGKP_WIN32K_SESSION;

static ULONG64 g_DisplayWin32kGeneration;

static LIST_ENTRY g_DisplayWin32kSessions = { &g_DisplayWin32kSessions, &g_DisplayWin32kSessions };
static KSPIN_LOCK g_DisplayWin32kProcessLock;
static volatile LONG g_PresentShadowTraceCount = 0;
static volatile LONG g_PresentDirtyTraceCount = 0;
static volatile LONG g_ScanoutCopyCount = 0;
static volatile LONG g_PresentCallCount = 0;
static volatile LONGLONG g_PresentCallTotalUs = 0;
static volatile LONGLONG g_PresentCallMaxUs = 0;
static volatile LONG g_PointerShapeCallCount = 0;
static volatile LONG g_PointerPositionCallCount = 0;
static volatile LONG g_PointerFailureCount = 0;
#define DXGK_DIRTY_RECT_SLOTS DXGKP_PRESENT_RECT_COUNT
static const GUID g_RxgkShadowPresentInterfaceGuid =
    RXGK_SHADOW_PRESENT_INTERFACE_GUID_INIT;

FORCEINLINE ULONGLONG
DxgkpDisplayTraceNow100ns(VOID)
{
    return KeQueryInterruptTime();
}

FORCEINLINE ULONGLONG
DxgkpDisplayTraceElapsedUs(
    _In_ ULONGLONG Start100ns)
{
    ULONGLONG End100ns = KeQueryInterruptTime();

    if (End100ns <= Start100ns)
        return 0;

    return (End100ns - Start100ns) / 10ULL;
}

static VOID
DxgkpUpdateMaximum64(
    _Inout_ volatile LONGLONG *Maximum,
    _In_ ULONGLONG Value)
{
    LONGLONG Previous;

    Previous = InterlockedCompareExchange64(Maximum, 0, 0);
    while (Value > (ULONGLONG)Previous &&
           InterlockedCompareExchange64(Maximum,
                                        (LONGLONG)Value,
                                        Previous) != Previous)
    {
        Previous = InterlockedCompareExchange64(Maximum, 0, 0);
    }
}

/* ========================================================================
 * Registry helper -- write a DWORD value
 * ====================================================================== */
static NTSTATUS
DxgkpRegWriteDword(
    _In_ HANDLE  KeyHandle,
    _In_ PCWSTR  ValueName,
    _In_ ULONG   Value)
{
    UNICODE_STRING Name;
    RtlInitUnicodeString(&Name, ValueName);
    return ZwSetValueKey(KeyHandle, &Name, 0, REG_DWORD,
                         &Value, sizeof(Value));
}

static NTSTATUS
DxgkpDisplayFormatSettingsPath(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_opt_ PCWSTR Name,
    _In_ ULONG DeviceNumber,
    _Out_writes_(Count) PWCHAR Path,
    _In_ SIZE_T Count)
{
    if (Name != NULL)
        return RtlStringCchPrintfW(Path, Count, L"%wZ\\Display\\%ls", &Adapter->DeviceRegistryPath, Name);
    return RtlStringCchPrintfW(Path, Count,
                             L"\\Registry\\Machine\\SYSTEM\\CurrentControlSet\\Services\\dxgkrnl\\Device%lu", DeviceNumber);
}

static const WCHAR DxgkpDesktopSettingsName[] = L"Desktop";
static const WCHAR DxgkpOutputOrdersValueName[] = L"OutputOrders";

/* The key above the settings of the adapter's displays, which persists */
static NTSTATUS
DxgkpDisplayOpenAdapterSettings(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ ACCESS_MASK Access,
    _Out_ PHANDLE Key)
{
    OBJECT_ATTRIBUTES Attributes;
    UNICODE_STRING KeyName;
    WCHAR Path[256];
    NTSTATUS Status;

    PAGED_CODE();
    *Key = NULL;
    if (Adapter->DeviceRegistryPath.Buffer == NULL)
        return STATUS_OBJECT_NAME_NOT_FOUND;
    Status = RtlStringCchPrintfW(Path, RTL_NUMBER_OF(Path), L"%wZ\\Display", &Adapter->DeviceRegistryPath);
    if (!NT_SUCCESS(Status))
        return Status;
    RtlInitUnicodeString(&KeyName, Path);
    InitializeObjectAttributes(&Attributes, &KeyName, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, NULL, NULL);
    return ZwCreateKey(Key, Access, &Attributes, 0, NULL, REG_OPTION_NON_VOLATILE, NULL);
}

/* The first rebuild after the start gives each source the output it had, so that the settings of a display stay with its monitor */
VOID
DxgkDisplayLoadOutputOrders(
    _Inout_ PDXGKRNL_ADAPTER Adapter)
{
    const ULONG Size = FIELD_OFFSET(KEY_VALUE_PARTIAL_INFORMATION, Data) + sizeof(DXGK_HOTPLUG_SAVED_ORDERS);
    PKEY_VALUE_PARTIAL_INFORMATION Info;
    PDXGK_HOTPLUG_SAVED_ORDERS Saved;
    UNICODE_STRING Name;
    ULONG Length, Slot;
    HANDLE Key;
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(Adapter->SharedPrimaryMutex.OwnerThread == KeGetCurrentThread());
    if (Adapter->OutputOrdersLoaded)
        return;
    Info = ExAllocatePoolWithTag(PagedPool, Size, TAG_DXGK_REGISTRY);
    if (Info == NULL)
        return;
    Status = DxgkpDisplayOpenAdapterSettings(Adapter, KEY_QUERY_VALUE, &Key);
    if (NT_SUCCESS(Status))
    {
        RtlInitUnicodeString(&Name, DxgkpOutputOrdersValueName);
        Status = ZwQueryValueKey(Key, &Name, KeyValuePartialInformation, Info, Size, &Length);
        ZwClose(Key);
        /* After another failure the value may still be good, so it is read again with the next rebuild */
        Adapter->OutputOrdersLoaded = NT_SUCCESS(Status) || Status == STATUS_OBJECT_NAME_NOT_FOUND || Status == STATUS_BUFFER_OVERFLOW;
    }
    if (NT_SUCCESS(Status))
    {
        Saved = (PDXGK_HOTPLUG_SAVED_ORDERS)Info->Data;
        if (Info->Type == REG_BINARY && DxgkHotPlugWorkCoreSavedOrdersValid(Saved, Info->DataLength))
        {
            for (Slot = RTL_NUMBER_OF(Adapter->OutputOrders); Slot-- != 0;)
                DxgkHotPlugWorkCoreRememberOutputOrder(Saved->Orders, &Adapter->OutputOrders[Slot]);
            RtlCopyMemory(Adapter->OutputOrders, Saved->Orders, sizeof(Adapter->OutputOrders));
        }
        else
            DXGKRNL_WARN("DxgkDisplayLoadOutputOrders: adapter %p ignores its saved output orders\n", Adapter);
    }
    ExFreePoolWithTag(Info, TAG_DXGK_REGISTRY);
}

VOID
DxgkDisplaySaveOutputOrders(
    _Inout_ PDXGKRNL_ADAPTER Adapter)
{
    PDXGK_HOTPLUG_SAVED_ORDERS Saved;
    UNICODE_STRING Name;
    HANDLE Key;
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(Adapter->SharedPrimaryMutex.OwnerThread == KeGetCurrentThread());
    if (!Adapter->OutputOrdersLoaded || !Adapter->OutputOrdersChanged)
        return;
    Saved = ExAllocatePoolWithTag(PagedPool, sizeof(*Saved), TAG_DXGK_REGISTRY);
    if (Saved == NULL)
        return;
    Saved->Version = DXGK_HOTPLUG_SAVED_ORDERS_VERSION;
    RtlCopyMemory(Saved->Orders, Adapter->OutputOrders, sizeof(Saved->Orders));
    ASSERT(DxgkHotPlugWorkCoreSavedOrdersValid(Saved, sizeof(*Saved)));
    Status = DxgkpDisplayOpenAdapterSettings(Adapter, KEY_SET_VALUE, &Key);
    if (NT_SUCCESS(Status))
    {
        RtlInitUnicodeString(&Name, DxgkpOutputOrdersValueName);
        Status = ZwSetValueKey(Key, &Name, 0, REG_BINARY, Saved, sizeof(*Saved));
        ZwClose(Key);
    }
    /* A failed write is tried again with the next rebuild */
    if (NT_SUCCESS(Status))
        Adapter->OutputOrdersChanged = FALSE;
    else
        DXGKRNL_WARN("DxgkDisplaySaveOutputOrders: adapter %p, 0x%08lX\n", Adapter, Status);
    ExFreePoolWithTag(Saved, TAG_DXGK_REGISTRY);
}

static NTSTATUS
DxgkpDisplaySeedDesktopSettings(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ HANDLE Key,
    _In_ BOOLEAN Preserve)
{
    struct
    {
        PCWSTR Name;
        ULONG Value;
    } Defaults[] =
    {
        {L"DefaultSettings.XResolution", 0},
        {L"DefaultSettings.YResolution", 0},
        {L"DefaultSettings.BitsPerPel", 32},
        {L"DefaultSettings.VRefresh", 60},
        {L"DefaultSettings.Flags", 0},
        {L"DefaultSettings.XPanning", 0},
        {L"DefaultSettings.YPanning", 0},
        {L"DefaultSettings.Orientation", 0},
        {L"DefaultSettings.FixedOutput", 0},
        {L"Attach.RelativeX", 0},
        {L"Attach.RelativeY", 0},
        {L"Attach.ToDesktop", 1}
    };
    ULONG Count = RTL_NUMBER_OF(Defaults);
    ULONG Index;
    SIZEL Size;
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(Key != NULL);
    (VOID)KeWaitForSingleObject(&Adapter->VidPnMutex, Executive, KernelMode, FALSE, NULL);
    Size.cx = Adapter->CommittedWidth ? Adapter->CommittedWidth :
              Adapter->PostDisplayWidth ? Adapter->PostDisplayWidth : 1024;
    Size.cy = Adapter->CommittedHeight ? Adapter->CommittedHeight :
              Adapter->PostDisplayHeight ? Adapter->PostDisplayHeight : 768;
    KeReleaseMutex(&Adapter->VidPnMutex, FALSE);
    Defaults[7].Value = Adapter->VidPnCommitted ? DxgkVidPnGetSourceOrientation(Adapter, 0) : 0;
    DisplayTurnSize(Defaults[7].Value, &Size, &Size);
    Defaults[0].Value = (ULONG)Size.cx;
    Defaults[1].Value = (ULONG)Size.cy;

    /* A stored 0 means that the user took the display off, so a display the firmware did not start stores nothing */
    if (Adapter->PostDisplayWidth == 0 || Adapter->PostDisplayHeight == 0)
        Count--;

    for (Index = 0; Index < Count; ++Index)
    {
        if (Preserve)
        {
            UNICODE_STRING Name;
            ULONG Size;

            RtlInitUnicodeString(&Name, Defaults[Index].Name);
            Status = ZwQueryValueKey(Key, &Name, KeyValuePartialInformation, NULL, 0, &Size);
            if (Status == STATUS_BUFFER_TOO_SMALL || Status == STATUS_BUFFER_OVERFLOW)
                continue;
            if (Status != STATUS_OBJECT_NAME_NOT_FOUND)
                return Status;
        }

        Status = DxgkpRegWriteDword(Key, Defaults[Index].Name, Defaults[Index].Value);
        if (!NT_SUCCESS(Status))
            return Status;
    }
    return STATUS_SUCCESS;
}


static BOOLEAN
DxgkpCopyTargetEdid(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ D3DDDI_VIDEO_PRESENT_TARGET_ID TargetId,
    _Out_writes_bytes_(128) UCHAR *Edid,
    _Out_writes_(DXGKP_EDID_MAX_EXTENSIONS) UCHAR (*Extensions)[128],
    _Out_ UCHAR *ExtensionCount);

/* EDID vendor and product identification: manufacturer, product code, serial number and date of manufacture. */
#define DXGKP_MONITOR_ID_OFFSET 8
#define DXGKP_MONITOR_ID_LENGTH 10

static const WCHAR DxgkpMonitorIdValueName[] = L"MonitorId";

static BOOLEAN
DxgkpDisplayTargetMonitorId(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ D3DDDI_VIDEO_PRESENT_TARGET_ID TargetId,
    _Out_writes_bytes_(DXGKP_MONITOR_ID_LENGTH) UCHAR *MonitorId)
{
    UCHAR Edid[128];
    UCHAR Extensions[DXGKP_EDID_MAX_EXTENSIONS][128];
    UCHAR ExtensionCount;

    PAGED_CODE();

    if (!DxgkpCopyTargetEdid(Adapter, TargetId, Edid, Extensions, &ExtensionCount))
        return FALSE;
    RtlCopyMemory(MonitorId, &Edid[DXGKP_MONITOR_ID_OFFSET], DXGKP_MONITOR_ID_LENGTH);
    return TRUE;
}

static BOOLEAN
DxgkpDisplaySettingsSavedForMonitor(
    _In_ HANDLE Key,
    _In_reads_bytes_(DXGKP_MONITOR_ID_LENGTH) CONST UCHAR *MonitorId)
{
    UCHAR Buffer[FIELD_OFFSET(KEY_VALUE_PARTIAL_INFORMATION, Data) + DXGKP_MONITOR_ID_LENGTH];
    PKEY_VALUE_PARTIAL_INFORMATION Info = (PKEY_VALUE_PARTIAL_INFORMATION)Buffer;
    UNICODE_STRING Name;
    ULONG Size;
    NTSTATUS Status;

    PAGED_CODE();

    RtlInitUnicodeString(&Name, DxgkpMonitorIdValueName);
    Status = ZwQueryValueKey(Key, &Name, KeyValuePartialInformation, Info, sizeof(Buffer), &Size);
    return NT_SUCCESS(Status) &&
           Info->Type == REG_BINARY &&
           Info->DataLength == DXGKP_MONITOR_ID_LENGTH &&
           RtlEqualMemory(Info->Data, MonitorId, DXGKP_MONITOR_ID_LENGTH);
}

static
VOID
DxgkpDisplayWriteInitialMode(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ PDXGKP_DISPLAY_BRIDGE Bridge,
    _In_ BOOLEAN RequestedMode)
{
    D3DKMT_CURRENTDISPLAYMODE Current;
    D3DDDI_VIDEO_PRESENT_TARGET_ID TargetId = D3DDDI_ID_UNINITIALIZED;
    UCHAR MonitorId[DXGKP_MONITOR_ID_LENGTH];
    WCHAR KeyBuffer[256];
    UNICODE_STRING KeyName;
    OBJECT_ATTRIBUTES Attributes;
    HANDLE Key;
    ULONG Index;
    NTSTATUS Status;
    PCWSTR Names[] = {L"DefaultSettings.XResolution", L"DefaultSettings.YResolution",
                      L"DefaultSettings.VRefresh"};
    ULONG Values[RTL_NUMBER_OF(Names)];
    BOOLEAN Preferred;
    BOOLEAN HaveMonitorId;

    PAGED_CODE();

    RtlZeroMemory(&Current, sizeof(Current));
    (VOID)KeWaitForSingleObject(&Adapter->VidPnMutex, Executive, KernelMode, FALSE, NULL);
    if (Adapter->VidPn != NULL && ((PDXGKP_VIDPN)Adapter->VidPn)->NumPaths != 0)
    {
        Current.VidPnSourceId = ((PDXGKP_VIDPN)Adapter->VidPn)->Paths[0].VidPnSourceId;
        TargetId = ((PDXGKP_VIDPN)Adapter->VidPn)->Paths[0].VidPnTargetId;
    }
    KeReleaseMutex(&Adapter->VidPnMutex, FALSE);
    Status = DxgkVidPnQueryCurrentDisplayMode(Adapter, &Current);
    if (!NT_SUCCESS(Status))
        return;
    Preferred = DxgkVidPnQueryMonitorPreferredMode(Adapter, &Values[0], &Values[1], &Values[2]);
    /* A mode set through ChangeDisplaySettingsEx is dynamic unless the caller saves it */
    if (!Preferred && RequestedMode)
        return;
    HaveMonitorId = Preferred && TargetId != D3DDDI_ID_UNINITIALIZED &&
                    DxgkpDisplayTargetMonitorId(Adapter, TargetId, MonitorId);
    /* Saved settings belong to the monitor they were saved for; another monitor starts at its preferred mode */
    if (!Bridge->InitialModePending && (!Bridge->PersistentSettings || !HaveMonitorId))
        return;
    Status = DxgkpDisplayFormatSettingsPath(Adapter,
                                           Bridge->PersistentSettings ? DxgkpDesktopSettingsName : NULL,
                                           Bridge->DeviceNumber, KeyBuffer, RTL_NUMBER_OF(KeyBuffer));
    if (!NT_SUCCESS(Status))
        return;
    RtlInitUnicodeString(&KeyName, KeyBuffer);
    InitializeObjectAttributes(&Attributes, &KeyName, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, NULL, NULL);
    Status = ZwOpenKey(&Key, KEY_QUERY_VALUE | KEY_SET_VALUE, &Attributes);
    if (!NT_SUCCESS(Status))
        return;
    if (HaveMonitorId && DxgkpDisplaySettingsSavedForMonitor(Key, MonitorId))
    {
        ZwClose(Key);
        if (Adapter->VidPnCommitted)
            Bridge->InitialModePending = FALSE;
        return;
    }
    /* FIXME: one saved desktop mode per adapter; Windows keeps one configuration per connected monitor set */
    if (!Preferred)
    {
        Values[0] = Current.DisplayMode.Width;
        Values[1] = Current.DisplayMode.Height;
        Values[2] = Current.DisplayMode.IntegerRefreshRate;
    }
    for (Index = 0; Index < RTL_NUMBER_OF(Names); ++Index)
    {
        Status = DxgkpRegWriteDword(Key, Names[Index], Values[Index]);
        if (!NT_SUCCESS(Status))
            break;
    }
    if (NT_SUCCESS(Status) && HaveMonitorId && Bridge->PersistentSettings)
    {
        UNICODE_STRING ValueName;

        RtlInitUnicodeString(&ValueName, DxgkpMonitorIdValueName);
        Status = ZwSetValueKey(Key, &ValueName, 0, REG_BINARY, MonitorId, DXGKP_MONITOR_ID_LENGTH);
    }
    ZwClose(Key);
    if (NT_SUCCESS(Status) && Adapter->VidPnCommitted && Preferred)
        Bridge->InitialModePending = FALSE;
}

/* SharedPrimaryMutex is held after publishing a successful VidPN. The bridge
 * is registered before monitor negotiation finishes, so its POST defaults
 * must be replaced once by the first committed native mode. Later mode changes
 * leave registry persistence to ChangeDisplaySettingsEx. */
VOID
DxgkpDisplayPublishInitialMode(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ BOOLEAN RequestedMode)
{
    PDXGKP_DISPLAY_BRIDGE Bridge;

    if (!Adapter->VidPnCommitted && !Adapter->HeadlessDesktop)
        return;
    Bridge = DxgkpAcquireDisplayBridge(Adapter);
    if (Bridge == NULL)
        return;
    DxgkpDisplayWriteInitialMode(Adapter, Bridge, RequestedMode);
    ExReleaseRundownProtection(&Bridge->Rundown);
}

static
PDXGKP_WIN32K_SESSION
DxgkpFindWin32kSession(
    _In_ ULONG SessionId)
{
    PLIST_ENTRY Entry;

    ASSERT(KeGetCurrentIrql() == DISPATCH_LEVEL);
    for (Entry = g_DisplayWin32kSessions.Flink; Entry != &g_DisplayWin32kSessions; Entry = Entry->Flink)
    {
        PDXGKP_WIN32K_SESSION Session = CONTAINING_RECORD(Entry, DXGKP_WIN32K_SESSION, Entry);

        if (Session->SessionId == SessionId)
            return Session;
    }
    return NULL;
}

/* Session 0 draws on the adapters of the console without taking their callouts from it */
static
NTSTATUS
DxgkpBindWin32kSession(
    _Inout_ PDXGKP_DISPLAY_BRIDGE Bridge,
    _In_ PEPROCESS Process,
    _In_ PVIDEO_WIN32K_CALLBACKS Callbacks)
{
    PDXGKP_WIN32K_SESSION Session, Bound, NewSession;
    PEPROCESS Previous = NULL;
    ULONG SessionId = PsGetProcessSessionId(Process);
    NTSTATUS Status = STATUS_SUCCESS;
    BOOLEAN Shared = FALSE;
    KIRQL OldIrql;

    PAGED_CODE();
    ASSERT(Callbacks->Callout != NULL);

    NewSession = ExAllocatePoolZero(NonPagedPool, sizeof(*NewSession), TAG_DXGK_DISPLAY);
    if (NewSession == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    ObReferenceObject(Process);
    NewSession->SessionId = SessionId;
    NewSession->Process = Process;
    ExInitializeRundownProtection(&NewSession->Rundown);

    KeAcquireSpinLock(&g_DisplayWin32kProcessLock, &OldIrql);
    if (SessionId == 0 && Bridge->Win32kCallout != NULL && Bridge->Win32kSessionId != 0)
    {
        Bound = DxgkpFindWin32kSession(Bridge->Win32kSessionId);
        Shared = Bound != NULL && PsGetProcessExitStatus(Bound->Process) == STATUS_PENDING;
    }
    if (NT_SUCCESS(Status) && !Shared)
    {
        Session = DxgkpFindWin32kSession(SessionId);
        if (Session != NULL)
        {
            Previous = Session->Process;
            Session->Process = Process;
            NewSession->Process = NULL;
        }
        else
        {
            NewSession->Generation = ++g_DisplayWin32kGeneration;
            InsertTailList(&g_DisplayWin32kSessions, &NewSession->Entry);
            Session = NewSession;
            NewSession = NULL;
        }
        Session->Callout = Callbacks->Callout;
        Bridge->Win32kPhysDisp = Callbacks->PhysDisp;
        Bridge->Win32kSessionId = SessionId;
        Bridge->Win32kGeneration = Session->Generation;
        InterlockedExchangePointer((PVOID *)&Bridge->Win32kCallout, (PVOID)Callbacks->Callout);
    }
    KeReleaseSpinLock(&g_DisplayWin32kProcessLock, OldIrql);

    if (NewSession != NULL)
    {
        if (NewSession->Process != NULL)
            ObDereferenceObject(NewSession->Process);
        ExFreePoolWithTag(NewSession, TAG_DXGK_DISPLAY);
    }
    if (Previous != NULL)
        ObDereferenceObject(Previous);
    return Status;
}

static
PWSTR
DxgkpAdapterInstanceId(
    _In_ PDXGKRNL_ADAPTER Adapter)
{
    ULONG Required = 0;
    PWSTR InstanceId = NULL;
    DEVPROPTYPE Type;
    NTSTATUS Status;

    PAGED_CODE();

    if (Adapter->PhysicalDeviceObject == NULL)
        return NULL;
    Status = IoGetDevicePropertyData(Adapter->PhysicalDeviceObject, &DEVPKEY_Device_InstanceId, LOCALE_NEUTRAL, 0, 0,
                                     NULL, &Required, &Type);
    if (Status == STATUS_BUFFER_TOO_SMALL && Required >= sizeof(WCHAR))
    {
        InstanceId = ExAllocatePoolZero(PagedPool, Required + sizeof(WCHAR), TAG_DXGK_DISPLAY);
        Status = InstanceId != NULL ?
            IoGetDevicePropertyData(Adapter->PhysicalDeviceObject, &DEVPKEY_Device_InstanceId, LOCALE_NEUTRAL, 0,
                                    Required, InstanceId, &Required, &Type) :
            STATUS_INSUFFICIENT_RESOURCES;
    }
    if (!NT_SUCCESS(Status) || Type != DEVPROP_TYPE_STRING)
    {
        if (InstanceId != NULL)
            ExFreePoolWithTag(InstanceId, TAG_DXGK_DISPLAY);
        return NULL;
    }
    return InstanceId;
}

static
PCWSTR
DxgkpRemoteDisplayTail(
    _In_ PCWSTR InstanceId)
{
    static const WCHAR Remote[] = L"\\RdpVdd_RemoteDisplay&";
    ULONG Length = (ULONG)wcslen(InstanceId), Index;

    for (Index = 0; Index + RTL_NUMBER_OF(Remote) - 1 <= Length; Index++)
    {
        if (_wcsnicmp(&InstanceId[Index], Remote, RTL_NUMBER_OF(Remote) - 1) == 0)
            return &InstanceId[Index + RTL_NUMBER_OF(Remote) - 1];
    }
    return NULL;
}

BOOLEAN
DxgkpIsRemoteDisplayAdapter(
    _In_ PDXGKRNL_ADAPTER Adapter)
{
    PWSTR InstanceId;
    BOOLEAN Remote;

    PAGED_CODE();

    InstanceId = DxgkpAdapterInstanceId(Adapter);
    if (InstanceId == NULL)
        return FALSE;
    Remote = DxgkpRemoteDisplayTail(InstanceId) != NULL;
    ExFreePoolWithTag(InstanceId, TAG_DXGK_DISPLAY);
    return Remote;
}

/* A remote display adapter serves the session its instance names, or the next session started off the console (NewSession or NewSession_N); any other adapter serves the console */
static
BOOLEAN
DxgkpSessionMayUseAdapter(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ ULONG SessionId,
    _Out_ PBOOLEAN ForNewSession)
{
    static const WCHAR SessionPrefix[] = L"SessionId_";
    static const WCHAR NewSession[] = L"NewSession";
    ULONG Console = ReadULongAcquire(&SharedUserData->ActiveConsoleId);
    ULONG Owner;
    PWSTR InstanceId;
    PCWSTR Tail;
    UNICODE_STRING Number;
    BOOLEAN May;

    PAGED_CODE();

    *ForNewSession = FALSE;
    InstanceId = DxgkpAdapterInstanceId(Adapter);
    if (InstanceId == NULL)
        return Console == 0 || Console == SessionId;

    Tail = DxgkpRemoteDisplayTail(InstanceId);
    if (Tail == NULL)
        May = Console == 0 || Console == SessionId;
    /* TODO: a remote display adapter asked for by session 0; refused */
    else if (SessionId == 0)
        May = FALSE;
    else if (_wcsnicmp(Tail, NewSession, RTL_NUMBER_OF(NewSession) - 1) == 0 &&
             (Tail[RTL_NUMBER_OF(NewSession) - 1] == UNICODE_NULL || Tail[RTL_NUMBER_OF(NewSession) - 1] == L'_'))
    {
        *ForNewSession = TRUE;
        May = Console != 0 && Console != SessionId;
    }
    else if (_wcsnicmp(Tail, SessionPrefix, RTL_NUMBER_OF(SessionPrefix) - 1) != 0)
        May = FALSE;
    else
    {
        RtlInitUnicodeString(&Number, Tail + RTL_NUMBER_OF(SessionPrefix) - 1);
        May = NT_SUCCESS(RtlUnicodeStringToInteger(&Number, 10, &Owner)) && Owner == SessionId;
    }
    ExFreePoolWithTag(InstanceId, TAG_DXGK_DISPLAY);
    return May;
}

static
NTSTATUS
DxgkpUseAdapterInSession(
    _Inout_ PULONG UseSessionId,
    _In_ PDXGKRNL_ADAPTER Adapter,
    _Inout_ PVIDEO_DEVICE_SESSION_STATUS SessionStatus)
{
    PDXGKP_WIN32K_SESSION Owner;
    ULONG SessionId = PsGetCurrentProcessSessionId();
    BOOLEAN May, ForNewSession;
    KIRQL OldIrql;

    PAGED_CODE();

    SessionStatus->bSuccess = FALSE;
    if (!SessionStatus->bEnable)
    {
        KeAcquireSpinLock(&g_DisplayWin32kProcessLock, &OldIrql);
        if (*UseSessionId == SessionId)
        {
            *UseSessionId = MAXULONG;
            SessionStatus->bSuccess = TRUE;
        }
        KeReleaseSpinLock(&g_DisplayWin32kProcessLock, OldIrql);
        return STATUS_SUCCESS;
    }

    May = DxgkpSessionMayUseAdapter(Adapter, SessionId, &ForNewSession);

    KeAcquireSpinLock(&g_DisplayWin32kProcessLock, &OldIrql);
    if (May && ForNewSession && *UseSessionId != SessionId && DxgkpFindWin32kSession(SessionId) != NULL)
        May = FALSE;
    if (May && *UseSessionId != MAXULONG && *UseSessionId != SessionId)
    {
        Owner = DxgkpFindWin32kSession(*UseSessionId);
        if (Owner != NULL && PsGetProcessExitStatus(Owner->Process) == STATUS_PENDING)
            May = FALSE;
    }
    if (May)
        *UseSessionId = SessionId;
    SessionStatus->bSuccess = May;
    KeReleaseSpinLock(&g_DisplayWin32kProcessLock, OldIrql);
    return STATUS_SUCCESS;
}

VOID
DxgkDisplayWin32kProcessCleanup(
    _In_ PEPROCESS Process)
{
    PDXGKP_WIN32K_SESSION Session, Found = NULL;
    PLIST_ENTRY Entry;
    KIRQL OldIrql;

    PAGED_CODE();

    KeAcquireSpinLock(&g_DisplayWin32kProcessLock, &OldIrql);
    for (Entry = g_DisplayWin32kSessions.Flink; Entry != &g_DisplayWin32kSessions; Entry = Entry->Flink)
    {
        Session = CONTAINING_RECORD(Entry, DXGKP_WIN32K_SESSION, Entry);
        if (Session->Process == Process)
        {
            RemoveEntryList(&Session->Entry);
            Found = Session;
            break;
        }
    }
    KeReleaseSpinLock(&g_DisplayWin32kProcessLock, OldIrql);

    if (Found == NULL)
        return;
    ASSERT(Found->SessionId == PsGetProcessSessionId(Process));
    ExWaitForRundownProtectionRelease(&Found->Rundown);
    ObDereferenceObject(Found->Process);
    ExFreePoolWithTag(Found, TAG_DXGK_DISPLAY);
}

static
BOOLEAN
DxgkpAttachWin32kSessionLocked(
    _In_ PDXGKP_WIN32K_SESSION Session,
    _Out_ PDXGK_WIN32K_ATTACHMENT Attachment)
{
    ASSERT(KeGetCurrentIrql() == DISPATCH_LEVEL);
    if (!ExAcquireRundownProtection(&Session->Rundown))
        return FALSE;
    Attachment->Process = Session->Process;
    Attachment->Binding = Session;
    ObReferenceObject(Attachment->Process);
    return TRUE;
}

static
VOID
DxgkpEnterWin32kSession(
    _Inout_ PDXGK_WIN32K_ATTACHMENT Attachment)
{
    ASSERT(Attachment->Process != NULL && Attachment->Binding != NULL);
    if (Attachment->Process == PsGetCurrentProcess())
        return;
    KeStackAttachProcess((PRKPROCESS)Attachment->Process, &Attachment->ApcState);
    Attachment->Attached = TRUE;
}

BOOLEAN
DxgkDisplayAttachWin32kSession(
    _In_ ULONG SessionId,
    _Out_ PDXGK_WIN32K_ATTACHMENT Attachment)
{
    PDXGKP_WIN32K_SESSION Session;
    BOOLEAN Found = FALSE;
    KIRQL OldIrql;

    PAGED_CODE();

    RtlZeroMemory(Attachment, sizeof(*Attachment));
    KeAcquireSpinLock(&g_DisplayWin32kProcessLock, &OldIrql);
    Session = DxgkpFindWin32kSession(SessionId);
    if (Session != NULL)
        Found = DxgkpAttachWin32kSessionLocked(Session, Attachment);
    KeReleaseSpinLock(&g_DisplayWin32kProcessLock, OldIrql);
    if (!Found)
        return FALSE;
    ASSERT(PsGetProcessSessionId(Attachment->Process) == SessionId);
    DxgkpEnterWin32kSession(Attachment);
    return TRUE;
}

VOID
DxgkDisplayDetachWin32kSession(
    _Inout_ PDXGK_WIN32K_ATTACHMENT Attachment)
{
    PAGED_CODE();

    if (Attachment->Binding == NULL)
        return;
    if (Attachment->Attached)
    {
        ASSERT(PsGetCurrentProcess() == Attachment->Process);
        KeUnstackDetachProcess(&Attachment->ApcState);
    }
    ObDereferenceObject(Attachment->Process);
    ExReleaseRundownProtection(&((PDXGKP_WIN32K_SESSION)Attachment->Binding)->Rundown);
    RtlZeroMemory(Attachment, sizeof(*Attachment));
}

static BOOLEAN
DxgkpDisplayCallWin32k(
    _In_ PDXGKP_DISPLAY_BRIDGE Bridge,
    _In_ VIDEO_WIN32K_CALLBACKS_PARAMS_TYPE CalloutType,
    _In_ BOOLEAN NameDevice)
{
    VIDEO_WIN32K_CALLBACKS_PARAMS Params;
    DXGK_WIN32K_ATTACHMENT Attachment;
    PDXGKP_WIN32K_SESSION Session;
    PVIDEO_WIN32K_CALLOUT Callout;
    BOOLEAN Found = FALSE;
    KIRQL OldIrql;

    PAGED_CODE();

    RtlZeroMemory(&Params, sizeof(Params));
    RtlZeroMemory(&Attachment, sizeof(Attachment));
    Params.CalloutType = CalloutType;
    KeAcquireSpinLock(&g_DisplayWin32kProcessLock, &OldIrql);
    Callout = Bridge->Win32kCallout;
    Session = Callout != NULL ? DxgkpFindWin32kSession(Bridge->Win32kSessionId) : NULL;
    if (Session != NULL && Session->Generation == Bridge->Win32kGeneration)
    {
        Params.PhysDisp = NameDevice ? Bridge->Win32kPhysDisp : NULL;
        Found = DxgkpAttachWin32kSessionLocked(Session, &Attachment);
    }
    KeReleaseSpinLock(&g_DisplayWin32kProcessLock, OldIrql);
    if (!Found)
        return FALSE;
    DxgkpEnterWin32kSession(&Attachment);
    Callout(&Params);
    DxgkDisplayDetachWin32kSession(&Attachment);
    return TRUE;
}

static BOOLEAN
DxgkpDisplayRefreshWin32k(
    _In_ PDXGKP_DISPLAY_BRIDGE Bridge,
    _In_ BOOLEAN DesktopMonitorEvent)
{
    return DxgkpDisplayCallWin32k(Bridge, VideoDxgkMonitorEventCallout, DesktopMonitorEvent);
}

/* Each registered session looks for displays, for a display that no session has open yet */
VOID
DxgkDisplayNotifyWin32kSessions(VOID)
{
    VIDEO_WIN32K_CALLBACKS_PARAMS Params;
    DXGK_WIN32K_ATTACHMENT Attachment;
    PDXGKP_WIN32K_SESSION Session;
    PVIDEO_WIN32K_CALLOUT Callout;
    ULONG64 Generation = 0;
    PLIST_ENTRY Entry;
    BOOLEAN Found;
    KIRQL OldIrql;

    PAGED_CODE();

    do
    {
        RtlZeroMemory(&Attachment, sizeof(Attachment));
        Callout = NULL;
        Found = FALSE;
        KeAcquireSpinLock(&g_DisplayWin32kProcessLock, &OldIrql);
        for (Entry = g_DisplayWin32kSessions.Flink; !Found && Entry != &g_DisplayWin32kSessions; Entry = Entry->Flink)
        {
            Session = CONTAINING_RECORD(Entry, DXGKP_WIN32K_SESSION, Entry);
            if (Session->Generation <= Generation)
                continue;
            Generation = Session->Generation;
            Callout = Session->Callout;
            Found = DxgkpAttachWin32kSessionLocked(Session, &Attachment);
        }
        KeReleaseSpinLock(&g_DisplayWin32kProcessLock, OldIrql);
        if (Found)
        {
            ASSERT(Callout != NULL);
            RtlZeroMemory(&Params, sizeof(Params));
            Params.CalloutType = VideoDxgkMonitorEventCallout;
            DxgkpEnterWin32kSession(&Attachment);
            Callout(&Params);
            DxgkDisplayDetachWin32kSession(&Attachment);
        }
    } while (Found);
}

VOID
DxgkDisplayRequestDesktopFrame(
    _In_ PDXGKRNL_ADAPTER Adapter)
{
    PDXGKP_DISPLAY_BRIDGE Bridge;

    PAGED_CODE();
    ASSERT(Adapter != NULL);

    Bridge = DxgkpAcquireDisplayBridge(Adapter);
    if (Bridge == NULL)
        return;
    (VOID)DxgkpDisplayCallWin32k(Bridge, VideoRepaintDesktop, FALSE);
    ExReleaseRundownProtection(&Bridge->Rundown);
}

/* Something else drew over the picture on the screen, so all of it has to be drawn again */
VOID
DxgkDisplayRepaintDesktop(
    _In_ PDXGKRNL_ADAPTER Adapter)
{
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(Adapter != NULL);

    /* Shows the desktop kept here; does nothing while the compositor owns the screen, whose picture only it can draw */
    Status = DxgkDisplayPresentRect(Adapter, NULL);
    if (!NT_SUCCESS(Status))
        DXGKRNL_WARN("DxgkDisplayRepaintDesktop: present failed 0x%08lX\n", Status);

    DxgkDisplayRequestDesktopFrame(Adapter);
}

VOID
DxgkDisplayNotifyMonitorEvent(
    _In_ PDXGKRNL_ADAPTER Adapter)
{
    PDXGKP_DISPLAY_BRIDGE Bridge;
    BOOLEAN Delivered = FALSE;

    PAGED_CODE();

    if (Adapter == NULL || !DxgkHotPlugWorkCoreSessionHearsMonitorEvent(Adapter->VidPnCommitted, Adapter->HeadlessDesktop))
        return;
    Bridge = DxgkpAcquireDisplayBridge(Adapter);
    if (Bridge != NULL)
    {
        Delivered = DxgkpDisplayRefreshWin32k(Bridge, TRUE);
        ExReleaseRundownProtection(&Bridge->Rundown);
    }
    if (DxgkHotPlugWorkCoreMonitorEventGoesToDesktop(Delivered))
        DxgkNotifyDesktopDisplaysAdded();
}

BOOLEAN
DxgkDisplayNotifyDisplaysAdded(
    _In_ PDXGKRNL_ADAPTER DesktopAdapter)
{
    PDXGKP_DISPLAY_BRIDGE Bridge;
    BOOLEAN Delivered;

    PAGED_CODE();
    ASSERT(DesktopAdapter != NULL);

    Bridge = DxgkpAcquireDisplayBridge(DesktopAdapter);
    if (Bridge == NULL)
        return FALSE;
    Delivered = DxgkpDisplayRefreshWin32k(Bridge, FALSE);
    ExReleaseRundownProtection(&Bridge->Rundown);
    return Delivered;
}

BOOLEAN
DxgkIsDisplayAdapter(
    _In_ PDXGKRNL_ADAPTER Adapter)
{
    return Adapter != NULL && Adapter->DisplayBridge != NULL;
}

BOOLEAN
DxgkDisplayMapsDesktop(
    _In_ PDXGKRNL_ADAPTER Adapter)
{
    BOOLEAN Mapped;

    PAGED_CODE();

    if (!DxgkIsDisplayAdapter(Adapter))
        return FALSE;
    (VOID)KeWaitForSingleObject(&Adapter->SharedPrimaryMutex, Executive, KernelMode, FALSE, NULL);
    Mapped = InterlockedCompareExchange(&Adapter->ShadowFbMapCount, 0, 0) > 0 ||
             Adapter->RetiredShadowFbs != NULL ||
             Adapter->RetiredShadowAllocationFb != NULL;
    KeReleaseMutex(&Adapter->SharedPrimaryMutex, FALSE);
    return Mapped;
}

static VOID
DxgkpDisplayReleaseDetachBridge(
    _In_ PDXGKP_DISPLAY_BRIDGE Bridge)
{
    KIRQL OldIrql;

    KeAcquireSpinLock(&g_DisplayBridgeLock, &OldIrql);
    ASSERT(g_DisplayDetachBridge == Bridge);
    ASSERT(g_DisplayParkedBridge != Bridge);
    if (g_DisplayDetachBridge == Bridge)
        g_DisplayDetachBridge = NULL;
    KeReleaseSpinLock(&g_DisplayBridgeLock, OldIrql);
}

static BOOLEAN
DxgkpDisplayMapDetachedFb(
    _In_ PDXGKP_DISPLAY_BRIDGE Bridge,
    _Out_ PVOID *Fb,
    _Out_ PULONG Size)
{
    BOOLEAN Mapped = FALSE;
    KIRQL OldIrql;

    KeAcquireSpinLock(&Bridge->DetachLock, &OldIrql);
    if (Bridge->DetachPending && Bridge->DetachedFb != NULL)
    {
        ASSERT(Bridge->DetachedFbMapCount >= 0);
        Bridge->DetachedFbMapCount++;
        *Fb = Bridge->DetachedFb;
        *Size = Bridge->DetachedFbSize;
        Mapped = TRUE;
    }
    KeReleaseSpinLock(&Bridge->DetachLock, OldIrql);
    return Mapped;
}

static BOOLEAN
DxgkpDisplayUnmapDetachedFb(
    _In_ PDXGKP_DISPLAY_BRIDGE Bridge,
    _In_opt_ PVOID Fb)
{
    PVOID FreeFb = NULL;
    BOOLEAN Unmapped = FALSE;
    KIRQL OldIrql;

    if (Fb == NULL)
        return FALSE;
    KeAcquireSpinLock(&Bridge->DetachLock, &OldIrql);
    if (Fb == Bridge->DetachedFb && Bridge->DetachedFbMapCount > 0)
    {
        Unmapped = TRUE;
        if (--Bridge->DetachedFbMapCount == 0 && !Bridge->DetachPending)
        {
            FreeFb = Bridge->DetachedFb;
            Bridge->DetachedFb = NULL;
            Bridge->DetachedFbSize = 0;
        }
    }
    KeReleaseSpinLock(&Bridge->DetachLock, OldIrql);
    if (FreeFb != NULL)
    {
        ExFreePoolWithTag(FreeFb, TAG_DXGK_DISPLAY);
        DxgkpDisplayReleaseDetachBridge(Bridge);
        DXGKRNL_INFO("DISPLAY_BRIDGE: win32k left the detached desktop copy\n");
    }
    return Unmapped;
}

static VOID
DxgkpDisplayEndDetach(
    _In_ PDXGKP_DISPLAY_BRIDGE Bridge)
{
    PVOID FreeFb = NULL;
    KIRQL OldIrql;

    KeAcquireSpinLock(&Bridge->DetachLock, &OldIrql);
    ASSERT(Bridge->DetachPending);
    ASSERT(Bridge->DetachedFb != NULL);
    Bridge->DetachPending = FALSE;
    Bridge->DetachOwner = NULL;
    if (Bridge->DetachedFbMapCount == 0)
    {
        FreeFb = Bridge->DetachedFb;
        Bridge->DetachedFb = NULL;
        Bridge->DetachedFbSize = 0;
    }
    KeReleaseSpinLock(&Bridge->DetachLock, OldIrql);
    if (FreeFb != NULL)
    {
        ExFreePoolWithTag(FreeFb, TAG_DXGK_DISPLAY);
        DxgkpDisplayReleaseDetachBridge(Bridge);
    }
}

NTSTATUS
DxgkDisplayDetachDesktop(
    _In_ PDXGKRNL_ADAPTER Adapter)
{
    LARGE_INTEGER Interval;
    PDXGKP_DISPLAY_BRIDGE Bridge;
    PVOID Fb = NULL;
    ULONG Size;
    ULONG Attempt;
    BOOLEAN Busy;
    KIRQL OldIrql;
    NTSTATUS Status = STATUS_IO_TIMEOUT;

    PAGED_CODE();

    Bridge = DxgkpAcquireDisplayBridge(Adapter);
    if (Bridge == NULL)
        return STATUS_DEVICE_BUSY;
    if (InterlockedCompareExchangePointer((PVOID *)&Bridge->Win32kCallout, NULL, NULL) == NULL)
    {
        ExReleaseRundownProtection(&Bridge->Rundown);
        return STATUS_DEVICE_BUSY;
    }

    (VOID)KeWaitForSingleObject(&Adapter->SharedPrimaryMutex, Executive, KernelMode, FALSE, NULL);
    Size = Adapter->ShadowFbSize;
    if (Size != 0 && Adapter->ShadowFb != NULL)
    {
        Fb = ExAllocatePoolZero(NonPagedPoolNx, Size, TAG_DXGK_DISPLAY);
        if (Fb != NULL)
            RtlCopyMemory(Fb, Adapter->ShadowFb, Size);
    }
    KeReleaseMutex(&Adapter->SharedPrimaryMutex, FALSE);
    if (Fb == NULL)
    {
        ExReleaseRundownProtection(&Bridge->Rundown);
        return Size != 0 ? STATUS_INSUFFICIENT_RESOURCES : STATUS_DEVICE_BUSY;
    }

    KeAcquireSpinLock(&g_DisplayBridgeLock, &OldIrql);
    Busy = g_DisplayDetachBridge != NULL;
    if (!Busy)
        g_DisplayDetachBridge = Bridge;
    KeReleaseSpinLock(&g_DisplayBridgeLock, OldIrql);
    if (Busy)
    {
        ExFreePoolWithTag(Fb, TAG_DXGK_DISPLAY);
        ExReleaseRundownProtection(&Bridge->Rundown);
        return STATUS_DEVICE_BUSY;
    }

    KeAcquireSpinLock(&Bridge->DetachLock, &OldIrql);
    ASSERT(Bridge->DetachedFb == NULL);
    ASSERT(Bridge->DetachedFbMapCount == 0);
    ASSERT(!Bridge->DetachPending);
    Bridge->DetachedFb = Fb;
    Bridge->DetachedFbSize = Size;
    Bridge->DetachedFbMapCount = 0;
    Bridge->DetachPending = TRUE;
    Bridge->DetachOwner = Adapter;
    KeReleaseSpinLock(&Bridge->DetachLock, OldIrql);

    DxgkpDisplayRefreshWin32k(Bridge, TRUE);
    Interval.QuadPart = -(100LL * 10000LL);
    for (Attempt = 0; Attempt < 100 && Status == STATUS_IO_TIMEOUT; Attempt++)
    {
        if (!DxgkDisplayMapsDesktop(Adapter))
        {
            DXGKRNL_INFO("DISPLAY_BRIDGE: adapter %p desktop detached to a %lu-byte copy after %lu ms\n",
                         Adapter, Size, Attempt * 100);
            Status = STATUS_SUCCESS;
        }
        else
        {
            KeDelayExecutionThread(KernelMode, FALSE, &Interval);
        }
    }

    if (!NT_SUCCESS(Status))
    {
        DXGKRNL_WARN("DISPLAY_BRIDGE: win32k did not leave the desktop of adapter %p\n", Adapter);
        DxgkpDisplayEndDetach(Bridge);
        DxgkpDisplayRefreshWin32k(Bridge, TRUE);
    }
    ExReleaseRundownProtection(&Bridge->Rundown);
    return Status;
}

VOID
DxgkDisplayAbortDetach(
    _In_ PDXGKRNL_ADAPTER Adapter)
{
    PDXGKP_DISPLAY_BRIDGE Bridge;
    BOOLEAN Pending;
    KIRQL OldIrql;

    PAGED_CODE();

    Bridge = DxgkpAcquireDisplayBridge(Adapter);
    if (Bridge == NULL)
        return;
    KeAcquireSpinLock(&Bridge->DetachLock, &OldIrql);
    Pending = Bridge->DetachPending;
    KeReleaseSpinLock(&Bridge->DetachLock, OldIrql);
    if (Pending)
    {
        DxgkpDisplayEndDetach(Bridge);
        DxgkpDisplayRefreshWin32k(Bridge, TRUE);
    }
    ExReleaseRundownProtection(&Bridge->Rundown);
}

/* ========================================================================
 * Registry helper -- write a REG_SZ value
 * ====================================================================== */
static NTSTATUS
DxgkpRegWriteString(
    _In_ HANDLE  KeyHandle,
    _In_ PCWSTR  ValueName,
    _In_ PCWSTR  Value)
{
    UNICODE_STRING Name;
    RtlInitUnicodeString(&Name, ValueName);
    return ZwSetValueKey(KeyHandle, &Name, 0, REG_SZ,
                         (PVOID)Value,
                         (ULONG)((wcslen(Value) + 1) * sizeof(WCHAR)));
}

/* InstalledDisplayDrivers names the display driver win32k loads for the adapter */
static NTSTATUS
DxgkpRegWriteDisplayDrivers(
    _In_ HANDLE  KeyHandle,
    _In_ PCWSTR  Primary)
{
    UNICODE_STRING Name;
    SIZE_T Characters = wcslen(Primary);
    ULONG Length = (ULONG)((Characters + 2) * sizeof(WCHAR));
    PWCHAR Buffer;
    NTSTATUS Status;

    ASSERT(Characters != 0);
    RtlInitUnicodeString(&Name, L"InstalledDisplayDrivers");
    Buffer = ExAllocatePoolZero(PagedPool, Length, TAG_DXGK_DISPLAY);
    if (Buffer == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    RtlCopyMemory(Buffer, Primary, Characters * sizeof(WCHAR));
    Status = ZwSetValueKey(KeyHandle, &Name, 0, REG_MULTI_SZ, Buffer, Length);
    ExFreePoolWithTag(Buffer, TAG_DXGK_DISPLAY);
    return Status;
}

static VOID
DxgkpGetTargetModeDimensions(
    _In_  CONST D3DKMDT_VIDPN_TARGET_MODE *Mode,
    _Out_ UINT *Width,
    _Out_ UINT *Height)
{
    *Width = Mode->VideoSignalInfo.ActiveSize.cx;
    *Height = Mode->VideoSignalInfo.ActiveSize.cy;

    if ((*Width == 0 || *Height == 0) &&
        Mode->VideoSignalInfo.TotalSize.cx != 0 &&
        Mode->VideoSignalInfo.TotalSize.cy != 0)
    {
        *Width = Mode->VideoSignalInfo.TotalSize.cx;
        *Height = Mode->VideoSignalInfo.TotalSize.cy;
    }
}

/* Same timing, compared field by field (the structure has padding). */
BOOLEAN
DxgkpSignalInfoEqual(
    _In_ CONST D3DKMDT_VIDEO_SIGNAL_INFO *A,
    _In_ CONST D3DKMDT_VIDEO_SIGNAL_INFO *B)
{
    return A->ActiveSize.cx == B->ActiveSize.cx &&
           A->ActiveSize.cy == B->ActiveSize.cy &&
           A->TotalSize.cx == B->TotalSize.cx &&
           A->TotalSize.cy == B->TotalSize.cy &&
           A->PixelRate == B->PixelRate &&
           A->ScanLineOrdering == B->ScanLineOrdering &&
           (ULONGLONG)A->VSyncFreq.Numerator * B->VSyncFreq.Denominator ==
               (ULONGLONG)B->VSyncFreq.Numerator * A->VSyncFreq.Denominator &&
           (ULONGLONG)A->HSyncFreq.Numerator * B->HSyncFreq.Denominator ==
               (ULONGLONG)B->HSyncFreq.Numerator * A->HSyncFreq.Denominator;
}

/* The monitor's own timing, else the one of this size whose refresh rate is closest to it, or to 60 Hz without one */
static BOOLEAN
DxgkpFindTargetModeOfSize(
    _In_ PDXGKP_VIDPN_TARGET_MODESET TgtSet,
    _In_ UINT Width,
    _In_ UINT Height,
    _In_opt_ CONST D3DKMDT_VIDEO_SIGNAL_INFO *Monitor,
    _Inout_ SIZE_T *Index)
{
    ULONGLONG Wanted = 60000, Best = ~0ULL;
    SIZE_T i;

    if (Monitor != NULL && Monitor->VSyncFreq.Numerator != 0 && Monitor->VSyncFreq.Denominator != 0)
        Wanted = (ULONGLONG)Monitor->VSyncFreq.Numerator * 1000 / Monitor->VSyncFreq.Denominator;
    for (i = 0; i < TgtSet->NumModes; i++)
    {
        CONST D3DKMDT_VIDEO_SIGNAL_INFO *Signal = &TgtSet->Modes[i].VideoSignalInfo;
        ULONGLONG Rate = 0, Distance;
        UINT ModeWidth, ModeHeight;

        DxgkpGetTargetModeDimensions(&TgtSet->Modes[i], &ModeWidth, &ModeHeight);
        if (ModeWidth != Width || ModeHeight != Height)
            continue;
        if (Monitor != NULL && DxgkpSignalInfoEqual(Signal, Monitor))
        {
            *Index = i;
            return TRUE;
        }
        if (Signal->VSyncFreq.Denominator != 0)
            Rate = (ULONGLONG)Signal->VSyncFreq.Numerator * 1000 / Signal->VSyncFreq.Denominator;
        Distance = (Rate > Wanted ? Rate - Wanted : Wanted - Rate) * 2 + (Signal->ScanLineOrdering != D3DDDI_VSSLO_PROGRESSIVE);
        if (Distance < Best)
        {
            Best = Distance;
            *Index = i;
        }
    }
    return Best != ~0ULL;
}

static VOID
DxgkpFindDefaultTargetMode(
    _In_ PDXGKP_VIDPN_TARGET_MODESET TgtSet,
    _Inout_ SIZE_T *Index)
{
    BOOLEAN Found = FALSE;
    SIZE_T i;

    for (i = 0; i < TgtSet->NumModes; i++)
    {
        CONST D3DDDI_RATIONAL *VSync = &TgtSet->Modes[i].VideoSignalInfo.VSyncFreq;
        UINT Width;
        UINT Height;

        DxgkpGetTargetModeDimensions(&TgtSet->Modes[i], &Width, &Height);
        if (Width != 1024 || Height != 768)
            continue;
        if (!Found)
        {
            *Index = i;
            Found = TRUE;
        }
        if (VSync->Denominator != 0 &&
            ((ULONGLONG)VSync->Numerator + VSync->Denominator / 2) / VSync->Denominator == 60)
        {
            *Index = i;
            return;
        }
    }
}

static BOOLEAN
DxgkpVidPnPathScalingIsPinned(
    _In_ CONST D3DKMDT_VIDPN_PRESENT_PATH *Path)
{
    switch (Path->ContentTransformation.Scaling)
    {
        case D3DKMDT_VPPS_IDENTITY:
        case D3DKMDT_VPPS_CENTERED:
        case D3DKMDT_VPPS_STRETCHED:
        case D3DKMDT_VPPS_ASPECTRATIOCENTEREDMAX:
        case D3DKMDT_VPPS_CUSTOM:
            return TRUE;

        default:
            return FALSE;
    }
}

static BOOLEAN
DxgkpVidPnPathRotationIsPinned(
    _In_ CONST D3DKMDT_VIDPN_PRESENT_PATH *Path)
{
#if (DXGKDDI_INTERFACE_VERSION >= DXGKDDI_INTERFACE_VERSION_WDDM1_3_PATH_INDEPENDENT_ROTATION)
    return Path->ContentTransformation.Rotation >= D3DKMDT_VPPR_IDENTITY &&
           Path->ContentTransformation.Rotation <= D3DKMDT_VPPR_ROTATE270_OFFSET270;
#else
    switch (Path->ContentTransformation.Rotation)
    {
        case D3DKMDT_VPPR_IDENTITY:
        case D3DKMDT_VPPR_ROTATE90:
        case D3DKMDT_VPPR_ROTATE180:
        case D3DKMDT_VPPR_ROTATE270:
            return TRUE;

        default:
            return FALSE;
    }
#endif
}

/* Convert the capabilities reported by cofunctional enumeration into the
 * concrete transformations required by a functional VidPN. */
static NTSTATUS
DxgkpPinSupportedPathTransformations(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _Inout_ PDXGKP_VIDPN VidPn)
{
    SIZE_T Index;

    for (Index = 0; Index < VidPn->NumPaths; ++Index)
    {
        D3DKMDT_VIDPN_PRESENT_PATH *Path = &VidPn->Paths[Index];

        if (!DxgkpVidPnPathScalingIsPinned(Path))
        {
            if (Path->ContentTransformation.ScalingSupport.Identity)
                Path->ContentTransformation.Scaling = D3DKMDT_VPPS_IDENTITY;
            else if (Path->ContentTransformation.ScalingSupport.Centered)
                Path->ContentTransformation.Scaling = D3DKMDT_VPPS_CENTERED;
            else if (Path->ContentTransformation.ScalingSupport.Stretched)
                Path->ContentTransformation.Scaling = D3DKMDT_VPPS_STRETCHED;
            else if (Path->ContentTransformation.ScalingSupport.AspectRatioCenteredMax)
                Path->ContentTransformation.Scaling =
                    D3DKMDT_VPPS_ASPECTRATIOCENTEREDMAX;
            else if (Path->ContentTransformation.ScalingSupport.Custom)
                Path->ContentTransformation.Scaling = D3DKMDT_VPPS_CUSTOM;
        }

        if (!DxgkpVidPnPathRotationIsPinned(Path))
        {
            UINT PanelOrientation = DxgkChildIntegratedDisplayOrientation(Adapter->IntegratedDisplayUids,
                                                                         Adapter->IntegratedDisplayOrientations,
                                                                         Adapter->IntegratedDisplayCount,
                                                                         Path->VidPnTargetId);

            Path->ContentTransformation.Rotation =
                DxgkChildSelectPanelRotation(Path->ContentTransformation.RotationSupport, PanelOrientation);
            if (Path->ContentTransformation.Rotation == D3DKMDT_VPPR_UNINITIALIZED)
                Path->ContentTransformation.Rotation = DxgkVidPnCoreSelectRotation(Path->ContentTransformation.RotationSupport);
        }
        ASSERT(DxgkpVidPnPathRotationIsPinned(Path));

    }

    return STATUS_SUCCESS;
}

static BOOLEAN
DxgkpPathSourceMatchesTarget(
    _In_ PDXGKP_VIDPN VidPn,
    _In_ CONST D3DKMDT_VIDPN_PRESENT_PATH *Path,
    _Out_ PBOOLEAN Match)
{
    PDXGKP_VIDPN_SOURCE_MODESET Sources;
    PDXGKP_VIDPN_TARGET_MODESET Targets;
    CONST D3DKMDT_VIDPN_SOURCE_MODE *Source = NULL;
    CONST D3DKMDT_VIDPN_TARGET_MODE *Target = NULL;
    ULONG Slot = DxgkVidPnTargetIndexFromId(VidPn, Path->VidPnTargetId);
    SIZE_T Index;
    UINT Width, Height;

    *Match = TRUE;
    if (Path->VidPnSourceId >= DXGKP_MAX_SOURCES ||
        (Sources = VidPn->SourceModeSets[Path->VidPnSourceId]) == NULL ||
        Slot == MAXULONG || (Targets = VidPn->TargetModeSets[Slot]) == NULL)
    {
        return FALSE;
    }
    for (Index = 0; Index < Sources->NumModes; Index++)
    {
        if (Sources->Modes[Index].Id == Sources->PinnedModeId)
            Source = &Sources->Modes[Index];
    }
    for (Index = 0; Index < Targets->NumModes; Index++)
    {
        if (Targets->Modes[Index].Id == Targets->PinnedModeId)
            Target = &Targets->Modes[Index];
    }
    if (Source == NULL || Target == NULL)
        return FALSE;
    DxgkpGetTargetModeDimensions(Target, &Width, &Height);
    *Match = (UINT)Source->Format.Graphics.PrimSurfSize.cx == Width &&
             (UINT)Source->Format.Graphics.PrimSurfSize.cy == Height;
    return TRUE;
}

static BOOLEAN
DxgkpPathScalingSupported(
    _In_ CONST D3DKMDT_VIDPN_PRESENT_PATH *Path,
    _In_ D3DKMDT_VIDPN_PRESENT_PATH_SCALING Scaling)
{
    switch (Scaling)
    {
        case D3DKMDT_VPPS_IDENTITY:
            return Path->ContentTransformation.ScalingSupport.Identity != 0;
        case D3DKMDT_VPPS_CENTERED:
            return Path->ContentTransformation.ScalingSupport.Centered != 0;
        case D3DKMDT_VPPS_STRETCHED:
            return Path->ContentTransformation.ScalingSupport.Stretched != 0;
        case D3DKMDT_VPPS_ASPECTRATIOCENTEREDMAX:
            return Path->ContentTransformation.ScalingSupport.AspectRatioCenteredMax != 0;
        case D3DKMDT_VPPS_CUSTOM:
            return Path->ContentTransformation.ScalingSupport.Custom != 0;
        default:
            return FALSE;
    }
}

static NTSTATUS
DxgkpPinPathScalingForPinnedModes(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _Inout_ PDXGKP_VIDPN VidPn)
{
    static CONST D3DKMDT_VIDPN_PRESENT_PATH_SCALING Order[] =
    {
        D3DKMDT_VPPS_ASPECTRATIOCENTEREDMAX,
        D3DKMDT_VPPS_STRETCHED,
        D3DKMDT_VPPS_ASPECTRATIOCENTEREDMAX,
        D3DKMDT_VPPS_CENTERED,
    };
    DXGKARG_ENUMVIDPNCOFUNCMODALITY EnumArgs;
    BOOLEAN Enumerate = FALSE, Match;
    SIZE_T Index, Choice;
    NTSTATUS Status = STATUS_SUCCESS;

    for (Index = 0; Index < VidPn->NumPaths; Index++)
    {
        D3DKMDT_VIDPN_PRESENT_PATH *Path = &VidPn->Paths[Index];

        if (!DxgkpPathSourceMatchesTarget(VidPn, Path, &Match))
            continue;
        if (Match)
        {
            if (Path->ContentTransformation.Scaling != D3DKMDT_VPPS_CUSTOM)
                Path->ContentTransformation.Scaling = D3DKMDT_VPPS_IDENTITY;
        }
        else if (Path->ContentTransformation.Scaling == D3DKMDT_VPPS_IDENTITY ||
                 !DxgkpVidPnPathScalingIsPinned(Path))
        {
            /* A driver that does not answer, or fails for several outputs, keeps the scalings it reported before */
            Path->ContentTransformation.Scaling = D3DKMDT_VPPS_UNPINNED;
            Enumerate = TRUE;
        }
    }
    if (!Enumerate)
        return STATUS_SUCCESS;

    RtlZeroMemory(&EnumArgs, sizeof(EnumArgs));
    EnumArgs.hConstrainingVidPn = (D3DKMDT_HVIDPN)VidPn;
    EnumArgs.EnumPivotType = D3DKMDT_EPT_NOPIVOT;
    if (!DxgkAcquireKmdCall(Adapter))
        return STATUS_DELETE_PENDING;
    Status = DXGK_CB(Adapter, DxgkDdiEnumVidPnCofuncModality)(Adapter->MiniportDeviceContext, &EnumArgs);
    DxgkReleaseKmdCall(Adapter);
    if (!NT_SUCCESS(Status) && (VidPn->NumPaths == 1 || Status == STATUS_DELETE_PENDING || Status == STATUS_DEVICE_REMOVED))
        return Status;

    for (Index = 0; Index < VidPn->NumPaths; Index++)
    {
        D3DKMDT_VIDPN_PRESENT_PATH *Path = &VidPn->Paths[Index];

        if (Path->ContentTransformation.Scaling != D3DKMDT_VPPS_UNPINNED)
            continue;
        for (Choice = 0; Choice < RTL_NUMBER_OF(Order); Choice++)
        {
            if (DxgkpPathScalingSupported(Path, Order[Choice]))
            {
                Path->ContentTransformation.Scaling = Order[Choice];
                break;
            }
        }
        if (Path->ContentTransformation.Scaling == D3DKMDT_VPPS_UNPINNED)
        {
            if (!DxgkpPathScalingSupported(Path, D3DKMDT_VPPS_IDENTITY))
                return STATUS_GRAPHICS_VIDPN_MODALITY_NOT_SUPPORTED;
            Path->ContentTransformation.Scaling = D3DKMDT_VPPS_IDENTITY;
        }
    }
    return STATUS_SUCCESS;
}

/*
 * Pins the timing of a path other than the desktop path.  A clone of the
 * desktop source takes a timing whose active size is the source's (no
 * scaling) when the output offers one; otherwise, and for a path on another
 * source, the monitor's preferred timing, else the first offered.  FALSE
 * when the output offers no timing at all.
 */
static BOOLEAN
DxgkpFirmwareTimingIsPreferred(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ PDXGKP_VIDPN VidPn,
    _In_ D3DDDI_VIDEO_PRESENT_TARGET_ID TargetId)
{
    UINT MonitorWidth, MonitorHeight;

    (VOID)DxgkVidPnQueryTargetMonitorPreferredSize(VidPn, TargetId, &MonitorWidth, &MonitorHeight);
    return DxgkPostDisplayCoreKeepsFirmwareTiming((UINT)Adapter->FirmwareTargetTiming.ActiveSize.cx,
                                                  (UINT)Adapter->FirmwareTargetTiming.ActiveSize.cy,
                                                  MonitorWidth, MonitorHeight);
}

static BOOLEAN
DxgkpPinExtraPathTargetMode(
    _Inout_ PDXGKP_VIDPN VidPn,
    _In_ D3DDDI_VIDEO_PRESENT_TARGET_ID TargetId,
    _In_ UINT CloneWidth,
    _In_ UINT CloneHeight,
    _In_opt_ CONST D3DKMDT_VIDEO_SIGNAL_INFO *Kept,
    _Out_ PUINT OutWidth,
    _Out_ PUINT OutHeight)
{
    PDXGKP_VIDPN_TARGET_MODESET Set;
    SIZE_T Index, Pick = (SIZE_T)-1, Preferred = (SIZE_T)-1;
    ULONG Slot = DxgkVidPnTargetIndexFromId(VidPn, TargetId);

    *OutWidth = 0;
    *OutHeight = 0;
    if (Slot == MAXULONG || (Set = VidPn->TargetModeSets[Slot]) == NULL || Set->NumModes == 0)
        return FALSE;
    for (Index = 0; Index < Set->NumModes; Index++)
    {
        if (Preferred == (SIZE_T)-1 && Set->Modes[Index].Preference == D3DKMDT_MP_PREFERRED)
            Preferred = Index;
    }
    if ((Kept == NULL || !DxgkpFindTargetModeOfSize(Set, Kept->ActiveSize.cx, Kept->ActiveSize.cy, Kept, &Pick)) &&
        (CloneWidth == 0 || !DxgkpFindTargetModeOfSize(Set, CloneWidth, CloneHeight, NULL, &Pick)))
    {
        Pick = Preferred;
    }
    if (Pick == (SIZE_T)-1)
    {
        CONST D3DKMDT_VIDEO_SIGNAL_INFO *Monitor = DxgkVidPnQueryTargetMonitorPreferredTiming(VidPn, TargetId);

        Pick = 0;
        if (Monitor == NULL ||
            !DxgkpFindTargetModeOfSize(Set, Monitor->ActiveSize.cx, Monitor->ActiveSize.cy, Monitor, &Pick))
        {
            DxgkpFindDefaultTargetMode(Set, &Pick);
        }
    }
    Set->PinnedModeId = Set->Modes[Pick].Id;
    DxgkpGetTargetModeDimensions(&Set->Modes[Pick], OutWidth, OutHeight);
    return TRUE;
}

/* A further source shows its output's raster when its set offers it; a mode
 * already pinned stays, otherwise the first offered is taken. */
static VOID
DxgkpPinExtraSourceMode(
    _Inout_ PDXGKP_VIDPN VidPn,
    _In_ D3DDDI_VIDEO_PRESENT_SOURCE_ID SourceId,
    _In_ UINT Width,
    _In_ UINT Height)
{
    PDXGKP_VIDPN_SOURCE_MODESET Set;
    SIZE_T Index;
    ULONG PinnedFormatRank = MAXULONG;

    if (SourceId >= DXGKP_MAX_SOURCES || (Set = VidPn->SourceModeSets[SourceId]) == NULL ||
        Set->NumModes == 0)
    {
        return;
    }
    for (Index = 0; Index < Set->NumModes; Index++)
    {
        ULONG FormatRank;

        if ((UINT)Set->Modes[Index].Format.Graphics.PrimSurfSize.cx != Width ||
            (UINT)Set->Modes[Index].Format.Graphics.PrimSurfSize.cy != Height)
        {
            continue;
        }
        FormatRank = DxgkVidPnCoreSourceFormatRank((ULONG)Set->Modes[Index].Format.Graphics.PixelFormat);
        if (FormatRank < PinnedFormatRank)
        {
            PinnedFormatRank = FormatRank;
            Set->PinnedModeId = Set->Modes[Index].Id;
        }
    }
    if (PinnedFormatRank != MAXULONG)
        return;
    for (Index = 0; Index < Set->NumModes; Index++)
    {
        if (Set->Modes[Index].Id == Set->PinnedModeId)
            return;
    }
    Set->PinnedModeId = Set->Modes[0].Id;
}

static BOOLEAN
DxgkpOutputLacksTimings(
    _In_ PDXGKP_VIDPN VidPn)
{
    SIZE_T Index;

    for (Index = 0; Index < VidPn->NumPaths; Index++)
    {
        ULONG Slot = DxgkVidPnTargetIndexFromId(VidPn, VidPn->Paths[Index].VidPnTargetId);

        if (Slot != MAXULONG && VidPn->TargetModeSets[Slot] != NULL && VidPn->TargetModeSets[Slot]->NumModes == 0)
            return TRUE;
    }
    return FALSE;
}

static BOOLEAN
DxgkpSourceIsPinned(
    _In_ PDXGKP_VIDPN VidPn,
    _In_ D3DDDI_VIDEO_PRESENT_SOURCE_ID SourceId)
{
    PDXGKP_VIDPN_SOURCE_MODESET Set = SourceId < DXGKP_MAX_SOURCES ? VidPn->SourceModeSets[SourceId] : NULL;
    SIZE_T Index;

    for (Index = 0; Set != NULL && Index < Set->NumModes; Index++)
    {
        if (Set->Modes[Index].Id == Set->PinnedModeId)
            return TRUE;
    }
    return FALSE;
}

/* The largest listed source mode that fits the path's monitor, or 1024x768 for a monitor that names no size;
 * the smallest one when none fits */
static BOOLEAN
DxgkpPinSourceForMonitor(
    _Inout_ PDXGKP_VIDPN VidPn,
    _In_ CONST D3DKMDT_VIDPN_PRESENT_PATH *Path)
{
    PDXGKP_VIDPN_SOURCE_MODESET Set = Path->VidPnSourceId < DXGKP_MAX_SOURCES ? VidPn->SourceModeSets[Path->VidPnSourceId] : NULL;
    ULONG BestRank = MAXULONG;
    ULONGLONG BestArea = 0;
    BOOLEAN BestFits = FALSE;
    SIZE_T Index, Pick = (SIZE_T)-1;
    UINT Width, Height;

    if (Set == NULL || Set->NumModes == 0 || DxgkpSourceIsPinned(VidPn, Path->VidPnSourceId))
        return FALSE;
    if (!DxgkVidPnQueryTargetMonitorPreferredSize(VidPn, Path->VidPnTargetId, &Width, &Height))
    {
        Width = 1024;
        Height = 768;
    }
    for (Index = 0; Index < Set->NumModes; Index++)
    {
        UINT ModeWidth = (UINT)Set->Modes[Index].Format.Graphics.PrimSurfSize.cx;
        UINT ModeHeight = (UINT)Set->Modes[Index].Format.Graphics.PrimSurfSize.cy;
        ULONGLONG Area = (ULONGLONG)ModeWidth * ModeHeight;
        ULONG Rank = DxgkVidPnCoreSourceFormatRank((ULONG)Set->Modes[Index].Format.Graphics.PixelFormat);

        BOOLEAN Fits = ModeWidth <= Width && ModeHeight <= Height;

        if (Pick != (SIZE_T)-1)
        {
            if (BestFits != Fits)
            {
                if (BestFits)
                    continue;
            }
            else if (Area != BestArea)
            {
                if ((Area > BestArea) != Fits)
                    continue;
            }
            else if (Rank >= BestRank)
            {
                continue;
            }
        }
        BestFits = Fits;
        BestArea = Area;
        BestRank = Rank;
        Pick = Index;
    }
    ASSERT(Pick < Set->NumModes);
    Set->PinnedModeId = Set->Modes[Pick].Id;
    return TRUE;
}

/*
 * A driver may time an output only once its source mode, scaling and rotation
 * are pinned (nvlddmkm answers an unpinned path with source modes alone).
 * Pin them for every output without a timing and ask again.
 */
static NTSTATUS
DxgkpEnumeratePinnedSources(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _Inout_ PDXGKP_VIDPN VidPn)
{
    DXGKARG_ENUMVIDPNCOFUNCMODALITY EnumArgs;
    ULONG PinnedSources = 0;
    SIZE_T Index, Pivot = (SIZE_T)-1;
    NTSTATUS Status;

    PAGED_CODE();
    C_ASSERT(DXGKP_MAX_SOURCES <= 32);
    Status = DxgkpPinSupportedPathTransformations(Adapter, VidPn);
    if (!NT_SUCCESS(Status))
        return Status;
    for (Index = 0; Index < VidPn->NumPaths; Index++)
    {
        CONST D3DKMDT_VIDPN_PRESENT_PATH *Path = &VidPn->Paths[Index];
        ULONG Slot = DxgkVidPnTargetIndexFromId(VidPn, Path->VidPnTargetId);

        if (Slot == MAXULONG || VidPn->TargetModeSets[Slot] == NULL || VidPn->TargetModeSets[Slot]->NumModes != 0)
            continue;
        if (DxgkpPinSourceForMonitor(VidPn, Path))
            PinnedSources |= 1UL << Path->VidPnSourceId;
        if (Pivot == (SIZE_T)-1 && DxgkpSourceIsPinned(VidPn, Path->VidPnSourceId))
            Pivot = Index;
    }
    if (Pivot == (SIZE_T)-1)
        return STATUS_SUCCESS;

    RtlZeroMemory(&EnumArgs, sizeof(EnumArgs));
    EnumArgs.hConstrainingVidPn = (D3DKMDT_HVIDPN)VidPn;
    EnumArgs.EnumPivotType = D3DKMDT_EPT_VIDPNSOURCE;
    EnumArgs.EnumPivot.VidPnSourceId = VidPn->Paths[Pivot].VidPnSourceId;
    EnumArgs.EnumPivot.VidPnTargetId = VidPn->Paths[Pivot].VidPnTargetId;
    if (!DxgkAcquireKmdCall(Adapter))
        return STATUS_DELETE_PENDING;
    Status = DXGK_CB(Adapter, DxgkDdiEnumVidPnCofuncModality)(Adapter->MiniportDeviceContext, &EnumArgs);
    DxgkReleaseKmdCall(Adapter);

    /* A source mode that brought its output no timing is no decision to keep */
    for (Index = 0; Index < VidPn->NumPaths; Index++)
    {
        D3DDDI_VIDEO_PRESENT_SOURCE_ID SourceId = VidPn->Paths[Index].VidPnSourceId;
        ULONG Slot = DxgkVidPnTargetIndexFromId(VidPn, VidPn->Paths[Index].VidPnTargetId);

        if (SourceId < DXGKP_MAX_SOURCES && (PinnedSources & (1UL << SourceId)) != 0 && VidPn->SourceModeSets[SourceId] != NULL &&
            (Slot == MAXULONG || VidPn->TargetModeSets[Slot] == NULL || VidPn->TargetModeSets[Slot]->NumModes == 0))
        {
            VidPn->SourceModeSets[SourceId]->PinnedModeId = (UINT)-1;
        }
    }
    if (!NT_SUCCESS(Status))
        DXGKRNL_WARN("DxgkpEnumeratePinnedSources: %Iu paths failed 0x%08lX\n", VidPn->NumPaths, Status);
    return Status;
}

/* A driver may list nothing for several outputs at once: each output left without a timing is enumerated as the only path */
static NTSTATUS
DxgkpEnumerateOutputsAlone(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _Inout_ PDXGKP_VIDPN VidPn,
    _In_ SIZE_T PathCount)
{
    SIZE_T Index, Mode, Other;

    PAGED_CODE();
    ASSERT(VidPn->NumPaths > 1);
    ASSERT(VidPn->NumPaths <= DXGKP_MAX_PATHS);
    ASSERT(PathCount <= VidPn->NumPaths);

    for (Index = 0; Index < PathCount; Index++)
    {
        D3DKMDT_VIDPN_PRESENT_PATH *Path = &VidPn->Paths[Index];
        ULONG Slot = DxgkVidPnTargetIndexFromId(VidPn, Path->VidPnTargetId);
        DXGKARG_ENUMVIDPNCOFUNCMODALITY EnumArgs;
        PDXGKP_VIDPN_SOURCE_MODESET Sources;
        PDXGKP_VIDPN_TARGET_MODESET Targets;
        PDXGKP_VIDPN Single = NULL;
        BOOLEAN SourcePinned = FALSE;
        NTSTATUS Status;

        if (Slot == MAXULONG || VidPn->TargetModeSets[Slot] == NULL ||
            VidPn->TargetModeSets[Slot]->NumModes != 0 ||
            Path->VidPnSourceId >= DXGKP_MAX_SOURCES ||
            VidPn->SourceModeSets[Path->VidPnSourceId] == NULL)
        {
            continue;
        }
        Status = DxgkVidPnClone((D3DKMDT_HVIDPN)VidPn, (D3DKMDT_HVIDPN *)&Single);
        if (!NT_SUCCESS(Status))
            return Status;
        Single->Paths[0] = *Path;
        Single->NumPaths = 1;
        /* A rotation the driver never reported for this path was not chosen from its answer */
        if (!Path->ContentTransformation.RotationSupport.Identity && !Path->ContentTransformation.RotationSupport.Rotate90 &&
            !Path->ContentTransformation.RotationSupport.Rotate180 && !Path->ContentTransformation.RotationSupport.Rotate270)
        {
            Single->Paths[0].ContentTransformation.Rotation = D3DKMDT_VPPR_UNPINNED;
        }
        Sources = Single->SourceModeSets[Path->VidPnSourceId];
        Targets = Single->TargetModeSets[Slot];
        Targets->PinnedModeId = (UINT)-1;
        Targets->NextModeId = 0;
        for (Mode = 0; Mode < Sources->NumModes; Mode++)
            SourcePinned |= Sources->Modes[Mode].Id == Sources->PinnedModeId;

        RtlZeroMemory(&EnumArgs, sizeof(EnumArgs));
        EnumArgs.hConstrainingVidPn = (D3DKMDT_HVIDPN)Single;
        EnumArgs.EnumPivotType = D3DKMDT_EPT_NOPIVOT;
        if (SourcePinned && DxgkpVidPnPathScalingIsPinned(&Single->Paths[0]) &&
            DxgkpVidPnPathRotationIsPinned(&Single->Paths[0]))
        {
            EnumArgs.EnumPivotType = D3DKMDT_EPT_VIDPNSOURCE;
            EnumArgs.EnumPivot.VidPnSourceId = Path->VidPnSourceId;
            EnumArgs.EnumPivot.VidPnTargetId = Path->VidPnTargetId;
        }
        if (!DxgkAcquireKmdCall(Adapter))
        {
            DxgkVidPnDestroy((D3DKMDT_HVIDPN)Single);
            return STATUS_DELETE_PENDING;
        }
        Status = DXGK_CB(Adapter, DxgkDdiEnumVidPnCofuncModality)(Adapter->MiniportDeviceContext, &EnumArgs);
        DxgkReleaseKmdCall(Adapter);
        if (NT_SUCCESS(Status) && DxgkpOutputLacksTimings(Single))
            Status = DxgkpEnumeratePinnedSources(Adapter, Single);
        if (NT_SUCCESS(Status))
            Status = DxgkpPinSupportedPathTransformations(Adapter, Single);
        Sources = Single->SourceModeSets[Path->VidPnSourceId];
        Targets = Single->TargetModeSets[Slot];
        if (NT_SUCCESS(Status) && (Sources == NULL || Targets == NULL || Targets->NumModes == 0))
            Status = STATUS_GRAPHICS_VIDPN_MODALITY_NOT_SUPPORTED;
        if (!NT_SUCCESS(Status))
        {
            DXGKRNL_WARN("DxgkpEnumerateOutputsAlone: output %u offers no timing on its own (0x%08lX)\n",
                         Path->VidPnTargetId, Status);
            DxgkVidPnDestroy((D3DKMDT_HVIDPN)Single);
            return Status;
        }

        ASSERT(Single->NumPaths == 1);
        ASSERT(Targets->NumModes <= DXGKP_MAX_MODES);
        Path->ContentTransformation = Single->Paths[0].ContentTransformation;
        RtlCopyMemory(VidPn->TargetModeSets[Slot]->Modes, Targets->Modes, Targets->NumModes * sizeof(Targets->Modes[0]));
        VidPn->TargetModeSets[Slot]->NumModes = Targets->NumModes;
        VidPn->TargetModeSets[Slot]->PinnedModeId = (UINT)-1;
        VidPn->TargetModeSets[Slot]->NextModeId = Targets->NextModeId;
        /* A clone shows the source as an earlier path left it */
        for (Other = 0; Other < Index; Other++)
        {
            if (VidPn->Paths[Other].VidPnSourceId == Path->VidPnSourceId)
                break;
        }
        if (Other == Index && !SourcePinned)
        {
            PDXGKP_VIDPN_SOURCE_MODESET Set = VidPn->SourceModeSets[Path->VidPnSourceId];

            ASSERT(Sources->NumModes <= DXGKP_MAX_SOURCE_MODES);
            RtlCopyMemory(Set->Modes, Sources->Modes, Sources->NumModes * sizeof(Sources->Modes[0]));
            Set->NumModes = Sources->NumModes;
            Set->PinnedModeId = Sources->PinnedModeId;
            Set->NextModeId = Sources->NextModeId;
        }
        DXGKRNL_WARN("DxgkpEnumerateOutputsAlone: output %u lists %Iu timings on its own\n",
                     Path->VidPnTargetId, Targets->NumModes);
        DxgkVidPnDestroy((D3DKMDT_HVIDPN)Single);
    }
    return STATUS_SUCCESS;
}

static VOID
DxgkpSnapshotCommittedDisplayState(
    _In_opt_ PDXGKRNL_ADAPTER Adapter,
    _Out_opt_ PULONG CommittedWidth,
    _Out_opt_ PULONG CommittedHeight,
    _Out_opt_ PBOOLEAN VidPnCommitted)
{
    if (CommittedWidth != NULL)
        *CommittedWidth = 0;
    if (CommittedHeight != NULL)
        *CommittedHeight = 0;
    if (VidPnCommitted != NULL)
        *VidPnCommitted = FALSE;
    if (Adapter == NULL)
        return;
    (VOID)KeWaitForSingleObject(&Adapter->VidPnMutex, Executive, KernelMode, FALSE, NULL);
    if (CommittedWidth != NULL)
        *CommittedWidth = Adapter->CommittedWidth;
    if (CommittedHeight != NULL)
        *CommittedHeight = Adapter->CommittedHeight;
    if (VidPnCommitted != NULL)
        *VidPnCommitted = Adapter->VidPnCommitted;
    KeReleaseMutex(&Adapter->VidPnMutex, FALSE);
}

/* ========================================================================
 * DxgkDisplayCommitVidPn
 *
 * Calls the full WDDM mode-set sequence on the miniport:
 *   1. IsSupportedVidPn (optional, to validate)
 *   2. EnumVidPnCofuncModality (lets miniport prune/populate modes)
 *   3. Pin source and target modes for 1024x768
 *   4. SetTimingsFromVidPn for WDDM 2.3+, otherwise CommitVidPn
 *   5. SetVidPnSourceVisibility (make the display visible)
 *
 * IRQL: PASSIVE_LEVEL
 * ====================================================================== */
/*
 * Ask the miniport whether it can realize this VidPN as it stands.
 *
 * Split out because the question is worth asking twice: once on the VidPN
 * dxgkrnl built, and again once the driver has made it cofunctional and the
 * modes are pinned from the driver's own sets.  A "no" is not a failure
 * status -- it is an answer -- so it is returned separately from Status.
 */
static NTSTATUS
DxgkpAskMiniportIsVidPnSupported(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ PDXGKP_VIDPN VidPn,
    _Out_ PBOOLEAN Supported)
{
    DXGKARG_ISSUPPORTEDVIDPN IsSupportedArgs;
    NTSTATUS Status = STATUS_UNSUCCESSFUL;

    *Supported = FALSE;
    RtlZeroMemory(&IsSupportedArgs, sizeof(IsSupportedArgs));
    IsSupportedArgs.hDesiredVidPn = (D3DKMDT_HVIDPN)VidPn;
    IsSupportedArgs.IsVidPnSupported = FALSE;

    if (!DxgkAcquireKmdCall(Adapter))
        return STATUS_DELETE_PENDING;
    DXGKRNL_TRACE("DxgkpCommitVidPnToMiniport: calling DxgkDdiIsSupportedVidPn\n");
    Status = DXGK_CB(Adapter, DxgkDdiIsSupportedVidPn)(Adapter->MiniportDeviceContext, &IsSupportedArgs);
    DxgkReleaseKmdCall(Adapter);
    DXGKRNL_TRACE("DxgkpCommitVidPnToMiniport: IsSupportedVidPn returned 0x%08lX, "
                  "supported=%d\n", Status, IsSupportedArgs.IsVidPnSupported);
    if (!NT_SUCCESS(Status))
    {
        DXGKRNL_WARN("DxgkpCommitVidPnToMiniport: IsSupportedVidPn failed 0x%08lX\n", Status);
        return Status;
    }
    *Supported = IsSupportedArgs.IsVidPnSupported != 0;
    return STATUS_SUCCESS;
}

/* A disconnected full adapter still owns the desktop source used by GDI,
 * windowed rendering and remote desktop. This mode has no target timings and
 * must never be submitted as a fabricated connected path to the miniport. */
static NTSTATUS
DxgkpPrepareHeadlessDesktop(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _Inout_ PDXGKP_VIDPN VidPn,
    _Out_ PDXGKP_DISPLAY_COMMIT_RESULT Result)
{
    PDXGKP_VIDPN_SOURCE_MODESET Sources;
    ULONG Width, Height;
    SIZE_T Index;

    DxgkPostDisplayCoreHeadlessSize(Adapter->CommittedWidth,
                                    Adapter->CommittedHeight,
                                    Adapter->PostDisplayWidth,
                                    Adapter->PostDisplayHeight,
                                    Adapter->InheritedDesktopWidth,
                                    Adapter->InheritedDesktopHeight,
                                    &Width,
                                    &Height);
    if (!DxgkVidPnEnsurePinnedSourceMode(VidPn, 0, Width, Height))
        return STATUS_GRAPHICS_VIDPN_MODALITY_NOT_SUPPORTED;
    Sources = VidPn->SourceModeSets[0];
    for (Index = 0; Index < Sources->NumModes; ++Index)
    {
        const D3DKMDT_VIDPN_SOURCE_MODE *Mode = &Sources->Modes[Index];

        if (Mode->Id != Sources->PinnedModeId)
            continue;
        Width = Mode->Format.Graphics.PrimSurfSize.cx;
        Height = Mode->Format.Graphics.PrimSurfSize.cy;
        if (Mode->Type != D3DKMDT_RMT_GRAPHICS || !Width || !Height ||
            Width > MAXLONG / sizeof(ULONG) || Height > MAXULONG / (Width * sizeof(ULONG)))
        {
            return STATUS_GRAPHICS_VIDPN_MODALITY_NOT_SUPPORTED;
        }
        Result->CommittedWidth = Width;
        Result->CommittedHeight = Height;
        Result->VidPnCommitted = FALSE;
        Result->HeadlessDesktop = TRUE;
        return STATUS_SUCCESS;
    }
    return STATUS_GRAPHICS_VIDPN_MODALITY_NOT_SUPPORTED;
}


/*
 * DxgkpSelectTimingWireFormat
 *
 * Chooses the single wire-format bit SetTimingsFromVidPn sends.  In a target
 * mode the five fields list every encoding and depth the target supports; in
 * DXGK_SET_TIMING_PATH_INFO exactly one bit is set, and it has to be one the
 * pinned mode offers -- a mode that is only valid at 10 bpc cannot be driven
 * at 8.
 *
 * For SDR (G22_P709) RGB is preferred, then YCbCr 4:4:4, 4:2:2, 4:2:0 and
 * intensity.  Within an encoding 8 bpc comes first, being what this path has
 * always sent, then the higher depths, then 6 bpc.  An HDR output takes
 * DxgkpSelectHdrWireFormat instead.
 *
 * A mode that lists no formats -- a driver below WDDM 2.2 leaves the field
 * zero -- keeps RGB at 8 bpc.
 */
/* The wire formats the target's pinned mode lists, preference cleared. */
static D3DKMDT_WIRE_FORMAT_AND_PREFERENCE
DxgkpPinnedWireFormats(
    _In_ PDXGKP_VIDPN VidPn,
    _In_ D3DDDI_VIDEO_PRESENT_TARGET_ID TargetId)
{
    D3DKMDT_WIRE_FORMAT_AND_PREFERENCE Supported;
    PDXGKP_VIDPN_TARGET_MODESET TargetSet = NULL;
    ULONG TargetIndex;
    SIZE_T i;

    Supported.Value = 0;
    TargetIndex = DxgkVidPnTargetIndexFromId(VidPn, TargetId);
    if (TargetIndex != MAXULONG)
        TargetSet = VidPn->TargetModeSets[TargetIndex];
    if (TargetSet != NULL && TargetSet->PinnedModeId != (UINT)-1)
    {
        for (i = 0; i < TargetSet->NumModes; i++)
        {
            if (TargetSet->Modes[i].Id == TargetSet->PinnedModeId)
            {
                Supported = TargetSet->Modes[i].WireFormatAndPreference;
                break;
            }
        }
    }
    Supported.Preference = 0;
    return Supported;
}

static D3DKMDT_WIRE_FORMAT_AND_PREFERENCE
DxgkpSelectTimingWireFormat(
    _In_ PDXGKP_VIDPN VidPn,
    _In_ D3DDDI_VIDEO_PRESENT_TARGET_ID TargetId)
{
    static CONST UINT DepthOrder[] =
    {
        D3DKMDT_BITS_PER_COMPONENT_08, D3DKMDT_BITS_PER_COMPONENT_10,
        D3DKMDT_BITS_PER_COMPONENT_12, D3DKMDT_BITS_PER_COMPONENT_14,
        D3DKMDT_BITS_PER_COMPONENT_16, D3DKMDT_BITS_PER_COMPONENT_06
    };
    D3DKMDT_WIRE_FORMAT_AND_PREFERENCE Supported;
    D3DKMDT_WIRE_FORMAT_AND_PREFERENCE Selected;
    UINT Encoding, Depth;

    Selected.Value = 0;
    Supported = DxgkpPinnedWireFormats(VidPn, TargetId);

    for (Encoding = 0; Encoding < 5; Encoding++)
    {
        UINT Mask = Encoding == 0 ? Supported.Rgb :
                    Encoding == 1 ? Supported.YCbCr444 :
                    Encoding == 2 ? Supported.YCbCr422 :
                    Encoding == 3 ? Supported.YCbCr420 :
                                    Supported.Intensity;

        for (Depth = 0; Depth < RTL_NUMBER_OF(DepthOrder); Depth++)
        {
            if ((Mask & DepthOrder[Depth]) == 0)
                continue;
            switch (Encoding)
            {
                case 0: Selected.Rgb       = DepthOrder[Depth]; break;
                case 1: Selected.YCbCr444  = DepthOrder[Depth]; break;
                case 2: Selected.YCbCr422  = DepthOrder[Depth]; break;
                case 3: Selected.YCbCr420  = DepthOrder[Depth]; break;
                default: Selected.Intensity = DepthOrder[Depth]; break;
            }
            return Selected;
        }
    }

    Selected.Rgb = D3DKMDT_BITS_PER_COMPONENT_08;
    return Selected;
}

/*
 * Target colorimetry (DxgkDdiSetTargetAdjustedColorimetry2).
 *
 * The OS reports the colorimetry it selected for a target whenever it
 * changes.  It comes from the monitor's EDID: the chromaticity of the
 * primaries and white point (bytes 25-34, already the 10-bit encoding the
 * DDI uses) and, when a CTA-861 HDR static metadata block is present, the
 * luminance range in 1/10000 nit.  An EDID without usable chromaticity gets
 * Rec.709 primaries and a D65 white point -- the standard SDR values the OS
 * reverts to.  Capability fields are zero in a report, as the contract says.
 */

/* 10000 * 2^(i/32), for the CTA-861 luminance code 50 * 2^(CV/32) nits. */
static CONST ULONG DxgkpCta2PowTable[32] = { 10000, 10219, 10443, 10671, 10905, 11144, 11388, 11637, 11892, 12152, 12419, 12691, 12968, 13252, 13543, 13839, 14142, 14452, 14768, 15092, 15422, 15760, 16105, 16458, 16818, 17186, 17563, 17947, 18340, 18742, 19152, 19571 };

/* A CTA-861 luminance code value, in 1/10000 nit. */
static ULONG
DxgkpCtaLuminance(_In_ UCHAR CodeValue)
{
    return (ULONG)(50ULL * DxgkpCta2PowTable[CodeValue & 31] << (CodeValue >> 5));
}

/* A CTA-861 data block with an extended tag (tag code 7), if any: Block
 * points at the extended tag code, Length counts it and the payload. */
static BOOLEAN
DxgkpFindCtaExtendedBlock(
    _In_reads_(Count) UCHAR (*Extensions)[128],
    _In_ UCHAR Count,
    _In_ UCHAR ExtendedTag,
    _Out_ CONST UCHAR **Block,
    _Out_ UCHAR *Length)
{
    UCHAR Index;

    for (Index = 0; Index < Count; Index++)
    {
        CONST UCHAR *Ext = Extensions[Index];
        ULONG Offset;
        ULONG End;

        if (Ext[0] != 0x02)             /* CTA-861 extension */
            continue;
        End = Ext[2];                   /* start of detailed timings */
        if (End < 4 || End > 127)
            End = 127;
        for (Offset = 4; Offset < End;)
        {
            UCHAR Tag = Ext[Offset] >> 5;
            UCHAR Len = Ext[Offset] & 0x1F;

            if (Offset + 1 + Len > End)
                break;
            if (Tag == 7 && Len >= 2 && Ext[Offset + 1] == ExtendedTag)
            {
                *Block = &Ext[Offset + 1];  /* extended tag code first */
                *Length = Len;
                return TRUE;
            }
            Offset += 1 + Len;
        }
    }
    return FALSE;
}

/* The HDR static metadata data block (CTA extended tag 6), if any. */
static BOOLEAN
DxgkpFindHdrStaticMetadata(
    _In_reads_(Count) UCHAR (*Extensions)[128],
    _In_ UCHAR Count,
    _Out_ CONST UCHAR **Block,
    _Out_ UCHAR *Length)
{
    return DxgkpFindCtaExtendedBlock(Extensions, Count, 6, Block, Length) && *Length >= 3;
}

static VOID
DxgkpEdidColorimetry(
    _In_reads_bytes_(128) CONST UCHAR *Edid,
    _In_reads_(ExtensionCount) UCHAR (*Extensions)[128],
    _In_ UCHAR ExtensionCount,
    _Out_ DXGK_COLORIMETRY *Colorimetry)
{
    CONST UCHAR *Hdr;
    UCHAR HdrLength;
    LONG Rx, Ry, Gx, Gy, Bx, By, Wx, Wy;

    RtlZeroMemory(Colorimetry, sizeof(*Colorimetry));

    Rx = (Edid[27] << 2) | ((Edid[25] >> 6) & 3);
    Ry = (Edid[28] << 2) | ((Edid[25] >> 4) & 3);
    Gx = (Edid[29] << 2) | ((Edid[25] >> 2) & 3);
    Gy = (Edid[30] << 2) | (Edid[25] & 3);
    Bx = (Edid[31] << 2) | ((Edid[26] >> 6) & 3);
    By = (Edid[32] << 2) | ((Edid[26] >> 4) & 3);
    Wx = (Edid[33] << 2) | ((Edid[26] >> 2) & 3);
    Wy = (Edid[34] << 2) | (Edid[26] & 3);
    if (Rx == 0 || Ry == 0 || Gx == 0 || Gy == 0 ||
        Bx == 0 || By == 0 || Wx == 0 || Wy == 0)
    {
        /* Rec.709 primaries, D65 white, in 1/1024. */
        Rx = 655; Ry = 338; Gx = 307; Gy = 614;
        Bx = 154; By = 61;  Wx = 320; Wy = 337;
    }
    Colorimetry->RedPoint.cx = Rx;   Colorimetry->RedPoint.cy = Ry;
    Colorimetry->GreenPoint.cx = Gx; Colorimetry->GreenPoint.cy = Gy;
    Colorimetry->BluePoint.cx = Bx;  Colorimetry->BluePoint.cy = By;
    Colorimetry->WhitePoint.cx = Wx; Colorimetry->WhitePoint.cy = Wy;

    /* Block: [ext tag][EOTFs][descriptors][max][max frame-average][min]. */
    if (DxgkpFindHdrStaticMetadata(Extensions, ExtensionCount, &Hdr, &HdrLength) &&
        HdrLength >= 4 && Hdr[3] != 0)
    {
        Colorimetry->MaxLuminance = DxgkpCtaLuminance(Hdr[3]);
        Colorimetry->MaxFullFrameLuminance =
            HdrLength >= 5 && Hdr[4] != 0 ? DxgkpCtaLuminance(Hdr[4]) : Colorimetry->MaxLuminance;
        if (HdrLength >= 6)
        {
            /* Min = Max * (CV / 255)^2 / 100 */
            Colorimetry->MinLuminance =
                (ULONG)((ULONGLONG)Colorimetry->MaxLuminance * Hdr[5] * Hdr[5] / (255ULL * 255ULL * 100ULL));
        }
    }
}

/* Tells the driver the colorimetry of the monitor on a target, if changed. */
static VOID
DxgkpReportTargetColorimetry(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ D3DDDI_VIDEO_PRESENT_TARGET_ID TargetId)
{
    PDXGKDDI_SETTARGETADJUSTEDCOLORIMETRY2 Report2;
    PDXGKDDI_SETTARGETADJUSTEDCOLORIMETRY Report1;
    UCHAR Edid[128];
    UCHAR Extensions[DXGKP_EDID_MAX_EXTENSIONS][128];
    UCHAR ExtensionCount = 0;
    BOOLEAN HaveEdid = FALSE;
    DXGK_COLORIMETRY Colorimetry;
    PLIST_ENTRY Entry;
    KIRQL OldIrql;
    NTSTATUS Status = STATUS_SUCCESS;

    if (Adapter->MiniportContext == NULL || Adapter->MiniportContext->UseDodLayout)
        return;
    Report2 = DXGK_CB_FULL(Adapter, DxgkDdiSetTargetAdjustedColorimetry2);
    Report1 = DXGK_CB_FULL(Adapter, DxgkDdiSetTargetAdjustedColorimetry);
    if (Report2 == NULL && Report1 == NULL)
        return;

    KeAcquireSpinLock(&Adapter->ChildListLock, &OldIrql);
    for (Entry = Adapter->ChildListHead.Flink; Entry != &Adapter->ChildListHead; Entry = Entry->Flink)
    {
        PDXGK_CHILD_PDO_EXTENSION Child = CONTAINING_RECORD(Entry, DXGK_CHILD_PDO_EXTENSION, ListEntry);

        if (Child->Present && Child->Descriptor.ChildUid == TargetId && Child->EdidValid)
        {
            RtlCopyMemory(Edid, Child->Edid, sizeof(Edid));
            ExtensionCount = Child->EdidExtensionCount;
            RtlCopyMemory(Extensions, Child->EdidExtensions, sizeof(Extensions));
            HaveEdid = TRUE;
            break;
        }
    }
    KeReleaseSpinLock(&Adapter->ChildListLock, OldIrql);

    if (HaveEdid)
    {
        DxgkpEdidColorimetry(Edid, Extensions, ExtensionCount, &Colorimetry);
    }
    else
    {
        RtlZeroMemory(Edid, sizeof(Edid));
        DxgkpEdidColorimetry(Edid, Extensions, 0, &Colorimetry);
    }

    if (Adapter->ReportedColorimetryValid &&
        Adapter->ReportedColorimetryTarget == TargetId &&
        RtlCompareMemory(&Adapter->ReportedColorimetry, &Colorimetry, sizeof(Colorimetry)) == sizeof(Colorimetry))
    {
        return;
    }

    if (!DxgkAcquireKmdCall(Adapter))
        return;
    _SEH2_TRY
    {
        if (Report2 != NULL)
        {
            DXGKARG_SETTARGETADJUSTEDCOLORIMETRY2 Args;

            RtlZeroMemory(&Args, sizeof(Args));
            Args.TargetId = TargetId;
            Args.AdjustedColorimetry = Colorimetry;
            Args.SdrWhiteLevel = 0;     /* default 80 nits; outputs are SDR */
            Status = Report2(Adapter->MiniportDeviceContext, &Args);
        }
        else
        {
            Status = Report1(Adapter->MiniportDeviceContext, TargetId, Colorimetry);
        }
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    DxgkReleaseKmdCall(Adapter);

    /* Per the contract this should never fail; when it does the driver keeps
     * standard SDR values, and the next change reports again. */
    if (!NT_SUCCESS(Status))
    {
        DXGKRNL_WARN("SetTargetAdjustedColorimetry refused 0x%08lX for target %u\n", Status, TargetId);
        Adapter->ReportedColorimetryValid = FALSE;
        return;
    }
    Adapter->ReportedColorimetry = Colorimetry;
    Adapter->ReportedColorimetryTarget = TargetId;
    Adapter->ReportedColorimetryValid = TRUE;
}

/*
 * Advanced colour (HDR) output.
 *
 * A target is driven in HDR -- the HDR10 signal: SMPTE ST 2084 transfer,
 * BT.2020 primaries, at least 10 bits per component -- when the user asked
 * for it and everything on the way can carry it:
 *
 *   - the miniport takes timings through DxgkDdiSetTimingsFromVidPn, whose
 *     path records carry the output wire colour space, and flips through
 *     DxgkDdiSetVidPnSourceAddressWithMultiPlaneOverlay3, whose planes carry
 *     their colour space and SDR white level and whose flips carry HDR
 *     metadata -- what an HDR output needs to show SDR content correctly;
 *   - the monitor's EDID lists ST 2084 among the EOTFs of its CTA-861 HDR
 *     static metadata block;
 *   - the pinned target mode offers a wire format of 10 bits or more.
 *
 * The desktop stays SDR content (sRGB, G22_P709): on an HDR output each flip
 * says so, and the driver maps sRGB white to the SDR white level (the
 * default 80 nits).
 */

/* What the monitor's EDID says about HDR. */
typedef struct _DXGKP_HDR_SINK
{
    BOOLEAN St2084;             /* HDR static metadata block: SMPTE ST 2084 */
    BOOLEAN ColorimetryBlock;   /* a colorimetry data block is present */
    BOOLEAN Bt2020Rgb;
    BOOLEAN Bt2020Ycc;
} DXGKP_HDR_SINK;

static VOID
DxgkpEdidHdrSink(
    _In_reads_(ExtensionCount) UCHAR (*Extensions)[128],
    _In_ UCHAR ExtensionCount,
    _Out_ DXGKP_HDR_SINK *Sink)
{
    CONST UCHAR *Block;
    UCHAR Length;

    RtlZeroMemory(Sink, sizeof(*Sink));
    /* [ext tag 6][EOTFs]...: EOTF bit 2 is SMPTE ST 2084. */
    if (DxgkpFindHdrStaticMetadata(Extensions, ExtensionCount, &Block, &Length))
        Sink->St2084 = (Block[1] & 0x04) != 0;
    /* [ext tag 5][flags]...: bit 7 BT2020RGB, bit 6 BT2020YCC. */
    if (DxgkpFindCtaExtendedBlock(Extensions, ExtensionCount, 5, &Block, &Length) && Length >= 2)
    {
        Sink->ColorimetryBlock = TRUE;
        Sink->Bt2020Rgb = (Block[1] & 0x80) != 0;
        Sink->Bt2020Ycc = (Block[1] & 0x40) != 0;
    }
}

/* The EDID of the monitor on a target, if one is known. */
static BOOLEAN
DxgkpCopyTargetEdid(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ D3DDDI_VIDEO_PRESENT_TARGET_ID TargetId,
    _Out_writes_bytes_(128) UCHAR *Edid,
    _Out_writes_(DXGKP_EDID_MAX_EXTENSIONS) UCHAR (*Extensions)[128],
    _Out_ UCHAR *ExtensionCount)
{
    BOOLEAN HaveEdid = FALSE;
    PLIST_ENTRY Entry;
    KIRQL OldIrql;

    *ExtensionCount = 0;
    KeAcquireSpinLock(&Adapter->ChildListLock, &OldIrql);
    for (Entry = Adapter->ChildListHead.Flink; Entry != &Adapter->ChildListHead; Entry = Entry->Flink)
    {
        PDXGK_CHILD_PDO_EXTENSION Child = CONTAINING_RECORD(Entry, DXGK_CHILD_PDO_EXTENSION, ListEntry);

        if (Child->Present && Child->Descriptor.ChildUid == TargetId && Child->EdidValid)
        {
            RtlCopyMemory(Edid, Child->Edid, 128);
            *ExtensionCount = min(Child->EdidExtensionCount, (UCHAR)DXGKP_EDID_MAX_EXTENSIONS);
            RtlCopyMemory(Extensions, Child->EdidExtensions,
                          sizeof(UCHAR[128]) * DXGKP_EDID_MAX_EXTENSIONS);
            HaveEdid = TRUE;
            break;
        }
    }
    KeReleaseSpinLock(&Adapter->ChildListLock, OldIrql);
    return HaveEdid;
}

/* A 1/1024 CIE coordinate of the EDID in the 1/10000 units of the video color capabilities */
static LONG
DxgkpColorCapabilityCoordinate(
    _In_ LONG Coordinate)
{
    ASSERT(Coordinate >= 0 && Coordinate < 1024);
    return (Coordinate * 10000 + 512) / 1024;
}

/*
 * The color capabilities an EDID states: its primaries and white point, its
 * display gamma (byte 23, the gamma times 100 less 100) and whether the
 * display shows color (byte 24 bits 3 and 4, an RGB encoding on a digital
 * input from EDID 1.4); every value is times 10000.
 */
static VOID
DxgkpEdidColorCapabilities(
    _In_reads_bytes_(128) CONST UCHAR *Edid,
    _In_reads_(ExtensionCount) UCHAR (*Extensions)[128],
    _In_ UCHAR ExtensionCount,
    _Out_ PVIDEO_COLOR_CAPABILITIES Capabilities)
{
    DXGK_COLORIMETRY Colorimetry;
    BOOLEAN Digital = (Edid[20] & 0x80) != 0;
    BOOLEAN Color = (Edid[24] & 0x18) != 0 || (Digital && Edid[18] == 1 && Edid[19] >= 4);
    LONG Gamma;

    DxgkpEdidColorimetry(Edid, Extensions, ExtensionCount, &Colorimetry);
    RtlZeroMemory(Capabilities, sizeof(*Capabilities));
    Capabilities->Length = sizeof(*Capabilities);
    Capabilities->AttributeFlags = Color ? VIDEO_DEVICE_COLOR : 0;
    Capabilities->RedChromaticity_x = DxgkpColorCapabilityCoordinate(Colorimetry.RedPoint.cx);
    Capabilities->RedChromaticity_y = DxgkpColorCapabilityCoordinate(Colorimetry.RedPoint.cy);
    Capabilities->GreenChromaticity_x = DxgkpColorCapabilityCoordinate(Colorimetry.GreenPoint.cx);
    Capabilities->GreenChromaticity_y = DxgkpColorCapabilityCoordinate(Colorimetry.GreenPoint.cy);
    Capabilities->BlueChromaticity_x = DxgkpColorCapabilityCoordinate(Colorimetry.BluePoint.cx);
    Capabilities->BlueChromaticity_y = DxgkpColorCapabilityCoordinate(Colorimetry.BluePoint.cy);
    Capabilities->WhiteChromaticity_x = DxgkpColorCapabilityCoordinate(Colorimetry.WhitePoint.cx);
    Capabilities->WhiteChromaticity_y = DxgkpColorCapabilityCoordinate(Colorimetry.WhitePoint.cy);
    Capabilities->WhiteChromaticity_Y = 10000;
    /* TODO: a gamma byte of 0xFF leaves the gamma to a display information extension, which is not read */
    Gamma = Edid[23] != 0xFF ? ((LONG)Edid[23] + 100) * 100 : 0;
    Capabilities->WhiteGamma = Gamma;
    Capabilities->RedGamma = Gamma;
    Capabilities->GreenGamma = Gamma;
    Capabilities->BlueGamma = Gamma;
}

/* The color capabilities of the monitor a source shows on, from its EDID */
static NTSTATUS
DxgkpQueryColorCapabilities(
    _In_opt_ PDXGKRNL_ADAPTER Adapter,
    _In_ D3DDDI_VIDEO_PRESENT_SOURCE_ID VidPnSourceId,
    _Out_writes_bytes_opt_(OutputLength) PVOID Output,
    _In_ ULONG OutputLength,
    _Out_ PULONG BytesReturned)
{
    UCHAR Edid[128];
    UCHAR Extensions[DXGKP_EDID_MAX_EXTENSIONS][128];
    UCHAR ExtensionCount = 0;
    D3DDDI_VIDEO_PRESENT_TARGET_ID TargetId;

    PAGED_CODE();

    *BytesReturned = 0;
    if (Output == NULL || OutputLength < sizeof(VIDEO_COLOR_CAPABILITIES))
        return STATUS_BUFFER_TOO_SMALL;
    if (Adapter == NULL || !NT_SUCCESS(DxgkVidPnResolveTargetForSource(Adapter, VidPnSourceId, &TargetId)) ||
        !DxgkpCopyTargetEdid(Adapter, TargetId, Edid, Extensions, &ExtensionCount))
    {
        return STATUS_NOT_SUPPORTED;
    }
    ASSERT(ExtensionCount <= DXGKP_EDID_MAX_EXTENSIONS);
    DxgkpEdidColorCapabilities(Edid, Extensions, ExtensionCount, (PVIDEO_COLOR_CAPABILITIES)Output);
    *BytesReturned = sizeof(VIDEO_COLOR_CAPABILITIES);
    return STATUS_SUCCESS;
}

/* Whether the miniport can be asked for an HDR output at all. */
static BOOLEAN
DxgkpAdapterDrivesHdr(
    _In_ PDXGKRNL_ADAPTER Adapter)
{
    return Adapter->MiniportContext != NULL &&
           !Adapter->MiniportContext->UseDodLayout &&
           !Adapter->MiniportContext->IsDisplayOnlyDriver &&
           DXGK_CB_FULL(Adapter, DxgkDdiSetTimingsFromVidPn) != NULL &&
           DxgkMpo3Supported(Adapter);
}

/*
 * A wire format of 10 bits or more from those listed, RGB first unless the
 * monitor takes BT.2020 only as YCbCr; Value 0 when there is none.
 */
static D3DKMDT_WIRE_FORMAT_AND_PREFERENCE
DxgkpSelectHdrWireFormat(
    _In_ D3DKMDT_WIRE_FORMAT_AND_PREFERENCE Supported,
    _In_ BOOLEAN PreferYCbCr)
{
    static CONST UINT DepthOrder[] =
    {
        D3DKMDT_BITS_PER_COMPONENT_10, D3DKMDT_BITS_PER_COMPONENT_12,
        D3DKMDT_BITS_PER_COMPONENT_14, D3DKMDT_BITS_PER_COMPONENT_16
    };
    static CONST UINT RgbFirst[] = { 0, 1, 2, 3 };
    static CONST UINT YccFirst[] = { 1, 2, 3, 0 };
    CONST UINT *Order = PreferYCbCr ? YccFirst : RgbFirst;
    D3DKMDT_WIRE_FORMAT_AND_PREFERENCE Selected;
    UINT Index, Depth;

    Selected.Value = 0;
    for (Index = 0; Index < 4; Index++)
    {
        UINT Encoding = Order[Index];
        UINT Mask = Encoding == 0 ? Supported.Rgb :
                    Encoding == 1 ? Supported.YCbCr444 :
                    Encoding == 2 ? Supported.YCbCr422 :
                                    Supported.YCbCr420;

        for (Depth = 0; Depth < RTL_NUMBER_OF(DepthOrder); Depth++)
        {
            if ((Mask & DepthOrder[Depth]) == 0)
                continue;
            switch (Encoding)
            {
                case 0: Selected.Rgb      = DepthOrder[Depth]; break;
                case 1: Selected.YCbCr444 = DepthOrder[Depth]; break;
                case 2: Selected.YCbCr422 = DepthOrder[Depth]; break;
                default: Selected.YCbCr420 = DepthOrder[Depth]; break;
            }
            return Selected;
        }
    }
    return Selected;
}

/*
 * Whether the target can be driven in HDR in this VidPN; if so, the wire
 * format to drive it with.
 */
static BOOLEAN
DxgkpTargetCanDriveHdr(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ PDXGKP_VIDPN VidPn,
    _In_ D3DDDI_VIDEO_PRESENT_TARGET_ID TargetId,
    _Out_opt_ D3DKMDT_WIRE_FORMAT_AND_PREFERENCE *WireFormat)
{
    UCHAR Edid[128];
    UCHAR Extensions[DXGKP_EDID_MAX_EXTENSIONS][128];
    UCHAR ExtensionCount;
    DXGKP_HDR_SINK Sink;
    D3DKMDT_WIRE_FORMAT_AND_PREFERENCE Selected;

    if (!DxgkpAdapterDrivesHdr(Adapter) ||
        !DxgkpCopyTargetEdid(Adapter, TargetId, Edid, Extensions, &ExtensionCount))
    {
        return FALSE;
    }
    DxgkpEdidHdrSink(Extensions, ExtensionCount, &Sink);
    if (!Sink.St2084)
        return FALSE;
    Selected = DxgkpSelectHdrWireFormat(DxgkpPinnedWireFormats(VidPn, TargetId),
                                        Sink.ColorimetryBlock && !Sink.Bt2020Rgb && Sink.Bt2020Ycc);
    if (Selected.Value == 0)
        return FALSE;
    if (WireFormat != NULL)
        *WireFormat = Selected;
    return TRUE;
}

/* The record of a target, or -1. */
static LONG
DxgkpAdvancedColorFindLocked(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ D3DDDI_VIDEO_PRESENT_TARGET_ID TargetId)
{
    ULONG Index;

    ASSERT(KeGetCurrentIrql() == DISPATCH_LEVEL);

    for (Index = 0; Index < Adapter->AdvancedColorCount; Index++)
    {
        if (Adapter->AdvancedColor[Index].TargetId == TargetId)
            return (LONG)Index;
    }
    return -1;
}

/* The record of a target, made when there is none and there is room. */
static LONG
DxgkpAdvancedColorRecordLocked(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ D3DDDI_VIDEO_PRESENT_TARGET_ID TargetId)
{
    LONG Index = DxgkpAdvancedColorFindLocked(Adapter, TargetId);

    ASSERT(KeGetCurrentIrql() == DISPATCH_LEVEL);

    if (Index < 0 && Adapter->AdvancedColorCount < DXGKP_ADVANCED_COLOR_TARGETS)
    {
        Index = (LONG)Adapter->AdvancedColorCount++;
        RtlZeroMemory(&Adapter->AdvancedColor[Index], sizeof(Adapter->AdvancedColor[Index]));
        Adapter->AdvancedColor[Index].TargetId = TargetId;
    }
    return Index;
}

static BOOLEAN
DxgkpAdvancedColorRequested(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ D3DDDI_VIDEO_PRESENT_TARGET_ID TargetId)
{
    BOOLEAN Requested = FALSE;
    KIRQL OldIrql;
    LONG Index;

    KeAcquireSpinLock(&Adapter->AdvancedColorLock, &OldIrql);
    Index = DxgkpAdvancedColorFindLocked(Adapter, TargetId);
    if (Index >= 0)
        Requested = Adapter->AdvancedColor[Index].Requested;
    KeReleaseSpinLock(&Adapter->AdvancedColorLock, OldIrql);
    return Requested;
}

/* DISPLAYCONFIG_COLOR_ENCODING and bits per component of a wire format. */
static VOID
DxgkpWireFormatDescription(
    _In_ D3DKMDT_WIRE_FORMAT_AND_PREFERENCE Wire,
    _Out_ PUCHAR Encoding,
    _Out_ PUCHAR BitsPerColor)
{
    UINT Mask = Wire.Rgb;
    UINT Depth;

    *Encoding = 0;              /* DISPLAYCONFIG_COLOR_ENCODING_RGB */
    if (Mask == 0 && Wire.YCbCr444 != 0) { Mask = Wire.YCbCr444; *Encoding = 1; }
    if (Mask == 0 && Wire.YCbCr422 != 0) { Mask = Wire.YCbCr422; *Encoding = 2; }
    if (Mask == 0 && Wire.YCbCr420 != 0) { Mask = Wire.YCbCr420; *Encoding = 3; }
    if (Mask == 0 && Wire.Intensity != 0) { Mask = Wire.Intensity; *Encoding = 4; }
    Depth = Mask & D3DKMDT_BITS_PER_COMPONENT_16 ? 16 :
            Mask & D3DKMDT_BITS_PER_COMPONENT_14 ? 14 :
            Mask & D3DKMDT_BITS_PER_COMPONENT_12 ? 12 :
            Mask & D3DKMDT_BITS_PER_COMPONENT_10 ? 10 :
            Mask & D3DKMDT_BITS_PER_COMPONENT_08 ? 8 :
            Mask & D3DKMDT_BITS_PER_COMPONENT_06 ? 6 : 0;
    *BitsPerColor = (UCHAR)Depth;
}

/*
 * Records what a commit the miniport accepted drives: each target's colour
 * space and wire format from its timing record (none for a commit without
 * them), and which sources now scan out to an HDR signal.
 */
static VOID
DxgkpRecordAdvancedColor(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ PDXGKP_VIDPN VidPn,
    _In_ BOOLEAN TopologyEmpty,
    _In_reads_opt_(TimingCount) CONST DXGK_SET_TIMING_PATH_INFO *Timings,
    _In_ ULONG TimingCount)
{
    LONG Sources = 0;
    KIRQL OldIrql;
    ULONG Index;
    SIZE_T PathIndex;

    KeAcquireSpinLock(&Adapter->AdvancedColorLock, &OldIrql);
    for (Index = 0; Index < Adapter->AdvancedColorCount; Index++)
        Adapter->AdvancedColor[Index].Active = FALSE;
    for (PathIndex = 0; !TopologyEmpty && PathIndex < VidPn->NumPaths; PathIndex++)
    {
        D3DDDI_VIDEO_PRESENT_TARGET_ID TargetId = VidPn->Paths[PathIndex].VidPnTargetId;
        D3DDDI_VIDEO_PRESENT_SOURCE_ID SourceId = VidPn->Paths[PathIndex].VidPnSourceId;
        CONST DXGK_SET_TIMING_PATH_INFO *Timing = NULL;
        LONG Record;

        for (Index = 0; Timings != NULL && Index < TimingCount; Index++)
        {
            if (Timings[Index].VidPnTargetId == TargetId &&
                Timings[Index].Input.VidPnPathUpdates != DXGK_PATH_UPDATE_REMOVED)
            {
                Timing = &Timings[Index];
            }
        }
        Record = DxgkpAdvancedColorRecordLocked(Adapter, TargetId);
        if (Record < 0)
            continue;
        if (Timing != NULL)
        {
            DxgkpWireFormatDescription(Timing->SelectedWireFormat,
                                       &Adapter->AdvancedColor[Record].Encoding,
                                       &Adapter->AdvancedColor[Record].BitsPerColor);
            Adapter->AdvancedColor[Record].Active =
                Timing->OutputWireColorSpace == D3DDDI_OUTPUT_WIRE_COLOR_SPACE_G2084_P2020;
        }
        else
        {
            Adapter->AdvancedColor[Record].Encoding = 0;
            Adapter->AdvancedColor[Record].BitsPerColor = 8;
        }
        if (Adapter->AdvancedColor[Record].Active && SourceId < 32)
            Sources |= (LONG)(1UL << SourceId);
    }
    InterlockedExchange(&Adapter->HdrActiveSources, Sources);
    KeReleaseSpinLock(&Adapter->AdvancedColorLock, OldIrql);
}

BOOLEAN
DxgkAdvancedColorSourceActive(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ D3DDDI_VIDEO_PRESENT_SOURCE_ID VidPnSourceId)
{
    return VidPnSourceId < 32 &&
           (InterlockedCompareExchange(&Adapter->HdrActiveSources, 0, 0) &
            (LONG)(1UL << VidPnSourceId)) != 0;
}

/* Default SDR white level, in nits, that sRGB white maps to in HDR. */
#define DXGKP_SDR_WHITE_LEVEL_NITS 80

/*
 * DxgkAdvancedColorEscape
 *
 * RXGK_ESCAPE_ADVANCED_COLOR: reads or sets the advanced colour state of
 * the output a VidPN source drives.  A SET that changes what is asked for
 * sets the mode again with the current VidPN, which is how the output
 * colour space reaches the miniport; a failed one restores the old request.
 * PASSIVE_LEVEL.
 */
NTSTATUS
DxgkAdvancedColorEscape(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _Inout_updates_bytes_(Size) PVOID Buffer,
    _In_ ULONG Size)
{
    RXGK_ADVANCED_COLOR_PACKET *Packet = (RXGK_ADVANCED_COLOR_PACKET *)Buffer;
    D3DDDI_VIDEO_PRESENT_TARGET_ID Targets[DXGKP_MAX_PATHS];
    BOOLEAN PreviousRequest[DXGKP_MAX_PATHS];
    D3DKMDT_HVIDPN hVidPn;
    PDXGKP_VIDPN VidPn;
    ULONG TargetCount = 0;
    BOOLEAN Supported = TRUE;
    BOOLEAN Changed = FALSE;
    KIRQL OldIrql;
    NTSTATUS Status = STATUS_SUCCESS;
    ULONG Index;
    SIZE_T PathIndex;

    PAGED_CODE();

    if (Size != sizeof(*Packet) || Packet->Size != sizeof(*Packet) ||
        Packet->Version != RXGK_ADVANCED_COLOR_VERSION_1 ||
        (Packet->Operation != RXGK_ADVANCED_COLOR_GET &&
         Packet->Operation != RXGK_ADVANCED_COLOR_SET) ||
        Packet->VidPnSourceId >= Adapter->NumberOfVideoPresentSources)
    {
        return STATUS_INVALID_PARAMETER;
    }

    /* The targets the source drives in the committed topology. */
    (VOID)KeWaitForSingleObject(&Adapter->VidPnMutex, Executive, KernelMode, FALSE, NULL);
    hVidPn = Adapter->VidPnCommitted ? (D3DKMDT_HVIDPN)Adapter->VidPn : NULL;
    if (hVidPn != NULL && !DxgkVidPnReference(hVidPn))
        hVidPn = NULL;
    KeReleaseMutex(&Adapter->VidPnMutex, FALSE);
    if (hVidPn == NULL)
        return STATUS_GRAPHICS_PATH_NOT_IN_TOPOLOGY;
    VidPn = (PDXGKP_VIDPN)hVidPn;
    for (PathIndex = 0; PathIndex < VidPn->NumPaths && TargetCount < RTL_NUMBER_OF(Targets); PathIndex++)
    {
        if (VidPn->Paths[PathIndex].VidPnSourceId == Packet->VidPnSourceId)
            Targets[TargetCount++] = VidPn->Paths[PathIndex].VidPnTargetId;
    }
    if (TargetCount == 0)
    {
        DxgkVidPnDestroy(hVidPn);
        return STATUS_GRAPHICS_PATH_NOT_IN_TOPOLOGY;
    }
    for (Index = 0; Index < TargetCount; Index++)
    {
        if (!DxgkpTargetCanDriveHdr(Adapter, VidPn, Targets[Index], NULL))
            Supported = FALSE;
    }

    if (Packet->Operation == RXGK_ADVANCED_COLOR_GET)
    {
        UCHAR Edid[128];
        UCHAR Extensions[DXGKP_EDID_MAX_EXTENSIONS][128];
        UCHAR ExtensionCount = 0;
        DXGK_COLORIMETRY Colorimetry;
        UCHAR Encoding, BitsPerColor;
        LONG Record;

        Packet->Flags = Supported ? RXGK_ADVANCED_COLOR_SUPPORTED : 0;
        DxgkpWireFormatDescription(DxgkpSelectTimingWireFormat(VidPn, Targets[0]),
                                   &Encoding, &BitsPerColor);
        KeAcquireSpinLock(&Adapter->AdvancedColorLock, &OldIrql);
        Record = DxgkpAdvancedColorFindLocked(Adapter, Targets[0]);
        if (Record >= 0)
        {
            if (Adapter->AdvancedColor[Record].Requested)
                Packet->Flags |= RXGK_ADVANCED_COLOR_REQUESTED;
            if (Adapter->AdvancedColor[Record].Active)
                Packet->Flags |= RXGK_ADVANCED_COLOR_ENABLED;
            if (Adapter->AdvancedColor[Record].BitsPerColor != 0)
            {
                Encoding = Adapter->AdvancedColor[Record].Encoding;
                BitsPerColor = Adapter->AdvancedColor[Record].BitsPerColor;
            }
        }
        KeReleaseSpinLock(&Adapter->AdvancedColorLock, OldIrql);
        Packet->ColorEncoding = Encoding;
        Packet->BitsPerColorChannel = BitsPerColor;
        Packet->SdrWhiteLevel = DXGKP_SDR_WHITE_LEVEL_NITS;

        if (!DxgkpCopyTargetEdid(Adapter, Targets[0], Edid, Extensions, &ExtensionCount))
        {
            RtlZeroMemory(Edid, sizeof(Edid));
            ExtensionCount = 0;
        }
        DxgkpEdidColorimetry(Edid, Extensions, ExtensionCount, &Colorimetry);
        Packet->RedPrimary[0] = (UINT32)Colorimetry.RedPoint.cx;
        Packet->RedPrimary[1] = (UINT32)Colorimetry.RedPoint.cy;
        Packet->GreenPrimary[0] = (UINT32)Colorimetry.GreenPoint.cx;
        Packet->GreenPrimary[1] = (UINT32)Colorimetry.GreenPoint.cy;
        Packet->BluePrimary[0] = (UINT32)Colorimetry.BluePoint.cx;
        Packet->BluePrimary[1] = (UINT32)Colorimetry.BluePoint.cy;
        Packet->WhitePoint[0] = (UINT32)Colorimetry.WhitePoint.cx;
        Packet->WhitePoint[1] = (UINT32)Colorimetry.WhitePoint.cy;
        Packet->MinLuminance = Colorimetry.MinLuminance;
        Packet->MaxLuminance = Colorimetry.MaxLuminance;
        Packet->MaxFullFrameLuminance = Colorimetry.MaxFullFrameLuminance;
        if (Colorimetry.MaxLuminance != 0)
            Packet->Flags |= RXGK_ADVANCED_COLOR_EDID_LUMINANCE;
        DxgkVidPnDestroy(hVidPn);
        return STATUS_SUCCESS;
    }

    DxgkVidPnDestroy(hVidPn);
    if (Packet->Enable > 1)
        return STATUS_INVALID_PARAMETER;
    if (Packet->Enable && !Supported)
        return STATUS_NOT_SUPPORTED;

    KeAcquireSpinLock(&Adapter->AdvancedColorLock, &OldIrql);
    for (Index = 0; Index < TargetCount; Index++)
    {
        LONG Record = DxgkpAdvancedColorRecordLocked(Adapter, Targets[Index]);

        if (Record < 0)
        {
            Status = STATUS_INSUFFICIENT_RESOURCES;
            TargetCount = Index;
            break;
        }
        PreviousRequest[Index] = Adapter->AdvancedColor[Record].Requested;
        if (PreviousRequest[Index] != (BOOLEAN)Packet->Enable)
            Changed = TRUE;
        Adapter->AdvancedColor[Record].Requested = (BOOLEAN)Packet->Enable;
    }
    KeReleaseSpinLock(&Adapter->AdvancedColorLock, OldIrql);

    if (NT_SUCCESS(Status) && Changed)
    {
        DXGKRNL_TRACE("AdvancedColor: source %u HDR %s; setting the mode again\n",
                      Packet->VidPnSourceId, Packet->Enable ? "on" : "off");
        Status = DxgkDisplayCommitVidPn(Adapter);
    }
    if (!NT_SUCCESS(Status))
    {
        KeAcquireSpinLock(&Adapter->AdvancedColorLock, &OldIrql);
        for (Index = 0; Index < TargetCount; Index++)
        {
            LONG Record = DxgkpAdvancedColorFindLocked(Adapter, Targets[Index]);

            if (Record >= 0)
                Adapter->AdvancedColor[Record].Requested = PreviousRequest[Index];
        }
        KeReleaseSpinLock(&Adapter->AdvancedColorLock, OldIrql);
        if (Changed)
        {
            DXGKRNL_WARN("AdvancedColor: source %u mode set refused 0x%08lX; "
                         "restoring the previous output\n",
                         Packet->VidPnSourceId, Status);
            (VOID)DxgkDisplayCommitVidPn(Adapter);
        }
    }
    return Status;
}

static
VOID
DxgkpDescribeTargetLocked(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ PDXGK_CHILD_PDO_EXTENSION Target,
    _Out_ UINT32 *OutputTechnology,
    _Out_ UINT32 *ConnectorInstance,
    _Inout_ UINT32 *Flags,
    _Out_writes_bytes_(128) UINT8 *Edid)
{
    static const UCHAR EdidHeader[8] = { 0x00, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0x00 };
    D3DKMDT_VIDEO_OUTPUT_TECHNOLOGY Technology =
        Target->Descriptor.ChildCapabilities.Type.VideoOutput.InterfaceTechnology;
    PLIST_ENTRY Entry;
    ULONG SameType = 0;
    ULONG Instance = 0;

    ASSERT(KeGetCurrentIrql() == DISPATCH_LEVEL);
    ASSERT(Target->Present && Target->Descriptor.ChildDeviceType == TypeVideoOutput);
    C_ASSERT(RTL_FIELD_SIZE(DXGK_CHILD_PDO_EXTENSION, Edid) >= 128);

    for (Entry = Adapter->ChildListHead.Flink; Entry != &Adapter->ChildListHead; Entry = Entry->Flink)
    {
        PDXGK_CHILD_PDO_EXTENSION Child = CONTAINING_RECORD(Entry, DXGK_CHILD_PDO_EXTENSION, ListEntry);

        if (!Child->Present || Child->Joined || Child->Descriptor.ChildDeviceType != TypeVideoOutput ||
            Child->Descriptor.ChildCapabilities.Type.VideoOutput.InterfaceTechnology != Technology)
        {
            continue;
        }
        SameType++;
        if (Child == Target)
            Instance = SameType;
    }
    ASSERT(Target->Joined || Instance != 0);
    *OutputTechnology = (UINT32)Technology;
    *ConnectorInstance = SameType > 1 ? Instance : 0;
    if (Target->Connected)
        *Flags |= RXGK_TARGET_INFO_CONNECTED;
    if (Target->Connected && Target->EdidValid &&
        RtlCompareMemory(Target->Edid, EdidHeader, sizeof(EdidHeader)) == sizeof(EdidHeader))
    {
        RtlCopyMemory(Edid, Target->Edid, 128);
        *Flags |= RXGK_TARGET_INFO_EDID;
    }
}

/*
 * DxgkTargetInfoEscape
 *
 * RXGK_ESCAPE_TARGET_INFO: the first target a VidPN source drives in the
 * committed topology, with its connector type, its connector instance among
 * the adapter's targets of that type and the monitor's base EDID block.
 * PASSIVE_LEVEL.
 */
NTSTATUS
DxgkTargetInfoEscape(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _Inout_updates_bytes_(Size) PVOID Buffer,
    _In_ ULONG Size)
{
    RXGK_TARGET_INFO_PACKET *Packet = (RXGK_TARGET_INFO_PACKET *)Buffer;
    D3DDDI_VIDEO_PRESENT_TARGET_ID TargetId = D3DDDI_ID_UNINITIALIZED;
    PDXGK_CHILD_PDO_EXTENSION Target = NULL;
    D3DKMDT_HVIDPN hVidPn;
    PDXGKP_VIDPN VidPn;
    PLIST_ENTRY Entry;
    KIRQL OldIrql;
    SIZE_T PathIndex;

    PAGED_CODE();

    if (Size != sizeof(*Packet) || Packet->Size != sizeof(*Packet) ||
        Packet->Version != RXGK_TARGET_INFO_VERSION_1 ||
        Packet->VidPnSourceId >= Adapter->NumberOfVideoPresentSources)
    {
        return STATUS_INVALID_PARAMETER;
    }

    (VOID)KeWaitForSingleObject(&Adapter->VidPnMutex, Executive, KernelMode, FALSE, NULL);
    hVidPn = Adapter->VidPnCommitted ? (D3DKMDT_HVIDPN)Adapter->VidPn : NULL;
    if (hVidPn != NULL && !DxgkVidPnReference(hVidPn))
        hVidPn = NULL;
    KeReleaseMutex(&Adapter->VidPnMutex, FALSE);
    if (hVidPn == NULL)
        return STATUS_GRAPHICS_PATH_NOT_IN_TOPOLOGY;
    VidPn = (PDXGKP_VIDPN)hVidPn;
    for (PathIndex = 0; PathIndex < VidPn->NumPaths; PathIndex++)
    {
        if (VidPn->Paths[PathIndex].VidPnSourceId == Packet->VidPnSourceId)
        {
            TargetId = VidPn->Paths[PathIndex].VidPnTargetId;
            break;
        }
    }
    DxgkVidPnDestroy(hVidPn);
    if (TargetId == D3DDDI_ID_UNINITIALIZED)
        return STATUS_GRAPHICS_PATH_NOT_IN_TOPOLOGY;

    Packet->VidPnTargetId = TargetId;
    Packet->OutputTechnology = (UINT32)D3DKMDT_VOT_OTHER;
    Packet->ConnectorInstance = 0;
    Packet->Flags = 0;
    Packet->Reserved = 0;
    RtlZeroMemory(Packet->Edid, sizeof(Packet->Edid));

    KeAcquireSpinLock(&Adapter->ChildListLock, &OldIrql);
    for (Entry = Adapter->ChildListHead.Flink; Entry != &Adapter->ChildListHead; Entry = Entry->Flink)
    {
        PDXGK_CHILD_PDO_EXTENSION Child = CONTAINING_RECORD(Entry, DXGK_CHILD_PDO_EXTENSION, ListEntry);

        if (Child->Present && Child->Descriptor.ChildDeviceType == TypeVideoOutput &&
            Child->Descriptor.ChildUid == TargetId)
        {
            Target = Child;
            break;
        }
    }
    if (Target != NULL)
    {
        DxgkpDescribeTargetLocked(Adapter, Target, &Packet->OutputTechnology, &Packet->ConnectorInstance,
                                  &Packet->Flags, Packet->Edid);
    }
    KeReleaseSpinLock(&Adapter->ChildListLock, OldIrql);
    return STATUS_SUCCESS;
}

NTSTATUS
DxgkTargetEnumEscape(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _Inout_updates_bytes_(Size) PVOID Buffer,
    _In_ ULONG Size)
{
    RXGK_TARGET_ENUM_PACKET *Packet = (RXGK_TARGET_ENUM_PACKET *)Buffer;
    PDXGK_CHILD_PDO_EXTENSION Target = NULL;
    D3DDDI_VIDEO_PRESENT_SOURCE_ID SourceId = D3DDDI_ID_UNINITIALIZED;
    D3DDDI_VIDEO_PRESENT_TARGET_ID TargetId;
    D3DKMDT_HVIDPN hVidPn;
    PDXGKP_VIDPN VidPn;
    PLIST_ENTRY Entry;
    KIRQL OldIrql;
    SIZE_T PathIndex;

    PAGED_CODE();

    if (Size != sizeof(*Packet) || Packet->Size != sizeof(*Packet) ||
        Packet->Version != RXGK_TARGET_ENUM_VERSION_1)
    {
        return STATUS_INVALID_PARAMETER;
    }

    Packet->VidPnTargetId = D3DDDI_ID_UNINITIALIZED;
    Packet->VidPnSourceId = D3DDDI_ID_UNINITIALIZED;
    Packet->OutputTechnology = (UINT32)D3DKMDT_VOT_OTHER;
    Packet->ConnectorInstance = 0;
    Packet->Flags = 0;
    RtlZeroMemory(Packet->Edid, sizeof(Packet->Edid));

    KeAcquireSpinLock(&Adapter->ChildListLock, &OldIrql);
    for (Entry = Adapter->ChildListHead.Flink; Entry != &Adapter->ChildListHead; Entry = Entry->Flink)
    {
        PDXGK_CHILD_PDO_EXTENSION Child = CONTAINING_RECORD(Entry, DXGK_CHILD_PDO_EXTENSION, ListEntry);

        if (!Child->Present || Child->Joined || Child->Descriptor.ChildDeviceType != TypeVideoOutput)
            continue;
        if (DxgkTargetEnumCoreCloser(Child->Descriptor.ChildUid, Packet->Index, Target != NULL,
                                     Target != NULL ? Target->Descriptor.ChildUid : 0))
        {
            Target = Child;
        }
    }
    if (Target != NULL)
    {
        Packet->VidPnTargetId = Target->Descriptor.ChildUid;
        DxgkpDescribeTargetLocked(Adapter, Target, &Packet->OutputTechnology, &Packet->ConnectorInstance,
                                  &Packet->Flags, Packet->Edid);
    }
    KeReleaseSpinLock(&Adapter->ChildListLock, OldIrql);
    if (Target == NULL)
        return STATUS_NO_MORE_ENTRIES;
    TargetId = Packet->VidPnTargetId;

    (VOID)KeWaitForSingleObject(&Adapter->VidPnMutex, Executive, KernelMode, FALSE, NULL);
    hVidPn = Adapter->VidPnCommitted ? (D3DKMDT_HVIDPN)Adapter->VidPn : NULL;
    if (hVidPn != NULL && !DxgkVidPnReference(hVidPn))
        hVidPn = NULL;
    KeReleaseMutex(&Adapter->VidPnMutex, FALSE);
    if (hVidPn != NULL)
    {
        VidPn = (PDXGKP_VIDPN)hVidPn;
        for (PathIndex = 0; PathIndex < VidPn->NumPaths; PathIndex++)
        {
            if (VidPn->Paths[PathIndex].VidPnTargetId == TargetId)
            {
                SourceId = VidPn->Paths[PathIndex].VidPnSourceId;
                break;
            }
        }
        DxgkVidPnDestroy(hVidPn);
    }
    ASSERT(SourceId == D3DDDI_ID_UNINITIALIZED || SourceId < Adapter->NumberOfVideoPresentSources);
    Packet->VidPnSourceId = SourceId;
    return STATUS_SUCCESS;
}

NTSTATUS
DxgkTargetMonitorEscape(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _Inout_updates_bytes_(Size) PVOID Buffer,
    _In_ ULONG Size)
{
    RXGK_TARGET_MONITOR_PACKET *Packet = (RXGK_TARGET_MONITOR_PACKET *)Buffer;
    PDEVICE_OBJECT Pdo = NULL;
    PLIST_ENTRY Entry;
    KIRQL OldIrql;
    PWSTR List;
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(Adapter != NULL);

    if (Packet == NULL || Size != sizeof(*Packet) || Packet->Size != sizeof(*Packet) ||
        Packet->Version != RXGK_TARGET_MONITOR_VERSION_1)
    {
        return STATUS_INVALID_PARAMETER;
    }

    RtlZeroMemory(Packet->InterfaceName, sizeof(Packet->InterfaceName));
    KeAcquireSpinLock(&Adapter->ChildListLock, &OldIrql);
    for (Entry = Adapter->ChildListHead.Flink; Pdo == NULL && Entry != &Adapter->ChildListHead; Entry = Entry->Flink)
    {
        PDXGK_CHILD_PDO_EXTENSION Child = CONTAINING_RECORD(Entry, DXGK_CHILD_PDO_EXTENSION, ListEntry);

        if (Child->Present && Child->Connected && Child->DeviceObject != NULL &&
            Child->Descriptor.ChildDeviceType == TypeVideoOutput && Child->Descriptor.ChildUid == Packet->VidPnTargetId)
        {
            Pdo = Child->DeviceObject;
            ObReferenceObject(Pdo);
        }
    }
    KeReleaseSpinLock(&Adapter->ChildListLock, OldIrql);
    if (Pdo == NULL)
        return STATUS_NOT_FOUND;

    Status = IoGetDeviceInterfaces(&GUID_DEVINTERFACE_MONITOR, Pdo, 0, &List);
    ObDereferenceObject(Pdo);
    if (!NT_SUCCESS(Status))
        return Status;
    if (List[0] != L'\\' || List[1] != L'?' || List[2] != L'?' || List[3] != L'\\')
    {
        Status = STATUS_NOT_FOUND;
    }
    else
    {
        Status = RtlStringCchCopyW(Packet->InterfaceName, RTL_NUMBER_OF(Packet->InterfaceName), List);
        if (NT_SUCCESS(Status))
            Packet->InterfaceName[1] = L'\\';
        else
            RtlZeroMemory(Packet->InterfaceName, sizeof(Packet->InterfaceName));
    }
    ExFreePool(List);
    return Status;
}

VOID
DxgkDisplaySetLinkFailed(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ D3DDDI_VIDEO_PRESENT_TARGET_ID TargetId,
    _In_ BOOLEAN Failed)
{
    ULONG i;

    ASSERT(Adapter->CommittedTargetCount <= RTL_NUMBER_OF(Adapter->CommittedLinkFailed));
    for (i = 0; i < Adapter->CommittedTargetCount; i++)
    {
        if (Adapter->CommittedTargetIds[i] == TargetId)
            Adapter->CommittedLinkFailed[i] = Failed;
    }
}

VOID
DxgkDisplayMarkLinksLost(
    _In_ PDXGKRNL_ADAPTER Adapter)
{
    ULONG i;

    ASSERT(Adapter->CommittedTargetCount <= RTL_NUMBER_OF(Adapter->CommittedLinkFailed));
    for (i = 0; i < Adapter->CommittedTargetCount; i++)
        Adapter->CommittedLinkFailed[i] = TRUE;
}

/* Consecutive link-training failures re-tried before giving up. */
#define DXGKP_MAX_LINK_RETRAIN_ATTEMPTS 3

/*
 * DxgkpRequestLinkRetrain
 *
 * A path came back LinkConfigurationFailed.  The documented response is to
 * re-enumerate co-functional timings -- now limited by the link as trained --
 * and retry SetTimingsFromVidPn.  The hot-plug rebuild does exactly that:
 * recommendation, co-functional enumeration, commit.  It also drains the
 * driver's queue, which holds the matching connection change.
 *
 * Retries are bounded.  Queuing a rebuild publishes a new generation, and the
 * worker restarts its own retry count for every generation, so a link that
 * kept failing would otherwise set the mode forever.
 */
static VOID
DxgkpRequestLinkRetrain(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ D3DDDI_VIDEO_PRESENT_TARGET_ID TargetId)
{
    LONG Attempt = InterlockedIncrement(&Adapter->LinkRetrainAttempts);

    if (Attempt > DXGKP_MAX_LINK_RETRAIN_ATTEMPTS)
    {
        DXGKRNL_ERR("Link training on target %u failed %ld times in a row; "
                    "not retrying\n", TargetId, Attempt);
        return;
    }

    DXGKRNL_WARN("Link training on target %u failed; re-enumerating timings "
                 "and retrying (attempt %ld of %u)\n",
                 TargetId, Attempt, DXGKP_MAX_LINK_RETRAIN_ATTEMPTS);
    InterlockedExchange(&Adapter->ConnectorChangePending, 1);
    if (!NT_SUCCESS(DxgkVidPnQueueHotPlugRebuild(Adapter)))
    {
        /* Refused while the adapter is still starting; start queues it as
         * its last step. */
        InterlockedExchange(&Adapter->LinkRetrainPending, 1);
    }
}

C_ASSERT(DXGKP_COMMITTED_MSAA_SOURCES == DXGKP_MAX_SOURCES);
C_ASSERT(DXGKP_COMMITTED_MSAA_METHODS == DXGKP_MAX_MULTISAMPLING_METHODS);

/*
 * Keeps the multisampling methods the miniport assigned to each source of a
 * VidPN it has just accepted, for D3DKMTGetMultisampleMethodList.  A source
 * outside the topology, or one the miniport gave no methods, has none.
 */
static VOID
DxgkpRecordCommittedMultisampling(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ PDXGKP_VIDPN VidPn,
    _In_ BOOLEAN TopologyEmpty)
{
    SIZE_T PathIndex;
    KIRQL OldIrql;

    KeAcquireSpinLock(&Adapter->CommittedMultisampleLock, &OldIrql);
    RtlZeroMemory(Adapter->CommittedMultisamplingMethodCount,
                  sizeof(Adapter->CommittedMultisamplingMethodCount));
    for (PathIndex = 0; !TopologyEmpty && PathIndex < VidPn->NumPaths; PathIndex++)
    {
        D3DDDI_VIDEO_PRESENT_SOURCE_ID SourceId = VidPn->Paths[PathIndex].VidPnSourceId;
        SIZE_T Count;

        if (SourceId >= DXGKP_MAX_SOURCES || !VidPn->MultisamplingMethodsAssigned[SourceId])
            continue;
        Count = min(VidPn->NumMultisamplingMethods[SourceId], (SIZE_T)DXGKP_MAX_MULTISAMPLING_METHODS);
        RtlCopyMemory(Adapter->CommittedMultisamplingMethods[SourceId],
                      VidPn->MultisamplingMethods[SourceId],
                      Count * sizeof(D3DDDI_MULTISAMPLINGMETHOD));
        Adapter->CommittedMultisamplingMethodCount[SourceId] = (ULONG)Count;
    }
    KeReleaseSpinLock(&Adapter->CommittedMultisampleLock, OldIrql);
}

static BOOLEAN
DxgkpDisplayUsesSetTimings(
    _In_ PDXGKRNL_ADAPTER Adapter)
{
    return !Adapter->MiniportContext->UseDodLayout &&
           DxgkCapsCoreInterfaceVersionAtLeast(
               Adapter->MiniportContext->InitData.s.Version,
               DXGK_CAPS_CORE_LEVEL_WDDM_2_3) &&
           DXGK_CB_FULL(Adapter, DxgkDdiSetTimingsFromVidPn) != NULL;
}

BOOLEAN
DxgkpDisplayCommitSwitchesPrimary(
    _In_ PDXGKRNL_ADAPTER Adapter)
{
    return !Adapter->MiniportContext->IsDisplayOnlyDriver &&
           !DxgkpDisplayUsesSetTimings(Adapter) &&
           DXGK_CB(Adapter, DxgkDdiCommitVidPn) != NULL &&
           DXGK_CB_FULL(Adapter, DxgkDdiSetVidPnSourceAddress) != NULL;
}

static LONG64
DxgkpPinnedScanoutSize(
    _In_ PDXGKP_VIDPN VidPn,
    _In_ D3DDDI_VIDEO_PRESENT_SOURCE_ID SourceId,
    _Out_ D3DDDIFORMAT *Format)
{
    PDXGKP_VIDPN_SOURCE_MODESET Set;
    ULARGE_INTEGER Size;
    SIZE_T Mode;

    ASSERT(VidPn != NULL);
    ASSERT(SourceId < DXGKP_MAX_SOURCES);
    Size.QuadPart = 0;
    *Format = D3DDDIFMT_UNKNOWN;
    Set = VidPn->SourceModeSets[SourceId];
    for (Mode = 0; Set != NULL && Set->PinnedModeId != (UINT)-1 && Mode < Set->NumModes; Mode++)
    {
        if (Set->Modes[Mode].Id != Set->PinnedModeId || Set->Modes[Mode].Type != D3DKMDT_RMT_GRAPHICS)
            continue;
        *Format = Set->Modes[Mode].Format.Graphics.PixelFormat;
        Size.LowPart = Set->Modes[Mode].Format.Graphics.PrimSurfSize.cx;
        Size.HighPart = Set->Modes[Mode].Format.Graphics.PrimSurfSize.cy;
        break;
    }
    return (LONG64)Size.QuadPart;
}

NTSTATUS
DxgkpDisplayCommitVidPnCandidateWithTarget(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ D3DKMDT_HVIDPN hVidPn,
    _In_opt_ CONST D3DKMDT_VIDEO_SIGNAL_INFO *RequestedTarget,
    _Out_ PDXGKP_DISPLAY_COMMIT_RESULT Result)
{
    NTSTATUS Status = STATUS_UNSUCCESSFUL;
    PDXGKP_VIDPN VidPn;
    SIZE_T i;
    BOOLEAN ForceDodPresentOnlyPath;
    BOOLEAN SkipDodVidPnNegotiation;
    BOOLEAN KmdTransaction = FALSE;
    BOOLEAN MiniportModeSetFailed = FALSE;
    BOOLEAN TopologyEmpty;
    BOOLEAN UseSetTimings;
    ULONG NewCommittedWidth;
    ULONG NewCommittedHeight;
    PDXGKDDI_SETTIMINGSFROMVIDPN SetTimingsCallback;
    D3DDDI_VIDEO_PRESENT_SOURCE_ID ActiveSourceId = 0;
    D3DDDI_VIDEO_PRESENT_TARGET_ID ActiveTargetId = 0;
    ULONG ActiveTargetIndex = 0;
    BOOLEAN InheritedTimingPinned = FALSE;
    BOOLEAN DesktopEnumeratedAlone = FALSE;
    BOOLEAN VidPnAccepted = TRUE;
    BOOLEAN FullMiniportNegotiatesModes;

    PAGED_CODE();

    if (Adapter == NULL || hVidPn == NULL || Result == NULL)
    {
        DXGKRNL_ERR("DxgkpCommitVidPnToMiniport: NULL adapter or VidPN\n");
        return STATUS_INVALID_PARAMETER;
    }

    VidPn = (PDXGKP_VIDPN)hVidPn;
    RtlZeroMemory(Result, sizeof(*Result));
    SkipDodVidPnNegotiation = FALSE;
    SetTimingsCallback =
        DXGK_CB_FULL(Adapter, DxgkDdiSetTimingsFromVidPn);
    UseSetTimings = DxgkpDisplayUsesSetTimings(Adapter);
    ForceDodPresentOnlyPath =
        !UseSetTimings &&
        DXGK_CB(Adapter, DxgkDdiCommitVidPn) == NULL;
    TopologyEmpty = VidPn->NumPaths == 0;
    FullMiniportNegotiatesModes =
        Adapter->MiniportContext != NULL &&
        !Adapter->MiniportContext->IsDisplayOnlyDriver &&
        (!Adapter->MiniportContext->IsBasicDisplayFallback ||
         Adapter->MiniportContext->BasicDisplayNegotiatesModes) &&
        DXGK_CB(Adapter, DxgkDdiEnumVidPnCofuncModality) != NULL;
    NewCommittedWidth = Adapter->CommittedWidth;
    NewCommittedHeight = Adapter->CommittedHeight;

    if (VidPn->Signature != DXGKP_VIDPN_SIGNATURE)
    {
        DXGKRNL_ERR("DxgkpCommitVidPnToMiniport: bad VidPN signature\n");
        return STATUS_INVALID_PARAMETER;
    }
    if (!TopologyEmpty)
    {
        ActiveSourceId = VidPn->Paths[0].VidPnSourceId;
        ActiveTargetId = VidPn->Paths[0].VidPnTargetId;
        if (ActiveSourceId >= VidPn->NumSources || ActiveSourceId >= DXGKP_MAX_SOURCES)
            return STATUS_GRAPHICS_INVALID_VIDPN_TOPOLOGY;
        /*
         * A target id is the miniport's child uid, not a slot number: this
         * Intel part numbers its connected output 49 while declaring ten
         * children, and BasicDisplay numbers its single output 1.  Comparing
         * the id against NumTargets and then indexing the positional mode-set
         * arrays with it refused every such adapter here, so no VidPn was ever
         * committed, CommittedWidth stayed zero, the shared primary could not
         * be created and win32k bugchecked with VIDEO_DRIVER_INIT_FAILURE.
         * Look the id up; the miniport still receives the id, not the index.
         */
        ActiveTargetIndex = DxgkVidPnTargetIndexFromId(VidPn, ActiveTargetId);
        if (ActiveTargetIndex == MAXULONG)
        {
            DXGKRNL_ERR("DxgkpCommitVidPnToMiniport: path target id %lu names no "
                        "target among the %lu this VidPN describes\n",
                        ActiveTargetId, VidPn->NumTargets);
            return STATUS_GRAPHICS_INVALID_VIDPN_TOPOLOGY;
        }
        /*
         * Paths[0] is the desktop path; the others clone a source to more
         * outputs or drive further sources.  Each must name a declared source
         * and a target this VidPN has a slot for, and no target twice.
         */
        if (VidPn->NumPaths > DXGKP_MAX_PATHS)
            return STATUS_GRAPHICS_INVALID_VIDPN_TOPOLOGY;
        for (i = 1; i < VidPn->NumPaths; i++)
        {
            SIZE_T Other;

            if (VidPn->Paths[i].VidPnSourceId >= VidPn->NumSources ||
                VidPn->Paths[i].VidPnSourceId >= DXGKP_MAX_SOURCES ||
                DxgkVidPnTargetIndexFromId(VidPn, VidPn->Paths[i].VidPnTargetId) == MAXULONG)
            {
                return STATUS_GRAPHICS_INVALID_VIDPN_TOPOLOGY;
            }
            for (Other = 0; Other < i; Other++)
            {
                if (VidPn->Paths[Other].VidPnTargetId == VidPn->Paths[i].VidPnTargetId)
                    return STATUS_GRAPHICS_INVALID_VIDPN_TOPOLOGY;
            }
        }
    }

    /*
     * An empty topology on an adapter that has never committed a path is not
     * a mode set: there is no path to make cofunctional, to time or to
     * remove, and a full miniport may reject an empty constraining VidPn in
     * DxgkDdiEnumVidPnCofuncModality (one answers STATUS_NO_MEMORY).
     * Child status fills the topology in later and the hot-plug rebuild
     * commits the first real path as an added one.
     */
    if (TopologyEmpty && !Adapter->VidPnCommitted && !ForceDodPresentOnlyPath)
    {
        if (!Adapter->MiniportContext->IsDisplayOnlyDriver)
            return DxgkpPrepareHeadlessDesktop(Adapter, VidPn, Result);
        DXGKRNL_TRACE("DxgkpCommitVidPnToMiniport: empty topology, nothing committed yet\n");
        Result->VidPnCommitted = FALSE;
        return STATUS_SUCCESS;
    }

    if (!DxgkBeginKmdTransaction(Adapter))
        return STATUS_DELETE_PENDING;
    KmdTransaction = TRUE;

    DXGKRNL_TRACE("DxgkpCommitVidPnToMiniport: starting mode-set sequence\n");
    DXGKRNL_TRACE("DxgkpCommitVidPnToMiniport: callbacks IsSupportedVidPn=%p "
                  "EnumCofunc=%p CommitVidPn=%p SetTimings=%p "
                  "SetVisibility=%p\n",
                  DXGK_CB(Adapter, DxgkDdiIsSupportedVidPn),
                  DXGK_CB(Adapter, DxgkDdiEnumVidPnCofuncModality),
                  DXGK_CB(Adapter, DxgkDdiCommitVidPn),
                  SetTimingsCallback,
                  DXGK_CB(Adapter, DxgkDdiSetVidPnSourceVisibility));

    if (ForceDodPresentOnlyPath)
    {
        DXGKRNL_TRACE("DxgkpCommitVidPnToMiniport: forcing Win8 DOD present-only path\n");
    }

    /*
     * Step 1: Call IsSupportedVidPn to validate the topology.
     * Skip for Win8-era DOD drivers such as viogpudo. Their VidPN callback
     * expectations still do not match our in-kernel VidPN object model, but
     * they can proceed using the pre-seeded mode sets plus CommitVidPn /
     * PresentDisplayOnly.
     */
    if (DxgkHotPlugWorkCoreCommitAsksSupport(!ForceDodPresentOnlyPath &&
                                                 !SkipDodVidPnNegotiation &&
                                                 !FullMiniportNegotiatesModes &&
                                                 DXGK_CB(Adapter, DxgkDdiIsSupportedVidPn) != NULL,
                                             TopologyEmpty))
    {
        Status = DxgkpAskMiniportIsVidPnSupported(Adapter, VidPn, &VidPnAccepted);
        if (!NT_SUCCESS(Status))
            goto Cleanup;
        /* Recheck support after cofunctional modality has updated the modes. */
    }

    /*
     * Step 2: Call EnumVidPnCofuncModality.
     * This lets the miniport prune the mode sets to only modes it supports,
     * and populate any empty source/target mode sets.
     */
    if (DxgkHotPlugWorkCoreCommitEnumeratesCofuncModality(!ForceDodPresentOnlyPath &&
                                                              !SkipDodVidPnNegotiation &&
                                                              DXGK_CB(Adapter, DxgkDdiEnumVidPnCofuncModality) != NULL,
                                                          TopologyEmpty))
    {
        DXGKARG_ENUMVIDPNCOFUNCMODALITY EnumArgs;
        RtlZeroMemory(&EnumArgs, sizeof(EnumArgs));
        EnumArgs.hConstrainingVidPn = (D3DKMDT_HVIDPN)VidPn;
        EnumArgs.EnumPivotType = D3DKMDT_EPT_NOPIVOT;

        /*
         * A full miniport owns its display timings; dxgkrnl does not.
         *
         * Handing one a VidPN whose target mode set dxgkrnl invented, with a
         * mode already pinned in it, leaves cofunctional modality nothing to
         * enumerate -- this Intel part reads the topology, the path and both
         * pinned modes, creates and assigns and pins nothing, and then refuses
         * the VidPN, because the timing it is being asked to accept is not one
         * it ever advertised.  Clear the target mode set and name the source as
         * the pivot instead: the source mode is pinned (that is the desktop
         * resolution, which is the OS's decision), and the driver is asked to
         * enumerate the target timings that can drive it.  The target mode is
         * then pinned below from the driver's own list.
         *
         * Display-only and basic-display adapters keep the pre-seeded modes:
         * they have no timing tables of their own to enumerate from.
         */
        if (!TopologyEmpty && FullMiniportNegotiatesModes &&
            VidPn->TargetModeSets[ActiveTargetIndex] != NULL)
        {
            PDXGKP_VIDPN_TARGET_MODESET TgtSet = VidPn->TargetModeSets[ActiveTargetIndex];
            BOOLEAN SourcePinned;
            BOOLEAN TransformationsPinned;

            /*
             * Naming the source pivot is a promise that a source mode is
             * pinned, and a driver that keeps the contract will not touch the
             * pivot's mode set.  Keep the promise before making it, or the
             * source mode set stays the synthetic VESA table dxgkrnl invented
             * and the mode pinned out of it below is one the panel may not be
             * able to scan out at all -- which is how a 720x480 Raspberry Pi 3
             * ended up being offered an 800x600 source and refusing the VidPN.
             */
            TransformationsPinned = TRUE;
            for (i = 0; i < VidPn->NumPaths; i++)
            {
                if (!DxgkpVidPnPathScalingIsPinned(&VidPn->Paths[i]) ||
                    !DxgkpVidPnPathRotationIsPinned(&VidPn->Paths[i]))
                {
                    TransformationsPinned = FALSE;
                }
            }
            {
                UINT MonitorWidth, MonitorHeight, DesktopWidth, DesktopHeight;

                (VOID)DxgkVidPnQueryTargetMonitorPreferredSize(VidPn, ActiveTargetId,
                                                               &MonitorWidth, &MonitorHeight);
                DxgkPostDisplayCoreDesktopSourceSize(MonitorWidth, MonitorHeight,
                                                     Adapter->PostDisplayWidth,
                                                     Adapter->PostDisplayHeight,
                                                     &DesktopWidth, &DesktopHeight);
                SourcePinned =
                    TransformationsPinned &&
                    DxgkVidPnEnsurePinnedSourceMode(VidPn, ActiveSourceId,
                                                    DesktopWidth, DesktopHeight);
            }

            DXGKRNL_TRACE("DxgkpCommitVidPnToMiniport: clearing %Iu synthetic target "
                          "modes so the miniport enumerates its own\n", TgtSet->NumModes);
            TgtSet->NumModes = 0;
            TgtSet->PinnedModeId = (UINT)-1;
            TgtSet->NextModeId = 0;
            /* Every other path's output enumerates its own timings too. */
            for (i = 1; i < VidPn->NumPaths; i++)
            {
                ULONG OtherIndex = DxgkVidPnTargetIndexFromId(VidPn, VidPn->Paths[i].VidPnTargetId);

                if (OtherIndex != MAXULONG && VidPn->TargetModeSets[OtherIndex] != NULL)
                {
                    VidPn->TargetModeSets[OtherIndex]->NumModes = 0;
                    VidPn->TargetModeSets[OtherIndex]->PinnedModeId = (UINT)-1;
                    VidPn->TargetModeSets[OtherIndex]->NextModeId = 0;
                }
            }

            if (SourcePinned)
            {
                EnumArgs.EnumPivotType = D3DKMDT_EPT_VIDPNSOURCE;
                EnumArgs.EnumPivot.VidPnSourceId = ActiveSourceId;
                EnumArgs.EnumPivot.VidPnTargetId = ActiveTargetId;
            }
            else
            {
                /*
                 * Nothing authoritative to pin -- no EDID timing and no POST
                 * size, so this adapter did not light the boot display.  Then
                 * dxgkrnl has no desktop mode to hold the driver to, and the
                 * honest request is the one with no pivot at all: enumerate
                 * both sets.  The target set is still cleared above, so the
                 * driver answers with its own timings either way.
                 */
                if (TransformationsPinned)
                {
                    DXGKRNL_WARN("DxgkpCommitVidPnToMiniport: no source mode to pin "
                                 "(POST size %ux%u); asking for cofunctional modality "
                                 "without a pivot\n",
                                 Adapter->PostDisplayWidth,
                                 Adapter->PostDisplayHeight);
                }
            }
        }

        if (!DxgkAcquireKmdCall(Adapter))
        {
            Status = STATUS_DELETE_PENDING;
            goto Cleanup;
        }
        else
        {
            DXGKRNL_TRACE("DxgkpCommitVidPnToMiniport: calling DxgkDdiEnumVidPnCofuncModality\n");
            Status = DXGK_CB(Adapter, DxgkDdiEnumVidPnCofuncModality)(Adapter->MiniportDeviceContext, &EnumArgs);
            DxgkReleaseKmdCall(Adapter);
            DXGKRNL_TRACE("DxgkpCommitVidPnToMiniport: EnumCofuncModality returned 0x%08lX\n",
                          Status);

            if (!NT_SUCCESS(Status))
            {
                DXGKRNL_WARN("DxgkpCommitVidPnToMiniport: EnumCofuncModality failed 0x%08lX\n", Status);
                goto Cleanup;
            }
            if (FullMiniportNegotiatesModes && DxgkpOutputLacksTimings(VidPn))
            {
                Status = DxgkpEnumeratePinnedSources(Adapter, VidPn);
                if (Status == STATUS_DELETE_PENDING || Status == STATUS_DEVICE_REMOVED)
                    goto Cleanup;
            }
            if (FullMiniportNegotiatesModes && VidPn->NumPaths > 1 &&
                VidPn->TargetModeSets[ActiveTargetIndex] != NULL &&
                VidPn->TargetModeSets[ActiveTargetIndex]->NumModes == 0)
            {
                Status = DxgkpEnumerateOutputsAlone(Adapter, VidPn, 1);
                if (!NT_SUCCESS(Status))
                    goto Cleanup;
                DesktopEnumeratedAlone = TRUE;
            }
        }
    }

    if (!TopologyEmpty && FullMiniportNegotiatesModes)
    {
        Status = DxgkpPinSupportedPathTransformations(Adapter, VidPn);
        if (!NT_SUCCESS(Status))
        {
            DXGKRNL_WARN("DxgkpCommitVidPnToMiniport: no supported path "
                         "transformation could be pinned (0x%08lX)\n",
                         Status);
            goto Cleanup;
        }
    }

    /*
     * Step 3: Pin target and source modes.
     *
     * After EnumVidPnCofuncModality, the miniport may have replaced the
     * mode sets with its supported modes.  KMDOD (and many DOD drivers)
     * add a single target mode matching the POST display resolution.
     * Pin the first available target mode, then find a matching source mode.
     */
    if (!TopologyEmpty)
    {
        UINT TargetWidth = 0, TargetHeight = 0;
        UINT DesiredWidth = 0, DesiredHeight = 0;
        UINT SourceWidth = 0, SourceHeight = 0;
        UINT DodDesktopW = 0, DodDesktopH = 0;
        UINT PinnedSourceModeId = (UINT)-1;
        BOOLEAN PreferPostSourceMode = FALSE;
        BOOLEAN PreferClosestPostSourceMode = FALSE;

        /*
         * Prefer the POST resolution for display-only drivers so we stay in
         * sync with the miniport's boot framebuffer when cofunc negotiation
         * is skipped.
         */
        if (VidPn->TargetModeSets[ActiveTargetIndex] != NULL && VidPn->TargetModeSets[ActiveTargetIndex]->NumModes > 0)
        {
            PDXGKP_VIDPN_TARGET_MODESET TgtSet = VidPn->TargetModeSets[ActiveTargetIndex];
            SIZE_T TargetIndex = 0;

            DXGKRNL_TRACE("DxgkpCommitVidPnToMiniport: %u target modes, "
                          "PostDisplay=%ux%u\n",
                          TgtSet->NumModes,
                          Adapter->PostDisplayWidth,
                          Adapter->PostDisplayHeight);
            for (i = 0; i < TgtSet->NumModes && i < 20; i++)
            {
                UINT w, h;
                DxgkpGetTargetModeDimensions(&TgtSet->Modes[i], &w, &h);
                DXGKRNL_TRACE("  target[%u] id=%u %ux%u\n",
                              i, TgtSet->Modes[i].Id, w, h);
            }

            /*
             * A PREFERRED target mode wins, because that is the monitor's own
             * detailed timing as parsed from its EDID -- a real raster the
             * display is known to accept.  Matching the POST size first
             * instead picked whichever synthetic default happened to carry
             * the same width and height, which is a mode dxgkrnl made up.
             */
            BOOLEAN FoundPreferredTarget = FALSE;

            if (RequestedTarget != NULL)
            {
                /* The requested timing came from this miniport's cofunctional
                 * enumeration. Never substitute a different refresh or raster. */
                for (i = 0; i < TgtSet->NumModes; i++)
                {
                    CONST D3DKMDT_VIDEO_SIGNAL_INFO *Signal = &TgtSet->Modes[i].VideoSignalInfo;

                    if (Signal->ActiveSize.cx == RequestedTarget->ActiveSize.cx &&
                        Signal->ActiveSize.cy == RequestedTarget->ActiveSize.cy &&
                        Signal->TotalSize.cx == RequestedTarget->TotalSize.cx &&
                        Signal->TotalSize.cy == RequestedTarget->TotalSize.cy &&
                        Signal->PixelRate == RequestedTarget->PixelRate &&
                        Signal->ScanLineOrdering == RequestedTarget->ScanLineOrdering &&
                        (ULONGLONG)Signal->VSyncFreq.Numerator * RequestedTarget->VSyncFreq.Denominator ==
                            (ULONGLONG)RequestedTarget->VSyncFreq.Numerator * Signal->VSyncFreq.Denominator &&
                        (ULONGLONG)Signal->HSyncFreq.Numerator * RequestedTarget->HSyncFreq.Denominator ==
                            (ULONGLONG)RequestedTarget->HSyncFreq.Numerator * Signal->HSyncFreq.Denominator)
                    {
                        TargetIndex = i;
                        FoundPreferredTarget = TRUE;
                        break;
                    }
                }
                if (!FoundPreferredTarget)
                {
                    Status = STATUS_GRAPHICS_VIDPN_MODALITY_NOT_SUPPORTED;
                    goto Cleanup;
                }
            }

            /*
             * At the hand-off from firmware, keep the timing firmware left
             * running if the driver offers it, so the driver can be asked to
             * preserve that configuration instead of retraining the link.
             */
            if (RequestedTarget == NULL && !Adapter->VidPnCommitted &&
                Adapter->FirmwareTimingValid &&
                ActiveTargetId == Adapter->FirmwareTargetId &&
                DxgkpFirmwareTimingIsPreferred(Adapter, VidPn, ActiveTargetId))
            {
                for (i = 0; i < TgtSet->NumModes; i++)
                {
                    if (DxgkpSignalInfoEqual(&TgtSet->Modes[i].VideoSignalInfo,
                                             &Adapter->FirmwareTargetTiming))
                    {
                        TargetIndex = i;
                        FoundPreferredTarget = TRUE;
                        InheritedTimingPinned = TRUE;
                        break;
                    }
                }
            }
            if (RequestedTarget == NULL && !FoundPreferredTarget && VidPn->KeepsMode[0])
            {
                FoundPreferredTarget = DxgkpFindTargetModeOfSize(TgtSet, VidPn->KeptTiming[0].ActiveSize.cx,
                                                                 VidPn->KeptTiming[0].ActiveSize.cy,
                                                                 &VidPn->KeptTiming[0], &TargetIndex);
            }
            for (i = 0; RequestedTarget == NULL && !FoundPreferredTarget &&
                        i < TgtSet->NumModes; i++)
            {
                if (TgtSet->Modes[i].Preference == D3DKMDT_MP_PREFERRED)
                {
                    TargetIndex = i;
                    FoundPreferredTarget = TRUE;
                    break;
                }
            }

            if (!FoundPreferredTarget)
            {
                /* The driver marked none: the monitor's own timing */
                CONST D3DKMDT_VIDEO_SIGNAL_INFO *Monitor =
                    DxgkVidPnQueryTargetMonitorPreferredTiming(VidPn, ActiveTargetId);

                FoundPreferredTarget = Monitor != NULL &&
                                       DxgkpFindTargetModeOfSize(TgtSet, Monitor->ActiveSize.cx, Monitor->ActiveSize.cy,
                                                                 Monitor, &TargetIndex);
            }

            if (!FoundPreferredTarget &&
                Adapter->PostDisplayWidth > 0 && Adapter->PostDisplayHeight > 0)
            {
                /* No monitor timing to go on; fall back to the POST/GOP size. */
                (VOID)DxgkpFindTargetModeOfSize(TgtSet, Adapter->PostDisplayWidth, Adapter->PostDisplayHeight, NULL, &TargetIndex);
            }
            else if (!FoundPreferredTarget)
            {
                DxgkpFindDefaultTargetMode(TgtSet, &TargetIndex);
            }

            TgtSet->PinnedModeId = TgtSet->Modes[TargetIndex].Id;
            DxgkpGetTargetModeDimensions(&TgtSet->Modes[TargetIndex],
                                         &TargetWidth,
                                         &TargetHeight);
            DXGKRNL_TRACE("DxgkpCommitVidPnToMiniport: pinned target mode id=%u "
                          "(%ux%u)\n", TgtSet->PinnedModeId,
                          TargetWidth, TargetHeight);
        }
        else if (RequestedTarget != NULL)
        {
            Status = STATUS_GRAPHICS_VIDPN_MODALITY_NOT_SUPPORTED;
            goto Cleanup;
        }

        /* A source used as the cofunctional pivot must keep its pinned mode. */
        DesiredWidth = TargetWidth;
        DesiredHeight = TargetHeight;
        if (FullMiniportNegotiatesModes &&
            VidPn->SourceModeSets[ActiveSourceId] != NULL)
        {
            PDXGKP_VIDPN_SOURCE_MODESET SrcSet = VidPn->SourceModeSets[ActiveSourceId];

            for (i = 0; i < SrcSet->NumModes; i++)
            {
                if (SrcSet->Modes[i].Id == SrcSet->PinnedModeId)
                {
                    PinnedSourceModeId = SrcSet->PinnedModeId;
                    DesiredWidth = SrcSet->Modes[i].Format.Graphics.PrimSurfSize.cx;
                    DesiredHeight = SrcSet->Modes[i].Format.Graphics.PrimSurfSize.cy;
                    break;
                }
            }
        }

        /*
         * Display-only driver (viogpudo): the POST/GOP resolution is an
         * unreliable fallback (often 640x480) that does NOT match the real
         * desktop mode win32k/the CDD render at (the EDID/source mode, e.g.
         * 1024x768).  Committing the POST size makes dxgkrnl's primary
         * (CommittedWidth -> MAP_VIDEO_MEMORY -> SharedPrimaryWidth -> every
         * SET_SCANOUT) mismatch GDI's live output, so the scanout alternates
         * two resources and freezes on the boot frame.  Pin the LARGEST
         * advertised source mode (== the EDID preferred == win32k's desktop
         * mode) so the target/source pin, CommittedWidth, the primary surface
         * and every SET_SCANOUT agree at the real resolution.
         */
        if (Adapter->MiniportContext != NULL &&
            Adapter->MiniportContext->IsDisplayOnlyDriver &&
            DxgkVidPnCoreDisplayOnlyTakesLargestSource(
                VidPn->TargetModeSets[ActiveTargetIndex] != NULL ?
                    VidPn->TargetModeSets[ActiveTargetIndex]->NumModes : 0) &&
            VidPn->SourceModeSets[ActiveSourceId] != NULL &&
            VidPn->SourceModeSets[ActiveSourceId]->NumModes > 0)
        {
            PDXGKP_VIDPN_SOURCE_MODESET DodSrc = VidPn->SourceModeSets[ActiveSourceId];
            for (i = 0; i < DodSrc->NumModes; i++)
            {
                UINT cx = (UINT)DodSrc->Modes[i].Format.Graphics.PrimSurfSize.cx;
                UINT cy = (UINT)DodSrc->Modes[i].Format.Graphics.PrimSurfSize.cy;
                if ((ULONGLONG)cx * cy > (ULONGLONG)DodDesktopW * DodDesktopH)
                {
                    DodDesktopW = cx;
                    DodDesktopH = cy;
                }
            }
        }

        if (DodDesktopW > 0 && DodDesktopH > 0)
        {
            DesiredWidth = DodDesktopW;
            DesiredHeight = DodDesktopH;

            /* Re-pin the target to the desktop mode if the set advertises it. */
            if (VidPn->TargetModeSets[ActiveTargetIndex] != NULL)
            {
                PDXGKP_VIDPN_TARGET_MODESET DodTgt = VidPn->TargetModeSets[ActiveTargetIndex];
                BOOLEAN FoundDodTgt = FALSE;
                SIZE_T PinIdx = 0;

                for (i = 0; i < DodTgt->NumModes; i++)
                {
                    UINT tw, th;
                    DxgkpGetTargetModeDimensions(&DodTgt->Modes[i], &tw, &th);
                    if (tw == DodDesktopW && th == DodDesktopH)
                    {
                        DodTgt->PinnedModeId = DodTgt->Modes[i].Id;
                        TargetWidth = tw;
                        TargetHeight = th;
                        FoundDodTgt = TRUE;
                        break;
                    }
                }

                /*
                 * The DOD's target modeset usually carries only the POST
                 * fallback (640x480), not the real desktop mode.  If so, the
                 * committed TARGET (640) disagrees with the SOURCE (1024),
                 * which makes viogpudo build its framebuffer at 640 then
                 * RE-CREATE at 1024 on the size change — recycling virtio
                 * resource ids (0x1<->0x2) so SET_SCANOUT desyncs from the
                 * live present target and the scanout freezes.  Force the
                 * pinned target mode's dimensions to the desktop size so
                 * TARGET==SOURCE==DodDesktop and viogpudo builds the FB ONCE.
                 */
                if (!FoundDodTgt && DodTgt->NumModes > 0)
                {
                    for (i = 0; i < DodTgt->NumModes; i++)
                    {
                        if (DodTgt->Modes[i].Id == DodTgt->PinnedModeId)
                        {
                            PinIdx = i;
                            break;
                        }
                    }
                    DodTgt->Modes[PinIdx].VideoSignalInfo.ActiveSize.cx = DodDesktopW;
                    DodTgt->Modes[PinIdx].VideoSignalInfo.ActiveSize.cy = DodDesktopH;
                    DodTgt->Modes[PinIdx].VideoSignalInfo.TotalSize.cx  = DodDesktopW;
                    DodTgt->Modes[PinIdx].VideoSignalInfo.TotalSize.cy  = DodDesktopH;
                    DodTgt->PinnedModeId = DodTgt->Modes[PinIdx].Id;
                    TargetWidth = DodDesktopW;
                    TargetHeight = DodDesktopH;
                    DXGKRNL_WARN("DxgkpCommitVidPnToMiniport: DOD — forced target "
                                 "mode to %ux%u (was POST fallback)\n",
                                 DodDesktopW, DodDesktopH);
                }
            }

            DXGKRNL_WARN("DxgkpCommitVidPnToMiniport: DOD — committing real desktop "
                         "mode %ux%u instead of POST %ux%u\n",
                         DodDesktopW, DodDesktopH,
                         Adapter->PostDisplayWidth, Adapter->PostDisplayHeight);
        }

        /* POST is a fallback for adapters without full mode negotiation.
         * It must not replace an EDID source mode already used as a pivot. */
        if (!FullMiniportNegotiatesModes && DodDesktopW == 0 &&
            Adapter->PostDisplayWidth > 0 &&
            Adapter->PostDisplayHeight > 0 &&
            VidPn->SourceModeSets[ActiveSourceId] != NULL)
        {
            PDXGKP_VIDPN_SOURCE_MODESET SrcSet = VidPn->SourceModeSets[ActiveSourceId];

            for (i = 0; i < SrcSet->NumModes; i++)
            {
                if ((UINT)SrcSet->Modes[i].Format.Graphics.PrimSurfSize.cx ==
                        Adapter->PostDisplayWidth &&
                    (UINT)SrcSet->Modes[i].Format.Graphics.PrimSurfSize.cy ==
                        Adapter->PostDisplayHeight)
                {
                    PreferPostSourceMode = TRUE;
                    DesiredWidth = Adapter->PostDisplayWidth;
                    DesiredHeight = Adapter->PostDisplayHeight;
                    break;
                }
            }

            if (PreferPostSourceMode &&
                (TargetWidth != DesiredWidth || TargetHeight != DesiredHeight))
            {
                DXGKRNL_WARN("DxgkpCommitVidPnToMiniport: target set pinned %ux%u "
                             "but source set supports POST mode %ux%u; preferring "
                             "POST mode for source commit\n",
                             TargetWidth,
                             TargetHeight,
                             DesiredWidth,
                             DesiredHeight);
            }

            if (!PreferPostSourceMode &&
                (TargetWidth != Adapter->PostDisplayWidth ||
                 TargetHeight != Adapter->PostDisplayHeight))
            {
                PreferClosestPostSourceMode = TRUE;
            }
        }

        /* Pin a source mode matching the desired display resolution. */
        if (VidPn->SourceModeSets[ActiveSourceId] != NULL)
        {
            PDXGKP_VIDPN_SOURCE_MODESET SrcSet = VidPn->SourceModeSets[ActiveSourceId];
            BOOLEAN FoundSource = FALSE;
            SIZE_T BestSourceIndex = (SIZE_T)-1;
            ULONGLONG BestSourceScore = ~0ULL;
            ULONG PinnedFormatRank = MAXULONG;

            C_ASSERT(DXGK_VIDPN_CORE_FORMAT_A8R8G8B8 == D3DDDIFMT_A8R8G8B8);
            C_ASSERT(DXGK_VIDPN_CORE_FORMAT_X8R8G8B8 == D3DDDIFMT_X8R8G8B8);
            for (i = 0; i < SrcSet->NumModes; i++)
            {
                if (!PreferClosestPostSourceMode &&
                    (PinnedSourceModeId == (UINT)-1 ||
                     SrcSet->Modes[i].Id == PinnedSourceModeId) &&
                    (UINT)SrcSet->Modes[i].Format.Graphics.PrimSurfSize.cx == DesiredWidth &&
                    (UINT)SrcSet->Modes[i].Format.Graphics.PrimSurfSize.cy == DesiredHeight)
                {
                    ULONG FormatRank = DxgkVidPnCoreSourceFormatRank((ULONG)SrcSet->Modes[i].Format.Graphics.PixelFormat);

                    if (FormatRank < PinnedFormatRank)
                    {
                        PinnedFormatRank = FormatRank;
                        SrcSet->PinnedModeId = SrcSet->Modes[i].Id;
                        SourceWidth = SrcSet->Modes[i].Format.Graphics.PrimSurfSize.cx;
                        SourceHeight = SrcSet->Modes[i].Format.Graphics.PrimSurfSize.cy;
                        FoundSource = TRUE;
                        DXGKRNL_TRACE("DxgkpCommitVidPnToMiniport: pinned source mode id=%u "
                                      "(%ux%u)\n", SrcSet->PinnedModeId,
                                      SourceWidth, SourceHeight);
                    }
                    if (FormatRank == 0)
                        break;
                    continue;
                }

                if (Adapter->PostDisplayWidth > 0 && Adapter->PostDisplayHeight > 0)
                {
                    UINT CandidateWidth =
                        (UINT)SrcSet->Modes[i].Format.Graphics.PrimSurfSize.cx;
                    UINT CandidateHeight =
                        (UINT)SrcSet->Modes[i].Format.Graphics.PrimSurfSize.cy;
                    ULONGLONG WidthDelta =
                        (CandidateWidth > Adapter->PostDisplayWidth)
                            ? (ULONGLONG)(CandidateWidth - Adapter->PostDisplayWidth)
                            : (ULONGLONG)(Adapter->PostDisplayWidth - CandidateWidth);
                    ULONGLONG HeightDelta =
                        (CandidateHeight > Adapter->PostDisplayHeight)
                            ? (ULONGLONG)(CandidateHeight - Adapter->PostDisplayHeight)
                            : (ULONGLONG)(Adapter->PostDisplayHeight - CandidateHeight);
                    ULONGLONG Score = (WidthDelta << 20) +
                                      (HeightDelta << 8) +
                                      WidthDelta + HeightDelta;

                    if (Score < BestSourceScore)
                    {
                        BestSourceScore = Score;
                        BestSourceIndex = i;
                    }
                }
            }

            if (!FoundSource && RequestedTarget == NULL &&
                BestSourceIndex != (SIZE_T)-1 &&
                Adapter->PostDisplayWidth > 0 &&
                Adapter->PostDisplayHeight > 0)
            {
                SrcSet->PinnedModeId = SrcSet->Modes[BestSourceIndex].Id;
                SourceWidth =
                    (UINT)SrcSet->Modes[BestSourceIndex].Format.Graphics.PrimSurfSize.cx;
                SourceHeight =
                    (UINT)SrcSet->Modes[BestSourceIndex].Format.Graphics.PrimSurfSize.cy;
                FoundSource = TRUE;

                DXGKRNL_WARN("DxgkpCommitVidPnToMiniport: source mode %ux%u "
                             "%s; using closest source mode %ux%u for POST size "
                             "%ux%u\n",
                             DesiredWidth,
                             DesiredHeight,
                             PreferClosestPostSourceMode
                                 ? "discarded by target selection"
                                 : "unavailable",
                             SourceWidth,
                             SourceHeight,
                             Adapter->PostDisplayWidth,
                             Adapter->PostDisplayHeight);
            }

            if (!FoundSource && RequestedTarget != NULL)
            {
                Status = STATUS_GRAPHICS_VIDPN_MODALITY_NOT_SUPPORTED;
                goto Cleanup;
            }
            if (!FoundSource && SrcSet->NumModes > 0)
            {
                SrcSet->PinnedModeId = SrcSet->Modes[0].Id;
                SourceWidth  = SrcSet->Modes[0].Format.Graphics.PrimSurfSize.cx;
                SourceHeight = SrcSet->Modes[0].Format.Graphics.PrimSurfSize.cy;
                DXGKRNL_WARN("DxgkpCommitVidPnToMiniport: no matching source mode, "
                             "using first (%ux%u)\n", SourceWidth, SourceHeight);
            }

            if (DesiredWidth != 0 && DesiredHeight != 0 &&
                (DesiredWidth != SourceWidth || DesiredHeight != SourceHeight))
            {
                DXGKRNL_WARN("DxgkpCommitVidPnToMiniport: path requires source mode "
                             "%ux%u but selected %ux%u; using selected source mode "
                             "for commit\n",
                             DesiredWidth, DesiredHeight, SourceWidth, SourceHeight);
            }
        }

        /* Store the committed resolution for MAP_VIDEO_MEMORY and present. */
        NewCommittedWidth = SourceWidth;
        NewCommittedHeight = SourceHeight;
    }
    else
    {
        NewCommittedWidth = 0;
        NewCommittedHeight = 0;
    }

    /*
     * Step 3a: the other paths.  A path on the desktop source clones the
     * desktop to another output; a path on another source is a further
     * output the miniport recommended.  With the desktop path and source
     * pinned, a full miniport is asked for cofunctional modality again, so
     * the remaining outputs are offered only timings that can run alongside
     * them; their timings are pinned from what it leaves.
     */
    if (!TopologyEmpty && VidPn->NumPaths > 1)
    {
        if (FullMiniportNegotiatesModes && !ForceDodPresentOnlyPath &&
            DXGK_CB(Adapter, DxgkDdiEnumVidPnCofuncModality) != NULL)
        {
            DXGKARG_ENUMVIDPNCOFUNCMODALITY EnumArgs;

            RtlZeroMemory(&EnumArgs, sizeof(EnumArgs));
            EnumArgs.hConstrainingVidPn = (D3DKMDT_HVIDPN)VidPn;
            EnumArgs.EnumPivotType = D3DKMDT_EPT_VIDPNSOURCE;
            EnumArgs.EnumPivot.VidPnSourceId = ActiveSourceId;
            EnumArgs.EnumPivot.VidPnTargetId = ActiveTargetId;
            if (!DxgkAcquireKmdCall(Adapter))
            {
                Status = STATUS_DELETE_PENDING;
                goto Cleanup;
            }
            Status = DXGK_CB(Adapter, DxgkDdiEnumVidPnCofuncModality)(Adapter->MiniportDeviceContext, &EnumArgs);
            DxgkReleaseKmdCall(Adapter);
            if (!NT_SUCCESS(Status))
            {
                DXGKRNL_WARN("DxgkpCommitVidPnToMiniport: cofunctional modality for %Iu "
                             "paths failed 0x%08lX\n", VidPn->NumPaths, Status);
                /* DxgkDdiIsSupportedVidPn still judges the modes listed for each output alone */
                if (!DesktopEnumeratedAlone || Status == STATUS_DELETE_PENDING || Status == STATUS_DEVICE_REMOVED)
                    goto Cleanup;
            }
            if (DxgkpOutputLacksTimings(VidPn))
            {
                Status = DxgkpEnumerateOutputsAlone(Adapter, VidPn, VidPn->NumPaths);
                if (!NT_SUCCESS(Status))
                    goto Cleanup;
            }
        }
        for (i = 1; i < VidPn->NumPaths; i++)
        {
            D3DDDI_VIDEO_PRESENT_SOURCE_ID PathSource = VidPn->Paths[i].VidPnSourceId;
            BOOLEAN Clone = PathSource == ActiveSourceId;
            UINT PathWidth, PathHeight;

            if (!DxgkpPinExtraPathTargetMode(VidPn, VidPn->Paths[i].VidPnTargetId,
                                             Clone ? NewCommittedWidth : 0,
                                             Clone ? NewCommittedHeight : 0,
                                             VidPn->KeepsMode[i] ? &VidPn->KeptTiming[i] : NULL,
                                             &PathWidth, &PathHeight))
            {
                DXGKRNL_WARN("DxgkpCommitVidPnToMiniport: output %u offers no timing\n",
                             VidPn->Paths[i].VidPnTargetId);
                Status = STATUS_GRAPHICS_VIDPN_MODALITY_NOT_SUPPORTED;
                goto Cleanup;
            }
            if (!Clone && !VidPn->KeepsMode[i])
                DxgkpPinExtraSourceMode(VidPn, PathSource, PathWidth, PathHeight);
            DXGKRNL_TRACE("DxgkpCommitVidPnToMiniport: path %Iu source %u target %u "
                          "pinned %ux%u%s\n", i, PathSource, VidPn->Paths[i].VidPnTargetId,
                          PathWidth, PathHeight, Clone ? " (clone)" : "");
        }
        if (FullMiniportNegotiatesModes)
        {
            Status = DxgkpPinSupportedPathTransformations(Adapter, VidPn);
            if (!NT_SUCCESS(Status))
                goto Cleanup;
        }
    }

    if (!TopologyEmpty && FullMiniportNegotiatesModes && !ForceDodPresentOnlyPath &&
        DXGK_CB(Adapter, DxgkDdiEnumVidPnCofuncModality) != NULL)
    {
        Status = DxgkpPinPathScalingForPinnedModes(Adapter, VidPn);
        if (!NT_SUCCESS(Status))
        {
            DXGKRNL_WARN("DxgkpCommitVidPnToMiniport: no scaling for the pinned modes (0x%08lX)\n", Status);
            goto Cleanup;
        }
    }

    /* A path without a pinned timing is nothing a driver can set */
    for (i = 0; !TopologyEmpty && FullMiniportNegotiatesModes && i < VidPn->NumPaths; i++)
    {
        ULONG PathTarget = DxgkVidPnTargetIndexFromId(VidPn, VidPn->Paths[i].VidPnTargetId);

        if (PathTarget == MAXULONG || VidPn->TargetModeSets[PathTarget] == NULL ||
            VidPn->TargetModeSets[PathTarget]->NumModes == 0 ||
            VidPn->TargetModeSets[PathTarget]->PinnedModeId == (UINT)-1)
        {
            DXGKRNL_WARN("DxgkpCommitVidPnToMiniport: output %u has no timing; nothing is set\n",
                         VidPn->Paths[i].VidPnTargetId);
            Status = STATUS_GRAPHICS_VIDPN_MODALITY_NOT_SUPPORTED;
            goto Cleanup;
        }
    }

    /*
     * Step 3b: ask again, now that the driver has made the VidPN cofunctional
     * and the pinned modes come from the sets the driver itself left behind.
     * This is the answer that decides the mode set; a driver that still says
     * no cannot be handed timings.
     */
    if (DxgkHotPlugWorkCoreCommitAsksSupport((!VidPnAccepted || FullMiniportNegotiatesModes) &&
                                                 !ForceDodPresentOnlyPath &&
                                                 !SkipDodVidPnNegotiation &&
                                                 DXGK_CB(Adapter, DxgkDdiIsSupportedVidPn) != NULL,
                                             TopologyEmpty))
    {
        Status = DxgkpAskMiniportIsVidPnSupported(Adapter, VidPn, &VidPnAccepted);
        if (!NT_SUCCESS(Status))
            goto Cleanup;
        if (!VidPnAccepted)
        {
            Status = STATUS_GRAPHICS_INVALID_VIDPN_TOPOLOGY;
            goto Cleanup;
        }
        DXGKRNL_TRACE("DxgkpCommitVidPnToMiniport: miniport accepted the VidPN after "
                      "cofunctional modality\n");
    }

    /*
     * Step 4: WDDM 2.3 replaced CommitVidPn with SetTimingsFromVidPn.
     * Send one exact per-target record for this single-path implementation,
     * including a removal record when the functional topology is empty.
     */
    /* Whichever DDI commits it, the path carries the source's gamma; a mode
     * set without it resets the source to identity. */
    /* Each source's first path carries its gamma. */
    for (i = 0; !TopologyEmpty && i < VidPn->NumPaths; i++)
    {
        SIZE_T Other;

        for (Other = 0; Other < i; Other++)
        {
            if (VidPn->Paths[Other].VidPnSourceId == VidPn->Paths[i].VidPnSourceId)
                break;
        }
        if (Other == i)
            DxgkpLoadSourceGamma(Adapter, VidPn->Paths[i].VidPnSourceId, &VidPn->Paths[i].GammaRamp);
    }

    if (!ForceDodPresentOnlyPath && UseSetTimings)
    {
        DXGKARG_SETTIMINGSFROMVIDPN TimingArgs;
        DXGK_SET_TIMING_RESULTS TimingResults;
        DXGK_SET_TIMING_PATH_INFO TimingPaths[DXGKP_MAX_PATHS + DXGKP_MAX_COMMITTED_TARGETS];
        ULONG TimingCount = 0;
        ULONG Old;

        C_ASSERT(DXGKP_MAX_COMMITTED_TARGETS >= DXGKP_MAX_PATHS);
        RtlZeroMemory(&TimingArgs, sizeof(TimingArgs));
        RtlZeroMemory(&TimingResults, sizeof(TimingResults));
        RtlZeroMemory(TimingPaths, sizeof(TimingPaths));

        /*
         * One record per path, added or modified against what the miniport
         * has timings for now, and a removal record for every output that
         * had a timing and is not in this topology.
         */
        for (i = 0; !TopologyEmpty && i < VidPn->NumPaths; i++)
        {
            DXGK_SET_TIMING_PATH_INFO *Timing = &TimingPaths[TimingCount++];
            D3DDDI_VIDEO_PRESENT_TARGET_ID TargetId = VidPn->Paths[i].VidPnTargetId;
            BOOLEAN WasTimed = FALSE;

            for (Old = 0; Old < Adapter->CommittedTargetCount; Old++)
            {
                /* A target whose link failed is timed as a new one */
                if (Adapter->CommittedTargetIds[Old] == TargetId && !Adapter->CommittedLinkFailed[Old])
                    WasTimed = TRUE;
            }
            Timing->VidPnTargetId = TargetId;
            /* HDR where it was asked for and the whole chain carries it. */
            if (DxgkpAdvancedColorRequested(Adapter, TargetId) &&
                DxgkpTargetCanDriveHdr(Adapter, VidPn, TargetId, &Timing->SelectedWireFormat))
            {
                Timing->OutputWireColorSpace = D3DDDI_OUTPUT_WIRE_COLOR_SPACE_G2084_P2020;
            }
            else
            {
                Timing->OutputWireColorSpace = D3DDDI_OUTPUT_WIRE_COLOR_SPACE_G22_P709;
                Timing->SelectedWireFormat = DxgkpSelectTimingWireFormat(VidPn, TargetId);
            }
            Timing->Input.VidPnPathUpdates = WasTimed ? DXGK_PATH_UPDATE_MODIFIED : DXGK_PATH_UPDATE_ADDED;
            Timing->Input.Active = 1;
            Timing->Input.IgnoreConnectivity = 1;
            /* Only when the path carries the very timing the driver
             * described as inherited from firmware: asking it to preserve
             * anything else would leave it guessing what "inherited" means. */
            Timing->Input.PreserveInherited = (i == 0 && InheritedTimingPinned) ? 1 : 0;
            if (Timing->Input.PreserveInherited &&
                DxgkPostDisplayCoreFirmwareWireFormatUsable(Adapter->FirmwareWireFormat,
                                                            DxgkpPinnedWireFormats(VidPn, TargetId)))
            {
                Timing->SelectedWireFormat = Adapter->FirmwareWireFormat;
            }
        }
        for (Old = 0; Old < Adapter->CommittedTargetCount; Old++)
        {
            BOOLEAN Kept = FALSE;

            for (i = 0; !TopologyEmpty && i < VidPn->NumPaths; i++)
            {
                if (VidPn->Paths[i].VidPnTargetId == Adapter->CommittedTargetIds[Old])
                    Kept = TRUE;
            }
            if (Kept)
                continue;
            TimingPaths[TimingCount].VidPnTargetId = Adapter->CommittedTargetIds[Old];
            TimingPaths[TimingCount].OutputWireColorSpace = D3DDDI_OUTPUT_WIRE_COLOR_SPACE_G22_P709;
            /* A removal record carries no timing, so its format is moot. */
            TimingPaths[TimingCount].SelectedWireFormat.Rgb = D3DKMDT_BITS_PER_COMPONENT_08;
            TimingPaths[TimingCount].Input.VidPnPathUpdates = DXGK_PATH_UPDATE_REMOVED;
            TimingPaths[TimingCount].Input.Active = 0;
            TimingPaths[TimingCount].Input.IgnoreConnectivity = 1;
            TimingCount++;
        }
        /* The first commit of an empty topology still removes the target
         * firmware left lit, as the single-path version did. */
        if (TimingCount == 0)
        {
            TimingPaths[0].VidPnTargetId = ActiveTargetId;
            TimingPaths[0].OutputWireColorSpace = D3DDDI_OUTPUT_WIRE_COLOR_SPACE_G22_P709;
            TimingPaths[0].SelectedWireFormat.Rgb = D3DKMDT_BITS_PER_COMPONENT_08;
            TimingPaths[0].Input.VidPnPathUpdates = DXGK_PATH_UPDATE_REMOVED;
            TimingPaths[0].Input.IgnoreConnectivity = 1;
            TimingCount = 1;
        }

        TimingArgs.hFunctionalVidPn = (D3DKMDT_HVIDPN)VidPn;
        TimingArgs.SetFlags.Value = 0;
        TimingArgs.pResultsFlags = &TimingResults;
        TimingArgs.PathCount = TimingCount;
        TimingArgs.pSetTimingPathInfo = TimingPaths;

        DXGKRNL_TRACE("DxgkpCommitVidPnToMiniport: calling "
                      "DxgkDdiSetTimingsFromVidPn (hVidPn=%p records=%lu)\n",
                      TimingArgs.hFunctionalVidPn, TimingCount);
        if (!DxgkAcquireKmdCall(Adapter))
        {
            Status = STATUS_DELETE_PENDING;
            goto Cleanup;
        }
        _SEH2_TRY
        {
            Status = SetTimingsCallback(
                         Adapter->MiniportDeviceContext,
                         &TimingArgs);
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            Status = _SEH2_GetExceptionCode();
            DXGKRNL_ERR("DxgkpCommitVidPnToMiniport: "
                        "SetTimingsFromVidPn faulted 0x%08lX\n",
                        Status);
        }
        _SEH2_END;
        DxgkReleaseKmdCall(Adapter);

        if (!NT_SUCCESS(Status))
        {
            DXGKRNL_ERR("DxgkpCommitVidPnToMiniport: "
                        "SetTimingsFromVidPn failed 0x%08lX\n",
                        Status);
            MiniportModeSetFailed = TRUE;
            goto Cleanup;
        }
        for (Old = 0; Old < TimingCount; Old++)
        {
            if ((TimingPaths[Old].OutputFlags & ~1UL) != 0)
                break;
        }
        if ((TimingResults.Value & ~1UL) != 0 || Old != TimingCount)
        {
            DXGKRNL_ERR("DxgkpCommitVidPnToMiniport: miniport returned "
                        "reserved timing result bits (results=0x%08X)\n",
                        TimingResults.Value);
            Status = STATUS_DATA_ERROR;
            goto Cleanup;
        }
        /* The miniport now has timings for exactly these outputs. */
        Adapter->CommittedTargetCount = 0;
        for (i = 0; !TopologyEmpty && i < VidPn->NumPaths; i++)
        {
            ASSERT(TimingPaths[i].VidPnTargetId == VidPn->Paths[i].VidPnTargetId);
            Adapter->CommittedLinkFailed[Adapter->CommittedTargetCount] =
                TimingPaths[i].TargetState.ConnectionStatus == LinkConfigurationFailed;
            Adapter->CommittedTargetIds[Adapter->CommittedTargetCount++] = VidPn->Paths[i].VidPnTargetId;
        }
        DxgkpRecordCommittedMultisampling(Adapter, VidPn, TopologyEmpty);
        DxgkpRecordAdvancedColor(Adapter, VidPn, TopologyEmpty, TimingPaths, TimingCount);
        if (TimingResults.ConnectionStatusChanges)
        {
            /* The driver queued connection changes.  The rebuild worker
             * drains them through DxgkDdiQueryConnectionChange only when
             * this is set; otherwise it rebuilds from stale state. */
            (VOID)DxgkVidPnQueueConnectionChangeDrain(Adapter);
        }

        {
            BOOLEAN AnyLinkFailed = FALSE;

            for (i = 0; !TopologyEmpty && i < VidPn->NumPaths; i++)
            {
                if (TimingPaths[i].TargetState.ConnectionStatus != LinkConfigurationFailed)
                    continue;
                AnyLinkFailed = TRUE;
                DxgkpRequestLinkRetrain(Adapter, TimingPaths[i].VidPnTargetId);
                /* A timing the caller asked for by name cannot be delivered,
                 * so fail and let it restore the previous mode.  Any other
                 * commit -- at start, on hot-plug, as a recommit -- is kept,
                 * and the retry finds a timing the link can carry; failing
                 * the initial commit would abandon the adapter start. */
                if (i == 0 && RequestedTarget != NULL)
                {
                    MiniportModeSetFailed = TRUE;
                    Status = STATUS_GRAPHICS_MODE_NOT_IN_MODESET;
                    goto Cleanup;
                }
            }
            /* Every link came up; a later failure starts a fresh count. */
            if (!TopologyEmpty && !AnyLinkFailed)
                InterlockedExchange(&Adapter->LinkRetrainAttempts, 0);
        }
    }
    else if (!ForceDodPresentOnlyPath &&
             DXGK_CB(Adapter, DxgkDdiCommitVidPn) != NULL)
    {
        DXGKARG_COMMITVIDPN CommitArgs;
        PDXGKVMM_ALLOCATION PrimaryAllocation = NULL;
        RtlZeroMemory(&CommitArgs, sizeof(CommitArgs));
        CommitArgs.hFunctionalVidPn = (D3DKMDT_HVIDPN)VidPn;
        CommitArgs.AffectedVidPnSourceId = ActiveSourceId;
        /* A topology over several sources changes all of them at once. */
        for (i = 1; !TopologyEmpty && i < VidPn->NumPaths; i++)
        {
            if (VidPn->Paths[i].VidPnSourceId != ActiveSourceId)
                CommitArgs.AffectedVidPnSourceId = D3DDDI_ID_ALL;
        }
        CommitArgs.MonitorConnectivityChecks = D3DKMDT_MCC_IGNORE;
        CommitArgs.hPrimaryAllocation = NULL;
        if (!TopologyEmpty &&
            Adapter->SharedPrimaryAllocationHandle != NULL &&
            CommitArgs.AffectedVidPnSourceId == Adapter->SharedPrimaryVidPnSourceId &&
            Adapter->SharedPrimaryWidth == NewCommittedWidth &&
            Adapter->SharedPrimaryHeight == NewCommittedHeight &&
            NT_SUCCESS(DxgkVidMmReferenceAllocation(Adapter->SharedPrimaryAllocationHandle,
                                                    Adapter,
                                                    NULL,
                                                    &PrimaryAllocation)))
        {
            CommitArgs.hPrimaryAllocation = PrimaryAllocation->MiniportHandle;
        }
        CommitArgs.Flags.PathPowerTransition = 0;
        CommitArgs.Flags.PathPoweredOff = 0;

        DXGKRNL_TRACE("DxgkpCommitVidPnToMiniport: calling DxgkDdiCommitVidPn "
                      "(hVidPn=%p)\n", CommitArgs.hFunctionalVidPn);
        if (!DxgkAcquireKmdCall(Adapter))
        {
            if (PrimaryAllocation != NULL)
                DxgkVidMmDereferenceAllocation(PrimaryAllocation);
            Status = STATUS_DELETE_PENDING;
            goto Cleanup;
        }
        Status = DXGK_CB(Adapter, DxgkDdiCommitVidPn)(
                     Adapter->MiniportDeviceContext,
                     &CommitArgs);
        DxgkReleaseKmdCall(Adapter);
        if (PrimaryAllocation != NULL)
            DxgkVidMmDereferenceAllocation(PrimaryAllocation);
        DXGKRNL_TRACE("DxgkpCommitVidPnToMiniport: CommitVidPn returned 0x%08lX\n",
                      Status);

        if (!NT_SUCCESS(Status))
        {
            DXGKRNL_ERR("DxgkpCommitVidPnToMiniport: CommitVidPn failed 0x%08lX\n",
                        Status);
            MiniportModeSetFailed = TRUE;
            goto Cleanup;
        }
        Adapter->CommittedTargetCount = 0;
        RtlZeroMemory(Adapter->CommittedLinkFailed, sizeof(Adapter->CommittedLinkFailed));
        for (i = 0; !TopologyEmpty && i < VidPn->NumPaths; i++)
            Adapter->CommittedTargetIds[Adapter->CommittedTargetCount++] = VidPn->Paths[i].VidPnTargetId;
        if (TopologyEmpty)
        {
            InterlockedExchange(&Adapter->ScanoutModeChangePending, 0);
        }
        else
        {
            for (i = 0; i < VidPn->NumPaths; i++)
            {
                D3DDDI_VIDEO_PRESENT_SOURCE_ID SourceId = VidPn->Paths[i].VidPnSourceId;
                PDXGKP_VIDPN_SOURCE_MODESET SourceSet;
                SIZE_T Mode;

                if (SourceId >= 32 || SourceId >= DXGKP_MAX_SOURCES)
                    continue;
                InterlockedAnd(&Adapter->ScanoutModeChangePending, ~(LONG)(1UL << SourceId));
                SourceSet = VidPn->SourceModeSets[SourceId];
                if (SourceSet == NULL || SourceSet->PinnedModeId == (UINT)-1)
                    continue;
                for (Mode = 0; Mode < SourceSet->NumModes; Mode++)
                {
                    if (SourceSet->Modes[Mode].Id != SourceSet->PinnedModeId ||
                        SourceSet->Modes[Mode].Type != D3DKMDT_RMT_GRAPHICS)
                    {
                        continue;
                    }
                    Adapter->ScanoutModeChangeWidth[SourceId] =
                        SourceSet->Modes[Mode].Format.Graphics.PrimSurfSize.cx;
                    Adapter->ScanoutModeChangeHeight[SourceId] =
                        SourceSet->Modes[Mode].Format.Graphics.PrimSurfSize.cy;
                    InterlockedOr(&Adapter->ScanoutModeChangePending, (LONG)(1UL << SourceId));
                    break;
                }
            }
        }
        DxgkpRecordCommittedMultisampling(Adapter, VidPn, TopologyEmpty);
        /* CommitVidPn has no output colour space: SDR. */
        DxgkpRecordAdvancedColor(Adapter, VidPn, TopologyEmpty, NULL, 0);
        Status = STATUS_SUCCESS;
    }
    else
    {
        /*
         * DOD drivers (viogpudo) may not implement CommitVidPn.
         * Call SystemDisplayEnable to initialize the GPU display.
         * This tells the miniport to create the 2D resource, map the
         * framebuffer, and set scanout — enabling PresentDisplayOnly.
         */
        DXGKRNL_TRACE("DxgkpCommitVidPnToMiniport: no CommitVidPn — "
                      "DOD present-only path\n");

        /*
         * Use the POST display resolution for DOD present-only drivers.
         * viogpudo's StartDevice already initialized the display from the
         * POST framebuffer via DxgkCbAcquirePostDisplayOwnership.
         */
        if (NewCommittedWidth == 0 &&
            Adapter->PostDisplayWidth > 0 && Adapter->PostDisplayHeight > 0)
        {
            NewCommittedWidth = Adapter->PostDisplayWidth;
            NewCommittedHeight = Adapter->PostDisplayHeight;
        }
    }

    if (!ForceDodPresentOnlyPath && !TopologyEmpty)
    {
        for (i = 0; i < VidPn->NumPaths; i++)
        {
            D3DDDI_VIDEO_PRESENT_SOURCE_ID SourceId = VidPn->Paths[i].VidPnSourceId;

            if (SourceId < RTL_NUMBER_OF(Adapter->ScanoutModeSetGeneration))
            {
                D3DDDIFORMAT Format;
                LONG64 Size = DxgkpPinnedScanoutSize(VidPn, SourceId, &Format);
                InterlockedExchange64(&Adapter->ScanoutSourceSize[SourceId], Size);
                InterlockedExchange(&Adapter->ScanoutSourceFormat[SourceId], Format);
                InterlockedIncrement64(&Adapter->ScanoutModeSetGeneration[SourceId]);
                DxgkpFlipStop(Adapter, SourceId);
            }
        }
    }

    /* The new mode's primary is programmed before the source becomes visible. */
    if (!ForceDodPresentOnlyPath && !TopologyEmpty)
    {
        for (i = 0; i < VidPn->NumPaths; i++)
        {
            D3DDDI_VIDEO_PRESENT_SOURCE_ID SourceId = VidPn->Paths[i].VidPnSourceId;

            if (SourceId < 32 &&
                (InterlockedCompareExchange(&Adapter->ScanoutModeChangePending, 0, 0) & (LONG)(1UL << SourceId)) &&
                DxgkVidPnGetCompositorGeneration(Adapter, SourceId) == 0)
            {
                (VOID)DxgkPresentApplyPendingModeChange(Adapter, SourceId);
            }
        }
    }

    /*
     * Step 5: Call SetVidPnSourceVisibility to make the display visible.
     * Only call after a full timing/commit transaction; DOD drivers do not
     * have the same framebuffer state contract.
     */
    if (!ForceDodPresentOnlyPath &&
        DXGK_CB(Adapter, DxgkDdiSetVidPnSourceVisibility) != NULL)
    {
        DXGKARG_SETVIDPNSOURCEVISIBILITY VisArgs;
        NTSTATUS VisibilityStatus;
        SIZE_T PathIndex;

        /* Every source the topology drives, once. */
        for (PathIndex = 0; PathIndex < max(VidPn->NumPaths, (SIZE_T)1); PathIndex++)
        {
            SIZE_T Other;

            if (!TopologyEmpty)
            {
                for (Other = 0; Other < PathIndex; Other++)
                {
                    if (VidPn->Paths[Other].VidPnSourceId == VidPn->Paths[PathIndex].VidPnSourceId)
                        break;
                }
                if (Other != PathIndex)
                    continue;
            }
            RtlZeroMemory(&VisArgs, sizeof(VisArgs));
            VisArgs.VidPnSourceId = TopologyEmpty ? ActiveSourceId : VidPn->Paths[PathIndex].VidPnSourceId;
            VisArgs.Visible = TopologyEmpty ? FALSE : TRUE;
            if (VisArgs.VidPnSourceId < 32 && !VisArgs.Visible)
                DxgkPresentHideSource(Adapter, VisArgs.VidPnSourceId);
            /* TODO: defer every SetTimingsFromVidPn activation and present the CDD primary of unowned sources (Win11 SetVidPnSourceActive) */
            if (VisArgs.Visible && UseSetTimings && VisArgs.VidPnSourceId < 32 &&
                DxgkPresentDeferVisibility(Adapter, VisArgs.VidPnSourceId))
            {
                DXGKRNL_TRACE("DxgkpCommitVidPnToMiniport: source %u becomes visible with its first frame\n",
                              VisArgs.VidPnSourceId);
                continue;
            }
            if (!DxgkAcquireKmdCall(Adapter))
                break;
            DXGKRNL_TRACE("DxgkpCommitVidPnToMiniport: calling SetVidPnSourceVisibility(%u)\n",
                          VisArgs.VidPnSourceId);
            VisibilityStatus = DXGK_CB(Adapter, DxgkDdiSetVidPnSourceVisibility)(Adapter->MiniportDeviceContext, &VisArgs);
            DxgkReleaseKmdCall(Adapter);
            if (!NT_SUCCESS(VisibilityStatus))
            {
                /* CommitVidPn already made the topology functional.  Visibility
                 * is a separate best-effort state transition and cannot turn a
                 * completed hardware commit into an uncommitted transaction. */
                DXGKRNL_WARN("DxgkpCommitVidPnToMiniport: SetVisibility(%u) failed 0x%08lX\n",
                             VisArgs.VidPnSourceId, VisibilityStatus);
            }
            if (TopologyEmpty)
                break;
        }
    }

    Result->CommittedWidth = NewCommittedWidth;
    Result->CommittedHeight = NewCommittedHeight;
    Result->VidPnCommitted = TRUE;
    Adapter->DisplayCommitFailed = FALSE;

    /* The monitor on each committed target may be a different one. */
    for (i = 0; !TopologyEmpty && i < VidPn->NumPaths; i++)
        DxgkpReportTargetColorimetry(Adapter, VidPn->Paths[i].VidPnTargetId);

    if (TopologyEmpty && !Adapter->MiniportContext->IsDisplayOnlyDriver)
    {
        Status = DxgkpPrepareHeadlessDesktop(Adapter, VidPn, Result);
        goto Cleanup;
    }

    DXGKRNL_TRACE("DxgkpCommitVidPnToMiniport: mode-set complete (%ux%u)\n", Result->CommittedWidth, Result->CommittedHeight);
    Status = STATUS_SUCCESS;

Cleanup:
    if (KmdTransaction)
        DxgkEndKmdTransaction(Adapter);
    if (MiniportModeSetFailed)
    {
        (VOID)DxgkCollectAdapterDiagnosticInfo(
                  Adapter,
                  DXGK_DI_BLACKSCREEN);
    }
    return Status;
}

NTSTATUS
DxgkpDisplayCommitVidPnCandidate(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ D3DKMDT_HVIDPN hVidPn,
    _Out_ PDXGKP_DISPLAY_COMMIT_RESULT Result)
{
    return DxgkpDisplayCommitVidPnCandidateWithTarget(Adapter, hVidPn, NULL, Result);
}

NTSTATUS
DxgkpDisplayCommitVidPnWhileSharedPrimaryLocked(
    _In_ PDXGKRNL_ADAPTER Adapter)
{
    D3DKMDT_HVIDPN hVidPn;
    DXGKP_DISPLAY_COMMIT_RESULT Result;
    NTSTATUS Status;

    PAGED_CODE();
    if (Adapter == NULL)
        return STATUS_INVALID_PARAMETER;
    DxgkpBeginSharedSurfaceMutationLocked(Adapter);
    ASSERT(KeGetCurrentIrql() < DISPATCH_LEVEL);

    (VOID)KeWaitForSingleObject(&Adapter->VidPnMutex, Executive, KernelMode, FALSE, NULL);
    hVidPn = (D3DKMDT_HVIDPN)Adapter->VidPn;
    if (!DxgkVidPnReference(hVidPn))
        hVidPn = NULL;
    KeReleaseMutex(&Adapter->VidPnMutex, FALSE);
    Status = hVidPn != NULL ? DxgkpDisplayCommitVidPnCandidate(Adapter, hVidPn, &Result) : STATUS_INVALID_PARAMETER;
    if (NT_SUCCESS(Status))
    {
        (VOID)KeWaitForSingleObject(&Adapter->VidPnMutex, Executive, KernelMode, FALSE, NULL);
        if ((D3DKMDT_HVIDPN)Adapter->VidPn == hVidPn)
        {
            Adapter->CommittedWidth = Result.CommittedWidth;
            Adapter->CommittedHeight = Result.CommittedHeight;
            Adapter->VidPnCommitted = Result.VidPnCommitted;
            Adapter->HeadlessDesktop = Result.HeadlessDesktop;
            DxgkVidPnPublishVsyncTargetMap(Adapter, Result.VidPnCommitted ? hVidPn : NULL);
        }
        else
            Status = STATUS_RETRY;
        KeReleaseMutex(&Adapter->VidPnMutex, FALSE);
    }
    if (hVidPn != NULL)
        DxgkVidPnDestroy(hVidPn);
    if (NT_SUCCESS(Status))
        DxgkpDisplayPublishInitialMode(Adapter, FALSE);
    Adapter->DisplayCommitFailed = !NT_SUCCESS(Status);
    DxgkpEndSharedSurfaceMutationLocked(Adapter);
    return Status;
}

NTSTATUS
DxgkDisplayCommitVidPn(
    _In_ PDXGKRNL_ADAPTER Adapter)
{
    NTSTATUS Status;

    PAGED_CODE();
    if (Adapter == NULL)
        return STATUS_INVALID_PARAMETER;
    (VOID)KeWaitForSingleObject(&Adapter->SharedPrimaryMutex, Executive, KernelMode, FALSE, NULL);
    Status = DxgkpDisplayCommitVidPnWhileSharedPrimaryLocked(Adapter);
    KeReleaseMutex(&Adapter->SharedPrimaryMutex, FALSE);
    return Status;
}

NTSTATUS
DxgkDisplayEstablishInitialMode(
    _In_ PDXGKRNL_ADAPTER Adapter)
{
    BOOLEAN PresentsDisplayOnly;
    NTSTATUS Status;

    PAGED_CODE();

    if (Adapter == NULL)
        return STATUS_INVALID_PARAMETER;

    if (Adapter->MiniportContext == NULL ||
        !Adapter->MiniportContext->IsDisplayOnlyDriver ||
        Adapter->VidPnCommitted)
    {
        return STATUS_SUCCESS;
    }
    PresentsDisplayOnly =
        Adapter->MiniportContext->InitDataSize >= FIELD_OFFSET(KMDDOD_INITIALIZATION_DATA, DxgkDdiPresentDisplayOnly) + sizeof(PVOID) &&
        Adapter->MiniportContext->InitData.dod.DxgkDdiPresentDisplayOnly != NULL;
    if (!DxgkPostDisplayCoreDisplayOnlyCommitsAtStart(Adapter->PostDisplayWidth != 0 && Adapter->PostDisplayHeight != 0,
                                                     PresentsDisplayOnly))
    {
        return STATUS_SUCCESS;
    }

    Status = DxgkDisplayCommitVidPn(Adapter);
    if (NT_SUCCESS(Status))
    {
        ASSERT(Adapter->VidPnCommitted);
        ASSERT(Adapter->CommittedWidth != 0);
        ASSERT(Adapter->CommittedHeight != 0);
    }

    return Status;
}

/* ========================================================================
 * DxgkpBlitShadowToGop
 *
 * Direct shadow-framebuffer -> firmware-GOP copy used when the miniport does
 * not expose DxgkDdiPresentDisplayOnly (e.g. softgpu, a WDDM 1.0 null/software
 * miniport). dxgkrnl maps the transferred POST framebuffer to kernel VA in
 * DxgkCbAcquirePostDisplayOwnership, so
 * we blit the dirty region row by row, honouring the (possibly different) shadow
 * and GOP pitches and clamping to both the committed mode and the mapped GOP
 * extent so we never write past the mapping.
 *
 * IRQL: PASSIVE_LEVEL
 * ====================================================================== */
static NTSTATUS
DxgkpBlitShadowToGop(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ const DXGKRNL_SHARED_SURFACE_SNAPSHOT *SharedSurface,
    _In_ const RECT *Rect)
{
    PUCHAR Src;
    PUCHAR Dst;
    LONG SrcPitch;
    LONG DstPitch;
    SIZE_T GopSize;
    LONG   Left, Top, Right, Bottom, y, BytesPerRow, GopRows;
    LONG   Epoch;

    if (SharedSurface == NULL)
        return STATUS_INVALID_PARAMETER;
    Src = (PUCHAR)SharedSurface->ShadowFb;
    Dst = (PUCHAR)SharedSurface->PostDisplayVirtualAddress;
    SrcPitch = (LONG)(SharedSurface->ShadowFbPitch ? SharedSurface->ShadowFbPitch : SharedSurface->CommittedWidth * 4);
    DstPitch = (LONG)SharedSurface->PostDisplayPitch;
    GopSize = SharedSurface->PostDisplayMappingSize;
    if (Src == NULL || Dst == NULL || SrcPitch <= 0 || DstPitch <= 0 || GopSize == 0)
        return STATUS_NOT_SUPPORTED;

    Left = Rect->left; Top = Rect->top; Right = Rect->right; Bottom = Rect->bottom;
    if (Left < 0) Left = 0;
    if (Top < 0) Top = 0;
    if (Right > (LONG)SharedSurface->CommittedWidth)  Right  = (LONG)SharedSurface->CommittedWidth;
    if (Bottom > (LONG)SharedSurface->CommittedHeight) Bottom = (LONG)SharedSurface->CommittedHeight;

    /* Never write past the mapped GOP. */
    GopRows = (LONG)(GopSize / (SIZE_T)DstPitch);
    if (Bottom > GopRows) Bottom = GopRows;
    if (Left >= Right || Top >= Bottom)
        return STATUS_SUCCESS;
    if (SharedSurface->ShadowFbSize < ((SIZE_T)(Bottom - 1) * (ULONG)SrcPitch) + ((SIZE_T)Right * 4))
        return STATUS_INVALID_BUFFER_SIZE;

    Epoch = DxgkPresentGetSourceEpoch(Adapter, 0);
    BytesPerRow = (Right - Left) * 4;
    if ((Left * 4 + BytesPerRow) > DstPitch)
        BytesPerRow = DstPitch - Left * 4;
    if (BytesPerRow <= 0)
        return STATUS_SUCCESS;

    for (y = Top; y < Bottom; y++)
    {
        RtlCopyMemory(Dst + (SIZE_T)y * DstPitch + (SIZE_T)Left * 4, Src + (SIZE_T)y * SrcPitch + (SIZE_T)Left * 4, (SIZE_T)BytesPerRow);
    }

    InterlockedIncrement(&g_ScanoutCopyCount);
    DxgkPresentAccountFrame(Adapter, 0, Epoch);
    return STATUS_SUCCESS;
}

/*
 * Invoke the Windows KMDOD present slot or the equivalent optional interface
 * exposed by a full WDDM miniport.  The latter is queried through the standard
 * DxgkDdiQueryInterface callback; DRIVER_INITIALIZATION_DATA is never treated
 * as KMDDOD_INITIALIZATION_DATA and its ABI stays unchanged.
 */
static NTSTATUS
DxgkpCallMiniportShadowPresent(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ const DXGKARG_PRESENT_DISPLAYONLY *PresentArgs,
    _Out_ PBOOLEAN Handled)
{
    PRXGKDDI_PRESENT_SHADOW Present = NULL;
    PVOID PresentContext = NULL;
    RXGK_SHADOW_PRESENT_INTERFACE PresentInterface;
    PDXGKDDI_QUERY_INTERFACE QueryInterfaceCallback = NULL;
    QUERY_INTERFACE QueryInterface;
    BOOLEAN InterfaceAcquired = FALSE;
    NTSTATUS Status = STATUS_UNSUCCESSFUL;

    *Handled = FALSE;
    RtlZeroMemory(&PresentInterface, sizeof(PresentInterface));

    if (Adapter->MiniportContext->UseDodLayout)
    {
        SIZE_T Offset = FIELD_OFFSET(KMDDOD_INITIALIZATION_DATA,
                                     DxgkDdiPresentDisplayOnly);

        if (Adapter->MiniportContext->InitDataSize >= Offset + sizeof(PVOID))
        {
            Present = *(PRXGKDDI_PRESENT_SHADOW *)
                ((PUCHAR)&Adapter->MiniportContext->InitData + Offset);
        }
        if (Present == NULL)
            return STATUS_NOT_SUPPORTED;

        PresentContext = Adapter->MiniportDeviceContext;
    }
    else
    {
        QueryInterfaceCallback =
            DXGK_CB_FULL(Adapter, DxgkDdiQueryInterface);
        if (QueryInterfaceCallback == NULL)
            return STATUS_NOT_SUPPORTED;
    }

    if (!DxgkAcquireMiniportCallback(Adapter))
        return STATUS_DELETE_PENDING;

    if (!Adapter->MiniportContext->UseDodLayout)
    {
        RtlZeroMemory(&QueryInterface, sizeof(QueryInterface));
        QueryInterface.InterfaceType = &g_RxgkShadowPresentInterfaceGuid;
        QueryInterface.Size = sizeof(PresentInterface);
        QueryInterface.Version = RXGK_SHADOW_PRESENT_INTERFACE_VERSION_1;
        QueryInterface.Interface = (PINTERFACE)&PresentInterface;
        QueryInterface.DeviceUid = DISPLAY_ADAPTER_HW_ID;

        _SEH2_TRY
        {
            Status = QueryInterfaceCallback(Adapter->MiniportDeviceContext,
                                            &QueryInterface);
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            Status = _SEH2_GetExceptionCode();
        }
        _SEH2_END;
        if (!NT_SUCCESS(Status))
            goto Cleanup;

        InterfaceAcquired = TRUE;
        if (PresentInterface.Size != sizeof(PresentInterface) ||
            PresentInterface.Version !=
                RXGK_SHADOW_PRESENT_INTERFACE_VERSION_1 ||
            PresentInterface.Context == NULL ||
            PresentInterface.InterfaceReference == NULL ||
            PresentInterface.InterfaceDereference == NULL ||
            PresentInterface.Present == NULL)
        {
            Status = STATUS_INVALID_DEVICE_STATE;
            goto Cleanup;
        }

        Present = PresentInterface.Present;
        PresentContext = PresentInterface.Context;
    }

    *Handled = TRUE;
    _SEH2_TRY
    {
        Status = Present(PresentContext, PresentArgs);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;

Cleanup:
    if (InterfaceAcquired &&
        PresentInterface.InterfaceDereference != NULL)
    {
        _SEH2_TRY
        {
            PresentInterface.InterfaceDereference(PresentInterface.Context);
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            if (NT_SUCCESS(Status))
                Status = _SEH2_GetExceptionCode();
        }
        _SEH2_END;
    }
    DxgkReleaseMiniportCallback(Adapter);
    return Status;
}

/* ========================================================================
 * DxgkpPresentShadowFb
 *
 * Calls DxgkDdiPresentDisplayOnly to push the shadow framebuffer contents
 * to the GPU.  This is how pixels actually appear on screen for DOD
 * (Display Only Driver) miniports.  When the miniport has no such DDI we
 * fall back to DxgkpBlitShadowToGop (direct copy to the firmware GOP).
 *
 * IRQL: PASSIVE_LEVEL
 * ====================================================================== */
static BOOLEAN
DxgkpClipMove(
    _In_ const DWM_MOVE_RECT *Move,
    _In_ LONG Width,
    _In_ LONG Height,
    _Out_ D3DKMT_MOVE_RECT *Clipped)
{
    LONG Dx, Dy;

    if (Move->DestRect.left >= Move->DestRect.right || Move->DestRect.top >= Move->DestRect.bottom ||
        Move->DestRect.left < -Width || Move->DestRect.top < -Height ||
        Move->DestRect.right > 2 * Width || Move->DestRect.bottom > 2 * Height ||
        Move->SourcePoint.x < -Width || Move->SourcePoint.x > 2 * Width ||
        Move->SourcePoint.y < -Height || Move->SourcePoint.y > 2 * Height)
        return FALSE;
    Dx = Move->SourcePoint.x - Move->DestRect.left;
    Dy = Move->SourcePoint.y - Move->DestRect.top;
    Clipped->DestRect.left = max(Move->DestRect.left, max(0, -Dx));
    Clipped->DestRect.top = max(Move->DestRect.top, max(0, -Dy));
    Clipped->DestRect.right = min(Move->DestRect.right, min(Width, Width - Dx));
    Clipped->DestRect.bottom = min(Move->DestRect.bottom, min(Height, Height - Dy));
    if (Clipped->DestRect.left >= Clipped->DestRect.right || Clipped->DestRect.top >= Clipped->DestRect.bottom)
        return FALSE;
    Clipped->SourcePoint.x = Clipped->DestRect.left + Dx;
    Clipped->SourcePoint.y = Clipped->DestRect.top + Dy;
    ASSERT(Clipped->DestRect.left >= 0 && Clipped->DestRect.right <= Width);
    ASSERT(Clipped->DestRect.top >= 0 && Clipped->DestRect.bottom <= Height);
    ASSERT(Clipped->SourcePoint.x >= 0 && Clipped->SourcePoint.x + (Clipped->DestRect.right - Clipped->DestRect.left) <= Width);
    ASSERT(Clipped->SourcePoint.y >= 0 && Clipped->SourcePoint.y + (Clipped->DestRect.bottom - Clipped->DestRect.top) <= Height);
    return TRUE;
}

/* Turns the damaged parts of the desktop GDI drew into a picture of the scanout surface, which replaces it in the snapshot */
static NTSTATUS
DxgkpTurnDesktop(
    _Inout_ PDXGKRNL_SHARED_SURFACE_SNAPSHOT SharedSurface,
    _Inout_updates_(Count) RECT *Rects,
    _In_ ULONG Count,
    _Out_ PVOID *Turned)
{
    ULONG Pitch, Index;
    RECTL Rect, Placed;
    PVOID Pixels;

    ASSERT(SharedSurface->Orientation != 0);
    ASSERT(SharedSurface->CommittedWidth != 0);
    ASSERT(SharedSurface->CommittedHeight != 0);
    *Turned = NULL;
    if (SharedSurface->CommittedWidth > MAXULONG / sizeof(ULONG) / SharedSurface->CommittedHeight)
        return STATUS_INVALID_BUFFER_SIZE;
    Pitch = SharedSurface->CommittedWidth * sizeof(ULONG);
    Pixels = ExAllocatePoolWithTag(NonPagedPoolNx, (SIZE_T)Pitch * SharedSurface->CommittedHeight, TAG_DXGK_PRESENT);
    if (Pixels == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    for (Index = 0; Index < Count; Index++)
    {
        Rect.left = Rects[Index].left;
        Rect.top = Rects[Index].top;
        Rect.right = Rects[Index].right;
        Rect.bottom = Rects[Index].bottom;
        DisplayTurnBits(SharedSurface->Orientation, &SharedSurface->DesktopSize, SharedSurface->ShadowFb, (LONG)SharedSurface->ShadowFbPitch,
                        Pixels, (LONG)Pitch, &Rect);
        DisplayTurnRect(SharedSurface->Orientation, &SharedSurface->DesktopSize, &Rect, &Placed);
        ASSERT(Placed.left >= 0);
        ASSERT(Placed.right <= (LONG)SharedSurface->CommittedWidth);
        ASSERT(Placed.top >= 0);
        ASSERT(Placed.bottom <= (LONG)SharedSurface->CommittedHeight);
        Rects[Index].left = Placed.left;
        Rects[Index].top = Placed.top;
        Rects[Index].right = Placed.right;
        Rects[Index].bottom = Placed.bottom;
    }
    SharedSurface->ShadowFb = Pixels;
    SharedSurface->ShadowFbPitch = Pitch;
    SharedSurface->ShadowFbSize = Pitch * SharedSurface->CommittedHeight;
    *Turned = Pixels;
    return STATUS_SUCCESS;
}

static NTSTATUS
DxgkpPresentSourceRects(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ D3DDDI_VIDEO_PRESENT_SOURCE_ID VidPnSourceId,
    _In_opt_ PVOID Source,
    _In_ ULONG SourcePitch,
    _In_ SIZE_T SourceSize,
    _In_reads_opt_(Count) const RECTL *Rects,
    _In_ ULONG Count,
    _In_reads_opt_(MoveCount) const DWM_MOVE_RECT *Moves,
    _In_ ULONG MoveCount,
    _In_ ULONG64 CompositorGeneration,
    _In_ PCSTR TraceReason)
{
    DXGKARG_PRESENT_DISPLAYONLY PresentArgs;
    DXGKRNL_SHARED_SURFACE_SNAPSHOT SharedSurface;
    RECT DirtyRects[DXGK_DIRTY_RECT_SLOTS];
    D3DKMT_MOVE_RECT MoveRects[DWM_PRESENT_MAX_MOVES];
    ULONG DirtyCount = 0, MoveRectCount = 0;
    ULONG i;
    ULONGLONG Start100ns;
    ULONGLONG ElapsedUs;
    LONG ShadowPitch;
    LONG TraceSeq;
    BOOLEAN Handled;
    PCSTR PresentPath;
    LONG Epoch;
    SIZEL Drawn;
    PVOID Turned = NULL;
    NTSTATUS Status;

    if (Adapter == NULL)
        return STATUS_INVALID_PARAMETER;
    if (DxgkpBootLogHoldsDisplay())
        return STATUS_SUCCESS;
    Epoch = DxgkPresentGetSourceEpoch(Adapter, VidPnSourceId);
    if (CompositorGeneration == 0)
    {
        if (DxgkVidPnGetCompositorGeneration(Adapter, VidPnSourceId) != 0)
            return STATUS_SUCCESS;
    }
    else if (DxgkVidPnGetCompositorGeneration(Adapter, VidPnSourceId) != CompositorGeneration)
    {
        return STATUS_GRAPHICS_VIDPN_SOURCE_IN_USE;
    }
    Status = DxgkpAcquireSharedSurfaceSnapshot(Adapter, &SharedSurface);
    if (!NT_SUCCESS(Status))
        return Status;
    if (Source != NULL)
    {
        SharedSurface.ShadowFb = Source;
        SharedSurface.ShadowFbPitch = SourcePitch;
        SharedSurface.ShadowFbSize = SourceSize > ~(ULONG)0 ?
                                     ~(ULONG)0 : (ULONG)SourceSize;
    }
    if (SharedSurface.ShadowFb == NULL ||
        (!SharedSurface.VidPnCommitted && !SharedSurface.HeadlessDesktop))
    {
        Status = STATUS_UNSUCCESSFUL;
        goto Cleanup;
    }
    if (!SharedSurface.VidPnCommitted)
    {
        /* A shared primary belongs to a source in a VidPN path; a detached desktop has none, so its shadow is the desktop. */
        ASSERT(SharedSurface.HeadlessDesktop);
        Status = STATUS_SUCCESS;
        goto Cleanup;
    }
    ASSERT(!SharedSurface.HeadlessDesktop);

    /* The compositor writes the scanout surface as it is shown; GDI draws the desktop, which a rotated path turns */
    if (CompositorGeneration == 0)
    {
        Drawn = SharedSurface.DesktopSize;
    }
    else
    {
        Drawn.cx = (LONG)SharedSurface.CommittedWidth;
        Drawn.cy = (LONG)SharedSurface.CommittedHeight;
    }
    if (Count > DXGK_DIRTY_RECT_SLOTS)
    {
        /* Never drop damage: an oversized batch degrades to one union rect */
        RECTL Union = Rects != NULL ? Rects[0] : (RECTL){0, 0, 0, 0};

        for (i = 1; Rects != NULL && i < Count; i++)
        {
            if (Rects[i].left < Union.left)
                Union.left = Rects[i].left;
            if (Rects[i].top < Union.top)
                Union.top = Rects[i].top;
            if (Rects[i].right > Union.right)
                Union.right = Rects[i].right;
            if (Rects[i].bottom > Union.bottom)
                Union.bottom = Rects[i].bottom;
        }
        DirtyRects[0].left   = Union.left;
        DirtyRects[0].top    = Union.top;
        DirtyRects[0].right  = Union.right;
        DirtyRects[0].bottom = Union.bottom;
        Rects = NULL;
        Count = 0;
        if (DirtyRects[0].left < 0)
            DirtyRects[0].left = 0;
        if (DirtyRects[0].top < 0)
            DirtyRects[0].top = 0;
        if (DirtyRects[0].right > Drawn.cx)
            DirtyRects[0].right = Drawn.cx;
        if (DirtyRects[0].bottom > Drawn.cy)
            DirtyRects[0].bottom = Drawn.cy;
        if (DirtyRects[0].left < DirtyRects[0].right &&
            DirtyRects[0].top < DirtyRects[0].bottom)
            DirtyCount = 1;
    }

    for (i = 0; Rects != NULL && i < Count; i++)
    {
        RECT Clipped;

        Clipped.left   = Rects[i].left;
        Clipped.top    = Rects[i].top;
        Clipped.right  = Rects[i].right;
        Clipped.bottom = Rects[i].bottom;

        if (Clipped.left < 0)
            Clipped.left = 0;
        if (Clipped.top < 0)
            Clipped.top = 0;
        if (Clipped.right > Drawn.cx)
            Clipped.right = Drawn.cx;
        if (Clipped.bottom > Drawn.cy)
            Clipped.bottom = Drawn.cy;

        if (Clipped.left >= Clipped.right || Clipped.top >= Clipped.bottom)
            continue;

        DirtyRects[DirtyCount++] = Clipped;
    }

    if (DirtyCount == 0)
    {
        /* No explicit damage means the caller requested the whole source. */
        DirtyRects[0].left   = 0;
        DirtyRects[0].top    = 0;
        DirtyRects[0].right  = Drawn.cx;
        DirtyRects[0].bottom = Drawn.cy;
        DirtyCount = 1;
    }

    ASSERT(SharedSurface.ShadowFbPitch != 0);
    ShadowPitch = (LONG)(SharedSurface.ShadowFbPitch != 0 ? SharedSurface.ShadowFbPitch : (ULONG)Drawn.cx * 4);
    if (Drawn.cx <= 0 || Drawn.cy <= 0 || ShadowPitch < Drawn.cx * 4 ||
        SharedSurface.ShadowFbSize < ((SIZE_T)(Drawn.cy - 1) * (ULONG)ShadowPitch) + ((SIZE_T)Drawn.cx * 4))
    {
        Status = STATUS_INVALID_BUFFER_SIZE;
        goto Cleanup;
    }

    if (CompositorGeneration == 0 && SharedSurface.Orientation != 0)
    {
        if (MoveCount != 0)
        {
            DirtyRects[0].left = 0;
            DirtyRects[0].top = 0;
            DirtyRects[0].right = Drawn.cx;
            DirtyRects[0].bottom = Drawn.cy;
            DirtyCount = 1;
            MoveCount = 0;
        }
        Status = DxgkpTurnDesktop(&SharedSurface, DirtyRects, DirtyCount, &Turned);
        if (!NT_SUCCESS(Status))
            goto Cleanup;
        ShadowPitch = (LONG)SharedSurface.ShadowFbPitch;
    }

    ASSERT(MoveCount <= DWM_PRESENT_MAX_MOVES);
    for (i = 0; Moves != NULL && Adapter->MiniportContext->UseDodLayout && i < min(MoveCount, DWM_PRESENT_MAX_MOVES); i++)
    {
        if (DxgkpClipMove(&Moves[i], (LONG)SharedSurface.CommittedWidth, (LONG)SharedSurface.CommittedHeight,
                          &MoveRects[MoveRectCount]))
            MoveRectCount++;
    }

    RtlZeroMemory(&PresentArgs, sizeof(PresentArgs));
    PresentArgs.VidPnSourceId = VidPnSourceId;
    PresentArgs.pSource       = SharedSurface.ShadowFb;
    PresentArgs.BytesPerPixel = 4;
    PresentArgs.Pitch         = ShadowPitch;
    PresentArgs.Flags.Value   = 0;
    PresentArgs.NumMoves      = MoveRectCount;
    PresentArgs.pMoves        = MoveRectCount != 0 ? MoveRects : NULL;
    PresentArgs.NumDirtyRects = DirtyCount;
    PresentArgs.pDirtyRect    = DirtyRects;
    PresentArgs.pfnPresentDisplayOnlyProgress = NULL;

    Start100ns = DxgkpDisplayTraceNow100ns();
    Handled = FALSE;
    PresentPath = "none";
    Status = DxgkpCallMiniportShadowPresent(Adapter,
                                            &PresentArgs,
                                            &Handled);
    if (Handled)
    {
        PresentPath = Adapter->MiniportContext->UseDodLayout
                          ? "dod" : "full-query-interface";
    }
    else if (Status == STATUS_NOT_SUPPORTED)
    {
        PresentArgs.NumMoves = 0;
        PresentArgs.pMoves = NULL;
        Status = DxgkpPresentDisplayOnlyToSharedPrimary(
                     Adapter,
                     &SharedSurface,
                     &PresentArgs,
                     CompositorGeneration);
        if (Status != STATUS_NOT_SUPPORTED)
        {
            Handled = TRUE;
            PresentPath = "full-shared-primary";
        }
    }
    ElapsedUs = DxgkpDisplayTraceElapsedUs(Start100ns);
    InterlockedIncrement(&g_PresentCallCount);
    InterlockedAdd64(&g_PresentCallTotalUs, (LONGLONG)ElapsedUs);
    DxgkpUpdateMaximum64(&g_PresentCallMaxUs, ElapsedUs);
    if (Status == STATUS_NOT_SUPPORTED && !Handled)
    {
        /* A full miniport without the private extension (or a DOD without
         * PresentDisplayOnly) retains the generic firmware-GOP fallback. */
        for (i = 0;
             DxgkPostDisplayCoreFirmwareScanout(Adapter->MiniportContext->IsDisplayOnlyDriver, SharedSurface.VidPnCommitted) &&
             i < DirtyCount;
             i++)
        {
            Status = DxgkpBlitShadowToGop(Adapter,
                                          &SharedSurface,
                                          &DirtyRects[i]);
            if (!NT_SUCCESS(Status))
                break;
        }
        goto Cleanup;
    }
    if (Handled)
    {
        InterlockedIncrement(&g_ScanoutCopyCount);
        DxgkPresentAccountFrame(Adapter, PresentArgs.VidPnSourceId, Epoch);
        TraceSeq = InterlockedIncrement(&g_PresentShadowTraceCount);
        if (TraceSeq <= DXGK_PRESENT_TRACE_LOG_LIMIT ||
            ElapsedUs >= DXGK_PRESENT_TRACE_SLOW_US)
        {
            DXGKRNL_TRACE("DxgkpPresentShadowFb[%s]: seq=%ld path=%s "
                          "status=0x%08lX dur=%I64u us rects=%lu first=(%ld,%ld)-(%ld,%ld) "
                          "size=%ux%u pitch=%ld\n",
                          TraceReason,
                          TraceSeq,
                          PresentPath,
                          Status,
                          ElapsedUs,
                          DirtyCount,
                          DirtyRects[0].left,
                          DirtyRects[0].top,
                          DirtyRects[0].right,
                          DirtyRects[0].bottom,
                          SharedSurface.CommittedWidth,
                          SharedSurface.CommittedHeight,
                          PresentArgs.Pitch);
        }
    }

Cleanup:
    if (Turned != NULL)
        ExFreePoolWithTag(Turned, TAG_DXGK_PRESENT);
    DxgkpReleaseSharedSurfaceSnapshot(&SharedSurface);
    return Status;
}

VOID
DxgkDisplayPresentBootScreen(
    _In_ PDXGKRNL_ADAPTER Adapter)
{
    ULONG Width = 0;
    ULONG Height = 0;
    ULONG Pitch;
    SIZE_T Size;
    PVOID Pixels;
    RECTL Rect;
    SIZEL Desktop;
    NTSTATUS Status;

    PAGED_CODE();

    if (Adapter == NULL || !Adapter->VidPnCommitted || DxgkpBootLogHoldsDisplay() ||
        Adapter->CommittedWidth == 0 || Adapter->CommittedHeight == 0 ||
        Adapter->CommittedWidth > MAXULONG / sizeof(ULONG) / Adapter->CommittedHeight ||
        DxgkPresentGetFrameCount(Adapter, 0) != 0)
    {
        return;
    }

    Desktop.cx = (LONG)Adapter->CommittedWidth;
    Desktop.cy = (LONG)Adapter->CommittedHeight;
    DisplayTurnSize(DxgkVidPnGetSourceOrientation(Adapter, 0), &Desktop, &Desktop);
    Pitch = (ULONG)Desktop.cx * sizeof(ULONG);
    Size = (SIZE_T)Pitch * (ULONG)Desktop.cy;
    Pixels = ExAllocatePoolZero(PagedPool, Size, TAG_DXGK_PRESENT);
    if (Pixels == NULL)
        return;

    if (InbvQueryBootScreen(NULL, 0, &Width, &Height) == STATUS_BUFFER_TOO_SMALL &&
        Width == (ULONG)Desktop.cx && Height == (ULONG)Desktop.cy)
    {
        (VOID)InbvCopyBootScreen(Pixels, (LONG)Pitch, Width, Height);
    }

    Rect.left = 0;
    Rect.top = 0;
    Rect.right = Desktop.cx;
    Rect.bottom = Desktop.cy;
    Status = DxgkpPresentSourceRects(Adapter, 0, Pixels, Pitch, Size, &Rect, 1, NULL, 0, 0, "boot");
    DXGKRNL_TRACE("DxgkDisplayPresentBootScreen: adapter %p %lux%lu status 0x%08lX\n",
                  Adapter, Adapter->CommittedWidth, Adapter->CommittedHeight, Status);
    ExFreePoolWithTag(Pixels, TAG_DXGK_PRESENT);
}

static NTSTATUS
DxgkpPresentShadowFbRects(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_reads_opt_(Count) const RECTL *Rects,
    _In_ ULONG Count,
    _In_ PCSTR TraceReason)
{
    return DxgkpPresentSourceRects(Adapter,
                                   0,
                                   NULL,
                                   0,
                                   0,
                                   Rects,
                                   Count,
                                   NULL,
                                   0,
                                   0,
                                   TraceReason);
}

NTSTATUS
DxgkDisplayPresentCrossAdapter(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ D3DDDI_VIDEO_PRESENT_SOURCE_ID VidPnSourceId,
    _In_ PVOID Source,
    _In_ ULONG SourcePitch,
    _In_ SIZE_T SourceSize,
    _In_reads_opt_(RectCount) const RECT *Rects,
    _In_ ULONG RectCount,
    _In_reads_(MoveCount) const DWM_MOVE_RECT *Moves,
    _In_ ULONG MoveCount,
    _In_ ULONG64 CompositorGeneration)
{
    C_ASSERT(sizeof(RECT) == sizeof(RECTL));
    C_ASSERT(FIELD_OFFSET(RECT, left) == FIELD_OFFSET(RECTL, left));
    C_ASSERT(FIELD_OFFSET(RECT, top) == FIELD_OFFSET(RECTL, top));
    C_ASSERT(FIELD_OFFSET(RECT, right) == FIELD_OFFSET(RECTL, right));
    C_ASSERT(FIELD_OFFSET(RECT, bottom) == FIELD_OFFSET(RECTL, bottom));

    ASSERT(Adapter != NULL);
    ASSERT(Source != NULL);
    ASSERT(CompositorGeneration != 0);

    return DxgkpPresentSourceRects(Adapter,
                                   VidPnSourceId,
                                   Source,
                                   SourcePitch,
                                   SourceSize,
                                   (const RECTL *)Rects,
                                   RectCount,
                                   Moves,
                                   MoveCount,
                                   CompositorGeneration,
                                   "cross-adapter");
}

static NTSTATUS
DxgkpPresentShadowFbInternal(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_opt_ const RECT *DirtyRectOpt,
    _In_ PCSTR TraceReason)
{
    RECTL Rect;

    if (DirtyRectOpt == NULL)
        return DxgkpPresentShadowFbRects(Adapter, NULL, 0, TraceReason);

    Rect.left   = DirtyRectOpt->left;
    Rect.top    = DirtyRectOpt->top;
    Rect.right  = DirtyRectOpt->right;
    Rect.bottom = DirtyRectOpt->bottom;
    return DxgkpPresentShadowFbRects(Adapter, &Rect, 1, TraceReason);
}

/*
 * Present a rectangle for the display-only execute path. A DOD miniport with
 * no DxgkDdiPresentDisplayOnly (softgpu) is not an error: the internal path
 * copies the shadow framebuffer straight to the firmware GOP instead, which is
 * how every other present on such an adapter already reaches the panel.
 */
NTSTATUS
DxgkDisplayPresentRect(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_opt_ const RECT *DirtyRect)
{
    return DxgkpPresentShadowFbInternal(Adapter, DirtyRect, "dod");
}

static VOID
NTAPI
DxgkpPresentTimerDpc(
    _In_     PKDPC Dpc,
    _In_opt_ PVOID DeferredContext,
    _In_opt_ PVOID SystemArgument1,
    _In_opt_ PVOID SystemArgument2)
{
    PDXGKRNL_ADAPTER Adapter = (PDXGKRNL_ADAPTER)DeferredContext;

    UNREFERENCED_PARAMETER(Dpc);
    UNREFERENCED_PARAMETER(SystemArgument1);
    UNREFERENCED_PARAMETER(SystemArgument2);

    ASSERT(KeGetCurrentIrql() == DISPATCH_LEVEL);

    if (Adapter == NULL || InterlockedCompareExchange(&Adapter->SharedSurfaceAvailable, 0, 0) == 0 || !Adapter->PresentTimerActive || Adapter->FunctionalDeviceObject == NULL)
        return;

    /* Display-only miniports need a software VBlank source when they expose no
     * CRTC interrupt.  This timer represents the primary scanout cadence. */
    if (Adapter->MiniportContext != NULL && Adapter->MiniportContext->IsDisplayOnlyDriver)
        DxgkpNotifyVSync(Adapter, 0);

}

/* ========================================================================
 * DxgkpStartPresentTimer
 *
 * Starts the software VBlank source used by display-only miniports that do not
 * expose a CRTC interrupt.
 *
 * IRQL: PASSIVE_LEVEL
 * ====================================================================== */
VOID
DxgkpStartPresentTimer(
    _In_ PDXGKRNL_ADAPTER Adapter)
{
    LARGE_INTEGER DueTime;
    const LONG PeriodMs = 16;

    (VOID)KeWaitForSingleObject(&Adapter->PresentLifecycleMutex,
                                Executive,
                                KernelMode,
                                FALSE,
                                NULL);
    if (Adapter->PresentTimerActive)
    {
        KeReleaseMutex(&Adapter->PresentLifecycleMutex, FALSE);
        return;
    }

    if (Adapter->MiniportContext != NULL &&
        Adapter->MiniportContext->IsDisplayOnlyDriver)
    {
        KeInitializeTimer(&Adapter->PresentTimer);
        KeInitializeDpc(&Adapter->PresentDpc, DxgkpPresentTimerDpc, Adapter);
        DueTime.QuadPart = -(LONGLONG)PeriodMs * 10000LL;
        Adapter->PresentTimerOrigin = KeQueryInterruptTime() + (ULONGLONG)PeriodMs * 10000ULL;
        Adapter->PresentTimerParked = FALSE;
        KeSetTimerEx(&Adapter->PresentTimer,
                     DueTime,
                     PeriodMs,
                     &Adapter->PresentDpc);
        Adapter->PresentTimerActive = TRUE;
    }

    DXGKRNL_TRACE("DxgkpStartPresentTimer: display path started%s\n",
                  Adapter->PresentTimerActive ? " with software VBlank" : "");
    KeReleaseMutex(&Adapter->PresentLifecycleMutex, FALSE);
}

/* ========================================================================
 * DxgkpStopPresentTimer
 *
 * Stops and drains the software VBlank source.
 *
 * IRQL: PASSIVE_LEVEL
 * ====================================================================== */
VOID
DxgkpStopPresentTimer(
    _In_ PDXGKRNL_ADAPTER Adapter)
{
    (VOID)KeWaitForSingleObject(&Adapter->PresentLifecycleMutex,
                                Executive,
                                KernelMode,
                                FALSE,
                                NULL);
    if (Adapter->PresentTimerActive)
    {
        /* Clear the active flag before draining an in-flight timer DPC. */
        Adapter->PresentTimerActive = FALSE;
        if (Adapter->PresentTimerParked)
            DxgkVsyncPowerCoreSetSaved(&Adapter->VsyncPower, FALSE);
        Adapter->PresentTimerParked = FALSE;
        KeCancelTimer(&Adapter->PresentTimer);

        KeFlushQueuedDpcs();
    }

    DXGKRNL_TRACE("DxgkpStopPresentTimer: stopped\n");
    KeReleaseMutex(&Adapter->PresentLifecycleMutex, FALSE);
}

BOOLEAN
DxgkpParkPresentTimer(
    _In_ PDXGKRNL_ADAPTER Adapter)
{
    BOOLEAN Parked = FALSE;

    PAGED_CODE();
    (VOID)KeWaitForSingleObject(&Adapter->PresentLifecycleMutex, Executive, KernelMode, FALSE, NULL);
    if (Adapter->PresentTimerActive && !Adapter->PresentTimerParked)
    {
        KeCancelTimer(&Adapter->PresentTimer);
        Adapter->PresentTimerParked = TRUE;
        Parked = TRUE;
    }
    KeReleaseMutex(&Adapter->PresentLifecycleMutex, FALSE);
    return Parked;
}

BOOLEAN
DxgkpResumePresentTimer(
    _In_ PDXGKRNL_ADAPTER Adapter)
{
    const ULONGLONG Period100ns = 16ULL * 10000ULL;
    LARGE_INTEGER DueTime;
    BOOLEAN WasParked;

    PAGED_CODE();
    (VOID)KeWaitForSingleObject(&Adapter->PresentLifecycleMutex, Executive, KernelMode, FALSE, NULL);
    WasParked = Adapter->PresentTimerParked;
    if (WasParked && Adapter->PresentTimerActive)
    {
        DueTime.QuadPart = -(LONGLONG)DxgkVsyncPowerCoreResumeDue(KeQueryInterruptTime(),
                                                                  Adapter->PresentTimerOrigin,
                                                                  Period100ns);
        KeSetTimerEx(&Adapter->PresentTimer, DueTime, 16, &Adapter->PresentDpc);
    }
    Adapter->PresentTimerParked = FALSE;
    KeReleaseMutex(&Adapter->PresentLifecycleMutex, FALSE);
    return WasParked;
}

/* ========================================================================
 * Hardware-pointer bridge
 *
 * The display driver (cdd) drives the cursor with the XPDM pointer IOCTLs
 * (QUERY_POINTER_CAPABILITIES / SET_POINTER_ATTR / SET_POINTER_POSITION /
 * ENABLE / DISABLE).  A WDDM miniport exposes its cursor through
 * DxgkDdiSetPointerShape/Position instead, so translate the IOCTLs onto
 * those DDIs.  Capabilities come from the miniport's
 * DxgkDdiQueryAdapterInfo(DXGKQAITYPE_DRIVERCAPS) (queried once): a
 * color-pointer cap plus both pointer DDIs enables the bridge.  Otherwise
 * the IOCTLs keep failing and cdd falls back to the GDI software cursor.
 * ====================================================================== */

/* One answer of the miniport as a whole: support and both sizes belong together */
static VOID
DxgkpQueryPointerCaps(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _Out_ PDXGKRNL_POINTER_CAPS PointerCaps)
{
    UCHAR CapsBuffer[DXGKP_DRIVERCAPS_QUERY_SIZE];
    PDXGK_DRIVERCAPS Caps = (PDXGK_DRIVERCAPS)CapsBuffer;
    BOOLEAN Queried;
    ULONG Changes;
    KIRQL OldIrql;
    NTSTATUS Status;

    RtlZeroMemory(PointerCaps, sizeof(*PointerCaps));
    if (Adapter->MiniportContext == NULL)
        return;

    /* The pointer DDIs address a source of the committed VidPN; a detached desktop has none, so it keeps the software cursor */
    if (!*(volatile BOOLEAN *)&Adapter->VidPnCommitted || *(volatile BOOLEAN *)&Adapter->HeadlessDesktop)
        return;

    KeAcquireSpinLock(&Adapter->PointerCapsLock, &OldIrql);
    Queried = Adapter->PointerCapsQueried;
    Changes = Adapter->PointerCapsChanges;
    if (Queried)
        *PointerCaps = Adapter->PointerCaps;
    KeReleaseSpinLock(&Adapter->PointerCapsLock, OldIrql);
    if (Queried)
        return;

    Status = DxgkpGetDriverCaps(Adapter, Caps);
    if (NT_SUCCESS(Status) &&
        DXGK_CB(Adapter, DxgkDdiSetPointerShape) != NULL &&
        DXGK_CB(Adapter, DxgkDdiSetPointerPosition) != NULL &&
        Caps->PointerCaps.Color &&
        Caps->MaxPointerWidth != 0 &&
        Caps->MaxPointerHeight != 0)
    {
        PointerCaps->Supported = TRUE;
        PointerCaps->MaxWidth = Caps->MaxPointerWidth;
        PointerCaps->MaxHeight = Caps->MaxPointerHeight;
    }
    DXGKRNL_TRACE("DxgkpQueryPointerCaps: hardware pointer %u (status=0x%08lX %lux%lu)\n",
                  PointerCaps->Supported, Status, PointerCaps->MaxWidth, PointerCaps->MaxHeight);

    /* An answer from before a reported change is not kept: the next question asks the miniport again */
    KeAcquireSpinLock(&Adapter->PointerCapsLock, &OldIrql);
    if (Adapter->PointerCapsChanges == Changes)
    {
        Adapter->PointerCaps = *PointerCaps;
        Adapter->PointerCapsQueried = TRUE;
    }
    KeReleaseSpinLock(&Adapter->PointerCapsLock, OldIrql);
}

/* Push the tracked pointer position/visibility to the miniport. */
static NTSTATUS
DxgkpPointerBridgeSetPosition(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ D3DDDI_VIDEO_PRESENT_SOURCE_ID VidPnSourceId)
{
    PDXGKDDI_SET_POINTER_POSITION PfnSetPosition;
    DXGKARG_SETPOINTERPOSITION PositionArgs;
    PDXGKRNL_SOURCE_POINTER Pointer;
    NTSTATUS Status = STATUS_UNSUCCESSFUL;

    ASSERT(VidPnSourceId < DXGKRNL_MAX_SOURCE_PRIMARIES);
    Pointer = &Adapter->Pointers[VidPnSourceId];
    PfnSetPosition = DXGK_CB(Adapter, DxgkDdiSetPointerPosition);
    if (PfnSetPosition == NULL)
        return STATUS_NOT_SUPPORTED;
    /* Pointer motion must not queue behind multi-millisecond render escapes.
     * KmdCall admission still pins the callback table across stop/remove; the
     * miniport serializes its short HVS list update independently. */
    if (!DxgkAcquireKmdCall(Adapter))
        return STATUS_DELETE_PENDING;

    RtlZeroMemory(&PositionArgs, sizeof(PositionArgs));
    PositionArgs.VidPnSourceId = VidPnSourceId;
    PositionArgs.X = Pointer->X;
    PositionArgs.Y = Pointer->Y;
    PositionArgs.Flags.Visible = (Pointer->Visible && Pointer->ShapeValid) ? 1 : 0;

    InterlockedIncrement(&g_PointerPositionCallCount);
    _SEH2_TRY
    {
        Status = PfnSetPosition(Adapter->MiniportDeviceContext, &PositionArgs);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    DxgkReleaseKmdCall(Adapter);


    if (!NT_SUCCESS(Status))
        InterlockedIncrement(&g_PointerFailureCount);

    return Status;
}

/* Translate VIDEO_POINTER_ATTRIBUTES (32bpp ARGB) to DxgkDdiSetPointerShape. */
static NTSTATUS
DxgkpPointerBridgeSetShape(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ D3DDDI_VIDEO_PRESENT_SOURCE_ID VidPnSourceId,
    _In_ const DXGKRNL_POINTER_CAPS *PointerCaps,
    _In_reads_bytes_(AttributesSize) PVIDEO_POINTER_ATTRIBUTES Attributes,
    _In_ ULONG AttributesSize)
{
    PDXGKDDI_SET_POINTER_SHAPE PfnSetShape;
    DXGKARG_SETPOINTERSHAPE ShapeArgs;
    PDXGKRNL_SOURCE_POINTER Pointer;
    ULONG RequiredSize;
    NTSTATUS Status = STATUS_UNSUCCESSFUL;

    ASSERT(VidPnSourceId < DXGKRNL_MAX_SOURCE_PRIMARIES);
    Pointer = &Adapter->Pointers[VidPnSourceId];

    PfnSetShape = DXGK_CB(Adapter, DxgkDdiSetPointerShape);
    if (PfnSetShape == NULL)
        return STATUS_NOT_SUPPORTED;

    if (AttributesSize < FIELD_OFFSET(VIDEO_POINTER_ATTRIBUTES, Pixels) ||
        !(Attributes->Flags & VIDEO_MODE_COLOR_POINTER) ||
        Attributes->Width == 0 ||
        Attributes->Height == 0 ||
        Attributes->Width > PointerCaps->MaxWidth ||
        Attributes->Height > PointerCaps->MaxHeight ||
        Attributes->WidthInBytes < Attributes->Width * sizeof(ULONG))
    {
        return STATUS_INVALID_PARAMETER;
    }

    if (Attributes->Height >
        (MAXULONG - FIELD_OFFSET(VIDEO_POINTER_ATTRIBUTES, Pixels)) /
        Attributes->WidthInBytes)
    {
        return STATUS_INVALID_PARAMETER;
    }

    RequiredSize = FIELD_OFFSET(VIDEO_POINTER_ATTRIBUTES, Pixels) +
                   Attributes->WidthInBytes * Attributes->Height;
    if (AttributesSize < RequiredSize)
        return STATUS_BUFFER_TOO_SMALL;

    RtlZeroMemory(&ShapeArgs, sizeof(ShapeArgs));
    ShapeArgs.Flags.Color = 1;
    ShapeArgs.Width = Attributes->Width;
    ShapeArgs.Height = Attributes->Height;
    ShapeArgs.Pitch = DxgkDisplayCorePackPointerRows(Attributes->Pixels, Attributes->Width, Attributes->Height, Attributes->WidthInBytes);
    ShapeArgs.VidPnSourceId = VidPnSourceId;
    ShapeArgs.pPixels = Attributes->Pixels;
    /* The display driver already offset Column/Row by the hot spot. */
    ShapeArgs.XHot = 0;
    ShapeArgs.YHot = 0;

    if (!DxgkAcquireMiniportCallback(Adapter))
        return STATUS_DELETE_PENDING;
    InterlockedIncrement(&g_PointerShapeCallCount);
    _SEH2_TRY
    {
        Status = PfnSetShape(Adapter->MiniportDeviceContext, &ShapeArgs);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;

    DxgkReleaseMiniportCallback(Adapter);

    if (!NT_SUCCESS(Status))
    {
        InterlockedIncrement(&g_PointerFailureCount);
        Pointer->ShapeValid = FALSE;
        return Status;
    }

    Pointer->ShapeValid = TRUE;
    Pointer->X = Attributes->Column;
    Pointer->Y = Attributes->Row;
    Pointer->Visible = (Attributes->Enable != 0);

    return DxgkpPointerBridgeSetPosition(Adapter, VidPnSourceId);
}

/*
 * The pointer IOCTLs of the display device that scans out VidPnSourceId.
 * Without a hardware pointer QUERY_POINTER_CAPABILITIES and SET_POINTER_ATTR
 * fail and the display driver draws a software cursor.
 */
static NTSTATUS
DxgkpPointerControl(
    _In_opt_ PDXGKRNL_ADAPTER Adapter,
    _In_ D3DDDI_VIDEO_PRESENT_SOURCE_ID VidPnSourceId,
    _In_ ULONG IoControlCode,
    _Inout_opt_ PVOID Buffer,
    _In_ ULONG InputLength,
    _In_ ULONG OutputLength,
    _Out_ PULONG_PTR BytesReturned)
{
    DXGKRNL_POINTER_CAPS PointerCaps = { 0 };
    BOOLEAN Hardware;
    PDXGKRNL_SOURCE_POINTER Pointer = NULL;

    PAGED_CODE();
    *BytesReturned = 0;
    if (VidPnSourceId >= DXGKRNL_MAX_SOURCE_PRIMARIES)
        return STATUS_NOT_SUPPORTED;
    if (Adapter != NULL)
        DxgkpQueryPointerCaps(Adapter, &PointerCaps);
    Hardware = PointerCaps.Supported;
    if (Hardware)
        Pointer = &Adapter->Pointers[VidPnSourceId];
    /* TODO: INFO_NEEDED: who turns the shape and the position of the hardware pointer on a rotated path; the software cursor serves there */
    if (Hardware && (IoControlCode == IOCTL_VIDEO_SET_POINTER_ATTR || IoControlCode == IOCTL_VIDEO_ENABLE_POINTER) &&
        DxgkVidPnGetSourceOrientation(Adapter, VidPnSourceId) != 0)
    {
        if (Pointer->Visible)
        {
            Pointer->Visible = FALSE;
            (VOID)DxgkpPointerBridgeSetPosition(Adapter, VidPnSourceId);
        }
        Hardware = FALSE;
    }
    switch (IoControlCode)
    {
        case IOCTL_VIDEO_ENABLE_POINTER:
            if (!Hardware || !Pointer->ShapeValid)
                return STATUS_SUCCESS;
            Pointer->Visible = TRUE;
            return DxgkpPointerBridgeSetPosition(Adapter, VidPnSourceId);

        case IOCTL_VIDEO_DISABLE_POINTER:
            if (!Hardware || !Pointer->Visible)
                return STATUS_SUCCESS;
            Pointer->Visible = FALSE;
            return DxgkpPointerBridgeSetPosition(Adapter, VidPnSourceId);

        case IOCTL_VIDEO_SET_POINTER_ATTR:
            if (!Hardware)
                return STATUS_NOT_SUPPORTED;
            if (Buffer == NULL || InputLength < FIELD_OFFSET(VIDEO_POINTER_ATTRIBUTES, Pixels))
                return STATUS_BUFFER_TOO_SMALL;
            return DxgkpPointerBridgeSetShape(Adapter, VidPnSourceId, &PointerCaps, (PVIDEO_POINTER_ATTRIBUTES)Buffer, InputLength);

        case IOCTL_VIDEO_SET_POINTER_POSITION:
        {
            PVIDEO_POINTER_POSITION Position = (PVIDEO_POINTER_POSITION)Buffer;

            if (!Hardware)
                return STATUS_SUCCESS;
            if (Position == NULL || InputLength < sizeof(VIDEO_POINTER_POSITION))
                return STATUS_BUFFER_TOO_SMALL;
            Pointer->X = Position->Column;
            Pointer->Y = Position->Row;
            return DxgkpPointerBridgeSetPosition(Adapter, VidPnSourceId);
        }

        case IOCTL_VIDEO_QUERY_POINTER_POSITION:
        {
            PVIDEO_POINTER_POSITION Position = (PVIDEO_POINTER_POSITION)Buffer;

            if (!Hardware || Position == NULL || OutputLength < sizeof(VIDEO_POINTER_POSITION))
                return STATUS_NOT_SUPPORTED;
            Position->Column = (SHORT)Pointer->X;
            Position->Row = (SHORT)Pointer->Y;
            *BytesReturned = sizeof(VIDEO_POINTER_POSITION);
            return STATUS_SUCCESS;
        }

        case IOCTL_VIDEO_QUERY_POINTER_CAPABILITIES:
        {
            PVIDEO_POINTER_CAPABILITIES Caps = (PVIDEO_POINTER_CAPABILITIES)Buffer;

            if (!Hardware)
            {
                DXGKRNL_TRACE("DxgkpPointerControl: IOCTL_VIDEO_QUERY_POINTER_CAPABILITIES: no hardware pointer\n");
                return STATUS_NOT_SUPPORTED;
            }
            if (Caps == NULL || OutputLength < sizeof(VIDEO_POINTER_CAPABILITIES))
                return STATUS_BUFFER_TOO_SMALL;
            RtlZeroMemory(Caps, sizeof(*Caps));
            Caps->Flags = VIDEO_MODE_ASYNC_POINTER | VIDEO_MODE_COLOR_POINTER;
            Caps->MaxWidth = PointerCaps.MaxWidth;
            Caps->MaxHeight = PointerCaps.MaxHeight;
            Caps->HWPtrBitmapStart = (ULONG)-1;
            Caps->HWPtrBitmapEnd = (ULONG)-1;
            *BytesReturned = sizeof(VIDEO_POINTER_CAPABILITIES);
            return STATUS_SUCCESS;
        }

        default:
            ASSERT(FALSE);
            return STATUS_NOT_SUPPORTED;
    }
}

/* DISPLAY_DEVICE.StateFlags of a monitor (wingdi.h DISPLAY_DEVICE_ACTIVE, DISPLAY_DEVICE_ATTACHED). */
#define DXGKP_MONITOR_STATE_ACTIVE      0x00000001UL
#define DXGKP_MONITOR_STATE_ATTACHED    0x00000002UL

static NTSTATUS
DxgkpQuerySourceOnDesktop(
    _In_opt_ PDXGKRNL_ADAPTER Adapter,
    _In_ D3DDDI_VIDEO_PRESENT_SOURCE_ID VidPnSourceId,
    _Out_ PULONG OnDesktop)
{
    PAGED_CODE();
    if (Adapter == NULL)
        return STATUS_DEVICE_NOT_READY;
    if (VidPnSourceId >= 32 || VidPnSourceId >= Adapter->NumberOfVideoPresentSources)
        return STATUS_INVALID_PARAMETER;
    *OnDesktop = !((ULONG)InterlockedCompareExchange(&Adapter->OffDesktopSourceMask, 0, 0) & (1UL << VidPnSourceId));
    return STATUS_SUCCESS;
}

static NTSTATUS
DxgkpSetSourceOnDesktop(
    _In_opt_ PDXGKRNL_ADAPTER Adapter,
    _In_ D3DDDI_VIDEO_PRESENT_SOURCE_ID VidPnSourceId,
    _In_ BOOLEAN OnDesktop)
{
    DXGKARG_SETVIDPNSOURCEVISIBILITY Visibility;
    NTSTATUS Status = STATUS_DELETE_PENDING, RebuildStatus = STATUS_SUCCESS;
    LONG SourceBit = 0, Before;
    ULARGE_INTEGER Size;
    ULONG Width, Height;
    BOOLEAN Rebuild;

    PAGED_CODE();
    if (Adapter == NULL)
        return STATUS_DEVICE_NOT_READY;
    if (VidPnSourceId < 32 && VidPnSourceId < Adapter->NumberOfVideoPresentSources)
    {
        SourceBit = (LONG)(1UL << VidPnSourceId);
        Size.QuadPart = 0;
        if (!OnDesktop && DxgkVidPnGetSourceDesktopSize(Adapter, VidPnSourceId, &Width, &Height))
        {
            ASSERT(Width != 0);
            ASSERT(Height != 0);
            Size.LowPart = Width;
            Size.HighPart = Height;
        }
        Before = OnDesktop ? InterlockedAnd(&Adapter->OffDesktopSourceMask, ~SourceBit)
                           : InterlockedOr(&Adapter->OffDesktopSourceMask, SourceBit);
        Rebuild = OnDesktop ? (Before & SourceBit) != 0 : ((Before & SourceBit) == 0 && Adapter->VidPnCommitted);
        if (Size.QuadPart != 0 && (Before & SourceBit) == 0)
            InterlockedExchange64(&Adapter->OffDesktopSourceSize[VidPnSourceId], (LONG64)Size.QuadPart);
        if (Rebuild && Adapter->VidPn != NULL &&
            (DXGK_CB(Adapter, DxgkDdiCommitVidPn) != NULL || DXGK_CB_FULL(Adapter, DxgkDdiSetTimingsFromVidPn) != NULL))
        {
            if (!OnDesktop)
                DxgkVidPnKeepOffDesktopModes(Adapter, VidPnSourceId);
            Status = DxgkVidPnRebuildForHotPlug(Adapter);
            if (NT_SUCCESS(Status))
            {
                if (OnDesktop)
                {
                    InterlockedExchange64(&Adapter->OffDesktopSourceSize[VidPnSourceId], 0);
                    DxgkVidPnForgetOffDesktopModes(Adapter, VidPnSourceId);
                }
                return Status;
            }
            RebuildStatus = Status;
        }
    }
    if (!DxgkHotPlugWorkCoreSetsSourceVisibility(Adapter->VidPnCommitted,
                                                 VidPnSourceId < Adapter->NumberOfVideoPresentSources && VidPnSourceId < 32,
                                                 DXGK_CB(Adapter, DxgkDdiSetVidPnSourceVisibility) != NULL))
    {
        /* Nothing else switches the output, so that it is still as it was */
        if (!NT_SUCCESS(RebuildStatus) && OnDesktop)
        {
            InterlockedOr(&Adapter->OffDesktopSourceMask, SourceBit);
        }
        else if (!NT_SUCCESS(RebuildStatus))
        {
            InterlockedAnd(&Adapter->OffDesktopSourceMask, ~SourceBit);
            DxgkVidPnForgetOffDesktopModes(Adapter, VidPnSourceId);
        }
        return RebuildStatus;
    }
    if (!OnDesktop)
        InterlockedAnd(&Adapter->DeferredVisibleSourceMask, ~(LONG)(1UL << VidPnSourceId));
    /* It becomes visible with its first picture */
    else if (InterlockedCompareExchange(&Adapter->DeferredVisibleSourceMask, 0, 0) & (LONG)(1UL << VidPnSourceId))
        return STATUS_SUCCESS;
    if (!DxgkBeginKmdTransaction(Adapter))
        return STATUS_DELETE_PENDING;
    if (DxgkAcquireKmdCall(Adapter))
    {
        RtlZeroMemory(&Visibility, sizeof(Visibility));
        Visibility.VidPnSourceId = VidPnSourceId;
        Visibility.Visible = OnDesktop;
        Status = DXGK_CB(Adapter, DxgkDdiSetVidPnSourceVisibility)(Adapter->MiniportDeviceContext, &Visibility);
        DxgkReleaseKmdCall(Adapter);
    }
    DxgkEndKmdTransaction(Adapter);
    return Status;
}

static BOOLEAN
DxgkpSourceHasMonitor(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ D3DDDI_VIDEO_PRESENT_SOURCE_ID VidPnSourceId)
{
    D3DDDI_VIDEO_PRESENT_TARGET_ID UsedTargets[DXGKP_MAX_PATHS];
    D3DDDI_VIDEO_PRESENT_SOURCE_ID UsedTargetSources[DXGKP_MAX_PATHS];
    BOOLEAN UsedSources[DXGKP_MAX_SOURCES];
    BOOLEAN Driven = FALSE;
    D3DKMDT_HVIDPN hVidPn;
    PDXGKP_VIDPN VidPn;
    PLIST_ENTRY Entry;
    ULONG UsedTargetCount = 0;
    ULONG FreeTargets = 0;
    ULONG Rank = 0;
    ULONG Index;
    KIRQL OldIrql;
    SIZE_T PathIndex;

    PAGED_CODE();
    ASSERT(Adapter != NULL);

    if (VidPnSourceId >= Adapter->NumberOfVideoPresentSources || VidPnSourceId >= DXGKP_MAX_SOURCES)
        return FALSE;
    RtlZeroMemory(UsedSources, sizeof(UsedSources));
    (VOID)KeWaitForSingleObject(&Adapter->VidPnMutex, Executive, KernelMode, FALSE, NULL);
    hVidPn = Adapter->VidPnCommitted ? (D3DKMDT_HVIDPN)Adapter->VidPn : NULL;
    if (hVidPn != NULL && !DxgkVidPnReference(hVidPn))
        hVidPn = NULL;
    KeReleaseMutex(&Adapter->VidPnMutex, FALSE);
    if (hVidPn != NULL)
    {
        VidPn = (PDXGKP_VIDPN)hVidPn;
        for (PathIndex = 0; PathIndex < VidPn->NumPaths && UsedTargetCount < RTL_NUMBER_OF(UsedTargets); PathIndex++)
        {
            if (VidPn->Paths[PathIndex].VidPnSourceId < DXGKP_MAX_SOURCES)
                UsedSources[VidPn->Paths[PathIndex].VidPnSourceId] = TRUE;
            UsedTargetSources[UsedTargetCount] = VidPn->Paths[PathIndex].VidPnSourceId;
            UsedTargets[UsedTargetCount++] = VidPn->Paths[PathIndex].VidPnTargetId;
        }
        DxgkVidPnDestroy(hVidPn);
    }
    for (Index = 0; Index < VidPnSourceId; Index++)
    {
        if (!UsedSources[Index])
            Rank++;
    }

    KeAcquireSpinLock(&Adapter->ChildListLock, &OldIrql);
    for (Entry = Adapter->ChildListHead.Flink; Entry != &Adapter->ChildListHead; Entry = Entry->Flink)
    {
        PDXGK_CHILD_PDO_EXTENSION Child = CONTAINING_RECORD(Entry, DXGK_CHILD_PDO_EXTENSION, ListEntry);

        if (!Child->Present || Child->Joined || !Child->Connected ||
            Child->Descriptor.ChildDeviceType != TypeVideoOutput)
        {
            continue;
        }
        for (Index = 0; Index < UsedTargetCount && UsedTargets[Index] != Child->Descriptor.ChildUid; Index++)
            ;
        if (Index == UsedTargetCount)
            FreeTargets++;
        else if (UsedTargetSources[Index] == VidPnSourceId)
            Driven = TRUE;
    }
    KeReleaseSpinLock(&Adapter->ChildListLock, OldIrql);
    return Driven || (!UsedSources[VidPnSourceId] && Rank < FreeTargets);
}

/*
 * The monitors on the targets the GDI display's source drives in the
 * committed topology, as a pool array ended by a NULL pdo; each pdo is
 * referenced for the caller.  PASSIVE_LEVEL.
 */
static NTSTATUS
DxgkpEnumMonitorPdos(
    _In_opt_ PDXGKRNL_ADAPTER Adapter,
    _In_ D3DDDI_VIDEO_PRESENT_SOURCE_ID VidPnSourceId,
    _Outptr_ PVIDEO_MONITOR_DEVICE *Monitors)
{
    D3DDDI_VIDEO_PRESENT_TARGET_ID Targets[DXGKP_MAX_PATHS];
    PVIDEO_MONITOR_DEVICE Array;
    D3DKMDT_HVIDPN hVidPn = NULL;
    PDXGKP_VIDPN VidPn;
    ULONG TargetCount = 0;
    ULONG Count = 0;
    ULONG Index;
    KIRQL OldIrql;
    SIZE_T PathIndex;

    PAGED_CODE();

    *Monitors = NULL;
    if (Adapter != NULL)
    {
        (VOID)KeWaitForSingleObject(&Adapter->VidPnMutex, Executive, KernelMode, FALSE, NULL);
        hVidPn = Adapter->VidPnCommitted ? (D3DKMDT_HVIDPN)Adapter->VidPn : NULL;
        if (hVidPn != NULL && !DxgkVidPnReference(hVidPn))
            hVidPn = NULL;
        KeReleaseMutex(&Adapter->VidPnMutex, FALSE);
    }
    if (hVidPn != NULL)
    {
        VidPn = (PDXGKP_VIDPN)hVidPn;
        /* The desktop display device names the source of the first path */
        if (VidPnSourceId == D3DDDI_ID_UNINITIALIZED && VidPn->NumPaths != 0)
            VidPnSourceId = VidPn->Paths[0].VidPnSourceId;
        for (PathIndex = 0; PathIndex < VidPn->NumPaths && TargetCount < RTL_NUMBER_OF(Targets); PathIndex++)
        {
            if (VidPn->Paths[PathIndex].VidPnSourceId == VidPnSourceId)
                Targets[TargetCount++] = VidPn->Paths[PathIndex].VidPnTargetId;
        }
        DxgkVidPnDestroy(hVidPn);
    }

    Array = ExAllocatePoolZero(NonPagedPool, (TargetCount + 1) * sizeof(VIDEO_MONITOR_DEVICE), TAG_DXGK_DISPLAY);
    if (Array == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    if (TargetCount != 0)
    {
        KeAcquireSpinLock(&Adapter->ChildListLock, &OldIrql);
        for (Index = 0; Index < TargetCount; Index++)
        {
            PLIST_ENTRY Entry;

            for (Entry = Adapter->ChildListHead.Flink; Entry != &Adapter->ChildListHead; Entry = Entry->Flink)
            {
                PDXGK_CHILD_PDO_EXTENSION Child = CONTAINING_RECORD(Entry, DXGK_CHILD_PDO_EXTENSION, ListEntry);

                if (!Child->Present || !Child->Connected || Child->DeviceObject == NULL ||
                    Child->Descriptor.ChildDeviceType != TypeVideoOutput ||
                    Child->Descriptor.ChildUid != Targets[Index])
                {
                    continue;
                }
                ObReferenceObject(Child->DeviceObject);
                Array[Count].pdo = Child->DeviceObject;
                Array[Count].flag = DXGKP_MONITOR_STATE_ACTIVE | DXGKP_MONITOR_STATE_ATTACHED;
                Array[Count].HwID = Child->Descriptor.ChildUid;
                Array[Count].Internal =
                    Child->Descriptor.ChildCapabilities.Type.VideoOutput.InterfaceTechnology == D3DKMDT_VOT_INTERNAL;
                Count++;
                break;
            }
        }
        KeReleaseSpinLock(&Adapter->ChildListLock, OldIrql);
    }
    ASSERT(Count <= TargetCount);
    ASSERT(Array[Count].pdo == NULL);
    *Monitors = Array;
    return STATUS_SUCCESS;
}

static
BOOLEAN
DxgkpUnmapRetiredShadowFbLocked(
    _Inout_ PDXGKP_RETIRED_SHADOW_FB *List,
    _In_ PVOID Fb,
    _Inout_ PVOID *FreeFb)
{
    PDXGKP_RETIRED_SHADOW_FB *Link;
    PDXGKP_RETIRED_SHADOW_FB Retired;

    for (Link = List; *Link != NULL; Link = &(*Link)->Next)
    {
        Retired = *Link;
        if (Retired->Fb != Fb)
            continue;
        if (--Retired->MapCount <= 0)
        {
            *Link = Retired->Next;
            *FreeFb = Retired->Fb;
            ExFreePoolWithTag(Retired, TAG_DXGK_DISPLAY);
        }
        return TRUE;
    }
    return FALSE;
}

/* The window surface requests of the display driver, the same for every display device */
static NTSTATUS
DxgkpRedirectionSurfaceControl(
    _In_opt_ PDXGKRNL_ADAPTER Adapter,
    _In_ ULONG IoControlCode,
    _In_ KPROCESSOR_MODE RequestorMode,
    _Inout_opt_ PVOID Buffer,
    _In_ ULONG InputLength,
    _In_ ULONG OutputLength,
    _Out_ PULONG_PTR BytesReturned)
{
    NTSTATUS Status;

    PAGED_CODE();
    *BytesReturned = 0;
    if (RequestorMode != KernelMode)
        return STATUS_ACCESS_DENIED;

    switch (IoControlCode)
    {
        case IOCTL_VIDEO_DXGK_CREATE_REDIRECTION_SURFACE:
            if (Buffer == NULL || InputLength != sizeof(DXGK_REDIRECTION_SURFACE_CREATE) ||
                OutputLength < sizeof(DXGK_REDIRECTION_SURFACE_CREATE))
            {
                return STATUS_BUFFER_TOO_SMALL;
            }
            if (Adapter == NULL)
                return STATUS_DEVICE_NOT_READY;
            Status = DxgkCreateRedirectionSurface(Adapter, NULL, (PDXGK_REDIRECTION_SURFACE_CREATE)Buffer);
            if (NT_SUCCESS(Status))
                *BytesReturned = sizeof(DXGK_REDIRECTION_SURFACE_CREATE);
            return Status;

        case IOCTL_VIDEO_DXGK_DESTROY_REDIRECTION_SURFACE:
            if (Buffer == NULL || InputLength != sizeof(DXGK_REDIRECTION_SURFACE_DESTROY))
                return STATUS_BUFFER_TOO_SMALL;
            if (Adapter == NULL)
                return STATUS_DEVICE_NOT_READY;
            return DxgkDestroyRedirectionSurface(Adapter, (PDXGK_REDIRECTION_SURFACE_DESTROY)Buffer);

        case IOCTL_VIDEO_DXGK_ASSOCIATE_REDIRECTION_SURFACE:
            if (Buffer == NULL || InputLength != sizeof(DXGK_REDIRECTION_SURFACE_ASSOCIATE) || OutputLength != 0)
                return STATUS_INFO_LENGTH_MISMATCH;
            if (Adapter == NULL)
                return STATUS_DEVICE_NOT_READY;
            return DxgkAssociateRedirectionSurface(Adapter, (PDXGK_REDIRECTION_SURFACE_ASSOCIATE)Buffer);

        case IOCTL_VIDEO_DXGK_SYNCHRONIZE_REDIRECTION_SURFACES:
            if (Buffer == NULL || OutputLength != InputLength)
                return STATUS_INFO_LENGTH_MISMATCH;
            if (Adapter == NULL)
                return STATUS_DEVICE_NOT_READY;
            Status = DxgkSynchronizeRedirectionSurfaces(Adapter, (PDXGK_REDIRECTION_SURFACES_SYNC)Buffer, InputLength);
            if (NT_SUCCESS(Status))
                *BytesReturned = ((PDXGK_REDIRECTION_SURFACES_SYNC)Buffer)->StructSize;
            return Status;

        default:
            ASSERT(FALSE);
            return STATUS_NOT_SUPPORTED;
    }
}

/* ========================================================================
 * DxgkpDisplayDispatch -- IRP_MJ_DEVICE_CONTROL handler for \Device\Video0
 *
 * Handles IOCTL_VIDEO_* requests from cdd and win32k.
 * ====================================================================== */
/* The window manager's graphics requests: internal, kernel mode, METHOD_NEITHER, one structure in and out */
static
BOOLEAN
DxgkpDisplayResolveRequest(
    _In_ PIRP Irp,
    _Out_ PULONG IoControlCode,
    _Outptr_result_maybenull_ PVOID *Buffer)
{
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    ULONG Code = Stack->Parameters.DeviceIoControl.IoControlCode;

    *IoControlCode = Code;
    *Buffer = Irp->AssociatedIrp.SystemBuffer;
    if (Code == IOCTL_DXGK_GDI_INIT_WIN32K_CALLBACKS)
        *IoControlCode = IOCTL_VIDEO_INIT_WIN32K_CALLBACKS;
    else if (Code == IOCTL_DXGK_GDI_USE_DEVICE_IN_SESSION)
        *IoControlCode = IOCTL_VIDEO_USE_DEVICE_IN_SESSION;
    else if (Code != IOCTL_DXGK_GDI_QUERY_ADAPTER)
        return TRUE;

    *Buffer = NULL;
    if (Stack->MajorFunction != IRP_MJ_INTERNAL_DEVICE_CONTROL || Irp->RequestorMode != KernelMode)
        return FALSE;
    if (Stack->Parameters.DeviceIoControl.InputBufferLength != 0 &&
        Stack->Parameters.DeviceIoControl.Type3InputBuffer != Irp->UserBuffer)
    {
        return FALSE;
    }
    *Buffer = Irp->UserBuffer;
    return TRUE;
}

/* FIXME: Kind takes the value 2 measured for a display-only adapter and Adapter this graphics kernel's adapter object; what the engine does with either is unmeasured */
static
NTSTATUS
DxgkpGdiQueryAdapter(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _Out_writes_bytes_opt_(OutputLength) PVOID Buffer,
    _In_ ULONG OutputLength,
    _Out_ PULONG_PTR BytesReturned)
{
    PDXGKP_GDI_ADAPTER_ANSWER Answer = (PDXGKP_GDI_ADAPTER_ANSWER)Buffer;

    PAGED_CODE();
    ASSERT(Adapter != NULL);

    *BytesReturned = 0;
    if (Answer == NULL || OutputLength < sizeof(*Answer))
        return STATUS_BUFFER_TOO_SMALL;
    RtlZeroMemory(Answer, sizeof(*Answer));
    Answer->Kind = 2;
    Answer->Adapter = Adapter;
    Answer->AdapterLuid = Adapter->AdapterLuid;
    *BytesReturned = sizeof(*Answer);
    return STATUS_SUCCESS;
}

static BOOLEAN
DxgkpDisplayUnmapLeftFb(
    _In_ PDXGKP_DISPLAY_BRIDGE Bridge,
    _In_opt_ PVOID Fb)
{
    PVOID FreeFb = NULL;
    BOOLEAN Unmapped;

    PAGED_CODE();
    if (Fb == NULL)
        return FALSE;
    (VOID)KeWaitForSingleObject(&Bridge->LeaveMutex, Executive, KernelMode, FALSE, NULL);
    Unmapped = DxgkpUnmapRetiredShadowFbLocked(&Bridge->LeftFbs, Fb, &FreeFb);
    KeReleaseMutex(&Bridge->LeaveMutex, FALSE);
    ASSERT(FreeFb == NULL || Unmapped);
    ASSERT(FreeFb == NULL || FreeFb == Fb);
    if (FreeFb != NULL)
    {
        ExFreePoolWithTag(FreeFb, TAG_DXGK_DISPLAY);
        DXGKRNL_INFO("DISPLAY_BRIDGE: win32k left the screen %p of a removed adapter\n", Fb);
    }
    return Unmapped;
}

/* win32k hears of a removed display on its own thread, so it unmaps the screen after the adapter went */
static NTSTATUS
DxgkpDisplayUnmapAfterRemoval(
    _In_ PDXGKP_DISPLAY_BRIDGE Bridge,
    _In_ PIRP Irp)
{
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    PVOID RequestBuffer;
    ULONG IoControlCode;
    PVOID Fb;

    PAGED_CODE();
    if (!DxgkpDisplayResolveRequest(Irp, &IoControlCode, &RequestBuffer) ||
        IoControlCode != IOCTL_VIDEO_UNMAP_VIDEO_MEMORY ||
        RequestBuffer == NULL ||
        Stack->Parameters.DeviceIoControl.InputBufferLength < sizeof(VIDEO_MEMORY))
    {
        return STATUS_DEVICE_REMOVED;
    }
    Fb = ((PVIDEO_MEMORY)RequestBuffer)->RequestedVirtualAddress;
    if (DxgkpDisplayUnmapDetachedFb(Bridge, Fb) || DxgkpDisplayUnmapLeftFb(Bridge, Fb))
        return STATUS_SUCCESS;
    return STATUS_DEVICE_REMOVED;
}

static NTSTATUS
NTAPI
DxgkpDisplayDispatch(
    _In_ PDXGKP_DISPLAY_BRIDGE Bridge,
    _In_ PIRP           Irp)
{
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    NTSTATUS           Status = STATUS_NOT_SUPPORTED;
    ULONG              BytesReturned = 0;
    PDXGKRNL_ADAPTER   Adapter;
    ULONG              IoControlCode;
    PVOID              RequestBuffer;

    if (!ExAcquireRundownProtection(&Bridge->Rundown))
    {
        Status = DxgkpDisplayUnmapAfterRemoval(Bridge, Irp);
        Irp->IoStatus.Status = Status;
        Irp->IoStatus.Information = 0;
        IoCompleteRequest(Irp, IO_NO_INCREMENT);
        return Status;
    }
    Adapter = Bridge->Adapter;

    if (!DxgkpDisplayResolveRequest(Irp, &IoControlCode, &RequestBuffer))
    {
        ExReleaseRundownProtection(&Bridge->Rundown);
        Irp->IoStatus.Status = STATUS_INVALID_DEVICE_REQUEST;
        Irp->IoStatus.Information = 0;
        IoCompleteRequest(Irp, IO_NO_INCREMENT);
        return STATUS_INVALID_DEVICE_REQUEST;
    }

    switch (IoControlCode)
    {
        case IOCTL_DXGK_GDI_QUERY_ADAPTER:
        {
            ULONG_PTR Returned = 0;

            Status = Adapter != NULL ?
                     DxgkpGdiQueryAdapter(Adapter, RequestBuffer, Stack->Parameters.DeviceIoControl.OutputBufferLength, &Returned) :
                     STATUS_DEVICE_REMOVED;
            BytesReturned = (ULONG)Returned;
            break;
        }

        case IOCTL_VIDEO_INIT_WIN32K_CALLBACKS:
        {
            /*
             * win32k sends this to register its VideoPortCallout callback
             * and retrieve the physical device object.  We fill in the PDO
             * from the adapter so win32k can use it for PnP queries.
             */
            PVIDEO_WIN32K_CALLBACKS Callbacks = (PVIDEO_WIN32K_CALLBACKS)RequestBuffer;

            DXGKRNL_TRACE("DxgkpDisplayDispatch: IOCTL_VIDEO_INIT_WIN32K_CALLBACKS\n");

            if (Callbacks != NULL &&
                Stack->Parameters.DeviceIoControl.InputBufferLength >= sizeof(VIDEO_WIN32K_CALLBACKS) &&
                Stack->Parameters.DeviceIoControl.OutputBufferLength >= sizeof(VIDEO_WIN32K_CALLBACKS))
            {
                /* Return the physical device object for PnP queries */
                if (Adapter != NULL)
                    Callbacks->pPhysDeviceObject = Adapter->PhysicalDeviceObject;
                else
                    Callbacks->pPhysDeviceObject = NULL;

                Callbacks->bACPI = FALSE;
                Callbacks->DualviewFlags = 0;
                Status = STATUS_SUCCESS;
                if (Irp->RequestorMode == KernelMode && Callbacks->Callout != NULL)
                    Status = DxgkpBindWin32kSession(Bridge, IoGetCurrentProcess(), Callbacks);
                if (NT_SUCCESS(Status))
                    BytesReturned = sizeof(VIDEO_WIN32K_CALLBACKS);
            }
            else
            {
                Status = STATUS_BUFFER_TOO_SMALL;
            }
            break;
        }

        case IOCTL_VIDEO_USE_DEVICE_IN_SESSION:
        {
            PVIDEO_DEVICE_SESSION_STATUS SessionStatus = (PVIDEO_DEVICE_SESSION_STATUS)RequestBuffer;

            if (Irp->RequestorMode != KernelMode)
            {
                Status = STATUS_ACCESS_DENIED;
            }
            else if (SessionStatus == NULL || Adapter == NULL ||
                     Stack->Parameters.DeviceIoControl.InputBufferLength < sizeof(VIDEO_DEVICE_SESSION_STATUS) ||
                     Stack->Parameters.DeviceIoControl.OutputBufferLength < sizeof(VIDEO_DEVICE_SESSION_STATUS))
            {
                Status = STATUS_BUFFER_TOO_SMALL;
            }
            else
            {
                Status = DxgkpUseAdapterInSession(&Bridge->UseSessionId, Adapter, SessionStatus);
                if (NT_SUCCESS(Status))
                    BytesReturned = sizeof(VIDEO_DEVICE_SESSION_STATUS);
            }
            break;
        }

        case IOCTL_VIDEO_DXGK_QUERY_SOURCE_MONITOR:
            if (Irp->RequestorMode != KernelMode)
            {
                Status = STATUS_ACCESS_DENIED;
            }
            else if (Irp->AssociatedIrp.SystemBuffer == NULL ||
                     Stack->Parameters.DeviceIoControl.OutputBufferLength < sizeof(ULONG))
            {
                Status = STATUS_BUFFER_TOO_SMALL;
            }
            else
            {
                *(PULONG)Irp->AssociatedIrp.SystemBuffer = Adapter != NULL && DxgkpSourceHasMonitor(Adapter, 0);
                BytesReturned = sizeof(ULONG);
                Status = STATUS_SUCCESS;
            }
            break;

        case IOCTL_VIDEO_ENUM_MONITOR_PDO:
        {
            /*
             * win32k calls this to get a POINTER to an array of
             * VIDEO_MONITOR_DEVICE structures.  The output buffer is
             * &pMonitorDevices (a pointer-sized slot).
             *
             * The caller walks it up to the entry whose pdo is NULL, then
             * frees the array with ExFreePool.
             */
            DXGKRNL_TRACE("DxgkpDisplayDispatch: IOCTL_VIDEO_ENUM_MONITOR_PDO\n");

            if (Irp->AssociatedIrp.SystemBuffer != NULL &&
                Stack->Parameters.DeviceIoControl.OutputBufferLength >= sizeof(PVOID))
            {
                PVIDEO_MONITOR_DEVICE MonArray;

                Status = DxgkpEnumMonitorPdos(Adapter, D3DDDI_ID_UNINITIALIZED, &MonArray);
                if (NT_SUCCESS(Status))
                {
                    *(PVIDEO_MONITOR_DEVICE *)Irp->AssociatedIrp.SystemBuffer = MonArray;
                    BytesReturned = sizeof(PVOID);
                }
            }
            else
            {
                Status = STATUS_BUFFER_TOO_SMALL;
            }
            break;
        }

        case IOCTL_VIDEO_QUERY_NUM_AVAIL_MODES:
        {
            PVIDEO_NUM_MODES NumModes =
                (PVIDEO_NUM_MODES)Irp->AssociatedIrp.SystemBuffer;

            DXGKRNL_TRACE("DxgkpDisplayDispatch: IOCTL_VIDEO_QUERY_NUM_AVAIL_MODES\n");

            if (NumModes != NULL &&
                Stack->Parameters.DeviceIoControl.OutputBufferLength >= sizeof(VIDEO_NUM_MODES))
            {
                Status = STATUS_NOT_SUPPORTED;
                if (Adapter != NULL && Adapter->MiniportContext != NULL)
                {
                    DxgkVidPnForgetDesktopModes(Adapter);
                    Status = DxgkVidPnQueryVideoModes(Adapter, D3DDDI_ID_ALL, NULL, 0, &NumModes->NumModes, FALSE);
                    if (!NT_SUCCESS(Status) && !Adapter->MiniportContext->IsDisplayOnlyDriver &&
                        !DxgkResetHoldsMiniport(Adapter))
                        break;
                }
                if (!NT_SUCCESS(Status))
                    NumModes->NumModes = 1;
                NumModes->ModeInformationLength = sizeof(VIDEO_MODE_INFORMATION);
                BytesReturned = sizeof(VIDEO_NUM_MODES);
                Status = STATUS_SUCCESS;
            }
            else
            {
                Status = STATUS_BUFFER_TOO_SMALL;
            }
            break;
        }

        case IOCTL_VIDEO_QUERY_AVAIL_MODES:
        case IOCTL_VIDEO_QUERY_CURRENT_MODE:
        {
            PVIDEO_MODE_INFORMATION ModeInfo =
                (PVIDEO_MODE_INFORMATION)Irp->AssociatedIrp.SystemBuffer;
            ULONG CommittedWidth;
            ULONG CommittedHeight;
            ULONG Orientation;

            DXGKRNL_TRACE("DxgkpDisplayDispatch: IOCTL_VIDEO_QUERY_%s\n",
                          Stack->Parameters.DeviceIoControl.IoControlCode ==
                          IOCTL_VIDEO_QUERY_AVAIL_MODES ? "AVAIL_MODES" : "CURRENT_MODE");

            if (ModeInfo != NULL &&
                Stack->Parameters.DeviceIoControl.OutputBufferLength >= sizeof(VIDEO_MODE_INFORMATION))
            {
                if (Adapter != NULL && Adapter->MiniportContext != NULL)
                {
                    ULONG ModeCount;

                    Status = DxgkVidPnQueryVideoModes(Adapter, D3DDDI_ID_ALL, ModeInfo,
                                Stack->Parameters.DeviceIoControl.OutputBufferLength / sizeof(*ModeInfo),
                                &ModeCount, Stack->Parameters.DeviceIoControl.IoControlCode == IOCTL_VIDEO_QUERY_CURRENT_MODE);
                    if (NT_SUCCESS(Status))
                        BytesReturned = ModeCount * sizeof(*ModeInfo);
                    if (NT_SUCCESS(Status) ||
                        (!Adapter->MiniportContext->IsDisplayOnlyDriver && !DxgkResetHoldsMiniport(Adapter)))
                        break;
                }
                DxgkpSnapshotCommittedDisplayState(Adapter, &CommittedWidth, &CommittedHeight, NULL);
                Orientation = Adapter != NULL && CommittedWidth != 0 && CommittedHeight != 0 ? DxgkVidPnGetSourceOrientation(Adapter, 0) : 0;
                if (DisplayTurnSwapsSize(Orientation))
                {
                    ULONG ScanoutWidth = CommittedWidth;

                    CommittedWidth = CommittedHeight;
                    CommittedHeight = ScanoutWidth;
                }
                RtlZeroMemory(ModeInfo, sizeof(VIDEO_MODE_INFORMATION));

                ModeInfo->Length = sizeof(VIDEO_MODE_INFORMATION);
                ModeInfo->ModeIndex = 0;
                ModeInfo->VisScreenWidth = CommittedWidth != 0 ?
                                           CommittedWidth :
                                           (Adapter && Adapter->PostDisplayWidth) ?
                                           Adapter->PostDisplayWidth : 1024;
                ModeInfo->VisScreenHeight = CommittedHeight != 0 ?
                                            CommittedHeight :
                                            (Adapter && Adapter->PostDisplayHeight) ?
                                            Adapter->PostDisplayHeight : 768;
                ModeInfo->ScreenStride = ModeInfo->VisScreenWidth * 4;
                ModeInfo->NumberOfPlanes = 1;
                ModeInfo->BitsPerPlane = 32;
                ModeInfo->Frequency = 60;
                ModeInfo->XMillimeter = 320;
                ModeInfo->YMillimeter = 240;
                ModeInfo->NumberRedBits = 8;
                ModeInfo->NumberGreenBits = 8;
                ModeInfo->NumberBlueBits = 8;
                ModeInfo->RedMask = 0x00FF0000;
                ModeInfo->GreenMask = 0x0000FF00;
                ModeInfo->BlueMask = 0x000000FF;
                ModeInfo->AttributeFlags = VIDEO_MODE_COLOR | VIDEO_MODE_GRAPHICS;
                ModeInfo->VideoMemoryBitmapWidth = ModeInfo->VisScreenWidth;
                ModeInfo->VideoMemoryBitmapHeight = ModeInfo->VisScreenHeight;
                ModeInfo->DriverSpecificAttributeFlags = DXGK_DISP_DRIVERSPEC_SYSMEM_FB |
                                                         (Orientation << DXGK_DISP_DRIVERSPEC_ORIENTATION_SHIFT);

                BytesReturned = sizeof(VIDEO_MODE_INFORMATION);
                Status = STATUS_SUCCESS;
            }
            else
            {
                Status = STATUS_BUFFER_TOO_SMALL;
            }
            break;
        }

        case IOCTL_VIDEO_SET_CURRENT_MODE:
        {
            PVIDEO_MODE Mode = Irp->AssociatedIrp.SystemBuffer;

            DXGKRNL_TRACE("DxgkpDisplayDispatch: IOCTL_VIDEO_SET_CURRENT_MODE\n");
            if (Mode == NULL || Stack->Parameters.DeviceIoControl.InputBufferLength < sizeof(*Mode))
            {
                Status = STATUS_BUFFER_TOO_SMALL;
                break;
            }
            Status = DxgkVidPnSetVideoMode(Adapter, D3DDDI_ID_ALL, Mode->RequestedMode);
            break;
        }

        case IOCTL_VIDEO_DXGK_SET_SOURCE_ON_DESKTOP:
            if (Irp->RequestorMode != KernelMode)
                Status = STATUS_ACCESS_DENIED;
            else if (Irp->AssociatedIrp.SystemBuffer == NULL ||
                     Stack->Parameters.DeviceIoControl.InputBufferLength < sizeof(ULONG))
                Status = STATUS_BUFFER_TOO_SMALL;
            else
                Status = DxgkpSetSourceOnDesktop(Adapter, 0, *(PULONG)Irp->AssociatedIrp.SystemBuffer != 0);
            break;

        case IOCTL_VIDEO_DXGK_QUERY_SOURCE_ON_DESKTOP:
            if (Irp->RequestorMode != KernelMode)
                Status = STATUS_ACCESS_DENIED;
            else if (Irp->AssociatedIrp.SystemBuffer == NULL ||
                     Stack->Parameters.DeviceIoControl.OutputBufferLength < sizeof(ULONG))
                Status = STATUS_BUFFER_TOO_SMALL;
            else
                Status = DxgkpQuerySourceOnDesktop(Adapter, 0, Irp->AssociatedIrp.SystemBuffer);
            if (NT_SUCCESS(Status))
                BytesReturned = sizeof(ULONG);
            break;

        case IOCTL_VIDEO_MAP_VIDEO_MEMORY:
        {
            /*
             * The display driver requests a mapping of the video framebuffer.
             *
             * For DOD (Display Only Driver) miniports like viogpudo, there
             * is no memory-mapped framebuffer BAR.  The GPU uses
             * command-based updates via VirtIO queues.  We allocate a
             * shadow framebuffer in system memory and return it.
             *
             * Completed CDD updates are submitted through
             * DxgkDdiPresentDisplayOnly. Display-only VBlank timing remains
             * independent from framebuffer publication.
             */
            PVIDEO_MEMORY VideoMemory =
                (PVIDEO_MEMORY)Irp->AssociatedIrp.SystemBuffer;
            PVIDEO_MEMORY_INFORMATION MemoryInfo =
                (PVIDEO_MEMORY_INFORMATION)Irp->AssociatedIrp.SystemBuffer;

            DXGKRNL_TRACE("DxgkpDisplayDispatch: IOCTL_VIDEO_MAP_VIDEO_MEMORY\n");

            if (VideoMemory != NULL &&
                Stack->Parameters.DeviceIoControl.InputBufferLength >= sizeof(VIDEO_MEMORY) &&
                Stack->Parameters.DeviceIoControl.OutputBufferLength >= sizeof(VIDEO_MEMORY_INFORMATION))
            {
                DXGKRNL_SHARED_SURFACE_SNAPSHOT SharedSurface;
                ULONG Width;
                ULONG Height;
                ULONG FbSize;
                PVOID FbVa;
                PVOID OldFb = NULL;
                BOOLEAN ReuseExisting;
                BOOLEAN StartTimer;
                BOOLEAN SnapshotHeld = TRUE;

                if (DxgkpDisplayMapDetachedFb(Bridge, &FbVa, &FbSize))
                {
                    MemoryInfo->VideoRamBase = FbVa;
                    MemoryInfo->VideoRamLength = FbSize;
                    MemoryInfo->FrameBufferBase = FbVa;
                    MemoryInfo->FrameBufferLength = FbSize;
                    BytesReturned = sizeof(VIDEO_MEMORY_INFORMATION);
                    Status = STATUS_SUCCESS;
                    break;
                }

                if (Adapter == NULL)
                {
                    Status = STATUS_DEVICE_NOT_READY;
                    break;
                }

                if (Adapter->MiniportContext != NULL &&
                    !Adapter->MiniportContext->IsDisplayOnlyDriver)
                {
                    Status = DxgkpEnsureSharedDisplaySurfaces(
                                 Adapter,
                                 0);
                    if (!NT_SUCCESS(Status))
                        break;
                }

                Status = DxgkpAcquireSharedSurfaceSnapshot(Adapter, &SharedSurface);
                if (!NT_SUCCESS(Status))
                    break;
                Width = SharedSurface.CommittedWidth != 0 ? (ULONG)SharedSurface.DesktopSize.cx : 1024;
                Height = SharedSurface.CommittedHeight != 0 ? (ULONG)SharedSurface.DesktopSize.cy : 768;

                if (Width == 0 ||
                    Height == 0 ||
                    Width > (MAXULONG / 4) ||
                    Height > (MAXULONG / (Width * 4)))
                {
                    DxgkpReleaseSharedSurfaceSnapshot(&SharedSurface);
                    Status = STATUS_INVALID_PARAMETER;
                    break;
                }

                FbSize = Width * Height * 4;

                /*
                 * Allocate the system-memory primary from NonPagedPool. This
                 * is where cdd renders completed GDI updates.
                 */
                FbVa = ExAllocatePoolZero(NonPagedPool, FbSize, TAG_DXGK_DISPLAY);
                if (FbVa == NULL)
                {
                    DxgkpReleaseSharedSurfaceSnapshot(&SharedSurface);
                    Status = STATUS_INSUFFICIENT_RESOURCES;
                    break;
                }

                DXGKRNL_TRACE("DxgkpDisplayDispatch: shadow FB at VA=%p size=0x%lX\n",
                              FbVa, FbSize);

                ReuseExisting = SharedSurface.ShadowFb != NULL &&
                                (SharedSurface.ShadowFbPoolOwned ?
                                     SharedSurface.ShadowFbSize == FbSize && SharedSurface.ShadowFbPitch == Width * 4 :
                                     SharedSurface.Orientation == 0);
                StartTimer = SharedSurface.VidPnCommitted;
                if (ReuseExisting)
                {
                    ExFreePoolWithTag(FbVa, TAG_DXGK_DISPLAY);
                    FbVa = SharedSurface.ShadowFb;
                    FbSize = SharedSurface.ShadowFbSize;
                    if (FbSize == 0)
                    {
                        DxgkpReleaseSharedSurfaceSnapshot(&SharedSurface);
                        Status = STATUS_INVALID_BUFFER_SIZE;
                        break;
                    }
                    InterlockedIncrement(&Adapter->ShadowFbMapCount);
                }
                else
                {
                    PDXGKP_RETIRED_SHADOW_FB Retired;

                    DxgkpReleaseSharedSurfaceSnapshot(&SharedSurface);
                    SnapshotHeld = FALSE;
                    Retired = ExAllocatePoolZero(NonPagedPool, sizeof(*Retired), TAG_DXGK_DISPLAY);
                    if (Retired == NULL)
                    {
                        ExFreePoolWithTag(FbVa, TAG_DXGK_DISPLAY);
                        Status = STATUS_INSUFFICIENT_RESOURCES;
                        break;
                    }
                    DxgkpStopPresentTimer(Adapter);
                    (VOID)KeWaitForSingleObject(&Adapter->SharedPrimaryMutex, Executive, KernelMode, FALSE, NULL);
                    DxgkpBeginSharedSurfaceMutationLocked(Adapter);
                    if (Adapter->ShadowFbPoolOwned)
                    {
                        if (Adapter->ShadowFbMapCount > 0)
                        {
                            Retired->Fb = Adapter->ShadowFb;
                            Retired->MapCount = Adapter->ShadowFbMapCount;
                            Retired->Next = Adapter->RetiredShadowFbs;
                            Adapter->RetiredShadowFbs = Retired;
                            Retired = NULL;
                        }
                        else
                        {
                            OldFb = Adapter->ShadowFb;
                        }
                    }
                    Adapter->ShadowFb = FbVa;
                    Adapter->ShadowFbPitch = Width * 4;
                    Adapter->ShadowFbSize = FbSize;
                    Adapter->ShadowFbPoolOwned = TRUE;
                    Adapter->ShadowFbMapCount = 1;
                    DxgkpEndSharedSurfaceMutationLocked(Adapter);
                    KeReleaseMutex(&Adapter->SharedPrimaryMutex, FALSE);
                    if (OldFb != NULL)
                        ExFreePoolWithTag(OldFb, TAG_DXGK_DISPLAY);
                    if (Retired != NULL)
                        ExFreePoolWithTag(Retired, TAG_DXGK_DISPLAY);
                }

                if (StartTimer)
                    DxgkpStartPresentTimer(Adapter);

                MemoryInfo->VideoRamBase = FbVa;
                MemoryInfo->VideoRamLength = FbSize;
                MemoryInfo->FrameBufferBase = FbVa;
                MemoryInfo->FrameBufferLength = FbSize;
                if (SnapshotHeld)
                    DxgkpReleaseSharedSurfaceSnapshot(&SharedSurface);

                BytesReturned = sizeof(VIDEO_MEMORY_INFORMATION);
                Status = STATUS_SUCCESS;
            }
            else
            {
                Status = STATUS_BUFFER_TOO_SMALL;
            }
            break;
        }

        case IOCTL_VIDEO_UNMAP_VIDEO_MEMORY:
        {
            PVIDEO_MEMORY VideoMemory = (PVIDEO_MEMORY)Irp->AssociatedIrp.SystemBuffer;
            PVOID RequestedVa = NULL;

            DXGKRNL_TRACE("DxgkpDisplayDispatch: IOCTL_VIDEO_UNMAP_VIDEO_MEMORY\n");
            if (VideoMemory != NULL &&
                Stack->Parameters.DeviceIoControl.InputBufferLength >= sizeof(VIDEO_MEMORY))
            {
                RequestedVa = VideoMemory->RequestedVirtualAddress;
            }
            if (DxgkpDisplayUnmapDetachedFb(Bridge, RequestedVa) || DxgkpDisplayUnmapLeftFb(Bridge, RequestedVa))
            {
                Status = STATUS_SUCCESS;
                break;
            }
            if (Adapter != NULL)
            {
                PVOID OldFb = NULL;
                PVOID UnmappedFb = NULL;
                BOOLEAN LastMapping = FALSE;
                BOOLEAN RestartTimer = FALSE;
                LONG MapCount;

                (VOID)KeWaitForSingleObject(&Adapter->SharedPrimaryMutex, Executive, KernelMode, FALSE, NULL);
                if (RequestedVa != NULL && DxgkpUnmapRetiredShadowFbLocked(&Adapter->RetiredShadowFbs, RequestedVa, &OldFb))
                {
                    NOTHING;
                }
                else if (RequestedVa != NULL && RequestedVa == Adapter->RetiredShadowAllocationFb)
                {
                    DxgkpBeginSharedSurfaceMutationLocked(Adapter);
                    DxgkpDestroyRetiredShadowLocked(Adapter);
                    DxgkpEndSharedSurfaceMutationLocked(Adapter);
                }
                else if (!Adapter->ShadowFbPoolOwned &&
                         RequestedVa != NULL &&
                         RequestedVa == Adapter->ShadowFb &&
                         Adapter->ShadowFbMapCount > 0)
                {
                    InterlockedDecrement(&Adapter->ShadowFbMapCount);
                }
                else if (Adapter->ShadowFbPoolOwned &&
                         (RequestedVa == NULL || RequestedVa == Adapter->ShadowFb))
                {
                    for (;;)
                    {
                        MapCount = InterlockedCompareExchange(&Adapter->ShadowFbMapCount, 0, 0);
                        if (MapCount <= 1)
                        {
                            LastMapping = TRUE;
                            UnmappedFb = Adapter->ShadowFb;
                            break;
                        }
                        if (InterlockedCompareExchange(&Adapter->ShadowFbMapCount, MapCount - 1, MapCount) == MapCount)
                            break;
                    }
                }
                KeReleaseMutex(&Adapter->SharedPrimaryMutex, FALSE);

                if (LastMapping)
                {
                    DxgkpStopPresentTimer(Adapter);
                    (VOID)KeWaitForSingleObject(&Adapter->SharedPrimaryMutex, Executive, KernelMode, FALSE, NULL);
                    DxgkpBeginSharedSurfaceMutationLocked(Adapter);
                    if (Adapter->ShadowFbPoolOwned && Adapter->ShadowFb == UnmappedFb)
                    {
                        if (InterlockedCompareExchange(&Adapter->ShadowFbMapCount, 0, 1) <= 1)
                        {
                            OldFb = Adapter->ShadowFb;
                            Adapter->ShadowFb = NULL;
                            Adapter->ShadowFbPitch = 0;
                            Adapter->ShadowFbSize = 0;
                            Adapter->ShadowFbPoolOwned = FALSE;
                            Adapter->ShadowFbMapCount = 0;
                        }
                        else
                        {
                            InterlockedDecrement(&Adapter->ShadowFbMapCount);
                            RestartTimer = Adapter->VidPnCommitted;
                        }
                    }
                    else if (UnmappedFb != NULL)
                    {
                        (VOID)DxgkpUnmapRetiredShadowFbLocked(&Adapter->RetiredShadowFbs, UnmappedFb, &OldFb);
                    }
                    DxgkpEndSharedSurfaceMutationLocked(Adapter);
                    KeReleaseMutex(&Adapter->SharedPrimaryMutex, FALSE);
                    if (RestartTimer)
                        DxgkpStartPresentTimer(Adapter);
                }
                if (OldFb != NULL)
                    ExFreePoolWithTag(OldFb, TAG_DXGK_DISPLAY);
            }
            Status = STATUS_SUCCESS;
            break;
        }

        case IOCTL_VIDEO_DXGK_PRESENT_DIRTY_RECT:
        {
            PVOID InputBuffer = Irp->AssociatedIrp.SystemBuffer;
            const RECTL *DirtyRects;
            SIZE_T HeaderSize;
            SIZE_T RequiredSize;
            LONG TraceSeq;
            ULONG Flags;
            ULONG RectCount;
            ULONG SourcePitch;
            ULONG SourceSize;
            ULONG MoveCount;
            DWM_MOVE_RECT Moves[DWM_PRESENT_MAX_MOVES];
            PVOID Source;

            HeaderSize = FIELD_OFFSET(DXGK_PRESENT_DIRTY_RECTS_INPUT, Rects);

            if (Irp->RequestorMode != KernelMode)
            {
                Status = STATUS_ACCESS_DENIED;
                break;
            }

            if (InputBuffer == NULL ||
                Stack->Parameters.DeviceIoControl.InputBufferLength < HeaderSize)
            {
                Status = STATUS_BUFFER_TOO_SMALL;
                break;
            }

            if (Adapter == NULL ||
                InterlockedCompareExchange(&Adapter->SharedSurfaceAvailable, 0, 0) == 0)
            {
                Status = STATUS_DEVICE_NOT_READY;
                break;
            }

            {
                PDXGK_PRESENT_DIRTY_RECTS_INPUT Input =
                    (PDXGK_PRESENT_DIRTY_RECTS_INPUT)InputBuffer;

                if (Input->RectCount > DXGK_PRESENT_DIRTY_MAX_RECTS ||
                    Input->RectCount > (MAXULONG - HeaderSize) /
                                           sizeof(Input->Rects[0]))
                {
                    Status = STATUS_NOT_SUPPORTED;
                    break;
                }
                RequiredSize = HeaderSize +
                    Input->RectCount * sizeof(Input->Rects[0]);
                if (Input->StructSize != RequiredSize ||
                    Stack->Parameters.DeviceIoControl.InputBufferLength !=
                        RequiredSize ||
                    (Input->Flags & ~DXGK_PRESENT_DIRTY_FLUSH) != 0 ||
                    Input->MoveCount > DWM_PRESENT_MAX_MOVES ||
                    (Input->MoveCount != 0 && !(Input->Flags & DXGK_PRESENT_DIRTY_FLUSH)))
                {
                    Status = STATUS_INVALID_PARAMETER;
                    break;
                }
                Flags = Input->Flags;
                RectCount = Input->RectCount;
                SourcePitch = Input->SourcePitch;
                SourceSize = Input->SourceSize;
                Source = (PVOID)Input->Source;
                DirtyRects = Input->Rects;
                MoveCount = Input->MoveCount;
                RtlCopyMemory(Moves, Input->Moves, MoveCount * sizeof(Moves[0]));
            }

            /* The source reaches DxgkDdiPresentDisplayOnly, whose pSource is kernel memory. */
            if ((RectCount == 0 && Flags == 0) ||
                Source == NULL || SourcePitch == 0 || SourceSize == 0 ||
                (ULONG_PTR)Source < (ULONG_PTR)MmSystemRangeStart)
            {
                Status = STATUS_INVALID_PARAMETER;
                break;
            }

            TraceSeq = InterlockedIncrement(&g_PresentDirtyTraceCount);
            if (TraceSeq <= DXGK_PRESENT_TRACE_LOG_LIMIT)
            {
                DXGKRNL_TRACE("DxgkpDisplayDispatch: IOCTL_VIDEO_DXGK_PRESENT_DIRTY_RECT "
                              "seq=%ld rects=%lu first=(%ld,%ld)-(%ld,%ld)\n",
                              TraceSeq,
                              RectCount,
                              RectCount != 0 ? DirtyRects[0].left : 0,
                              RectCount != 0 ? DirtyRects[0].top : 0,
                              RectCount != 0 ? DirtyRects[0].right : 0,
                              RectCount != 0 ? DirtyRects[0].bottom : 0);
            }

            /* CDD's worker owns this immutable source until the synchronous
             * PresentDisplayOnly call returns. The ordinary GDI paint path is
             * therefore no longer held behind the miniport's scan-out copy. */
            if (Flags & DXGK_PRESENT_DIRTY_FLUSH)
            {
                Status = DxgkpPresentSourceRects(Adapter,
                                                 0,
                                                 Source,
                                                 SourcePitch,
                                                 SourceSize,
                                                 DirtyRects,
                                                 RectCount,
                                                 Moves,
                                                 MoveCount,
                                                 0,
                                                 "cdd");
                if (!NT_SUCCESS(Status))
                {
                    break;
                }
            }

            Status = STATUS_SUCCESS;
            break;
        }

        case IOCTL_VIDEO_DXGK_PRESENT_CAPTURE:
        {
            DPT_REQUEST Request;
            PVOID Buffer = Irp->AssociatedIrp.SystemBuffer;
            LONG Result;
            if (!Buffer || Stack->Parameters.DeviceIoControl.InputBufferLength != sizeof(Request) ||
                Stack->Parameters.DeviceIoControl.OutputBufferLength < sizeof(DPT_DOMAIN))
            {
                Status = STATUS_BUFFER_TOO_SMALL;
                break;
            }
            RtlCopyMemory(&Request, Buffer, sizeof(Request));
            Result = DxgPresentTraceControl(&Request, Buffer, sizeof(DPT_DOMAIN));
            Status = Result == 0 ? STATUS_SUCCESS : STATUS_INVALID_PARAMETER;
            if (NT_SUCCESS(Status))
                BytesReturned = sizeof(DPT_DOMAIN);
            break;
        }

        case IOCTL_VIDEO_DXGK_PRESENT_STATS:
        {
            PDXGK_PRESENT_STATS Stats = (PDXGK_PRESENT_STATS)Irp->AssociatedIrp.SystemBuffer;

            if (Stats == NULL ||
                Stack->Parameters.DeviceIoControl.OutputBufferLength < sizeof(*Stats))
            {
                Status = STATUS_BUFFER_TOO_SMALL;
                break;
            }
            if (Adapter == NULL)
            {
                Status = STATUS_DEVICE_NOT_READY;
                break;
            }

            RtlZeroMemory(Stats, sizeof(*Stats));
            Stats->StructSize        = sizeof(*Stats);
            Stats->DirtyRectRequests = (ULONG)InterlockedCompareExchange(&g_PresentDirtyTraceCount, 0, 0);
            Stats->ScanoutCopies     = (ULONG)InterlockedCompareExchange(&g_ScanoutCopyCount, 0, 0);
            Stats->PendingDirtyRect  = 0;
            Stats->PresentCalls = (ULONG)InterlockedCompareExchange(&g_PresentCallCount, 0, 0);
            Stats->PresentTotalUs = (ULONGLONG)InterlockedCompareExchange64(&g_PresentCallTotalUs, 0, 0);
            Stats->PresentMaxUs = (ULONGLONG)InterlockedCompareExchange64(&g_PresentCallMaxUs, 0, 0);
            Stats->HardwarePointerSupported = Adapter->PointerCaps.Supported ? 1 : 0;
            Stats->PointerShapeCalls = (ULONG)InterlockedCompareExchange(&g_PointerShapeCallCount, 0, 0);
            Stats->PointerPositionCalls = (ULONG)InterlockedCompareExchange(&g_PointerPositionCallCount, 0, 0);
            Stats->PointerFailures = (ULONG)InterlockedCompareExchange(&g_PointerFailureCount, 0, 0);

            BytesReturned = sizeof(*Stats);
            Status = STATUS_SUCCESS;
            break;
        }

        case IOCTL_VIDEO_DXGK_CAPTURE_DESKTOP:
        {
            PDXGK_DESKTOP_CAPTURE Capture = Irp->AssociatedIrp.SystemBuffer;

            if (Irp->RequestorMode != KernelMode)
                Status = STATUS_ACCESS_DENIED;
            else if (Capture == NULL ||
                     Stack->Parameters.DeviceIoControl.InputBufferLength != sizeof(*Capture) ||
                     Stack->Parameters.DeviceIoControl.OutputBufferLength < sizeof(*Capture))
                Status = STATUS_BUFFER_TOO_SMALL;
            else if (Adapter == NULL)
                Status = STATUS_DEVICE_NOT_READY;
            else
            {
                Status = DxgkpCaptureDesktop(Adapter, Capture);
                if (NT_SUCCESS(Status))
                    BytesReturned = sizeof(*Capture);
            }
            break;
        }

        case IOCTL_VIDEO_DXGK_CREATE_REDIRECTION_SURFACE:
        case IOCTL_VIDEO_DXGK_DESTROY_REDIRECTION_SURFACE:
        case IOCTL_VIDEO_DXGK_ASSOCIATE_REDIRECTION_SURFACE:
        case IOCTL_VIDEO_DXGK_SYNCHRONIZE_REDIRECTION_SURFACES:
        {
            ULONG_PTR Returned;

            Status = DxgkpRedirectionSurfaceControl(Adapter,
                                                    Stack->Parameters.DeviceIoControl.IoControlCode,
                                                    Irp->RequestorMode,
                                                    Irp->AssociatedIrp.SystemBuffer,
                                                    Stack->Parameters.DeviceIoControl.InputBufferLength,
                                                    Stack->Parameters.DeviceIoControl.OutputBufferLength,
                                                    &Returned);
            BytesReturned = (ULONG)Returned;
            break;
        }

        case IOCTL_VIDEO_DXGK_GPU_ESCAPE:
        {
            /* Opaque display-driver -> miniport escape conduit: the buffered
             * payload goes to DxgkDdiEscape verbatim and is rewritten in
             * place with the miniport's reply. dxgkrnl stays vendor-blind. */
            PVOID Buffer = Irp->AssociatedIrp.SystemBuffer;
            ULONG InLen = Stack->Parameters.DeviceIoControl.InputBufferLength;
            ULONG OutLen = Stack->Parameters.DeviceIoControl.OutputBufferLength;
            ULONG BufferBytes = (InLen > OutLen) ? InLen : OutLen;
            PDXGKRNL_ADAPTER EscapeAdapter = Adapter;
            DXGKARG_ESCAPE EscapeArgs;

            if (Irp->RequestorMode != KernelMode)
            {
                Status = STATUS_ACCESS_DENIED;
                break;
            }
            if (Buffer == NULL || BufferBytes == 0)
            {
                Status = STATUS_INVALID_PARAMETER;
                break;
            }
            if (EscapeAdapter == NULL)
            {
                Status = STATUS_DEVICE_NOT_READY;
                break;
            }
            if (DXGK_CB(EscapeAdapter, DxgkDdiEscape) == NULL)
            {
                Status = STATUS_NOT_SUPPORTED;
                break;
            }

            RtlZeroMemory(&EscapeArgs, sizeof(EscapeArgs));
            EscapeArgs.pPrivateDriverData = Buffer;
            EscapeArgs.PrivateDriverDataSize = BufferBytes;

            if (!DxgkAcquireMiniportCallback(EscapeAdapter))
            {
                Status = STATUS_DELETE_PENDING;
                break;
            }
            Status = DXGK_CB(EscapeAdapter, DxgkDdiEscape)(EscapeAdapter->MiniportDeviceContext, &EscapeArgs);
            DxgkReleaseMiniportCallback(EscapeAdapter);

            if (NT_SUCCESS(Status))
                BytesReturned = OutLen;
            break;
        }

        case IOCTL_VIDEO_RESET_DEVICE:
        {
            DXGKRNL_TRACE("DxgkpDisplayDispatch: IOCTL_VIDEO_RESET_DEVICE\n");
            Status = STATUS_SUCCESS;
            break;
        }

        case IOCTL_VIDEO_QUERY_COLOR_CAPABILITIES:
        {
            DXGKRNL_TRACE("DxgkpDisplayDispatch: IOCTL_VIDEO_QUERY_COLOR_CAPABILITIES\n");
            Status = DxgkpQueryColorCapabilities(Adapter, 0, Irp->AssociatedIrp.SystemBuffer,
                                                 Stack->Parameters.DeviceIoControl.OutputBufferLength, &BytesReturned);
            break;
        }

        /* Bridged to the miniport's DxgkDdiSetPointerShape/Position when it advertises a color hardware pointer */
        case IOCTL_VIDEO_ENABLE_POINTER:
        case IOCTL_VIDEO_DISABLE_POINTER:
        case IOCTL_VIDEO_SET_POINTER_ATTR:
        case IOCTL_VIDEO_SET_POINTER_POSITION:
        case IOCTL_VIDEO_QUERY_POINTER_POSITION:
        case IOCTL_VIDEO_QUERY_POINTER_CAPABILITIES:
        {
            ULONG_PTR PointerBytes;

            Status = DxgkpPointerControl(Adapter, 0,
                                         Stack->Parameters.DeviceIoControl.IoControlCode,
                                         Irp->AssociatedIrp.SystemBuffer,
                                         Stack->Parameters.DeviceIoControl.InputBufferLength,
                                         Stack->Parameters.DeviceIoControl.OutputBufferLength,
                                         &PointerBytes);
            BytesReturned = (ULONG)PointerBytes;
            break;
        }

        default:
        {
            /*
             * Forward D3DKMT IOCTLs (0x2300xx) to the main dxgkrnl dispatcher.
             * This lets CDD call D3DKMTGetSharedPrimaryHandle, D3DKMTLock, etc.
             * through its existing \Device\Video0 handle without needing a
             * separate handle to \Device\DxgKrnl.
             */
            ULONG IoCode = Stack->Parameters.DeviceIoControl.IoControlCode;
            if ((IoCode & 0xFFFF0000) == 0x00230000)
            {
                if (Stack->MajorFunction == IRP_MJ_DEVICE_CONTROL && Irp->RequestorMode == UserMode)
                {
                    Status = STATUS_ACCESS_DENIED;
                    break;
                }
                ExReleaseRundownProtection(&Bridge->Rundown);
                Status = DxgkpDispatchBufferedIoctl(Irp, Stack);
                Irp->IoStatus.Status = Status;
                IoCompleteRequest(Irp, IO_NO_INCREMENT);
                return Status;
            }
            DXGKRNL_WARN("DxgkpDisplayDispatch: unhandled IOCTL 0x%08lX\n", IoCode);
            Status = STATUS_NOT_SUPPORTED;
            break;
        }
    }

    ExReleaseRundownProtection(&Bridge->Rundown);
    Irp->IoStatus.Status = Status;
    Irp->IoStatus.Information = BytesReturned;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return Status;
}

/* ========================================================================
 * DxgkpDisplayCreate -- IRP_MJ_CREATE handler for \Device\Video0
 * ====================================================================== */
static NTSTATUS
NTAPI
DxgkpDisplayCreate(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP           Irp)
{
    PDXGKP_DISPLAY_BRIDGE Bridge = DxgkpDisplayBridgeFromDevice(DeviceObject);

    if (Bridge != NULL && InterlockedCompareExchange(&Bridge->RemovePending, 0, 0) != 0)
    {
        Irp->IoStatus.Status = STATUS_DELETE_PENDING;
        Irp->IoStatus.Information = 0;
        IoCompleteRequest(Irp, IO_NO_INCREMENT);
        return STATUS_DELETE_PENDING;
    }

    DXGKRNL_TRACE("DxgkpDisplayCreate: opened\n");
    Irp->IoStatus.Status = STATUS_SUCCESS;
    Irp->IoStatus.Information = 0;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return STATUS_SUCCESS;
}

/* ========================================================================
 * DxgkpDisplayClose -- IRP_MJ_CLOSE handler for \Device\Video0
 * ====================================================================== */
static NTSTATUS
NTAPI
DxgkpDisplayClose(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP           Irp)
{
    UNREFERENCED_PARAMETER(DeviceObject);

    DXGKRNL_TRACE("DxgkpDisplayClose: closed\n");
    Irp->IoStatus.Status = STATUS_SUCCESS;
    Irp->IoStatus.Information = 0;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return STATUS_SUCCESS;
}

/* ========================================================================
 * DxgkpReadMaxObjectNumber
 *
 * Reads the current MaxObjectNumber from HARDWARE\DEVICEMAP\VIDEO.
 * Returns (ULONG)-1 if the key or value does not exist yet (meaning no
 * video device has been registered).
 *
 * IRQL: PASSIVE_LEVEL
 * ====================================================================== */
static ULONG
DxgkpReadMaxObjectNumber(VOID)
{
    NTSTATUS                        Status;
    OBJECT_ATTRIBUTES               ObjectAttributes;
    UNICODE_STRING                  KeyName;
    UNICODE_STRING                  ValueName;
    HANDLE                          hKey = NULL;
    ULONG                           ResultLength;
    ULONG                           MaxObj = (ULONG)-1;

    /* Buffer for KEY_VALUE_PARTIAL_INFORMATION + a DWORD */
    UCHAR Buffer[sizeof(KEY_VALUE_PARTIAL_INFORMATION) + sizeof(ULONG)];
    PKEY_VALUE_PARTIAL_INFORMATION  ValueInfo = (PKEY_VALUE_PARTIAL_INFORMATION)Buffer;

    RtlInitUnicodeString(&KeyName,
                         L"\\Registry\\Machine\\HARDWARE\\DEVICEMAP\\VIDEO");
    InitializeObjectAttributes(&ObjectAttributes, &KeyName,
                               OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE,
                               NULL, NULL);

    Status = ZwOpenKey(&hKey, KEY_READ, &ObjectAttributes);
    if (!NT_SUCCESS(Status))
        return MaxObj;

    RtlInitUnicodeString(&ValueName, L"MaxObjectNumber");
    Status = ZwQueryValueKey(hKey, &ValueName, KeyValuePartialInformation,
                             ValueInfo, sizeof(Buffer), &ResultLength);
    if (NT_SUCCESS(Status) &&
        ValueInfo->Type == REG_DWORD &&
        ValueInfo->DataLength == sizeof(ULONG))
    {
        MaxObj = *(PULONG)ValueInfo->Data;
    }

    ZwClose(hKey);
    return MaxObj;
}

/* DEVICEMAP\VIDEO entries and MaxObjectNumber change together under this leaf mutex */
static KMUTEX g_DeviceMapMutex;

static NTSTATUS
DxgkpRaiseMaxObjectNumber(
    _In_ ULONG DeviceNumber)
{
    ULONG MaxObjectNumber;

    PAGED_CODE();
    ASSERT(KeReadStateMutex(&g_DeviceMapMutex) == 0);
    MaxObjectNumber = DxgkDeviceMapCoreMaxAfterPublish(DxgkpReadMaxObjectNumber(), DeviceNumber);
    ASSERT(MaxObjectNumber >= DeviceNumber);
    return RtlWriteRegistryValue(RTL_REGISTRY_DEVICEMAP, L"VIDEO", L"MaxObjectNumber", REG_DWORD,
                                 &MaxObjectNumber, sizeof(MaxObjectNumber));
}

/*
 * Remove the DEVICEMAP entry owned by a display device that is going away.
 * This mirrors videoprt's lifetime rules and, in particular, prevents the
 * basic-display -> hardware-miniport handover from leaving a dead Video0
 * entry behind for win32k to enumerate.
 */
static VOID
DxgkpRemoveDeviceMapEntry(
    _In_ ULONG DeviceNumber)
{
    WCHAR DeviceValueName[24];
    ULONG ExistingMax;
    ULONG NewMax;

    RtlStringCchPrintfW(DeviceValueName,
                        RTL_NUMBER_OF(DeviceValueName),
                        L"\\Device\\Video%lu", DeviceNumber);
    (VOID)KeWaitForSingleObject(&g_DeviceMapMutex, Executive, KernelMode, FALSE, NULL);
    (VOID)RtlDeleteRegistryValue(RTL_REGISTRY_DEVICEMAP,
                                 L"VIDEO",
                                 DeviceValueName);

    ExistingMax = DxgkpReadMaxObjectNumber();
    if (ExistingMax != DeviceNumber)
    {
        KeReleaseMutex(&g_DeviceMapMutex, FALSE);
        return;
    }

    if (DeviceNumber == 0)
    {
        (VOID)RtlDeleteRegistryValue(RTL_REGISTRY_DEVICEMAP,
                                     L"VIDEO",
                                     L"MaxObjectNumber");
        KeReleaseMutex(&g_DeviceMapMutex, FALSE);
        return;
    }

    NewMax = DeviceNumber - 1;
    (VOID)RtlWriteRegistryValue(RTL_REGISTRY_DEVICEMAP,
                                L"VIDEO",
                                L"MaxObjectNumber",
                                REG_DWORD,
                                &NewMax,
                                sizeof(NewMax));
    KeReleaseMutex(&g_DeviceMapMutex, FALSE);
}

static
VOID
DxgkpCloseDisplayBridge(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ PDXGKP_DISPLAY_BRIDGE Bridge)
{
    KIRQL OldIrql;

    KeAcquireSpinLock(&g_DisplayBridgeLock, &OldIrql);
    Adapter->DisplayBridge = NULL;
    KeReleaseSpinLock(&g_DisplayBridgeLock, OldIrql);
    ExWaitForRundownProtectionRelease(&Bridge->Rundown);
    Bridge->Adapter = NULL;
}

/* ========================================================================
 * Display devices of the further VidPN sources
 *
 * Windows has one display device per VidPN source. Each further source of
 * a full WDDM adapter gets a \Device\VideoN of its own, so win32k can
 * enable a PDEV on it while the source scans out (an extended desktop).
 * The device objects stay for the life of the driver; unregistering
 * detaches them from the adapter and withdraws their DEVICEMAP entries.
 * ====================================================================== */

#define DXGKP_SOURCE_DISPLAY_SIGNATURE 0x70536744 /* 'DgSp' */
#define DXGKP_SOURCE_DISPLAY_MAPPINGS  4

typedef struct _DXGKP_SOURCE_DISPLAY_MAPPING
{
    PVOID Va;
    ULONG Size;
} DXGKP_SOURCE_DISPLAY_MAPPING;

typedef struct _DXGKP_SOURCE_DISPLAY
{
    ULONG Signature;
    D3DDDI_VIDEO_PRESENT_SOURCE_ID VidPnSourceId;
    ULONG DeviceNumber;
    /* Taken under the mutex by a window surface request, which then runs without it: it can wait for the GPU */
    EX_RUNDOWN_REF Rundown;
    BOOLEAN Published;
    /* The session drawing on the display, under g_DisplayWin32kProcessLock */
    ULONG UseSessionId;
    /* The adapter is being removed or gone, so no open succeeds; under g_DisplayBridgeLock, as a removal cannot wait for a request */
    BOOLEAN RemovePending;
    /* Guards every field below; held across each request. The adapter also changes only under g_DisplayBridgeLock */
    KMUTEX Mutex;
    PDXGKRNL_ADAPTER Adapter;
    DXGKP_SOURCE_DISPLAY_MAPPING Mappings[DXGKP_SOURCE_DISPLAY_MAPPINGS];
} DXGKP_SOURCE_DISPLAY, *PDXGKP_SOURCE_DISPLAY;

/* Slots are filled once and never emptied; claims, publication and withdrawal run under the table mutex,
 * which is taken before a display's own mutex */
static PDEVICE_OBJECT g_SourceDisplayDevices[DXGKRNL_MAX_SOURCE_PRIMARIES];
static KMUTEX g_SourceDisplayTableMutex;

VOID
DxgkDisplayInitializeGlobals(VOID)
{
    KeInitializeSpinLock(&g_DisplayBridgeLock);
    KeInitializeMutex(&g_SourceDisplayTableMutex, 0);
    KeInitializeMutex(&g_DeviceMapMutex, 0);
}

static
BOOLEAN
DxgkpSourceDisplaysSetRemovePending(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ BOOLEAN RemovePending)
{
    PDXGKP_SOURCE_DISPLAY Display;
    PDEVICE_OBJECT DeviceObject;
    BOOLEAN Changed = FALSE;
    KIRQL OldIrql;
    ULONG Index;

    ASSERT(Adapter != NULL);
    KeAcquireSpinLock(&g_DisplayBridgeLock, &OldIrql);
    for (Index = 0; Index < RTL_NUMBER_OF(g_SourceDisplayDevices); Index++)
    {
        DeviceObject = ReadPointerAcquire((PVOID *)&g_SourceDisplayDevices[Index]);
        if (DeviceObject == NULL)
            continue;
        Display = (PDXGKP_SOURCE_DISPLAY)DeviceObject->DeviceExtension;
        ASSERT(Display->Signature == DXGKP_SOURCE_DISPLAY_SIGNATURE);
        if (Display->Adapter != Adapter || Display->RemovePending == RemovePending)
            continue;
        Display->RemovePending = RemovePending;
        Changed = TRUE;
    }
    KeReleaseSpinLock(&g_DisplayBridgeLock, OldIrql);
    return Changed;
}

/* Without an adapter a display cannot be opened */
static
VOID
DxgkpSourceDisplaySetAdapter(
    _Inout_ PDXGKP_SOURCE_DISPLAY Display,
    _In_opt_ PDXGKRNL_ADAPTER Adapter)
{
    KIRQL OldIrql;

    ASSERT(KeReadStateMutex(&Display->Mutex) == 0);
    KeAcquireSpinLock(&g_DisplayBridgeLock, &OldIrql);
    ASSERT((Display->Adapter == NULL) != (Adapter == NULL));
    Display->Adapter = Adapter;
    Display->RemovePending = Adapter == NULL;
    KeReleaseSpinLock(&g_DisplayBridgeLock, OldIrql);
}

static
BOOLEAN
DxgkpSourceDisplayRefusesOpens(
    _In_ PDXGKP_SOURCE_DISPLAY Display)
{
    BOOLEAN Refuses;
    KIRQL OldIrql;

    KeAcquireSpinLock(&g_DisplayBridgeLock, &OldIrql);
    Refuses = Display->RemovePending;
    ASSERT(Refuses || Display->Adapter != NULL);
    KeReleaseSpinLock(&g_DisplayBridgeLock, OldIrql);
    return Refuses;
}

static PDXGKP_SOURCE_DISPLAY
DxgkpSourceDisplayFromDevice(
    _In_opt_ PDEVICE_OBJECT DeviceObject)
{
    PDXGKP_SOURCE_DISPLAY Display;
    ULONG Index;

    if (DeviceObject == NULL)
        return NULL;
    for (Index = 0; Index < RTL_NUMBER_OF(g_SourceDisplayDevices); Index++)
    {
        if (ReadPointerAcquire((PVOID *)&g_SourceDisplayDevices[Index]) != DeviceObject)
            continue;
        Display = (PDXGKP_SOURCE_DISPLAY)DeviceObject->DeviceExtension;
        ASSERT(Display->Signature == DXGKP_SOURCE_DISPLAY_SIGNATURE);
        return Display;
    }
    return NULL;
}

static VOID
DxgkpFillSourceDisplayMode(
    _Out_ PVIDEO_MODE_INFORMATION ModeInfo,
    _In_ ULONG Width,
    _In_ ULONG Height)
{
    RtlZeroMemory(ModeInfo, sizeof(*ModeInfo));
    ModeInfo->Length = sizeof(*ModeInfo);
    ModeInfo->ModeIndex = 0;
    ModeInfo->VisScreenWidth = Width;
    ModeInfo->VisScreenHeight = Height;
    ModeInfo->ScreenStride = Width * 4;
    ModeInfo->NumberOfPlanes = 1;
    ModeInfo->BitsPerPlane = 32;
    /* TODO: the refresh rate of the pinned target mode */
    ModeInfo->Frequency = 60;
    ModeInfo->XMillimeter = 320;
    ModeInfo->YMillimeter = 240;
    ModeInfo->NumberRedBits = 8;
    ModeInfo->NumberGreenBits = 8;
    ModeInfo->NumberBlueBits = 8;
    ModeInfo->RedMask = 0x00FF0000;
    ModeInfo->GreenMask = 0x0000FF00;
    ModeInfo->BlueMask = 0x000000FF;
    ModeInfo->AttributeFlags = VIDEO_MODE_COLOR | VIDEO_MODE_GRAPHICS;
    ModeInfo->VideoMemoryBitmapWidth = Width;
    ModeInfo->VideoMemoryBitmapHeight = Height;
    ModeInfo->DriverSpecificAttributeFlags = DXGK_DISP_DRIVERSPEC_SYSMEM_FB;
}

static NTSTATUS
DxgkpSourceDisplayMap(
    _Inout_ PDXGKP_SOURCE_DISPLAY Display,
    _In_ ULONG Width,
    _In_ ULONG Height,
    _Out_ PVIDEO_MEMORY_INFORMATION MemoryInfo)
{
    ULONG Index;
    ULONG Size;
    PVOID Va;

    ASSERT(Width != 0);
    ASSERT(Height != 0);
    if (Width > MAXULONG / 4 / Height)
        return STATUS_INVALID_PARAMETER;
    Size = Width * Height * 4;
    for (Index = 0; Index < RTL_NUMBER_OF(Display->Mappings); Index++)
    {
        if (Display->Mappings[Index].Va == NULL)
            break;
    }
    if (Index == RTL_NUMBER_OF(Display->Mappings))
        return STATUS_TOO_MANY_OPENED_FILES;
    Va = ExAllocatePoolZero(NonPagedPool, Size, TAG_DXGK_DISPLAY);
    if (Va == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    Display->Mappings[Index].Va = Va;
    Display->Mappings[Index].Size = Size;
    MemoryInfo->VideoRamBase = Va;
    MemoryInfo->VideoRamLength = Size;
    MemoryInfo->FrameBufferBase = Va;
    MemoryInfo->FrameBufferLength = Size;
    return STATUS_SUCCESS;
}

static NTSTATUS
DxgkpSourceDisplayUnmap(
    _Inout_ PDXGKP_SOURCE_DISPLAY Display,
    _In_opt_ PVOID Va)
{
    ULONG Index;

    for (Index = 0; Va != NULL && Index < RTL_NUMBER_OF(Display->Mappings); Index++)
    {
        if (Display->Mappings[Index].Va != Va)
            continue;
        ExFreePoolWithTag(Va, TAG_DXGK_DISPLAY);
        Display->Mappings[Index].Va = NULL;
        Display->Mappings[Index].Size = 0;
        return STATUS_SUCCESS;
    }
    return STATUS_INVALID_PARAMETER;
}

static NTSTATUS
DxgkpSourceDisplayCheckDirtyRects(
    _In_ KPROCESSOR_MODE RequestorMode,
    _In_opt_ PVOID Buffer,
    _In_ ULONG InputLength)
{
    PDXGK_PRESENT_DIRTY_RECTS_INPUT Input = (PDXGK_PRESENT_DIRTY_RECTS_INPUT)Buffer;
    SIZE_T HeaderSize = FIELD_OFFSET(DXGK_PRESENT_DIRTY_RECTS_INPUT, Rects);

    if (RequestorMode != KernelMode)
        return STATUS_ACCESS_DENIED;
    if (Input == NULL || InputLength < HeaderSize)
        return STATUS_BUFFER_TOO_SMALL;
    if (Input->RectCount > DXGK_PRESENT_DIRTY_MAX_RECTS)
        return STATUS_NOT_SUPPORTED;
    if (Input->StructSize != HeaderSize + Input->RectCount * sizeof(Input->Rects[0]) ||
        InputLength != Input->StructSize ||
        (Input->Flags & ~DXGK_PRESENT_DIRTY_FLUSH) != 0)
    {
        return STATUS_INVALID_PARAMETER;
    }
    if (Input->Source == 0 || Input->SourcePitch == 0 || Input->SourceSize == 0 ||
        Input->Source < (ULONG_PTR)MmSystemRangeStart)
    {
        return STATUS_INVALID_PARAMETER;
    }
    return STATUS_SUCCESS;
}

/* A source leaving the desktop loses its path, and with it its size; it keeps listing the mode it had */
static BOOLEAN
DxgkpGetOffDesktopSourceSize(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ D3DDDI_VIDEO_PRESENT_SOURCE_ID VidPnSourceId,
    _Out_ PULONG Width,
    _Out_ PULONG Height)
{
    ULARGE_INTEGER Size;

    Size.QuadPart = VidPnSourceId < RTL_NUMBER_OF(Adapter->OffDesktopSourceSize) &&
                    ((ULONG)InterlockedCompareExchange(&Adapter->OffDesktopSourceMask, 0, 0) & (1UL << VidPnSourceId)) ?
                    (ULONGLONG)InterlockedCompareExchange64(&Adapter->OffDesktopSourceSize[VidPnSourceId], 0, 0) : 0;
    ASSERT((Size.LowPart == 0) == (Size.HighPart == 0));
    *Width = Size.LowPart;
    *Height = Size.HighPart;
    return Size.QuadPart != 0;
}

static NTSTATUS
DxgkpSourceDisplayControl(
    _Inout_ PDXGKP_SOURCE_DISPLAY Display,
    _In_ ULONG IoControlCode,
    _In_ KPROCESSOR_MODE RequestorMode,
    _Inout_opt_ PVOID Buffer,
    _In_ ULONG InputLength,
    _In_ ULONG OutputLength,
    _Out_ PULONG_PTR BytesReturned)
{
    PDXGKRNL_ADAPTER Adapter = Display->Adapter;
    PVIDEO_MONITOR_DEVICE Monitors;
    ULONG Width;
    ULONG Height;
    BOOLEAN Live;
    NTSTATUS Status;

    ASSERT(Adapter != NULL);
    *BytesReturned = 0;
    Live = DxgkVidPnGetSourceDesktopSize(Adapter, Display->VidPnSourceId, &Width, &Height);
    switch (IoControlCode)
    {
        case IOCTL_DXGK_GDI_QUERY_ADAPTER:
            return DxgkpGdiQueryAdapter(Adapter, Buffer, OutputLength, BytesReturned);

        case IOCTL_VIDEO_INIT_WIN32K_CALLBACKS:
        {
            PVIDEO_WIN32K_CALLBACKS Callbacks = (PVIDEO_WIN32K_CALLBACKS)Buffer;

            if (Callbacks == NULL || InputLength < sizeof(*Callbacks) || OutputLength < sizeof(*Callbacks))
                return STATUS_BUFFER_TOO_SMALL;
            /* The desktop display device carries the session's callout */
            Callbacks->pPhysDeviceObject = Adapter->PhysicalDeviceObject;
            Callbacks->bACPI = FALSE;
            Callbacks->DualviewFlags = 0;
            *BytesReturned = sizeof(*Callbacks);
            return STATUS_SUCCESS;
        }

        case IOCTL_VIDEO_USE_DEVICE_IN_SESSION:
            if (RequestorMode != KernelMode)
                return STATUS_ACCESS_DENIED;
            if (Buffer == NULL || InputLength < sizeof(VIDEO_DEVICE_SESSION_STATUS) ||
                OutputLength < sizeof(VIDEO_DEVICE_SESSION_STATUS))
            {
                return STATUS_BUFFER_TOO_SMALL;
            }
            Status = DxgkpUseAdapterInSession(&Display->UseSessionId, Adapter, (PVIDEO_DEVICE_SESSION_STATUS)Buffer);
            if (NT_SUCCESS(Status))
                *BytesReturned = sizeof(VIDEO_DEVICE_SESSION_STATUS);
            return Status;

        case IOCTL_VIDEO_DXGK_QUERY_SOURCE_MONITOR:
            if (RequestorMode != KernelMode)
                return STATUS_ACCESS_DENIED;
            if (Buffer == NULL || OutputLength < sizeof(ULONG))
                return STATUS_BUFFER_TOO_SMALL;
            *(PULONG)Buffer = DxgkpSourceHasMonitor(Adapter, Display->VidPnSourceId);
            *BytesReturned = sizeof(ULONG);
            return STATUS_SUCCESS;

        case IOCTL_VIDEO_DXGK_SET_SOURCE_ON_DESKTOP:
            if (RequestorMode != KernelMode)
                return STATUS_ACCESS_DENIED;
            if (Buffer == NULL || InputLength < sizeof(ULONG))
                return STATUS_BUFFER_TOO_SMALL;
            return DxgkpSetSourceOnDesktop(Adapter, Display->VidPnSourceId, *(PULONG)Buffer != 0);

        case IOCTL_VIDEO_DXGK_QUERY_SOURCE_ON_DESKTOP:
            if (RequestorMode != KernelMode)
                return STATUS_ACCESS_DENIED;
            if (Buffer == NULL || OutputLength < sizeof(ULONG))
                return STATUS_BUFFER_TOO_SMALL;
            Status = DxgkpQuerySourceOnDesktop(Adapter, Display->VidPnSourceId, Buffer);
            if (NT_SUCCESS(Status))
                *BytesReturned = sizeof(ULONG);
            return Status;

        case IOCTL_VIDEO_ENUM_MONITOR_PDO:
            if (Buffer == NULL || OutputLength < sizeof(PVOID))
                return STATUS_BUFFER_TOO_SMALL;
            Status = DxgkpEnumMonitorPdos(Adapter, Display->VidPnSourceId, &Monitors);
            if (!NT_SUCCESS(Status))
                return Status;
            *(PVIDEO_MONITOR_DEVICE *)Buffer = Monitors;
            *BytesReturned = sizeof(PVOID);
            return STATUS_SUCCESS;

        case IOCTL_VIDEO_QUERY_NUM_AVAIL_MODES:
        {
            PVIDEO_NUM_MODES NumModes = (PVIDEO_NUM_MODES)Buffer;

            if (NumModes == NULL || OutputLength < sizeof(*NumModes))
                return STATUS_BUFFER_TOO_SMALL;
            NumModes->ModeInformationLength = sizeof(VIDEO_MODE_INFORMATION);
            *BytesReturned = sizeof(*NumModes);
            if ((Live || DxgkVidPnListsOffDesktopModes(Adapter, Display->VidPnSourceId)) &&
                NT_SUCCESS(DxgkVidPnQueryVideoModes(Adapter, Display->VidPnSourceId, NULL, 0, &NumModes->NumModes, FALSE)))
                return STATUS_SUCCESS;
            NumModes->NumModes = Live || DxgkpGetOffDesktopSourceSize(Adapter, Display->VidPnSourceId, &Width, &Height);
            return STATUS_SUCCESS;
        }

        case IOCTL_VIDEO_QUERY_AVAIL_MODES:
        case IOCTL_VIDEO_QUERY_CURRENT_MODE:
            if (Buffer == NULL || OutputLength < sizeof(VIDEO_MODE_INFORMATION))
                return STATUS_BUFFER_TOO_SMALL;
            if (!Live && IoControlCode == IOCTL_VIDEO_QUERY_AVAIL_MODES &&
                DxgkVidPnListsOffDesktopModes(Adapter, Display->VidPnSourceId))
            {
                ULONG ModeCount;
                NTSTATUS QueryStatus;

                QueryStatus = DxgkVidPnQueryVideoModes(Adapter, Display->VidPnSourceId, (PVIDEO_MODE_INFORMATION)Buffer,
                                                       OutputLength / sizeof(VIDEO_MODE_INFORMATION), &ModeCount, FALSE);
                if (NT_SUCCESS(QueryStatus))
                    *BytesReturned = ModeCount * sizeof(VIDEO_MODE_INFORMATION);
                return QueryStatus == STATUS_BUFFER_TOO_SMALL || NT_SUCCESS(QueryStatus) ? QueryStatus : STATUS_SUCCESS;
            }
            if (!Live && IoControlCode == IOCTL_VIDEO_QUERY_CURRENT_MODE)
                return STATUS_DEVICE_NOT_READY;
            if (!Live)
            {
                if (DxgkpGetOffDesktopSourceSize(Adapter, Display->VidPnSourceId, &Width, &Height))
                {
                    DxgkpFillSourceDisplayMode((PVIDEO_MODE_INFORMATION)Buffer, Width, Height);
                    *BytesReturned = sizeof(VIDEO_MODE_INFORMATION);
                }
                return STATUS_SUCCESS;
            }
            {
                ULONG ModeCount;
                NTSTATUS QueryStatus;

                QueryStatus = DxgkVidPnQueryVideoModes(Adapter, Display->VidPnSourceId, (PVIDEO_MODE_INFORMATION)Buffer,
                                                       OutputLength / sizeof(VIDEO_MODE_INFORMATION), &ModeCount,
                                                       IoControlCode == IOCTL_VIDEO_QUERY_CURRENT_MODE);
                if (NT_SUCCESS(QueryStatus))
                {
                    ASSERT(ModeCount <= OutputLength / sizeof(VIDEO_MODE_INFORMATION));
                    *BytesReturned = ModeCount * sizeof(VIDEO_MODE_INFORMATION);
                    return STATUS_SUCCESS;
                }
                if (QueryStatus == STATUS_BUFFER_TOO_SMALL)
                    return QueryStatus;
            }
            DxgkpFillSourceDisplayMode((PVIDEO_MODE_INFORMATION)Buffer, Width, Height);
            *BytesReturned = sizeof(VIDEO_MODE_INFORMATION);
            return STATUS_SUCCESS;

        case IOCTL_VIDEO_SET_CURRENT_MODE:
        {
            PVIDEO_MODE Mode = (PVIDEO_MODE)Buffer;

            if (Mode == NULL || InputLength < sizeof(*Mode))
                return STATUS_BUFFER_TOO_SMALL;
            if (!Live)
                return STATUS_DEVICE_NOT_READY;
            if ((Mode->RequestedMode & ~(VIDEO_MODE_NO_ZERO_MEMORY | VIDEO_MODE_MAP_MEM_LINEAR)) == 0 && !Adapter->DisplayCommitFailed)
                return STATUS_SUCCESS;
            return DxgkVidPnSetVideoMode(Adapter, Display->VidPnSourceId, Mode->RequestedMode);
        }

        case IOCTL_VIDEO_MAP_VIDEO_MEMORY:
            if (Buffer == NULL || InputLength < sizeof(VIDEO_MEMORY) || OutputLength < sizeof(VIDEO_MEMORY_INFORMATION))
                return STATUS_BUFFER_TOO_SMALL;
            if (!Live)
                return STATUS_DEVICE_NOT_READY;
            Status = DxgkpSourceDisplayMap(Display, Width, Height, (PVIDEO_MEMORY_INFORMATION)Buffer);
            if (NT_SUCCESS(Status))
                *BytesReturned = sizeof(VIDEO_MEMORY_INFORMATION);
            return Status;

        case IOCTL_VIDEO_UNMAP_VIDEO_MEMORY:
            if (Buffer == NULL || InputLength < sizeof(VIDEO_MEMORY))
                return STATUS_BUFFER_TOO_SMALL;
            return DxgkpSourceDisplayUnmap(Display, ((PVIDEO_MEMORY)Buffer)->RequestedVirtualAddress);

        case IOCTL_VIDEO_DXGK_PRESENT_DIRTY_RECT:
        {
            PDXGK_PRESENT_DIRTY_RECTS_INPUT Input = (PDXGK_PRESENT_DIRTY_RECTS_INPUT)Buffer;

            Status = DxgkpSourceDisplayCheckDirtyRects(RequestorMode, Buffer, InputLength);
            if (!NT_SUCCESS(Status))
                return Status;
            if (!Live)
                return STATUS_DEVICE_NOT_READY;
            /* The desktop source of an adapter that does not host the desktop scans out what GDI drew, as the bridge does */
            if (!DxgkIsDisplayAdapter(Adapter) && Display->VidPnSourceId == 0)
            {
                if ((Input->Flags & DXGK_PRESENT_DIRTY_FLUSH) == 0)
                    return STATUS_SUCCESS;
                return DxgkpPresentSourceRects(Adapter, Display->VidPnSourceId, (PVOID)Input->Source, Input->SourcePitch, Input->SourceSize,
                                               Input->Rects, Input->RectCount, NULL, 0, 0, "source");
            }
            /* FIXME: GDI drawing on a further source reaches its screen only through the compositor */
            return STATUS_SUCCESS;
        }

        case IOCTL_VIDEO_RESET_DEVICE:
            return STATUS_SUCCESS;

        case IOCTL_VIDEO_QUERY_COLOR_CAPABILITIES:
        {
            ULONG ColorBytes;

            Status = DxgkpQueryColorCapabilities(Adapter, Display->VidPnSourceId, Buffer, OutputLength, &ColorBytes);
            *BytesReturned = ColorBytes;
            return Status;
        }

        case IOCTL_VIDEO_ENABLE_POINTER:
        case IOCTL_VIDEO_DISABLE_POINTER:
        case IOCTL_VIDEO_SET_POINTER_ATTR:
        case IOCTL_VIDEO_SET_POINTER_POSITION:
        case IOCTL_VIDEO_QUERY_POINTER_POSITION:
        case IOCTL_VIDEO_QUERY_POINTER_CAPABILITIES:
            return DxgkpPointerControl(Adapter, Display->VidPnSourceId, IoControlCode, Buffer, InputLength, OutputLength,
                                       BytesReturned);

        default:
            return STATUS_NOT_SUPPORTED;
    }
}

static NTSTATUS
DxgkpSourceDisplayDispatch(
    _In_ PDXGKP_SOURCE_DISPLAY Display,
    _In_ PIRP Irp)
{
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    ULONG_PTR BytesReturned = 0;
    PDXGKRNL_ADAPTER SurfaceAdapter = NULL;
    BOOLEAN Protected;
    ULONG IoControlCode;
    PVOID RequestBuffer;
    NTSTATUS Status;

    PAGED_CODE();
    if (!DxgkpDisplayResolveRequest(Irp, &IoControlCode, &RequestBuffer))
    {
        Irp->IoStatus.Status = STATUS_INVALID_DEVICE_REQUEST;
        Irp->IoStatus.Information = 0;
        IoCompleteRequest(Irp, IO_NO_INCREMENT);
        return STATUS_INVALID_DEVICE_REQUEST;
    }
    (VOID)KeWaitForSingleObject(&Display->Mutex, Executive, KernelMode, FALSE, NULL);
    if (Display->Adapter == NULL &&
        Stack->Parameters.DeviceIoControl.IoControlCode == IOCTL_VIDEO_UNMAP_VIDEO_MEMORY)
    {
        /* A display driver still unmaps what it mapped before the adapter went away */
        Status = Irp->AssociatedIrp.SystemBuffer == NULL ||
                 Stack->Parameters.DeviceIoControl.InputBufferLength < sizeof(VIDEO_MEMORY) ?
                 STATUS_BUFFER_TOO_SMALL :
                 DxgkpSourceDisplayUnmap(Display, ((PVIDEO_MEMORY)Irp->AssociatedIrp.SystemBuffer)->RequestedVirtualAddress);
    }
    else if (Display->Adapter == NULL)
    {
        Status = STATUS_DEVICE_REMOVED;
    }
    else if (Stack->Parameters.DeviceIoControl.IoControlCode == IOCTL_VIDEO_DXGK_CREATE_REDIRECTION_SURFACE ||
             Stack->Parameters.DeviceIoControl.IoControlCode == IOCTL_VIDEO_DXGK_DESTROY_REDIRECTION_SURFACE ||
             Stack->Parameters.DeviceIoControl.IoControlCode == IOCTL_VIDEO_DXGK_ASSOCIATE_REDIRECTION_SURFACE ||
             Stack->Parameters.DeviceIoControl.IoControlCode == IOCTL_VIDEO_DXGK_SYNCHRONIZE_REDIRECTION_SURFACES)
    {
        SurfaceAdapter = Display->Adapter;
        Protected = ExAcquireRundownProtection(&Display->Rundown);
        ASSERT(Protected);
        Status = Protected ? STATUS_SUCCESS : STATUS_DEVICE_REMOVED;
        if (!Protected)
            SurfaceAdapter = NULL;
    }
    else
    {
        Status = DxgkpSourceDisplayControl(Display,
                                           IoControlCode,
                                           Irp->RequestorMode,
                                           RequestBuffer,
                                           Stack->Parameters.DeviceIoControl.InputBufferLength,
                                           Stack->Parameters.DeviceIoControl.OutputBufferLength,
                                           &BytesReturned);
    }
    KeReleaseMutex(&Display->Mutex, FALSE);
    if (SurfaceAdapter != NULL)
    {
        Status = DxgkpRedirectionSurfaceControl(SurfaceAdapter,
                                                Stack->Parameters.DeviceIoControl.IoControlCode,
                                                Irp->RequestorMode,
                                                Irp->AssociatedIrp.SystemBuffer,
                                                Stack->Parameters.DeviceIoControl.InputBufferLength,
                                                Stack->Parameters.DeviceIoControl.OutputBufferLength,
                                                &BytesReturned);
        ExReleaseRundownProtection(&Display->Rundown);
    }
    ASSERT(NT_SUCCESS(Status) || BytesReturned == 0);
    Irp->IoStatus.Status = Status;
    Irp->IoStatus.Information = BytesReturned;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return Status;
}

static NTSTATUS
DxgkpSourceDisplayPnp(
    _In_ PDXGKP_SOURCE_DISPLAY Display,
    _In_ PIRP Irp)
{
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    PDEVICE_RELATIONS Relations;
    NTSTATUS Status = STATUS_SUCCESS;

    PAGED_CODE();
    Irp->IoStatus.Information = 0;
    if (Stack->MinorFunction == IRP_MN_QUERY_DEVICE_RELATIONS)
    {
        if (Stack->Parameters.QueryDeviceRelations.Type != TargetDeviceRelation)
        {
            Status = Irp->IoStatus.Status;
        }
        else
        {
            (VOID)KeWaitForSingleObject(&Display->Mutex, Executive, KernelMode, FALSE, NULL);
            if (Display->Adapter == NULL || Display->Adapter->PhysicalDeviceObject == NULL)
            {
                Status = STATUS_DEVICE_NOT_CONNECTED;
            }
            else
            {
                Relations = ExAllocatePoolWithTag(PagedPool, sizeof(*Relations), TAG_DXGK_DISPLAY);
                if (Relations == NULL)
                {
                    Status = STATUS_INSUFFICIENT_RESOURCES;
                }
                else
                {
                    Relations->Count = 1;
                    Relations->Objects[0] = Display->Adapter->PhysicalDeviceObject;
                    ObReferenceObject(Relations->Objects[0]);
                    Irp->IoStatus.Information = (ULONG_PTR)Relations;
                }
            }
            KeReleaseMutex(&Display->Mutex, FALSE);
        }
    }
    Irp->IoStatus.Status = Status;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return Status;
}

static NTSTATUS
DxgkpSourceDisplayCreateDevice(
    _In_ D3DDDI_VIDEO_PRESENT_SOURCE_ID VidPnSourceId,
    _Out_ PDEVICE_OBJECT *DeviceObject)
{
    PDXGKP_SOURCE_DISPLAY Display;
    UNICODE_STRING DeviceName;
    WCHAR DeviceBuffer[24];
    ULONG DeviceNumber;
    NTSTATUS Status = STATUS_OBJECT_NAME_COLLISION;

    *DeviceObject = NULL;
    for (DeviceNumber = 0; DeviceNumber < 16 && Status == STATUS_OBJECT_NAME_COLLISION; DeviceNumber++)
    {
        RtlStringCchPrintfW(DeviceBuffer, RTL_NUMBER_OF(DeviceBuffer), L"\\Device\\Video%lu", DeviceNumber);
        RtlInitUnicodeString(&DeviceName, DeviceBuffer);
        Status = IoCreateDevice(GDxgControlDeviceObject->DriverObject, sizeof(DXGKP_SOURCE_DISPLAY), &DeviceName,
                                FILE_DEVICE_VIDEO, FILE_DEVICE_SECURE_OPEN, FALSE, DeviceObject);
        if (NT_SUCCESS(Status))
            break;
    }
    if (!NT_SUCCESS(Status))
        return Status;

    Display = (PDXGKP_SOURCE_DISPLAY)(*DeviceObject)->DeviceExtension;
    RtlZeroMemory(Display, sizeof(*Display));
    Display->Signature = DXGKP_SOURCE_DISPLAY_SIGNATURE;
    Display->VidPnSourceId = VidPnSourceId;
    Display->DeviceNumber = DeviceNumber;
    Display->UseSessionId = MAXULONG;
    KeInitializeMutex(&Display->Mutex, 0);
    ExInitializeRundownProtection(&Display->Rundown);
    (*DeviceObject)->Flags |= DO_BUFFERED_IO;
    (*DeviceObject)->Flags &= ~DO_DEVICE_INITIALIZING;
    return STATUS_SUCCESS;
}

/* The settings key win32k reads for the device, then its DEVICEMAP entry */
static NTSTATUS
DxgkpDisplayCreateSettingsKey(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ PCWSTR Name,
    _In_ ULONG DeviceNumber,
    _Out_writes_(DriverKeyCount) PWCHAR DriverKey,
    _In_ SIZE_T DriverKeyCount,
    _Out_ PHANDLE KeyHandle,
    _Out_ PULONG Disposition,
    _Out_opt_ PBOOLEAN Persistent)
{
    OBJECT_ATTRIBUTES ObjectAttributes;
    UNICODE_STRING KeyName;
    HANDLE hParentKey;
    NTSTATUS Status;

    PAGED_CODE();
    *KeyHandle = NULL;
    *Disposition = REG_CREATED_NEW_KEY;
    if (Persistent != NULL)
        *Persistent = FALSE;
    /* The settings of a display persist under its adapter's software key, so a restart keeps its place on the desktop */
    if (Adapter->DeviceRegistryPath.Buffer != NULL &&
        NT_SUCCESS(RtlStringCchPrintfW(DriverKey, DriverKeyCount, L"%wZ\\Display", &Adapter->DeviceRegistryPath)))
    {
        RtlInitUnicodeString(&KeyName, DriverKey);
        InitializeObjectAttributes(&ObjectAttributes, &KeyName, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, NULL, NULL);
        Status = ZwCreateKey(&hParentKey, KEY_ALL_ACCESS, &ObjectAttributes, 0, NULL, REG_OPTION_NON_VOLATILE, NULL);
        if (NT_SUCCESS(Status))
        {
            ZwClose(hParentKey);
            Status = DxgkpDisplayFormatSettingsPath(Adapter, Name, DeviceNumber, DriverKey, DriverKeyCount);
        }
        if (NT_SUCCESS(Status))
        {
            RtlInitUnicodeString(&KeyName, DriverKey);
            Status = ZwCreateKey(KeyHandle, KEY_ALL_ACCESS, &ObjectAttributes, 0, NULL, REG_OPTION_NON_VOLATILE, Disposition);
        }
        if (NT_SUCCESS(Status))
        {
            if (Persistent != NULL)
                *Persistent = TRUE;
            return Status;
        }
        DXGKRNL_WARN("DxgkpDisplayCreateSettingsKey: adapter %p display %ls settings stay volatile (0x%08lX)\n",
                     Adapter, Name, Status);
    }

    Status = DxgkpDisplayFormatSettingsPath(Adapter, NULL, DeviceNumber, DriverKey, DriverKeyCount);
    if (!NT_SUCCESS(Status))
        return Status;
    RtlInitUnicodeString(&KeyName, DriverKey);
    InitializeObjectAttributes(&ObjectAttributes, &KeyName, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, NULL, NULL);
    return ZwCreateKey(KeyHandle, KEY_ALL_ACCESS, &ObjectAttributes, 0, NULL, REG_OPTION_VOLATILE, Disposition);
}

/* A display is published under Control\\Video\\{VideoID}\\NNNN, a volatile link to its settings key */
static NTSTATUS
DxgkpDisplayPublishVideoKey(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ ULONG Index,
    _In_ PCWSTR SettingsKey,
    _Out_writes_(Count) PWCHAR Path,
    _In_ SIZE_T Count)
{
    static const WCHAR VideoRoot[] = L"\\Registry\\Machine\\System\\CurrentControlSet\\Control\\Video\\";
    UNICODE_STRING KeyName, ValueName;
    OBJECT_ATTRIBUTES ObjectAttributes;
    WCHAR Property[128];
    ULONG Length;
    PCWSTR Service;
    HANDLE Key, Link;
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(SettingsKey != NULL);
    ASSERT(Path != NULL && Count != 0);
    if (Adapter->VideoId[0] == UNICODE_NULL)
        return STATUS_NOT_FOUND;

    Status = RtlStringCchPrintfW(Path, Count, L"%ls%ls", VideoRoot, Adapter->VideoId);
    if (!NT_SUCCESS(Status))
        return Status;
    RtlInitUnicodeString(&KeyName, Path);
    InitializeObjectAttributes(&ObjectAttributes, &KeyName, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, NULL, NULL);
    Status = ZwCreateKey(&Key, KEY_ALL_ACCESS, &ObjectAttributes, 0, NULL, REG_OPTION_NON_VOLATILE, NULL);
    if (!NT_SUCCESS(Status))
        return Status;
    ZwClose(Key);

    Status = RtlStringCchPrintfW(Path, Count, L"%ls%ls\\Video", VideoRoot, Adapter->VideoId);
    if (NT_SUCCESS(Status))
    {
        RtlInitUnicodeString(&KeyName, Path);
        Status = ZwCreateKey(&Key, KEY_ALL_ACCESS, &ObjectAttributes, 0, NULL, REG_OPTION_NON_VOLATILE, NULL);
    }
    if (!NT_SUCCESS(Status))
        return Status;
    if (Adapter->MiniportContext != NULL && Adapter->MiniportContext->RegistryPath.Buffer != NULL)
    {
        Service = wcsrchr(Adapter->MiniportContext->RegistryPath.Buffer, L'\\');
        (VOID)DxgkpRegWriteString(Key, L"Service", Service != NULL ? Service + 1 : Adapter->MiniportContext->RegistryPath.Buffer);
    }
    if (Adapter->PhysicalDeviceObject != NULL &&
        NT_SUCCESS(IoGetDeviceProperty(Adapter->PhysicalDeviceObject, DevicePropertyDriverKeyName,
                                       sizeof(Property) - sizeof(WCHAR), Property, &Length)))
    {
        Property[Length / sizeof(WCHAR)] = UNICODE_NULL;
        (VOID)DxgkpRegWriteString(Key, L"Driver", Property);
    }
    if (Adapter->PhysicalDeviceObject != NULL &&
        NT_SUCCESS(IoGetDeviceProperty(Adapter->PhysicalDeviceObject, DevicePropertyDeviceDescription,
                                       sizeof(Property) - sizeof(WCHAR), Property, &Length)))
    {
        Property[Length / sizeof(WCHAR)] = UNICODE_NULL;
        (VOID)DxgkpRegWriteString(Key, L"DeviceDesc", Property);
    }
    /* TODO: FeatureScore, which Windows takes from the driver package */
    ZwClose(Key);

    Status = RtlStringCchPrintfW(Path, Count, L"%ls%ls\\%04lu", VideoRoot, Adapter->VideoId, Index);
    if (!NT_SUCCESS(Status))
        return Status;
    RtlInitUnicodeString(&KeyName, Path);
    InitializeObjectAttributes(&ObjectAttributes, &KeyName, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE | OBJ_OPENLINK, NULL, NULL);
    if (NT_SUCCESS(ZwOpenKey(&Link, DELETE, &ObjectAttributes)))
    {
        (VOID)ZwDeleteKey(Link);
        ZwClose(Link);
    }
    InitializeObjectAttributes(&ObjectAttributes, &KeyName, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, NULL, NULL);
    Status = ZwCreateKey(&Link, KEY_ALL_ACCESS | KEY_CREATE_LINK, &ObjectAttributes, 0, NULL,
                         REG_OPTION_VOLATILE | REG_OPTION_CREATE_LINK, NULL);
    if (!NT_SUCCESS(Status))
        return Status;
    /* FIXME: Windows links the adapter's driver key; LiberNT keeps each display's settings in a key below it */
    RtlInitUnicodeString(&ValueName, L"SymbolicLinkValue");
    Status = ZwSetValueKey(Link, &ValueName, 0, REG_LINK, (PVOID)SettingsKey, (ULONG)(wcslen(SettingsKey) * sizeof(WCHAR)));
    ZwClose(Link);
    return Status;
}

static NTSTATUS
DxgkpSourceDisplayPublish(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ D3DDDI_VIDEO_PRESENT_SOURCE_ID SourceId,
    _In_ ULONG DeviceNumber)
{
    WCHAR DriverKey[256];
    WCHAR VideoKey[160];
    WCHAR SourceName[12];
    WCHAR DeviceValueName[24];
    WCHAR Description[128] = { 0 };
    ULONG DescriptionLength;
    ULONG Disposition;
    HANDLE hDriverKey;
    NTSTATUS Status;

    PAGED_CODE();
    Status = RtlStringCchPrintfW(SourceName, RTL_NUMBER_OF(SourceName), L"%04u", SourceId);
    if (!NT_SUCCESS(Status))
        return Status;
    Status = DxgkpDisplayCreateSettingsKey(Adapter, SourceName, DeviceNumber, DriverKey, RTL_NUMBER_OF(DriverKey),
                                           &hDriverKey, &Disposition, NULL);
    if (!NT_SUCCESS(Status))
        return Status;
    Status = DxgkpRegWriteDisplayDrivers(hDriverKey, DxgkpSelectDisplayDriver(Adapter));
    if (Adapter->PhysicalDeviceObject == NULL ||
        !NT_SUCCESS(IoGetDeviceProperty(Adapter->PhysicalDeviceObject, DevicePropertyDeviceDescription,
                                        sizeof(Description) - sizeof(WCHAR), Description, &DescriptionLength)) ||
        Description[0] == UNICODE_NULL)
    {
        (VOID)RtlStringCchCopyW(Description, RTL_NUMBER_OF(Description), L"WDDM Display Adapter (dxgkrnl/cdd)");
    }
    (VOID)DxgkpRegWriteString(hDriverKey, L"Device Description", Description);
    /* A display device that was never attached to the desktop is registered in the detached mode */
    if (Disposition == REG_CREATED_NEW_KEY)
    {
        (VOID)DxgkpRegWriteDword(hDriverKey, L"DefaultSettings.XResolution", 0);
        (VOID)DxgkpRegWriteDword(hDriverKey, L"DefaultSettings.YResolution", 0);
        (VOID)DxgkpRegWriteDword(hDriverKey, L"DefaultSettings.BitsPerPel", 32);
        (VOID)DxgkpRegWriteDword(hDriverKey, L"DefaultSettings.VRefresh", 60);
        (VOID)DxgkpRegWriteDword(hDriverKey, L"DefaultSettings.Flags", 0);
        (VOID)DxgkpRegWriteDword(hDriverKey, L"DefaultSettings.XPanning", 0);
        (VOID)DxgkpRegWriteDword(hDriverKey, L"DefaultSettings.YPanning", 0);
        (VOID)DxgkpRegWriteDword(hDriverKey, L"DefaultSettings.Orientation", 0);
        (VOID)DxgkpRegWriteDword(hDriverKey, L"DefaultSettings.FixedOutput", 0);
        (VOID)DxgkpRegWriteDword(hDriverKey, L"Attach.RelativeX", 0);
        (VOID)DxgkpRegWriteDword(hDriverKey, L"Attach.RelativeY", 0);
    }
    ZwClose(hDriverKey);
    if (!NT_SUCCESS(Status))
        return Status;

    Status = DxgkpDisplayPublishVideoKey(Adapter, SourceId, DriverKey, VideoKey, RTL_NUMBER_OF(VideoKey));
    if (!NT_SUCCESS(Status))
    {
        DXGKRNL_WARN("DxgkpSourceDisplayPublish: adapter %p source %u has no video key 0x%08lX\n", Adapter, SourceId, Status);
        RtlStringCchCopyW(VideoKey, RTL_NUMBER_OF(VideoKey), DriverKey);
    }
    RtlStringCchPrintfW(DeviceValueName, RTL_NUMBER_OF(DeviceValueName), L"\\Device\\Video%lu", DeviceNumber);
    (VOID)KeWaitForSingleObject(&g_DeviceMapMutex, Executive, KernelMode, FALSE, NULL);
    Status = RtlWriteRegistryValue(RTL_REGISTRY_DEVICEMAP, L"VIDEO", DeviceValueName, REG_SZ,
                                   VideoKey, (ULONG)((wcslen(VideoKey) + 1) * sizeof(WCHAR)));
    if (NT_SUCCESS(Status))
        Status = DxgkpRaiseMaxObjectNumber(DeviceNumber);
    KeReleaseMutex(&g_DeviceMapMutex, FALSE);
    return Status;
}

/* The display already claimed for the source, else a withdrawn one, else a new one */
static NTSTATUS
DxgkpSourceDisplayClaim(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ D3DDDI_VIDEO_PRESENT_SOURCE_ID SourceId,
    _Out_ PDXGKP_SOURCE_DISPLAY *Claimed)
{
    PDXGKP_SOURCE_DISPLAY Display;
    PDEVICE_OBJECT DeviceObject;
    ULONG Withdrawn = MAXULONG;
    ULONG Empty = MAXULONG;
    ULONG Index;
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(KeReadStateMutex(&g_SourceDisplayTableMutex) == 0);
    *Claimed = NULL;
    for (Index = 0; Index < RTL_NUMBER_OF(g_SourceDisplayDevices); Index++)
    {
        if (g_SourceDisplayDevices[Index] == NULL)
        {
            if (Empty == MAXULONG)
                Empty = Index;
            continue;
        }
        Display = (PDXGKP_SOURCE_DISPLAY)g_SourceDisplayDevices[Index]->DeviceExtension;
        ASSERT(Display->Signature == DXGKP_SOURCE_DISPLAY_SIGNATURE);
        (VOID)KeWaitForSingleObject(&Display->Mutex, Executive, KernelMode, FALSE, NULL);
        if (Display->Adapter == Adapter && Display->VidPnSourceId == SourceId)
        {
            KeReleaseMutex(&Display->Mutex, FALSE);
            *Claimed = Display;
            return STATUS_SUCCESS;
        }
        if (Display->Adapter == NULL && Withdrawn == MAXULONG)
            Withdrawn = Index;
        KeReleaseMutex(&Display->Mutex, FALSE);
    }

    if (Withdrawn != MAXULONG)
    {
        Display = (PDXGKP_SOURCE_DISPLAY)g_SourceDisplayDevices[Withdrawn]->DeviceExtension;
        (VOID)KeWaitForSingleObject(&Display->Mutex, Executive, KernelMode, FALSE, NULL);
        ASSERT(Display->Adapter == NULL);
        ASSERT(!Display->Published);
        DxgkpSourceDisplaySetAdapter(Display, Adapter);
        Display->VidPnSourceId = SourceId;
        KeReleaseMutex(&Display->Mutex, FALSE);
        *Claimed = Display;
        return STATUS_SUCCESS;
    }

    if (Empty == MAXULONG)
        return STATUS_INSUFFICIENT_RESOURCES;
    Status = DxgkpSourceDisplayCreateDevice(SourceId, &DeviceObject);
    if (!NT_SUCCESS(Status))
        return Status;
    Display = (PDXGKP_SOURCE_DISPLAY)DeviceObject->DeviceExtension;
    (VOID)KeWaitForSingleObject(&Display->Mutex, Executive, KernelMode, FALSE, NULL);
    DxgkpSourceDisplaySetAdapter(Display, Adapter);
    KeReleaseMutex(&Display->Mutex, FALSE);
    InterlockedExchangePointer((PVOID *)&g_SourceDisplayDevices[Empty], DeviceObject);
    *Claimed = Display;
    return STATUS_SUCCESS;
}

/* win32k is told once the adapter has started */
static VOID
DxgkpDisplaysAdded(
    _In_ PDXGKRNL_ADAPTER Adapter)
{
    InterlockedExchange(&Adapter->DisplaysAddedPending, 1);
}

static VOID
DxgkpSourceDisplayRegisterAll(
    _In_ PDXGKRNL_ADAPTER Adapter)
{
    PDXGKP_SOURCE_DISPLAY Display;
    D3DDDI_VIDEO_PRESENT_SOURCE_ID SourceId;
    BOOLEAN HostsDesktop;
    BOOLEAN Added = FALSE;
    BOOLEAN WasPublished;
    NTSTATUS Status;

    PAGED_CODE();
    /* TODO: further sources of a display-only adapter */
    if (Adapter->MiniportContext == NULL || Adapter->MiniportContext->IsDisplayOnlyDriver)
        return;
    HostsDesktop = DxgkIsDisplayAdapter(Adapter);
    (VOID)KeWaitForSingleObject(&g_SourceDisplayTableMutex, Executive, KernelMode, FALSE, NULL);
    for (SourceId = 0; SourceId < Adapter->NumberOfVideoPresentSources && SourceId < DXGKRNL_MAX_SOURCE_PRIMARIES; SourceId++)
    {
        /* The desktop source of the desktop adapter is the bridge device; every source of another adapter is a display */
        if (HostsDesktop &&
            !DxgkHotPlugWorkCoreSourceHasOwnPrimary(SourceId, 0, Adapter->NumberOfVideoPresentSources,
                                                    DXGKRNL_MAX_SOURCE_PRIMARIES))
        {
            continue;
        }
        Status = DxgkpSourceDisplayClaim(Adapter, SourceId, &Display);
        if (!NT_SUCCESS(Status))
        {
            DXGKRNL_WARN("DxgkpSourceDisplayRegisterAll: adapter %p source %u has no display 0x%08lX\n",
                         Adapter, SourceId, Status);
            continue;
        }
        (VOID)KeWaitForSingleObject(&Display->Mutex, Executive, KernelMode, FALSE, NULL);
        ASSERT(Display->Adapter == Adapter);
        ASSERT(Display->VidPnSourceId == SourceId);
        WasPublished = Display->Published;
        Status = WasPublished ? STATUS_SUCCESS : DxgkpSourceDisplayPublish(Adapter, SourceId, Display->DeviceNumber);
        Display->Published = NT_SUCCESS(Status);
        Added = DxgkHotPlugWorkCoreDisplaysAdded(Added, WasPublished, Display->Published);
        KeReleaseMutex(&Display->Mutex, FALSE);
        if (!NT_SUCCESS(Status))
            DXGKRNL_WARN("DxgkpSourceDisplayRegisterAll: adapter %p source %u \\Device\\Video%lu not published 0x%08lX\n",
                         Adapter, SourceId, Display->DeviceNumber, Status);
    }
    KeReleaseMutex(&g_SourceDisplayTableMutex, FALSE);
    if (Added)
        DxgkpDisplaysAdded(Adapter);
}

static VOID
DxgkpSourceDisplayUnregisterAll(
    _In_ PDXGKRNL_ADAPTER Adapter)
{
    PDXGKP_SOURCE_DISPLAY Display;
    BOOLEAN Left;
    ULONG Index;

    PAGED_CODE();
    InterlockedExchange(&Adapter->DisplaysAddedPending, 0);
    (VOID)KeWaitForSingleObject(&g_SourceDisplayTableMutex, Executive, KernelMode, FALSE, NULL);
    for (Index = 0; Index < RTL_NUMBER_OF(g_SourceDisplayDevices); Index++)
    {
        if (g_SourceDisplayDevices[Index] == NULL)
            continue;
        Display = (PDXGKP_SOURCE_DISPLAY)g_SourceDisplayDevices[Index]->DeviceExtension;
        (VOID)KeWaitForSingleObject(&Display->Mutex, Executive, KernelMode, FALSE, NULL);
        Left = Display->Adapter == Adapter;
        if (Left)
        {
            /* The display driver keeps its mappings until it disables the PDEV; they go with the device */
            if (Display->Published)
                DxgkpRemoveDeviceMapEntry(Display->DeviceNumber);
            Display->Published = FALSE;
            DxgkpSourceDisplaySetAdapter(Display, NULL);
        }
        KeReleaseMutex(&Display->Mutex, FALSE);
        if (Left)
        {
            ExWaitForRundownProtectionRelease(&Display->Rundown);
            ExReInitializeRundownProtection(&Display->Rundown);
        }
    }
    KeReleaseMutex(&g_SourceDisplayTableMutex, FALSE);
}

/* The adapter and source a display device of the desktop scans out; the adapter is not referenced */
NTSTATUS
DxgkDisplayResolveVideoDevice(
    _In_ PCUNICODE_STRING DeviceName,
    _Out_ PDXGKRNL_ADAPTER *Adapter,
    _Out_ D3DDDI_VIDEO_PRESENT_SOURCE_ID *SourceId)
{
    PDXGKRNL_ADAPTER Started[MAX_ENUM_ADAPTERS];
    PDXGKP_SOURCE_DISPLAY Display;
    PDXGKP_DISPLAY_BRIDGE Bridge;
    UNICODE_STRING Name;
    WCHAR Buffer[24];
    NTSTATUS Status = STATUS_UNSUCCESSFUL;
    ULONG Count;
    ULONG Index;

    PAGED_CODE();
    *Adapter = NULL;
    *SourceId = D3DDDI_ID_UNINITIALIZED;
    Count = DxgkReferenceStartedAdapters(Started, RTL_NUMBER_OF(Started));
    for (Index = 0; Index < Count; Index++)
    {
        Bridge = DxgkpAcquireDisplayBridge(Started[Index]);
        if (Bridge != NULL)
        {
            if (!NT_SUCCESS(Status) &&
                NT_SUCCESS(RtlStringCchPrintfW(Buffer, RTL_NUMBER_OF(Buffer), L"\\Device\\Video%lu", Bridge->DeviceNumber)))
            {
                RtlInitUnicodeString(&Name, Buffer);
                if (RtlEqualUnicodeString(DeviceName, &Name, TRUE))
                {
                    *Adapter = Started[Index];
                    *SourceId = 0;
                    Status = STATUS_SUCCESS;
                }
            }
            ExReleaseRundownProtection(&Bridge->Rundown);
        }
        DxgkDereferenceAdapter(Started[Index]);
    }
    (VOID)KeWaitForSingleObject(&g_SourceDisplayTableMutex, Executive, KernelMode, FALSE, NULL);
    for (Index = 0; !NT_SUCCESS(Status) && Index < RTL_NUMBER_OF(g_SourceDisplayDevices); Index++)
    {
        if (g_SourceDisplayDevices[Index] == NULL)
            continue;
        Display = (PDXGKP_SOURCE_DISPLAY)g_SourceDisplayDevices[Index]->DeviceExtension;
        (VOID)KeWaitForSingleObject(&Display->Mutex, Executive, KernelMode, FALSE, NULL);
        if (Display->Published && Display->Adapter != NULL &&
            NT_SUCCESS(RtlStringCchPrintfW(Buffer, RTL_NUMBER_OF(Buffer), L"\\Device\\Video%lu", Display->DeviceNumber)))
        {
            RtlInitUnicodeString(&Name, Buffer);
            if (RtlEqualUnicodeString(DeviceName, &Name, TRUE))
            {
                *Adapter = Display->Adapter;
                *SourceId = Display->VidPnSourceId;
                Status = STATUS_SUCCESS;
            }
        }
        KeReleaseMutex(&Display->Mutex, FALSE);
    }
    KeReleaseMutex(&g_SourceDisplayTableMutex, FALSE);
    return Status;
}

NTSTATUS
DxgkSourceDeviceEscape(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _Inout_updates_bytes_(Size) PVOID Packet,
    _In_ ULONG Size)
{
    RXGK_SOURCE_DEVICE_PACKET *Source = (RXGK_SOURCE_DEVICE_PACKET *)Packet;
    PDXGKP_SOURCE_DISPLAY Display;
    PDXGKP_DISPLAY_BRIDGE Bridge;
    NTSTATUS Status = STATUS_NOT_FOUND;
    ULONG Index;

    PAGED_CODE();
    ASSERT(Adapter != NULL);
    if (Packet == NULL || Size < sizeof(*Source) || Source->Size < sizeof(*Source))
        return STATUS_BUFFER_TOO_SMALL;
    if (Source->Version != RXGK_SOURCE_DEVICE_VERSION_1 || Source->VidPnSourceId >= Adapter->NumberOfVideoPresentSources)
        return STATUS_INVALID_PARAMETER;

    if (Source->VidPnSourceId == 0)
    {
        Bridge = DxgkpAcquireDisplayBridge(Adapter);
        if (Bridge != NULL)
        {
            Source->DeviceNumber = Bridge->DeviceNumber;
            ExReleaseRundownProtection(&Bridge->Rundown);
            return STATUS_SUCCESS;
        }
    }
    (VOID)KeWaitForSingleObject(&g_SourceDisplayTableMutex, Executive, KernelMode, FALSE, NULL);
    for (Index = 0; Status == STATUS_NOT_FOUND && Index < RTL_NUMBER_OF(g_SourceDisplayDevices); Index++)
    {
        if (g_SourceDisplayDevices[Index] == NULL)
            continue;
        Display = (PDXGKP_SOURCE_DISPLAY)g_SourceDisplayDevices[Index]->DeviceExtension;
        (VOID)KeWaitForSingleObject(&Display->Mutex, Executive, KernelMode, FALSE, NULL);
        if (Display->Published && Display->Adapter == Adapter && Display->VidPnSourceId == Source->VidPnSourceId)
        {
            Source->DeviceNumber = Display->DeviceNumber;
            Status = STATUS_SUCCESS;
        }
        KeReleaseMutex(&Display->Mutex, FALSE);
    }
    KeReleaseMutex(&g_SourceDisplayTableMutex, FALSE);
    return Status;
}

/* An adapter that does not host the desktop still exposes its outputs as display devices */
VOID
DxgkDisplayRegisterSourceDisplays(
    _In_ PDXGKRNL_ADAPTER Adapter)
{
    PAGED_CODE();
    ASSERT(Adapter != NULL);
    ASSERT(!DxgkIsDisplayAdapter(Adapter));
    DxgkpSourceDisplayRegisterAll(Adapter);
}

VOID
DxgkDisplayUnregisterSourceDisplays(
    _In_ PDXGKRNL_ADAPTER Adapter)
{
    PAGED_CODE();
    ASSERT(Adapter != NULL);
    ASSERT(!DxgkIsDisplayAdapter(Adapter));
    DxgkpSourceDisplayUnregisterAll(Adapter);
}

static
BOOLEAN
DxgkpDisplayBridgeDetached(
    _In_ PDXGKP_DISPLAY_BRIDGE Bridge)
{
    BOOLEAN Detached;
    KIRQL OldIrql;

    KeAcquireSpinLock(&g_DisplayBridgeLock, &OldIrql);
    Detached = g_DisplayDetachBridge == Bridge;
    KeReleaseSpinLock(&g_DisplayBridgeLock, OldIrql);
    return Detached;
}

static
VOID
DxgkpDisplayParkBridge(
    _In_ PDXGKP_DISPLAY_BRIDGE Bridge)
{
    KIRQL OldIrql;

    ASSERT(Bridge->Adapter == NULL);
    InterlockedExchange(&Bridge->RemovePending, 0);
    ExReInitializeRundownProtection(&Bridge->Rundown);
    KeAcquireSpinLock(&g_DisplayBridgeLock, &OldIrql);
    ASSERT(g_DisplayDetachBridge == Bridge);
    ASSERT(g_DisplayParkedBridge == NULL);
    g_DisplayParkedBridge = Bridge;
    KeReleaseSpinLock(&g_DisplayBridgeLock, OldIrql);
    DXGKRNL_INFO("DISPLAY_BRIDGE: \\Device\\Video%lu stays open for the detached desktop\n",
                 Bridge->DeviceNumber);
}

static NTSTATUS
DxgkpDisplayCreateVideoDevice(
    _Out_ PDEVICE_OBJECT *DeviceObject,
    _Out_ PULONG Number,
    _Out_writes_(DeviceBufferCount) PWCHAR DeviceBuffer,
    _In_ SIZE_T DeviceBufferCount)
{
    NTSTATUS        Status;
    UNICODE_STRING  DeviceName;
    ULONG           DeviceNumber;

    /* ---- Step 1: Find a free \Device\VideoN name ---- */

    /*
     * MaxObjectNumber is an enumeration bound, not an allocation cursor.
     * Always probe from Video0 and let the object manager identify names
     * that are still live.  A stopped basic-display adapter may have been
     * Video0 even though its former MaxObjectNumber was observed earlier.
     */
    DeviceNumber = 0;

    /*
     * Try to create \Device\VideoN.  If the name is already taken
     * (STATUS_OBJECT_NAME_COLLISION), try the next number.  Limit the
     * search to avoid an infinite loop on pathological setups.
     */
    Status = STATUS_OBJECT_NAME_COLLISION;
    for (; DeviceNumber < 16 && Status == STATUS_OBJECT_NAME_COLLISION;
         DeviceNumber++)
    {
        RtlStringCchPrintfW(DeviceBuffer,
                            DeviceBufferCount,
                            L"\\Device\\Video%lu", DeviceNumber);
        RtlInitUnicodeString(&DeviceName, DeviceBuffer);

        Status = IoCreateDevice(
                     GDxgControlDeviceObject->DriverObject,
                     sizeof(DXGKP_DISPLAY_BRIDGE),
                     &DeviceName,
                     FILE_DEVICE_VIDEO,  /* Match videoprt device type */
                     FILE_DEVICE_SECURE_OPEN,
                     FALSE,
                     DeviceObject);

        if (NT_SUCCESS(Status))
        {
            /* Success -- we own this device number. */
            DXGKRNL_TRACE("DxgkDisplayRegister: created \\Device\\Video%lu at %p\n",
                          DeviceNumber, *DeviceObject);
            break;
        }

        if (Status == STATUS_OBJECT_NAME_COLLISION)
        {
            DXGKRNL_TRACE("DxgkDisplayRegister: \\Device\\Video%lu already "
                          "exists (owned by another driver), trying next\n",
                          DeviceNumber);
            continue;
        }

        /* Some other failure -- bail out. */
        DXGKRNL_ERR("DxgkDisplayRegister: IoCreateDevice(\\Device\\Video%lu) "
                     "failed 0x%08lX\n", DeviceNumber, Status);
        return Status;
    }

    if (!NT_SUCCESS(Status))
    {
        DXGKRNL_ERR("DxgkDisplayRegister: could not find a free VideoN "
                     "device name (tried up to Video15)\n");
        return Status;
    }

    *Number = DeviceNumber;
    return STATUS_SUCCESS;
}

/* ========================================================================
 * DxgkDisplayRegister
 *
 * Called after DxgkAdapterStart succeeds.  Creates a \Device\VideoN
 * device object (trying Video0 first, then Video1, Video2, etc. if
 * the name is already taken by videoprt / VGA) and populates the
 * registry entries so that win32k can discover the WDDM adapter.
 *
 * When another driver (typically videoprt for the VGA/BIOS framebuffer)
 * already owns \Device\Video0, we:
 *   1. Accept the next available device number.
 *   2. Write DEVICEMAP\VIDEO\Device\VideoN pointing to our driver key.
 *   3. Update MaxObjectNumber to cover all registered devices.
 *
 * This avoids bugcheck 0xB4 (VIDEO_DRIVER_INIT_FAILURE) that previously
 * occurred when UEFIFB/VGA stole Video0 before dxgkrnl.
 *
 * IRQL: PASSIVE_LEVEL
 * ====================================================================== */
NTSTATUS
DxgkDisplayRegister(
    _In_ PDXGKRNL_ADAPTER Adapter)
{
    NTSTATUS        Status;
    OBJECT_ATTRIBUTES ObjectAttributes;
    UNICODE_STRING  KeyName;
    HANDLE          hVideoMap = NULL;
    HANDLE          hDriverKey = NULL;
    ULONG           DeviceNumber;
    ULONG           Disposition;
    BOOLEAN         Adopted = FALSE;
    BOOLEAN         DeviceMapEntryWritten = FALSE;
    WCHAR           DeviceBuffer[24];     /* L"\\Device\\Video%lu" */
    WCHAR           DeviceValueName[24];  /* L"\\Device\\Video%lu" */
    WCHAR           VideoKeyBuf[160];
    WCHAR           DriverKeyBuf[256];
    PDEVICE_OBJECT  DeviceObject = NULL;
    PDXGKP_DISPLAY_BRIDGE Bridge = NULL;
    KIRQL           OldIrql;

    PAGED_CODE();

    DXGKRNL_TRACE("DxgkDisplayRegister: Adapter=%p\n", Adapter);

    /*
     * POST geometry is owned by the public ownership callback. In-tree
     * display miniports call DxgkCbAcquirePostDisplayOwnership during start;
     * a miniport that deliberately runs headless leaves these fields zero.
     */

    if (Adapter->DisplayBridge != NULL)
    {
        DXGKRNL_TRACE("DxgkDisplayRegister: already registered for this adapter\n");
        return STATUS_SUCCESS;
    }

    KeAcquireSpinLock(&g_DisplayBridgeLock, &OldIrql);
    Bridge = g_DisplayParkedBridge;
    if (Bridge != NULL && Bridge->DetachOwner != NULL &&
        (Bridge->DetachOwner == Adapter || Adapter->PostDisplayFallbackAdapter == Bridge->DetachOwner))
    {
        g_DisplayParkedBridge = NULL;
    }
    else
    {
        Bridge = NULL;
    }
    KeReleaseSpinLock(&g_DisplayBridgeLock, OldIrql);

    if (Bridge != NULL)
    {
        Adopted = TRUE;
        ASSERT(Bridge->Adapter == NULL);
        ASSERT(DxgkpDisplayBridgeDetached(Bridge));
        DeviceObject = Bridge->DeviceObject;
        DeviceNumber = Bridge->DeviceNumber;
        RtlStringCchPrintfW(DeviceBuffer,
                            RTL_NUMBER_OF(DeviceBuffer),
                            L"\\Device\\Video%lu", DeviceNumber);
        DXGKRNL_INFO("DISPLAY_BRIDGE: adapter %p takes over the detached desktop on %ls\n",
                     Adapter, DeviceBuffer);
    }
    else
    {
        Status = DxgkpDisplayCreateVideoDevice(&DeviceObject, &DeviceNumber, DeviceBuffer, RTL_NUMBER_OF(DeviceBuffer));
        if (!NT_SUCCESS(Status))
            return Status;
        Bridge = (PDXGKP_DISPLAY_BRIDGE)DeviceObject->DeviceExtension;
        RtlZeroMemory(Bridge, sizeof(*Bridge));
        Bridge->Signature = DXGKP_DISPLAY_BRIDGE_SIGNATURE;
        Bridge->DeviceObject = DeviceObject;
        ExInitializeRundownProtection(&Bridge->Rundown);
        KeInitializeSpinLock(&Bridge->DetachLock);
        KeInitializeMutex(&Bridge->LeaveMutex, 0);
        Bridge->DeviceNumber = DeviceNumber;
    }

    /* ---- Step 2: Write DEVICEMAP\VIDEO registry entries ---- */

    {
        static const WCHAR DeviceMapPath[] =
            L"\\Registry\\Machine\\HARDWARE\\DEVICEMAP\\VIDEO";

        /* Build the DEVICEMAP value name: "\Device\VideoN" */
        RtlStringCchPrintfW(DeviceValueName,
                            RTL_NUMBER_OF(DeviceValueName),
                            L"\\Device\\Video%lu", DeviceNumber);

        /* Create/open the DEVICEMAP\VIDEO key */
        RtlInitUnicodeString(&KeyName, DeviceMapPath);
        InitializeObjectAttributes(&ObjectAttributes, &KeyName,
                                   OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE,
                                   NULL, NULL);

        Status = ZwCreateKey(&hVideoMap, KEY_ALL_ACCESS, &ObjectAttributes,
                             0, NULL, REG_OPTION_VOLATILE, NULL);
        if (!NT_SUCCESS(Status))
        {
            DXGKRNL_ERR("DxgkDisplayRegister: ZwCreateKey(DEVICEMAP\\VIDEO) "
                         "failed 0x%08lX\n", Status);
            goto Cleanup;
        }

        /* Create/open the driver settings key */
        Status = DxgkpDisplayCreateSettingsKey(Adapter, DxgkpDesktopSettingsName, DeviceNumber,
                                               DriverKeyBuf, RTL_NUMBER_OF(DriverKeyBuf), &hDriverKey,
                                               &Disposition, &Bridge->PersistentSettings);
        if (!NT_SUCCESS(Status))
        {
            DXGKRNL_ERR("DxgkDisplayRegister: ZwCreateKey(%ls) "
                         "failed 0x%08lX\n", DriverKeyBuf, Status);
            goto Cleanup;
        }

        PCWSTR DisplayDriverName;

        Bridge->InitialModePending = !Bridge->PersistentSettings || Disposition == REG_CREATED_NEW_KEY;
        DisplayDriverName = DxgkpSelectDisplayDriver(Adapter);

        DxgkpRegWriteDisplayDrivers(hDriverKey, DisplayDriverName);

        /* Write Device Description */
        {
            WCHAR AdapterDescription[128] = { 0 };
            ULONG DescriptionLength;

            if (Adapter->PhysicalDeviceObject != NULL &&
                NT_SUCCESS(IoGetDeviceProperty(Adapter->PhysicalDeviceObject,
                                               DevicePropertyDeviceDescription,
                                               sizeof(AdapterDescription) - sizeof(WCHAR),
                                               AdapterDescription,
                                               &DescriptionLength)) &&
                AdapterDescription[0] != UNICODE_NULL)
            {
                DxgkpRegWriteString(hDriverKey, L"Device Description", AdapterDescription);
            }
            else
            {
                DxgkpRegWriteString(hDriverKey, L"Device Description", L"WDDM Display Adapter (dxgkrnl/cdd)");
            }
        }

        Status = DxgkpDisplaySeedDesktopSettings(Adapter, hDriverKey, !Bridge->InitialModePending);
        if (!NT_SUCCESS(Status))
            goto Cleanup;

        DXGKRNL_TRACE("DxgkDisplayRegister: driver settings key written "
                       "(Device%lu, display=%ls)\n",
                       DeviceNumber,
                       DisplayDriverName);

        {
            HANDLE hVideoKey = NULL;
            WCHAR VideoKeyBuf[RTL_NUMBER_OF(DriverKeyBuf)];
            PWSTR Leaf;

            (VOID)RtlStringCchCopyW(VideoKeyBuf, RTL_NUMBER_OF(VideoKeyBuf), DriverKeyBuf);
            Leaf = wcsrchr(VideoKeyBuf, L'\\') + 1;
            (VOID)RtlStringCchCopyW(Leaf, RTL_NUMBER_OF(VideoKeyBuf) - (Leaf - VideoKeyBuf), L"Video");

            RtlInitUnicodeString(&KeyName, VideoKeyBuf);
            InitializeObjectAttributes(&ObjectAttributes, &KeyName,
                                       OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE,
                                       NULL, NULL);

            if (NT_SUCCESS(ZwCreateKey(&hVideoKey, KEY_ALL_ACCESS,
                                       &ObjectAttributes, 0, NULL,
                                       REG_OPTION_VOLATILE, NULL)))
            {
                DxgkpRegWriteString(hVideoKey, L"Service", L"dxgkrnl");
                ZwClose(hVideoKey);
                DXGKRNL_TRACE("DxgkDisplayRegister: created dxgkrnl\\Video key\n");
            }
        }

        Bridge->UseSessionId = MAXULONG;
        (VOID)RtlStringCchCopyW(Adapter->DisplayDeviceName, RTL_NUMBER_OF(Adapter->DisplayDeviceName), DeviceBuffer);

        KeAcquireSpinLock(&g_DisplayBridgeLock, &OldIrql);
        InterlockedExchangePointer((PVOID *)&Bridge->Adapter, Adapter);
        Adapter->DisplayBridge = Bridge;
        KeReleaseSpinLock(&g_DisplayBridgeLock, OldIrql);
        DeviceObject->Flags |= DO_BUFFERED_IO;
        DeviceObject->Flags &= ~DO_DEVICE_INITIALIZING;

        /*
         * Full WDDM adapters do not rely on IOCTL_VIDEO_SET_CURRENT_MODE.
         * Commit the default VidPN immediately so cdd can open a live
         * shared primary without going through the legacy video path.
         */
        if (DisplayDriverName[0] == L'c' && !Adapter->VidPnCommitted)
        {
            Status = DxgkDisplayCommitVidPn(Adapter);
            if (!NT_SUCCESS(Status))
            {
                DXGKRNL_ERR("DxgkDisplayRegister: initial VidPN commit failed 0x%08lX\n",
                            Status);
                goto Cleanup;
            }
        }

        /* Do not retire BasicDisplay and discover the missing primary only
         * when win32k enables its first PDEV. A failure here still takes the
         * adapter-start rollback path and restores the retained fallback. */
        if (!Adapter->MiniportContext->IsDisplayOnlyDriver)
        {
            Status = DxgkpEnsureSharedDisplaySurfaces(Adapter, 0);
            if (!NT_SUCCESS(Status))
            {
                DXGKRNL_ERR("DxgkDisplayRegister: desktop surfaces failed 0x%08lX\n", Status);
                goto Cleanup;
            }
        }

        /* Publish the object only after IoCreateDevice has succeeded. */
        Status = DxgkpDisplayPublishVideoKey(Adapter, 0, DriverKeyBuf, VideoKeyBuf, RTL_NUMBER_OF(VideoKeyBuf));
        if (!NT_SUCCESS(Status))
        {
            DXGKRNL_WARN("DxgkDisplayRegister: adapter %p has no video key 0x%08lX\n", Adapter, Status);
            RtlStringCchCopyW(VideoKeyBuf, RTL_NUMBER_OF(VideoKeyBuf), DriverKeyBuf);
        }
        (VOID)KeWaitForSingleObject(&g_DeviceMapMutex, Executive, KernelMode, FALSE, NULL);
        Status = DxgkpRegWriteString(hVideoMap,
                                     DeviceValueName,
                                     VideoKeyBuf);
        if (NT_SUCCESS(Status))
        {
            DeviceMapEntryWritten = TRUE;
            Status = DxgkpRaiseMaxObjectNumber(DeviceNumber);
        }
        KeReleaseMutex(&g_DeviceMapMutex, FALSE);
        if (!NT_SUCCESS(Status))
            goto Cleanup;

        DXGKRNL_TRACE("DxgkDisplayRegister: DEVICEMAP\\VIDEO\\%ls -> %ls\n",
                      DeviceValueName, VideoKeyBuf);
    }

    DXGKRNL_INFO("DISPLAY_BRIDGE: adapter %p desktop ready %lux%lu (%s)\n",
                 Adapter, Adapter->CommittedWidth, Adapter->CommittedHeight,
                 Adapter->HeadlessDesktop ? "detached" : "scanout");
    DxgkpSourceDisplayRegisterAll(Adapter);
    if (!Adopted)
        DxgkpDisplaysAdded(Adapter);
    Status = STATUS_SUCCESS;

Cleanup:
    if (hDriverKey)
        ZwClose(hDriverKey);
    if (hVideoMap)
        ZwClose(hVideoMap);

    if (NT_SUCCESS(Status) && Adopted)
    {
        BOOLEAN Delivered = FALSE;

        DxgkpDisplayEndDetach(Bridge);
        if (ExAcquireRundownProtection(&Bridge->Rundown))
        {
            Delivered = DxgkpDisplayRefreshWin32k(Bridge, TRUE);
            ExReleaseRundownProtection(&Bridge->Rundown);
        }
        if (!Delivered)
            DxgkpDisplaysAdded(Adapter);
    }
    else if (!NT_SUCCESS(Status) && Adopted)
    {
        DxgkpCloseDisplayBridge(Adapter, Bridge);
        DxgkpDisplayParkBridge(Bridge);
        Adapter->DisplayDeviceName[0] = L'\0';
    }
    else if (!NT_SUCCESS(Status))
    {
        DxgkpCloseDisplayBridge(Adapter, Bridge);
        if (DeviceMapEntryWritten)
            DxgkpRemoveDeviceMapEntry(Bridge->DeviceNumber);
        IoDeleteDevice(DeviceObject);
        Adapter->DisplayDeviceName[0] = L'\0';
    }

    return Status;
}

/* The display device keeps the screen memory that win32k maps until the last mapping goes; the rest is freed */
static VOID
DxgkpDisplayLeaveShadowFbs(
    _Inout_ PDXGKP_DISPLAY_BRIDGE Bridge,
    _Inout_ PDXGKRNL_ADAPTER Adapter)
{
    PDXGKP_RETIRED_SHADOW_FB Retired;
    PVOID Fb;
    LONG MapCount;

    PAGED_CODE();
    ASSERT(Bridge->Adapter == NULL);
    ASSERT(KeReadStateMutex(&Bridge->LeaveMutex) <= 0);
    ASSERT(KeReadStateMutex(&Adapter->SharedPrimaryMutex) <= 0);
    while (Adapter->RetiredShadowFbs != NULL)
    {
        Retired = Adapter->RetiredShadowFbs;
        ASSERT(Retired->MapCount > 0);
        Adapter->RetiredShadowFbs = Retired->Next;
        Retired->Next = Bridge->LeftFbs;
        Bridge->LeftFbs = Retired;
    }
    /* FIXME: screen memory that is an allocation of the driver goes with the adapter although win32k may still map it */
    if (!Adapter->ShadowFbPoolOwned)
        return;
    Fb = Adapter->ShadowFb;
    MapCount = Adapter->ShadowFbMapCount;
    ASSERT(MapCount >= 0);
    Adapter->ShadowFb = NULL;
    Adapter->ShadowFbPitch = 0;
    Adapter->ShadowFbSize = 0;
    Adapter->ShadowFbPoolOwned = FALSE;
    Adapter->ShadowFbMapCount = 0;
    if (MapCount == 0)
    {
        if (Fb != NULL)
            ExFreePoolWithTag(Fb, TAG_DXGK_DISPLAY);
        return;
    }
    ASSERT(Fb != NULL);
    Retired = ExAllocatePoolZero(NonPagedPool, sizeof(*Retired), TAG_DXGK_DISPLAY);
    if (Retired == NULL)
    {
        DXGKRNL_WARN("DISPLAY_BRIDGE: no memory to note the mapped screen %p, it is never freed\n", Fb);
        return;
    }
    DXGKRNL_INFO("DISPLAY_BRIDGE: screen %p of removed adapter %p stays for %ld mappings\n", Fb, Adapter, MapCount);
    Retired->Fb = Fb;
    Retired->MapCount = MapCount;
    Retired->Next = Bridge->LeftFbs;
    Bridge->LeftFbs = Retired;
}

/* ========================================================================
 * DxgkDisplayUnregister
 *
 * Called during DxgkAdapterStop/Remove to tear down the display device.
 *
 * IRQL: PASSIVE_LEVEL
 * ====================================================================== */
VOID
DxgkDisplayUnregister(
    _In_ PDXGKRNL_ADAPTER Adapter)
{
    PDXGKP_DISPLAY_BRIDGE Bridge;

    PAGED_CODE();

    if (Adapter == NULL)
        return;
    DxgkpSourceDisplayUnregisterAll(Adapter);
    if (Adapter->DisplayBridge == NULL)
        return;
    Bridge = Adapter->DisplayBridge;
    (VOID)KeWaitForSingleObject(&Bridge->LeaveMutex, Executive, KernelMode, FALSE, NULL);
    DxgkpCloseDisplayBridge(Adapter, Bridge);
    DxgkpStopPresentTimer(Adapter);
    (VOID)KeWaitForSingleObject(&Adapter->SharedPrimaryMutex, Executive, KernelMode, FALSE, NULL);
    DxgkpBeginSharedSurfaceMutationLocked(Adapter);
    DxgkpDisplayLeaveShadowFbs(Bridge, Adapter);
    DxgkpEndSharedSurfaceMutationLocked(Adapter);
    KeReleaseMutex(&Adapter->SharedPrimaryMutex, FALSE);
    KeReleaseMutex(&Bridge->LeaveMutex, FALSE);

    Adapter->DisplayDeviceName[0] = L'\0';
    if (DxgkpDisplayBridgeDetached(Bridge))
    {
        DxgkpDisplayParkBridge(Bridge);
        return;
    }

    DXGKRNL_TRACE("DxgkDisplayUnregister: deleting \\Device\\Video%lu\n", Bridge->DeviceNumber);
    DxgkpRemoveDeviceMapEntry(Bridge->DeviceNumber);
    IoDeleteDevice(Bridge->DeviceObject);
}

/* ========================================================================
 * DxgkpDisplayPnpDispatch -- IRP_MJ_PNP handler for \Device\Video0
 *
 * Handles PnP IRPs that win32k sends to the display device object.
 * In particular, its IRP_MN_QUERY_DEVICE_RELATIONS(TargetDeviceRelation) must return
 * a DEVICE_RELATIONS pointing to the physical device object.
 * ====================================================================== */
static NTSTATUS
NTAPI
DxgkpDisplayPnpDispatch(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP           Irp)
{
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    NTSTATUS Status;
    PDXGKP_DISPLAY_BRIDGE Bridge = (PDXGKP_DISPLAY_BRIDGE)DeviceObject->DeviceExtension;
    PDXGKRNL_ADAPTER Adapter;

    switch (Stack->MinorFunction)
    {
        case IRP_MN_QUERY_DEVICE_RELATIONS:
        {
            if (Stack->Parameters.QueryDeviceRelations.Type == TargetDeviceRelation)
            {
                Status = STATUS_DEVICE_NOT_CONNECTED;
                if (ExAcquireRundownProtection(&Bridge->Rundown))
                {
                    Adapter = Bridge->Adapter;
                    if (Adapter != NULL && Adapter->PhysicalDeviceObject != NULL)
                    {
                        PDEVICE_RELATIONS Rel;
                        Rel = (PDEVICE_RELATIONS)ExAllocatePoolWithTag(
                                  PagedPool, sizeof(DEVICE_RELATIONS), TAG_DXGK_DISPLAY);
                        if (Rel != NULL)
                        {
                            Rel->Count = 1;
                            Rel->Objects[0] = Adapter->PhysicalDeviceObject;
                            ObReferenceObject(Adapter->PhysicalDeviceObject);
                            Irp->IoStatus.Information = (ULONG_PTR)Rel;
                            Status = STATUS_SUCCESS;
                        }
                        else
                        {
                            Status = STATUS_INSUFFICIENT_RESOURCES;
                        }
                    }
                    ExReleaseRundownProtection(&Bridge->Rundown);
                }
            }
            else
            {
                Status = Irp->IoStatus.Status;
            }

            Irp->IoStatus.Status = Status;
            IoCompleteRequest(Irp, IO_NO_INCREMENT);
            return Status;
        }

        default:
        {
            /* Complete all other PnP IRPs with success. */
            Status = STATUS_SUCCESS;
            Irp->IoStatus.Status = Status;
            Irp->IoStatus.Information = 0;
            IoCompleteRequest(Irp, IO_NO_INCREMENT);
            return Status;
        }
    }
}

/* ========================================================================
 * DxgkDisplayDispatchPnp
 *
 * Called from DxgkDispatchPnp when the target is \Device\Video0.
 * ====================================================================== */
BOOLEAN
DxgkDisplayDispatchPnp(
    _In_  PDEVICE_OBJECT DeviceObject,
    _In_  PIRP           Irp,
    _Out_ PNTSTATUS      Status)
{
    PDXGKP_SOURCE_DISPLAY Display = DxgkpSourceDisplayFromDevice(DeviceObject);

    if (Display != NULL)
    {
        *Status = DxgkpSourceDisplayPnp(Display, Irp);
        return TRUE;
    }
    if (DxgkpDisplayBridgeFromDevice(DeviceObject) == NULL)
        return FALSE;

    *Status = DxgkpDisplayPnpDispatch(DeviceObject, Irp);
    return TRUE;
}

static BOOLEAN
DxgkpDisplayRefusesRequest(
    _In_ PIRP Irp)
{
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    ULONG IoCode = Stack->Parameters.DeviceIoControl.IoControlCode;

    if (Stack->MajorFunction != IRP_MJ_DEVICE_CONTROL || Irp->RequestorMode != UserMode)
        return FALSE;
    return IoCode == IOCTL_VIDEO_MAP_VIDEO_MEMORY || IoCode == IOCTL_VIDEO_UNMAP_VIDEO_MEMORY ||
           IoCode == IOCTL_VIDEO_ENUM_MONITOR_PDO || IoCode == IOCTL_VIDEO_INIT_WIN32K_CALLBACKS;
}

/* ========================================================================
 * DxgkDisplayDispatchIoctl
 *
 * Called from the dxgkrnl dispatch path (DxgkDispatchDeviceControl) when
 * the target device object is \Device\Video0 rather than \Device\DxgKrnl.
 *
 * Returns TRUE if the IRP was handled (IRP completed), FALSE if not
 * (caller should use normal DxgKrnl dispatch).
 * ====================================================================== */
BOOLEAN
DxgkDisplayDispatchIoctl(
    _In_  PDEVICE_OBJECT DeviceObject,
    _In_  PIRP           Irp,
    _Out_ PNTSTATUS      Status)
{
    PDXGKP_SOURCE_DISPLAY Display = DxgkpSourceDisplayFromDevice(DeviceObject);
    PDXGKP_DISPLAY_BRIDGE Bridge = NULL;

    if (Display == NULL)
    {
        Bridge = DxgkpDisplayBridgeFromDevice(DeviceObject);
        if (Bridge == NULL)
            return FALSE;
    }
    if (DxgkpDisplayRefusesRequest(Irp))
    {
        *Status = STATUS_ACCESS_DENIED;
        Irp->IoStatus.Status = STATUS_ACCESS_DENIED;
        Irp->IoStatus.Information = 0;
        IoCompleteRequest(Irp, IO_NO_INCREMENT);
        return TRUE;
    }
    if (Display != NULL)
    {
        *Status = DxgkpSourceDisplayDispatch(Display, Irp);
        return TRUE;
    }

    /* DxgkpDisplayDispatch completes the IRP and returns NTSTATUS */
    *Status = DxgkpDisplayDispatch(Bridge, Irp);
    return TRUE;
}

/* ========================================================================
 * DxgkDisplayDispatchCreate
 *
 * Called from DxgkDispatchCreate when the target is \Device\Video0.
 * ====================================================================== */
BOOLEAN
DxgkDisplayDispatchCreate(
    _In_  PDEVICE_OBJECT DeviceObject,
    _In_  PIRP           Irp,
    _Out_ PNTSTATUS      Status)
{
    PDXGKP_SOURCE_DISPLAY Display = DxgkpSourceDisplayFromDevice(DeviceObject);

    if (Display == NULL && DxgkpDisplayBridgeFromDevice(DeviceObject) == NULL)
        return FALSE;

    if (Display != NULL && DxgkpSourceDisplayRefusesOpens(Display))
    {
        *Status = STATUS_DELETE_PENDING;
        Irp->IoStatus.Status = STATUS_DELETE_PENDING;
        Irp->IoStatus.Information = 0;
        IoCompleteRequest(Irp, IO_NO_INCREMENT);
        return TRUE;
    }

    *Status = DxgkpDisplayCreate(DeviceObject, Irp);
    return TRUE;
}

/* ========================================================================
 * DxgkDisplayDispatchClose
 *
 * Called from DxgkDispatchClose when the target is \Device\Video0.
 * ====================================================================== */
BOOLEAN
DxgkDisplayDispatchClose(
    _In_  PDEVICE_OBJECT DeviceObject,
    _In_  PIRP           Irp,
    _Out_ PNTSTATUS      Status)
{
    if (DxgkpDisplayBridgeFromDevice(DeviceObject) == NULL && DxgkpSourceDisplayFromDevice(DeviceObject) == NULL)
        return FALSE;

    *Status = DxgkpDisplayClose(DeviceObject, Irp);
    return TRUE;
}

/* The adapter and source a display device object stands for; the adapter comes back referenced */
NTSTATUS
DxgkDisplayResolveDeviceObject(
    _In_ PDEVICE_OBJECT DeviceObject,
    _Outptr_ PDXGKRNL_ADAPTER *Adapter,
    _Out_ D3DDDI_VIDEO_PRESENT_SOURCE_ID *SourceId)
{
    PDXGKRNL_ADAPTER Started[MAX_ENUM_ADAPTERS];
    PDXGKP_SOURCE_DISPLAY Display;
    PDXGKP_DISPLAY_BRIDGE Bridge;
    ULONG Count;
    ULONG Index;

    PAGED_CODE();
    ASSERT(DeviceObject != NULL);
    ASSERT(Adapter != NULL);
    ASSERT(SourceId != NULL);

    *Adapter = NULL;
    *SourceId = D3DDDI_ID_UNINITIALIZED;

    Display = DxgkpSourceDisplayFromDevice(DeviceObject);
    if (Display != NULL)
    {
        KeWaitForSingleObject(&Display->Mutex, Executive, KernelMode, FALSE, NULL);
        if (Display->Adapter != NULL && DxgkReferenceAdapter(Display->Adapter))
        {
            *Adapter = Display->Adapter;
            *SourceId = Display->VidPnSourceId;
        }
        KeReleaseMutex(&Display->Mutex, FALSE);
        return (*Adapter != NULL) ? STATUS_SUCCESS : STATUS_DEVICE_DOES_NOT_EXIST;
    }

    if (DxgkpDisplayBridgeFromDevice(DeviceObject) == NULL)
        return STATUS_INVALID_PARAMETER;

    Count = DxgkReferenceStartedAdapters(Started, RTL_NUMBER_OF(Started));
    ASSERT(Count <= RTL_NUMBER_OF(Started));
    for (Index = 0; Index < Count; Index++)
    {
        BOOLEAN Match = FALSE;

        Bridge = DxgkpAcquireDisplayBridge(Started[Index]);
        if (Bridge != NULL)
        {
            Match = (Bridge->DeviceObject == DeviceObject);
            ExReleaseRundownProtection(&Bridge->Rundown);
        }
        if (Match && *Adapter == NULL)
        {
            *Adapter = Started[Index];
            *SourceId = 0;
            continue;
        }
        DxgkDereferenceAdapter(Started[Index]);
    }
    return (*Adapter != NULL) ? STATUS_SUCCESS : STATUS_DEVICE_DOES_NOT_EXIST;
}

/* The EDID of the monitor on a target, its extension blocks after the base block */
NTSTATUS
DxgkDisplayCopyTargetEdid(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ D3DDDI_VIDEO_PRESENT_TARGET_ID TargetId,
    _Out_writes_bytes_opt_(BufferSize) PUCHAR Buffer,
    _In_ ULONG BufferSize,
    _Out_ PULONG EdidSize)
{
    UCHAR Edid[128];
    UCHAR Extensions[DXGKP_EDID_MAX_EXTENSIONS][128];
    UCHAR ExtensionCount;
    ULONG Size;

    ASSERT(Adapter != NULL);
    ASSERT(EdidSize != NULL);

    *EdidSize = 0;
    if (!DxgkpCopyTargetEdid(Adapter, TargetId, Edid, Extensions, &ExtensionCount))
        return STATUS_NOT_FOUND;
    ASSERT(ExtensionCount <= DXGKP_EDID_MAX_EXTENSIONS);

    Size = sizeof(Edid) + ExtensionCount * (ULONG)sizeof(Extensions[0]);
    *EdidSize = Size;
    if (Buffer == NULL || BufferSize < Size)
        return STATUS_BUFFER_TOO_SMALL;
    RtlCopyMemory(Buffer, Edid, sizeof(Edid));
    RtlCopyMemory(Buffer + sizeof(Edid), Extensions, ExtensionCount * sizeof(Extensions[0]));
    return STATUS_SUCCESS;
}
