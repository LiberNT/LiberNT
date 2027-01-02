/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     The session's display devices and their physical devices (PDEVs)
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "engp.h"
#include <ntddvdeo.h>
#include <libernt/dwmframe.h>

#define W32K_TAG_PDEV 'vK3W'
#define W32K_DISPLAY_DRIVER L"cdd"
#define W32K_MAX_DISPLAY_DEVICES 16

typedef struct _W32K_PDEV_SESSION
{
    LIST_ENTRY W32kPdevs;
    PW32K_PDEV W32kPrimaryPdev;
    HSEMAPHORE W32kModeChangeLock;
} W32K_PDEV_SESSION;

W32K_DEFINE_SESSION_PART(W32kPdevSession, W32K_PDEV_SESSION, NULL);

#define W32kPdevSessionOf() W32K_BASE_SESSION(W32kPdevSession, W32K_PDEV_SESSION)
#define W32kPdevs (W32kPdevSessionOf()->W32kPdevs)
#define W32kPrimaryPdev (W32kPdevSessionOf()->W32kPrimaryPdev)
#define W32kModeChangeLock (W32kPdevSessionOf()->W32kModeChangeLock)

NTSTATUS W32kInitializeDisplayDrivers(VOID);
PW32K_DRIVER W32kLoadDisplayDriver(_In_ PCUNICODE_STRING Name);
VOID W32kReleaseDisplayDriver(_In_ PW32K_DRIVER Driver);
VOID W32kEngInitializeSurfaces(VOID);

NTSTATUS
W32kEngInitialize(VOID)
{
    NTSTATUS Status;

    PAGED_CODE();
    InitializeListHead(&W32kPdevs);
    W32kModeChangeLock = EngCreateSemaphore();
    if (W32kModeChangeLock == NULL)
        return STATUS_NO_MEMORY;
    W32kEngInitializeSurfaces();
    Status = W32kInitializeDisplayLayout();
    if (!NT_SUCCESS(Status))
        return Status;
    return W32kInitializeDisplayDrivers();
}

/* Held shared by every user of a display PDEV's mode, its primary and its palette; a mode change holds it exclusive */
VOID
NTAPI
W32kAcquireDynamicModeChangeLockShared(VOID)
{
    PAGED_CODE();
    ASSERT(W32kModeChangeLock != NULL);
    EngAcquireSemaphoreShared(W32kModeChangeLock);
}

VOID
NTAPI
W32kReleaseDynamicModeChangeLockShared(VOID)
{
    PAGED_CODE();
    ASSERT(W32kModeChangeLock != NULL);
    ASSERT(EngIsSemaphoreSharedByCurrentThread(W32kModeChangeLock));
    EngReleaseSemaphore(W32kModeChangeLock);
}

static
NTSTATUS
W32kReadDeviceMapValue(
    _In_ HANDLE Key,
    _In_ PCWSTR Name,
    _Out_writes_bytes_(Size) PKEY_VALUE_PARTIAL_INFORMATION Value,
    _In_ ULONG Size)
{
    UNICODE_STRING ValueName;
    ULONG Length;

    RtlInitUnicodeString(&ValueName, Name);
    return ZwQueryValueKey(Key, &ValueName, KeyValuePartialInformation, Value, Size, &Length);
}

VOID
NTAPI
W32kReferencePdev(
    _Inout_ PW32K_PDEV Pdev)
{
    LONG References = InterlockedIncrement(&Pdev->References);

    ASSERT(References > 1);
    UNREFERENCED_PARAMETER(References);
}

/* The device went with W32kLeavePdev or W32kDestroyPdev; the memory, the lock and the driver stay for those who still look */
VOID
NTAPI
W32kDereferencePdev(
    _Inout_ PW32K_PDEV Pdev)
{
    LONG References = InterlockedDecrement(&Pdev->References);

    PAGED_CODE();
    ASSERT(References >= 0);

    if (References != 0)
        return;
    ASSERT(!Pdev->Enabled);
    ASSERT(Pdev->PrimarySurface == NULL);
    ASSERT(Pdev->DriverPdev == NULL);
    ASSERT(Pdev->DeviceFile == NULL);
    if (Pdev->Driver != NULL)
        W32kReleaseDisplayDriver(Pdev->Driver);
    if (Pdev->Lock != NULL)
        EngDeleteSemaphore(Pdev->Lock);
    ExFreePoolWithTag(Pdev, W32K_TAG_PDEV);
}

/* The surface and the driver's PDEV go; the display device stays open */
static
VOID
W32kStopPdev(
    _Inout_ PW32K_PDEV Pdev)
{
    PAGED_CODE();
    ASSERT(Pdev != NULL);

    if (Pdev->PrimarySurface != NULL)
    {
        EngUnlockSurface(&Pdev->PrimarySurface->SurfObj);
        Pdev->PrimarySurface = NULL;
    }
    if (Pdev->Primary != NULL)
    {
        ASSERT(Pdev->Driver != NULL);
        ((PFN_DrvDisableSurface)W32K_PDEV_FUNCTION(Pdev, INDEX_DrvDisableSurface))(Pdev->DriverPdev);
        Pdev->Primary = NULL;
    }
    if (Pdev->DriverPdev != NULL)
    {
        ASSERT(Pdev->Driver != NULL);
        ((PFN_DrvDisablePDEV)W32K_PDEV_FUNCTION(Pdev, INDEX_DrvDisablePDEV))(Pdev->DriverPdev);
        Pdev->DriverPdev = NULL;
    }
    Pdev->Palette = NULL;
}

