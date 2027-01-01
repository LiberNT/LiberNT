/*
 * COPYRIGHT:        See COPYING in the top level directory
 * PROJECT:          ReactOS kernel
 * PURPOSE:          Video initialization and display settings
 * FILE:             win32ss/user/ntuser/display.c
 * PROGRAMER:        Timo Kreuzer (timo.kreuzer@reactos.org)
 */

#include <win32k.h>
#include "drivers/wddm/wddm_bridge.h"
#include "gdi/eng/multilayout.h"
#include "gdi/eng/displayattach.h"
DBG_DEFAULT_CHANNEL(UserDisplay);

BOOL gbBaseVideo = FALSE;
static PPROCESSINFO gpFullscreen = NULL;

static const PWCHAR KEY_VIDEO = L"\\Registry\\Machine\\HARDWARE\\DEVICEMAP\\VIDEO";

VOID
RegWriteDisplaySettings(HKEY hkey, PDEVMODEW pdm)
{
    RegWriteDWORD(hkey, L"DefaultSettings.BitsPerPel", pdm->dmBitsPerPel);
    RegWriteDWORD(hkey, L"DefaultSettings.XResolution", pdm->dmPelsWidth);
    RegWriteDWORD(hkey, L"DefaultSettings.YResolution", pdm->dmPelsHeight);
    RegWriteDWORD(hkey, L"DefaultSettings.Flags", pdm->dmDisplayFlags);
    RegWriteDWORD(hkey, L"DefaultSettings.VRefresh", pdm->dmDisplayFrequency);
    RegWriteDWORD(hkey, L"DefaultSettings.XPanning", pdm->dmPanningWidth);
    RegWriteDWORD(hkey, L"DefaultSettings.YPanning", pdm->dmPanningHeight);
    RegWriteDWORD(hkey, L"DefaultSettings.Orientation", pdm->dmDisplayOrientation);
    RegWriteDWORD(hkey, L"DefaultSettings.FixedOutput", pdm->dmDisplayFixedOutput);
    RegWriteDWORD(hkey, L"Attach.RelativeX", pdm->dmPosition.x);
    RegWriteDWORD(hkey, L"Attach.RelativeY", pdm->dmPosition.y);
}

