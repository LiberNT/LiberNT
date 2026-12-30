/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     A boot driver marked to run on one processor only stops a multiprocessor system before it starts
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "ntos/io/iomgr/drvinit.c"
#include "ntos/mm/nt/ntimgload.c"
#include <hostrt.h>
#include <setjmp.h>

PLOADER_PARAMETER_BLOCK IopLoaderBlock;
static LOADER_PARAMETER_BLOCK LoaderBlock;
static IMAGE_NT_HEADERS Image;
static KLDR_DATA_TABLE_ENTRY Module;
static BOOT_DRIVER_LIST_ENTRY Driver;
static ULONG Started, BootDllInitializations, BugCheckCode;
static ULONG_PTR BugCheckParameter;
static sigjmp_buf Stopped;

NTSTATUS NTAPI MmCallBootDllInitialize(PLIST_ENTRY ListHead)
{
    HOST_CHECK(ListHead == &LoaderBlock.BootDriverListHead);
    BootDllInitializations++;
    return STATUS_SUCCESS;
}

/* The driver's service key opens; the service group order is not in this registry */
NTSTATUS NTAPI ZwOpenKey(PHANDLE KeyHandle, ACCESS_MASK DesiredAccess, POBJECT_ATTRIBUTES ObjectAttributes)
{
    (void)DesiredAccess;
    if (ObjectAttributes->ObjectName != &Driver.RegistryPath)
        return STATUS_OBJECT_NAME_NOT_FOUND;
    *KeyHandle = (HANDLE)1;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ZwClose(HANDLE Handle) { (void)Handle; return STATUS_SUCCESS; }
VOID IopBootLog(PUNICODE_STRING DriverName, BOOLEAN Success) { (void)DriverName; (void)Success; }
NTSTATUS IopInitializePlugPlayServices(VOID) { return STATUS_SUCCESS; }
VOID IopReinitializeBootDrivers(VOID) { }

PIMAGE_NT_HEADERS NTAPI RtlImageNtHeader(PVOID BaseAddress)
{
    HOST_CHECK(BaseAddress == &Image);
    return &Image;
}

/* The first thing a driver start asks for: reaching it is the driver starting, and the start goes no further */
NTSTATUS IopGetDriverNames(HANDLE ServiceHandle, PUNICODE_STRING DriverName, PUNICODE_STRING ServiceName)
{
    (void)DriverName; (void)ServiceName;
    HOST_CHECK(ServiceHandle == (HANDLE)1);
    Started++;
    return STATUS_UNSUCCESSFUL;
}

VOID NTAPI KeBugCheckEx(ULONG BugCheckCodeValue, ULONG_PTR P1, ULONG_PTR P2, ULONG_PTR P3, ULONG_PTR P4)
{
    HOST_CHECK(P2 == 0 && P3 == 0 && P4 == 0);
    BugCheckCode = BugCheckCodeValue;
    BugCheckParameter = P1;
    siglongjmp(Stopped, 1);
}

static VOID BootImage(CCHAR Processors, USHORT Characteristics, ULONG EntryPoint)
{
    KeNumberProcessors = Processors;
    Image.FileHeader.Characteristics = Characteristics;
    Image.OptionalHeader.AddressOfEntryPoint = EntryPoint;
    Module.DllBase = &Image;
    Driver.LdrEntry = &Module;
    InitializeListHead(&LoaderBlock.BootDriverListHead);
    InsertTailList(&LoaderBlock.BootDriverListHead, &Driver.Link);
    IopLoaderBlock = &LoaderBlock;
    BootDllInitializations = Started = BugCheckCode = 0;
    BugCheckParameter = 0;
    if (!sigsetjmp(Stopped, 0))
        IopInitializeBootDrivers();
}

int main(void)
{
    /* one processor */
    BootImage(1, IMAGE_FILE_UP_SYSTEM_ONLY, 0x1000);
    HOST_CHECK(BootDllInitializations == 1 && BugCheckCode == 0 && Started == 1);

    /* two processors, ordinary driver */
    BootImage(2, 0, 0x1000);
    HOST_CHECK(BootDllInitializations == 1 && BugCheckCode == 0 && Started == 1);

    /* two processors, uniprocessor-only driver */
    BootImage(2, IMAGE_FILE_UP_SYSTEM_ONLY, 0x1000);
    HOST_CHECK_MSG(BugCheckCode == UP_DRIVER_ON_MP_SYSTEM, "stop code %#x", BugCheckCode);
    HOST_CHECK(BugCheckParameter == (ULONG_PTR)Module.DllBase);
    HOST_CHECK_MSG(Started == 0, "the uniprocessor-only driver started before the stop");

    /* a boot DLL has no entry point and is not started */
    BootImage(2, 0, 0);
    HOST_CHECK(BootDllInitializations == 1 && BugCheckCode == 0 && Started == 0);
    return HOST_CHECK_DONE();
}