static
VOID
W32kCloseDisplayDevice(
    _Inout_ PW32K_PDEV Pdev)
{
    PFILE_OBJECT DeviceFile = Pdev->DeviceFile;

    PAGED_CODE();
    ASSERT(Pdev->DriverPdev == NULL);

    Pdev->DeviceFile = NULL;
    if (DeviceFile != NULL)
        ObDereferenceObject(DeviceFile);
    if (Pdev->Watched)
        W32kReleaseDisplayDevice(Pdev->DeviceNumber);
}

static
VOID
W32kDestroyPdev(
    _In_ PW32K_PDEV Pdev)
{
    PAGED_CODE();

    W32kStopPdev(Pdev);
    W32kCloseDisplayDevice(Pdev);
    W32kDereferencePdev(Pdev);
}

/* A source that was taken off the desktop drives no output; a display that has no such switch is always on */
BOOLEAN
W32kSetSourceOnDesktop(
    _In_ PW32K_PDEV Pdev,
    _In_ BOOLEAN OnDesktop)
{
    ULONG Value = OnDesktop;
    DWORD Returned;
    DWORD Error;

    PAGED_CODE();
    ASSERT(Pdev->DeviceFile != NULL);

    Error = EngDeviceIoControl((HANDLE)Pdev->Device, IOCTL_VIDEO_DXGK_SET_SOURCE_ON_DESKTOP, &Value, sizeof(Value),
                               NULL, 0, &Returned);
    return Error == ERROR_SUCCESS || Error == ERROR_INVALID_FUNCTION || Error == ERROR_NOT_SUPPORTED;
}

/* A display that does not answer counts as connected */
BOOLEAN
W32kSourceHasMonitor(
    _In_ PW32K_PDEV Pdev)
{
    ULONG Value = 0;
    DWORD Returned;

    PAGED_CODE();
    ASSERT(!W32kIsStubDisplay(Pdev));

    if (EngDeviceIoControl((HANDLE)Pdev->Device, IOCTL_VIDEO_DXGK_QUERY_SOURCE_MONITOR, NULL, 0, &Value, sizeof(Value),
                           &Returned) != ERROR_SUCCESS || Returned < sizeof(Value))
    {
        return TRUE;
    }
    return Value != 0;
}

/* The mode the display device is in, which a new monitor can have changed without a call of win32k */
BOOLEAN
W32kQueryDriverMode(
    _In_ PW32K_PDEV Pdev,
    _Inout_ PDEVMODEW Mode)
{
    VIDEO_MODE_INFORMATION Information;
    DWORD Returned;

    PAGED_CODE();

    RtlZeroMemory(&Information, sizeof(Information));
    if (EngDeviceIoControl((HANDLE)Pdev->Device, IOCTL_VIDEO_QUERY_CURRENT_MODE, NULL, 0, &Information,
                           sizeof(Information), &Returned) != ERROR_SUCCESS ||
        Returned < sizeof(Information) || Information.VisScreenWidth == 0 || Information.VisScreenHeight == 0)
    {
        return FALSE;
    }
    Mode->dmFields |= DM_PELSWIDTH | DM_PELSHEIGHT;
    Mode->dmPelsWidth = Information.VisScreenWidth;
    Mode->dmPelsHeight = Information.VisScreenHeight;
    if (Information.Frequency != 0)
    {
        Mode->dmFields |= DM_DISPLAYFREQUENCY;
        Mode->dmDisplayFrequency = Information.Frequency;
    }
    return TRUE;
}

