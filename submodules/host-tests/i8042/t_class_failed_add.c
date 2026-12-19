/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A keyboard or mouse class device that cannot be added leaves nothing behind, and one that is removed takes only itself
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#ifdef CLASS_MOUSE
#include "drivers/input/mouclass/mouclass.c"
#define CLASS_CONNECT IOCTL_INTERNAL_MOUSE_CONNECT
/* The mouse class driver sends no disconnect when a port device goes */
#define CONNECTED_AFTER_REMOVAL 2
#else
#include "drivers/input/kbdclass/kbdclass.c"
#define CLASS_CONNECT IOCTL_INTERNAL_KEYBOARD_CONNECT
#define CONNECTED_AFTER_REMOVAL 1
#endif
#include <hostrt.h>
#include <errno.h>
#include <sys/wait.h>
#include <unistd.h>

static void Fail(const char *Why)
{
    printf("  %s\n", Why);
    fflush(stdout);
    _exit(1);
}

static int Blocks, Allocations, FailAllocation, Creations, FailCreation, NoAttach, NoRequest, Refuse, Connected, Connects, Names;
static DEVICE_OBJECT Device[8], Pdo[2];
static int Deleted[8], Devices;
static CLASS_DRIVER_EXTENSION Extension;
static DRIVER_OBJECT Driver;
static IRP Request;
static ULONG RequestCode;

PVOID ExAllocatePoolWithTag(POOL_TYPE PoolType, SIZE_T NumberOfBytes, ULONG Tag)
{
    (void)PoolType;
    (void)Tag;
    if (++Allocations == FailAllocation)
        return NULL;
    Blocks++;
    return memset(malloc(NumberOfBytes), 0xAA, NumberOfBytes);
}

VOID ExFreePool(PVOID P)
{
    Blocks--;
    free(P);
}

PVOID IoGetDriverObjectExtension(PDRIVER_OBJECT DriverObject, PVOID ClientIdentificationAddress)
{
    (void)DriverObject;
    (void)ClientIdentificationAddress;
    return &Extension;
}

NTSTATUS IoCreateDevice(PDRIVER_OBJECT DriverObject, ULONG DeviceExtensionSize, PUNICODE_STRING DeviceName, ULONG DeviceType, ULONG DeviceCharacteristics, BOOLEAN Exclusive, PDEVICE_OBJECT *DeviceObject)
{
    PDEVICE_OBJECT Object;
    (void)DeviceName;
    (void)DeviceType;
    (void)DeviceCharacteristics;
    (void)Exclusive;
    if (++Creations == FailCreation)
        return STATUS_INSUFFICIENT_RESOURCES;
    Object = &Device[Devices++];
    memset(Object, 0, sizeof(*Object));
    Object->DeviceExtension = memset(malloc(DeviceExtensionSize), 0xAA, DeviceExtensionSize);
    Object->DriverObject = DriverObject;
    Object->StackSize = 1;
    Object->ReferenceCount = 1;
    Object->Flags = DO_DEVICE_INITIALIZING;
    *DeviceObject = Object;
    return STATUS_SUCCESS;
}

static int *DeletedOf(PDEVICE_OBJECT Object)
{
    return Object >= Device && Object < Device + 8 ? &Deleted[Object - Device] : NULL;
}

LONG_PTR ObfReferenceObject(PVOID Object)
{
    return ++((PDEVICE_OBJECT)Object)->ReferenceCount;
}

LONG_PTR ObfDereferenceObject(PVOID Object)
{
    PDEVICE_OBJECT DeviceObject = Object;
    int *Gone = DeletedOf(DeviceObject);
    if (!--DeviceObject->ReferenceCount && !(Gone && *Gone))
        Fail("a reference is given back that was not taken");
    return DeviceObject->ReferenceCount;
}

VOID IoDeleteDevice(PDEVICE_OBJECT DeviceObject)
{
    int *Gone = DeletedOf(DeviceObject), n;
    if (!Gone || (*Gone)++)
        Fail("a device is deleted twice");
    for (n = 0; n < 2; n++)
        if (Pdo[n].AttachedDevice == DeviceObject)
            Fail("a device is deleted that is still attached");
    ObfDereferenceObject(DeviceObject);
}

NTSTATUS IoAttachDeviceToDeviceStackSafe(PDEVICE_OBJECT SourceDevice, PDEVICE_OBJECT TargetDevice, PDEVICE_OBJECT *AttachedToDeviceObject)
{
    *AttachedToDeviceObject = NULL;
    if (NoAttach)
        return STATUS_NO_SUCH_DEVICE;
    TargetDevice->AttachedDevice = SourceDevice;
    *AttachedToDeviceObject = TargetDevice;
    return STATUS_SUCCESS;
}

