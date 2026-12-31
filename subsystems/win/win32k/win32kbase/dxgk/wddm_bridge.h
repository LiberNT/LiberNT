/*
 * PROJECT:     LiberNT Display Driver Model - Win32k/dxgkrnl Bridge
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Public interface for the win32k ↔ dxgkrnl bridge
 * COPYRIGHT:   Copyright 2025 LiberNT Contributors
 */

#pragma once

#include <libernt/rddm/rxgkinterface.h>
#include <libernt/rddm/rxgktarget.h>

/* Bridge lifecycle */
NTSTATUS WddmBridgeInit(VOID);
NTSTATUS WddmBridgeRegisterSession(VOID);
VOID     WddmBridgeCleanup(VOID);
NTSTATUS WddmBridgeGetStatus(VOID);
NTSTATUS WddmBridgeRequireReady(VOID);
BOOLEAN  WddmBridgeIsReady(VOID);
BOOLEAN  WddmBridgeIsProviderBound(VOID);
VOID     WddmBridgeSetServiceTable(_In_reads_(Count) PULONG_PTR Services, _In_reads_(Count) PUCHAR Arguments, _In_reads_(Count) const PCSTR *Names, _In_ ULONG Count);
NTSTATUS WddmHandOverInit(_In_ PDEVICE_OBJECT DeviceObject);
BOOLEAN  WddmHandOverIsActive(VOID);
NTSTATUS WddmHandOverIsPresentSource(_In_ LUID AdapterLuid, _In_ D3DDDI_VIDEO_PRESENT_SOURCE_ID VidPnSourceId, _Out_ PBOOLEAN IsSource);
NTSTATUS WddmHandOverOpenAdapter(_In_ PDEVICE_OBJECT DisplayDevice, _Out_ D3DKMT_HANDLE *hAdapter, _Out_ LUID *AdapterLuid, _Out_ D3DDDI_VIDEO_PRESENT_SOURCE_ID *VidPnSourceId);
NTSTATUS WddmHandOverCloseAdapter(_In_ D3DKMT_HANDLE hAdapter);
LONG __cdecl D3dkmtHandOverOpenAdapterFromHdc(_Inout_ D3DKMT_OPENADAPTERFROMHDC *Open);
struct _VIDEO_WIN32K_CALLBACKS;
NTSTATUS WddmHandOverInitGdiDevice(_In_ PDEVICE_OBJECT DeviceObject, _Inout_ struct _VIDEO_WIN32K_CALLBACKS *Callbacks);
VOID     WddmHandOverProcessCallout(_Inout_ PVOID *DxgProcess, _In_ BOOLEAN Create);
NTSTATUS WddmHandOverStartSession(_Inout_ PVOID *CsrDxgProcess);
ULONG    WddmBridgeGetInterfaceVersion(VOID);
NTSTATUS WddmBridgeGetInterface(_Out_ PWIN32K_DXGKRNL_INTERFACE Interface);

NTSTATUS WddmBridgeQueryDisplayTarget(_In_ PCWSTR DeviceName, _Out_ LUID *AdapterLuid, _Out_ ULONG *VidPnSourceId, _Out_opt_ RXGK_TARGET_INFO_PACKET *Target);

typedef struct _WDDM_BRIDGE_TRUSTED_BUFFER
{
    LIST_ENTRY Link;
    PETHREAD Thread;
    ULONG_PTR Start;
    ULONG_PTR End;
} WDDM_BRIDGE_TRUSTED_BUFFER, *PWDDM_BRIDGE_TRUSTED_BUFFER;

VOID WddmBridgeTrustKernelBuffer(_Out_ PWDDM_BRIDGE_TRUSTED_BUFFER Trusted, _In_reads_bytes_(Size) CONST VOID *Buffer, _In_ SIZE_T Size);
VOID WddmBridgeDistrustKernelBuffer(_Inout_ PWDDM_BRIDGE_TRUSTED_BUFFER Trusted);
NTSTATUS WddmBridgeOpenSharedBundle(_Inout_ D3DKMT_OPENRESOURCEFROMNTHANDLE *Open);
BOOLEAN  WddmBridgeCheckExclusiveOwnership(VOID);
BOOLEAN NTAPI W32kGetWindowDisplayName(_In_ HWND Window, _Out_writes_(Count) PWCHAR Device, _In_ ULONG Count);
NTSTATUS NTAPI W32kGetDcDisplayName(_In_ HDC Dc, _Out_writes_(Count) PWCHAR Device, _In_ ULONG Count);
NTSTATUS NTAPI W32kGetWindowPresentState(_In_ HWND Window);
VOID NTAPI W32kRefreshComposition(VOID);
BOOLEAN NTAPI W32kIsCompositorOutputPresent(_Inout_ HWND *Window, _In_ const RECT *Source, _In_ const RECT *Destination, _Out_ PULONG VidPnSourceId);
BOOLEAN NTAPI W32kNoteSharedPrimaryLock(_In_ LUID AdapterLuid, _In_ UINT VidPnSourceId, _In_ BOOLEAN Record);