/* A display device with its driver, before it has a mode and a surface */
static
NTSTATUS
W32kOpenPdev(
    _In_ ULONG DeviceNumber,
    _Out_ PW32K_PDEV *Result)
{
    UNICODE_STRING DriverName = RTL_CONSTANT_STRING(W32K_DISPLAY_DRIVER);
    PW32K_PDEV Pdev;
    NTSTATUS Status;

    PAGED_CODE();
    *Result = NULL;

    Pdev = ExAllocatePoolZero(PagedPool, sizeof(W32K_PDEV), W32K_TAG_PDEV);
    if (Pdev == NULL)
        return STATUS_NO_MEMORY;
    Pdev->References = 1;
    RtlInitEmptyUnicodeString(&Pdev->DeviceName, Pdev->DeviceNameBuffer, sizeof(Pdev->DeviceNameBuffer));
    Pdev->DeviceNumber = DeviceNumber;
    Status = RtlUnicodeStringPrintf(&Pdev->DeviceName, L"\\Device\\Video%lu", DeviceNumber);
    if (!NT_SUCCESS(Status))
    {
        W32kDestroyPdev(Pdev);
        return Status;
    }

    Status = IoGetDeviceObjectPointer(&Pdev->DeviceName, FILE_READ_DATA | FILE_WRITE_DATA, &Pdev->DeviceFile,
                                      &Pdev->Device);
    if (!NT_SUCCESS(Status))
    {
        DPRINT1("win32kbase: %wZ cannot be opened: 0x%08lx\n", &Pdev->DeviceName, Status);
        Pdev->DeviceFile = NULL;
        W32kDestroyPdev(Pdev);
        return Status;
    }

    Pdev->Lock = EngCreateSemaphore();
    Pdev->Driver = W32kLoadDisplayDriver(&DriverName);
    if (Pdev->Lock == NULL || Pdev->Driver == NULL)
    {
        W32kDestroyPdev(Pdev);
        return STATUS_DRIVER_UNABLE_TO_LOAD;
    }
    *Result = Pdev;
    return STATUS_SUCCESS;
}

/* A display that is not on the desktop, for the time its modes or monitors are read */
PW32K_PDEV
W32kOpenDetachedPdev(
    _In_ ULONG DeviceNumber)
{
    PW32K_PDEV Pdev;

    PAGED_CODE();
    return NT_SUCCESS(W32kOpenPdev(DeviceNumber, &Pdev)) ? Pdev : NULL;
}

VOID
W32kCloseDetachedPdev(
    _In_ PW32K_PDEV Pdev)
{
    PAGED_CODE();
    ASSERT(!Pdev->Enabled);
    ASSERT(Pdev->DriverPdev == NULL);
    ASSERT(Pdev->Link.Flink == NULL);
    W32kDestroyPdev(Pdev);
}

/* The callouts of the graphics kernel come in the session of the process that registers, so that is csrss and not a program that ends */
static
VOID
W32kRegisterDisplayCallout(
    _In_ PW32K_PDEV Pdev)
{
    VIDEO_WIN32K_CALLBACKS Callbacks;
    PEPROCESS Process = W32kSession.CsrProcess;
    KAPC_STATE ApcState;
    BOOLEAN Attach = Process != NULL && Process != PsGetCurrentProcess();
    DWORD Returned;

    PAGED_CODE();

    RtlZeroMemory(&Callbacks, sizeof(Callbacks));
    Callbacks.PhysDisp = UlongToPtr(Pdev->DeviceNumber + 1);
    Callbacks.Callout = W32kDisplayCallout;
    if (Attach)
        KeStackAttachProcess((PKPROCESS)Process, &ApcState);
    if (EngDeviceIoControl((HANDLE)Pdev->Device, IOCTL_VIDEO_INIT_WIN32K_CALLBACKS, &Callbacks, sizeof(Callbacks),
                           &Callbacks, sizeof(Callbacks), &Returned) != ERROR_SUCCESS)
    {
        DPRINT1("win32kbase: %wZ does not tell of its monitors\n", &Pdev->DeviceName);
    }
    if (Attach)
        KeUnstackDetachProcess(&ApcState);
}

NTSTATUS
W32kDisplayName(
    _In_ PW32K_PDEV Pdev,
    _Out_writes_(CCHDEVICENAME) PWCHAR Name)
{
    PAGED_CODE();
    if (W32kIsStubDisplay(Pdev))
        return RtlStringCchCopyW(Name, CCHDEVICENAME, W32K_STUB_DISPLAY_NAME);
    return RtlStringCchPrintfW(Name, CCHDEVICENAME, L"\\\\.\\DISPLAY%lu", Pdev->DeviceNumber + 1);
}

