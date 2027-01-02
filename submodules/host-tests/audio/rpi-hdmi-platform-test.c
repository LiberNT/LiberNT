/*
 * PROJECT:     LiberNT host tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     HDMI clock recovery and Pi 4 DMA peripheral translation
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */

#include "drivers/platform/rpi3winsync/reactos-compat/mailbox/transport.c"
#include "sdk/lib/drivers/fdtdrv/fdtdrv.c"
#include "sdk/lib/drivers/fdtdrv/fdtnode.c"
#include "drivers/wdm/audio/drivers/rpi5hdmi/platform.h"
#include <hostrt.h>
#include <hostwdf.h>
#include <hostfdt.h>

static unsigned Step, FailureStep, Initializers, Objects, Children;
static NTSTATUS OpenStatus;
static NTSTATUS FirmwareOpenStatus = STATUS_NOT_FOUND;
static const WCHAR *Enumerator = L"ACPI";
static const char *NodeState[3];
static int ParentToken, ChildToken, InitToken;

#define PARENT ((WDFDEVICE)&ParentToken)
#define CHILD ((WDFDEVICE)&ChildToken)
#define INIT ((PWDFDEVICE_INIT)&InitToken)

static NTSTATUS NextStep(void)
{
    return ++Step == FailureStep ? STATUS_UNSUCCESSFUL : STATUS_SUCCESS;
}

static NTSTATUS NTAPI
HostDeviceQueryProperty(PWDF_DRIVER_GLOBALS Globals, WDFDEVICE Device, DEVICE_REGISTRY_PROPERTY Property, ULONG Size, PVOID Buffer, PULONG Required)
{
    NTSTATUS Status = NextStep();
    HOST_CHECK(Device == PARENT && Property == DevicePropertyEnumeratorName);
    *Required = (ULONG)((wcslen(Enumerator) + 1) * sizeof(WCHAR));
    HOST_CHECK(Size >= *Required);
    if (NT_SUCCESS(Status))
        memcpy(Buffer, Enumerator, *Required);
    return Status;
}

static VOID Status(PCSTR Text)
{
    if (Text != NULL)
        HostFdtString("status", Text);
}

/* Node 0 is the bus of the HDMI block, node 1 the block and node 2 the firmware display */
static VOID BuildTree(VOID)
{
    HostFdtStart();
    HostFdtBegin("");
    HostFdtBegin("soc");
    Status(NodeState[0]);
    if (NT_SUCCESS(OpenStatus))
    {
        HostFdtBegin("hdmi@7ef00700");
        HostFdtString("compatible", "brcm,bcm2711-hdmi0");
        Status(NodeState[1]);
        HostFdtEnd();
    }
    HostFdtEnd();
    if (NT_SUCCESS(FirmwareOpenStatus))
    {
        HostFdtBegin("firmwarekms");
        HostFdtString("compatible", "raspberrypi,rpi-firmware-kms-2711");
        Status(NodeState[2]);
        HostFdtEnd();
    }
    HostFdtEnd();
    HostFdtFinish();
}

static NTSTATUS CreateChild(VOID)
{
    BuildTree();
    return RpiqCreateHdmiChild(PARENT);
}

static PWDFDEVICE_INIT NTAPI
HostPdoInitAllocate(PWDF_DRIVER_GLOBALS Globals, WDFDEVICE Device)
{
    HOST_CHECK(Device == PARENT && !Initializers);
    if (!NT_SUCCESS(NextStep()))
        return NULL;
    ++Initializers;
    return INIT;
}

static void NTAPI
HostDeviceInitSetDeviceType(PWDF_DRIVER_GLOBALS Globals, PWDFDEVICE_INIT Init, DEVICE_TYPE Type)
{
    HOST_CHECK(Init == INIT && Type == FILE_DEVICE_SOUND);
}

static NTSTATUS NTAPI
HostPdoInitAssignDeviceID(PWDF_DRIVER_GLOBALS Globals, PWDFDEVICE_INIT Init, PCUNICODE_STRING Name)
{
    HOST_CHECK(Init == INIT && !wcscmp(Name->Buffer, L"RPIQ\\RPI4HDMI"));
    return NextStep();
}