VOID
RegReadDisplaySettings(HKEY hkey, PDEVMODEW pdm)
{
    DWORD dwValue;

    /* Zero out the structure */
    RtlZeroMemory(pdm, sizeof(DEVMODEW));

/* Helper macro */
#define READ(field, str, flag) \
    if (RegReadDWORD(hkey, L##str, &dwValue)) \
    { \
        pdm->field = dwValue; \
        pdm->dmFields |= flag; \
    }

    /* Read all present settings */
    READ(dmBitsPerPel, "DefaultSettings.BitsPerPel", DM_BITSPERPEL);
    READ(dmPelsWidth, "DefaultSettings.XResolution", DM_PELSWIDTH);
    READ(dmPelsHeight, "DefaultSettings.YResolution", DM_PELSHEIGHT);
    READ(dmDisplayFlags, "DefaultSettings.Flags", DM_DISPLAYFLAGS);
    READ(dmDisplayFrequency, "DefaultSettings.VRefresh", DM_DISPLAYFREQUENCY);
    READ(dmPanningWidth, "DefaultSettings.XPanning", DM_PANNINGWIDTH);
    READ(dmPanningHeight, "DefaultSettings.YPanning", DM_PANNINGHEIGHT);
    READ(dmDisplayOrientation, "DefaultSettings.Orientation", DM_DISPLAYORIENTATION);
    READ(dmDisplayFixedOutput, "DefaultSettings.FixedOutput", DM_DISPLAYFIXEDOUTPUT);
    READ(dmPosition.x, "Attach.RelativeX", DM_POSITION);
    READ(dmPosition.y, "Attach.RelativeY", DM_POSITION);
}

PEPROCESS
NTAPI
RosWddmHandOverDisplayProcess(VOID)
{
    PUSER_SESSION Session;

    if (!WddmHandOverIsActive())
        return NULL;
    Session = UserGetCurrentSession();
    return Session != NULL ? Session->CsrProcess : NULL;
}

PGRAPHICS_DEVICE
NTAPI
InitDisplayDriver(
    IN PWSTR pwszDeviceName,
    IN PWSTR pwszRegKey)
{
    PGRAPHICS_DEVICE pGraphicsDevice;
    UNICODE_STRING ustrDeviceName, ustrDisplayDrivers, ustrDescription;
    NTSTATUS Status;
    WCHAR awcBuffer[128];
    ULONG cbSize;
    HKEY hkey;
    DWORD dwVga;

    TRACE("InitDisplayDriver(%S, %S);\n",
          pwszDeviceName, pwszRegKey);

    /* Open the driver's registry key */
    Status = RegOpenKey(pwszRegKey, &hkey);
    if (!NT_SUCCESS(Status))
    {
        ERR("Failed to open registry key: %ls\n", pwszRegKey);
        return NULL;
    }

    /* Query the diplay drivers */
    cbSize = sizeof(awcBuffer) - 10;
    Status = RegQueryValue(hkey,
                           L"InstalledDisplayDrivers",
                           REG_MULTI_SZ,
                           awcBuffer,
                           &cbSize);
    if (!NT_SUCCESS(Status) && WddmHandOverIsActive())
    {
        static const WCHAR CanonicalDisplayDriver[] = L"cdd\0";

        RtlCopyMemory(awcBuffer, CanonicalDisplayDriver, sizeof(CanonicalDisplayDriver));
        cbSize = sizeof(CanonicalDisplayDriver);
        Status = STATUS_SUCCESS;
    }
    if (!NT_SUCCESS(Status))
    {
        ERR("Didn't find 'InstalledDisplayDrivers', status = 0x%lx\n", Status);
        ZwClose(hkey);
        return NULL;
    }

    /* Initialize the UNICODE_STRING */
    ustrDisplayDrivers.Buffer = awcBuffer;
    ustrDisplayDrivers.MaximumLength = (USHORT)cbSize;
    ustrDisplayDrivers.Length = (USHORT)cbSize;

    /* Set Buffer for description and size of remaining buffer */
    ustrDescription.Buffer = awcBuffer + (cbSize / sizeof(WCHAR));
    cbSize = sizeof(awcBuffer) - cbSize;

    /* Query the device string */
    Status = RegQueryValue(hkey,
                           L"Device Description",
                           REG_SZ,
                           ustrDescription.Buffer,
                           &cbSize);
    if (NT_SUCCESS(Status))
    {
        ustrDescription.MaximumLength = (USHORT)cbSize;
        ustrDescription.Length = (USHORT)cbSize;
    }
    else
    {
        RtlInitUnicodeString(&ustrDescription, L"<unknown>");
    }

    /* Query if this is a VGA compatible driver */
    cbSize = sizeof(DWORD);
    Status = RegQueryValue(hkey, L"VgaCompatible", REG_DWORD, &dwVga, &cbSize);
    if (!NT_SUCCESS(Status)) dwVga = 0;

    /* Close the registry key */
    ZwClose(hkey);

    /* Register the device with GDI */
    RtlInitUnicodeString(&ustrDeviceName, pwszDeviceName);
    pGraphicsDevice = EngpRegisterGraphicsDevice(&ustrDeviceName,
                                                 &ustrDisplayDrivers,
                                                 &ustrDescription);
    if (pGraphicsDevice && dwVga)
    {
        pGraphicsDevice->StateFlags |= DISPLAY_DEVICE_VGA_COMPATIBLE;
    }

    return pGraphicsDevice;
}

NTSTATUS
NTAPI
InitVideo(VOID)
{
    NTSTATUS Status;
    HKEY hkey;

    TRACE("----------------------------- InitVideo() -------------------------------\n");

    /* Check if VGA mode is requested, by finding the special volatile key created by VIDEOPRT */
    Status = RegOpenKey(L"\\Registry\\Machine\\System\\CurrentControlSet\\Control\\GraphicsDrivers\\BaseVideo", &hkey);
    if (NT_SUCCESS(Status))
        ZwClose(hkey);
    gbBaseVideo = NT_SUCCESS(Status);
    if (gbBaseVideo)
        ERR("VGA mode requested.\n");

    if (WddmBridgeIsProviderBound() && !WddmHandOverIsActive())
    {
        UNICODE_STRING FirmwareDisplay = RTL_CONSTANT_STRING(L"\\Registry\\Machine\\System\\CurrentControlSet\\Services\\uefifb");

        /* FIXME: the firmware framebuffer keeps being drawn to after the provider commits a VidPn of its own */
        /* FIXME: only the session that opens the firmware display draws; session 0 has no dummy display as on Windows */
        Status = ZwLoadDriver(&FirmwareDisplay);
        ERR("dxgkrnl has no win32k bridge, firmware framebuffer display: 0x%lx\n", Status);
    }

    /*
     * Initialize all display devices.
     *
     * The display miniport (dxgkrnl for a WDDM display-only driver such as the
     * virtio-gpu viogpudo, or videoprt) creates the HARDWARE\DEVICEMAP\VIDEO
     * registry map asynchronously while its adapter starts.  On a fast boot
     * win32k can reach here before the driver has registered, so
     * EngpUpdateGraphicsDeviceList() returns STATUS_OBJECT_NAME_NOT_FOUND and
     * our caller bugchecks VIDEO_DRIVER_INIT_FAILURE (0xB4) — an intermittent
     * boot-order race that makes desktop init flaky.  Wait (bounded) for the
     * display driver to publish its DEVICEMAP\VIDEO entry before giving up.
     */
    {
        LARGE_INTEGER Interval;
        ULONG Attempt;

        Interval.QuadPart = -(100LL * 10000LL); /* 100 ms, relative */
        for (Attempt = 0; ; Attempt++)
        {
            Status = EngpUpdateGraphicsDeviceList();
            if ((Status != STATUS_OBJECT_NAME_NOT_FOUND &&
                 (!NT_SUCCESS(Status) || EngpFindGraphicsDevice(NULL, 0) != NULL)) ||
                Attempt >= 150)
                break;

            /* Not ready yet — wait for the display driver to register. */
            KeDelayExecutionThread(KernelMode, FALSE, &Interval);
        }
    }
    if (!NT_SUCCESS(Status))
        return Status;

    InitSysParams();

    return STATUS_SUCCESS;
}

VOID
UserRefreshDisplay(IN PPDEVOBJ ppdev)
{
    ULONG_PTR ulResult;
    // PVOID pvOldCursor;

    // TODO: Re-enable the cursor reset code once this function becomes called
    // from within a Win32 thread... Indeed UserSetCursor() requires this, but
    // at the moment this function is directly called from a separate thread
    // from within videoprt, instead of by a separate win32k system thread.

    if (!ppdev)
        return;

    PDEVOBJ_vReference(ppdev);

    /* Remove mouse pointer */
    // pvOldCursor = UserSetCursor(NULL, TRUE);

    /* Do the mode switch -- Use the actual same current mode */
    ulResult = PDEVOBJ_bSwitchMode(ppdev, ppdev->pdmwDev);
    ASSERT(ulResult);

    /* Restore mouse pointer, no hooks called */
    // pvOldCursor = UserSetCursor(pvOldCursor, TRUE);
    // ASSERT(pvOldCursor == NULL);

    /* Update the system metrics */
    InitMetrics();

    /* Set new size of the monitor */
    // UserUpdateMonitorSize((HDEV)ppdev);

    //co_IntShowDesktop(pdesk, ppdev->gdiinfo.ulHorzRes, ppdev->gdiinfo.ulVertRes);
    UserRedrawDesktop();

    PDEVOBJ_vRelease(ppdev);
}

/* GUID_DEVINTERFACE_MONITOR (ntddvdeo.h) */
static const GUID UserMonitorInterfaceGuid =
    { 0xe6f07b5f, 0xee97, 0x4a90, { 0xb0, 0x76, 0x33, 0xf5, 0x7b, 0xf4, 0xea, 0xa7 } };

/* The monitor's device interface path in its user-mode form (\\?\...). */
static VOID
UserMonitorInterfaceName(
    _In_ PDEVICE_OBJECT Pdo,
    _Out_writes_(Capacity) PWCHAR Buffer,
    _In_ ULONG Capacity)
{
    PWSTR List;

    Buffer[0] = UNICODE_NULL;
    if (!NT_SUCCESS(IoGetDeviceInterfaces(&UserMonitorInterfaceGuid, Pdo, 0, &List)))
        return;
    if (List[0] == L'\\' && List[1] == L'?' && List[2] == L'?' && List[3] == L'\\')
    {
        RtlStringCchCopyW(Buffer, Capacity, List);
        Buffer[1] = L'\\';
    }
    ExFreePool(List);
}

/* A monitor's DeviceKey is its driver key under the device class keys. */
static VOID
UserMonitorDeviceKey(
    _In_ PDEVICE_OBJECT Pdo,
    _Out_writes_(Capacity) PWCHAR Buffer,
    _In_ ULONG Capacity)
{
    static const WCHAR ClassRoot[] = L"\\Registry\\Machine\\System\\CurrentControlSet\\Control\\Class\\";
    WCHAR DriverKey[64];
    ULONG Length;

    Buffer[0] = UNICODE_NULL;
    if (!NT_SUCCESS(IoGetDeviceProperty(Pdo, DevicePropertyDriverKeyName, sizeof(DriverKey), DriverKey, &Length)))
        return;
    RtlStringCchCopyW(Buffer, Capacity, ClassRoot);
    RtlStringCchCatW(Buffer, Capacity, DriverKey);
}

static
PGRAPHICS_DEVICE
UserGetRemoteDisplayDevice(VOID)
{
    if (gulRemoteSessionId != PsGetCurrentProcessSessionId() || (!gppdevDetached && gbConsoleSession) ||
        UserIsLogonProcess(PsGetCurrentProcessId()) || !gpmdev || !gpmdev->ppdevGlobal)
    {
        return NULL;
    }
    return gpmdev->ppdevGlobal->pGraphicsDevice;
}

static
PGRAPHICS_DEVICE
UserFindDisplaySettingsDevice(
    _In_opt_ PUNICODE_STRING pustrDevice)
{
    PGRAPHICS_DEVICE pGraphicsDevice = NULL;
    PPDEVOBJ ppdev;

    if (pustrDevice)
        return EngpFindGraphicsDevice(pustrDevice, 0);

    ppdev = EngpGetPDEV(NULL);
    if (ppdev)
    {
        pGraphicsDevice = ppdev->pGraphicsDevice;
        PDEVOBJ_vRelease(ppdev);
    }
    return pGraphicsDevice ? pGraphicsDevice : EngpFindGraphicsDevice(NULL, 0);
}

NTSTATUS
NTAPI
UserEnumDisplayDevices(
    PUNICODE_STRING pustrDevice,
    DWORD iDevNum,
    PDISPLAY_DEVICEW pdispdev,
    DWORD dwFlags)
{
    PGRAPHICS_DEVICE pGraphicsDevice, pRemoteDevice;
    PDEVICE_OBJECT pdo;
    VIDEO_MONITOR_DEVICE Monitor = { 0 };
    PWCHAR pHardwareId;
    ULONG cbSize, dwLength;
    HKEY hkey;
    NTSTATUS Status;

    if (!pustrDevice)
    {
        /* Check if some devices have been added since last time */
        EngpUpdateGraphicsDeviceList();
    }

    /* Ask gdi for the GRAPHICS_DEVICE */
    pRemoteDevice = UserGetRemoteDisplayDevice();
    if (pRemoteDevice && !pustrDevice)
        pGraphicsDevice = iDevNum == 0 ? pRemoteDevice : NULL;
    else
        pGraphicsDevice = EngpFindGraphicsDevice(pustrDevice, iDevNum);
    if (pRemoteDevice && pGraphicsDevice != pRemoteDevice)
        pGraphicsDevice = NULL;
    if (!pGraphicsDevice)
    {
        /* No device found */
        if (iDevNum == 0)
            ERR("No GRAPHICS_DEVICE found for '%wZ', iDevNum %lu\n", pustrDevice, iDevNum);
        else
            TRACE("No GRAPHICS_DEVICE found for '%wZ', iDevNum %lu\n", pustrDevice, iDevNum);
        return STATUS_UNSUCCESSFUL;
    }

    if (!pustrDevice)
    {
        pdo = pGraphicsDevice->PhysDeviceHandle;
    }
    else
    {
        EngpUpdateMonitorDevices(pGraphicsDevice);
        if (!EngpReferenceMonitorDevice(pGraphicsDevice, iDevNum, &Monitor))
        {
            TRACE("No monitor #%u for '%wZ'\n", iDevNum + 1, pustrDevice);
            return STATUS_UNSUCCESSFUL;
        }
        pdo = Monitor.pdo;
    }


    /* Open the device map registry key */
    Status = RegOpenKey(KEY_VIDEO, &hkey);
    if (!NT_SUCCESS(Status))
    {
        /* No device found */
        ERR("Could not open reg key\n");
        if (Monitor.pdo)
            ObDereferenceObject(Monitor.pdo);
        return STATUS_UNSUCCESSFUL;
    }

    /* Query the registry path */
    cbSize = sizeof(pdispdev->DeviceKey);
    RegQueryValue(hkey,
                  pGraphicsDevice->szNtDeviceName,
                  REG_SZ,
                  pdispdev->DeviceKey,
                  &cbSize);

    /* Close registry key */
    ZwClose(hkey);

    /* Copy device name, device string and StateFlags */
    if (!pustrDevice)
    {
        RtlStringCbCopyW(pdispdev->DeviceName, sizeof(pdispdev->DeviceName), pGraphicsDevice->szWinDeviceName);
        RtlStringCbCopyW(pdispdev->DeviceString, sizeof(pdispdev->DeviceString), pGraphicsDevice->pwszDescription);
        pdispdev->StateFlags = pGraphicsDevice->StateFlags;
        if (pRemoteDevice)
            pdispdev->StateFlags |= DISPLAY_DEVICE_REMOTE;
    }
    else
    {
        _swprintf(pdispdev->DeviceName, L"%ws\\Monitor%u", pGraphicsDevice->szWinDeviceName, iDevNum);
        if (pdo)
        {
            Status = IoGetDeviceProperty(pdo,
                                         DevicePropertyDeviceDescription,
                                         sizeof(pdispdev->DeviceString),
                                         pdispdev->DeviceString,
                                         &dwLength);
            if (!NT_SUCCESS(Status))
                pdispdev->DeviceString[0] = UNICODE_NULL;
            UserMonitorDeviceKey(pdo, pdispdev->DeviceKey, ARRAYSIZE(pdispdev->DeviceKey));
        }
        pdispdev->StateFlags = Monitor.flag;
    }
    pdispdev->DeviceID[0] = UNICODE_NULL;

    /* Fill in DeviceID */
    if (pdo != NULL && pustrDevice && (dwFlags & EDD_GET_DEVICE_INTERFACE_NAME))
    {
        UserMonitorInterfaceName(pdo, pdispdev->DeviceID, ARRAYSIZE(pdispdev->DeviceID));
    }
    else if (pdo != NULL && (pustrDevice || !(dwFlags & EDD_GET_DEVICE_INTERFACE_NAME)))
    {
        Status = IoGetDeviceProperty(pdo,
                                     DevicePropertyHardwareID,
                                     0,
                                     NULL,
                                     &dwLength);

        if (Status == STATUS_BUFFER_TOO_SMALL)
        {
            pHardwareId = ExAllocatePoolWithTag(PagedPool,
                                                dwLength,
                                                USERTAG_DISPLAYINFO);
            if (!pHardwareId)
            {
                EngSetLastError(ERROR_NOT_ENOUGH_MEMORY);
                if (Monitor.pdo)
                    ObDereferenceObject(Monitor.pdo);
                return STATUS_INSUFFICIENT_RESOURCES;
            }

            Status = IoGetDeviceProperty(pdo,
                                         DevicePropertyHardwareID,
                                         dwLength,
                                         pHardwareId,
                                         &dwLength);

            if (!NT_SUCCESS(Status))
            {
                ERR("IoGetDeviceProperty() failed with status 0x%08lx\n", Status);
            }
            else
            {
                /* For video adapters it should be the first Hardware ID
                 * which usually is the longest one and unique enough */
                RtlStringCbCopyW(pdispdev->DeviceID, sizeof(pdispdev->DeviceID), pHardwareId);

                if (pustrDevice)
                {
                    /* For monitors it should be the first Hardware ID,
                     * which we already have obtained above,
                     * concatenated with the unique driver registry key */

                    RtlStringCbCatW(pdispdev->DeviceID, sizeof(pdispdev->DeviceID), L"\\");

                    dwLength = wcslen(pdispdev->DeviceID) + 1;
                    Status = IoGetDeviceProperty(pdo,
                                                 DevicePropertyDriverKeyName,
                                                 (ARRAYSIZE(pdispdev->DeviceID) - dwLength) * sizeof(WCHAR),
                                                 pdispdev->DeviceID + dwLength - 1,
                                                 &dwLength);
                }

                TRACE("Hardware ID: %ls\n", pdispdev->DeviceID);
            }

            ExFreePoolWithTag(pHardwareId, USERTAG_DISPLAYINFO);
        }
        else
        {
            ERR("IoGetDeviceProperty() failed with status 0x%08lx\n", Status);
        }
    }

    if (Monitor.pdo)
        ObDereferenceObject(Monitor.pdo);
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
NtUserEnumDisplayDevices(
    PUNICODE_STRING pustrDevice,
    DWORD iDevNum,
    PDISPLAY_DEVICEW pDisplayDevice,
    DWORD dwFlags)
{
    UNICODE_STRING ustrDevice;
    UNICODE_STRING ustrCaptured;
    WCHAR awcDevice[CCHDEVICENAME];
    DISPLAY_DEVICEW dispdev;
    DWORD cbOut;
    NTSTATUS Status;

    TRACE("Enter NtUserEnumDisplayDevices(%wZ, %lu)\n",
          pustrDevice, iDevNum);

    RtlZeroMemory(&dispdev, sizeof(dispdev));
    dispdev.cb = sizeof(dispdev);

    if (pustrDevice)
    {
        /* Initialize destination string */
        RtlInitEmptyUnicodeString(&ustrDevice, awcDevice, sizeof(awcDevice));

        _SEH2_TRY
        {
            /* Probe the UNICODE_STRING and the buffer */
            ProbeForRead(pustrDevice, sizeof(UNICODE_STRING), 1);
            ustrCaptured = *pustrDevice;
            ProbeForRead(ustrCaptured.Buffer, ustrCaptured.Length, 1);

            /* Copy the string */
            RtlCopyUnicodeString(&ustrDevice, &ustrCaptured);
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            _SEH2_YIELD(return _SEH2_GetExceptionCode());
        }
        _SEH2_END

        if (ustrDevice.Length > 0)
            pustrDevice = &ustrDevice;
        else
            pustrDevice = NULL;
   }

    /* Acquire global USER lock */
    UserEnterShared();

    /* Call the internal function */
    Status = UserEnumDisplayDevices(pustrDevice, iDevNum, &dispdev, dwFlags);

    /* Release lock */
    UserLeave();

    /* On success copy data to caller */
    if (NT_SUCCESS(Status))
    {
        /* Enter SEH */
        _SEH2_TRY
        {
            /* First probe the cb field */
            ProbeForWrite(&pDisplayDevice->cb, sizeof(DWORD), 1);

            /* Check the buffer size */
            cbOut = ReadULongNoFence(&pDisplayDevice->cb);
            cbOut = min(cbOut, sizeof(dispdev));
            if (cbOut)
            {
                /* Probe the output buffer */
                ProbeForWrite(pDisplayDevice, cbOut, 1);

                /* Copy as much as the given buffer allows */
                RtlCopyMemory(pDisplayDevice, &dispdev, cbOut);
            }
            else
            {
                Status = STATUS_UNSUCCESSFUL;
            }
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            Status = STATUS_UNSUCCESSFUL;
        }
        _SEH2_END
    }

    TRACE("Leave NtUserEnumDisplayDevices, Status = 0x%lx\n", Status);
    return Status;
}

/* Without a name the settings are those of the main display, not of the PDEV that spans all of them */
static PPDEVOBJ
UserGetDisplaySettingsPDEV(
    _In_opt_ PUNICODE_STRING pustrDevice)
{
    PPDEVOBJ ppdev;

    if (pustrDevice != NULL || gpmdev == NULL || gpmdev->cDev < 2)
        return EngpGetPDEV(pustrDevice);
    ppdev = MultiPrimaryDisplay(gpmdev);
    ASSERT(ppdev != NULL && ppdev->pGraphicsDevice != NULL);
    PDEVOBJ_vReference(ppdev);
    return ppdev;
}

NTSTATUS
NTAPI
UserEnumCurrentDisplaySettings(
    PUNICODE_STRING pustrDevice,
    PDEVMODEW *ppdm,
    PPOINTL pptlPosition)
{
    PGRAPHICS_DEVICE pRemoteDevice;
    PPDEVOBJ ppdev;
    PMONITOR pMonitor;
    PDEVMODEW pdmCurrent;
    SIZE_T cjMode;

    pRemoteDevice = UserGetRemoteDisplayDevice();
    if (pRemoteDevice && pustrDevice && EngpFindGraphicsDevice(pustrDevice, 0) != pRemoteDevice)
        return STATUS_INVALID_PARAMETER_1;

    /* Get the PDEV for the device */
    ppdev = UserGetDisplaySettingsPDEV(pustrDevice);
    if (!ppdev)
    {
        /* No device found */
        ERR("No PDEV found!\n");
        return STATUS_INVALID_PARAMETER_1;
    }

    *ppdm = NULL;
    EngAcquireSemaphore(ppdev->hsemDevLock);
    pdmCurrent = ppdev->pdmwDev;
    if (pdmCurrent)
    {
        cjMode = (SIZE_T)pdmCurrent->dmSize + pdmCurrent->dmDriverExtra;
        *ppdm = ExAllocatePoolWithTag(PagedPool, cjMode, GDITAG_DEVMODE);
        if (*ppdm)
            RtlCopyMemory(*ppdm, pdmCurrent, cjMode);
    }
    EngReleaseSemaphore(ppdev->hsemDevLock);
    if (!*ppdm)
    {
        PDEVOBJ_vRelease(ppdev);
        return STATUS_INSUFFICIENT_RESOURCES;
    }

    pptlPosition->x = pptlPosition->y = 0;
    pMonitor = UserGetMonitorFromHDev((HDEV)ppdev);
    if (pMonitor)
    {
        pptlPosition->x = pMonitor->rcMonitor.left;
        pptlPosition->y = pMonitor->rcMonitor.top;
    }
    PDEVOBJ_vRelease(ppdev);

    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
UserEnumDisplaySettings(
   PUNICODE_STRING pustrDevice,
   DWORD iModeNum,
   LPDEVMODEW *ppdm,
   DWORD dwFlags)
{
    PGRAPHICS_DEVICE pGraphicsDevice;
    PPDEVOBJ ppdev;
    DWORD dmOrientation = DMDO_DEFAULT;

    TRACE("Enter UserEnumDisplaySettings('%wZ', %lu)\n",
          pustrDevice, iModeNum);

    /* Ask GDI for the GRAPHICS_DEVICE */
    pGraphicsDevice = UserFindDisplaySettingsDevice(pustrDevice);
    if (!pGraphicsDevice || (UserGetRemoteDisplayDevice() && pGraphicsDevice != UserGetRemoteDisplayDevice()))
    {
        /* No device found */
        ERR("No device found!\n");
        return STATUS_INVALID_PARAMETER_1;
    }

    ppdev = UserGetDisplaySettingsPDEV(pustrDevice);
    if (ppdev)
    {
        /* let's politely ask the driver for an updated mode list,
           just in case there's something new in there (vbox) */

        if (iModeNum == 0)
            PDEVOBJ_vRefreshModeList(ppdev);
        if (ppdev->pdmwDev != NULL && (ppdev->pdmwDev->dmFields & DM_DISPLAYORIENTATION))
            dmOrientation = ppdev->pdmwDev->dmDisplayOrientation;
        PDEVOBJ_vRelease(ppdev);
    }
    else if (!EngpBuildDetachedModeList(pGraphicsDevice, iModeNum == 0))
    {
        /* A display device that is not attached to the desktop still lists the modes of its output, beside those in use now */
        return STATUS_INVALID_PARAMETER_2;
    }

    /* FIXME: Consider EDS_RAWMODE */
    return EngpCaptureListedMode(pGraphicsDevice, iModeNum, (dwFlags & EDS_ROTATEDMODE) != 0, dmOrientation, ppdm);
}

NTSTATUS
NTAPI
UserOpenDisplaySettingsKey(
    OUT PHKEY phkey,
    IN PUNICODE_STRING pustrDevice,
    IN BOOL bGlobal)
{
    HKEY hkey, hkeyMap;
    PGRAPHICS_DEVICE pGraphicsDevice;
    WCHAR szDeviceKey[128];
    ULONG cbSize;
    UNICODE_STRING ustrKeyName;
    OBJECT_ATTRIBUTES ObjectAttributes;
    NTSTATUS Status;

    if (!pustrDevice)
        EngpUpdateGraphicsDeviceList();

    pGraphicsDevice = UserFindDisplaySettingsDevice(pustrDevice);
    if (!pGraphicsDevice)
        return STATUS_UNSUCCESSFUL;

    if (bGlobal)
    {
        // FIXME: Need to fix the registry key somehow
    }

    Status = RegOpenKey(KEY_VIDEO, &hkeyMap);
    if (!NT_SUCCESS(Status))
        return Status;

    RtlZeroMemory(szDeviceKey, sizeof(szDeviceKey));
    cbSize = sizeof(szDeviceKey) - sizeof(WCHAR);
    Status = RegQueryValue(hkeyMap, pGraphicsDevice->szNtDeviceName, REG_SZ, szDeviceKey, &cbSize);
    ZwClose(hkeyMap);
    if (!NT_SUCCESS(Status))
        return Status;

    /* Open the registry key */
    RtlInitUnicodeString(&ustrKeyName, szDeviceKey);
    InitializeObjectAttributes(&ObjectAttributes,
                               &ustrKeyName,
                               OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE,
                               NULL,
                               NULL);
    Status = ZwOpenKey((PHANDLE)&hkey, KEY_READ | KEY_SET_VALUE, &ObjectAttributes);
    if (!NT_SUCCESS(Status))
        return Status;

    *phkey = hkey;

    return Status;
}

NTSTATUS
NTAPI
UserEnumRegistryDisplaySettings(
    IN PUNICODE_STRING pustrDevice,
    OUT LPDEVMODEW pdm)
{
    HKEY hkey;
    NTSTATUS Status = UserOpenDisplaySettingsKey(&hkey, pustrDevice, 0);
    if(NT_SUCCESS(Status))
    {
        RegReadDisplaySettings(hkey, pdm);
        ZwClose(hkey);
        return STATUS_SUCCESS;
    }
    return Status;
}

NTSTATUS
APIENTRY
NtUserEnumDisplaySettings(
    IN PUNICODE_STRING pustrDevice,
    IN DWORD iModeNum,
    OUT LPDEVMODEW lpDevMode,
    IN DWORD dwFlags)
{
    UNICODE_STRING ustrDeviceUser;
    UNICODE_STRING ustrDevice;
    WCHAR awcDevice[CCHDEVICENAME];
    NTSTATUS Status;
    ULONG cbSize = 0, cbExtra = 0;
    DEVMODEW dmReg, *pdm;
    PDEVMODEW pdmCaptured = NULL;
    POINTL ptlPosition;
    BOOL bCurrent = FALSE;

    TRACE("Enter NtUserEnumDisplaySettings(%wZ, %lu, %p, 0x%lx)\n",
          pustrDevice, iModeNum, lpDevMode, dwFlags);

    _SEH2_TRY
    {
        ProbeForRead(lpDevMode, sizeof(DEVMODEW), sizeof(UCHAR));

        cbSize = lpDevMode->dmSize;
        cbExtra = lpDevMode->dmDriverExtra;

        ProbeForWrite(lpDevMode, cbSize + cbExtra, sizeof(UCHAR));
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        _SEH2_YIELD(return _SEH2_GetExceptionCode());
    }
    _SEH2_END;

    if (cbSize != sizeof(DEVMODEW))
    {
        return STATUS_BUFFER_TOO_SMALL;
    }

    if (pustrDevice)
    {
        /* Initialize destination string */
        RtlInitEmptyUnicodeString(&ustrDevice, awcDevice, sizeof(awcDevice));

        _SEH2_TRY
        {
            /* Probe the UNICODE_STRING and the buffer */
            ustrDeviceUser = ProbeForReadUnicodeString(pustrDevice);

            if (!ustrDeviceUser.Length || !ustrDeviceUser.Buffer)
                ExRaiseStatus(STATUS_NO_MEMORY);

            ProbeForRead(ustrDeviceUser.Buffer,
                         ustrDeviceUser.Length,
                         sizeof(UCHAR));

            /* Copy the string */
            RtlCopyUnicodeString(&ustrDevice, &ustrDeviceUser);
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            _SEH2_YIELD(return STATUS_INVALID_PARAMETER_1);
        }
        _SEH2_END;

        pustrDevice = &ustrDevice;
    }

    /* Acquire global USER lock */
    UserEnterShared();

    if (iModeNum == ENUM_REGISTRY_SETTINGS)
    {
        /* Get the registry settings */
        Status = UserEnumRegistryDisplaySettings(pustrDevice, &dmReg);
        pdm = &dmReg;
        pdm->dmSize = sizeof(DEVMODEW);
    }
    else if (iModeNum == ENUM_CURRENT_SETTINGS || iModeNum == (DWORD)-3)
    {
        /* Get the current settings */
        Status = UserEnumCurrentDisplaySettings(pustrDevice, &pdmCaptured, &ptlPosition);
        pdm = pdmCaptured;
        bCurrent = TRUE;
    }
    else
    {
        /* Get specified settings */
        Status = UserEnumDisplaySettings(pustrDevice, iModeNum, &pdmCaptured, dwFlags);
        pdm = pdmCaptured;
    }

    /* Release lock */
    UserLeave();

    /* Did we succeed? */
    if (NT_SUCCESS(Status))
    {
        /* Copy some information back */
        _SEH2_TRY
        {
            /* Output what we got */
            RtlCopyMemory(lpDevMode, pdm, min(cbSize, pdm->dmSize));

            if (bCurrent)
            {
                lpDevMode->dmFields |= DM_POSITION | DM_DISPLAYORIENTATION;
                lpDevMode->dmPosition = ptlPosition;
                if (!(pdm->dmFields & DM_DISPLAYORIENTATION))
                    lpDevMode->dmDisplayOrientation = DMDO_DEFAULT;
            }
            else
            {
                lpDevMode->dmFields |= DM_DISPLAYORIENTATION;
            }

            /* Output private/extra driver data */
            if (cbExtra > 0 && pdm->dmDriverExtra > 0)
            {
                RtlCopyMemory((PCHAR)lpDevMode + cbSize,
                              (PCHAR)pdm + pdm->dmSize,
                              min(cbExtra, pdm->dmDriverExtra));
            }
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            Status = _SEH2_GetExceptionCode();
        }
        _SEH2_END;
    }

    if (pdmCaptured)
        ExFreePoolWithTag(pdmCaptured, GDITAG_DEVMODE);

    return Status;
}

VOID
UserUpdateFullscreen(
    DWORD flags)
{
    if (flags & CDS_FULLSCREEN)
        gpFullscreen = gptiCurrent->ppi;
    else
        gpFullscreen = NULL;
}

static VOID
UserModeRect(
    _In_ const DEVMODEW *pdm,
    _Out_ PRECTL prcl)
{
    prcl->left = pdm->dmPosition.x;
    prcl->top = pdm->dmPosition.y;
    prcl->right = prcl->left + (LONG)pdm->dmPelsWidth;
    prcl->bottom = prcl->top + (LONG)pdm->dmPelsHeight;
}

/* The settings of a display that is saved as on, if they have a place */
static BOOL
UserSavedDisplayMode(
    _In_ PGRAPHICS_DEVICE pGraphicsDevice,
    _Out_ PDEVMODEW pdm)
{
    UNICODE_STRING ustrName;

    RtlInitUnicodeString(&ustrName, pGraphicsDevice->szWinDeviceName);
    return EngpHasSavedDisplayAttach(pGraphicsDevice) && !EngpIsSavedOffDesktop(pGraphicsDevice) &&
           NT_SUCCESS(UserEnumRegistryDisplaySettings(&ustrName, pdm)) && (pdm->dmFields & DM_POSITION);
}

/* A display was saved at a place where one is saved whose monitor is away. That one comes back to the right of all others,
 * unless both were saved at one place before: they are duplicates */
static VOID
UserStoreAwayDisplaysApart(
    _In_ PGRAPHICS_DEVICE pgdSaved,
    _In_ const DEVMODEW *pdm,
    _In_opt_ const DEVMODEW *pdmOld)
{
    PGRAPHICS_DEVICE pGraphicsDevice;
    RECTL rclNew, rclOther;
    UNICODE_STRING ustrName;
    ULONG iDevNum, iPass;
    DEVMODEW dm;
    HKEY hkey;
    LONG lRight;

    if (gpmdev == NULL)
        return;
    UserModeRect(pdm, &rclNew);
    lRight = rclNew.right;
    for (iDevNum = 0; iDevNum < gpmdev->cDev; iDevNum++)
    {
        MultiDisplayRect(gpmdev->dev[iDevNum].ppdev, &rclOther);
        lRight = max(lRight, rclOther.right);
    }
    /* The first pass finds the right edge of all saved places */
    for (iPass = 0; iPass < 2; iPass++)
    {
        for (iDevNum = 0; (pGraphicsDevice = EngpFindGraphicsDevice(NULL, iDevNum)) != NULL; iDevNum++)
        {
            /* A removed device can still be listed beside the one that came back with its settings */
            if (wcscmp(pGraphicsDevice->szNtDeviceName, pgdSaved->szNtDeviceName) == 0 ||
                (pGraphicsDevice->StateFlags & DISPLAY_DEVICE_MIRRORING_DRIVER) ||
                !UserSavedDisplayMode(pGraphicsDevice, &dm))
            {
                continue;
            }
            UserModeRect(&dm, &rclOther);
            if (iPass == 0)
            {
                lRight = max(lRight, rclOther.right);
                continue;
            }
            RtlInitUnicodeString(&ustrName, pGraphicsDevice->szWinDeviceName);
            if ((pGraphicsDevice->StateFlags & DISPLAY_DEVICE_ATTACHED_TO_DESKTOP) || !EngpDisplayLostMonitor(pGraphicsDevice, NULL) ||
                rclOther.left != rclNew.left || rclOther.top != rclNew.top ||
                (pdmOld != NULL && pdmOld->dmPosition.x == dm.dmPosition.x && pdmOld->dmPosition.y == dm.dmPosition.y) ||
                !NT_SUCCESS(UserOpenDisplaySettingsKey(&hkey, &ustrName, 0)))
            {
                continue;
            }
            RegWriteDWORD(hkey, L"Attach.RelativeX", (DWORD)lRight);
            RegWriteDWORD(hkey, L"Attach.RelativeY", 0);
            ZwClose(hkey);
        }
    }
}

static LONG
UserStoreDisplayTopology(
    _In_ PUNICODE_STRING pustrDevice,
    _In_opt_ PDEVMODEW pdm,
    _In_ BOOL bAttached,
    _In_ DWORD flags)
{
    PGRAPHICS_DEVICE pGraphicsDevice = EngpFindGraphicsDevice(pustrDevice, 0);
    DEVMODEW dmOld;
    HKEY hkey;
    const BOOL bPlace = pdm != NULL && bAttached && pGraphicsDevice != NULL;
    const BOOL bOld = bPlace && UserSavedDisplayMode(pGraphicsDevice, &dmOld);

    if (!NT_SUCCESS(UserOpenDisplaySettingsKey(&hkey, pustrDevice, flags & CDS_GLOBAL)))
        return DISP_CHANGE_NOTUPDATED;
    if (pdm != NULL)
        RegWriteDisplaySettings(hkey, pdm);
    RegWriteDWORD(hkey, L"Attach.ToDesktop", bAttached ? 1 : 0);
    ZwClose(hkey);
    if (bPlace)
        UserStoreAwayDisplaysApart(pGraphicsDevice, pdm, bOld ? &dmOld : NULL);
    return DISP_CHANGE_SUCCESSFUL;
}

/* Whether a display's stored attachment differs from the desktop's displays */
static BOOL
UserDisplayTopologyChanged(VOID)
{
    UNICODE_STRING ustrName;
    PGRAPHICS_DEVICE pGraphicsDevice;
    PPDEVOBJ ppdev;
    ULONG iDevNum;
    BOOL bChanged = FALSE;

    for (iDevNum = 0; !bChanged && (pGraphicsDevice = EngpFindGraphicsDevice(NULL, iDevNum)) != NULL; iDevNum++)
    {
        RtlInitUnicodeString(&ustrName, pGraphicsDevice->szWinDeviceName);
        ppdev = EngpGetPDEV(&ustrName);
        bChanged = (ppdev != NULL) != EngpIsDisplayAttached(pGraphicsDevice);
        if (ppdev != NULL)
            PDEVOBJ_vRelease(ppdev);
    }
    return bChanged;
}

static VOID
UserDisplayChangeDone(
    _In_opt_ PGRAPHICS_DEVICE pgdMain);

static BOOL
UserSwitchMultiDisplayMode(
    _In_ ULONG cDisplays,
    _In_reads_(cDisplays) PPDEVOBJ *appdev,
    _In_reads_(cDisplays) PDEVMODEW *apdm,
    _In_opt_ PGRAPHICS_DEVICE pgdMain);

static BOOL
UserDuplicatesDesktop(
    _In_ PGRAPHICS_DEVICE pGraphicsDevice,
    _In_ const DEVMODEW *pdm,
    _In_opt_ PPDEVOBJ ppdevLeaving);

static BOOL
UserCaptureOwnMode(
    _In_ PGRAPHICS_DEVICE pGraphicsDevice,
    _In_ const DEVMODEW *pdm,
    _Out_ PDEVMODEW *ppdm);

static BOOL
UserDetachDisplaysRearranged(
    _In_opt_ PPDEVOBJ ppdevLeaving);

static VOID
UserNotifyDisplayChange(
    _In_ WORD OrigBC,
    _In_ DWORD flags);

static VOID
UserUpdateColorDepth(
    _In_ PPDEVOBJ ppdev);

#define DISPLAY_UPDATE_EVENT 1
#define DISPLAY_UPDATE_JOIN 2

#define MONITOR_EVENT_NEW 1
#define MONITOR_EVENT_TRIED 2

static volatile LONG gUserDisplayConfigurationPending;
static volatile LONG gDisplayJoinEvents;
/* A display could not go to its place, so nobody arranged the layout that the desktop has */
static BOOL gbDisplayMoveFailed;
/* The thread that lets displays join the desktop, which it does without giving up the user lock; the driver announces
 * the sources it switches on that thread */
static PKTHREAD volatile gpDisplayJoinThread;

static VOID
UserBeginDisplayJoin(
    _In_ DWORD flags);

static VOID
UserEndDisplayJoin(VOID);

static BOOL
UserIsExternalDisplay(
    _In_ PGRAPHICS_DEVICE pGraphicsDevice,
    _In_ PPDEVOBJ ppdev);

static PDEVMODEW
UserSelectExternalDisplayMode(
    _In_ PGRAPHICS_DEVICE pGraphicsDevice,
    _In_ PPDEVOBJ ppdev);

/* What EngDeviceIoControl returns for a request that the driver does not have */
static BOOL
UserIsUnknownRequest(
    _In_ DWORD dwError)
{
    return dwError == ERROR_INVALID_FUNCTION || dwError == (DWORD)STATUS_NOT_SUPPORTED || dwError == (DWORD)STATUS_INVALID_DEVICE_REQUEST;
}

/* An answer of the driver replaces what the session remembers, as the session before this one may have switched the source */
static DWORD
UserQuerySourceOnDesktop(
    _In_ PGRAPHICS_DEVICE pGraphicsDevice)
{
    ULONG ulOnDesktop = 0, cbReturned = 0;
    DWORD dwError;

    if (pGraphicsDevice->DeviceObject == NULL)
        return ERROR_INVALID_FUNCTION;
    dwError = EngDeviceIoControl(pGraphicsDevice->DeviceObject, IOCTL_VIDEO_DXGK_QUERY_SOURCE_ON_DESKTOP, NULL, 0,
                                 &ulOnDesktop, sizeof(ulOnDesktop), &cbReturned);
    if (dwError != ERROR_SUCCESS)
        return dwError;
    if (cbReturned != sizeof(ulOnDesktop))
        return ERROR_GEN_FAILURE;
    pGraphicsDevice->bSourceOff = ulOnDesktop == 0;
    return ERROR_SUCCESS;
}

/* Returns FALSE when the source may not be as requested. A source goes on only when it is known how to put it back, and the
 * end of a join tries again to switch off one that did not go off. */
BOOL
UserSetDisplayOnDesktop(
    _In_ PGRAPHICS_DEVICE pGraphicsDevice,
    _In_ BOOL bOnDesktop)
{
    ULONG ulOnDesktop = bOnDesktop ? 1 : 0, cbReturned = 0;
    DWORD dwError;

    pGraphicsDevice->bMonitorSeen = !EngpDisplayLostMonitor(pGraphicsDevice, NULL);
    if (bOnDesktop && !pGraphicsDevice->bSourceOnToJoin)
    {
        if (!pGraphicsDevice->bSourceLeftOn)
        {
            dwError = UserQuerySourceOnDesktop(pGraphicsDevice);
            if (dwError != ERROR_SUCCESS && !UserIsUnknownRequest(dwError))
                return FALSE;
        }
        /* The displays of the first desktop join without the state of a join */
        pGraphicsDevice->bSourceOnToJoin = (pGraphicsDevice->bSourceOff || pGraphicsDevice->bSourceLeftOn) &&
                                           (gpDisplayJoinThread == KeGetCurrentThread() || gpmdev == NULL);
        pGraphicsDevice->bSourceLeftOn = FALSE;
    }
    dwError = pGraphicsDevice->DeviceObject == NULL ? ERROR_INVALID_FUNCTION :
              EngDeviceIoControl(pGraphicsDevice->DeviceObject, IOCTL_VIDEO_DXGK_SET_SOURCE_ON_DESKTOP, &ulOnDesktop,
                                 sizeof(ulOnDesktop), NULL, 0, &cbReturned);
    if (!bOnDesktop)
    {
        pGraphicsDevice->bSourceOnToJoin = FALSE;
        pGraphicsDevice->bSourceLeftOn = dwError != ERROR_SUCCESS && !UserIsUnknownRequest(dwError);
    }
    if (dwError == ERROR_SUCCESS)
    {
        pGraphicsDevice->bSourceOff = !bOnDesktop;
        return TRUE;
    }
    if (UserIsUnknownRequest(dwError))
    {
        pGraphicsDevice->bSourceOff = FALSE;
        return TRUE;
    }
    /* A driver can switch the source and fail after that */
    if (UserQuerySourceOnDesktop(pGraphicsDevice) == ERROR_SUCCESS)
        return pGraphicsDevice->bSourceOff == !bOnDesktop;
    pGraphicsDevice->bSourceOff = FALSE;
    return FALSE;
}

/* A window of an unplugged monitor, or a minimized one of a moved monitor, by its restored rectangle relative to that monitor */
typedef struct _USER_DEPARTED_WINDOW
{
    LIST_ENTRY Entry;
    HWND hwnd;
    WCHAR szWinDeviceName[CCHDEVICENAME / 2];
    RECTL rclNormal;
} USER_DEPARTED_WINDOW, *PUSER_DEPARTED_WINDOW;

static LIST_ENTRY gleDepartedWindows = { &gleDepartedWindows, &gleDepartedWindows };

VOID
UserForgetDepartedWindow(
    _In_ HWND hwnd)
{
    PUSER_DEPARTED_WINDOW pDeparted;
    PLIST_ENTRY ple, pleNext;

    ASSERT(UserIsEnteredExclusive());
    for (ple = gleDepartedWindows.Flink; ple != &gleDepartedWindows; ple = pleNext)
    {
        pleNext = ple->Flink;
        pDeparted = CONTAINING_RECORD(ple, USER_DEPARTED_WINDOW, Entry);
        if (pDeparted->hwnd != hwnd)
            continue;
        RemoveEntryList(ple);
        ExFreePoolWithTag(pDeparted, USERTAG_WINDOWLIST);
    }
}

static PMONITOR
UserMonitorOfDeviceName(
    _In_ PCWSTR pwszWinDeviceName)
{
    ULONG i;

    ASSERT(gpmdev != NULL);
    for (i = 0; i < gpmdev->cDev; i++)
    {
        if (gpmdev->dev[i].ppdev->pGraphicsDevice != NULL &&
            wcscmp(gpmdev->dev[i].ppdev->pGraphicsDevice->szWinDeviceName, pwszWinDeviceName) == 0)
        {
            return UserGetMonitorFromHDev((HDEV)gpmdev->dev[i].ppdev);
        }
    }
    return NULL;
}

/* Windows 11 reports the old normal position of a minimized window until it is restored on the monitor that moved */
BOOL
UserGetDepartedRect(
    _In_ PWND pWnd,
    _Out_ PRECTL prcl)
{
    PUSER_DEPARTED_WINDOW pDeparted;
    PMONITOR pMonitor;
    PLIST_ENTRY ple;

    ASSERT(pWnd != NULL);
    ASSERT(UserIsEntered());
    if (!(pWnd->style & WS_MINIMIZE))
        return FALSE;
    for (ple = gleDepartedWindows.Flink; ple != &gleDepartedWindows; ple = ple->Flink)
    {
        pDeparted = CONTAINING_RECORD(ple, USER_DEPARTED_WINDOW, Entry);
        if (pDeparted->hwnd != UserHMGetHandle(pWnd) ||
            (pMonitor = UserMonitorOfDeviceName(pDeparted->szWinDeviceName)) == NULL)
        {
            continue;
        }
        *prcl = pDeparted->rclNormal;
        RECTL_vOffsetRect(prcl, pMonitor->rcMonitor.left, pMonitor->rcMonitor.top);
        return TRUE;
    }
    return FALSE;
}

/* Windows 11 keeps a minimized window on its monitor that moved when it is given a position on no monitor */
VOID
UserPlaceDepartedWindow(
    _In_ PWND pWnd,
    _Inout_ PRECTL prcl)
{
    PMONITOR pMonitor, pNearest;
    RECTL rclDeparted;

    ASSERT(prcl != NULL);
    if (!UserGetDepartedRect(pWnd, &rclDeparted) || UserMonitorFromRect(prcl, MONITOR_DEFAULTTONULL) != NULL)
        return;
    pMonitor = UserMonitorFromRect(&rclDeparted, MONITOR_DEFAULTTONULL);
    pNearest = UserMonitorFromRect(prcl, MONITOR_DEFAULTTONEAREST);
    if (pMonitor == NULL || pNearest == NULL)
        return;
    RECTL_vOffsetRect(prcl, pMonitor->rcMonitor.left - pNearest->rcMonitor.left, pMonitor->rcMonitor.top - pNearest->rcMonitor.top);
    RECTL_vOffsetRect(prcl, min(pMonitor->rcMonitor.right - prcl->right, 0), min(pMonitor->rcMonitor.bottom - prcl->bottom, 0));
    RECTL_vOffsetRect(prcl, max(pMonitor->rcMonitor.left - prcl->left, 0), max(pMonitor->rcMonitor.top - prcl->top, 0));
}

static VOID
UserRememberDepartedRect(
    _In_ PWND pWnd,
    _In_ PGRAPHICS_DEVICE pGraphicsDevice,
    _In_ const RECTL *prclNormal,
    _In_ POINTL ptOrigin)
{
    PUSER_DEPARTED_WINDOW pDeparted;

    ASSERT(UserIsEnteredExclusive());
    ASSERT(pGraphicsDevice != NULL);
    pDeparted = ExAllocatePoolWithTag(PagedPool, sizeof(*pDeparted), USERTAG_WINDOWLIST);
    if (pDeparted == NULL)
        return;
    pDeparted->hwnd = UserHMGetHandle(pWnd);
    C_ASSERT(sizeof(pDeparted->szWinDeviceName) == sizeof(pGraphicsDevice->szWinDeviceName));
    RtlCopyMemory(pDeparted->szWinDeviceName, pGraphicsDevice->szWinDeviceName, sizeof(pDeparted->szWinDeviceName));
    pDeparted->rclNormal = *prclNormal;
    RECTL_vOffsetRect(&pDeparted->rclNormal, -ptOrigin.x, -ptOrigin.y);
    InsertTailList(&gleDepartedWindows, &pDeparted->Entry);
}

/* The top-level windows of the input desktop that are mostly on a monitor */
static HWND *
UserListWindowsOnMonitor(
    _In_opt_ PMONITOR pMonitor)
{
    PWND pwndDesktop = UserGetInputDesktopWindow(), pwnd;
    HWND *phwnd;
    RECTL rcl;
    ULONG i, cKept = 0;

    if (pMonitor == NULL || pwndDesktop == NULL || (phwnd = IntWinListChildren(pwndDesktop)) == NULL)
        return NULL;
    for (i = 0; phwnd[i]; i++)
    {
        pwnd = UserGetWindowObject(phwnd[i]);
        if (pwnd != NULL && !(pwnd->style & WS_CHILD) && (!(pwnd->style & WS_MINIMIZE) || pwnd->InternalPosInitialized) &&
            UserMonitorFromRect(UserGetDepartedRect(pwnd, &rcl) ? &rcl
                                : (pwnd->style & WS_MINIMIZE) ? &pwnd->InternalPos.NormalRect : &pwnd->rcWindow,
                                MONITOR_DEFAULTTONULL) == pMonitor)
        {
            phwnd[cKept++] = phwnd[i];
        }
    }
    phwnd[cKept] = NULL;
    return phwnd;
}

static VOID
UserMoveWindowsOntoMonitors(
    _In_opt_ HWND *phwnd)
{
    ULONG i;

    if (phwnd == NULL)
        return;
    for (i = 0; phwnd[i]; i++)
    {
        if (UserGetWindowObject(phwnd[i]) != NULL)
            co_IntSendMessageNoWait(phwnd[i], WM_ASYNC_UPDATEMAXIMIZED, TRUE, 0);
    }
    ExFreePoolWithTag(phwnd, USERTAG_WINDOWLIST);
}

typedef struct _USER_WINDOW_MONITOR
{
    HWND hwnd;
    PGRAPHICS_DEVICE pGraphicsDevice;
    POINTL ptOrigin;
} USER_WINDOW_MONITOR, *PUSER_WINDOW_MONITOR;

/* Windows follow their displays once, from the layout before a change of several displays to the one after it */
typedef enum _USER_DISPLAY_BATCH
{
    DisplayBatchNone,
    DisplayBatchOpen,
    DisplayBatchChanged
} USER_DISPLAY_BATCH;

static USER_DISPLAY_BATCH gDisplayBatch = DisplayBatchNone;

/* The shown top-level windows of the input desktop with the monitor that holds them, a minimized one by its restore rectangle */
static PUSER_WINDOW_MONITOR
UserListWindowMonitors(VOID)
{
    PWND pwndDesktop = UserGetInputDesktopWindow(), pwnd;
    PUSER_WINDOW_MONITOR pList;
    PMONITOR pMonitor;
    HWND *phwnd;
    RECTL rcl;
    ULONG i, cWindows, cKept = 0;

    if (pwndDesktop == NULL || (phwnd = IntWinListChildren(pwndDesktop)) == NULL)
        return NULL;
    for (cWindows = 0; phwnd[cWindows]; cWindows++);
    pList = ExAllocatePoolWithTag(PagedPool, (cWindows + 1) * sizeof(*pList), USERTAG_WINDOWLIST);
    for (i = 0; pList != NULL && i < cWindows; i++)
    {
        pwnd = UserGetWindowObject(phwnd[i]);
        if (pwnd == NULL || (pwnd->style & (WS_CHILD | WS_VISIBLE)) != WS_VISIBLE)
            continue;
        pMonitor = UserMonitorFromRect(UserGetDepartedRect(pwnd, &rcl) ? &rcl
                                       : (pwnd->style & WS_MINIMIZE) && pwnd->InternalPosInitialized ? &pwnd->InternalPos.NormalRect
                                                                                                     : &pwnd->rcWindow,
                                       MONITOR_DEFAULTTONULL);
        if (pMonitor == NULL)
            continue;
        pList[cKept].hwnd = phwnd[i];
        pList[cKept].pGraphicsDevice = ((PPDEVOBJ)pMonitor->hDev)->pGraphicsDevice;
        pList[cKept].ptOrigin.x = pMonitor->rcMonitor.left;
        pList[cKept].ptOrigin.y = pMonitor->rcMonitor.top;
        cKept++;
    }
    if (pList != NULL)
        pList[cKept].hwnd = NULL;
    ExFreePoolWithTag(phwnd, USERTAG_WINDOWLIST);
    return pList;
}

static PMONITOR
UserMonitorOfDevice(
    _In_opt_ PGRAPHICS_DEVICE pGraphicsDevice)
{
    ULONG i;

    ASSERT(gpmdev != NULL);
    for (i = 0; pGraphicsDevice != NULL && i < gpmdev->cDev; i++)
    {
        if (gpmdev->dev[i].ppdev->pGraphicsDevice == pGraphicsDevice)
            return UserGetMonitorFromHDev((HDEV)gpmdev->dev[i].ppdev);
    }
    return NULL;
}

static VOID
UserMoveWindowsWithMonitors(
    _In_opt_ PUSER_WINDOW_MONITOR pList)
{
    PMONITOR pMonitor;
    PWND pwnd;
    RECTL rcl;
    LONG dx, dy;
    ULONG i;

    if (pList == NULL)
        return;
    for (i = 0; pList[i].hwnd; i++)
    {
        pwnd = UserGetWindowObject(pList[i].hwnd);
        if (pwnd == NULL)
            continue;
        pMonitor = UserMonitorOfDevice(pList[i].pGraphicsDevice);
        dx = pMonitor != NULL ? pMonitor->rcMonitor.left - pList[i].ptOrigin.x : 0;
        dy = pMonitor != NULL ? pMonitor->rcMonitor.top - pList[i].ptOrigin.y : 0;
        if ((dx != 0 || dy != 0) && (pwnd->style & WS_MINIMIZE) && pwnd->InternalPosInitialized)
        {
            if (!UserGetDepartedRect(pwnd, &rcl))
                UserRememberDepartedRect(pwnd, pList[i].pGraphicsDevice, &pwnd->InternalPos.NormalRect, pList[i].ptOrigin);
        }
        else if (dx != 0 || dy != 0)
            co_IntSendMessageNoWait(pList[i].hwnd, WM_ASYNC_FOLLOWMONITOR, (WPARAM)(LONG_PTR)dx, (LPARAM)dy);
        else
            co_IntSendMessageNoWait(pList[i].hwnd, WM_ASYNC_UPDATEMAXIMIZED, TRUE, 0);
    }
    ExFreePoolWithTag(pList, USERTAG_WINDOWLIST);
}

/* The windows of a monitor that was unplugged go back to it when it returns, unless the user moves them before */
static VOID
UserRememberDepartedWindows(
    _In_ PGRAPHICS_DEVICE pGraphicsDevice)
{
    PUSER_WINDOW_MONITOR pList = UserListWindowMonitors();
    PUSER_DEPARTED_WINDOW pDeparted;
    PLIST_ENTRY ple, pleNext;
    PWND pwnd;
    RECTL rcl;
    ULONG i;

    ASSERT(pGraphicsDevice != NULL);
    for (ple = gleDepartedWindows.Flink; ple != &gleDepartedWindows; ple = pleNext)
    {
        pleNext = ple->Flink;
        pDeparted = CONTAINING_RECORD(ple, USER_DEPARTED_WINDOW, Entry);
        pwnd = UserGetWindowObject(pDeparted->hwnd);
        if (pwnd != NULL && ((pwnd->style & WS_MINIMIZE) ||
                             wcscmp(pDeparted->szWinDeviceName, pGraphicsDevice->szWinDeviceName) != 0))
        {
            continue;
        }
        RemoveEntryList(ple);
        ExFreePoolWithTag(pDeparted, USERTAG_WINDOWLIST);
    }
    for (i = 0; pList != NULL && pList[i].hwnd; i++)
    {
        pwnd = UserGetWindowObject(pList[i].hwnd);
        if (pwnd == NULL || pList[i].pGraphicsDevice != pGraphicsDevice || (pwnd->ExStyle & WS_EX_TOOLWINDOW) ||
            pList[i].hwnd == UserGetShellWindow() ||
            ((pwnd->style & (WS_MINIMIZE | WS_MAXIMIZE)) && !pwnd->InternalPosInitialized) ||
            UserGetDepartedRect(pwnd, &rcl))
        {
            continue;
        }
        UserRememberDepartedRect(pwnd, pGraphicsDevice,
                                 (pwnd->style & (WS_MINIMIZE | WS_MAXIMIZE)) ? &pwnd->InternalPos.NormalRect : &pwnd->rcWindow,
                                 pList[i].ptOrigin);
    }
    if (pList != NULL)
        ExFreePoolWithTag(pList, USERTAG_WINDOWLIST);
}

static VOID
UserReturnDepartedWindows(VOID)
{
    PUSER_DEPARTED_WINDOW pDeparted;
    PLIST_ENTRY ple;
    HWND *phwnd;
    PWND pwnd;
    ULONG i, cWindows = 0, cReturned = 0;

    ASSERT(UserIsEnteredExclusive());
    for (ple = gleDepartedWindows.Flink; ple != &gleDepartedWindows; ple = ple->Flink)
        cWindows++;
    if (cWindows == 0 || (phwnd = ExAllocatePoolWithTag(PagedPool, cWindows * sizeof(*phwnd), USERTAG_WINDOWLIST)) == NULL)
        return;
    for (ple = gleDepartedWindows.Flink; ple != &gleDepartedWindows; ple = ple->Flink)
    {
        pDeparted = CONTAINING_RECORD(ple, USER_DEPARTED_WINDOW, Entry);
        pwnd = UserGetWindowObject(pDeparted->hwnd);
        if (pwnd != NULL && !(pwnd->style & WS_MINIMIZE) && UserMonitorOfDeviceName(pDeparted->szWinDeviceName) != NULL)
            phwnd[cReturned++] = pDeparted->hwnd;
    }
    ASSERT(cReturned <= cWindows);
    /* A message to a window of this thread runs at once and takes the window off the list */
    for (i = 0; i < cReturned; i++)
    {
        if (UserGetWindowObject(phwnd[i]) != NULL)
            co_IntSendMessageNoWait(phwnd[i], WM_ASYNC_RETURNTOMONITOR, 0, 0);
    }
    ExFreePoolWithTag(phwnd, USERTAG_WINDOWLIST);
}

BOOL
co_UserReturnWindowToMonitor(
    _In_ PWND pWnd)
{
    PUSER_DEPARTED_WINDOW pDeparted;
    PMONITOR pMonitor = NULL;
    PLIST_ENTRY ple;
    RECTL rcl;
    ULONG i;

    ASSERT_REFS_CO(pWnd);
    for (ple = gleDepartedWindows.Flink; pMonitor == NULL && ple != &gleDepartedWindows; ple = ple->Flink)
    {
        pDeparted = CONTAINING_RECORD(ple, USER_DEPARTED_WINDOW, Entry);
        if (pDeparted->hwnd != UserHMGetHandle(pWnd))
            continue;
        pMonitor = UserMonitorOfDeviceName(pDeparted->szWinDeviceName);
        rcl = pDeparted->rclNormal;
    }
    if (pMonitor == NULL)
        return FALSE;
    UserForgetDepartedWindow(UserHMGetHandle(pWnd));
    RECTL_vOffsetRect(&rcl, pMonitor->rcMonitor.left, pMonitor->rcMonitor.top);
    if (pWnd->style & (WS_MINIMIZE | WS_MAXIMIZE))
    {
        ASSERT(pWnd->InternalPosInitialized);
        pWnd->InternalPos.NormalRect = rcl;
        if (pWnd->style & WS_MINIMIZE)
            return TRUE;
        co_WinPosSetWindowPos(pWnd, NULL, pMonitor->rcMonitor.left, pMonitor->rcMonitor.top, 0, 0,
                              SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOCOPYBITS);
        return co_WinPosUpdateMaximized(pWnd, SWP_NOCOPYBITS);
    }
    /* A window that follows the scale of the monitor it enters changes its size on the first move */
    for (i = 0; i < 2 && !MultiLayoutSame(&pWnd->rcWindow, &rcl); i++)
    {
        if (!co_WinPosSetWindowPos(pWnd, NULL, rcl.left, rcl.top, rcl.right - rcl.left, rcl.bottom - rcl.top,
                                   SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOCOPYBITS))
        {
            return FALSE;
        }
    }
    return TRUE;
}

/* Displays that showed a leaving display's picture scaled take their own modes before it goes */
static BOOL
UserUnscaleDuplicates(
    _In_ PPDEVOBJ ppdevLeaving)
{
    PPDEVOBJ appdev[MULTI_LAYOUT_MAX_DISPLAYS];
    PDEVMODEW apdm[MULTI_LAYOUT_MAX_DISPLAYS];
    DEVMODEW dm;
    ULONG i, cDisplays = 0;
    BOOL bSuccess = TRUE;

    for (i = 0; bSuccess && i < gpmdev->cDev && cDisplays < MULTI_LAYOUT_MAX_DISPLAYS; i++)
    {
        appdev[cDisplays] = gpmdev->dev[i].ppdev;
        if (appdev[cDisplays] == ppdevLeaving || !PDEVOBJ_bIsScaled(appdev[cDisplays]) ||
            UserDuplicatesDesktop(appdev[cDisplays]->pGraphicsDevice, appdev[cDisplays]->pdmwDev, ppdevLeaving))
        {
            continue;
        }
        RtlZeroMemory(&dm, sizeof(dm));
        RtlCopyMemory(&dm, appdev[cDisplays]->pdmwDev, min(appdev[cDisplays]->pdmwDev->dmSize, sizeof(dm)));
        bSuccess = UserCaptureOwnMode(appdev[cDisplays]->pGraphicsDevice, &dm, &apdm[cDisplays]);
        if (bSuccess)
            cDisplays++;
    }
    if (bSuccess && cDisplays != 0)
        bSuccess = UserSwitchMultiDisplayMode(cDisplays, appdev, apdm, NULL);
    while (cDisplays-- > 0)
        ExFreePoolWithTag(apdm[cDisplays], GDITAG_DEVMODE);
    return bSuccess;
}

static BOOL
UserDetachDisplay(
    _In_ PPDEVOBJ ppdevDisplay)
{
    PPDEVOBJ ppdevGlobal, ppdevRemaining;
    PVOID pvOldCursor;
    BOOL bSingle, bSuccess;
    HWND *phwndStranded;

    ASSERT(gpmdev != NULL);
    ASSERT(gpmdev->cDev > 1);
    if (!UserUnscaleDuplicates(ppdevDisplay))
        return FALSE;
    ppdevGlobal = gpmdev->ppdevGlobal;
    bSingle = gpmdev->cDev == 2;
    phwndStranded = gDisplayBatch == DisplayBatchNone ? UserListWindowsOnMonitor(UserGetMonitorFromHDev((HDEV)ppdevDisplay))
                                                      : NULL;
    pvOldCursor = UserSetCursor(NULL, TRUE);
    IntCompositionOnDisplayChangeBegin();
    bSuccess = PDEVOBJ_bDetachDisplay(&gpmdev, ppdevDisplay, &ppdevRemaining);
    IntCompositionOnDisplayChangeEnd(bSuccess);
    pvOldCursor = UserSetCursor(pvOldCursor, TRUE);
    ASSERT(pvOldCursor == NULL);
    IntRestorePointerShape();
    if (!bSuccess)
    {
        if (phwndStranded != NULL)
            ExFreePoolWithTag(phwndStranded, USERTAG_WINDOWLIST);
        return FALSE;
    }

    ASSERT(gpmdev->ppdevGlobal == ppdevGlobal);
    ASSERT(bSingle == (gpmdev->cDev == 1));
    if (bSingle)
    {
        /* The next display to join is placed beside the one that is left, which is the whole desktop now */
        if (ppdevGlobal->pdmwDev != NULL)
            ppdevGlobal->pdmwDev->dmPosition.x = ppdevGlobal->pdmwDev->dmPosition.y = 0;
        gbDisplayMoveFailed = FALSE;
    }
    if (ppdevDisplay->pGraphicsDevice != NULL)
        (VOID)UserSetDisplayOnDesktop(ppdevDisplay->pGraphicsDevice, FALSE);
    UserDetachMonitor((HDEV)ppdevDisplay);
    if (bSingle)
        UserSetMonitorDevice((HDEV)ppdevRemaining, (HDEV)ppdevGlobal);
    UserDisplayChangeDone(NULL);
    UserMoveWindowsOntoMonitors(phwndStranded);
    return TRUE;
}

static PPDEVOBJ
UserMainDisplayAtOrigin(
    _In_opt_ PGRAPHICS_DEVICE pgdMain)
{
    RECTL rcl;
    ULONG i;

    ASSERT(gpmdev != NULL);
    for (i = 0; pgdMain != NULL && gpmdev->cDev > 1 && i < gpmdev->cDev; i++)
    {
        if (gpmdev->dev[i].ppdev->pGraphicsDevice != pgdMain)
            continue;
        MultiDisplayRect(gpmdev->dev[i].ppdev, &rcl);
        return rcl.left == 0 && rcl.top == 0 && !PDEVOBJ_bIsScaled(gpmdev->dev[i].ppdev) ? gpmdev->dev[i].ppdev : NULL;
    }
    return NULL;
}

static BOOL
UserMainDisplayOnDesktop(VOID)
{
    PGRAPHICS_DEVICE pGraphicsDevice;
    ULONG i;

    ASSERT(gpmdev != NULL);
    for (i = 0; i < gpmdev->cDev; i++)
    {
        pGraphicsDevice = gpmdev->dev[i].ppdev->pGraphicsDevice;
        if (pGraphicsDevice != NULL && (pGraphicsDevice->StateFlags & DISPLAY_DEVICE_PRIMARY_DEVICE))
            return TRUE;
    }
    return FALSE;
}

/* Gives up the user lock: another change of the displays can start and end meanwhile */
static VOID
UserShowChangedDesktop(
    _In_opt_ PUSER_WINDOW_MONITOR pWindows,
    _In_ WORD OrigBC)
{
    PDESKTOP pdesk = IntGetActiveDesktop();

    ASSERT(gDisplayBatch == DisplayBatchNone);
    ASSERT(gpDisplayJoinThread == NULL);
    if (pdesk != NULL)
        co_IntShowDesktop(pdesk, gpsi->aiSysMet[SM_CXVIRTUALSCREEN], gpsi->aiSysMet[SM_CYVIRTUALSCREEN], FALSE);
    UserMoveWindowsWithMonitors(pWindows);
    UserNotifyDisplayChange(OrigBC, 0);
}

/* The displays of the desktop changed: update its monitors, metrics and window, and tell the applications */
static VOID
UserDisplayChangeDone(
    _In_opt_ PGRAPHICS_DEVICE pgdMain)
{
    PUSER_WINDOW_MONITOR pWindows;
    PPDEVOBJ ppdevPrimary;
    RECTL rclPrimary;
    WORD OrigBC = gpsi->BitCount;
    ULONG i;

    ASSERT(gpmdev != NULL);
    pWindows = gDisplayBatch == DisplayBatchNone ? UserListWindowMonitors() : NULL;
    for (i = 0; i < gpmdev->cDev; i++)
        UserUpdateMonitorSize((HDEV)gpmdev->dev[i].ppdev);
    if (gpmdev->cDev == 1)
    {
        ASSERT(gpmdev->ppdevGlobal->pGraphicsDevice != NULL);
        UserSetPrimaryMonitor((HDEV)gpmdev->ppdevGlobal);
        EngpSetPrimaryGraphicsDevice(gpmdev->ppdevGlobal->pGraphicsDevice);
    }
    else
    {
        ppdevPrimary = UserMainDisplayAtOrigin(pgdMain);
        if (ppdevPrimary == NULL)
            ppdevPrimary = MultiPrimaryDisplay(gpmdev);
        MultiDisplayRect(ppdevPrimary, &rclPrimary);
        if (rclPrimary.left == 0 && rclPrimary.top == 0)
        {
            ASSERT(ppdevPrimary->pGraphicsDevice != NULL);
            UserSetPrimaryMonitor((HDEV)ppdevPrimary);
            EngpSetPrimaryGraphicsDevice(ppdevPrimary->pGraphicsDevice);
        }
        else if (!UserMainDisplayOnDesktop())
        {
            /* The main display left; until another one can be moved to the origin, the mark must not stay with it */
            ASSERT(ppdevPrimary->pGraphicsDevice != NULL);
            UserSetPrimaryMonitor((HDEV)ppdevPrimary);
            EngpSetPrimaryGraphicsDevice(ppdevPrimary->pGraphicsDevice);
        }
    }
    InitMetrics();
    UserUpdateColorDepth(gpmdev->ppdevGlobal);
    if (gDisplayBatch != DisplayBatchNone)
    {
        ASSERT(pWindows == NULL);
        gDisplayBatch = DisplayBatchChanged;
        return;
    }
    UserEndDisplayJoin();
    UserShowChangedDesktop(pWindows, OrigBC);
}

static BOOL
UserSwitchMultiDisplayMode(
    _In_ ULONG cDisplays,
    _In_reads_(cDisplays) PPDEVOBJ *appdev,
    _In_reads_(cDisplays) PDEVMODEW *apdm,
    _In_opt_ PGRAPHICS_DEVICE pgdMain)
{
    PVOID pvOldCursor;
    BOOL bSuccess;

    ASSERT(gpmdev != NULL);
    ASSERT(gpmdev->cDev > 1);
    pvOldCursor = UserSetCursor(NULL, TRUE);
    IntCompositionOnDisplayChangeBegin();
    bSuccess = PDEVOBJ_bSwitchMultiDisplayMode(gpmdev, cDisplays, appdev, apdm);
    IntCompositionOnDisplayChangeEnd(bSuccess);
    pvOldCursor = UserSetCursor(pvOldCursor, TRUE);
    ASSERT(pvOldCursor == NULL);
    IntRestorePointerShape();
    if (!bSuccess)
        return FALSE;
    UserDisplayChangeDone(pgdMain);
    return TRUE;
}

static BOOL
UserAttachDisplay(
    _In_ PGRAPHICS_DEVICE pGraphicsDevice,
    _In_ PDEVMODEW pdm)
{
    PPDEVOBJ ppdevGlobal, ppdevDisplay;
    PVOID pvOldCursor;
    BOOL bSingle, bSuccess;

    ASSERT(gpmdev != NULL);
    ppdevGlobal = gpmdev->ppdevGlobal;
    bSingle = gpmdev->cDev == 1;
    pvOldCursor = UserSetCursor(NULL, TRUE);
    IntCompositionOnDisplayChangeBegin();
    bSuccess = PDEVOBJ_bAttachDisplay(&gpmdev, pGraphicsDevice, pdm, &ppdevDisplay);
    IntCompositionOnDisplayChangeEnd(bSuccess);
    pvOldCursor = UserSetCursor(pvOldCursor, TRUE);
    ASSERT(pvOldCursor == NULL);
    IntRestorePointerShape();
    if (!bSuccess)
        return FALSE;

    ASSERT(gpmdev->cDev > 1);
    ASSERT(gpmdev->ppdevGlobal == ppdevGlobal);
    if (pGraphicsDevice->sizlStart.cx == 0)
        EngpRememberStartMode(pGraphicsDevice, ppdevDisplay->pdmwDev);
    if (bSingle)
        UserSetMonitorDevice((HDEV)ppdevGlobal, (HDEV)gpmdev->dev[0].ppdev);
    UserAttachMonitor((HDEV)ppdevDisplay);
    UserDisplayChangeDone(NULL);
    return TRUE;
}

/* A mode that names no orientation takes the stored one, or any the display has the size in */
static VOID
UserKeepOrientation(
    _Inout_ PDEVMODEW pdm,
    _In_ const DEVMODEW *pdmShown)
{
    pdm->dmDisplayOrientation = (pdmShown->dmFields & DM_DISPLAYORIENTATION) ? pdmShown->dmDisplayOrientation : DMDO_DEFAULT;
    pdm->dmFields |= DM_DISPLAYORIENTATION;
    ASSERT(pdm->dmDisplayOrientation <= DMDO_270);
}

static BOOL
UserDisplayModeCurrent(
    _In_ PPDEVOBJ ppdev,
    _In_ const DEVMODEW *pdm)
{
    return ppdev->pdmwDev != NULL &&
           ppdev->pdmwDev->dmPelsWidth == pdm->dmPelsWidth &&
           ppdev->pdmwDev->dmPelsHeight == pdm->dmPelsHeight &&
           ppdev->pdmwDev->dmBitsPerPel == pdm->dmBitsPerPel &&
           ppdev->pdmwDev->dmDisplayFrequency == pdm->dmDisplayFrequency &&
           ppdev->pdmwDev->dmDisplayOrientation == pdm->dmDisplayOrientation &&
           ppdev->pdmwDev->dmPosition.x == pdm->dmPosition.x &&
           ppdev->pdmwDev->dmPosition.y == pdm->dmPosition.y;
}

static BOOL
UserDeviceListsSize(
    _In_ PGRAPHICS_DEVICE pGraphicsDevice,
    _In_ ULONG cx,
    _In_ ULONG cy)
{
    ULONG i;

    for (i = 0; i < pGraphicsDevice->cDevModes; i++)
    {
        if (pGraphicsDevice->pDevModeList[i].pdm->dmPelsWidth == cx && pGraphicsDevice->pDevModeList[i].pdm->dmPelsHeight == cy)
            return TRUE;
    }
    return FALSE;
}

/* Whether another display of the desktop shows the same part of it in a mode of its own */
static BOOL
UserDuplicatesDesktop(
    _In_ PGRAPHICS_DEVICE pGraphicsDevice,
    _In_ const DEVMODEW *pdm,
    _In_opt_ PPDEVOBJ ppdevLeaving)
{
    const DEVMODEW *pdmOther;
    PPDEVOBJ ppdevOther;
    ULONG i;

    ASSERT(gpmdev != NULL);
    for (i = 0; i < gpmdev->cDev; i++)
    {
        ppdevOther = gpmdev->dev[i].ppdev;
        pdmOther = ppdevOther->pdmwDev;
        if (ppdevOther != ppdevLeaving && ppdevOther->pGraphicsDevice != pGraphicsDevice && pdmOther != NULL &&
            !PDEVOBJ_bIsScaled(ppdevOther) && pdmOther->dmPosition.x == pdm->dmPosition.x &&
            pdmOther->dmPosition.y == pdm->dmPosition.y && pdmOther->dmPelsWidth == pdm->dmPelsWidth &&
            pdmOther->dmPelsHeight == pdm->dmPelsHeight)
        {
            return TRUE;
        }
    }
    return FALSE;
}

/* The size a display goes back to when it stops showing the desktop scaled */
static VOID
UserRememberOwnSize(
    _Inout_ PGRAPHICS_DEVICE pGraphicsDevice,
    _In_ const DEVMODEW *pdm)
{
    if (!UserDeviceListsSize(pGraphicsDevice, pdm->dmPelsWidth, pdm->dmPelsHeight))
        return;
    pGraphicsDevice->sizlOwn.cx = pdm->dmPelsWidth;
    pGraphicsDevice->sizlOwn.cy = pdm->dmPelsHeight;
}

/* A display that stops duplicating the desktop it showed scaled goes back to the mode it did that in */
static BOOL
UserCaptureOwnMode(
    _In_ PGRAPHICS_DEVICE pGraphicsDevice,
    _In_ const DEVMODEW *pdm,
    _Out_ PDEVMODEW *ppdm)
{
    DEVMODEW dm;
    PPDEVOBJ ppdev;
    UNICODE_STRING ustrName;
    BOOL bSuccess = FALSE;

    RtlInitUnicodeString(&ustrName, pGraphicsDevice->szWinDeviceName);
    ppdev = EngpGetPDEV(&ustrName);
    if (ppdev == NULL)
        return FALSE;
    if (PDEVOBJ_bIsScaled(ppdev) && ppdev->pdmwDev->dmPelsWidth == pdm->dmPelsWidth &&
        ppdev->pdmwDev->dmPelsHeight == pdm->dmPelsHeight)
    {
        RtlZeroMemory(&dm, sizeof(dm));
        RtlCopyMemory(&dm, ppdev->pdmwDev, min(ppdev->pdmwDev->dmSize, sizeof(dm)));
        bSuccess = LDEVOBJ_bCaptureScreenMode(pGraphicsDevice, &dm, ppdm);
    }
    PDEVOBJ_vRelease(ppdev);
    if (bSuccess)
    {
        (*ppdm)->dmPosition = pdm->dmPosition;
        (*ppdm)->dmFields |= DM_POSITION;
    }
    return bSuccess;
}

/* A display takes a mode it lists; one that duplicates a desktop of another size shows it scaled */
static BOOL
UserCaptureDisplayMode(
    _In_ PGRAPHICS_DEVICE pGraphicsDevice,
    _In_ PDEVMODEW pdm,
    _In_ BOOL bDuplicate,
    _Out_ PDEVMODEW *ppdm)
{
    UNICODE_STRING ustrName;
    PPDEVOBJ ppdev;
    DEVMODEW dm;

    if (LDEVOBJ_bProbeAndCaptureDevmode(pGraphicsDevice, pdm, ppdm, FALSE))
        return TRUE;
    if ((pdm->dmFields & (DM_PELSWIDTH | DM_PELSHEIGHT | DM_POSITION)) != (DM_PELSWIDTH | DM_PELSHEIGHT | DM_POSITION) ||
        pdm->dmPelsWidth == 0 || pdm->dmPelsHeight == 0)
    {
        return FALSE;
    }
    if (!bDuplicate)
        return UserCaptureOwnMode(pGraphicsDevice, pdm, ppdm);
    dm = *pdm;
    if ((dm.dmFields & DM_DISPLAYORIENTATION) && dm.dmDisplayOrientation != DMDO_DEFAULT)
    {
        /* This display cannot be turned as the one it duplicates */
        dm.dmDisplayOrientation = DMDO_DEFAULT;
        if (LDEVOBJ_bProbeAndCaptureDevmode(pGraphicsDevice, &dm, ppdm, FALSE))
            return TRUE;
    }
    RtlInitUnicodeString(&ustrName, pGraphicsDevice->szWinDeviceName);
    ppdev = EngpGetPDEV(&ustrName);
    if (ppdev != NULL)
    {
        if (ppdev->pdmwDev != NULL && !PDEVOBJ_bIsScaled(ppdev))
            UserRememberOwnSize(pGraphicsDevice, ppdev->pdmwDev);
        PDEVOBJ_vRelease(ppdev);
    }
    if (!(dm.dmFields & DM_BITSPERPEL) || dm.dmBitsPerPel == 0)
        dm.dmBitsPerPel = gpmdev->ppdevGlobal->gdiinfo.cBitsPixel * gpmdev->ppdevGlobal->gdiinfo.cPlanes;
    if (!(dm.dmFields & DM_DISPLAYFREQUENCY))
        dm.dmDisplayFrequency = 60;
    return LDEVOBJ_bCaptureScaledMode(pGraphicsDevice, &dm, ppdm);
}

static BOOL
UserIsDuplicateOf(
    _In_ PPDEVOBJ ppdev,
    _In_ PPDEVOBJ ppdevOther)
{
    return ppdev != ppdevOther && ppdev->pdmwDev != NULL && ppdevOther->pdmwDev != NULL &&
           ppdev->pdmwDev->dmPosition.x == ppdevOther->pdmwDev->dmPosition.x &&
           ppdev->pdmwDev->dmPosition.y == ppdevOther->pdmwDev->dmPosition.y &&
           ppdev->pdmwDev->dmPelsWidth == ppdevOther->pdmwDev->dmPelsWidth &&
           ppdev->pdmwDev->dmPelsHeight == ppdevOther->pdmwDev->dmPelsHeight;
}

/* Duplicated displays show the same part of the desktop, so a new mode of one is the mode of all that have it */
static BOOL
UserSwitchDuplicatedDisplays(
    _In_ PPDEVOBJ ppdev,
    _In_ PDEVMODEW pdm,
    _In_ DWORD flags)
{
    PPDEVOBJ appdev[MULTI_LAYOUT_MAX_DISPLAYS], ppdevOther;
    WCHAR aszName[MULTI_LAYOUT_MAX_DISPLAYS][RTL_NUMBER_OF(((PGRAPHICS_DEVICE)0)->szWinDeviceName)];
    PDEVMODEW apdm[MULTI_LAYOUT_MAX_DISPLAYS];
    const DEVMODEW *pdmOld = ppdev->pdmwDev;
    UNICODE_STRING ustrName;
    DEVMODEW dm;
    ULONG i, cDisplays = 1;
    BOOL bSuccess;

    ASSERT(gpmdev->cDev > 1);
    appdev[0] = ppdev;
    apdm[0] = pdm;
    for (i = 0; i < gpmdev->cDev && cDisplays < MULTI_LAYOUT_MAX_DISPLAYS; i++)
    {
        ppdevOther = gpmdev->dev[i].ppdev;
        if (gDisplayBatch != DisplayBatchNone || !UserIsDuplicateOf(ppdevOther, ppdev) ||
            pdm->dmPosition.x != pdmOld->dmPosition.x || pdm->dmPosition.y != pdmOld->dmPosition.y)
        {
            continue;
        }
        RtlZeroMemory(&dm, sizeof(dm));
        dm.dmSize = sizeof(dm);
        dm.dmFields = DM_PELSWIDTH | DM_PELSHEIGHT | DM_BITSPERPEL | DM_POSITION;
        dm.dmPelsWidth = pdm->dmPelsWidth;
        dm.dmPelsHeight = pdm->dmPelsHeight;
        dm.dmBitsPerPel = pdm->dmBitsPerPel;
        dm.dmPosition = pdm->dmPosition;
        UserKeepOrientation(&dm, pdm);
        if (!UserCaptureDisplayMode(ppdevOther->pGraphicsDevice, &dm, TRUE, &apdm[cDisplays]))
            continue;
        RtlCopyMemory(aszName[cDisplays], ppdevOther->pGraphicsDevice->szWinDeviceName, sizeof(aszName[0]));
        appdev[cDisplays++] = ppdevOther;
    }
    /* Gives up the user lock at its end, so the other displays can be gone after it */
    bSuccess = UserSwitchMultiDisplayMode(cDisplays, appdev, apdm, NULL);
    for (i = 1; i < cDisplays; i++)
    {
        if (bSuccess && (flags & CDS_UPDATEREGISTRY))
        {
            RtlInitUnicodeString(&ustrName, aszName[i]);
            (VOID)UserStoreDisplayTopology(&ustrName, apdm[i], TRUE, flags);
        }
        ExFreePoolWithTag(apdm[i], GDITAG_DEVMODE);
    }
    return bSuccess;
}

/* Whether another display is left when a display that is stored off the desktop leaves it, or it is off already */
static BOOL
UserStoredSettingsDetach(
    _In_ PUNICODE_STRING pustrDevice)
{
    PGRAPHICS_DEVICE pGraphicsDevice = EngpFindGraphicsDevice(pustrDevice, 0);
    PPDEVOBJ ppdev;

    ASSERT(gpmdev != NULL);
    if (pGraphicsDevice == NULL || !EngpIsSavedOffDesktop(pGraphicsDevice))
        return FALSE;
    ppdev = EngpGetPDEV(pustrDevice);
    if (ppdev == NULL)
        return TRUE;
    PDEVOBJ_vRelease(ppdev);
    return gpmdev->cDev > 1;
}

/* A detach, a display outside the desktop, or any display of a multi-display desktop.
 * Returns FALSE for an ordinary mode change of a single-display desktop. */
static BOOL
UserChangeDisplayTopology(
    _In_opt_ PUNICODE_STRING pustrDevice,
    _Inout_ PDEVMODEW pdm,
    _In_ DWORD flags,
    _Out_ PLONG plResult)
{
    PGRAPHICS_DEVICE pGraphicsDevice;
    PDEVMODEW newDevMode = NULL;
    UNICODE_STRING ustrPrimary;
    PPDEVOBJ ppdev;
    BOOL bOnDesktop, bDetach, bCurrent, bCaptured = FALSE;
    LONG lResult;

    if (gpmdev == NULL)
        return FALSE;
    if (pustrDevice == NULL)
    {
        if (gpmdev->cDev == 1)
            return FALSE;
        RtlInitUnicodeString(&ustrPrimary, MultiPrimaryDisplay(gpmdev)->pGraphicsDevice->szWinDeviceName);
        pustrDevice = &ustrPrimary;
    }
    pGraphicsDevice = EngpFindGraphicsDevice(pustrDevice, 0);
    if (pGraphicsDevice == NULL)
        return FALSE;
    ppdev = EngpGetPDEV(pustrDevice);
    bOnDesktop = ppdev != NULL;
    bDetach = pdm->dmPelsWidth == 0 && pdm->dmPelsHeight == 0;
    if (!bDetach && bOnDesktop && gpmdev->cDev == 1)
    {
        PDEVOBJ_vRelease(ppdev);
        return FALSE;
    }
    if (!bDetach && bOnDesktop && !(pdm->dmFields & DM_POSITION) && ppdev->pdmwDev != NULL &&
        (ppdev->pdmwDev->dmFields & DM_POSITION))
    {
        pdm->dmPosition = ppdev->pdmwDev->dmPosition;
        pdm->dmFields |= DM_POSITION;
    }

    if (bDetach)
    {
        if ((pGraphicsDevice->StateFlags & DISPLAY_DEVICE_PRIMARY_DEVICE) &&
            (!bOnDesktop || (gpmdev->cDev < 2 && !(flags & CDS_NORESET)) ||
             ((flags & CDS_NORESET) && !(flags & CDS_UPDATEREGISTRY))))
        {
            if (ppdev != NULL)
                PDEVOBJ_vRelease(ppdev);
            *plResult = DISP_CHANGE_BADPARAM;
            return TRUE;
        }
        lResult = DISP_CHANGE_SUCCESSFUL;
        if (!(flags & CDS_TEST))
            pGraphicsDevice->bLeftThisSession = !(flags & CDS_UPDATEREGISTRY) && bOnDesktop;
        if (!(flags & CDS_TEST) && (flags & CDS_UPDATEREGISTRY))
            lResult = UserStoreDisplayTopology(pustrDevice, NULL, FALSE, flags);
        if (lResult == DISP_CHANGE_SUCCESSFUL && !(flags & (CDS_TEST | CDS_NORESET)) && bOnDesktop &&
            (gpmdev->cDev < 2 || !((pGraphicsDevice->StateFlags & DISPLAY_DEVICE_PRIMARY_DEVICE) ? UserDetachDisplaysRearranged(ppdev)
                                                                                                  : UserDetachDisplay(ppdev))))
        {
            lResult = DISP_CHANGE_RESTART;
        }
        if (ppdev != NULL)
            PDEVOBJ_vRelease(ppdev);
        *plResult = lResult;
        return TRUE;
    }

    if (!(flags & CDS_TEST))
        pGraphicsDevice->bLeftThisSession = FALSE;
    /* Settings that are only stored or tested leave the output off when its device lists the mode without it */
    if (!bOnDesktop && (flags & (CDS_TEST | CDS_NORESET)) && EngpBuildDetachedModeList(pGraphicsDevice, !(flags & CDS_TEST)))
        bCaptured = UserCaptureDisplayMode(pGraphicsDevice, pdm, UserDuplicatesDesktop(pGraphicsDevice, pdm, NULL), &newDevMode);
    if (!bOnDesktop && !(flags & CDS_TEST) && !bCaptured)
    {
        if (!UserSetDisplayOnDesktop(pGraphicsDevice, TRUE))
        {
            *plResult = DISP_CHANGE_FAILED;
            return TRUE;
        }
        /* The list and the mode set below cover the event that turning the display on raised */
        InterlockedExchange(&pGraphicsDevice->lMonitorEvent, 0);
        (VOID)EngpBuildDetachedModeList(pGraphicsDevice, TRUE);
    }
    if (!bCaptured &&
        !UserCaptureDisplayMode(pGraphicsDevice, pdm, UserDuplicatesDesktop(pGraphicsDevice, pdm, NULL), &newDevMode))
    {
        if (ppdev != NULL)
            PDEVOBJ_vRelease(ppdev);
        *plResult = DISP_CHANGE_BADMODE;
        return TRUE;
    }
    bCurrent = ppdev != NULL && UserDisplayModeCurrent(ppdev, newDevMode);
    lResult = DISP_CHANGE_SUCCESSFUL;
    if (!(flags & CDS_TEST) && (flags & CDS_UPDATEREGISTRY))
        lResult = UserStoreDisplayTopology(pustrDevice, newDevMode, TRUE, flags);
    if (lResult == DISP_CHANGE_SUCCESSFUL && !(flags & (CDS_TEST | CDS_NORESET)) && !bCurrent)
    {
        if (ppdev == NULL ? !UserAttachDisplay(pGraphicsDevice, newDevMode)
                          : !UserSwitchDuplicatedDisplays(ppdev, newDevMode, flags))
            lResult = DISP_CHANGE_RESTART;
    }
    if (ppdev != NULL)
        PDEVOBJ_vRelease(ppdev);
    ExFreePoolWithTag(newDevMode, GDITAG_DEVMODE);
    *plResult = lResult;
    return TRUE;
}

static BOOL
UserDetachedDisplayRejoins(
    _In_ PGRAPHICS_DEVICE pGraphicsDevice)
{
    return EngpDetachedDisplayRejoins(EngpIsDisplayAttached(pGraphicsDevice), EngpIsKeptOffForSession(pGraphicsDevice),
                                      EngpDisplayLostMonitor(pGraphicsDevice, NULL));
}

/* bUnseenOnly leaves out the displays that had their monitor when the session last looked */
static BOOL
UserHasNewDetachedDisplay(
    _In_ BOOL bUnseenOnly)
{
    PGRAPHICS_DEVICE pGraphicsDevice;
    UNICODE_STRING ustrName;
    PPDEVOBJ ppdev;
    ULONG iDevNum;
    BOOL bNew = FALSE, bLost, bSeen;

    for (iDevNum = 0; (pGraphicsDevice = EngpFindGraphicsDevice(NULL, iDevNum)) != NULL; iDevNum++)
    {
        RtlInitUnicodeString(&ustrName, pGraphicsDevice->szWinDeviceName);
        ppdev = EngpGetPDEV(&ustrName);
        if (ppdev != NULL)
        {
            PDEVOBJ_vRelease(ppdev);
            continue;
        }
        bSeen = pGraphicsDevice->bMonitorSeen;
        bLost = EngpDisplayLostMonitor(pGraphicsDevice, NULL);
        pGraphicsDevice->bMonitorSeen = !bLost;
        if (!(bUnseenOnly && bSeen) &&
            EngpDetachedDisplayRejoins(EngpIsDisplayAttached(pGraphicsDevice), EngpIsKeptOffForSession(pGraphicsDevice), bLost))
        {
            bNew = TRUE;
        }
    }
    return bNew;
}

/* A source that was taken off the desktop drives no output, and its device lists what the driver would allow beside the displays
 * in use, if it says so: a display that may join has its source on until the join ends. A trial switches nothing. */
static BOOL
UserListJoiningModes(
    _In_ PGRAPHICS_DEVICE pGraphicsDevice)
{
    if (gpDisplayJoinThread == KeGetCurrentThread() && pGraphicsDevice->DeviceObject != NULL &&
        !EngpDisplayLostMonitor(pGraphicsDevice, NULL) && !UserSetDisplayOnDesktop(pGraphicsDevice, TRUE))
    {
        return FALSE;
    }
    return EngpBuildDetachedModeList(pGraphicsDevice, TRUE);
}

/* The mode a display starts with when no settings are stored for it. The driver names the one that a display on the desktop
 * shows, so that one goes back to the mode it joined in */
static BOOL
UserDefaultDisplayMode(
    _In_ PGRAPHICS_DEVICE pGraphicsDevice,
    _In_ BOOL bOnDesktop,
    _Out_ PDEVMODEW pdm)
{
    PDEVMODEW pdmDefault = NULL;
    DEVMODEW dmStart;

    RtlZeroMemory(&dmStart, sizeof(dmStart));
    dmStart.dmSize = sizeof(dmStart);
    if (bOnDesktop)
    {
        dmStart.dmFields = DM_PELSWIDTH | DM_PELSHEIGHT | DM_DISPLAYFREQUENCY;
        dmStart.dmPelsWidth = (DWORD)pGraphicsDevice->sizlStart.cx;
        dmStart.dmPelsHeight = (DWORD)pGraphicsDevice->sizlStart.cy;
        dmStart.dmDisplayFrequency = pGraphicsDevice->ulStartFrequency;
    }
    if (!LDEVOBJ_bProbeAndCaptureDevmode(pGraphicsDevice, &dmStart, &pdmDefault, TRUE))
        return FALSE;
    ASSERT(pdmDefault->dmSize >= sizeof(DEVMODEW));
    RtlCopyMemory(pdm, pdmDefault, sizeof(*pdm));
    ExFreePoolWithTag(pdmDefault, GDITAG_DEVMODE);
    pdm->dmSize = sizeof(*pdm);
    pdm->dmDriverExtra = 0;
    return TRUE;
}

static BOOL
UserNewDisplayMode(
    _In_ PGRAPHICS_DEVICE pGraphicsDevice,
    _Out_ PDEVMODEW pdm)
{
    ASSERT(gpmdev != NULL);
    if (!EngpIsNewDisplay(pGraphicsDevice))
        return FALSE;
    if (gpDisplayJoinThread != NULL)
        (VOID)UserListJoiningModes(pGraphicsDevice);
    if (!UserDefaultDisplayMode(pGraphicsDevice, FALSE, pdm) || !MDEVOBJ_bNewDisplayMode(gpmdev, pGraphicsDevice, pdm))
        return FALSE;
    EngpRememberStartMode(pGraphicsDevice, pdm);
    return TRUE;
}

typedef struct _STORED_DISPLAY
{
    PGRAPHICS_DEVICE pGraphicsDevice;
    BOOL bAttach;
    BOOL bNew;
    BOOL bWasOn;
    POINTL ptWas;
    DEVMODEW dm;
} STORED_DISPLAY;

static VOID
UserPlaceJoiningDisplay(
    _Inout_updates_(cStored) STORED_DISPLAY *aStored,
    _In_ ULONG cStored,
    _In_ ULONG iJoining);

/* Of displays duplicated at the origin, the one the caller names first is main */
static VOID
UserKeepMainDisplay(
    _In_opt_ PGRAPHICS_DEVICE pgdMain,
    _In_ DWORD flags)
{
    if (!(flags & (CDS_TEST | CDS_NORESET)) && pgdMain != NULL &&
        !(pgdMain->StateFlags & DISPLAY_DEVICE_PRIMARY_DEVICE) && UserMainDisplayAtOrigin(pgdMain) != NULL)
    {
        UserDisplayChangeDone(pgdMain);
        ASSERT(pgdMain->StateFlags & DISPLAY_DEVICE_PRIMARY_DEVICE);
    }
}

/* Whether another of the displays shows the same part of the desktop in a mode of its own */
static BOOL
UserStoredDuplicate(
    _In_reads_(cStored) const STORED_DISPLAY *aStored,
    _In_ ULONG cStored,
    _In_ ULONG iDisplay)
{
    const DEVMODEW *pdm = &aStored[iDisplay].dm, *pdmOther;
    ULONG i;

    ASSERT(iDisplay < cStored);
    for (i = 0; i < cStored; i++)
    {
        pdmOther = &aStored[i].dm;
        if (i != iDisplay && aStored[i].bAttach && pdmOther->dmPosition.x == pdm->dmPosition.x &&
            pdmOther->dmPosition.y == pdm->dmPosition.y && pdmOther->dmPelsWidth == pdm->dmPelsWidth &&
            pdmOther->dmPelsHeight == pdm->dmPelsHeight &&
            UserDeviceListsSize(aStored[i].pGraphicsDevice, pdm->dmPelsWidth, pdm->dmPelsHeight))
        {
            return TRUE;
        }
    }
    return FALSE;
}

/* Displays that all stay on the desktop take their new modes and positions together, with one notification */
static BOOL
UserSwitchDesktopDisplays(
    _In_reads_(cStored) const STORED_DISPLAY *aStored,
    _In_ ULONG cStored,
    _In_ DWORD flags,
    _In_opt_ PGRAPHICS_DEVICE pgdMain,
    _Out_ PLONG plResult)
{
    PPDEVOBJ appdev[MULTI_LAYOUT_MAX_DISPLAYS], appdevChanged[MULTI_LAYOUT_MAX_DISPLAYS];
    PDEVMODEW apdm[MULTI_LAYOUT_MAX_DISPLAYS] = { NULL }, apdmChanged[MULTI_LAYOUT_MAX_DISPLAYS];
    UNICODE_STRING ustrName;
    DEVMODEW dm;
    LONG lResult = DISP_CHANGE_SUCCESSFUL;
    ULONG cChanged = 0, i;

    ASSERT(gpmdev != NULL);
    ASSERT(cStored <= MULTI_LAYOUT_MAX_DISPLAYS);
    if (gpmdev->cDev < 2 || cStored != gpmdev->cDev)
        return FALSE;
    for (i = 0; i < cStored; i++)
    {
        if (!aStored[i].bAttach)
            break;
        RtlInitUnicodeString(&ustrName, aStored[i].pGraphicsDevice->szWinDeviceName);
        appdev[i] = EngpGetPDEV(&ustrName);
        if (appdev[i] == NULL)
            break;
    }
    if (i < cStored)
    {
        while (i > 0)
            PDEVOBJ_vRelease(appdev[--i]);
        return FALSE;
    }

    for (i = 0; lResult == DISP_CHANGE_SUCCESSFUL && i < cStored; i++)
    {
        dm = aStored[i].dm;
        if (!UserCaptureDisplayMode(aStored[i].pGraphicsDevice, &dm, UserStoredDuplicate(aStored, cStored, i), &apdm[i]))
            lResult = DISP_CHANGE_BADMODE;
    }
    for (i = 0; lResult == DISP_CHANGE_SUCCESSFUL && i < cStored; i++)
    {
        if (!(flags & CDS_TEST))
            aStored[i].pGraphicsDevice->bLeftThisSession = FALSE;
        if (!(flags & CDS_TEST) && (flags & CDS_UPDATEREGISTRY))
        {
            RtlInitUnicodeString(&ustrName, aStored[i].pGraphicsDevice->szWinDeviceName);
            lResult = UserStoreDisplayTopology(&ustrName, apdm[i], TRUE, flags);
        }
        if (!UserDisplayModeCurrent(appdev[i], apdm[i]))
        {
            appdevChanged[cChanged] = appdev[i];
            apdmChanged[cChanged++] = apdm[i];
        }
    }
    ASSERT(cChanged <= cStored);
    if (lResult == DISP_CHANGE_SUCCESSFUL && !(flags & (CDS_TEST | CDS_NORESET)) && cChanged != 0 &&
        !UserSwitchMultiDisplayMode(cChanged, appdevChanged, apdmChanged, pgdMain))
    {
        lResult = DISP_CHANGE_RESTART;
    }
    if (lResult == DISP_CHANGE_SUCCESSFUL)
        UserKeepMainDisplay(pgdMain, flags);
    for (i = 0; i < cStored; i++)
    {
        if (apdm[i] != NULL)
            ExFreePoolWithTag(apdm[i], GDITAG_DEVMODE);
        PDEVOBJ_vRelease(appdev[i]);
    }
    *plResult = lResult;
    return TRUE;
}

/* Settings saved for other monitors, or a display that could not join, can leave a gap, an overlap or no primary at the origin */
static VOID
UserCloseStoredLayout(
    _Inout_updates_(cStored) STORED_DISPLAY *aStored,
    _In_ ULONG cStored)
{
    RECTL arcl[MULTI_LAYOUT_MAX_DISPLAYS];
    ULONG aiAttached[MULTI_LAYOUT_MAX_DISPLAYS];
    ULONG i, cAttached = 0;

    ASSERT(cStored <= MULTI_LAYOUT_MAX_DISPLAYS);
    for (i = 0; i < cStored; i++)
    {
        if (!aStored[i].bAttach)
            continue;
        arcl[cAttached].left = (aStored[i].dm.dmFields & DM_POSITION) ? aStored[i].dm.dmPosition.x : 0;
        arcl[cAttached].top = (aStored[i].dm.dmFields & DM_POSITION) ? aStored[i].dm.dmPosition.y : 0;
        arcl[cAttached].right = arcl[cAttached].left + (LONG)aStored[i].dm.dmPelsWidth;
        arcl[cAttached].bottom = arcl[cAttached].top + (LONG)aStored[i].dm.dmPelsHeight;
        aiAttached[cAttached++] = i;
    }
    if (cAttached < 2 || MultiLayoutValid(arcl, cAttached))
        return;
    MultiLayoutClose(arcl, cAttached);
    ASSERT(MultiLayoutValid(arcl, cAttached));
    for (i = 0; i < cAttached; i++)
    {
        aStored[aiAttached[i]].dm.dmPosition.x = arcl[i].left;
        aStored[aiAttached[i]].dm.dmPosition.y = arcl[i].top;
        aStored[aiAttached[i]].dm.dmFields |= DM_POSITION;
    }
}

/* Whether two displays showed the same part of the desktop before the change, or were asked to */
static BOOL
UserDuplicatesByChoice(
    _In_reads_(cStored) const STORED_DISPLAY *aStored,
    _In_ ULONG cStored,
    _In_ PGRAPHICS_DEVICE pGraphicsDevice,
    _In_ PGRAPHICS_DEVICE pgdOther)
{
    const STORED_DISPLAY *pDisplay, *pOther;
    ULONG i, j;

    for (i = 0; i < cStored && aStored[i].pGraphicsDevice != pGraphicsDevice; i++);
    for (j = 0; j < cStored && aStored[j].pGraphicsDevice != pgdOther; j++);
    if (i == cStored || j == cStored)
        return TRUE;
    pDisplay = &aStored[i];
    pOther = &aStored[j];
    return (pDisplay->bWasOn && pOther->bWasOn && pDisplay->ptWas.x == pOther->ptWas.x && pDisplay->ptWas.y == pOther->ptWas.y) ||
           (pDisplay->bAttach && pOther->bAttach && pDisplay->dm.dmPosition.x == pOther->dm.dmPosition.x &&
            pDisplay->dm.dmPosition.y == pOther->dm.dmPosition.y);
}

/* A change that stopped halfway can leave two displays at one place, a gap, or none at the origin. The main display stays */
static BOOL
UserSeparateDesktopDisplays(
    _In_reads_(cStored) const STORED_DISPLAY *aStored,
    _In_ ULONG cStored)
{
    PPDEVOBJ appdev[MULTI_LAYOUT_MAX_DISPLAYS], ppdev;
    PDEVMODEW apdm[MULTI_LAYOUT_MAX_DISPLAYS];
    RECTL arcl[MULTI_LAYOUT_MAX_DISPLAYS];
    ULONG cDev, cChanged = 0, i, j;
    LONG lRight = 0;
    BOOL bMoved = FALSE, bSuccess = TRUE;

    ASSERT(gpmdev != NULL);
    ASSERT(gDisplayBatch != DisplayBatchNone);
    cDev = gpmdev->cDev;
    if (cDev < 2 || cDev > MULTI_LAYOUT_MAX_DISPLAYS)
        return TRUE;
    for (i = 0; i < cDev; i++)
    {
        appdev[i] = gpmdev->dev[i].ppdev;
        if (appdev[i]->pGraphicsDevice == NULL || appdev[i]->pdmwDev == NULL)
            return TRUE;
        if (appdev[i]->pGraphicsDevice->StateFlags & DISPLAY_DEVICE_PRIMARY_DEVICE)
        {
            ppdev = appdev[0];
            appdev[0] = appdev[i];
            appdev[i] = ppdev;
        }
    }
    for (i = 0; i < cDev; i++)
    {
        MultiDisplayRect(appdev[i], &arcl[i]);
        lRight = max(lRight, arcl[i].right);
    }
    for (i = 1; i < cDev; i++)
    {
        for (j = 0; j < i; j++)
        {
            if (!MultiLayoutSame(&arcl[i], &arcl[j]) ||
                UserDuplicatesByChoice(aStored, cStored, appdev[i]->pGraphicsDevice, appdev[j]->pGraphicsDevice))
            {
                continue;
            }
            MultiLayoutMoveTo(&arcl[i], lRight, arcl[i].top);
            lRight = arcl[i].right;
            bMoved = TRUE;
            break;
        }
    }
    if (!bMoved && MultiLayoutValid(arcl, cDev))
        return TRUE;
    MultiLayoutClose(arcl, cDev);
    ASSERT(MultiLayoutValid(arcl, cDev));
    for (i = 0; bSuccess && i < cDev; i++)
    {
        const DEVMODEW *pdmOld = appdev[i]->pdmwDev;
        const ULONG cbMode = pdmOld->dmSize + pdmOld->dmDriverExtra;

        if (pdmOld->dmPosition.x == arcl[i].left && pdmOld->dmPosition.y == arcl[i].top)
            continue;
        apdm[cChanged] = ExAllocatePoolWithTag(PagedPool, cbMode, GDITAG_DEVMODE);
        bSuccess = apdm[cChanged] != NULL;
        if (!bSuccess)
            break;
        RtlCopyMemory(apdm[cChanged], pdmOld, cbMode);
        apdm[cChanged]->dmPosition.x = arcl[i].left;
        apdm[cChanged]->dmPosition.y = arcl[i].top;
        apdm[cChanged]->dmFields |= DM_POSITION;
        appdev[cChanged++] = appdev[i];
    }
    if (bSuccess && cChanged != 0)
        bSuccess = UserSwitchMultiDisplayMode(cChanged, appdev, apdm, NULL);
    while (cChanged-- > 0)
        ExFreePoolWithTag(apdm[cChanged], GDITAG_DEVMODE);
    if (!bSuccess)
        ERR("Could not separate the displays after a change that failed\n");
    return bSuccess;
}

/* The settings of all displays are saved once the whole change is done. bCheckOnly tells whether they can be */
static LONG
UserStoreAppliedDisplays(
    _In_reads_(cStored) const STORED_DISPLAY *aStored,
    _In_ ULONG cStored,
    _In_ DWORD flags,
    _In_ BOOL bCheckOnly)
{
    UNICODE_STRING ustrName;
    PPDEVOBJ ppdev;
    HKEY hkey;
    LONG lResult = DISP_CHANGE_SUCCESSFUL;
    ULONG i;

    for (i = 0; lResult == DISP_CHANGE_SUCCESSFUL && i < cStored; i++)
    {
        RtlInitUnicodeString(&ustrName, aStored[i].pGraphicsDevice->szWinDeviceName);
        if (bCheckOnly)
        {
            if (!NT_SUCCESS(UserOpenDisplaySettingsKey(&hkey, &ustrName, flags & CDS_GLOBAL)))
                return DISP_CHANGE_NOTUPDATED;
            ZwClose(hkey);
            continue;
        }
        ppdev = EngpGetPDEV(&ustrName);
        /* Its device was removed meanwhile */
        if (ppdev == NULL && aStored[i].bAttach)
            continue;
        lResult = UserStoreDisplayTopology(&ustrName, ppdev != NULL ? ppdev->pdmwDev : NULL, ppdev != NULL, flags);
        if (ppdev != NULL)
            PDEVOBJ_vRelease(ppdev);
    }
    return lResult;
}

static LONG
UserStoreFinishedChange(
    _In_reads_(cStored) const STORED_DISPLAY *aStored,
    _In_ ULONG cStored,
    _In_ DWORD flags,
    _In_ LONG lResult)
{
    if (lResult == DISP_CHANGE_SUCCESSFUL)
        return UserStoreAppliedDisplays(aStored, cStored, flags, FALSE);
    /* Nothing is saved that a restart would apply */
    return lResult == DISP_CHANGE_RESTART ? DISP_CHANGE_FAILED : lResult;
}

/* When displays leave one after the other, those that stay can be moved around one that leaves later */
static LONG
UserRestoreRequestedPlaces(
    _Inout_updates_(cStored) STORED_DISPLAY *aStored,
    _In_ ULONG cStored,
    _In_ DWORD flags,
    _In_opt_ PGRAPHICS_DEVICE pgdMain)
{
    STORED_DISPLAY Swap;
    UNICODE_STRING ustrName;
    PPDEVOBJ ppdev;
    LONG lResult;
    ULONG cOn = 0, i;
    BOOL bMoved = FALSE;

    for (i = 0; i < cStored; i++)
    {
        if (!aStored[i].bAttach)
            continue;
        RtlInitUnicodeString(&ustrName, aStored[i].pGraphicsDevice->szWinDeviceName);
        ppdev = EngpGetPDEV(&ustrName);
        if (ppdev != NULL)
        {
            bMoved |= ppdev->pdmwDev != NULL && (ppdev->pdmwDev->dmPosition.x != aStored[i].dm.dmPosition.x ||
                                                 ppdev->pdmwDev->dmPosition.y != aStored[i].dm.dmPosition.y);
            PDEVOBJ_vRelease(ppdev);
        }
        Swap = aStored[cOn];
        aStored[cOn++] = aStored[i];
        aStored[i] = Swap;
    }
    return bMoved && UserSwitchDesktopDisplays(aStored, cOn, flags, pgdMain, &lResult) ? lResult : DISP_CHANGE_SUCCESSFUL;
}

/* Displays that stay on the desktop change together; a display that joins or leaves does so on its own */
static LONG
UserApplyDisplayChanges(
    _Inout_updates_(cStored) STORED_DISPLAY *aStored,
    _In_ ULONG cStored,
    _In_ DWORD flags,
    _In_opt_ PGRAPHICS_DEVICE pgdMain)
{
    ULONG aPass[MULTI_LAYOUT_MAX_DISPLAYS];
    UNICODE_STRING ustrName;
    PDEVMODEW pdmOwn;
    LONG lResult = DISP_CHANGE_SUCCESSFUL, lJoined = DISP_CHANGE_SUCCESSFUL;
    LONG lDisplay;
    ULONG i, iPass;
    PPDEVOBJ ppdev;
    BOOL bLeaving = FALSE;
    const BOOL bApply = !(flags & (CDS_TEST | CDS_NORESET)), bStore = bApply && (flags & CDS_UPDATEREGISTRY);

    ASSERT(gpmdev != NULL);
    ASSERT(cStored <= MULTI_LAYOUT_MAX_DISPLAYS);
    for (i = 0; i < cStored; i++)
    {
        if (!aStored[i].bAttach || UserStoredDuplicate(aStored, cStored, i) ||
            UserDeviceListsSize(aStored[i].pGraphicsDevice, aStored[i].dm.dmPelsWidth, aStored[i].dm.dmPelsHeight) ||
            !UserCaptureOwnMode(aStored[i].pGraphicsDevice, &aStored[i].dm, &pdmOwn))
        {
            continue;
        }
        aStored[i].dm.dmPelsWidth = pdmOwn->dmPelsWidth;
        aStored[i].dm.dmPelsHeight = pdmOwn->dmPelsHeight;
        ExFreePoolWithTag(pdmOwn, GDITAG_DEVMODE);
    }
    UserCloseStoredLayout(aStored, cStored);
    if (bStore)
    {
        lResult = UserStoreAppliedDisplays(aStored, cStored, flags, TRUE);
        if (lResult != DISP_CHANGE_SUCCESSFUL)
            return lResult;
        flags &= ~CDS_UPDATEREGISTRY;
    }
    if (UserSwitchDesktopDisplays(aStored, cStored, flags, pgdMain, &lResult))
        return bStore ? UserStoreFinishedChange(aStored, cStored, flags, lResult) : lResult;

    /* Displays join the desktop before the others move or leave, so that the main display can hand over to them */
    for (i = 0; i < cStored; i++)
    {
        aPass[i] = !aStored[i].bAttach ? 2 :
                   (aStored[i].pGraphicsDevice->StateFlags & DISPLAY_DEVICE_ATTACHED_TO_DESKTOP) ? 1 : 0;
        RtlInitUnicodeString(&ustrName, aStored[i].pGraphicsDevice->szWinDeviceName);
        ppdev = EngpGetPDEV(&ustrName);
        aStored[i].bWasOn = ppdev != NULL && ppdev->pdmwDev != NULL;
        if (aStored[i].bWasOn)
            aStored[i].ptWas = ppdev->pdmwDev->dmPosition;
        if (ppdev != NULL)
            PDEVOBJ_vRelease(ppdev);
        bLeaving |= aPass[i] == 2 && aStored[i].bWasOn;
    }
    for (i = 0; i < cStored; i++)
    {
        if (aPass[i] != 0)
            continue;
        RtlInitUnicodeString(&ustrName, aStored[i].pGraphicsDevice->szWinDeviceName);
        if (!UserChangeDisplayTopology(&ustrName, &aStored[i].dm, flags, &lDisplay) || lDisplay == DISP_CHANGE_SUCCESSFUL)
            continue;
        aStored[i].bAttach = FALSE;
        if (lJoined == DISP_CHANGE_SUCCESSFUL)
            lJoined = lDisplay;
    }
    if (lJoined != DISP_CHANGE_SUCCESSFUL)
    {
        /* The others stay and close up for now. When one was to leave, all stay where they are */
        if (!bApply)
            return lJoined;
        if (!bLeaving)
            UserCloseStoredLayout(aStored, cStored);
        for (i = 0; i < cStored; i++)
            aPass[i] = aStored[i].bAttach && !bLeaving ? 1 : 3;
    }
    for (iPass = 1; iPass < 3; iPass++)
    {
        for (i = 0; lResult == DISP_CHANGE_SUCCESSFUL && i < cStored; i++)
        {
            if (aPass[i] != iPass)
                continue;
            RtlInitUnicodeString(&ustrName, aStored[i].pGraphicsDevice->szWinDeviceName);
            if (UserChangeDisplayTopology(&ustrName, &aStored[i].dm, flags, &lDisplay))
                lResult = lDisplay;
        }
    }
    if (bApply && bLeaving && lResult == DISP_CHANGE_SUCCESSFUL && lJoined == DISP_CHANGE_SUCCESSFUL)
        lResult = UserRestoreRequestedPlaces(aStored, cStored, flags, pgdMain);
    if (bApply && !UserSeparateDesktopDisplays(aStored, cStored) && lResult == DISP_CHANGE_SUCCESSFUL)
        lResult = DISP_CHANGE_FAILED;
    if (lJoined != DISP_CHANGE_SUCCESSFUL)
        lResult = lJoined;
    if (lResult == DISP_CHANGE_SUCCESSFUL)
        UserKeepMainDisplay(pgdMain, flags);
    if (!bStore)
        return lResult;
    /* What is saved decides about the displays that left, not this session */
    for (i = 0; i < cStored; i++)
        aStored[i].pGraphicsDevice->bLeftThisSession = FALSE;
    return UserStoreFinishedChange(aStored, cStored, flags, lResult);
}

static LONG
UserApplyDisplaySettings(
    _Inout_updates_(cStored) STORED_DISPLAY *aStored,
    _In_ ULONG cStored,
    _In_ DWORD flags,
    _In_opt_ PGRAPHICS_DEVICE pgdMain)
{
    PUSER_WINDOW_MONITOR pWindows;
    WORD OrigBC = gpsi->BitCount;
    BOOL bChanged;
    LONG lResult;

    ASSERT(gDisplayBatch == DisplayBatchNone);
    UserBeginDisplayJoin(flags);
    pWindows = UserListWindowMonitors();
    gDisplayBatch = DisplayBatchOpen;
    lResult = UserApplyDisplayChanges(aStored, cStored, flags, pgdMain);
    ASSERT(gDisplayBatch != DisplayBatchNone);
    bChanged = gDisplayBatch == DisplayBatchChanged;
    gDisplayBatch = DisplayBatchNone;
    if (lResult != DISP_CHANGE_SUCCESSFUL)
        gbDisplayMoveFailed |= bChanged;
    else if (!(flags & (CDS_TEST | CDS_NORESET)))
        gbDisplayMoveFailed = FALSE;
    UserEndDisplayJoin();
    if (bChanged)
    {
        UserShowChangedDesktop(pWindows, OrigBC);
        UserReturnDepartedWindows();
    }
    else if (pWindows != NULL)
    {
        ExFreePoolWithTag(pWindows, USERTAG_WINDOWLIST);
    }
    return lResult;
}

/* A display that duplicates the main one and has no settings of its own goes on duplicating it */
static ULONG
UserStoreDuplicatesOfMain(
    _Inout_updates_(MULTI_LAYOUT_MAX_DISPLAYS) STORED_DISPLAY *aStored,
    _In_ ULONG cStored)
{
    PGRAPHICS_DEVICE pGraphicsDevice;
    DEVMODEW *pdmMain = NULL;
    PPDEVOBJ ppdevMain;
    ULONG i, j, cResult = cStored;

    if (gpmdev->cDev < 2)
        return cStored;
    ppdevMain = MultiPrimaryDisplay(gpmdev);
    for (i = 0; i < cStored; i++)
    {
        if (aStored[i].bAttach && aStored[i].pGraphicsDevice == ppdevMain->pGraphicsDevice)
            pdmMain = &aStored[i].dm;
    }
    for (i = 0; pdmMain != NULL && i < gpmdev->cDev && cResult < MULTI_LAYOUT_MAX_DISPLAYS; i++)
    {
        pGraphicsDevice = gpmdev->dev[i].ppdev->pGraphicsDevice;
        for (j = 0; j < cStored && aStored[j].pGraphicsDevice != pGraphicsDevice; j++);
        if (j < cStored || !UserIsDuplicateOf(gpmdev->dev[i].ppdev, ppdevMain))
            continue;
        RtlZeroMemory(&aStored[cResult], sizeof(aStored[cResult]));
        aStored[cResult].pGraphicsDevice = pGraphicsDevice;
        aStored[cResult].bAttach = TRUE;
        aStored[cResult].dm.dmSize = sizeof(aStored[cResult].dm);
        aStored[cResult].dm.dmFields = DM_PELSWIDTH | DM_PELSHEIGHT | DM_BITSPERPEL | DM_POSITION;
        aStored[cResult].dm.dmPelsWidth = pdmMain->dmPelsWidth;
        aStored[cResult].dm.dmPelsHeight = pdmMain->dmPelsHeight;
        aStored[cResult].dm.dmBitsPerPel = gpmdev->dev[i].ppdev->pdmwDev->dmBitsPerPel;
        if (pdmMain->dmFields & DM_DISPLAYORIENTATION)
            UserKeepOrientation(&aStored[cResult].dm, pdmMain);
        if (pdmMain->dmFields & DM_POSITION)
            aStored[cResult].dm.dmPosition = pdmMain->dmPosition;
        cResult++;
    }
    return cResult;
}

/* A display of the desktop that nobody arranged has no settings of its own, and keeps the mode and the place it has */
static ULONG
UserStoreUnarrangedDisplays(
    _Inout_updates_(MULTI_LAYOUT_MAX_DISPLAYS) STORED_DISPLAY *aStored,
    _In_ ULONG cStored)
{
    PPDEVOBJ ppdev;
    DEVMODEW *pdm;
    RECTL rcl;
    ULONG i, j;

    ASSERT(gpmdev != NULL);
    ASSERT(cStored <= MULTI_LAYOUT_MAX_DISPLAYS);
    for (i = 0; i < gpmdev->cDev && cStored < MULTI_LAYOUT_MAX_DISPLAYS; i++)
    {
        ppdev = gpmdev->dev[i].ppdev;
        for (j = 0; j < cStored && aStored[j].pGraphicsDevice != ppdev->pGraphicsDevice; j++);
        if (j < cStored || ppdev->pGraphicsDevice == NULL || ppdev->pdmwDev == NULL)
            continue;
        MultiDisplayRect(ppdev, &rcl);
        RtlZeroMemory(&aStored[cStored], sizeof(aStored[cStored]));
        aStored[cStored].pGraphicsDevice = ppdev->pGraphicsDevice;
        aStored[cStored].bAttach = TRUE;
        pdm = &aStored[cStored].dm;
        pdm->dmSize = sizeof(*pdm);
        pdm->dmFields = DM_PELSWIDTH | DM_PELSHEIGHT | DM_BITSPERPEL | DM_DISPLAYFREQUENCY | DM_POSITION;
        pdm->dmPelsWidth = ppdev->pdmwDev->dmPelsWidth;
        pdm->dmPelsHeight = ppdev->pdmwDev->dmPelsHeight;
        pdm->dmBitsPerPel = ppdev->pdmwDev->dmBitsPerPel;
        pdm->dmDisplayFrequency = ppdev->pdmwDev->dmDisplayFrequency;
        pdm->dmPosition.x = rcl.left;
        pdm->dmPosition.y = rcl.top;
        UserKeepOrientation(pdm, ppdev->pdmwDev);
        /* Two displays that share a place since a move failed do not duplicate each other */
        for (j = 0; gbDisplayMoveFailed && j < cStored; j++)
        {
            if (aStored[j].bAttach && (aStored[j].dm.dmFields & DM_POSITION) &&
                aStored[j].dm.dmPosition.x == pdm->dmPosition.x && aStored[j].dm.dmPosition.y == pdm->dmPosition.y)
            {
                pdm->dmFields &= ~DM_POSITION;
            }
        }
        if (!(pdm->dmFields & DM_POSITION))
            UserPlaceJoiningDisplay(aStored, cStored + 1, cStored);
        cStored++;
    }
    return cStored;
}

/* The layout a set of displays had when a monitor of it was unplugged; the ones that had a monitor and were kept off the
 * desktop belong to the set too */
typedef struct _USER_DISPLAY_LAYOUT
{
    ULONG cDisplays;
    ULONG iMain;
    BOOL bChosen;
    ULONG cOff;
    WCHAR aszOff[MULTI_LAYOUT_MAX_DISPLAYS][CCHDEVICENAME / 2];
    struct
    {
        WCHAR szWinDeviceName[CCHDEVICENAME / 2];
        DEVMODEW dm;
    } aDisplay[MULTI_LAYOUT_MAX_DISPLAYS];
} USER_DISPLAY_LAYOUT, *PUSER_DISPLAY_LAYOUT;

static PUSER_DISPLAY_LAYOUT gapDisplayLayouts[8];
static ULONG giNextDisplayLayout;
static ULONG gcDisplayChoices;
/* Whether the displays in use are the user's choice, and not what was left when monitors went or at start */
static BOOL gbDisplaysChosen;

static ULONG
UserDisplayOfLayout(
    _In_ const USER_DISPLAY_LAYOUT *pLayout,
    _In_ PGRAPHICS_DEVICE pGraphicsDevice)
{
    ULONG i;

    ASSERT(pLayout->cDisplays <= MULTI_LAYOUT_MAX_DISPLAYS);
    for (i = 0; i < pLayout->cDisplays && wcscmp(pLayout->aDisplay[i].szWinDeviceName, pGraphicsDevice->szWinDeviceName) != 0; i++);
    return i;
}

static BOOL
UserLayoutHasDisplay(
    _In_ const USER_DISPLAY_LAYOUT *pLayout,
    _In_ PCWSTR pszWinDeviceName,
    _In_ BOOL bOnDesktopOnly)
{
    ULONG i;

    for (i = 0; i < pLayout->cDisplays; i++)
    {
        if (wcscmp(pLayout->aDisplay[i].szWinDeviceName, pszWinDeviceName) == 0)
            return TRUE;
    }
    for (i = 0; !bOnDesktopOnly && i < pLayout->cOff; i++)
    {
        if (wcscmp(pLayout->aszOff[i], pszWinDeviceName) == 0)
            return TRUE;
    }
    return FALSE;
}

static BOOL
UserSameLayoutDisplays(
    _In_ const USER_DISPLAY_LAYOUT *pLayout,
    _In_ const USER_DISPLAY_LAYOUT *pOther,
    _In_ BOOL bOnDesktopOnly)
{
    ULONG i;

    if (pLayout->cDisplays + (bOnDesktopOnly ? 0 : pLayout->cOff) != pOther->cDisplays + (bOnDesktopOnly ? 0 : pOther->cOff))
        return FALSE;
    for (i = 0; i < pLayout->cDisplays; i++)
    {
        if (!UserLayoutHasDisplay(pOther, pLayout->aDisplay[i].szWinDeviceName, bOnDesktopOnly))
            return FALSE;
    }
    for (i = 0; !bOnDesktopOnly && i < pLayout->cOff; i++)
    {
        if (!UserLayoutHasDisplay(pOther, pLayout->aszOff[i], FALSE))
            return FALSE;
    }
    return TRUE;
}

/* Whether the displays that have a monitor now are the ones of the layout */
static BOOL
UserLayoutOfConnectedDisplays(
    _In_ const USER_DISPLAY_LAYOUT *pLayout)
{
    PGRAPHICS_DEVICE pGraphicsDevice;
    PPDEVOBJ ppdevMain;
    ULONG i, cConnected = 0;

    ASSERT(gpmdev != NULL);
    ppdevMain = MultiPrimaryDisplay(gpmdev);
    for (i = 0; (pGraphicsDevice = EngpFindGraphicsDevice(NULL, i)) != NULL; i++)
    {
        if ((!(pGraphicsDevice->StateFlags & DISPLAY_DEVICE_ATTACHED_TO_DESKTOP) &&
             !UserIsExternalDisplay(pGraphicsDevice, ppdevMain)) ||
            EngpDisplayLostMonitor(pGraphicsDevice, NULL))
        {
            continue;
        }
        if (!UserLayoutHasDisplay(pLayout, pGraphicsDevice->szWinDeviceName, FALSE))
            return FALSE;
        cConnected++;
    }
    return cConnected == pLayout->cDisplays + pLayout->cOff;
}

static VOID
UserFreeDisplayLayout(
    _In_ ULONG iSlot)
{
    ASSERT(iSlot < RTL_NUMBER_OF(gapDisplayLayouts));
    ASSERT(gapDisplayLayouts[iSlot] != NULL);
    ExFreePoolWithTag(gapDisplayLayouts[iSlot], USERTAG_DISPLAYINFO);
    gapDisplayLayouts[iSlot] = NULL;
}

/* A display that was kept off can take the desktop when a monitor is known to be there */
static BOOL
UserDisplayHasMonitor(
    _In_ PGRAPHICS_DEVICE pGraphicsDevice)
{
    return !EngpDisplayLostMonitor(pGraphicsDevice, NULL) &&
           (EngpAnswersMonitorQuery(pGraphicsDevice) || ReadULongAcquire(&pGraphicsDevice->dwMonCnt) != 0);
}

/* What the user chooses for the displays that are connected replaces what was remembered for them. While all that are saved
 * on are away, it says nothing about them. */
static VOID
UserForgetConnectedLayout(VOID)
{
    PGRAPHICS_DEVICE pGraphicsDevice;
    PPDEVOBJ ppdevMain;
    ULONG i, iSlot;

    ASSERT(UserIsEnteredExclusive());
    gcDisplayChoices++;
    ppdevMain = gpmdev != NULL ? MultiPrimaryDisplay(gpmdev) : NULL;
    for (i = 0; ppdevMain != NULL && (pGraphicsDevice = EngpFindGraphicsDevice(NULL, i)) != NULL; i++)
    {
        if (((pGraphicsDevice->StateFlags & DISPLAY_DEVICE_ATTACHED_TO_DESKTOP)
                 ? !EngpDisplayLostMonitor(pGraphicsDevice, NULL)
                 : UserIsExternalDisplay(pGraphicsDevice, ppdevMain) && UserDisplayHasMonitor(pGraphicsDevice)) &&
            !EngpIsSavedOffDesktop(pGraphicsDevice))
        {
            gbDisplaysChosen = TRUE;
        }
    }
    for (iSlot = 0; gpmdev != NULL && iSlot < RTL_NUMBER_OF(gapDisplayLayouts); iSlot++)
    {
        if (gapDisplayLayouts[iSlot] != NULL && UserLayoutOfConnectedDisplays(gapDisplayLayouts[iSlot]))
            UserFreeDisplayLayout(iSlot);
    }
}

/* Takes the layout. One that is there for the same displays is still to come back when only one display is on the desktop,
 * which then stands in for others; a new one of several displays replaces it */
static VOID
UserKeepDisplayLayout(
    _In_ PUSER_DISPLAY_LAYOUT pLayout)
{
    const USER_DISPLAY_LAYOUT *pOld;
    ULONG iSlot, iFree = RTL_NUMBER_OF(gapDisplayLayouts);

    ASSERT(UserIsEnteredExclusive());
    ASSERT(pLayout->cDisplays > 1 || pLayout->cOff != 0);
    ASSERT(pLayout->iMain < pLayout->cDisplays);
    for (iSlot = 0; iSlot < RTL_NUMBER_OF(gapDisplayLayouts); iSlot++)
    {
        pOld = gapDisplayLayouts[iSlot];
        if (pOld != NULL && pLayout->cDisplays == 1 && UserSameLayoutDisplays(pLayout, pOld, FALSE))
        {
            ExFreePoolWithTag(pLayout, USERTAG_DISPLAYINFO);
            return;
        }
    }
    for (iSlot = 0; iSlot < RTL_NUMBER_OF(gapDisplayLayouts); iSlot++)
    {
        pOld = gapDisplayLayouts[iSlot];
        if (pOld != NULL && (UserSameLayoutDisplays(pLayout, pOld, FALSE) ||
                             (pLayout->cDisplays > 1 && UserSameLayoutDisplays(pLayout, pOld, TRUE))))
        {
            UserFreeDisplayLayout(iSlot);
        }
        if (gapDisplayLayouts[iSlot] == NULL && iFree == RTL_NUMBER_OF(gapDisplayLayouts))
            iFree = iSlot;
    }
    if (iFree == RTL_NUMBER_OF(gapDisplayLayouts))
    {
        iFree = giNextDisplayLayout;
        giNextDisplayLayout = (giNextDisplayLayout + 1) % RTL_NUMBER_OF(gapDisplayLayouts);
        UserFreeDisplayLayout(iFree);
    }
    gapDisplayLayouts[iFree] = pLayout;
}

static VOID
UserRememberDisplayLayout(VOID)
{
    PUSER_DISPLAY_LAYOUT pLayout;
    PGRAPHICS_DEVICE pGraphicsDevice;
    PPDEVOBJ ppdev, ppdevMain;
    RECTL rcl;
    ULONG i;

    ASSERT(gpmdev != NULL);
    ASSERT(gpmdev->cDev >= 1);
    ASSERT(gpmdev->cDev <= MULTI_LAYOUT_MAX_DISPLAYS);
    ppdevMain = MultiPrimaryDisplay(gpmdev);
    pLayout = ExAllocatePoolZero(PagedPool, sizeof(*pLayout), USERTAG_DISPLAYINFO);
    if (pLayout == NULL)
        return;
    for (i = 0; i < gpmdev->cDev; i++)
    {
        ppdev = gpmdev->dev[i].ppdev;
        pGraphicsDevice = ppdev->pGraphicsDevice;
        if (pGraphicsDevice == NULL || ppdev->pdmwDev == NULL)
        {
            ExFreePoolWithTag(pLayout, USERTAG_DISPLAYINFO);
            return;
        }
        C_ASSERT(sizeof(pLayout->aDisplay[i].szWinDeviceName) == sizeof(pGraphicsDevice->szWinDeviceName));
        RtlCopyMemory(pLayout->aDisplay[i].szWinDeviceName, pGraphicsDevice->szWinDeviceName,
                      sizeof(pLayout->aDisplay[i].szWinDeviceName));
        RtlCopyMemory(&pLayout->aDisplay[i].dm, ppdev->pdmwDev, min(ppdev->pdmwDev->dmSize, sizeof(DEVMODEW)));
        MultiDisplayRect(ppdev, &rcl);
        pLayout->aDisplay[i].dm.dmSize = sizeof(DEVMODEW);
        pLayout->aDisplay[i].dm.dmDriverExtra = 0;
        /* The only display can still have the place it had beside others */
        pLayout->aDisplay[i].dm.dmPosition.x = gpmdev->cDev == 1 ? 0 : rcl.left;
        pLayout->aDisplay[i].dm.dmPosition.y = gpmdev->cDev == 1 ? 0 : rcl.top;
        pLayout->aDisplay[i].dm.dmFields |= DM_PELSWIDTH | DM_PELSHEIGHT | DM_POSITION;
        if (pGraphicsDevice->StateFlags & DISPLAY_DEVICE_PRIMARY_DEVICE)
            ppdevMain = ppdev;
    }
    pLayout->cDisplays = gpmdev->cDev;
    for (i = 0; i < gpmdev->cDev && gpmdev->dev[i].ppdev != ppdevMain; i++);
    ASSERT(i < gpmdev->cDev);
    pLayout->iMain = i;
    pLayout->bChosen = gbDisplaysChosen;

    for (i = 0; (pGraphicsDevice = EngpFindGraphicsDevice(NULL, i)) != NULL; i++)
    {
        if (!UserIsExternalDisplay(pGraphicsDevice, ppdevMain) || EngpDisplayLostMonitor(pGraphicsDevice, NULL))
            continue;
        /* One that is about to join was not kept off, so nobody arranged this set of displays yet */
        if (UserDetachedDisplayRejoins(pGraphicsDevice) || pLayout->cDisplays + pLayout->cOff == MULTI_LAYOUT_MAX_DISPLAYS)
        {
            pLayout->cOff = 0;
            break;
        }
        RtlCopyMemory(pLayout->aszOff[pLayout->cOff++], pGraphicsDevice->szWinDeviceName, sizeof(pLayout->aszOff[0]));
    }
    if (pLayout->cDisplays == 1 && pLayout->cOff == 0)
        ExFreePoolWithTag(pLayout, USERTAG_DISPLAYINFO);
    else
        UserKeepDisplayLayout(pLayout);
}

/* A display that just came back lists no modes until its source is on the desktop */
static BOOL
UserReturningDisplayListsSize(
    _In_ PGRAPHICS_DEVICE pGraphicsDevice,
    _In_ const DEVMODEW *pdm)
{
    if (!(pGraphicsDevice->StateFlags & DISPLAY_DEVICE_ATTACHED_TO_DESKTOP))
        (VOID)UserListJoiningModes(pGraphicsDevice);
    return UserDeviceListsSize(pGraphicsDevice, pdm->dmPelsWidth, pdm->dmPelsHeight);
}

/* The place of a new display takes only the desktop into account, not the others that join with it; one that duplicates the
 * main display shares its place on purpose */
static VOID
UserSeparateNewDisplays(
    _Inout_updates_(cStored) STORED_DISPLAY *aStored,
    _In_ ULONG cStored)
{
    DEVMODEW *pdm;
    ULONG i, j;

    for (i = 0; i < cStored; i++)
    {
        pdm = &aStored[i].dm;
        if (!aStored[i].bNew || (pdm->dmPosition.x == 0 && pdm->dmPosition.y == 0))
            continue;
        ASSERT(aStored[i].bAttach && (pdm->dmFields & DM_POSITION));
        for (j = 0; j < cStored; j++)
        {
            if (aStored[j].bAttach && (j < i || !aStored[j].bNew) && (aStored[j].dm.dmFields & DM_POSITION) &&
                aStored[j].dm.dmPosition.x == pdm->dmPosition.x && aStored[j].dm.dmPosition.y == pdm->dmPosition.y)
            {
                pdm->dmFields &= ~DM_POSITION;
                UserPlaceJoiningDisplay(aStored, cStored, i);
                break;
            }
        }
    }
}

/* Displays that were on one desktop before take the modes, the places and the main display they had there */
static PGRAPHICS_DEVICE
UserRecallDisplayLayout(
    _Inout_updates_(cStored) STORED_DISPLAY *aStored,
    _In_ ULONG cStored)
{
    STORED_DISPLAY *aRecalled;
    const USER_DISPLAY_LAYOUT *pLayout;
    PGRAPHICS_DEVICE pgdMain = NULL;
    ULONG i, iSlot, iDisplay, cAttached = 0;

    ASSERT(cStored <= MULTI_LAYOUT_MAX_DISPLAYS);
    for (i = 0; i < cStored; i++)
        cAttached += aStored[i].bAttach ? 1 : 0;
    aRecalled = ExAllocatePoolWithTag(PagedPool, MULTI_LAYOUT_MAX_DISPLAYS * sizeof(*aRecalled), USERTAG_DISPLAYINFO);
    if (aRecalled == NULL)
        return NULL;
    for (iSlot = 0; pgdMain == NULL && iSlot < RTL_NUMBER_OF(gapDisplayLayouts); iSlot++)
    {
        pLayout = gapDisplayLayouts[iSlot];
        if (pLayout == NULL || pLayout->cDisplays != cAttached)
            continue;
        RtlCopyMemory(aRecalled, aStored, cStored * sizeof(*aRecalled));
        for (i = 0; i < cStored; i++)
        {
            if (!aRecalled[i].bAttach)
                continue;
            iDisplay = UserDisplayOfLayout(pLayout, aRecalled[i].pGraphicsDevice);
            if (iDisplay == pLayout->cDisplays)
                break;
            aRecalled[i].dm = pLayout->aDisplay[iDisplay].dm;
            if (iDisplay == pLayout->iMain)
                pgdMain = aRecalled[i].pGraphicsDevice;
        }
        if (i < cStored)
        {
            pgdMain = NULL;
            continue;
        }
        ASSERT(pgdMain != NULL);
        /* Another monitor on the same output may lack the mode */
        for (i = 0; i < cStored; i++)
        {
            if (aRecalled[i].bAttach && !UserStoredDuplicate(aRecalled, cStored, i) &&
                !UserReturningDisplayListsSize(aRecalled[i].pGraphicsDevice, &aRecalled[i].dm))
            {
                pgdMain = NULL;
            }
        }
        if (pgdMain != NULL)
            RtlCopyMemory(aStored, aRecalled, cStored * sizeof(*aRecalled));
    }
    ExFreePoolWithTag(aRecalled, USERTAG_DISPLAYINFO);
    return pgdMain;
}

static VOID
UserBeginDisplayJoin(
    _In_ DWORD flags)
{
    PGRAPHICS_DEVICE pGraphicsDevice;
    ULONG i;

    if (flags & CDS_TEST)
        return;
    ASSERT(UserIsEnteredExclusive());
    ASSERT(gpDisplayJoinThread == NULL || gpDisplayJoinThread == KeGetCurrentThread());
    if (gpDisplayJoinThread != NULL)
        return;
    for (i = 0; (pGraphicsDevice = EngpFindGraphicsDevice(NULL, i)) != NULL; i++)
    {
        pGraphicsDevice->bEventTried = ReadAcquire(&pGraphicsDevice->lMonitorEvent) == MONITOR_EVENT_TRIED;
        ASSERT(!pGraphicsDevice->bSourceOnToJoin);
        /* The session that has the console decides about the outputs */
        if (!gbConsoleSession)
            pGraphicsDevice->bSourceLeftOn = FALSE;
    }
    InterlockedExchange(&gDisplayJoinEvents, 0);
    InterlockedExchangePointer((PVOID volatile *)&gpDisplayJoinThread, KeGetCurrentThread());
}

/* A source that went on for a display that could not join goes off again. The join ends before the changed desktop is
 * shown, which gives up the user lock, so that later calls find it ended. */
static VOID
UserEndDisplayJoin(VOID)
{
    PGRAPHICS_DEVICE pGraphicsDevice;
    UNICODE_STRING ustrName;
    PPDEVOBJ ppdev;
    LONG lEvent;
    ULONG i;
    BOOL bSwitchedOff = FALSE, bJoining, bSeen;

    if (gpDisplayJoinThread == NULL)
        return;
    ASSERT(UserIsEnteredExclusive());
    ASSERT(gpDisplayJoinThread == KeGetCurrentThread());
    for (i = 0; (pGraphicsDevice = EngpFindGraphicsDevice(NULL, i)) != NULL; i++)
    {
        bJoining = pGraphicsDevice->bSourceOnToJoin;
        if (!bJoining && !pGraphicsDevice->bSourceLeftOn)
            continue;
        pGraphicsDevice->bSourceOnToJoin = FALSE;
        RtlInitUnicodeString(&ustrName, pGraphicsDevice->szWinDeviceName);
        ppdev = EngpGetPDEV(&ustrName);
        if (ppdev != NULL)
        {
            PDEVOBJ_vRelease(ppdev);
            continue;
        }
        lEvent = ReadAcquire(&pGraphicsDevice->lMonitorEvent);
        bSeen = pGraphicsDevice->bMonitorSeen;
        (VOID)UserSetDisplayOnDesktop(pGraphicsDevice, FALSE);
        /* A monitor that came after the try of its display is new below */
        pGraphicsDevice->bMonitorSeen = bSeen && pGraphicsDevice->bMonitorSeen;
        /* A display that this join did not try still needs an event from before */
        if (bJoining || lEvent == 0)
            InterlockedExchange(&pGraphicsDevice->lMonitorEvent, 0);
        bSwitchedOff |= bJoining;
    }
    /* What the join announced does not make an event new again, or a display that cannot join is tried without end */
    for (i = 0; (pGraphicsDevice = EngpFindGraphicsDevice(NULL, i)) != NULL; i++)
    {
        if (pGraphicsDevice->bEventTried)
            InterlockedCompareExchange(&pGraphicsDevice->lMonitorEvent, MONITOR_EVENT_TRIED, MONITOR_EVENT_NEW);
    }
    InterlockedExchangePointer((PVOID volatile *)&gpDisplayJoinThread, NULL);
    /* After a failed join, only a monitor that came meanwhile makes the displays try again */
    if (InterlockedExchange(&gDisplayJoinEvents, 0) != 0 && (!bSwitchedOff || UserHasNewDetachedDisplay(TRUE)))
        UserQueueDisplayConfigurationUpdate();
}

/* As at boot, a display takes the closest mode when its monitor does not list the stored one */
static VOID
UserFitJoiningMode(
    _Inout_ STORED_DISPLAY *pStored)
{
    PDEVMODEW pdm;

    ASSERT(pStored->bAttach);
    (VOID)UserListJoiningModes(pStored->pGraphicsDevice);
    if (LDEVOBJ_bProbeAndCaptureDevmode(pStored->pGraphicsDevice, &pStored->dm, &pdm, FALSE))
    {
        ExFreePoolWithTag(pdm, GDITAG_DEVMODE);
        return;
    }
    if (!LDEVOBJ_bProbeAndCaptureDevmode(pStored->pGraphicsDevice, &pStored->dm, &pdm, TRUE))
        return;
    pStored->dm.dmBitsPerPel = pdm->dmBitsPerPel;
    pStored->dm.dmPelsWidth = pdm->dmPelsWidth;
    pStored->dm.dmPelsHeight = pdm->dmPelsHeight;
    pStored->dm.dmDisplayFrequency = pdm->dmDisplayFrequency;
    UserKeepOrientation(&pStored->dm, pdm);
    ExFreePoolWithTag(pdm, GDITAG_DEVMODE);
}

/* The list has the rate of the mode in use only while that mode is in use */
static VOID
UserFitStoredRate(
    _In_ PGRAPHICS_DEVICE pGraphicsDevice,
    _Inout_ PDEVMODEW pdm)
{
    PDEVMODEW pdmListed;

    if (!(pdm->dmFields & DM_DISPLAYFREQUENCY) || !UserDeviceListsSize(pGraphicsDevice, pdm->dmPelsWidth, pdm->dmPelsHeight) ||
        !LDEVOBJ_bProbeAndCaptureDevmode(pGraphicsDevice, pdm, &pdmListed, TRUE))
    {
        return;
    }
    if (pdmListed->dmPelsWidth == pdm->dmPelsWidth && pdmListed->dmPelsHeight == pdm->dmPelsHeight)
        pdm->dmDisplayFrequency = pdmListed->dmDisplayFrequency;
    ExFreePoolWithTag(pdmListed, GDITAG_DEVMODE);
}

/* The driver stores a mode and the origin for a display that nobody arranged. Such a display keeps the place it has, or
 * gets that of a new one */
static NTSTATUS
UserEnumArrangedDisplaySettings(
    _In_ PGRAPHICS_DEVICE pGraphicsDevice,
    _In_opt_ PPDEVOBJ ppdev,
    _In_ BOOL bDefaultMode,
    _Out_ PDEVMODEW pdm)
{
    UNICODE_STRING ustrName;
    NTSTATUS Status;
    BOOL bNoSize;

    ASSERT(gpmdev != NULL);
    RtlInitUnicodeString(&ustrName, pGraphicsDevice->szWinDeviceName);
    Status = UserEnumRegistryDisplaySettings(&ustrName, pdm);
    if (!NT_SUCCESS(Status))
        return Status;
    if (ppdev != NULL)
        PDEVOBJ_vRefreshModeList(ppdev);
    bNoSize = pdm->dmPelsWidth == 0 || pdm->dmPelsHeight == 0;
    /* As on Windows 11, a stored place without a size counts as no settings, unless the user took the display off */
    if (EngpHasSavedDisplayAttach(pGraphicsDevice) &&
        (ppdev == NULL || !bNoSize || !bDefaultMode || EngpIsSavedOffDesktop(pGraphicsDevice)))
    {
        if (ppdev != NULL)
            UserFitStoredRate(pGraphicsDevice, pdm);
        return Status;
    }
    if (ppdev == NULL)
    {
        pdm->dmSize = sizeof(*pdm);
        (VOID)MDEVOBJ_bNewDisplayMode(gpmdev, pGraphicsDevice, pdm);
    }
    else if (ppdev->pdmwDev != NULL)
    {
        /* The driver stores no size for an output that was never on. That does not turn a display off that is on */
        if (bNoSize && bDefaultMode && !UserDefaultDisplayMode(pGraphicsDevice, TRUE, pdm))
        {
            RtlCopyMemory(pdm, ppdev->pdmwDev, FIELD_OFFSET(DEVMODEW, dmICMMethod));
            pdm->dmSize = sizeof(*pdm);
            pdm->dmDriverExtra = 0;
        }
        pdm->dmPosition = ppdev->pdmwDev->dmPosition;
        pdm->dmFields |= DM_POSITION;
        UserFitStoredRate(pGraphicsDevice, pdm);
    }
    return Status;
}

/* Whether the only display of the desktop is saved off it and holds it for one that is saved on, whose monitor is there now */
static BOOL
UserDisplayStandsIn(VOID)
{
    PGRAPHICS_DEVICE pGraphicsDevice;
    BOOL bSavedReturns = FALSE;
    ULONG i;

    ASSERT(gpmdev != NULL);
    if (gbDisplaysChosen || gpmdev->cDev != 1 || gpmdev->ppdevGlobal->pGraphicsDevice == NULL ||
        !EngpIsSavedOffDesktop(gpmdev->ppdevGlobal->pGraphicsDevice))
    {
        return FALSE;
    }
    for (i = 0; (pGraphicsDevice = EngpFindGraphicsDevice(NULL, i)) != NULL; i++)
    {
        if (pGraphicsDevice->StateFlags & DISPLAY_DEVICE_ATTACHED_TO_DESKTOP)
            continue;
        /* The user keeps a display off that is saved on. One that is saved off left when another took over from it */
        if (!EngpIsSavedOffDesktop(pGraphicsDevice) && EngpIsKeptOffForSession(pGraphicsDevice))
            return FALSE;
        bSavedReturns |= UserDetachedDisplayRejoins(pGraphicsDevice) && !EngpIsNewDisplay(pGraphicsDevice);
    }
    return bSavedReturns;
}

/* Applies the stored settings of each display: a mode or position change, or a display joining the desktop */
static LONG
UserApplyStoredDisplaySettings(
    _In_ DWORD flags,
    _In_ BOOL bKeepSessionDetach)
{
    STORED_DISPLAY *aStored;
    PGRAPHICS_DEVICE pGraphicsDevice, pgdMain = NULL;
    UNICODE_STRING ustrName;
    PPDEVOBJ ppdev;
    LONG lResult;
    ULONG i, cStored = 0;
    BOOL bMainLeaves;

    ASSERT(gpmdev != NULL);
    aStored = ExAllocatePoolZero(PagedPool, MULTI_LAYOUT_MAX_DISPLAYS * sizeof(*aStored), USERTAG_DISPLAYINFO);
    if (aStored == NULL)
        return DISP_CHANGE_FAILED;
    bMainLeaves = !bKeepSessionDetach || UserDisplayStandsIn();
    UserBeginDisplayJoin(flags);
    for (i = 0; cStored < MULTI_LAYOUT_MAX_DISPLAYS && (pGraphicsDevice = EngpFindGraphicsDevice(NULL, i)) != NULL; i++)
    {
        STORED_DISPLAY *pStored = &aStored[cStored];

        if (pGraphicsDevice->StateFlags & DISPLAY_DEVICE_MIRRORING_DRIVER)
            continue;
        RtlInitUnicodeString(&ustrName, pGraphicsDevice->szWinDeviceName);
        ppdev = EngpGetPDEV(&ustrName);
        if (ppdev != NULL)
            PDEVOBJ_vRelease(ppdev);
        pStored->pGraphicsDevice = pGraphicsDevice;
        pStored->dm.dmSize = sizeof(pStored->dm);
        /* A monitor that comes or goes takes the main display off the desktop only when that one stands in for it */
        if (((pGraphicsDevice->StateFlags & DISPLAY_DEVICE_PRIMARY_DEVICE)
                 ? bMainLeaves && EngpIsSavedOffDesktop(pGraphicsDevice) : !EngpIsDisplayAttached(pGraphicsDevice)) ||
            (bKeepSessionDetach && ppdev == NULL &&
             (EngpIsKeptOffForSession(pGraphicsDevice) || EngpDisplayLostMonitor(pGraphicsDevice, NULL))))
        {
            if (ppdev == NULL)
                continue;
            pStored->dm.dmFields = DM_PELSWIDTH | DM_PELSHEIGHT;
            cStored++;
            continue;
        }
        pStored->bNew = ppdev == NULL && !EngpHasSavedDisplayAttach(pGraphicsDevice);
        if (!NT_SUCCESS(UserEnumArrangedDisplaySettings(pGraphicsDevice, ppdev, !bKeepSessionDetach, &pStored->dm)) ||
            (pStored->dm.dmFields & (DM_PELSWIDTH | DM_PELSHEIGHT)) != (DM_PELSWIDTH | DM_PELSHEIGHT) ||
            pStored->dm.dmPelsWidth == 0 || pStored->dm.dmPelsHeight == 0)
        {
            RtlZeroMemory(&pStored->dm, sizeof(pStored->dm));
            pStored->dm.dmSize = sizeof(pStored->dm);
            if (ppdev != NULL || !UserNewDisplayMode(pGraphicsDevice, &pStored->dm))
                continue;
            pStored->bNew = TRUE;
        }
        pStored->bAttach = TRUE;
        cStored++;
    }
    if (!gbDisplayMoveFailed)
        cStored = UserStoreDuplicatesOfMain(aStored, cStored);
    cStored = UserStoreUnarrangedDisplays(aStored, cStored);
    UserSeparateNewDisplays(aStored, cStored);
    if (bKeepSessionDetach)
        pgdMain = UserRecallDisplayLayout(aStored, cStored);
    for (i = 0; bKeepSessionDetach && i < cStored; i++)
    {
        if (!(aStored[i].pGraphicsDevice->StateFlags & DISPLAY_DEVICE_ATTACHED_TO_DESKTOP) &&
            !UserStoredDuplicate(aStored, cStored, i))
        {
            UserFitJoiningMode(&aStored[i]);
        }
    }
    lResult = UserApplyDisplaySettings(aStored, cStored, flags & ~CDS_UPDATEREGISTRY, pgdMain);
    ExFreePoolWithTag(aStored, USERTAG_DISPLAYINFO);
    return lResult;
}

/* A monitor that only changes its mode or its input goes and is back at once, and the desktop does not leave it for that */
#define UNPLUGGED_DISPLAY_WAIT 500
#define UNPLUGGED_WAIT_NONE 0
#define UNPLUGGED_WAIT_RUNS 1
#define UNPLUGGED_WAIT_OVER 2

static volatile LONG glUnpluggedWait;
static UINT_PTR gUnpluggedTimer;

/* A layout that kept displays off comes back when the same displays are connected again, as Windows 11 does it: the ones it
 * showed the desktop on join and take over from the ones that stood in for them. Returns FALSE when there is none. */
static BOOL
UserRestoreDisplayLayout(VOID)
{
    PUSER_DISPLAY_LAYOUT pLayout = NULL;
    STORED_DISPLAY *aStored;
    PGRAPHICS_DEVICE pGraphicsDevice, pgdMain = NULL;
    PDEVMODEW pdm;
    PPDEVOBJ ppdevMain;
    ULONG i, iSlot, iDisplay, cChoices, cStored = 0, cChanges = 0;
    LONG lResult = DISP_CHANGE_SUCCESSFUL;
    BOOL bComplete = TRUE;

    ASSERT(gpmdev != NULL);
    /* While the desktop waits for its monitor, the displays that are left are not the set that counts */
    if (!gbConsoleSession || gppdevDetached != NULL || ReadAcquire(&glUnpluggedWait) == UNPLUGGED_WAIT_RUNS)
        return FALSE;
    for (iSlot = 0; iSlot < RTL_NUMBER_OF(gapDisplayLayouts); iSlot++)
    {
        pLayout = gapDisplayLayouts[iSlot];
        if (pLayout != NULL && pLayout->cOff != 0 && UserLayoutOfConnectedDisplays(pLayout))
            break;
    }
    if (iSlot == RTL_NUMBER_OF(gapDisplayLayouts))
        return FALSE;
    aStored = ExAllocatePoolZero(PagedPool, MULTI_LAYOUT_MAX_DISPLAYS * sizeof(*aStored), USERTAG_DISPLAYINFO);
    if (aStored == NULL)
        return TRUE;

    ppdevMain = MultiPrimaryDisplay(gpmdev);
    UserBeginDisplayJoin(0);
    for (i = 0; cStored < MULTI_LAYOUT_MAX_DISPLAYS && (pGraphicsDevice = EngpFindGraphicsDevice(NULL, i)) != NULL; i++)
    {
        iDisplay = UserDisplayOfLayout(pLayout, pGraphicsDevice);
        if (iDisplay == pLayout->cDisplays)
        {
            if (pGraphicsDevice->StateFlags & DISPLAY_DEVICE_ATTACHED_TO_DESKTOP)
            {
                aStored[cStored].dm.dmSize = sizeof(aStored[cStored].dm);
                aStored[cStored].dm.dmFields = DM_PELSWIDTH | DM_PELSHEIGHT;
                aStored[cStored++].pGraphicsDevice = pGraphicsDevice;
                cChanges++;
            }
            else if (UserLayoutHasDisplay(pLayout, pGraphicsDevice->szWinDeviceName, FALSE))
            {
                pGraphicsDevice->bLeftThisSession = TRUE;
            }
            continue;
        }
        /* One that lists no modes joins the others later */
        if (!(pGraphicsDevice->StateFlags & DISPLAY_DEVICE_ATTACHED_TO_DESKTOP))
        {
            if (!UserListJoiningModes(pGraphicsDevice))
            {
                bComplete = FALSE;
                continue;
            }
            cChanges++;
        }
        aStored[cStored].pGraphicsDevice = pGraphicsDevice;
        aStored[cStored].bAttach = TRUE;
        aStored[cStored].dm = pLayout->aDisplay[iDisplay].dm;
        if (iDisplay == pLayout->iMain)
            pgdMain = pGraphicsDevice;
        cStored++;
    }
    for (i = 0; i < cStored; i++)
    {
        pGraphicsDevice = aStored[i].pGraphicsDevice;
        if (!aStored[i].bAttach)
            continue;
        if (pgdMain == NULL)
            pgdMain = pGraphicsDevice;
        if ((pGraphicsDevice->StateFlags & DISPLAY_DEVICE_ATTACHED_TO_DESKTOP) || UserStoredDuplicate(aStored, cStored, i))
            continue;
        /* Another monitor on the same output may lack the mode */
        if (!UserDeviceListsSize(pGraphicsDevice, aStored[i].dm.dmPelsWidth, aStored[i].dm.dmPelsHeight))
            pdm = UserSelectExternalDisplayMode(pGraphicsDevice, ppdevMain);
        else if (!LDEVOBJ_bProbeAndCaptureDevmode(pGraphicsDevice, &aStored[i].dm, &pdm, TRUE))
            pdm = NULL;
        if (pdm != NULL)
        {
            aStored[i].dm.dmPelsWidth = pdm->dmPelsWidth;
            aStored[i].dm.dmPelsHeight = pdm->dmPelsHeight;
            aStored[i].dm.dmBitsPerPel = pdm->dmBitsPerPel;
            aStored[i].dm.dmDisplayFrequency = pdm->dmDisplayFrequency;
            UserKeepOrientation(&aStored[i].dm, pdm);
            ExFreePoolWithTag(pdm, GDITAG_DEVMODE);
        }
    }

    /* Showing the changed desktop gives up the user lock, and the user can choose another layout meanwhile */
    ASSERT(gapDisplayLayouts[iSlot] == pLayout);
    gapDisplayLayouts[iSlot] = NULL;
    cChoices = gcDisplayChoices;
    gbDisplaysChosen = pLayout->bChosen;
    if (cChanges != 0 && pgdMain != NULL)
        lResult = UserApplyDisplaySettings(aStored, cStored, 0, pgdMain);
    UserEndDisplayJoin();
    if ((!bComplete || lResult != DISP_CHANGE_SUCCESSFUL) && cChoices == gcDisplayChoices)
    {
        ERR("Could not bring back all of %lu displays: %ld\n", pLayout->cDisplays, lResult);
        UserKeepDisplayLayout(pLayout);
    }
    else
    {
        ExFreePoolWithTag(pLayout, USERTAG_DISPLAYINFO);
    }
    ExFreePoolWithTag(aStored, USERTAG_DISPLAYINFO);
    return TRUE;
}

static VOID
UserUpdateColorDepth(
    _In_ PPDEVOBJ ppdev)
{
    gpsi->Planes    = ppdev->gdiinfo.cPlanes;
    gpsi->BitsPixel = ppdev->gdiinfo.cBitsPixel;
    gpsi->BitCount  = gpsi->Planes * gpsi->BitsPixel;
    if (ppdev->gdiinfo.flRaster & RC_PALETTE)
        gpsi->PUSIFlags |= PUSIF_PALETTEDISPLAY;
    else
        gpsi->PUSIFlags &= ~PUSIF_PALETTEDISPLAY;
}

static
VOID
UserUpdateDisplayInfo(
    _In_ PPDEVOBJ ppdev)
{
    TEXTMETRICW tmw;

    /* Set new size of the monitor */
    UserUpdateMonitorSize((HDEV)ppdev);

    /* Update the system metrics */
    InitMetrics();

    /* Update the SERVERINFO */
    gpsi->dmLogPixels = ppdev->gdiinfo.ulLogPixelsY;
    UserUpdateColorDepth(ppdev);
    gpsi->aiSysMet[SM_CXSCREEN] = ppdev->gdiinfo.ulHorzRes;
    gpsi->aiSysMet[SM_CYSCREEN] = ppdev->gdiinfo.ulVertRes;
    // Font is realized and this dc was previously set to internal DC_ATTR.
    gpsi->cxSysFontChar = IntGetCharDimensions(hSystemBM, &tmw, (DWORD*)&gpsi->cySysFontChar);
    gpsi->tmSysFont     = tmw;
}

static
VOID
FASTCALL
co_UserResizeDesktopForDisplayChange(
    _In_ PDESKTOP pdesk)
{
    USER_REFERENCE_ENTRY Ref;
    PWND DesktopWindow;

    if ((pdesk->dwDTFlags & (DF_DESTROYED | DF_DYING | DF_DESKWNDDESTROYED)) || !pdesk->pDeskInfo)
        return;
    DesktopWindow = pdesk->pDeskInfo->spwnd;
    if (!DesktopWindow)
        return;
    UserRefObjectCo(DesktopWindow, &Ref);
    co_WinPosSetWindowPos(DesktopWindow, NULL,
                          gpsi->aiSysMet[SM_XVIRTUALSCREEN], gpsi->aiSysMet[SM_YVIRTUALSCREEN],
                          gpsi->aiSysMet[SM_CXVIRTUALSCREEN], gpsi->aiSysMet[SM_CYVIRTUALSCREEN],
                          SWP_NOZORDER | SWP_NOACTIVATE);
    UserDerefObjectCo(DesktopWindow);
    if (pdesk != gpdeskInputDesktop)
        pdesk->dwDTFlags |= DF_DISPLAYCHANGED;
}

VOID
FASTCALL
UserNotifyDesktopDisplayChange(
    _In_ PDESKTOP pdesk)
{
    if (!(pdesk->dwDTFlags & DF_DISPLAYCHANGED))
        return;
    pdesk->dwDTFlags &= ~DF_DISPLAYCHANGED;
    if (!pdesk->pDeskInfo || !pdesk->pDeskInfo->spwnd)
        return;
    UserSendNotifyMessageToDesktop(pdesk->pDeskInfo->spwnd,
                                   WM_DISPLAYCHANGE,
                                   gpsi->BitCount,
                                   MAKELONG(gpsi->aiSysMet[SM_CXSCREEN], gpsi->aiSysMet[SM_CYSCREEN]));
    IntUpdateMaximizedWindows(pdesk->pDeskInfo->spwnd);
    UserDpiDisplaysChanged(pdesk->pDeskInfo->spwnd);
}

static
VOID
UserNotifyDisplayChange(
    _In_ WORD OrigBC,
    _In_ DWORD flags)
{
    if (gDisplayBatch != DisplayBatchNone)
    {
        gDisplayBatch = DisplayBatchChanged;
        return;
    }
    ASSERT(gpDisplayJoinThread == NULL);

    /* Remove all cursor clipping */
    UserClipCursor(NULL);

    //pdesk = IntGetActiveDesktop();
    //IntHideDesktop(pdesk);

    if (gpDisplaySession)
        UserForEachSessionDesktop(gpDisplaySession, co_UserResizeDesktopForDisplayChange);

    /* A display can change its mode without a change of the desktop's size */
    DceResetActiveDCEs(UserGetInputDesktopWindow());

    /* FIXME: the spot Windows gives a pointer whose display is gone is unknown, it goes to the nearest display */
    if (UserMonitorFromPoint(gpsi->ptCursor, MONITOR_DEFAULTTONULL) == NULL)
        UserSetCursorPos(gpsi->ptCursor.x, gpsi->ptCursor.y, 0, 0, FALSE);

    /* Send WM_DISPLAYCHANGE to all toplevel windows */
    UserSendNotifyMessage(HWND_BROADCAST,
                          WM_DISPLAYCHANGE,
                          gpsi->BitCount,
                          MAKELONG(gpsi->aiSysMet[SM_CXSCREEN], gpsi->aiSysMet[SM_CYSCREEN]));
    IntUpdateMaximizedWindows(UserGetInputDesktopWindow());
    UserDpiDisplaysChanged(UserGetInputDesktopWindow());

    ERR("BitCount New %d Orig %d\n", gpsi->BitCount, OrigBC);

    /* Not full screen and different bit count, send messages */
    if (!(flags & CDS_FULLSCREEN) &&
        gpsi->BitCount != OrigBC)
    {
        ERR("Detect settings changed.\n");
        UserSendNotifyMessage(HWND_BROADCAST, WM_SETTINGCHANGE, 0, 0);
        UserSendNotifyMessage(HWND_BROADCAST, WM_SYSCOLORCHANGE, 0, 0);
    }

    //co_IntShowDesktop(pdesk, ppdev->gdiinfo.ulHorzRes, ppdev->gdiinfo.ulVertRes);

    if (!IntCompositionRedrawLostPictures() || gpsi->BitCount != OrigBC)
        UserRedrawDesktop();
}

/* A display whose new size or place would leave a gap or an overlap changes together with the displays around it */
static BOOL
UserChangeDisplayRearranged(
    _In_opt_ PUNICODE_STRING pustrDevice,
    _In_ const DEVMODEW *pdm,
    _In_ DWORD flags,
    _Out_ PLONG plResult)
{
    const LONG lFarthest = 0x100000;
    STORED_DISPLAY *aStored;
    RECTL arcl[MULTI_LAYOUT_MAX_DISPLAYS], rclOld;
    DEVMODEW *pdmStored;
    PPDEVOBJ ppdev;
    ULONG cStored, i;
    BOOL bChanged, bOrigin = FALSE, bRearranged = FALSE;

    if (gpmdev == NULL || gpmdev->cDev < 2 || gpmdev->cDev > MULTI_LAYOUT_MAX_DISPLAYS ||
        pdm->dmPelsWidth == 0 || pdm->dmPelsHeight == 0 || (flags & (CDS_TEST | CDS_NORESET)))
    {
        return FALSE;
    }
    ASSERT(gDisplayBatch == DisplayBatchNone);
    if (pustrDevice == NULL)
    {
        ppdev = MultiPrimaryDisplay(gpmdev);
        PDEVOBJ_vReference(ppdev);
    }
    else
    {
        ppdev = EngpGetPDEV(pustrDevice);
    }
    if (ppdev == NULL)
        return FALSE;
    ASSERT(ppdev != gpmdev->ppdevGlobal);
    aStored = ExAllocatePoolZero(PagedPool, MULTI_LAYOUT_MAX_DISPLAYS * sizeof(*aStored), USERTAG_DISPLAYINFO);
    if (aStored == NULL)
    {
        PDEVOBJ_vRelease(ppdev);
        return FALSE;
    }
    MultiDisplayRect(ppdev, &rclOld);
    cStored = UserStoreUnarrangedDisplays(aStored, 0);
    for (i = 0; i < cStored; i++)
    {
        pdmStored = &aStored[i].dm;
        arcl[i].left = pdmStored->dmPosition.x;
        arcl[i].top = pdmStored->dmPosition.y;
        arcl[i].right = arcl[i].left + (LONG)pdmStored->dmPelsWidth;
        arcl[i].bottom = arcl[i].top + (LONG)pdmStored->dmPelsHeight;
        bChanged = aStored[i].pGraphicsDevice == ppdev->pGraphicsDevice;
        if (bChanged && (pdm->dmFields & DM_POSITION))
        {
            pdmStored->dmPosition.x = max(-lFarthest, min(lFarthest, pdm->dmPosition.x));
            pdmStored->dmPosition.y = max(-lFarthest, min(lFarthest, pdm->dmPosition.y));
        }
        else if (!bChanged && (!MultiLayoutSame(&arcl[i], &rclOld) ||
                               ((pdm->dmFields & DM_POSITION) &&
                                (pdm->dmPosition.x != rclOld.left || pdm->dmPosition.y != rclOld.top))))
        {
            bOrigin |= arcl[i].left == 0 && arcl[i].top == 0;
            continue;
        }
        if (pdmStored->dmPelsWidth != pdm->dmPelsWidth || pdmStored->dmPelsHeight != pdm->dmPelsHeight)
            pdmStored->dmFields &= ~(DM_DISPLAYFREQUENCY | DM_DISPLAYORIENTATION);
        pdmStored->dmPelsWidth = pdm->dmPelsWidth;
        pdmStored->dmPelsHeight = pdm->dmPelsHeight;
        if ((pdm->dmFields & DM_BITSPERPEL) && pdm->dmBitsPerPel != 0)
            pdmStored->dmBitsPerPel = pdm->dmBitsPerPel;
        if (bChanged && (pdm->dmFields & DM_DISPLAYFREQUENCY) && pdm->dmDisplayFrequency != 0)
        {
            pdmStored->dmFields |= DM_DISPLAYFREQUENCY;
            pdmStored->dmDisplayFrequency = pdm->dmDisplayFrequency;
        }
        if (pdm->dmFields & DM_DISPLAYORIENTATION)
        {
            pdmStored->dmFields |= DM_DISPLAYORIENTATION;
            pdmStored->dmDisplayOrientation = pdm->dmDisplayOrientation;
        }
        arcl[i].left = pdmStored->dmPosition.x;
        arcl[i].top = pdmStored->dmPosition.y;
        arcl[i].right = arcl[i].left + (LONG)pdm->dmPelsWidth;
        arcl[i].bottom = arcl[i].top + (LONG)pdm->dmPelsHeight;
        bOrigin |= arcl[i].left == 0 && arcl[i].top == 0;
    }
    if (cStored > 1 && bOrigin && !MultiLayoutValid(arcl, cStored))
    {
        PDEVOBJ_vRefreshModeList(ppdev);
        if (UserDeviceListsSize(ppdev->pGraphicsDevice, pdm->dmPelsWidth, pdm->dmPelsHeight))
        {
            *plResult = UserApplyDisplaySettings(aStored, cStored, flags, NULL);
            bRearranged = TRUE;
        }
    }
    ExFreePoolWithTag(aStored, USERTAG_DISPLAYINFO);
    PDEVOBJ_vRelease(ppdev);
    return bRearranged;
}

/* A request for another position alone keeps the mode of the display */
static VOID
UserKeepCurrentMode(
    _In_opt_ PUNICODE_STRING pustrDevice,
    _Inout_ PDEVMODEW pdm)
{
    PPDEVOBJ ppdev;

    if (!(pdm->dmFields & DM_POSITION) || (pdm->dmFields & (DM_PELSWIDTH | DM_PELSHEIGHT)))
        return;
    ppdev = EngpGetPDEV(pustrDevice);
    if (ppdev == NULL)
        return;
    if (ppdev->pdmwDev != NULL)
    {
        pdm->dmPelsWidth = ppdev->pdmwDev->dmPelsWidth;
        pdm->dmPelsHeight = ppdev->pdmwDev->dmPelsHeight;
        if (!(pdm->dmFields & DM_BITSPERPEL))
            pdm->dmBitsPerPel = ppdev->pdmwDev->dmBitsPerPel;
        if (!(pdm->dmFields & DM_DISPLAYFREQUENCY))
            pdm->dmDisplayFrequency = ppdev->pdmwDev->dmDisplayFrequency;
        if (!(pdm->dmFields & DM_DISPLAYORIENTATION))
            UserKeepOrientation(pdm, ppdev->pdmwDev);
        pdm->dmFields |= DM_PELSWIDTH | DM_PELSHEIGHT | DM_BITSPERPEL | DM_DISPLAYFREQUENCY;
    }
    PDEVOBJ_vRelease(ppdev);
}

static BOOL
UserCompletePartialDisplayMode(
    _In_opt_ PUNICODE_STRING pustrDevice,
    _Inout_ PDEVMODEW pdm)
{
    const DWORD ResolutionFields = DM_PELSWIDTH | DM_PELSHEIGHT;
    PPDEVOBJ ppdev;

    ASSERT(pdm != NULL);

    if ((pdm->dmFields & ResolutionFields) == ResolutionFields)
        return TRUE;
    if (((pdm->dmFields & DM_PELSWIDTH) && pdm->dmPelsWidth == 0) ||
        ((pdm->dmFields & DM_PELSHEIGHT) && pdm->dmPelsHeight == 0) ||
        ((pdm->dmFields & DM_BITSPERPEL) && pdm->dmBitsPerPel == 0) ||
        ((pdm->dmFields & DM_DISPLAYFREQUENCY) && pdm->dmDisplayFrequency == 0))
    {
        return FALSE;
    }

    if (pustrDevice == NULL && gpmdev != NULL && gpmdev->cDev > 1)
    {
        ppdev = MultiPrimaryDisplay(gpmdev);
        PDEVOBJ_vReference(ppdev);
    }
    else
    {
        ppdev = EngpGetPDEV(pustrDevice);
    }
    if (ppdev == NULL)
        return FALSE;

    if (ppdev->pdmwDev != NULL)
    {
        if (!(pdm->dmFields & (ResolutionFields | DM_DISPLAYORIENTATION)))
            UserKeepOrientation(pdm, ppdev->pdmwDev);
        if (!(pdm->dmFields & DM_PELSWIDTH))
            pdm->dmPelsWidth = ppdev->pdmwDev->dmPelsWidth;
        if (!(pdm->dmFields & DM_PELSHEIGHT))
            pdm->dmPelsHeight = ppdev->pdmwDev->dmPelsHeight;
        if (!(pdm->dmFields & DM_BITSPERPEL))
            pdm->dmBitsPerPel = ppdev->pdmwDev->dmBitsPerPel;
        pdm->dmFields |= ResolutionFields | DM_BITSPERPEL;
    }
    PDEVOBJ_vRelease(ppdev);
    return TRUE;
}

static
LONG
IntChangeDisplaySettings(
   PUNICODE_STRING pustrDevice,
   LPDEVMODEW pdm,
   DWORD flags,
   BOOL bReenableSurface)
{
    DEVMODEW dm, dmOld;
    LONG lResult = DISP_CHANGE_SUCCESSFUL;
    HKEY hkey;
    NTSTATUS Status;
    PGRAPHICS_DEVICE pGraphicsDevice;
    PPDEVOBJ ppdev;
    WORD OrigBC;
    //PDESKTOP pdesk;
    PDEVMODEW newDevMode = NULL;
    BOOL bSameMode, bChanged, bOld;

    /* If no DEVMODE is given, use registry settings */
    if (!pdm)
    {
        /* Get the registry settings */
        if (pustrDevice == NULL)
            EngpUpdateGraphicsDeviceList();
        ppdev = gpmdev != NULL ? UserGetDisplaySettingsPDEV(pustrDevice) : NULL;
        pGraphicsDevice = ppdev != NULL ? ppdev->pGraphicsDevice :
                          pustrDevice != NULL && gpmdev != NULL ? EngpFindGraphicsDevice(pustrDevice, 0) : NULL;
        if (pGraphicsDevice != NULL)
            Status = UserEnumArrangedDisplaySettings(pGraphicsDevice, ppdev, TRUE, &dm);
        else
            Status = UserEnumRegistryDisplaySettings(pustrDevice, &dm);
        if (ppdev != NULL)
            PDEVOBJ_vRelease(ppdev);
        if (!NT_SUCCESS(Status))
        {
            ERR("Could not load registry settings\n");
            return DISP_CHANGE_BADPARAM;
        }
        if (pustrDevice && gpmdev != NULL && UserStoredSettingsDetach(pustrDevice))
        {
            dm.dmFields |= DM_PELSWIDTH | DM_PELSHEIGHT;
            dm.dmPelsWidth = 0;
            dm.dmPelsHeight = 0;
        }
    }
    else if (pdm->dmSize < FIELD_OFFSET(DEVMODEW, dmICMMethod))
    {
        return DISP_CHANGE_BADMODE;
    }
    else
    {
        dm = *pdm;
    }

    /* Save original bit count */
    OrigBC = gpsi->BitCount;

    UserKeepCurrentMode(pustrDevice, &dm);
    if (pdm != NULL && !UserCompletePartialDisplayMode(pustrDevice, &dm))
        return DISP_CHANGE_BADMODE;

    /* Check params */
    if ((dm.dmFields & (DM_PELSWIDTH | DM_PELSHEIGHT)) != (DM_PELSWIDTH | DM_PELSHEIGHT))
    {
        ERR("Devmode doesn't specify the resolution.\n");
        return DISP_CHANGE_BADMODE;
    }

    if (!pdm && !pustrDevice && gpmdev != NULL && (gpmdev->cDev > 1 || UserDisplayTopologyChanged()))
        return UserApplyStoredDisplaySettings(flags, FALSE);
    UserBeginDisplayJoin(flags);
    bChanged = UserChangeDisplayRearranged(pustrDevice, &dm, flags, &lResult) ||
               UserChangeDisplayTopology(pustrDevice, &dm, flags, &lResult);
    UserEndDisplayJoin();
    if (bChanged)
        return lResult;

    /* FIXME: the stored displays of the desktop apply at the next start */
    if (!pdm && !pustrDevice && UserDisplayTopologyChanged())
        return DISP_CHANGE_RESTART;

    /* Get the PDEV */
    ppdev = EngpGetPDEV(pustrDevice);
    if (!ppdev)
    {
        ERR("Failed to get PDEV\n");
        return DISP_CHANGE_BADPARAM;
    }

    /* Fixup values */
    if (dm.dmBitsPerPel == 0 || !(dm.dmFields & DM_BITSPERPEL))
    {
        dm.dmBitsPerPel = ppdev->pdmwDev->dmBitsPerPel;
        dm.dmFields |= DM_BITSPERPEL;
    }

    if ((dm.dmFields & DM_DISPLAYFREQUENCY) && (dm.dmDisplayFrequency == 0))
        dm.dmDisplayFrequency = ppdev->pdmwDev->dmDisplayFrequency;

    PDEVOBJ_vRefreshModeList(ppdev);

    /* Look for the requested DEVMODE */
    if (!LDEVOBJ_bProbeAndCaptureDevmode(ppdev->pGraphicsDevice, &dm, &newDevMode, FALSE))
    {
        ERR("Could not find a matching DEVMODE\n");
        lResult = DISP_CHANGE_BADMODE;
        goto leave;
    }
    else if (flags & CDS_TEST)
    {
        /* It's possible, go ahead! */
        lResult = DISP_CHANGE_SUCCESSFUL;
        goto leave;
    }

    /* Shall we update the registry? */
    if (flags & CDS_UPDATEREGISTRY)
    {
        /* Open the local or global settings key */
        Status = UserOpenDisplaySettingsKey(&hkey, pustrDevice, flags & CDS_GLOBAL);
        if (NT_SUCCESS(Status))
        {
            bOld = ppdev->pGraphicsDevice != NULL && UserSavedDisplayMode(ppdev->pGraphicsDevice, &dmOld);

            /* Store the settings */
            RegWriteDisplaySettings(hkey, newDevMode);

            /* Close the registry key */
            ZwClose(hkey);
            if (ppdev->pGraphicsDevice != NULL && !EngpIsSavedOffDesktop(ppdev->pGraphicsDevice))
                UserStoreAwayDisplaysApart(ppdev->pGraphicsDevice, newDevMode, bOld ? &dmOld : NULL);
        }
        else
        {
            ERR("Could not open registry key\n");
            lResult = DISP_CHANGE_NOTUPDATED;
        }
    }

    /* Check if DEVMODE matches the current mode */
    bSameMode = newDevMode->dmSize == ppdev->pdmwDev->dmSize &&
                newDevMode->dmDriverExtra == ppdev->pdmwDev->dmDriverExtra &&
                RtlCompareMemory(newDevMode, ppdev->pdmwDev,
                                 (SIZE_T)newDevMode->dmSize + newDevMode->dmDriverExtra) ==
                    (SIZE_T)newDevMode->dmSize + newDevMode->dmDriverExtra;
    if (bSameMode && !(flags & CDS_RESET))
    {
        ERR("DEVMODE matches, nothing to do\n");
        goto leave;
    }

    if (!(flags & CDS_NORESET) && bSameMode && !bReenableSurface)
    {
        /* The active mode already matches: the reset keeps the PDEV and the window surfaces */
        ASSERT(flags & CDS_RESET);
        lResult = DISP_CHANGE_SUCCESSFUL;
        UserUpdateFullscreen(flags);
        UserNotifyDisplayChange(OrigBC, flags);
    }
    /* Shall we apply the settings? */
    else if (!(flags & CDS_NORESET) &&
        ((flags & CDS_RESET) ||
         newDevMode->dmPelsWidth != ppdev->pdmwDev->dmPelsWidth ||
         newDevMode->dmPelsHeight != ppdev->pdmwDev->dmPelsHeight ||
         newDevMode->dmBitsPerPel != ppdev->pdmwDev->dmBitsPerPel ||
         newDevMode->dmDisplayFrequency != ppdev->pdmwDev->dmDisplayFrequency ||
         newDevMode->dmDisplayFlags != ppdev->pdmwDev->dmDisplayFlags ||
         newDevMode->dmDisplayOrientation != ppdev->pdmwDev->dmDisplayOrientation ||
         newDevMode->dmPanningWidth != ppdev->pdmwDev->dmPanningWidth ||
         newDevMode->dmPanningHeight != ppdev->pdmwDev->dmPanningHeight))
    {
        ULONG_PTR ulResult;
        PVOID pvOldCursor;

        /* Remove mouse pointer */
        pvOldCursor = UserSetCursor(NULL, TRUE);

        IntCompositionOnDisplayChangeBegin();

        /* Do the mode switch */
        ulResult = PDEVOBJ_bSwitchMode(ppdev, newDevMode);

        IntCompositionOnDisplayChangeEnd(TRUE);

        /* Restore mouse pointer, no hooks called */
        pvOldCursor = UserSetCursor(pvOldCursor, TRUE);
        ASSERT(pvOldCursor == NULL);
        IntRestorePointerShape();

        /* Check for success or failure */
        if (!ulResult)
        {
            /* Setting mode failed */
            ERR("Failed to set mode\n");

            /* Set the correct return value */
            if ((flags & CDS_UPDATEREGISTRY) && (lResult != DISP_CHANGE_NOTUPDATED))
                lResult = DISP_CHANGE_RESTART;
            else
                lResult = DISP_CHANGE_FAILED;
        }
        else
        {
            /* Setting mode succeeded */
            lResult = DISP_CHANGE_SUCCESSFUL;
            ExFreePoolWithTag(ppdev->pdmwDev, GDITAG_DEVMODE);
            ppdev->pdmwDev = newDevMode;

            UserUpdateFullscreen(flags);

            UserUpdateDisplayInfo(ppdev);
        }

        /*
         * Refresh the display on success and even on failure,
         * since the display may have been messed up.
         */
        UserNotifyDisplayChange(OrigBC, flags);
    }

leave:
    if (newDevMode && newDevMode != ppdev->pdmwDev)
        ExFreePoolWithTag(newDevMode, GDITAG_DEVMODE);

    /* Release the PDEV */
    PDEVOBJ_vRelease(ppdev);

    return lResult;
}

LONG
APIENTRY
UserChangeDisplaySettings(
   PUNICODE_STRING pustrDevice,
   LPDEVMODEW pdm,
   DWORD flags,
   LPVOID lParam)
{
    UNREFERENCED_PARAMETER(lParam);
    return IntChangeDisplaySettings(pustrDevice, pdm, flags, FALSE);
}

static
BOOL
UserIsExternalDisplay(
    _In_ PGRAPHICS_DEVICE pGraphicsDevice,
    _In_ PPDEVOBJ ppdev)
{
    return pGraphicsDevice != ppdev->pGraphicsDevice &&
           pGraphicsDevice != ppdev->pGraphicsDevice->pVgaDevice &&
           pGraphicsDevice->DeviceObject != NULL &&
           !(pGraphicsDevice->StateFlags & (DISPLAY_DEVICE_MIRRORING_DRIVER | DISPLAY_DEVICE_ATTACHED_TO_DESKTOP));
}

static
PDEVMODEW
UserSelectExternalDisplayMode(
    _In_ PGRAPHICS_DEVICE pGraphicsDevice,
    _In_ PPDEVOBJ ppdev)
{
    UNICODE_STRING ustrDevice;
    PDEVMODEW pdm = NULL;
    DEVMODEW dm;
    ULONG i;

    if (!UserListJoiningModes(pGraphicsDevice) || pGraphicsDevice->cDevModes == 0)
        return NULL;

    RtlInitUnicodeString(&ustrDevice, pGraphicsDevice->szWinDeviceName);
    if (NT_SUCCESS(UserEnumRegistryDisplaySettings(&ustrDevice, &dm)) &&
        dm.dmPelsWidth != 0 && dm.dmPelsHeight != 0)
    {
        dm.dmSize = sizeof(dm);
        if (LDEVOBJ_bProbeAndCaptureDevmode(pGraphicsDevice, &dm, &pdm, FALSE))
            return pdm;
    }

    for (i = 0; i < pGraphicsDevice->cDevModes; i++)
    {
        if (pGraphicsDevice->pDevModeList[i].pdm->dmBitsPerPel == ppdev->pdmwDev->dmBitsPerPel)
            break;
    }
    if (i == pGraphicsDevice->cDevModes)
        i = 0;

    RtlZeroMemory(&dm, sizeof(dm));
    dm.dmSize = sizeof(dm);
    dm.dmFields = DM_PELSWIDTH | DM_PELSHEIGHT | DM_BITSPERPEL | DM_DISPLAYFREQUENCY;
    dm.dmPelsWidth = pGraphicsDevice->pDevModeList[i].pdm->dmPelsWidth;
    dm.dmPelsHeight = pGraphicsDevice->pDevModeList[i].pdm->dmPelsHeight;
    dm.dmBitsPerPel = pGraphicsDevice->pDevModeList[i].pdm->dmBitsPerPel;
    dm.dmDisplayFrequency = pGraphicsDevice->pDevModeList[i].pdm->dmDisplayFrequency;
    if (!LDEVOBJ_bProbeAndCaptureDevmode(pGraphicsDevice, &dm, &pdm, FALSE))
        return NULL;
    return pdm;
}

static
BOOL
UserSwitchDesktopDisplay(
    _In_ PPDEVOBJ ppdev,
    _In_opt_ PGRAPHICS_DEVICE pGraphicsDevice,
    _In_opt_ PDEVMODEW pdm)
{
    PVOID pvOldCursor;
    BOOL bRet;

    pvOldCursor = UserSetCursor(NULL, TRUE);
    IntCompositionOnDisplayChangeBegin();
    if (pGraphicsDevice)
    {
        /* Its settings can place it beside a display that is not on the desktop */
        pdm->dmPosition.x = pdm->dmPosition.y = 0;
        bRet = PDEVOBJ_bMoveToDisplay(ppdev, pGraphicsDevice, pdm);
    }
    else
    {
        bRet = PDEVOBJ_bReturnToDetachedDisplay(ppdev);
    }
    IntCompositionOnDisplayChangeEnd(bRet);
    pvOldCursor = UserSetCursor(pvOldCursor, TRUE);
    ASSERT(pvOldCursor == NULL);
    IntRestorePointerShape();

    if (!bRet)
        return FALSE;

    UserUpdateDisplayInfo(ppdev);
    return TRUE;
}

static
BOOL
UserMoveDesktopDisplay(
    _In_ PPDEVOBJ ppdev,
    _In_opt_ PGRAPHICS_DEVICE pGraphicsDevice,
    _In_opt_ PDEVMODEW pdm)
{
    WORD OrigBC = gpsi->BitCount;

    if (!UserSwitchDesktopDisplay(ppdev, pGraphicsDevice, pdm))
        return FALSE;
    UserEndDisplayJoin();
    UserNotifyDisplayChange(OrigBC, 0);
    return TRUE;
}

/* Duplicated displays keep the size of the first one, or take the largest size they all have, or are scaled to the first */
static BOOL
UserSharedDisplaySize(
    _In_reads_(cStored) const STORED_DISPLAY *aStored,
    _In_ ULONG cStored,
    _Out_ PULONG pcx,
    _Out_ PULONG pcy)
{
    PGRAPHICS_DEVICE pgdFirst = aStored[0].pGraphicsDevice;
    ULONG cx, cy, iMode, i;

    *pcx = *pcy = 0;
    for (iMode = 0; iMode <= pgdFirst->cDevModes; iMode++)
    {
        cx = iMode == 0 ? aStored[0].dm.dmPelsWidth : pgdFirst->pDevModeList[iMode - 1].pdm->dmPelsWidth;
        cy = iMode == 0 ? aStored[0].dm.dmPelsHeight : pgdFirst->pDevModeList[iMode - 1].pdm->dmPelsHeight;
        for (i = 1; i < cStored && UserDeviceListsSize(aStored[i].pGraphicsDevice, cx, cy); i++);
        if (i < cStored)
            continue;
        if ((ULONGLONG)cx * cy > (ULONGLONG)*pcx * *pcy)
        {
            *pcx = cx;
            *pcy = cy;
        }
        if (iMode == 0)
            return TRUE;
    }
    if (*pcx == 0)
    {
        *pcx = aStored[0].dm.dmPelsWidth;
        *pcy = aStored[0].dm.dmPelsHeight;
    }
    return *pcx != 0;
}

/* The displays that are off already, and the only one that is on the desktop already, take no change that saves them */
static LONG
UserStoreUnchangedDisplays(
    _In_opt_ PCWSTR pszOn,
    _In_reads_(cOff) WCHAR (*paszOff)[CCHDEVICENAME / 2],
    _In_ ULONG cOff,
    _In_ BOOL bCheckOnly)
{
    UNICODE_STRING ustrName;
    PPDEVOBJ ppdev;
    HKEY hkey;
    LONG lResult = DISP_CHANGE_SUCCESSFUL;
    ULONG i;

    for (i = 0; lResult == DISP_CHANGE_SUCCESSFUL && i <= cOff; i++)
    {
        if (i == cOff && pszOn == NULL)
            break;
        RtlInitUnicodeString(&ustrName, i == cOff ? pszOn : paszOff[i]);
        /* The change gave up the user lock, and the device can have gone meanwhile */
        if (EngpFindGraphicsDevice(&ustrName, 0) == NULL)
            continue;
        if (bCheckOnly)
        {
            if (!NT_SUCCESS(UserOpenDisplaySettingsKey(&hkey, &ustrName, 0)))
                return DISP_CHANGE_NOTUPDATED;
            ZwClose(hkey);
            continue;
        }
        ppdev = i == cOff ? EngpGetPDEV(&ustrName) : NULL;
        lResult = UserStoreDisplayTopology(&ustrName, ppdev != NULL ? ppdev->pdmwDev : NULL, i == cOff, 0);
        if (ppdev != NULL)
            PDEVOBJ_vRelease(ppdev);
    }
    return lResult;
}

/* The first connected display whose device stays counts as the internal one */
static LONG
UserSetSpanningTopology(
    _In_ UINT32 Topology,
    _In_ BOOL bApply,
    _In_ BOOL bStore)
{
    WCHAR aszOff[MULTI_LAYOUT_MAX_DISPLAYS][CCHDEVICENAME / 2], szMain[CCHDEVICENAME / 2];
    STORED_DISPLAY *aStored;
    PGRAPHICS_DEVICE pGraphicsDevice, pgdMain;
    UNICODE_STRING ustrName;
    PDEVMODEW pdm;
    PPDEVOBJ ppdev, ppdevMain;
    ULONG i, cx, cy, cStored = 0, cOff = 0, iInternal = MAXULONG, iExternal = 1;
    LONG lRet = ERROR_SUCCESS, lResult, x = 0;
    /* Winlogon moves the desktop to one display before the session gives the console away */
    const BOOL bOneExternal = UserIsLogonProcess(PsGetCurrentProcessId());

    ASSERT(gpmdev != NULL);
    ASSERT(bApply || !bStore);
    aStored = ExAllocatePoolZero(PagedPool, MULTI_LAYOUT_MAX_DISPLAYS * sizeof(*aStored), USERTAG_DISPLAYINFO);
    if (aStored == NULL)
        return ERROR_NOT_ENOUGH_MEMORY;
    ppdevMain = gpmdev->cDev > 1 ? MultiPrimaryDisplay(gpmdev) : gpmdev->ppdevGlobal;
    EngpUpdateGraphicsDeviceList();
    UserBeginDisplayJoin(bApply ? 0 : CDS_TEST);
    for (i = 0; cStored + cOff < MULTI_LAYOUT_MAX_DISPLAYS && (pGraphicsDevice = EngpFindGraphicsDevice(NULL, i)) != NULL; i++)
    {
        if (pGraphicsDevice->StateFlags & DISPLAY_DEVICE_MIRRORING_DRIVER)
            continue;
        RtlInitUnicodeString(&ustrName, pGraphicsDevice->szWinDeviceName);
        ppdev = EngpGetPDEV(&ustrName);
        if (ppdev != NULL && ppdev->pdmwDev != NULL)
        {
            RtlCopyMemory(&aStored[cStored].dm, ppdev->pdmwDev, min(ppdev->pdmwDev->dmSize, sizeof(aStored[cStored].dm)));
        }
        else if (ppdev == NULL && (Topology == SDC_TOPOLOGY_INTERNAL ? iInternal != MAXULONG :
                                   Topology == SDC_TOPOLOGY_EXTERNAL &&
                                   ((bOneExternal && cStored > iExternal) || (iExternal == 1 && cStored == 0))))
        {
            /* It stays off, which takes no mode */
            if (UserIsExternalDisplay(pGraphicsDevice, ppdevMain) && !EngpDisplayLostMonitor(pGraphicsDevice, NULL))
            {
                RtlCopyMemory(aszOff[cOff++], pGraphicsDevice->szWinDeviceName, sizeof(aszOff[0]));
                if (cStored == 0)
                    iExternal = 0;
            }
            continue;
        }
        else if (ppdev == NULL && UserIsExternalDisplay(pGraphicsDevice, ppdevMain) &&
                 (pdm = UserSelectExternalDisplayMode(pGraphicsDevice, ppdevMain)) != NULL)
        {
            RtlCopyMemory(&aStored[cStored].dm, pdm, min(pdm->dmSize, sizeof(aStored[cStored].dm)));
            ExFreePoolWithTag(pdm, GDITAG_DEVMODE);
        }
        if (ppdev != NULL)
            PDEVOBJ_vRelease(ppdev);
        if (aStored[cStored].dm.dmPelsWidth == 0 || aStored[cStored].dm.dmPelsHeight == 0)
            continue;
        aStored[cStored].dm.dmSize = sizeof(aStored[cStored].dm);
        aStored[cStored].dm.dmDriverExtra = 0;
        aStored[cStored].dm.dmFields = DM_PELSWIDTH | DM_PELSHEIGHT | DM_BITSPERPEL | DM_POSITION |
                                       (Topology != SDC_TOPOLOGY_CLONE ? aStored[cStored].dm.dmFields & DM_DISPLAYORIENTATION : 0);
        if (iInternal == MAXULONG && !EngpGraphicsDeviceRemoved(pGraphicsDevice))
            iInternal = cStored;
        aStored[cStored++].pGraphicsDevice = pGraphicsDevice;
    }
    if (cStored == 0 || (cStored == 1 && Topology != SDC_TOPOLOGY_INTERNAL && Topology != SDC_TOPOLOGY_EXTERNAL) ||
        (Topology == SDC_TOPOLOGY_EXTERNAL && cStored <= iExternal) ||
        (Topology == SDC_TOPOLOGY_INTERNAL && iInternal == MAXULONG) ||
        (Topology == SDC_TOPOLOGY_CLONE && !UserSharedDisplaySize(aStored, cStored, &cx, &cy)))
    {
        UserEndDisplayJoin();
        ExFreePoolWithTag(aStored, USERTAG_DISPLAYINFO);
        return ERROR_GEN_FAILURE;
    }
    for (i = 0; i < cStored; i++)
    {
        aStored[i].bAttach = Topology == SDC_TOPOLOGY_INTERNAL ? i == iInternal :
                             Topology == SDC_TOPOLOGY_EXTERNAL ? (bOneExternal ? i == iExternal : i >= iExternal) : TRUE;
        if (Topology == SDC_TOPOLOGY_CLONE)
        {
            UserRememberOwnSize(aStored[i].pGraphicsDevice, &aStored[i].dm);
            aStored[i].dm.dmPelsWidth = cx;
            aStored[i].dm.dmPelsHeight = cy;
        }
        if (!aStored[i].bAttach)
            aStored[i].dm.dmPelsWidth = aStored[i].dm.dmPelsHeight = 0;
        aStored[i].dm.dmPosition.x = x;
        aStored[i].dm.dmPosition.y = 0;
        if (Topology == SDC_TOPOLOGY_EXTEND || Topology == SDC_TOPOLOGY_EXTERNAL)
            x += (LONG)aStored[i].dm.dmPelsWidth;
    }
    pgdMain = aStored[Topology == SDC_TOPOLOGY_EXTERNAL ? iExternal : Topology == SDC_TOPOLOGY_INTERNAL ? iInternal : 0].pGraphicsDevice;
    for (i = cStored; i-- > 0;)
    {
        RtlInitUnicodeString(&ustrName, aStored[i].pGraphicsDevice->szWinDeviceName);
        ppdev = EngpGetPDEV(&ustrName);
        if (ppdev != NULL)
            PDEVOBJ_vRelease(ppdev);
        /* A trial joins no display, so in one no display can hand over and leave either */
        if (!aStored[i].bAttach && (ppdev == NULL || !bApply))
        {
            ASSERT(cOff < RTL_NUMBER_OF(aszOff));
            RtlCopyMemory(aszOff[cOff++], aStored[i].pGraphicsDevice->szWinDeviceName, sizeof(aszOff[0]));
            RtlMoveMemory(&aStored[i], &aStored[i + 1], (cStored - i - 1) * sizeof(*aStored));
            cStored--;
        }
    }
    RtlCopyMemory(szMain, pgdMain->szWinDeviceName, sizeof(szMain));
    lResult = bStore ? UserStoreUnchangedDisplays(szMain, aszOff, cOff, TRUE) : DISP_CHANGE_SUCCESSFUL;
    if (lResult == DISP_CHANGE_SUCCESSFUL)
        lResult = UserApplyDisplaySettings(aStored, cStored, !bApply ? CDS_TEST : bStore ? CDS_UPDATEREGISTRY : 0, pgdMain);
    if (bStore && lResult == DISP_CHANGE_SUCCESSFUL)
        lResult = UserStoreUnchangedDisplays(szMain, aszOff, cOff, FALSE);
    if (lResult != DISP_CHANGE_SUCCESSFUL)
        lRet = lResult == DISP_CHANGE_BADMODE ? ERROR_BAD_CONFIGURATION : ERROR_GEN_FAILURE;
    ExFreePoolWithTag(aStored, USERTAG_DISPLAYINFO);
    return lRet;
}

static
LONG
UserSetDisplayTopology(
    _In_ UINT32 Topology,
    _In_ BOOL bApply,
    _In_ BOOL bStore)
{
    PGRAPHICS_DEVICE pGraphicsDevice = NULL;
    PDEVMODEW pdm;
    PPDEVOBJ ppdev;
    LONG lRet = ERROR_SUCCESS;
    ULONG i;

    ppdev = EngpGetPDEV(NULL);
    if (ppdev && gbConsoleSession && !gppdevDetached &&
        (gpmdev->cDev > 1 || Topology != SDC_TOPOLOGY_EXTERNAL || UserGetRemoteDisplayDevice() == NULL))
    {
        lRet = UserSetSpanningTopology(Topology, bApply, bStore);
        goto leave;
    }
    if (!ppdev || !ppdev->pGraphicsDevice || gpmdev->cDev != 1)
    {
        lRet = ppdev ? ERROR_NOT_SUPPORTED : ERROR_GEN_FAILURE;
        goto leave;
    }

    if (Topology == SDC_TOPOLOGY_INTERNAL)
    {
        if (bApply && gppdevDetached &&
            (EngpGraphicsDeviceRemoved(gppdevDetached->pGraphicsDevice) || !UserMoveDesktopDisplay(ppdev, NULL, NULL)))
            lRet = ERROR_GEN_FAILURE;
        goto leave;
    }

    if (Topology != SDC_TOPOLOGY_EXTERNAL)
    {
        /* TODO: clone and extend the desktop to other displays */
        EngpUpdateGraphicsDeviceList();
        for (i = 0; (pGraphicsDevice = EngpFindGraphicsDevice(NULL, i)) != NULL; i++)
        {
            if (UserIsExternalDisplay(pGraphicsDevice, ppdev))
                break;
        }
        lRet = (pGraphicsDevice || gppdevDetached) ? ERROR_NOT_SUPPORTED : ERROR_GEN_FAILURE;
        goto leave;
    }

    if (gppdevDetached)
        goto leave;

    EngpUpdateGraphicsDeviceList();
    for (i = 0; (pGraphicsDevice = EngpFindGraphicsDevice(NULL, i)) != NULL; i++)
    {
        if (UserIsExternalDisplay(pGraphicsDevice, ppdev))
            break;
    }
    if (!pGraphicsDevice)
    {
        lRet = ERROR_GEN_FAILURE;
        goto leave;
    }
    if (!bApply)
        goto leave;

    UserBeginDisplayJoin(0);
    pdm = UserSelectExternalDisplayMode(pGraphicsDevice, ppdev);
    if (!pdm || !UserMoveDesktopDisplay(ppdev, pGraphicsDevice, pdm))
        lRet = ERROR_GEN_FAILURE;
    if (pdm)
        ExFreePoolWithTag(pdm, GDITAG_DEVMODE);

leave:
    UserEndDisplayJoin();
    if (ppdev)
        PDEVOBJ_vRelease(ppdev);
    return lRet;
}

/* The session shown remotely gives the physical displays and input away; its desktop stays on the remote display */
LONG
NTAPI
UserDetachConsole(VOID)
{
    ULONG SessionId = PsGetCurrentProcessSessionId();
    PGRAPHICS_DEVICE pGraphicsDevice;
    PPDEVOBJ ppdevDetached, ppdev;
    PDEVMODEW pdm;

    ASSERT(UserIsEnteredExclusive());
    if (!gbConsoleSession)
        return ERROR_INVALID_STATE;
    ppdevDetached = EngpGetDetachedPDEV();
    if (ppdevDetached)
        PDEVOBJ_vRelease(ppdevDetached);
    if (ppdevDetached ? gulRemoteSessionId != SessionId : gulRemoteSessionId != MAXULONG)
        return ERROR_INVALID_STATE;

    gbConsoleSession = FALSE;
    UserChangeConsoleInput();
    if (ppdevDetached)
        PDEVOBJ_vReleaseDetachedDisplay();
    if (RtlGetActiveConsoleId() == SessionId)
        RtlSetActiveConsoleId(MAXULONG);
    if (ppdevDetached)
        EngpReleaseUnusedGraphicsDevices();

    /* A disconnected session draws to the disconnected display, which the desktop returns to when the client leaves */
    ppdev = EngpGetPDEV(NULL);
    pGraphicsDevice = EngpGetDisconnectedGraphicsDevice();
    pdm = ppdev && pGraphicsDevice ? UserSelectExternalDisplayMode(pGraphicsDevice, ppdev) : NULL;
    if (!ppdevDetached)
    {
        /* Without a client the desktop itself leaves the console for the disconnected display */
        if (!pdm || (ppdev->pGraphicsDevice != pGraphicsDevice && !UserMoveDesktopDisplay(ppdev, pGraphicsDevice, pdm)))
            ERR("Session %lu cannot move its desktop to the disconnected display\n", SessionId);
        PDEVOBJ_vReleaseDetachedDisplay();
        EngpReleaseUnusedGraphicsDevices();
    }
    else if (!pdm || !PDEVOBJ_bParkDetachedDisplay(pGraphicsDevice, pdm))
        ERR("Session %lu has no disconnected display to return to\n", SessionId);
    if (pdm)
        ExFreePoolWithTag(pdm, GDITAG_DEVMODE);
    if (ppdev)
        PDEVOBJ_vRelease(ppdev);
    return ERROR_SUCCESS;
}

/* A session without the console takes the physical displays and input, and its desktop moves onto them */
LONG
NTAPI
UserAttachConsole(VOID)
{
    ULONG SessionId = PsGetCurrentProcessSessionId();
    ULONG PreviousConsole = RtlGetActiveConsoleId();
    PGRAPHICS_DEVICE pGraphicsDevice = NULL;
    PDEVMODEW pdm = NULL;
    PPDEVOBJ ppdev;
    LONG lRet = ERROR_SUCCESS;
    ULONG i;

    ASSERT(UserIsEnteredExclusive());
    if (gbConsoleSession)
        return ERROR_INVALID_STATE;
    ppdev = EngpGetPDEV(NULL);
    if (!ppdev || !ppdev->pGraphicsDevice || gpmdev->cDev != 1)
    {
        /* TODO: a desktop that spans several displays */
        if (ppdev)
            PDEVOBJ_vRelease(ppdev);
        return ERROR_NOT_SUPPORTED;
    }

    RtlSetActiveConsoleId(SessionId);
    EngpUpdateGraphicsDeviceList();
    for (i = 0; (pGraphicsDevice = EngpFindGraphicsDevice(NULL, i)) != NULL; i++)
    {
        if (pGraphicsDevice->DeviceObject && UserIsExternalDisplay(pGraphicsDevice, ppdev))
            break;
    }
    UserBeginDisplayJoin(0);
    /* Listing the modes leaves a source without a monitor off */
    if (pGraphicsDevice && UserSetDisplayOnDesktop(pGraphicsDevice, TRUE))
        pdm = UserSelectExternalDisplayMode(pGraphicsDevice, ppdev);
    if (!pdm)
    {
        RtlSetActiveConsoleId(PreviousConsole);
        lRet = ERROR_BUSY;
        goto leave;
    }

    PDEVOBJ_vReleaseDetachedDisplay();
    if (!UserMoveDesktopDisplay(ppdev, pGraphicsDevice, pdm))
    {
        RtlSetActiveConsoleId(PreviousConsole);
        lRet = ERROR_GEN_FAILURE;
        goto leave;
    }
    PDEVOBJ_vReleaseDetachedDisplay();
    gulRemoteSessionId = MAXULONG;
    gbConsoleSession = TRUE;
    /* The desktop is on the first display that took it */
    gbDisplaysChosen = FALSE;
    UserChangeConsoleInput();

leave:
    UserEndDisplayJoin();
    /* The displays that are saved on join, and the others go off */
    if (lRet == ERROR_SUCCESS)
        UserQueueDisplayConfigurationUpdate();
    if (pdm)
        ExFreePoolWithTag(pdm, GDITAG_DEVMODE);
    PDEVOBJ_vRelease(ppdev);
    return lRet;
}

#define USER_DISPLAYCONFIG_MAX_ELEMENTS 1024

static VOID
UserSourceModeToDevmode(
    _In_ const DISPLAYCONFIG_SOURCE_MODE *pSource,
    _Out_ PDEVMODEW pdm)
{
    RtlZeroMemory(pdm, sizeof(*pdm));
    pdm->dmSize = sizeof(*pdm);
    pdm->dmFields = DM_PELSWIDTH | DM_PELSHEIGHT | DM_POSITION;
    pdm->dmPelsWidth = pSource->width;
    pdm->dmPelsHeight = pSource->height;
    pdm->dmPosition.x = pSource->position.x;
    pdm->dmPosition.y = pSource->position.y;
    switch (pSource->pixelFormat)
    {
        case DISPLAYCONFIG_PIXELFORMAT_8BPP:  pdm->dmBitsPerPel = 8;  break;
        case DISPLAYCONFIG_PIXELFORMAT_16BPP: pdm->dmBitsPerPel = 16; break;
        case DISPLAYCONFIG_PIXELFORMAT_24BPP: pdm->dmBitsPerPel = 24; break;
        case DISPLAYCONFIG_PIXELFORMAT_32BPP: pdm->dmBitsPerPel = 32; break;
        default: break;
    }
    if (pdm->dmBitsPerPel != 0)
        pdm->dmFields |= DM_BITSPERPEL;
}

/* A display that joins without a position goes to the right of the rightmost one that has its place */
static VOID
UserPlaceJoiningDisplay(
    _Inout_updates_(cStored) STORED_DISPLAY *aStored,
    _In_ ULONG cStored,
    _In_ ULONG iJoining)
{
    const DEVMODEW *pdmRightmost = NULL, *pdm;
    ULONG i;

    ASSERT(iJoining < cStored);
    ASSERT(aStored[iJoining].bAttach && !(aStored[iJoining].dm.dmFields & DM_POSITION));
    for (i = 0; i < cStored; i++)
    {
        pdm = &aStored[i].dm;
        if (aStored[i].bAttach && (pdm->dmFields & DM_POSITION) &&
            (pdmRightmost == NULL || (LONGLONG)pdm->dmPosition.x + pdm->dmPelsWidth >
                                     (LONGLONG)pdmRightmost->dmPosition.x + pdmRightmost->dmPelsWidth))
        {
            pdmRightmost = pdm;
        }
    }
    if (pdmRightmost != NULL)
    {
        aStored[iJoining].dm.dmPosition.x = pdmRightmost->dmPosition.x + (LONG)pdmRightmost->dmPelsWidth;
        aStored[iJoining].dm.dmPosition.y = pdmRightmost->dmPosition.y;
    }
    aStored[iJoining].dm.dmFields |= DM_POSITION;
}

/* Each display whose adapter and source an active path names joins or stays on the desktop; the others leave it */
static LONG
UserSetSuppliedDisplayConfig(
    _In_ UINT32 cPaths,
    _In_reads_(cPaths) const DISPLAYCONFIG_PATH_INFO *aPaths,
    _In_ UINT32 cModes,
    _In_reads_(cModes) const DISPLAYCONFIG_MODE_INFO *aModes,
    _In_ UINT32 flags)
{
    WCHAR aszOff[MULTI_LAYOUT_MAX_DISPLAYS][CCHDEVICENAME / 2], szOnly[CCHDEVICENAME / 2];
    const UINT32 iNoMode = (flags & SDC_VIRTUAL_MODE_AWARE) ? DISPLAYCONFIG_PATH_SOURCE_MODE_IDX_INVALID
                                                            : DISPLAYCONFIG_PATH_MODE_IDX_INVALID;
    STORED_DISPLAY *aStored;
    PGRAPHICS_DEVICE pGraphicsDevice, pgdMain = NULL;
    UNICODE_STRING ustrName;
    PPDEVOBJ ppdev, ppdevMain;
    PDEVMODEW pdm;
    LUID AdapterLuid;
    ULONG VidPnSourceId, i, cStored = 0, cOff = 0;
    UINT32 iPath, iMode, cActive = 0, cMatched = 0, iMainPath = MAXUINT32;
    LONG lRet = ERROR_SUCCESS, lResult;
    const BOOL bStore = (flags & SDC_SAVE_TO_DATABASE) && !(flags & SDC_VALIDATE);

    ASSERT(gpmdev != NULL);
    ppdevMain = gpmdev->cDev > 1 ? MultiPrimaryDisplay(gpmdev) : gpmdev->ppdevGlobal;
    for (iPath = 0; iPath < cPaths; iPath++)
        cActive += (aPaths[iPath].flags & DISPLAYCONFIG_PATH_ACTIVE) != 0;
    aStored = ExAllocatePoolZero(PagedPool, MULTI_LAYOUT_MAX_DISPLAYS * sizeof(*aStored), USERTAG_DISPLAYINFO);
    if (aStored == NULL)
        return ERROR_NOT_ENOUGH_MEMORY;
    UserBeginDisplayJoin((flags & SDC_VALIDATE) ? CDS_TEST : 0);
    for (i = 0; lRet == ERROR_SUCCESS && cStored < MULTI_LAYOUT_MAX_DISPLAYS &&
                (pGraphicsDevice = EngpFindGraphicsDevice(NULL, i)) != NULL; i++)
    {
        STORED_DISPLAY *pStored = &aStored[cStored];
        const DISPLAYCONFIG_PATH_INFO *pPath = NULL;

        if (pGraphicsDevice->StateFlags & DISPLAY_DEVICE_MIRRORING_DRIVER)
            continue;
        RtlInitUnicodeString(&ustrName, pGraphicsDevice->szWinDeviceName);
        ppdev = EngpGetPDEV(&ustrName);
        if (NT_SUCCESS(D3dkmtQueryDisplayDeviceSource(pGraphicsDevice->szNtDeviceName, &AdapterLuid, &VidPnSourceId)))
        {
            /* A removed device that is still in use can share its NT name with the device that returned */
            for (iPath = EngpGraphicsDeviceRemoved(pGraphicsDevice) ? cPaths : 0; pPath == NULL && iPath < cPaths; iPath++)
            {
                if ((aPaths[iPath].flags & DISPLAYCONFIG_PATH_ACTIVE) &&
                    aPaths[iPath].sourceInfo.adapterId.LowPart == AdapterLuid.LowPart &&
                    aPaths[iPath].sourceInfo.adapterId.HighPart == AdapterLuid.HighPart &&
                    aPaths[iPath].sourceInfo.id == VidPnSourceId)
                {
                    pPath = &aPaths[iPath];
                }
            }
        }
        else if (ppdev != NULL)
        {
            lRet = ERROR_GEN_FAILURE;
        }
        RtlZeroMemory(pStored, sizeof(*pStored));
        pStored->pGraphicsDevice = pGraphicsDevice;
        pStored->dm.dmSize = sizeof(pStored->dm);
        if (pPath == NULL)
        {
            pStored->dm.dmFields = DM_PELSWIDTH | DM_PELSHEIGHT;
            if (ppdev != NULL)
                cStored++;
            else if (cOff < RTL_NUMBER_OF(aszOff) && UserIsExternalDisplay(pGraphicsDevice, ppdevMain) &&
                     !EngpDisplayLostMonitor(pGraphicsDevice, NULL))
                RtlCopyMemory(aszOff[cOff++], pGraphicsDevice->szWinDeviceName, sizeof(aszOff[0]));
        }
        else
        {
            cMatched++;
            RtlCopyMemory(szOnly, pGraphicsDevice->szWinDeviceName, sizeof(szOnly));
            iMode = (flags & SDC_VIRTUAL_MODE_AWARE) ? pPath->sourceInfo.sourceModeInfoIdx : pPath->sourceInfo.modeInfoIdx;
            if (iMode == iNoMode)
            {
                if (ppdev == NULL)
                {
                    pdm = UserSelectExternalDisplayMode(pGraphicsDevice, ppdevMain);
                    if (pdm == NULL)
                    {
                        lRet = ERROR_BAD_CONFIGURATION;
                    }
                    else
                    {
                        pStored->dm.dmFields = DM_PELSWIDTH | DM_PELSHEIGHT | DM_BITSPERPEL;
                        pStored->dm.dmPelsWidth = pdm->dmPelsWidth;
                        pStored->dm.dmPelsHeight = pdm->dmPelsHeight;
                        pStored->dm.dmBitsPerPel = pdm->dmBitsPerPel;
                        UserKeepOrientation(&pStored->dm, pdm);
                        ExFreePoolWithTag(pdm, GDITAG_DEVMODE);
                    }
                }
                else if (ppdev->pdmwDev == NULL)
                {
                    lRet = ERROR_BAD_CONFIGURATION;
                }
                else
                {
                    pStored->dm.dmFields = DM_PELSWIDTH | DM_PELSHEIGHT | DM_BITSPERPEL | DM_POSITION;
                    pStored->dm.dmPelsWidth = ppdev->pdmwDev->dmPelsWidth;
                    pStored->dm.dmPelsHeight = ppdev->pdmwDev->dmPelsHeight;
                    pStored->dm.dmBitsPerPel = ppdev->pdmwDev->dmBitsPerPel;
                    pStored->dm.dmPosition = ppdev->pdmwDev->dmPosition;
                    UserKeepOrientation(&pStored->dm, ppdev->pdmwDev);
                }
            }
            else if (iMode >= cModes || aModes[iMode].infoType != DISPLAYCONFIG_MODE_INFO_TYPE_SOURCE)
            {
                lRet = ERROR_INVALID_PARAMETER;
            }
            else
            {
                UserSourceModeToDevmode(&aModes[iMode].sourceMode, &pStored->dm);
                C_ASSERT(DISPLAYCONFIG_ROTATION_ROTATE270 - DISPLAYCONFIG_ROTATION_IDENTITY == DMDO_270);
                if (pPath->targetInfo.rotation >= DISPLAYCONFIG_ROTATION_IDENTITY &&
                    pPath->targetInfo.rotation <= DISPLAYCONFIG_ROTATION_ROTATE270)
                {
                    pStored->dm.dmDisplayOrientation = pPath->targetInfo.rotation - DISPLAYCONFIG_ROTATION_IDENTITY;
                    pStored->dm.dmFields |= DM_DISPLAYORIENTATION;
                    if (pStored->dm.dmDisplayOrientation == DMDO_90 || pStored->dm.dmDisplayOrientation == DMDO_270)
                    {
                        pStored->dm.dmPelsWidth = aModes[iMode].sourceMode.height;
                        pStored->dm.dmPelsHeight = aModes[iMode].sourceMode.width;
                    }
                }
            }
            if ((pStored->dm.dmFields & DM_POSITION) && pStored->dm.dmPosition.x == 0 && pStored->dm.dmPosition.y == 0 &&
                (UINT32)(pPath - aPaths) < iMainPath)
            {
                iMainPath = (UINT32)(pPath - aPaths);
                pgdMain = pGraphicsDevice;
            }
            pStored->bAttach = TRUE;
            cStored++;
        }
        if (ppdev != NULL)
            PDEVOBJ_vRelease(ppdev);
    }
    if (lRet == ERROR_SUCCESS && cMatched != cActive)
        lRet = ERROR_INVALID_PARAMETER;
    for (i = 0; lRet == ERROR_SUCCESS && i < cStored; i++)
    {
        if (!aStored[i].bAttach || (aStored[i].dm.dmFields & DM_POSITION))
            continue;
        UserPlaceJoiningDisplay(aStored, cStored, i);
        if (pgdMain == NULL && aStored[i].dm.dmPosition.x == 0 && aStored[i].dm.dmPosition.y == 0)
            pgdMain = aStored[i].pGraphicsDevice;
    }
    if (lRet == ERROR_SUCCESS)
    {
        if (!(flags & SDC_VALIDATE))
            UserForgetConnectedLayout();
        lResult = bStore ? UserStoreUnchangedDisplays(cMatched == 1 ? szOnly : NULL, aszOff, cOff, TRUE) : DISP_CHANGE_SUCCESSFUL;
        if (lResult == DISP_CHANGE_SUCCESSFUL)
            lResult = UserApplyDisplaySettings(aStored, cStored, (flags & SDC_VALIDATE) ? CDS_TEST : bStore ? CDS_UPDATEREGISTRY : 0, pgdMain);
        if (bStore && lResult == DISP_CHANGE_SUCCESSFUL)
            lResult = UserStoreUnchangedDisplays(cMatched == 1 ? szOnly : NULL, aszOff, cOff, FALSE);
        if (lResult == DISP_CHANGE_BADMODE)
            lRet = ERROR_BAD_CONFIGURATION;
        else if (lResult != DISP_CHANGE_SUCCESSFUL)
            lRet = ERROR_GEN_FAILURE;
    }
    UserEndDisplayJoin();
    ExFreePoolWithTag(aStored, USERTAG_DISPLAYINFO);
    return lRet;
}

static LONG
UserCaptureSuppliedDisplayConfig(
    _In_ UINT32 cPaths,
    _In_reads_opt_(cPaths) DISPLAYCONFIG_PATH_INFO *pPaths,
    _In_ UINT32 cModes,
    _In_reads_opt_(cModes) DISPLAYCONFIG_MODE_INFO *pModes,
    _In_ UINT32 flags)
{
    DISPLAYCONFIG_PATH_INFO *aPaths;
    DISPLAYCONFIG_MODE_INFO *aModes;
    SIZE_T cbPaths, cbModes;
    LONG lRet = ERROR_SUCCESS;

    if (cPaths == 0 || pPaths == NULL || (cModes != 0 && pModes == NULL) ||
        cPaths > USER_DISPLAYCONFIG_MAX_ELEMENTS || cModes > USER_DISPLAYCONFIG_MAX_ELEMENTS)
    {
        return ERROR_INVALID_PARAMETER;
    }
    cbPaths = cPaths * sizeof(*aPaths);
    cbModes = cModes * sizeof(*aModes);
    C_ASSERT(sizeof(DISPLAYCONFIG_PATH_INFO) % TYPE_ALIGNMENT(DISPLAYCONFIG_MODE_INFO) == 0);
    aPaths = ExAllocatePoolWithTag(PagedPool, cbPaths + cbModes, USERTAG_DISPLAYINFO);
    if (aPaths == NULL)
        return ERROR_NOT_ENOUGH_MEMORY;
    aModes = (DISPLAYCONFIG_MODE_INFO *)((PUCHAR)aPaths + cbPaths);
    _SEH2_TRY
    {
        ProbeForRead(pPaths, cbPaths, sizeof(ULONG));
        RtlCopyMemory(aPaths, pPaths, cbPaths);
        if (cbModes != 0)
        {
            ProbeForRead(pModes, cbModes, sizeof(ULONG));
            RtlCopyMemory(aModes, pModes, cbModes);
        }
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        lRet = ERROR_INVALID_PARAMETER;
    }
    _SEH2_END;
    if (lRet == ERROR_SUCCESS)
    {
        UserEnterExclusive();
        lRet = UserGetRemoteDisplayDevice() ? ERROR_SUCCESS : UserSetSuppliedDisplayConfig(cPaths, aPaths, cModes, aModes, flags);
        UserLeave();
    }
    ExFreePoolWithTag(aPaths, USERTAG_DISPLAYINFO);
    return lRet;
}

LONG
APIENTRY
NtUserSetDisplayConfig(
    _In_ UINT32 numPathArrayElements,
    _In_reads_opt_(numPathArrayElements) DISPLAYCONFIG_PATH_INFO *pathArray,
    _In_ UINT32 numModeInfoArrayElements,
    _In_reads_opt_(numModeInfoArrayElements) DISPLAYCONFIG_MODE_INFO *modeInfoArray,
    _In_ UINT32 flags)
{
    const UINT32 TopologyFlags = SDC_TOPOLOGY_INTERNAL | SDC_TOPOLOGY_CLONE | SDC_TOPOLOGY_EXTEND | SDC_TOPOLOGY_EXTERNAL;
    UINT32 Topology = flags & TopologyFlags;
    BOOL bStore;
    LONG lRet;

    if (!(flags & (SDC_APPLY | SDC_VALIDATE)) || ((flags & SDC_APPLY) && (flags & SDC_VALIDATE)))
        return ERROR_INVALID_PARAMETER;
    if (numPathArrayElements || pathArray || numModeInfoArrayElements || modeInfoArray)
    {
        if (!(flags & SDC_USE_SUPPLIED_DISPLAY_CONFIG))
            return ERROR_NOT_SUPPORTED;
        if (IntIsJobUiLimited(JOB_OBJECT_UILIMIT_DISPLAYSETTINGS))
            return ERROR_ACCESS_DENIED;
        return UserCaptureSuppliedDisplayConfig(numPathArrayElements, pathArray, numModeInfoArrayElements, modeInfoArray, flags);
    }
    if (!Topology || (Topology & (Topology - 1)))
        return ERROR_INVALID_PARAMETER;

    if (IntIsJobUiLimited(JOB_OBJECT_UILIMIT_DISPLAYSETTINGS))
        return ERROR_ACCESS_DENIED;

    UserEnterExclusive();
    /* The logon process moves the desktop for a remote session, which is nobody's choice of a layout */
    bStore = (flags & SDC_APPLY) && !UserIsLogonProcess(PsGetCurrentProcessId());
    if (UserGetRemoteDisplayDevice())
        lRet = ERROR_SUCCESS;
    else
    {
        if (bStore)
            UserForgetConnectedLayout();
        lRet = UserSetDisplayTopology(Topology, (flags & SDC_APPLY) != 0, bStore);
    }
    UserLeave();
    return lRet;
}

static volatile LONG gUserDisplayDetachPending;

static
VOID
UserQueueDisplayConfigurationWorker(VOID)
{
    PUSER_SESSION Session;

    /* The display driver reports from any thread, and the user lock may be held by one that waits for that driver */
    Session = ReadPointerAcquire((PVOID volatile *)&gpDisplaySession);
    if (Session != NULL)
        UserWakeDesktopThread(Session);
}

VOID
NTAPI
UserQueueDisplayConfigurationUpdate(VOID)
{
    if (gpDisplayJoinThread == KeGetCurrentThread())
    {
        InterlockedExchange(&gDisplayJoinEvents, 1);
        InterlockedOr(&gUserDisplayConfigurationPending, DISPLAY_UPDATE_JOIN);
    }
    else
    {
        InterlockedOr(&gUserDisplayConfigurationPending, DISPLAY_UPDATE_EVENT);
    }
    UserQueueDisplayConfigurationWorker();
}


/* An event that could not be applied is tried again at once, and after that with the next update; a newer event starts over */
static
VOID
UserKeepMonitorEvent(
    _Inout_ PGRAPHICS_DEVICE pGraphicsDevice,
    _In_ LONG lMonitorEvent,
    _In_ LONG lUpdate)
{
    ASSERT(lUpdate != 0);
    ASSERT(lMonitorEvent == MONITOR_EVENT_NEW || lMonitorEvent == MONITOR_EVENT_TRIED);
    if (InterlockedCompareExchange(&pGraphicsDevice->lMonitorEvent, MONITOR_EVENT_TRIED, 0) == 0 &&
        lMonitorEvent == MONITOR_EVENT_NEW)
    {
        InterlockedOr(&gUserDisplayConfigurationPending, lUpdate);
        UserQueueDisplayConfigurationWorker();
    }
}

VOID
NTAPI
UserQueueDisplayDetach(VOID)
{
    InterlockedExchange(&gUserDisplayDetachPending, 1);
    UserQueueDisplayConfigurationWorker();
}

static BOOL
UserIsDesktopDisplay(
    _In_ PPDEVOBJ ppdev)
{
    ULONG i;

    for (i = 0; i < gpmdev->cDev && gpmdev->dev[i].ppdev != ppdev; i++);
    return i < gpmdev->cDev;
}

/* The display given, or each display whose monitor went away, leaves the desktop and the others close the gap. When they
 * could not, as their monitors went too, a later update does it */
static BOOL
UserDetachDisplaysRearranged(
    _In_opt_ PPDEVOBJ ppdevLeaving)
{
    PPDEVOBJ appdev[MULTI_LAYOUT_MAX_DISPLAYS];
    RECTL arcl[MULTI_LAYOUT_MAX_DISPLAYS];
    BOOL abLeaving[MULTI_LAYOUT_MAX_DISPLAYS], abRemoved[MULTI_LAYOUT_MAX_DISPLAYS];
    UNICODE_STRING ustrName;
    DEVMODEW dm;
    LONG lResult;
    ULONG cDev, cStay, i;
    BOOL bLeaving = FALSE, bDetached = FALSE;

    ASSERT(gpmdev != NULL);
    cDev = gpmdev->cDev;
    if (cDev < 2 || cDev > MULTI_LAYOUT_MAX_DISPLAYS)
        return FALSE;
    for (i = 0; i < cDev; i++)
    {
        appdev[i] = gpmdev->dev[i].ppdev;
        ASSERT(appdev[i] != gpmdev->ppdevGlobal);
        PDEVOBJ_vReference(appdev[i]);
        MultiDisplayRect(appdev[i], &arcl[i]);
        abRemoved[i] = FALSE;
        if (ppdevLeaving != NULL)
            abLeaving[i] = appdev[i] == ppdevLeaving;
        else
            abLeaving[i] = appdev[i]->pGraphicsDevice != NULL && EngpDisplayLostMonitor(appdev[i]->pGraphicsDevice, &abRemoved[i]);
        ASSERT(!abRemoved[i] || abLeaving[i]);
        bLeaving |= abLeaving[i];
    }
    MultiLayoutKeepPresent(arcl, cDev, abRemoved, abLeaving);
    cStay = bLeaving ? MultiLayoutWithout(arcl, cDev, abLeaving) : cDev;
    if (cStay != 0 && cStay != cDev)
    {
        if (ppdevLeaving == NULL && !gbDisplayMoveFailed)
            UserRememberDisplayLayout();
        for (i = 0; ppdevLeaving == NULL && i < cDev; i++)
        {
            if (abLeaving[i])
                UserRememberDepartedWindows(appdev[i]->pGraphicsDevice);
        }
        for (i = 0; i < cDev && gpmdev->cDev > 1; i++)
        {
            if (!abLeaving[i])
                continue;
            if (UserDetachDisplay(appdev[i]))
                bDetached = TRUE;
            else
                ERR("Could not take display %lu off the desktop\n", i);
        }
        /* That gave up the user lock, so another display can have left meanwhile */
        for (i = 0; i < cDev; i++)
            abLeaving[i] |= !UserIsDesktopDisplay(appdev[i]);
        (VOID)MultiLayoutWithout(arcl, cDev, abLeaving);
        for (i = 0; i < cDev && gpmdev->cDev > 1; i++)
        {
            if (abLeaving[i] || !UserIsDesktopDisplay(appdev[i]) || appdev[i]->pGraphicsDevice == NULL || appdev[i]->pdmwDev == NULL ||
                ((appdev[i]->pdmwDev->dmFields & DM_POSITION) &&
                 appdev[i]->pdmwDev->dmPosition.x == arcl[i].left && appdev[i]->pdmwDev->dmPosition.y == arcl[i].top))
            {
                continue;
            }
            RtlZeroMemory(&dm, sizeof(dm));
            dm.dmSize = sizeof(dm);
            dm.dmFields = DM_PELSWIDTH | DM_PELSHEIGHT | DM_BITSPERPEL | DM_DISPLAYFREQUENCY | DM_POSITION;
            dm.dmPelsWidth = appdev[i]->pdmwDev->dmPelsWidth;
            dm.dmPelsHeight = appdev[i]->pdmwDev->dmPelsHeight;
            dm.dmBitsPerPel = appdev[i]->pdmwDev->dmBitsPerPel;
            dm.dmDisplayFrequency = appdev[i]->pdmwDev->dmDisplayFrequency;
            dm.dmPosition.x = arcl[i].left;
            dm.dmPosition.y = arcl[i].top;
            UserKeepOrientation(&dm, appdev[i]->pdmwDev);
            RtlInitUnicodeString(&ustrName, appdev[i]->pGraphicsDevice->szWinDeviceName);
            if (!UserChangeDisplayTopology(&ustrName, &dm, 0, &lResult) || lResult == DISP_CHANGE_SUCCESSFUL)
                continue;
            gbDisplayMoveFailed = TRUE;
            ERR("Could not move display %wZ after another left the desktop: %ld\n", &ustrName, lResult);
        }
    }
    for (i = 0; i < cDev; i++)
        PDEVOBJ_vRelease(appdev[i]);
    return bDetached;
}

/* The caller tells the applications, which gives up the user lock, once all of the change is done */
static BOOL
UserTakeDesktopToDisplay(
    _In_ PPDEVOBJ ppdev,
    _In_ PGRAPHICS_DEVICE pGraphicsDevice)
{
    PDEVMODEW pdm = NULL;
    BOOL bMoved, bLost, bOn = TRUE;

    ASSERT(gpmdev->cDev == 1 && ppdev == gpmdev->ppdevGlobal);
    ASSERT(ppdev->pGraphicsDevice != pGraphicsDevice);
    ASSERT(gppdevDetached == NULL);
    bLost = EngpDisplayLostMonitor(pGraphicsDevice, NULL);
    /* A monitor that comes to a display on the desktop switches nothing on, so the source goes on without one too */
    if (pGraphicsDevice->DeviceObject != NULL)
        bOn = UserSetDisplayOnDesktop(pGraphicsDevice, TRUE);
    /* The list and the mode set below cover the event that turning the display on raised */
    if (pGraphicsDevice->DeviceObject != NULL && !bLost)
        InterlockedExchange(&pGraphicsDevice->lMonitorEvent, 0);
    /* With a monitor, listing the modes tries once more */
    if (bOn || !bLost)
        pdm = UserSelectExternalDisplayMode(pGraphicsDevice, ppdev);
    bMoved = pdm != NULL && UserSwitchDesktopDisplay(ppdev, pGraphicsDevice, pdm);
    if (pdm != NULL)
        ExFreePoolWithTag(pdm, GDITAG_DEVMODE);
    if (bMoved)
    {
        gbDisplaysChosen = FALSE;
        ASSERT(ppdev->pGraphicsDevice == pGraphicsDevice);
        EngpSetPrimaryGraphicsDevice(pGraphicsDevice);
        PDEVOBJ_vReleaseDetachedDisplay();
    }
    return bMoved;
}

/* Prefers a display that would join the desktop by itself to one that was taken off, and takes one without a monitor only
 * when the display that is left has no device any more */
static BOOL
UserTakeDesktopToPresentDisplay(
    _In_ PPDEVOBJ ppdev)
{
    PGRAPHICS_DEVICE pGraphicsDevice;
    BOOL bMoved = FALSE, bRejoins;
    ULONG iPass, i, cPasses;

    cPasses = EngpIsDisconnectedGraphicsDevice(ppdev->pGraphicsDevice) || EngpGraphicsDeviceRemoved(ppdev->pGraphicsDevice) ? 3 : 2;
    for (iPass = 0; !bMoved && iPass < cPasses; iPass++)
    {
        for (i = 0; !bMoved && (pGraphicsDevice = EngpFindGraphicsDevice(NULL, i)) != NULL; i++)
        {
            if (!UserIsExternalDisplay(pGraphicsDevice, ppdev) || EngpGraphicsDeviceRemoved(pGraphicsDevice))
                continue;
            bRejoins = UserDetachedDisplayRejoins(pGraphicsDevice);
            if (iPass != (bRejoins ? 0u : UserDisplayHasMonitor(pGraphicsDevice) ? 1u : 2u))
                continue;
            UserBeginDisplayJoin(0);
            bMoved = UserTakeDesktopToDisplay(ppdev, pGraphicsDevice);
            UserEndDisplayJoin();
        }
    }
    for (i = 0; bMoved && (pGraphicsDevice = EngpFindGraphicsDevice(NULL, i)) != NULL; i++)
    {
        if (UserIsExternalDisplay(pGraphicsDevice, ppdev) && !UserDetachedDisplayRejoins(pGraphicsDevice))
            UserSetDisplayOnDesktop(pGraphicsDevice, FALSE);
    }
    /* What the tries announced starts no other one. For a monitor that came meanwhile, the driver queued an update */
    for (i = 0; !bMoved && (pGraphicsDevice = EngpFindGraphicsDevice(NULL, i)) != NULL; i++)
        InterlockedCompareExchange(&pGraphicsDevice->lMonitorEvent, MONITOR_EVENT_TRIED, MONITOR_EVENT_NEW);
    return bMoved;
}

static BOOL
UserAllDisplaysRemoved(VOID)
{
    PGRAPHICS_DEVICE pGraphicsDevice;
    ULONG i;

    for (i = 0; i < gpmdev->cDev; i++)
    {
        pGraphicsDevice = gpmdev->dev[i].ppdev->pGraphicsDevice;
        if (pGraphicsDevice == NULL || !EngpGraphicsDeviceRemoved(pGraphicsDevice))
            return FALSE;
    }
    return TRUE;
}

/* A desktop whose displays all lost their devices moves to a display that is present, or else to the disconnected one */
static VOID
UserLeaveRemovedDisplays(VOID)
{
    PGRAPHICS_DEVICE pGraphicsDevice;
    PPDEVOBJ ppdev;
    WORD OrigBC;
    BOOL bMoved;

    /* Taking a display off gives up the user lock, so another display can join meanwhile */
    while (gpmdev != NULL && UserAllDisplaysRemoved())
    {
        if (gpmdev->cDev > 1)
        {
            ppdev = gpmdev->dev[gpmdev->cDev - 1].ppdev;
            PDEVOBJ_vReference(ppdev);
            bMoved = UserDetachDisplay(ppdev);
            PDEVOBJ_vRelease(ppdev);
            if (bMoved)
                continue;
            ERR("Could not take a removed display off the desktop\n");
            return;
        }

        OrigBC = gpsi->BitCount;
        ppdev = EngpGetPDEV(NULL);
        PDEVOBJ_vReleaseDetachedDisplay();
        bMoved = UserTakeDesktopToPresentDisplay(ppdev);
        if (!bMoved)
        {
            pGraphicsDevice = EngpGetDisconnectedGraphicsDevice();
            bMoved = pGraphicsDevice != NULL && UserTakeDesktopToDisplay(ppdev, pGraphicsDevice);
        }
        PDEVOBJ_vRelease(ppdev);
        if (bMoved)
            UserNotifyDisplayChange(OrigBC, 0);
        else
            ERR("Could not move the desktop off a removed display\n");
        return;
    }
}

/* The disconnected display holds the desktop of the console only until another display can */
static VOID
UserLeaveDisconnectedDisplay(VOID)
{
    PPDEVOBJ ppdev = NULL;
    WORD OrigBC = gpsi->BitCount;
    BOOL bMoved = FALSE;
    ULONG i;

    if (gpmdev == NULL || !gbConsoleSession)
        return;
    for (i = 0; ppdev == NULL && i < gpmdev->cDev; i++)
    {
        if (gpmdev->dev[i].ppdev->pGraphicsDevice != NULL &&
            EngpIsDisconnectedGraphicsDevice(gpmdev->dev[i].ppdev->pGraphicsDevice))
        {
            ppdev = gpmdev->dev[i].ppdev;
            PDEVOBJ_vReference(ppdev);
        }
    }
    if (ppdev != NULL)
    {
        if (gpmdev->cDev > 1)
            UserDetachDisplaysRearranged(ppdev);
        else if (gppdevDetached == NULL)
            bMoved = UserTakeDesktopToPresentDisplay(ppdev);
        PDEVOBJ_vRelease(ppdev);
    }
    EngpReleaseDisconnectedGraphicsDevice();
    if (bMoved)
        UserNotifyDisplayChange(OrigBC, 0);
}

static BOOL
UserOnDisconnectedDisplay(VOID)
{
    ASSERT(gpmdev != NULL);
    return gpmdev->cDev == 1 && gpmdev->ppdevGlobal->pGraphicsDevice != NULL &&
           EngpIsDisconnectedGraphicsDevice(gpmdev->ppdevGlobal->pGraphicsDevice);
}

/* Whether no display of the desktop has a monitor any more, but one that was kept off does. One that joins by itself needs
 * no help */
static BOOL
UserOnUnpluggedDisplays(VOID)
{
    PGRAPHICS_DEVICE pGraphicsDevice;
    PPDEVOBJ ppdevMain;
    BOOL bRemoved, bConnected = FALSE;
    ULONG i;

    if (gpmdev == NULL || !gbConsoleSession || gppdevDetached != NULL || UserOnDisconnectedDisplay())
        return FALSE;
    for (i = 0; i < gpmdev->cDev; i++)
    {
        pGraphicsDevice = gpmdev->dev[i].ppdev->pGraphicsDevice;
        if (pGraphicsDevice == NULL || !EngpDisplayLostMonitor(pGraphicsDevice, &bRemoved) || bRemoved)
            return FALSE;
    }
    ppdevMain = MultiPrimaryDisplay(gpmdev);
    for (i = 0; (pGraphicsDevice = EngpFindGraphicsDevice(NULL, i)) != NULL; i++)
    {
        if (!UserIsExternalDisplay(pGraphicsDevice, ppdevMain) || EngpDisplayLostMonitor(pGraphicsDevice, NULL))
            continue;
        if (UserDetachedDisplayRejoins(pGraphicsDevice))
            return FALSE;
        bConnected |= UserDisplayHasMonitor(pGraphicsDevice);
    }
    return bConnected;
}

/* A display starts with its output on. One that has a monitor and stays off the desktop does not keep it lit */
static VOID
UserSwitchOffUnusedOutputs(VOID)
{
    PGRAPHICS_DEVICE pGraphicsDevice;
    PPDEVOBJ ppdevMain;
    ULONG i;

    ASSERT(UserIsEnteredExclusive());
    ASSERT(gpDisplayJoinThread == NULL);
    /* The desktop may still need one of them */
    if (gpmdev == NULL || !gbConsoleSession || gppdevDetached != NULL || UserOnDisconnectedDisplay() || UserOnUnpluggedDisplays())
        return;
    ppdevMain = MultiPrimaryDisplay(gpmdev);
    if (ppdevMain->pGraphicsDevice == NULL)
        return;
    for (i = 0; (pGraphicsDevice = EngpFindGraphicsDevice(NULL, i)) != NULL; i++)
    {
        if (UserIsExternalDisplay(pGraphicsDevice, ppdevMain) && !pGraphicsDevice->bSourceOff &&
            UserDisplayHasMonitor(pGraphicsDevice) && !UserDetachedDisplayRejoins(pGraphicsDevice))
        {
            UserSetDisplayOnDesktop(pGraphicsDevice, FALSE);
        }
    }
}

VOID
UserFirstDesktopShown(VOID)
{
    if (UserOnUnpluggedDisplays())
        UserQueueDisplayConfigurationUpdate();
    else
        UserSwitchOffUnusedOutputs();
}

static VOID CALLBACK
UserUnpluggedDisplayTimer(
    _In_ HWND hwnd,
    _In_ UINT uMsg,
    _In_ UINT_PTR idEvent,
    _In_ DWORD dwTime)
{
    UNREFERENCED_PARAMETER(hwnd);
    UNREFERENCED_PARAMETER(uMsg);
    UNREFERENCED_PARAMETER(idEvent);
    UNREFERENCED_PARAMETER(dwTime);
    if (InterlockedCompareExchange(&glUnpluggedWait, UNPLUGGED_WAIT_OVER, UNPLUGGED_WAIT_RUNS) == UNPLUGGED_WAIT_RUNS)
        UserQueueDisplayConfigurationUpdate();
}

/* The desktop goes to a display that was kept off until the monitors it was on are back. With no other monitor it stays */
static VOID
UserLeaveUnpluggedDisplays(VOID)
{
    PPDEVOBJ ppdev;
    WORD OrigBC;
    BOOL bMoved;
    ULONG i;

    ASSERT(UserIsEnteredExclusive());
    if (!UserOnUnpluggedDisplays())
    {
        InterlockedExchange(&glUnpluggedWait, UNPLUGGED_WAIT_NONE);
        return;
    }
    if (InterlockedCompareExchange(&glUnpluggedWait, UNPLUGGED_WAIT_RUNS, UNPLUGGED_WAIT_NONE) == UNPLUGGED_WAIT_NONE)
    {
        gUnpluggedTimer = IntSetTimer(NULL, gUnpluggedTimer, UNPLUGGED_DISPLAY_WAIT, UserUnpluggedDisplayTimer,
                                      TMRF_RIT | TMRF_ONESHOT);
    }
    if (gUnpluggedTimer != 0 && ReadAcquire(&glUnpluggedWait) == UNPLUGGED_WAIT_RUNS)
        return;
    InterlockedExchange(&glUnpluggedWait, UNPLUGGED_WAIT_NONE);
    UserRememberDisplayLayout();
    for (i = 0; i < gpmdev->cDev; i++)
        UserRememberDepartedWindows(gpmdev->dev[i].ppdev->pGraphicsDevice);
    /* Taking a display off gives up the user lock, so a monitor can be back meanwhile */
    while (UserOnUnpluggedDisplays())
    {
        if (gpmdev->cDev > 1)
        {
            ppdev = gpmdev->dev[gpmdev->cDev - 1].ppdev;
            PDEVOBJ_vReference(ppdev);
            bMoved = UserDetachDisplay(ppdev);
            PDEVOBJ_vRelease(ppdev);
            if (bMoved)
                continue;
            ERR("Could not take a display without a monitor off the desktop\n");
            return;
        }

        OrigBC = gpsi->BitCount;
        ppdev = EngpGetPDEV(NULL);
        bMoved = UserTakeDesktopToPresentDisplay(ppdev);
        PDEVOBJ_vRelease(ppdev);
        if (bMoved)
            UserNotifyDisplayChange(OrigBC, 0);
        else
            ERR("Could not move the desktop off a display without a monitor\n");
        return;
    }
}

VOID
NTAPI
co_UserProcessDisplayConfigurationUpdate(VOID)
{
    PGRAPHICS_DEVICE pGraphicsDevice;
    VIDEO_MODE_INFORMATION ModeInfo;
    UNICODE_STRING ustrDevice;
    DEVMODEW dm;
    PPDEVOBJ ppdev;
    ULONG iDevNum, cbReturned;
    LONG lResult, lMonitorEvent, lUpdate;
    BOOL bEventDevice;

    /* A remote session returns to the display it parked; a removed display leaves with the update below */
    if (InterlockedExchange(&gUserDisplayDetachPending, 0) != 0)
    {
        if (gpmdev != NULL && gpmdev->cDev == 1 && UserAllDisplaysRemoved())
            gbDisplaysChosen = FALSE;
        if (gppdevDetached != NULL)
            (VOID)UserSetDisplayTopology(SDC_TOPOLOGY_INTERNAL, TRUE, FALSE);
    }

    lUpdate = InterlockedExchange(&gUserDisplayConfigurationPending, 0);
    if (lUpdate == 0)
        return;

    /* A source that starts driving an output has a display device that may be new to win32k */
    EngpUpdateGraphicsDeviceList();
    /* The mode of one display is set with all the others on the desktop, which fails for one that shows nothing */
    if (gpmdev != NULL && gpmdev->cDev > 1)
        UserDetachDisplaysRearranged(NULL);
    /* A try that failed announced only its own sources, and the next one waits for an event of the driver */
    if (lUpdate & DISPLAY_UPDATE_EVENT)
        UserLeaveRemovedDisplays();
    EngpReleaseRemovedGraphicsDevices();
    if (lUpdate & DISPLAY_UPDATE_EVENT)
    {
        UserLeaveDisconnectedDisplay();
        UserLeaveUnpluggedDisplays();
    }
    for (iDevNum = 0; (pGraphicsDevice = EngpFindGraphicsDevice(NULL, iDevNum)) != NULL; ++iDevNum)
    {
        lMonitorEvent = InterlockedExchange(&pGraphicsDevice->lMonitorEvent, 0);
        bEventDevice = lMonitorEvent != 0;
        RtlInitUnicodeString(&ustrDevice, pGraphicsDevice->szWinDeviceName);
        ppdev = EngpGetPDEV(&ustrDevice);
        if (ppdev == NULL)
        {
            /* A detached display device lists the modes of whatever output it drives now */
            if (!EngpBuildDetachedModeList(pGraphicsDevice, TRUE) && bEventDevice)
                UserKeepMonitorEvent(pGraphicsDevice, lMonitorEvent, lUpdate);
            continue;
        }

        if (gpmdev != NULL && gpmdev->cDev > 1 && EngpDisplayLostMonitor(pGraphicsDevice, NULL))
        {
            PDEVOBJ_vRelease(ppdev);
            continue;
        }

        RtlZeroMemory(&ModeInfo, sizeof(ModeInfo));
        if (EngDeviceIoControl((HANDLE)pGraphicsDevice->DeviceObject,
                               IOCTL_VIDEO_QUERY_CURRENT_MODE,
                               NULL, 0,
                               &ModeInfo, sizeof(ModeInfo),
                               &cbReturned) != ERROR_SUCCESS ||
            cbReturned < sizeof(ModeInfo))
        {
            if (bEventDevice)
                UserKeepMonitorEvent(pGraphicsDevice, lMonitorEvent, lUpdate);
            PDEVOBJ_vRelease(ppdev);
            continue;
        }

        if (ModeInfo.VisScreenWidth == 0 || ModeInfo.VisScreenHeight == 0)
        {
            PDEVOBJ_vRelease(ppdev);
            continue;
        }

        if (!bEventDevice &&
            ModeInfo.VisScreenWidth == ppdev->pdmwDev->dmPelsWidth &&
            ModeInfo.VisScreenHeight == ppdev->pdmwDev->dmPelsHeight &&
            (ModeInfo.Frequency == 0 || ModeInfo.Frequency == ppdev->pdmwDev->dmDisplayFrequency))
        {
            PDEVOBJ_vRelease(ppdev);
            continue;
        }

        RtlZeroMemory(&dm, sizeof(dm));
        dm.dmSize = sizeof(dm);
        dm.dmFields = DM_PELSWIDTH | DM_PELSHEIGHT | DM_BITSPERPEL;
        dm.dmPelsWidth = ModeInfo.VisScreenWidth;
        dm.dmPelsHeight = ModeInfo.VisScreenHeight;
        dm.dmBitsPerPel = ppdev->pdmwDev->dmBitsPerPel;
        if (ModeInfo.Frequency != 0)
        {
            dm.dmFields |= DM_DISPLAYFREQUENCY;
            dm.dmDisplayFrequency = ModeInfo.Frequency;
        }
        if (dm.dmPelsWidth == ppdev->pdmwDev->dmPelsWidth && dm.dmPelsHeight == ppdev->pdmwDev->dmPelsHeight)
            UserKeepOrientation(&dm, ppdev->pdmwDev);
        PDEVOBJ_vRefreshModeList(ppdev);
        PDEVOBJ_vRelease(ppdev);

        /* The driver moved the surface it maps for the device, so even the active mode is set again */
        lResult = IntChangeDisplaySettings(&ustrDevice, &dm, CDS_RESET, bEventDevice);
        if (lResult != DISP_CHANGE_SUCCESSFUL)
        {
            ERR("Display %wZ: monitor change to %lux%lu failed (%ld)\n",
                &ustrDevice, dm.dmPelsWidth, dm.dmPelsHeight, lResult);
            if (bEventDevice)
                UserKeepMonitorEvent(pGraphicsDevice, lMonitorEvent, lUpdate);
        }
    }

    EngpAnswerRemovalQueries();

    /* A display that appears or gets a monitor after the start extends the desktop unless its own join was all that changed.
     * One that could not move without a monitor goes to its place now */
    if ((lUpdate & DISPLAY_UPDATE_EVENT) && gpmdev != NULL && !UserOnDisconnectedDisplay() && !UserRestoreDisplayLayout() &&
        (UserHasNewDetachedDisplay(FALSE) || (gbDisplayMoveFailed && gpmdev->cDev > 1)))
    {
        lResult = UserApplyStoredDisplaySettings(0, TRUE);
        if (lResult != DISP_CHANGE_SUCCESSFUL)
            ERR("Could not extend the desktop to a new display: %ld\n", lResult);
        /* A display that lost its monitor while it was the only one can leave now */
        if (gpmdev->cDev > 1)
            UserDetachDisplaysRearranged(NULL);
    }
    if (lUpdate & DISPLAY_UPDATE_EVENT)
        UserSwitchOffUnusedOutputs();
}

VOID
UserDisplayNotifyShutdown(
    PPROCESSINFO ppiCurrent)
{
    if (ppiCurrent == gpFullscreen)
    {
        UserChangeDisplaySettings(NULL, NULL, 0, NULL);
        if (gpFullscreen)
            ERR("Failed to restore display mode!\n");
    }
}

LONG
APIENTRY
NtUserChangeDisplaySettings(
    PUNICODE_STRING pustrDevice,
    LPDEVMODEW lpDevMode,
    DWORD dwflags,
    LPVOID lParam)
{
    WCHAR awcDevice[CCHDEVICENAME];
    UNICODE_STRING ustrDevice;
    UNICODE_STRING ustrCaptured;
    DEVMODEW dmLocal;
    WORD wSize;
    LONG lRet;

    if (IntIsJobUiLimited(JOB_OBJECT_UILIMIT_DISPLAYSETTINGS))
    {
        EngSetLastError(ERROR_ACCESS_DENIED);
        return DISP_CHANGE_FAILED;
    }

    /* Check arguments */
    if ((dwflags != CDS_VIDEOPARAMETERS) && (lParam != NULL))
    {
        EngSetLastError(ERROR_INVALID_PARAMETER);
        return DISP_CHANGE_BADPARAM;
    }

    /* Check flags */
    if ((dwflags & (CDS_GLOBAL|CDS_NORESET)) && !(dwflags & CDS_UPDATEREGISTRY))
    {
        return DISP_CHANGE_BADFLAGS;
    }

    if ((dwflags & CDS_RESET) && (dwflags & CDS_NORESET))
    {
        return DISP_CHANGE_BADFLAGS;
    }

    /* Copy the device name */
    if (pustrDevice)
    {
        /* Initialize destination string */
        RtlInitEmptyUnicodeString(&ustrDevice, awcDevice, sizeof(awcDevice));

        _SEH2_TRY
        {
            /* Probe the UNICODE_STRING and the buffer */
            ProbeForRead(pustrDevice, sizeof(UNICODE_STRING), 1);
            ustrCaptured = *pustrDevice;
            ProbeForRead(ustrCaptured.Buffer, ustrCaptured.Length, 1);

            /* Copy the string */
            RtlCopyUnicodeString(&ustrDevice, &ustrCaptured);
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            /* Set and return error */
            SetLastNtError(_SEH2_GetExceptionCode());
            _SEH2_YIELD(return DISP_CHANGE_BADPARAM);
        }
        _SEH2_END

        pustrDevice = &ustrDevice;
   }

    /* Copy devmode */
    if (lpDevMode)
    {
        _SEH2_TRY
        {
            /* Probe the size field of the structure */
            wSize = ProbeForReadUshort(&lpDevMode->dmSize);

            /* Calculate usable size */
            wSize = min(wSize, sizeof(dmLocal));

            /* Probe and copy the full DEVMODE */
            ProbeForRead(lpDevMode, wSize, 1);
            RtlZeroMemory(&dmLocal, sizeof(dmLocal));
            RtlCopyMemory(&dmLocal, lpDevMode, wSize);
            dmLocal.dmSize = wSize;
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            /* Set and return error */
            SetLastNtError(_SEH2_GetExceptionCode());
            _SEH2_YIELD(return DISP_CHANGE_BADPARAM);
        }
        _SEH2_END

        /* Check for extra parameters */
        if (dmLocal.dmDriverExtra > 0)
        {
            /* FIXME: TODO */
            ERR("lpDevMode->dmDriverExtra is IGNORED!\n");
            dmLocal.dmDriverExtra = 0;
        }

        /* Use the local structure */
        lpDevMode = &dmLocal;
    }

    // FIXME: Copy videoparameters

    /* Acquire global USER lock */
    UserEnterExclusive();

    /* A remote session keeps the display of its client */
    if (UserGetRemoteDisplayDevice())
        lRet = DISP_CHANGE_SUCCESSFUL;
    else if (!(dwflags & CDS_NORESET) && GetW32ThreadInfo()->rpdesk != gpdeskInputDesktop)
        lRet = DISP_CHANGE_FAILED;
    else
    {
        if (!(dwflags & CDS_TEST))
            UserForgetConnectedLayout();
        lRet = UserChangeDisplaySettings(pustrDevice, lpDevMode, dwflags, NULL);
    }

    /* Release lock */
    UserLeave();

    return lRet;
}