/* The driver gives the PDEV of the mode in DevMode and its surface */
static
NTSTATUS
W32kEnablePdev(
    _Inout_ PW32K_PDEV Pdev)
{
    WCHAR DisplayName[CCHDEVICENAME];
    HSURF Patterns[HS_DDI_MAX];
    SURFOBJ *Primary;
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(!Pdev->Enabled);
    ASSERT(Pdev->DriverPdev == NULL);
    ASSERT(Pdev->Primary == NULL);
    ASSERT(Pdev->PrimarySurface == NULL);

    Status = W32kDisplayName(Pdev, DisplayName);
    ASSERT(NT_SUCCESS(Status));
    Pdev->DevMode.dmDriverExtra = 0;
    Pdev->DevMode.dmSize = sizeof(DEVMODEW);
    Pdev->DevMode.dmSpecVersion = DM_SPECVERSION;
    Pdev->DevMode.dmFields |= DM_LOGPIXELS;
    Pdev->DevMode.dmLogPixels = (WORD)W32kGetSystemDpi();
    RtlZeroMemory(Patterns, sizeof(Patterns));
    Pdev->DriverPdev = ((PFN_DrvEnablePDEV)W32K_PDEV_FUNCTION(Pdev, INDEX_DrvEnablePDEV))(
        &Pdev->DevMode, NULL, HS_DDI_MAX, Patterns, sizeof(GDIINFO), (PULONG)&Pdev->GdiInfo, sizeof(DEVINFO),
        &Pdev->DevInfo, (HDEV)Pdev, DisplayName, (HANDLE)Pdev->Device);
    if (Pdev->DriverPdev == NULL)
    {
        DPRINT1("win32kbase: the display driver refused %ls\n", DisplayName);
        return STATUS_UNSUCCESSFUL;
    }

    ((PFN_DrvCompletePDEV)W32K_PDEV_FUNCTION(Pdev, INDEX_DrvCompletePDEV))(Pdev->DriverPdev, (HDEV)Pdev);

    Pdev->Primary = ((PFN_DrvEnableSurface)W32K_PDEV_FUNCTION(Pdev, INDEX_DrvEnableSurface))(Pdev->DriverPdev);
    if (Pdev->Primary == NULL)
    {
        DPRINT1("win32kbase: the display driver gave no primary surface for %ls\n", DisplayName);
        return STATUS_UNSUCCESSFUL;
    }
    Primary = EngLockSurface(Pdev->Primary);
    if (Primary == NULL)
        return STATUS_INVALID_HANDLE;
    W32K_SURFACE_OF(Primary)->Display = TRUE;
    Pdev->PrimarySurface = W32K_SURFACE_OF(Primary);
    if (Pdev->PrimarySurface->Pdev != Pdev)
    {
        DPRINT1("win32kbase: the primary surface of %ls is not associated with its device\n", DisplayName);
        return STATUS_UNSUCCESSFUL;
    }

    Pdev->Palette = Pdev->DevInfo.hpalDefault;
    Pdev->Enabled = TRUE;
    return STATUS_SUCCESS;
}

/* Without a mode the display takes the one stored for it, else the one its driver starts with */
static
NTSTATUS
W32kCreatePdev(
    _In_ ULONG DeviceNumber,
    _In_ BOOLEAN Join,
    _In_opt_ const DEVMODEW *Mode,
    _Out_ PW32K_PDEV *Result)
{
    PW32K_PDEV Pdev;
    NTSTATUS Status;

    PAGED_CODE();
    *Result = NULL;

    Status = W32kOpenPdev(DeviceNumber, &Pdev);
    if (!NT_SUCCESS(Status))
        return Status;

    /* Reserve the source before enabling it. Closing the device releases the reservation. */
    if (!W32kUseDisplayDevice(DeviceNumber, &Pdev->Watched))
    {
        W32kDestroyPdev(Pdev);
        return STATUS_DEVICE_NOT_CONNECTED;
    }
    if (Join)
    {
        /* The new mode set below covers the change that switching the source on announces */
        if (!W32kSetSourceOnDesktop(Pdev, TRUE))
        {
            W32kSetSourceOnDesktop(Pdev, FALSE);
            W32kDestroyPdev(Pdev);
            return STATUS_UNSUCCESSFUL;
        }
        W32kForgetDisplayChange(DeviceNumber);
        if (Mode != NULL)
            RtlCopyMemory(&Pdev->DevMode, Mode, min(Mode->dmSize, sizeof(Pdev->DevMode)));
        if ((Mode == NULL || !W32kMatchDisplayMode(Pdev, &Pdev->DevMode)) && !W32kStoredDisplayMode(Pdev, &Pdev->DevMode))
            RtlZeroMemory(&Pdev->DevMode, sizeof(Pdev->DevMode));
    }
    /* TODO: the mode stored for a display that starts with the session; the driver's default is taken */
    Status = W32kEnablePdev(Pdev);
    if (!NT_SUCCESS(Status))
    {
        W32kStopPdev(Pdev);
        if (Join)
            W32kSetSourceOnDesktop(Pdev, FALSE);
        W32kDestroyPdev(Pdev);
        return Status;
    }
    Pdev->HadMonitor = W32kSourceHasMonitor(Pdev);
    W32kRegisterDisplayCallout(Pdev);
    *Result = Pdev;
    return STATUS_SUCCESS;
}

/* The display of a session that does not own the console is a bitmap that no monitor shows */
static
NTSTATUS
W32kStartStubDisplay(VOID)
{
    UNICODE_STRING DriverName = RTL_CONSTANT_STRING(W32K_STUB_DISPLAY_DRIVER);
    PW32K_PDEV Pdev;
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(!W32kSessionOwnsConsole());
    ASSERT(W32kPrimaryPdev == NULL);

    Pdev = ExAllocatePoolZero(PagedPool, sizeof(W32K_PDEV), W32K_TAG_PDEV);
    if (Pdev == NULL)
        return STATUS_NO_MEMORY;
    Pdev->References = 1;
    ASSERT(W32kIsStubDisplay(Pdev));
    Pdev->Lock = EngCreateSemaphore();
    Pdev->Driver = W32kLoadDisplayDriver(&DriverName);
    Status = Pdev->Lock != NULL && Pdev->Driver != NULL ? W32kEnablePdev(Pdev) : STATUS_NO_MEMORY;
    if (!NT_SUCCESS(Status))
    {
        W32kDestroyPdev(Pdev);
        return Status;
    }
    InsertTailList(&W32kPdevs, &Pdev->Link);
    WritePointerRelease((PVOID volatile *)&W32kPrimaryPdev, Pdev);
    return STATUS_SUCCESS;
}