static NTSTATUS NTAPI
HostPdoInitAddHardwareID(PWDF_DRIVER_GLOBALS Globals, PWDFDEVICE_INIT Init, PCUNICODE_STRING Name)
{
    return HostPdoInitAssignDeviceID(Globals, Init, Name);
}

static NTSTATUS NTAPI
HostPdoInitAssignInstanceID(PWDF_DRIVER_GLOBALS Globals, PWDFDEVICE_INIT Init, PCUNICODE_STRING Name)
{
    HOST_CHECK(Init == INIT && !wcscmp(Name->Buffer, L"0"));
    return NextStep();
}

static NTSTATUS NTAPI
HostPdoInitAddDeviceText(PWDF_DRIVER_GLOBALS Globals, PWDFDEVICE_INIT Init, PCUNICODE_STRING Text,
                                      PCUNICODE_STRING Location, LCID Locale)
{
    HOST_CHECK(Init == INIT && Text == Location && Locale == 0x409);
    return NextStep();
}

static void NTAPI
HostPdoInitSetDefaultLocale(PWDF_DRIVER_GLOBALS Globals, PWDFDEVICE_INIT Init, LCID Locale)
{
    HOST_CHECK(Init == INIT && Locale == 0x409);
}

static void NTAPI
HostDeviceInitFree(PWDF_DRIVER_GLOBALS Globals, PWDFDEVICE_INIT Init)
{
    HOST_CHECK(Init == INIT && Initializers == 1);
    --Initializers;
}

static NTSTATUS NTAPI
HostDeviceCreate(PWDF_DRIVER_GLOBALS Globals, PWDFDEVICE_INIT *Init, PWDF_OBJECT_ATTRIBUTES Attributes, WDFDEVICE *Child)
{
    NTSTATUS Status = NextStep();
    HOST_CHECK(*Init == INIT && !Attributes && Initializers == 1);
    if (NT_SUCCESS(Status))
    {
        --Initializers;
        ++Objects;
        *Init = NULL;
        *Child = CHILD;
    }
    return Status;
}

static NTSTATUS NTAPI
HostFdoAddStaticChild(PWDF_DRIVER_GLOBALS Globals, WDFDEVICE Device, WDFDEVICE Child)
{
    NTSTATUS Status = NextStep();
    HOST_CHECK(Device == PARENT && Child == CHILD && Objects == 1);
    if (NT_SUCCESS(Status))
    {
        --Objects;
        ++Children;
    }
    return Status;
}

static void NTAPI
HostObjectDelete(PWDF_DRIVER_GLOBALS Globals, WDFOBJECT Child)
{
    HOST_CHECK(Child == CHILD && Objects == 1);
    --Objects;
}

static void CheckChildEnumeration(void)
{
    unsigned Failure;
    for (Failure = 0; Failure <= 9; ++Failure)
    {
        Step = Children = 0;
        FailureStep = Failure;
        HOST_CHECK(NT_SUCCESS(CreateChild()) == !Failure);
        HOST_CHECK(Children == !Failure);
        HOST_CHECK(!Initializers && !Objects && HostPoolAllocations == HostPoolFrees);
    }
    FailureStep = 0;
    for (Failure = 0; Failure < 6; ++Failure)
    {
        Step = Children = 0;
        Enumerator = Failure == 0 ? L"FDT" : L"ACPI";
        OpenStatus = Failure == 1 ? STATUS_NOT_FOUND : STATUS_SUCCESS;
        NodeState[0] = Failure == 2 ? "disabled" : NULL;
        NodeState[1] = Failure == 3 ? "disabled" : Failure == 4 ? "okay" : "ok";
        HOST_CHECK(CreateChild() == STATUS_SUCCESS);
        HOST_CHECK(Children == (Failure >= 4));
        HOST_CHECK(!Initializers && !Objects && HostPoolAllocations == HostPoolFrees);
        if (Failure == 0)
            HOST_CHECK(Step == 1);
    }
    NodeState[1] = "disabled";
    NodeState[2] = "okay";
    FirmwareOpenStatus = STATUS_SUCCESS;
    for (Failure = 0; Failure <= 10; ++Failure)
    {
        Step = Children = 0;
        FailureStep = Failure;
        HOST_CHECK(NT_SUCCESS(CreateChild()) == !Failure);
        HOST_CHECK(Children == !Failure);
        HOST_CHECK(!Initializers && !Objects && HostPoolAllocations == HostPoolFrees);
    }
    FailureStep = 0;
    for (Failure = 0; Failure < 6; ++Failure)
    {
        Step = Children = 0;
        OpenStatus = Failure == 0 ? STATUS_NOT_FOUND : STATUS_SUCCESS;
        FirmwareOpenStatus = Failure == 1 ? STATUS_NOT_FOUND : STATUS_SUCCESS;
        NodeState[0] = Failure == 2 ? "disabled" : NULL;
        NodeState[1] = Failure == 3 ? "fail" : "disabled";
        NodeState[2] = Failure == 4 ? "disabled" : Failure == 5 ? "fail" : "okay";
        HOST_CHECK(CreateChild() == STATUS_SUCCESS);
        HOST_CHECK(!Children && !Initializers && !Objects && HostPoolAllocations == HostPoolFrees);
    }
}

