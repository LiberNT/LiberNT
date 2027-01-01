/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     A device, driver or file object flag set while another one changes is kept
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntos/io/iomgr/ioshutdown.c"
#include "ntos/io/iomgr/devqueue.c"
#include "ntos/io/iomgr/ioextras.c"
#include <hostrt.h>
#include <sys/mman.h>

#define PAGE 0x1000
#define OBJECT_BYTES (4 * PAGE)
#define KEPT_FLAG 0x40000000
#define OTHER_FLAG 0x20000000

static PUCHAR Pages;
static volatile LONG *Word;
static ULONG Writes;

/* The object lies across two pages and only the one that ends with its flags is read-only: another processor changes a flag just before the store */
static BOOLEAN ChangeBeforeStore(PVOID Address)
{
    if (Address != (PVOID)Word || Writes != 0)
        return FALSE;
    if (mprotect(Pages, PAGE, PROT_READ | PROT_WRITE) != 0)
        return FALSE;
    Writes++;
    InterlockedOr(Word, OTHER_FLAG);
    return TRUE;
}

static PVOID Prepare(SIZE_T FlagsOffset, LONG Flags)
{
    PUCHAR Object = Pages + PAGE - ((FlagsOffset + sizeof(LONG) + 15) & ~(SIZE_T)15);

    HostFaultHook = NULL;
    HOST_CHECK(mprotect(Pages, PAGE, PROT_READ | PROT_WRITE) == 0);
    RtlZeroMemory(Pages, OBJECT_BYTES);
    Word = (volatile LONG *)(Object + FlagsOffset);
    *Word = Flags | KEPT_FLAG;
    Writes = 0;
    return Object;
}

static VOID Arm(VOID)
{
    HostFaultHook = ChangeBeforeStore;
    HOST_CHECK(mprotect(Pages, PAGE, PROT_READ) == 0);
}

static VOID CheckFlags(const char *What, LONG Expected)
{
    HOST_CHECK_MSG(Writes == 1, "%s: %u changes from the other processor", What, Writes);
    HOST_CHECK_MSG(*Word == (Expected | KEPT_FLAG | OTHER_FLAG), "%s: flags %#x, expected %#x", What, *Word, Expected | KEPT_FLAG | OTHER_FLAG);
}

static VOID NTAPI PriorityCallback(VOID)
{
}

int main(void)
{
    static DEVICE_OBJECT StartIoDevice;
    PDEVICE_OBJECT Device;
    PDRIVER_OBJECT Driver;
    PEXTENDED_DEVOBJ_EXTENSION Extension;

    Pages = mmap(NULL, OBJECT_BYTES, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    HOST_CHECK(Pages != MAP_FAILED);
    InitializeListHead(&ShutdownListHead);
    InitializeListHead(&LastChanceShutdownListHead);

    Device = Prepare(FIELD_OFFSET(DEVICE_OBJECT, Flags), 0);
    Arm();
    HOST_CHECK(IoRegisterShutdownNotification(Device) == STATUS_SUCCESS);
    CheckFlags("shutdown registration", DO_SHUTDOWN_REGISTERED);

    InitializeListHead(&ShutdownListHead);
    Device = Prepare(FIELD_OFFSET(DEVICE_OBJECT, Flags), DO_SHUTDOWN_REGISTERED);
    Arm();
    IoUnregisterShutdownNotification(Device);
    CheckFlags("shutdown removal", 0);

    Driver = Prepare(FIELD_OFFSET(DRIVER_OBJECT, Flags), 0);
    Arm();
    HOST_CHECK(IoRegisterPriorityCallback(Driver, (PDRIVER_PRIORITY_CALLBACK)PriorityCallback) == STATUS_SUCCESS);
    CheckFlags("priority callback registration", IOP_DRVO_PRIORITY_CALLBACK);

    HostFaultHook = NULL;
    *Word &= ~OTHER_FLAG;
    Writes = 0;
    Arm();
    IoUnregisterPriorityCallback(Driver);
    CheckFlags("priority callback removal", 0);

    Extension = Prepare(FIELD_OFFSET(EXTENDED_DEVOBJ_EXTENSION, StartIoFlags), 0);
    StartIoDevice.DeviceObjectExtension = (PDEVOBJ_EXTENSION)Extension;
    Arm();
    IoSetStartIoAttributes(&StartIoDevice, TRUE, TRUE);
    CheckFlags("StartIo attributes", DOE_SIO_DEFERRED | DOE_SIO_NO_CANCEL);

    HostFaultHook = NULL;
    return HOST_CHECK_DONE();
}