NTSTATUS
W32kJoinPdev(
    _In_ ULONG Number,
    _In_opt_ const DEVMODEW *Mode,
    _Out_ PW32K_PDEV *Pdev)
{
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(W32kIsTopologyLocked());

    Status = W32kCreatePdev(Number, TRUE, Mode, Pdev);
    if (NT_SUCCESS(Status))
        InsertTailList(&W32kPdevs, &(*Pdev)->Link);
    return Status;
}

/* The display leaves the desktop: its output goes off and its device is closed, so that it can be removed */
VOID
W32kLeavePdev(
    _Inout_ PW32K_PDEV Pdev)
{
    PFN_DrvMovePointer MovePointer = (PFN_DrvMovePointer)W32K_PDEV_FUNCTION(Pdev, INDEX_DrvMovePointer);

    PAGED_CODE();
    ASSERT(W32kIsTopologyLocked());
    ASSERT(!W32kIsUserLocked());
    ASSERT(Pdev->Enabled);
    ASSERT(Pdev != W32kPrimaryPdev);

    RemoveEntryList(&Pdev->Link);
    Pdev->Link.Flink = Pdev->Link.Blink = NULL;
    EngAcquireSemaphore(W32kModeChangeLock);
    EngAcquireSemaphore(Pdev->Lock);
    if (MovePointer != NULL && Pdev->PrimarySurface != NULL)
        MovePointer(&Pdev->PrimarySurface->SurfObj, -1, -1, NULL);
    W32kStopPdev(Pdev);
    ASSERT(Pdev->Pointer.Users == 0);
    Pdev->Pointer.Visible = FALSE;
    Pdev->Pointer.Placed = FALSE;
    RtlZeroMemory(&Pdev->Pointer.Unsent, sizeof(Pdev->Pointer.Unsent));
    Pdev->Enabled = FALSE;
    Pdev->ModeGeneration++;
    EngReleaseSemaphore(Pdev->Lock);
    EngReleaseSemaphore(W32kModeChangeLock);
    if (!W32kSetSourceOnDesktop(Pdev, FALSE))
        DPRINT1("win32kbase: the output of %wZ stays on\n", &Pdev->DeviceName);
    W32kCloseDisplayDevice(Pdev);
    W32kDereferencePdev(Pdev);
}

VOID
W32kSetPrimaryPdevLocked(
    _In_ PW32K_PDEV Pdev)
{
    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Pdev->Enabled);

    EngAcquireSemaphore(W32kModeChangeLock);
    WritePointerRelease((PVOID volatile *)&W32kPrimaryPdev, Pdev);
    EngReleaseSemaphore(W32kModeChangeLock);
}

/* Undoes a new mode the driver enabled, the old mode's PDEV going back to the HDEV */
static
VOID
W32kEngDiscardMode(
    _Inout_ PW32K_PDEV Pdev,
    _In_ DHPDEV OldDriverPdev,
    _In_ DHPDEV NewDriverPdev,
    _In_opt_ SURFOBJ *NewSurface)
{
    PFN_DrvAssertMode AssertMode = (PFN_DrvAssertMode)W32K_PDEV_FUNCTION(Pdev, INDEX_DrvAssertMode);

    PAGED_CODE();
    ASSERT(NewDriverPdev != NULL);
    ASSERT(NewDriverPdev != OldDriverPdev);

    if (NewSurface != NULL)
    {
        EngUnlockSurface(NewSurface);
        ((PFN_DrvDisableSurface)W32K_PDEV_FUNCTION(Pdev, INDEX_DrvDisableSurface))(NewDriverPdev);
    }
    Pdev->DriverPdev = OldDriverPdev;
    ((PFN_DrvDisablePDEV)W32K_PDEV_FUNCTION(Pdev, INDEX_DrvDisablePDEV))(NewDriverPdev);
    /* FIXME: an old mode the driver does not take back leaves the display as the driver has it */
    if (AssertMode != NULL && !AssertMode(OldDriverPdev, TRUE))
        DPRINT1("win32kbase: %wZ did not take its mode back\n", &Pdev->DeviceName);
}

/*
 * The dynamic mode change of the display driver interface: the old mode is
 * asserted off, the driver enables a PDEV and a primary for the new mode under
 * the same HDEV, and the old ones are disabled once the new ones stand.
 */
