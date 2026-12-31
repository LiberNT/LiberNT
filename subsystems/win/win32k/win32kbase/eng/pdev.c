/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     The session's display devices and their physical devices (PDEVs)
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "engp.h"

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
    PAGED_CODE();
    InitializeListHead(&W32kPdevs);
    W32kModeChangeLock = EngCreateSemaphore();
    if (W32kModeChangeLock == NULL)
        return STATUS_NO_MEMORY;
    W32kEngInitializeSurfaces();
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

static
VOID
W32kDestroyPdev(
    _In_ PW32K_PDEV Pdev)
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
    if (Pdev->Driver != NULL)
        W32kReleaseDisplayDriver(Pdev->Driver);
    if (Pdev->DeviceFile != NULL)
        ObDereferenceObject(Pdev->DeviceFile);
    if (Pdev->Lock != NULL)
        EngDeleteSemaphore(Pdev->Lock);
    ExFreePoolWithTag(Pdev, W32K_TAG_PDEV);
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

static
NTSTATUS
W32kCreatePdev(
    _In_ ULONG DeviceNumber,
    _Out_ PW32K_PDEV *Result)
{
    HSURF Patterns[HS_DDI_MAX];
    WCHAR DisplayName[32];
    PW32K_PDEV Pdev;
    NTSTATUS Status;

    PAGED_CODE();
    *Result = NULL;

    Status = W32kOpenPdev(DeviceNumber, &Pdev);
    if (!NT_SUCCESS(Status))
        return Status;

    Status = RtlStringCbPrintfW(DisplayName, sizeof(DisplayName), L"\\\\.\\DISPLAY%lu", DeviceNumber + 1);
    ASSERT(NT_SUCCESS(Status));

    /* TODO: the mode the display configuration database holds for the monitor; the driver's default is taken */
    Pdev->DevMode.dmSize = sizeof(DEVMODEW);
    Pdev->DevMode.dmSpecVersion = DM_SPECVERSION;
    Pdev->DevMode.dmFields = DM_LOGPIXELS;
    Pdev->DevMode.dmLogPixels = (WORD)W32kGetSystemDpi();
    RtlZeroMemory(Patterns, sizeof(Patterns));
    Pdev->DriverPdev = ((PFN_DrvEnablePDEV)W32K_PDEV_FUNCTION(Pdev, INDEX_DrvEnablePDEV))(
        &Pdev->DevMode, NULL, HS_DDI_MAX, Patterns, sizeof(GDIINFO), (PULONG)&Pdev->GdiInfo, sizeof(DEVINFO),
        &Pdev->DevInfo, (HDEV)Pdev, DisplayName, (HANDLE)Pdev->Device);
    if (Pdev->DriverPdev == NULL)
    {
        DPRINT1("win32kbase: the display driver refused %wZ\n", &Pdev->DeviceName);
        W32kDestroyPdev(Pdev);
        return STATUS_UNSUCCESSFUL;
    }

    ((PFN_DrvCompletePDEV)W32K_PDEV_FUNCTION(Pdev, INDEX_DrvCompletePDEV))(Pdev->DriverPdev, (HDEV)Pdev);

    Pdev->Primary = ((PFN_DrvEnableSurface)W32K_PDEV_FUNCTION(Pdev, INDEX_DrvEnableSurface))(Pdev->DriverPdev);
    if (Pdev->Primary == NULL)
    {
        DPRINT1("win32kbase: the display driver gave no primary surface for %wZ\n", &Pdev->DeviceName);
        W32kDestroyPdev(Pdev);
        return STATUS_UNSUCCESSFUL;
    }

    {
        SURFOBJ *Primary = EngLockSurface(Pdev->Primary);

        if (Primary == NULL)
        {
            W32kDestroyPdev(Pdev);
            return STATUS_INVALID_HANDLE;
        }
        Pdev->PrimarySurface = W32K_SURFACE_OF(Primary);
    }
    if (Pdev->PrimarySurface->Pdev != Pdev)
    {
        DPRINT1("win32kbase: the primary surface of %wZ is not associated with its device\n", &Pdev->DeviceName);
        W32kDestroyPdev(Pdev);
        return STATUS_UNSUCCESSFUL;
    }

    Pdev->Palette = Pdev->DevInfo.hpalDefault;
    Pdev->Enabled = TRUE;
    *Result = Pdev;
    return STATUS_SUCCESS;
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
    Pdev->PrimarySurface = W32K_SURFACE_OF(NewSurface);
    Pdev->GdiInfo = GdiInfo;
    Pdev->DevInfo = DevInfo;
    Pdev->DevMode = DevMode;
    Pdev->Palette = DevInfo.hpalDefault;
    Pdev->Pointer.Visible = FALSE;
    RtlZeroMemory(&Pdev->Pointer.Saved, sizeof(Pdev->Pointer.Saved));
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
NTAPI
W32kSessionOwnsConsole(VOID)
{
    /* FIXME: every other session counts as the console session until sessions can be connected to it */
    return W32kSession.SessionId != 0;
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

    if (!W32kSessionOwnsConsole())
    {
        /* TODO: the memory display (discdd.dll) of a session that does not own the console */
        return STATUS_SUCCESS;
    }

    W32kWatchDisplayDevices();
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

        Status = W32kCreatePdev(Number, &Pdev);
        if (!NT_SUCCESS(Status))
            continue;

        InsertTailList(&W32kPdevs, &Pdev->Link);
        if (W32kPrimaryPdev == NULL)
        {
            WritePointerRelease((PVOID volatile *)&W32kPrimaryPdev, Pdev);
            /* FIXME: the first session other than 0 takes the console; connecting sessions to it is not modeled */
            RtlSetActiveConsoleId(W32kSession.SessionId);
        }
        DPRINT1("win32kbase: %wZ enabled at %ldx%ld, %lu bits per pixel\n", &Pdev->DeviceName,
                Pdev->PrimarySurface->SurfObj.sizlBitmap.cx, Pdev->PrimarySurface->SurfObj.sizlBitmap.cy,
                Pdev->GdiInfo.cBitsPixel * Pdev->GdiInfo.cPlanes);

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
