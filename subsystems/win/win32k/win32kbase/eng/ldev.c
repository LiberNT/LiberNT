/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Loading of the GDI display drivers into the session
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "engp.h"

#define W32K_TAG_DRIVER 'dK3W'

static LIST_ENTRY W32kDrivers;
static ERESOURCE W32kDriverLock;

NTSTATUS
W32kInitializeDisplayDrivers(VOID)
{
    PAGED_CODE();
    InitializeListHead(&W32kDrivers);
    return ExInitializeResourceLite(&W32kDriverLock);
}

static
VOID
W32kAcquireDriverLock(VOID)
{
    BOOLEAN Acquired;

    PAGED_CODE();
    KeEnterCriticalRegion();
    Acquired = ExAcquireResourceExclusiveLite(&W32kDriverLock, TRUE);
    ASSERT(Acquired);
}

static
VOID
W32kReleaseDriverLock(VOID)
{
    ASSERT(ExIsResourceAcquiredExclusiveLite(&W32kDriverLock));
    ExReleaseResourceLite(&W32kDriverLock);
    KeLeaveCriticalRegion();
}

static
VOID
W32kUnloadImage(
    _In_ PVOID SectionPointer)
{
    NTSTATUS Status;

    PAGED_CODE();
    Status = ZwSetSystemInformation(SystemUnloadGdiDriverInformation, &SectionPointer, sizeof(SectionPointer));
    if (!NT_SUCCESS(Status))
        DPRINT1("win32kbase: the display driver image did not unload: 0x%08lx\n", Status);
}

PW32K_DRIVER
W32kLoadDisplayDriver(
    _In_ PCUNICODE_STRING Name)
{
    SYSTEM_GDI_DRIVER_INFORMATION Information;
    PFN_DrvEnableDriver EnableDriver;
    DRVENABLEDATA Enable;
    PW32K_DRIVER Driver;
    PLIST_ENTRY Link;
    WCHAR PathBuffer[MAX_PATH];
    UNICODE_STRING Path;
    NTSTATUS Status;
    ULONG Index;

    PAGED_CODE();
    ASSERT(Name != NULL && Name->Length != 0);

    W32kAcquireDriverLock();
    for (Link = W32kDrivers.Flink; Link != &W32kDrivers; Link = Link->Flink)
    {
        Driver = CONTAINING_RECORD(Link, W32K_DRIVER, Link);
        if (RtlEqualUnicodeString(&Driver->Name, Name, TRUE))
        {
            Driver->References++;
            W32kReleaseDriverLock();
            return Driver;
        }
    }

    RtlInitEmptyUnicodeString(&Path, PathBuffer, sizeof(PathBuffer));
    Status = RtlUnicodeStringPrintf(&Path, L"\\SystemRoot\\System32\\%wZ.dll", Name);
    if (!NT_SUCCESS(Status))
    {
        W32kReleaseDriverLock();
        return NULL;
    }

    RtlZeroMemory(&Information, sizeof(Information));
    Information.DriverName = Path;
    Status = ZwSetSystemInformation(SystemLoadGdiDriverInformation, &Information, sizeof(Information));
    if (!NT_SUCCESS(Status))
    {
        DPRINT1("win32kbase: the display driver %wZ did not load: 0x%08lx\n", &Path, Status);
        W32kReleaseDriverLock();
        return NULL;
    }

    Driver = ExAllocatePoolZero(PagedPool, sizeof(W32K_DRIVER) + Name->Length, W32K_TAG_DRIVER);
    if (Driver == NULL)
    {
        W32kUnloadImage(Information.SectionPointer);
        W32kReleaseDriverLock();
        return NULL;
    }
    Driver->Name.Buffer = (PWCH)(Driver + 1);
    Driver->Name.MaximumLength = Name->Length;
    RtlCopyUnicodeString(&Driver->Name, Name);
    Driver->ImageBase = Information.ImageAddress;
    Driver->SectionPointer = Information.SectionPointer;
    Driver->References = 1;

    RtlZeroMemory(&Enable, sizeof(Enable));
    EnableDriver = (PFN_DrvEnableDriver)Information.EntryPoint;
    if (EnableDriver == NULL || !EnableDriver(DDI_DRIVER_VERSION_NT5_01_SP1, sizeof(Enable), &Enable) ||
        Enable.iDriverVersion < DDI_DRIVER_VERSION_NT5 || Enable.pdrvfn == NULL)
    {
        DPRINT1("win32kbase: the display driver %wZ refused to start\n", &Path);
        W32kUnloadImage(Information.SectionPointer);
        ExFreePoolWithTag(Driver, W32K_TAG_DRIVER);
        W32kReleaseDriverLock();
        return NULL;
    }

    Driver->Version = Enable.iDriverVersion;
    for (Index = 0; Index < Enable.c; Index++)
    {
        if (Enable.pdrvfn[Index].iFunc < INDEX_LAST)
            Driver->Functions[Enable.pdrvfn[Index].iFunc] = Enable.pdrvfn[Index].pfn;
    }

    if (Driver->Functions[INDEX_DrvEnablePDEV] == NULL || Driver->Functions[INDEX_DrvCompletePDEV] == NULL ||
        Driver->Functions[INDEX_DrvDisablePDEV] == NULL || Driver->Functions[INDEX_DrvEnableSurface] == NULL ||
        Driver->Functions[INDEX_DrvDisableSurface] == NULL)
    {
        DPRINT1("win32kbase: the display driver %wZ lacks a required function\n", &Path);
        W32kUnloadImage(Information.SectionPointer);
        ExFreePoolWithTag(Driver, W32K_TAG_DRIVER);
        W32kReleaseDriverLock();
        return NULL;
    }

    InsertTailList(&W32kDrivers, &Driver->Link);
    W32kReleaseDriverLock();
    return Driver;
}

VOID
W32kReleaseDisplayDriver(
    _In_ PW32K_DRIVER Driver)
{
    PFN_DrvDisableDriver DisableDriver;
    PVOID Section = NULL;

    PAGED_CODE();
    ASSERT(Driver != NULL);

    W32kAcquireDriverLock();
    ASSERT(Driver->References != 0);
    if (--Driver->References == 0)
    {
        RemoveEntryList(&Driver->Link);
        Section = Driver->SectionPointer;
    }
    W32kReleaseDriverLock();
    if (Section == NULL)
        return;

    DisableDriver = (PFN_DrvDisableDriver)Driver->Functions[INDEX_DrvDisableDriver];
    if (DisableDriver != NULL)
        DisableDriver();
    W32kUnloadImage(Section);
    ExFreePoolWithTag(Driver, W32K_TAG_DRIVER);
}