static void
CheckClock(unsigned PixelClock, unsigned Divider)
{
    unsigned long long Vco = (unsigned long long)PixelClock * Divider * 10;
    unsigned Rm = (unsigned)((Vco << 21) / 54000000) | 0x80000000u;
    unsigned long long Pi4 = RpiHdmiPixelClock(1, 0, 0, Divider << 8, Rm);
    unsigned long long Pi5 = RpiHdmiPixelClock(0, 4, 0, Divider | (1u << 10), Rm);
    HOST_CHECK(Pi4 + 1 >= PixelClock && Pi4 <= PixelClock + 1);
    HOST_CHECK(Pi5 + 1 >= PixelClock && Pi5 <= PixelClock + 1);
}

int main(void)
{
    HostFdtOpenStatus = NextStep;
    HostWdfSet(WdfDeviceQueryProperty, HostDeviceQueryProperty);
    HostWdfSet(WdfPdoInitAllocate, HostPdoInitAllocate);
    HostWdfSet(WdfDeviceInitSetDeviceType, HostDeviceInitSetDeviceType);
    HostWdfSet(WdfPdoInitAssignDeviceID, HostPdoInitAssignDeviceID);
    HostWdfSet(WdfPdoInitAddHardwareID, HostPdoInitAddHardwareID);
    HostWdfSet(WdfPdoInitAssignInstanceID, HostPdoInitAssignInstanceID);
    HostWdfSet(WdfPdoInitAddDeviceText, HostPdoInitAddDeviceText);
    HostWdfSet(WdfPdoInitSetDefaultLocale, HostPdoInitSetDefaultLocale);
    HostWdfSet(WdfDeviceInitFree, HostDeviceInitFree);
    HostWdfSet(WdfDeviceCreate, HostDeviceCreate);
    HostWdfSet(WdfFdoAddStaticChild, HostFdoAddStaticChild);
    HostWdfSet(WdfObjectDelete, HostObjectDelete);

    CheckChildEnumeration();
    CheckClock(25175000, 12);
    CheckClock(65000000, 5);
    CheckClock(74250000, 5);
    CheckClock(148500000, 3);
    CheckClock(297000000, 2);
    CheckClock(594000000, 1);
    HOST_CHECK(!RpiHdmiPixelClock(1, 0, 0, 0, 0x90000000));
    HOST_CHECK(!RpiHdmiPixelClock(0, 0, 0, 5, 0x90000000));
    HOST_CHECK(!RpiHdmiPixelClock(1, 5, 0, 5 << 8, 0x90000000));
    HOST_CHECK(!RpiHdmiPixelClock(1, 0, 1, 5 << 8, 0x90000000));
    HOST_CHECK(!RpiHdmiPixelClock(1, 0, 0, 5 << 8, 0x10000000));
    HOST_CHECK(!RpiHdmiPixelClock(1, 0, 0, 5 << 8, 0x80000000));
    HOST_CHECK(!RpiHdmiPixelClock(1, 0, 0, 1 << 8, 0xffffffff));
    HOST_CHECK(RpiHdmiPeripheralAddress(1, 0xfef2001cull) == 0x47ef2001cull);
    HOST_CHECK(RpiHdmiPeripheralAddress(0, 0x107c72001cull) == 0x107c72001cull);
    return HOST_CHECK_DONE();
}
