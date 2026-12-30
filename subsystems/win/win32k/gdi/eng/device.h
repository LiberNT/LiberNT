
#pragma once

#define TAG_GDEV 'gdev'

VOID
NTAPI
PDEVOBJ_vRefreshModeList(
    PPDEVOBJ ppdev);

VOID
APIENTRY
EngFileWrite(
    _In_ PFILE_OBJECT pFileObject,
    _In_reads_(nLength) PVOID lpBuffer,
    _In_ SIZE_T nLength,
    _Out_ PSIZE_T lpBytesWritten);

NTSTATUS
NTAPI
EngpUpdateMonitorDevices(
    _In_ PGRAPHICS_DEVICE pGraphicsDevice);

/* Copies monitor iMonitor of a graphics device and references its PDO;
 * the caller dereferences pMonitor->pdo. */
BOOLEAN
NTAPI
EngpReferenceMonitorDevice(
    _In_ PGRAPHICS_DEVICE pGraphicsDevice,
    _In_ ULONG iMonitor,
    _Out_ PVIDEO_MONITOR_DEVICE pMonitor);

PGRAPHICS_DEVICE
NTAPI
EngpFindGraphicsDevice(
    _In_opt_ PUNICODE_STRING pustrDevice,
    _In_ ULONG iDevNum);

PGRAPHICS_DEVICE
NTAPI
EngpRegisterGraphicsDevice(
    _In_ PUNICODE_STRING pustrDeviceName,
    _In_ PUNICODE_STRING pustrDiplayDrivers,
    _In_ PUNICODE_STRING pustrDescription);

NTSTATUS
EngpUpdateGraphicsDeviceList(VOID);

BOOL
NTAPI
EngpBuildDetachedModeList(
    _Inout_ PGRAPHICS_DEVICE pGraphicsDevice,
    _In_ BOOL bRefresh);

NTSTATUS
NTAPI
EngpCaptureListedMode(
    _In_ PGRAPHICS_DEVICE pGraphicsDevice,
    _In_ ULONG iModeNum,
    _In_ BOOL bAllOrientations,
    _In_ DWORD dmOrientation,
    _Outptr_ PDEVMODEW *ppdm);

VOID
NTAPI
EngpReleaseRemovedGraphicsDevices(VOID);

VOID
NTAPI
EngpAnswerRemovalQueries(VOID);

VOID
NTAPI
EngpReleaseUnusedGraphicsDevices(VOID);

PGRAPHICS_DEVICE
NTAPI
EngpGetDisconnectedGraphicsDevice(VOID);

VOID
NTAPI
EngpReleaseDisconnectedGraphicsDevice(VOID);

BOOLEAN
EngpIsDisconnectedGraphicsDevice(
    _In_ PGRAPHICS_DEVICE pGraphicsDevice);

VOID
NTAPI
EngpReleaseAllGraphicsDevices(VOID);

/* Read configuration of a graphics card from registry:
 * - pGraphicsDevice: instance of the graphics card
 * - pdm: on output, contains the values read in registry
 * Return value: a STATUS_* value
 * Assume that pdm has already been zero-filled.
 * Note that dmFields is not updated. */
NTSTATUS
EngpGetDisplayDriverParameters(
    _In_ PGRAPHICS_DEVICE pGraphicsDevice,
    _Out_ PDEVMODEW pdm);

/* Whether a graphics device is part of the desktop: its Attach.ToDesktop setting, or by default
 * only the primary device */
VOID
EngpSetPrimaryGraphicsDevice(
    _In_ PGRAPHICS_DEVICE pGraphicsDevice);

BOOL
EngpIsDisplayAttached(
    _In_ PGRAPHICS_DEVICE pGraphicsDevice);

BOOL
EngpDisplayLostMonitor(
    _In_ PGRAPHICS_DEVICE pGraphicsDevice,
    _Out_opt_ PBOOL pbRemoved);

BOOL
EngpGraphicsDeviceRemoved(
    _In_ PGRAPHICS_DEVICE pGraphicsDevice);

BOOL
EngpFirstDisplayJoins(
    _In_ PGRAPHICS_DEVICE pGraphicsDevice);

/* Whether the settings say if the display is part of the desktop; without that nobody chose its place either */
BOOL
EngpHasSavedDisplayAttach(
    _In_ PGRAPHICS_DEVICE pGraphicsDevice);

FORCEINLINE
VOID
EngpRememberStartMode(
    _Inout_ PGRAPHICS_DEVICE pGraphicsDevice,
    _In_ const DEVMODEW *pdm)
{
    pGraphicsDevice->sizlStart.cx = (LONG)pdm->dmPelsWidth;
    pGraphicsDevice->sizlStart.cy = (LONG)pdm->dmPelsHeight;
    pGraphicsDevice->ulStartFrequency = pdm->dmDisplayFrequency;
}

BOOL
EngpIsSavedOffDesktop(
    _In_ PGRAPHICS_DEVICE pGraphicsDevice);

BOOL
EngpIsKeptOffForSession(
    _In_ PGRAPHICS_DEVICE pGraphicsDevice);

BOOL
EngpAnswersMonitorQuery(
    _In_ PGRAPHICS_DEVICE pGraphicsDevice);

/* A display with a monitor and no saved arrangement extends the desktop, as Windows does for a new display */
BOOL
EngpIsNewDisplay(
    _In_ PGRAPHICS_DEVICE pGraphicsDevice);

/* Read acceleration level of a graphics card from registry
 * - pGraphicsDevice: instance of the graphics card
 * - Return value: acceleration level stored in registry */
DWORD
EngpGetDisplayDriverAccelerationLevel(
    _In_ PGRAPHICS_DEVICE pGraphicsDevice);

CODE_SEG("INIT")
NTSTATUS
NTAPI
InitDeviceImpl(
    _In_ PDRIVER_OBJECT DriverObject);

VOID
NTAPI
EngpRegisterAdapterNotification(VOID);

VOID
NTAPI
FreeDeviceImpl(VOID);

