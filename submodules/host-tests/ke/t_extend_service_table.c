/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Every session enters the one window manager image the first session loaded
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntos/ex/exsysset.c"
#include <hostrt.h>

const LUID SeLoadDriverPrivilege = { SE_LOAD_DRIVER_PRIVILEGE, 0 };

static UCHAR GlobalImage[0x1000];
static UCHAR SessionImage[0x1000];
static KLDR_DATA_TABLE_ENTRY Module;
static BOOLEAN ImageLoaded;
static ULONG LoadFlags, LoadCalls, UnloadCalls, CreateCalls, AddCalls, EntryCalls;
static PDRIVER_INITIALIZE CreatedWith;
static NTSTATUS CreateStatus;
static ULONG64 DriverObjects[2][0x40];

static NTSTATUS
NTAPI
WindowManagerEntry(PDRIVER_OBJECT DriverObject, PUNICODE_STRING RegistryPath)
{
    (void)DriverObject; (void)RegistryPath;
    EntryCalls++;
    return STATUS_SUCCESS;
}

BOOLEAN
NTAPI
SeSinglePrivilegeCheck(LUID PrivilegeValue, KPROCESSOR_MODE PreviousMode)
{
    (void)PrivilegeValue; (void)PreviousMode;
    return TRUE;
}

NTSTATUS
NTAPI
MmLoadSystemImage(PUNICODE_STRING FileName, PUNICODE_STRING NamePrefix, PUNICODE_STRING LoadedName, ULONG Flags,
                  PVOID *ModuleObject, PVOID *ImageBaseAddress)
{
    (void)FileName; (void)NamePrefix; (void)LoadedName;
    LoadCalls++;
    LoadFlags = Flags;
    if (!ImageLoaded)
    {
        /* An image loaded in session space lands at a session address */
        Module.DllBase = Flags != 0 ? SessionImage : GlobalImage;
        Module.EntryPoint = (PVOID)WindowManagerEntry;
        ImageLoaded = TRUE;
        *ModuleObject = &Module;
        *ImageBaseAddress = Module.DllBase;
        return STATUS_SUCCESS;
    }
    *ModuleObject = &Module;
    *ImageBaseAddress = Module.DllBase;
    return STATUS_IMAGE_ALREADY_LOADED;
}

NTSTATUS
NTAPI
MmUnloadSystemImage(PVOID ImageHandle)
{
    HOST_CHECK(ImageHandle == &Module);
    UnloadCalls++;
    ImageLoaded = FALSE;
    return STATUS_SUCCESS;
}

BOOLEAN
NTAPI
MmIsSessionAddress(PVOID Address)
{
    return Address == SessionImage;
}

NTSTATUS
NTAPI
IopCreateDriver(PUNICODE_STRING DriverName, PDRIVER_INITIALIZE InitializationFunction, PDRIVER_OBJECT *CreatedDriver)
{
    HOST_CHECK(DriverName == NULL);
    HOST_CHECK(KeGetCurrentThread()->PreviousMode == KernelMode);
    CreatedWith = InitializationFunction;
    if (!NT_SUCCESS(CreateStatus))
        return CreateStatus;
    *CreatedDriver = (PDRIVER_OBJECT)DriverObjects[CreateCalls % 2];
    CreateCalls++;
    return InitializationFunction(*CreatedDriver, NULL);
}

NTSTATUS
NTAPI
MmSessionAddDriver(PVOID DriverObject)
{
    HOST_CHECK(DriverObject != NULL);
    AddCalls++;
    return STATUS_SUCCESS;
}

static NTSTATUS
Extend(VOID)
{
    UNICODE_STRING Name = RTL_CONSTANT_STRING(L"\\SystemRoot\\System32\\win32k.sys");

    CreatedWith = NULL;
    return ExpExtendServiceTable(&Name, sizeof(Name));
}

int
main(void)
{
    NTSTATUS Status;

    /* The first session loads the image once, for the whole system */
    Status = Extend();
    HOST_CHECK_MSG(Status == STATUS_SUCCESS, "the first session: 0x%08X", Status);
    HOST_CHECK_MSG(LoadFlags == 0, "the window manager is loaded with flags %#x, not as a session image", LoadFlags);
    HOST_CHECK(CreatedWith == WindowManagerEntry);
    HOST_CHECK(EntryCalls == 1);
    HOST_CHECK(AddCalls == 1);

    /* The next session finds it loaded and enters the same image again */
    Status = Extend();
    HOST_CHECK_MSG(Status == STATUS_SUCCESS, "the second session: 0x%08X", Status);
    HOST_CHECK(LoadCalls == 2);
    HOST_CHECK_MSG(CreatedWith == WindowManagerEntry, "the second session enters the image's entry point");
    HOST_CHECK(EntryCalls == 2);
    HOST_CHECK(AddCalls == 2);
    HOST_CHECK(UnloadCalls == 0);

    /* A session whose entry fails leaves the image the other sessions run */
    CreateStatus = STATUS_INSUFFICIENT_RESOURCES;
    Status = Extend();
    HOST_CHECK_MSG(Status == STATUS_INSUFFICIENT_RESOURCES, "a failing entry: 0x%08X", Status);
    HOST_CHECK_MSG(UnloadCalls == 0, "a later session's failure unloads the shared image");
    HOST_CHECK(ImageLoaded);
    HOST_CHECK(AddCalls == 2);

    /* The session that loaded it and fails takes it out again */
    ImageLoaded = FALSE;
    Status = Extend();
    HOST_CHECK(Status == STATUS_INSUFFICIENT_RESOURCES);
    HOST_CHECK_MSG(UnloadCalls == 1, "the loading session's failure unloads %u times", UnloadCalls);
    HOST_CHECK(!ImageLoaded);
    return HOST_CHECK_DONE();
}