VOID IoDetachDevice(PDEVICE_OBJECT TargetDevice)
{
    TargetDevice->AttachedDevice = NULL;
}

PIRP IoBuildDeviceIoControlRequest(ULONG IoControlCode, PDEVICE_OBJECT DeviceObject, PVOID InputBuffer, ULONG InputBufferLength, PVOID OutputBuffer,
                                   ULONG OutputBufferLength, BOOLEAN InternalDeviceIoControl, PKEVENT Event, PIO_STATUS_BLOCK IoStatusBlock)
{
    (void)DeviceObject;
    (void)InputBuffer;
    (void)InputBufferLength;
    (void)OutputBuffer;
    (void)OutputBufferLength;
    (void)InternalDeviceIoControl;
    (void)Event;
    (void)IoStatusBlock;
    if (NoRequest)
        return NULL;
    RequestCode = IoControlCode;
    return &Request;
}

/* The port driver connects at once, or refuses the connection it was told to */
NTSTATUS IofCallDriver(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    (void)DeviceObject;
    if (Irp != &Request)
        Fail("an unknown request is sent");
    if (RequestCode == CLASS_CONNECT)
    {
        if (++Connects == Refuse)
            return STATUS_SHARING_VIOLATION;
        Connected++;
    }
    else if (--Connected < 0 || Connects == Refuse)
    {
        Fail("a disconnect is sent, but the connection was refused");
    }
    return STATUS_SUCCESS;
}

NTSTATUS KeWaitForSingleObject(PVOID Object, KWAIT_REASON WaitReason, KPROCESSOR_MODE WaitMode, BOOLEAN Alertable, PLARGE_INTEGER Timeout)
{
    (void)Object;
    (void)WaitReason;
    (void)WaitMode;
    (void)Alertable;
    (void)Timeout;
    Fail("a request that is complete is waited for");
    return STATUS_UNSUCCESSFUL;
}

NTSTATUS IoRegisterDeviceInterface(PDEVICE_OBJECT PhysicalDeviceObject, const GUID *InterfaceClassGuid, PUNICODE_STRING ReferenceString, PUNICODE_STRING SymbolicLinkName)
{
    (void)PhysicalDeviceObject;
    (void)InterfaceClassGuid;
    (void)ReferenceString;
    (void)SymbolicLinkName;
    return STATUS_SUCCESS;
}

/* The value is named after the device */
NTSTATUS RtlWriteRegistryValue(ULONG RelativeTo, PCWSTR Path, PCWSTR ValueName, ULONG ValueType, PVOID ValueData, ULONG ValueLength)
{
    (void)RelativeTo;
    (void)Path;
    (void)ValueName;
    (void)ValueType;
    (void)ValueData;
    (void)ValueLength;
    Names++;
    return STATUS_SUCCESS;
}

NTSTATUS RtlDeleteRegistryValue(ULONG RelativeTo, PCWSTR Path, PCWSTR ValueName)
{
    (void)RelativeTo;
    (void)Path;
    if (wcsncmp(ValueName, L"\\Device\\", 8))
        Fail("the name in the registry is not read from a class device");
    Names--;
    return STATUS_SUCCESS;
}

static NTSTATUS Add(int n)
{
    memset(&Pdo[n], 0, sizeof(Pdo[n]));
    Pdo[n].StackSize = 1;
    Pdo[n].ReferenceCount = 1;
    return ClassAddDevice(&Driver, &Pdo[n]);
}

/* Works: how many devices work in the end */
static void Check(int Works)
{
    int Left = 0, Attached = 0, Classes = Extension.ConnectMultiplePorts ? 1 : Works, n;
    for (n = 0; n < Devices; n++)
    {
        Left += !Deleted[n];
        if (Deleted[n] && Device[n].ReferenceCount)
            Fail("a deleted device is still referenced");
    }
    for (n = 0; n < 2; n++)
        Attached += Pdo[n].AttachedDevice != NULL;
    if (Attached != Works)
        Fail("the number of attached devices is wrong");
    if (Left != Works + Classes)
        Fail("a device is left behind, or one is missing");
    if (Names != Classes)
        Fail("the names in the registry are not those of the class devices");
    if (Blocks != 2 * Classes)
        Fail("memory is left behind, or given back too early");
    if (Extension.ConnectMultiplePorts)
    {
        PCLASS_DEVICE_EXTENSION Class = Extension.MainClassDeviceObject->DeviceExtension;
        PLIST_ENTRY Entry;
        for (Entry = Class->ListHead.Flink; Entry != &Class->ListHead; Entry = Entry->Flink)
            Works--;
        if (Works || Class->ListSpinLock)
            Fail("the list of the class device is wrong");
    }
}