LONG
W32kEngChangePdevMode(
    _Inout_ PW32K_PDEV Pdev,
    _In_ const DEVMODEW *Mode)
{
    PFN_DrvAssertMode AssertMode = (PFN_DrvAssertMode)W32K_PDEV_FUNCTION(Pdev, INDEX_DrvAssertMode);
    PFN_DrvResetPDEV ResetPdev = (PFN_DrvResetPDEV)W32K_PDEV_FUNCTION(Pdev, INDEX_DrvResetPDEV);
    PFN_DrvMovePointer MovePointer = (PFN_DrvMovePointer)W32K_PDEV_FUNCTION(Pdev, INDEX_DrvMovePointer);
    HSURF Patterns[HS_DDI_MAX];
    WCHAR DisplayName[32];
    DHPDEV OldDriverPdev;
    DHPDEV NewDriverPdev;
    HSURF NewPrimary;
    SURFOBJ *NewSurface = NULL;
    PW32K_SURFACE OldSurface;
    GDIINFO GdiInfo;
    DEVINFO DevInfo;
    DEVMODEW DevMode;
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(Pdev->Enabled);
    ASSERT(Pdev->DriverPdev != NULL);
    ASSERT(Mode->dmSize >= FIELD_OFFSET(DEVMODEW, dmICMMethod));

    Status = RtlStringCbPrintfW(DisplayName, sizeof(DisplayName), L"\\\\.\\DISPLAY%lu", Pdev->DeviceNumber + 1);
    ASSERT(NT_SUCCESS(Status));
    RtlZeroMemory(&DevMode, sizeof(DevMode));
    RtlCopyMemory(&DevMode, Mode, min(Mode->dmSize, sizeof(DevMode)));
    DevMode.dmSize = sizeof(DevMode);
    DevMode.dmSpecVersion = DM_SPECVERSION;
    DevMode.dmDriverExtra = 0;
    DevMode.dmFields |= DM_LOGPIXELS;
    DevMode.dmLogPixels = (WORD)W32kGetSystemDpi();
    RtlZeroMemory(&GdiInfo, sizeof(GdiInfo));
    RtlZeroMemory(&DevInfo, sizeof(DevInfo));
    RtlZeroMemory(Patterns, sizeof(Patterns));

    EngAcquireSemaphore(W32kModeChangeLock);
    EngAcquireSemaphore(Pdev->Lock);
    OldDriverPdev = Pdev->DriverPdev;
    if (MovePointer != NULL && Pdev->PrimarySurface != NULL)
        MovePointer(&Pdev->PrimarySurface->SurfObj, -1, -1, NULL);
    if (AssertMode != NULL && !AssertMode(OldDriverPdev, FALSE))
    {
        EngReleaseSemaphore(Pdev->Lock);
        EngReleaseSemaphore(W32kModeChangeLock);
        return DISP_CHANGE_FAILED;
    }

    NewDriverPdev = ((PFN_DrvEnablePDEV)W32K_PDEV_FUNCTION(Pdev, INDEX_DrvEnablePDEV))(
        &DevMode, NULL, HS_DDI_MAX, Patterns, sizeof(GDIINFO), (PULONG)&GdiInfo, sizeof(DEVINFO), &DevInfo,
        (HDEV)Pdev, DisplayName, (HANDLE)Pdev->Device);
    if (NewDriverPdev == NULL)
    {
        if (AssertMode != NULL && !AssertMode(OldDriverPdev, TRUE))
            DPRINT1("win32kbase: %wZ did not take its mode back\n", &Pdev->DeviceName);
        EngReleaseSemaphore(Pdev->Lock);
        EngReleaseSemaphore(W32kModeChangeLock);
        return DISP_CHANGE_FAILED;
    }
    ((PFN_DrvCompletePDEV)W32K_PDEV_FUNCTION(Pdev, INDEX_DrvCompletePDEV))(NewDriverPdev, (HDEV)Pdev);

    /* EngAssociateSurface gives the new primary the driver PDEV the HDEV holds */
    Pdev->DriverPdev = NewDriverPdev;
    NewPrimary = ((PFN_DrvEnableSurface)W32K_PDEV_FUNCTION(Pdev, INDEX_DrvEnableSurface))(NewDriverPdev);
    if (NewPrimary != NULL)
        NewSurface = EngLockSurface(NewPrimary);
    if (NewPrimary == NULL || NewSurface == NULL || W32K_SURFACE_OF(NewSurface)->Pdev != Pdev ||
        (ResetPdev != NULL && !ResetPdev(OldDriverPdev, NewDriverPdev)))
    {
        if (NewPrimary != NULL && NewSurface == NULL)
            ((PFN_DrvDisableSurface)W32K_PDEV_FUNCTION(Pdev, INDEX_DrvDisableSurface))(NewDriverPdev);
        W32kEngDiscardMode(Pdev, OldDriverPdev, NewDriverPdev, NewSurface);
        EngReleaseSemaphore(Pdev->Lock);
        EngReleaseSemaphore(W32kModeChangeLock);
        return DISP_CHANGE_FAILED;
    }

    OldSurface = Pdev->PrimarySurface;
    ASSERT(OldSurface != NULL);
    Pdev->Primary = NewPrimary;
    W32K_SURFACE_OF(NewSurface)->Display = TRUE;
    Pdev->PrimarySurface = W32K_SURFACE_OF(NewSurface);
    Pdev->GdiInfo = GdiInfo;
    Pdev->DevInfo = DevInfo;
    Pdev->DevMode = DevMode;
    Pdev->Palette = DevInfo.hpalDefault;
    ASSERT(Pdev->Pointer.Users == 0);
    Pdev->Pointer.Visible = FALSE;
    Pdev->Pointer.Placed = FALSE;
    RtlZeroMemory(&Pdev->Pointer.Saved, sizeof(Pdev->Pointer.Saved));
    RtlZeroMemory(&Pdev->Pointer.Unsent, sizeof(Pdev->Pointer.Unsent));
    Pdev->ModeGeneration++;
    EngUnlockSurface(&OldSurface->SurfObj);
    ((PFN_DrvDisableSurface)W32K_PDEV_FUNCTION(Pdev, INDEX_DrvDisableSurface))(OldDriverPdev);
    ((PFN_DrvDisablePDEV)W32K_PDEV_FUNCTION(Pdev, INDEX_DrvDisablePDEV))(OldDriverPdev);
    EngReleaseSemaphore(Pdev->Lock);
    EngReleaseSemaphore(W32kModeChangeLock);
    return DISP_CHANGE_SUCCESSFUL;
}