ULONG_PTR
NTAPI
DxgkEngDispatchNtGdiDdDDI(
    _In_ ULONG NativeOrdinal,
    _In_ ULONG_PTR Argument0,
    _In_ ULONG_PTR Argument1,
    _In_ ULONG_PTR Argument2,
    _In_ ULONG_PTR Argument3,
    _In_ ULONG_PTR Argument4);

/* Kernel-to-kernel IOCTL helper */
NTSTATUS
WddmBridgeSendIoctl(
    _In_      ULONG  IoControlCode,
    _In_opt_  PVOID  InputBuffer,
    _In_      ULONG  InputSize,
    _Out_opt_ PVOID  OutputBuffer,
    _In_      ULONG  OutputSize);

NTSTATUS
WddmBridgeSendIoctlWithInformation(
    _In_      ULONG      IoControlCode,
    _In_opt_  PVOID      InputBuffer,
    _In_      ULONG      InputSize,
    _Out_opt_ PVOID      OutputBuffer,
    _In_      ULONG      OutputSize,
    _Out_opt_ PULONG_PTR Information);

NTSTATUS
NTAPI
W32kValidateDxShareOwner(
    _In_ const LUID *AdapterLuid,
    _In_ ULONG GlobalShare);

NTSTATUS
WddmBridgeValidateSharedResourceOwner(
    _In_ const LUID *AdapterLuid,
    _In_ ULONG GlobalShare);

NTSTATUS
WddmBridgeResolveSharedResourceNtHandle(
    _In_ HANDLE NtHandle,
    _Out_ PULONG GlobalShare);

NTSTATUS
WddmBridgeQueryPrimarySource(
    _Out_ LUID *AdapterLuid,
    _Out_ ULONG *VidPnSourceId);

NTSTATUS
WddmBridgeQueryDisplaySource(
    _In_ PCWSTR DeviceName,
    _Out_ LUID *AdapterLuid,
    _Out_ ULONG *VidPnSourceId);

NTSTATUS
WddmBridgeSetCompositorSourceOwner(
    _In_ const LUID *AdapterLuid,
    _In_ ULONG VidPnSourceId,
    _In_ HANDLE ProcessId,
    _In_ ULONG_PTR Window,
    _In_ ULONGLONG Generation,
    _In_ ULONG Width,
    _In_ ULONG Height,
    _In_ BOOLEAN Claim);

NTSTATUS
WddmBridgeRegisterDwmProcess(VOID);

NTSTATUS
NTAPI
W32kQueryDisplaySource(
    _In_ PCWSTR DeviceName,
    _Out_ LUID *AdapterLuid,
    _Out_ ULONG *VidPnSourceId);

NTSTATUS
NTAPI
W32kSetCompositorSourceOwner(
    _In_ const LUID *AdapterLuid,
    _In_ ULONG VidPnSourceId,
    _In_ HANDLE ProcessId,
    _In_ ULONG_PTR Window,
    _In_ ULONGLONG Generation,
    _In_ ULONG Width,
    _In_ ULONG Height,
    _In_ BOOLEAN Claim);

NTSTATUS
APIENTRY
D3dkmtBridgeOpenResourceEntries2(
    _Inout_ D3DKMT_OPENRESOURCE *pData);

/* Cached device object pointer (set by WddmBridgeInit) */
extern PFILE_OBJECT   g_DxgkrnlFileObject;
extern PDEVICE_OBJECT g_DxgkrnlDeviceObject;

/* A compositor flip with overlay planes; both arguments are kernel copies. */
NTSTATUS
APIENTRY
D3DKMTPresentWithOverlays(
    _In_ const RXGK_PRESENT_OVERLAYS *Overlays,
    _In_ const D3DKMT_PRESENT *Present);

NTSTATUS
APIENTRY
D3DKMTAddSurfaceToSwapChain(
    _Inout_ D3DKMT_ADDSURFACETOSWAPCHAIN *pData);

NTSTATUS
APIENTRY
D3DKMTRemoveSurfaceFromSwapChain(
    _In_ D3DKMT_REMOVESURFACEFROMSWAPCHAIN *pData);

NTSTATUS
APIENTRY
D3DKMTUnOrderedPresentSwapChain(
    _In_ D3DKMT_UNORDEREDPRESENTSWAPCHAIN *pData);