static void Start(int Multiple)
{
    int Creation = FailCreation, Allocation = FailAllocation;
    /* The class device that all share is made before anything fails */
    FailCreation = FailAllocation = 0;
    Extension.DataQueueSize = 100;
    RtlInitUnicodeString(&Extension.DeviceBaseName, L"Class");
    Extension.ConnectMultiplePorts = Multiple;
    if (Multiple && !NT_SUCCESS(CreateClassDeviceObject(&Driver, &Extension.MainClassDeviceObject)))
        Fail("no class device");
    Creations = Allocations = 0;
    FailCreation = Creation;
    FailAllocation = Allocation;
}

static void Works(int Multiple)
{
    Start(Multiple);
    if (!NT_SUCCESS(Add(0)) || !NT_SUCCESS(Add(1)))
        Fail("a device is not added");
    Check(2);
}

static void Removed(int Multiple)
{
    Works(Multiple);
    DestroyPortDriver(Pdo[0].AttachedDevice);
    if (Connected != CONNECTED_AFTER_REMOVAL)
        Fail("the number of connections is wrong");
    Check(1);
}

static void Fails(int Multiple)
{
    Start(Multiple);
    if (NT_SUCCESS(Add(0)))
        Fail("a failure is not reported");
    Check(0);
}

static void NotAttached(int Multiple) { NoAttach = 1; Fails(Multiple); }
static void NotConnected(int Multiple) { NoRequest = 1; Fails(Multiple); }
/* A port that refuses the connection keeps its class device, and is sent no disconnect when it goes */
static void Refused(int Multiple)
{
    Refuse = 1;
    Start(Multiple);
    if (!NT_SUCCESS(Add(0)))
        Fail("a device whose port refuses the connection is not added");
    Check(1);
    DestroyPortDriver(Pdo[0].AttachedDevice);
    Check(0);
}
static void SecondRefused(int Multiple)
{
    Refuse = 2;
    Start(Multiple);
    if (!NT_SUCCESS(Add(0)) || !NT_SUCCESS(Add(1)))
        Fail("a device is not added");
    if (Connected != 1)
        Fail("the device that works is not connected any more");
    Check(2);
    DestroyPortDriver(Pdo[1].AttachedDevice);
    if (Connected != 1)
        Fail("the device that works is not connected any more");
    Check(1);
}
static void NoPort(int Multiple) { FailCreation = 1; Fails(Multiple); }
static void NoName(int Multiple) { FailAllocation = 1; Fails(Multiple); }
static void NoClass(int Multiple) { FailCreation = 2; Fails(Multiple); }
static void NoQueue(int Multiple) { FailAllocation = 2; Fails(Multiple); }

static int Cases, Failures;

/* A case that could not run must not count as one that passed */
static int WaitForCase(pid_t Child)
{
    int Result = 0;
    pid_t Ended = -1;
    if (Child > 0)
        while ((Ended = waitpid(Child, &Result, 0)) < 0 && errno == EINTR)
            ;
    if (Child <= 0 || Ended != Child)
    {
        printf("a case could not run\n");
        exit(2);
    }
    return Result;
}

static void Case(const char *What, void (*Test)(int), int Multiple)
{
    int Result;
    pid_t Child;
    fflush(stdout);
    Child = fork();
    if (!Child)
    {
        Test(Multiple);
        _exit(0);
    }
    Result = WaitForCase(Child);
    Cases++;
    if (!Result)
        return;
    Failures++;
    printf("FAIL %s, %s%s\n", Multiple ? "one class device for all" : "a class device each", What, WIFSIGNALED(Result) ? " (crashed)" : "");
}

int main(void)
{
    int Multiple;
    for (Multiple = 0; Multiple < 2; Multiple++)
    {
        Case("two devices", Works, Multiple);
        Case("a device is removed", Removed, Multiple);
        Case("no port device", NoPort, Multiple);
        Case("cannot be attached", NotAttached, Multiple);
        Case("no memory to connect", NotConnected, Multiple);
        Case("connection refused", Refused, Multiple);
        Case("second connection refused", SecondRefused, Multiple);
    }
    Case("no memory for the name", NoName, 0);
    Case("no class device", NoClass, 0);
    Case("no memory for the queue", NoQueue, 0);
    printf("%d cases, %d failures\n", Cases, Failures);
    return Failures != 0;
}