BOOL
NTAPI
W32kEngSurfaceBitBlt(
    _Inout_ SURFOBJ *Target,
    _In_opt_ SURFOBJ *Source,
    _In_opt_ SURFOBJ *Mask,
    _In_opt_ CLIPOBJ *Clip,
    _In_opt_ XLATEOBJ *Xlate,
    _In_ RECTL *TargetRect,
    _In_opt_ POINTL *SourcePoint,
    _In_opt_ POINTL *MaskPoint,
    _In_opt_ BRUSHOBJ *Brush,
    _In_opt_ POINTL *BrushOrigin,
    _In_ ROP4 Rop4)
{
    PW32K_PDEV Pdev = W32kEngBlitDevice(Target, Source, HOOK_BITBLT);
    PFN_DrvBitBlt DrvBitBlt;
    BOOL Result;

    PAGED_CODE();

    if (Pdev != NULL && (DrvBitBlt = (PFN_DrvBitBlt)W32K_PDEV_FUNCTION(Pdev, INDEX_DrvBitBlt)) != NULL)
    {
        EngAcquireSemaphore(Pdev->Lock);
        Result = DrvBitBlt(Target, Source, Mask, Clip, Xlate, TargetRect, SourcePoint, MaskPoint, Brush, BrushOrigin,
                           Rop4);
        EngReleaseSemaphore(Pdev->Lock);
        return Result;
    }
    return EngBitBlt(Target, Source, Mask, Clip, Xlate, TargetRect, SourcePoint, MaskPoint, Brush, BrushOrigin, Rop4);
}

PEPROCESS
NTAPI
W32kWddmHandOverDisplayProcess(VOID)
{
    return W32kSession.CsrProcess;
}

PW32K_PDEV
NTAPI
W32kGetPrimaryPdev(VOID)
{
    return ReadPointerAcquire((PVOID volatile *)&W32kPrimaryPdev);
}

VOID
NTAPI
W32kEngFlushSurface(
    _In_ SURFOBJ *Surface,
    _In_opt_ RECTL *Bounds)
{
    PW32K_SURFACE Engine = W32K_SURFACE_OF(Surface);
    PW32K_PDEV Pdev = Engine->Pdev;
    PFN_DrvSynchronizeSurface Synchronize;

    PAGED_CODE();

    if (Pdev == NULL || !(Engine->Hooks & HOOK_SYNCHRONIZE) || !(Pdev->DevInfo.flGraphicsCaps2 & GCAPS2_SYNCFLUSH))
        return;
    Synchronize = (PFN_DrvSynchronizeSurface)W32K_PDEV_FUNCTION(Pdev, INDEX_DrvSynchronizeSurface);
    if (Synchronize == NULL)
        return;

    /* TODO: the periodic DSS_TIMER_EVENT that GCAPS2_SYNCTIMER asks for */
    EngAcquireSemaphore(Pdev->Lock);
    Synchronize(Surface, Bounds, DSS_FLUSH_EVENT);
    EngReleaseSemaphore(Pdev->Lock);
}

ULONG
W32kQueryDisplayPdevs(
    _Out_writes_to_(Count, return) PW32K_PDEV *Pdevs,
    _In_ ULONG Count)
{
    PW32K_PDEV Primary = W32kGetPrimaryPdev();
    PLIST_ENTRY Entry;
    ULONG Found = 0;

    PAGED_CODE();

    if (Primary != NULL && Count != 0)
        Pdevs[Found++] = Primary;
    for (Entry = W32kPdevs.Flink; Entry != &W32kPdevs && Found < Count; Entry = Entry->Flink)
    {
        PW32K_PDEV Pdev = CONTAINING_RECORD(Entry, W32K_PDEV, Link);

        if (Pdev != Primary)
            Pdevs[Found++] = Pdev;
    }
    return Found;
}

/* Session 0 runs services: the displays and the input devices belong to the sessions people log on to */
BOOLEAN
W32kSessionHasDisplayDevices(VOID)
{
    return W32kSession.SessionId != 0;
}

BOOLEAN
NTAPI
W32kSessionOwnsConsole(VOID)
{
    ULONG ConsoleId = RtlGetActiveConsoleId();

    return W32kSessionHasDisplayDevices() && (ConsoleId == 0 || ConsoleId == W32kSession.SessionId);
}

static
NTSTATUS
W32kOpenDeviceMap(
    _Out_ PHANDLE Key)
{
    UNICODE_STRING KeyName = RTL_CONSTANT_STRING(L"\\Registry\\Machine\\HARDWARE\\DEVICEMAP\\VIDEO");
    OBJECT_ATTRIBUTES Attributes;

    PAGED_CODE();
    InitializeObjectAttributes(&Attributes, &KeyName, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, NULL, NULL);
    return ZwOpenKey(Key, KEY_READ, &Attributes);
}

static
ULONG
W32kReadLastDisplayNumber(
    _In_ HANDLE Key)
{
    union
    {
        KEY_VALUE_PARTIAL_INFORMATION Value;
        UCHAR Buffer[sizeof(KEY_VALUE_PARTIAL_INFORMATION) + sizeof(ULONG)];
    } Data;

    PAGED_CODE();
    if (!NT_SUCCESS(W32kReadDeviceMapValue(Key, L"MaxObjectNumber", &Data.Value, sizeof(Data))) ||
        Data.Value.Type != REG_DWORD || Data.Value.DataLength != sizeof(ULONG))
    {
        return 0;
    }
    return *(PULONG)Data.Value.Data;
}

ULONG
W32kLastDisplayNumber(VOID)
{
    ULONG Number;
    HANDLE Key;

    PAGED_CODE();
    if (!NT_SUCCESS(W32kOpenDeviceMap(&Key)))
        return 0;
    Number = W32kReadLastDisplayNumber(Key);
    ZwClose(Key);
    return Number;
}

NTSTATUS
W32kStartDisplayDevices(VOID)
{
    union
    {
        KEY_VALUE_PARTIAL_INFORMATION Value;
        UCHAR Buffer[sizeof(KEY_VALUE_PARTIAL_INFORMATION) + 512];
    } Data;
    WCHAR ValueName[32];
    ULONG MaxObject, Number;
    PW32K_PDEV Pdev;
    HANDLE Key;
    NTSTATUS Status;

    PAGED_CODE();

    if (!W32kSessionHasDisplayDevices())
        return W32kStartStubDisplay();

    W32kStartWatchingDisplays();
    Status = W32kOpenDeviceMap(&Key);
    if (!NT_SUCCESS(Status))
    {
        DPRINT1("win32kbase: no display devices: 0x%08lx\n", Status);
        return Status;
    }

    MaxObject = min(W32kReadLastDisplayNumber(Key), W32K_MAX_DISPLAY_DEVICES - 1);

    for (Number = 0; Number <= MaxObject; Number++)
    {
        Status = RtlStringCbPrintfW(ValueName, sizeof(ValueName), L"\\Device\\Video%lu", Number);
        ASSERT(NT_SUCCESS(Status));
        Status = W32kReadDeviceMapValue(Key, ValueName, &Data.Value, sizeof(Data));
        if (!NT_SUCCESS(Status) || Data.Value.Type != REG_SZ)
            continue;

        Status = W32kCreatePdev(Number, FALSE, NULL, &Pdev);
        if (!NT_SUCCESS(Status))
            continue;

        InsertTailList(&W32kPdevs, &Pdev->Link);
        if (W32kPrimaryPdev == NULL)
        {
            WritePointerRelease((PVOID volatile *)&W32kPrimaryPdev, Pdev);
            if (W32kSessionOwnsConsole())
                RtlSetActiveConsoleId(W32kSession.SessionId);
        }
        DPRINT1("win32kbase: %wZ enabled at %ldx%ld, %lu bits per pixel\n", &Pdev->DeviceName,
                Pdev->PrimarySurface->SurfObj.sizlBitmap.cx, Pdev->PrimarySurface->SurfObj.sizlBitmap.cy,
                Pdev->GdiInfo.cBitsPixel * Pdev->GdiInfo.cPlanes);
        if (!W32kSessionOwnsConsole())
            break;
    }
    ZwClose(Key);

    return W32kPrimaryPdev != NULL ? STATUS_SUCCESS : STATUS_DEVICE_DOES_NOT_EXIST;
}

DHPDEV
APIENTRY
NtGdiGetDhpdev(
    _In_ HDEV Device)
{
    PAGED_CODE();

    /* TODO: the DHPDEV of a user-mode printer driver's PDEV; a display PDEV never gives its driver pointer to user mode */
    UNREFERENCED_PARAMETER(Device);
    return NULL;
}
