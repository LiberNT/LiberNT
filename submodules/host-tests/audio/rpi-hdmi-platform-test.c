/*
 * PROJECT:     LiberNT host tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     HDMI clock recovery and Pi 4 DMA peripheral translation
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */

#undef NDEBUG
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <wchar.h>
#include "../../../drivers/wdm/audio/drivers/rpi5hdmi/platform.h"

typedef int32_t NTSTATUS;
typedef unsigned ULONG;
typedef unsigned char BOOLEAN;
typedef wchar_t WCHAR;
typedef const char *PCSTR;
typedef void *WDFDEVICE;
typedef void *PWDFDEVICE_INIT;
typedef struct { const WCHAR *Buffer; } UNICODE_STRING;
typedef struct { unsigned Fdt, Node; void *Blob; } FDT_DRIVER_TREE;

#define UNIT_TEST
#define STATUS_SUCCESS 0
#define STATUS_UNSUCCESSFUL (-1)
#define STATUS_DEVICE_CONFIGURATION_ERROR (-2)
#define STATUS_INSUFFICIENT_RESOURCES (-3)
#define STATUS_NOT_FOUND (-4)
#define STATUS_OBJECT_NAME_NOT_FOUND (-5)
#define STATUS_OBJECT_PATH_NOT_FOUND (-6)
#define NT_SUCCESS(Status) ((Status) >= 0)
#define NT_ASSERT assert
#define PAGED_CODE() ((void)0)
#define TRUE 1
#define FALSE 0
#define FDT_NO_NODE UINT32_MAX
#define DevicePropertyEnumeratorName 1
#define FILE_DEVICE_SOUND 0x1d
#define WDF_NO_OBJECT_ATTRIBUTES NULL
#define RTL_CONSTANT_STRING(Text) {Text}
#define DECLARE_CONST_UNICODE_STRING(Name, Text) const UNICODE_STRING Name = {Text}

static unsigned Step, FailureStep, Initializers, Objects, Children, OpenTrees;
static NTSTATUS OpenStatus;
static NTSTATUS FirmwareOpenStatus = STATUS_NOT_FOUND;
static const WCHAR *Enumerator = L"ACPI";
static const char *NodeState[3];
static int ParentToken, ChildToken, InitToken;

static NTSTATUS NextStep(void)
{
    return ++Step == FailureStep ? STATUS_UNSUCCESSFUL : STATUS_SUCCESS;
}

static void RtlInitUnicodeString(UNICODE_STRING *Name, const WCHAR *Text)
{
    Name->Buffer = Text;
}

static int RtlEqualUnicodeString(const UNICODE_STRING *Left, const UNICODE_STRING *Right, int IgnoreCase)
{
    assert(IgnoreCase);
    return !wcscmp(Left->Buffer, Right->Buffer);
}

static size_t RtlCompareMemory(const void *Left, const void *Right, size_t Length)
{
    size_t Index;
    for (Index = 0; Index < Length; ++Index)
        if (((const char *)Left)[Index] != ((const char *)Right)[Index])
            break;
    return Index;
}

static NTSTATUS WdfDeviceQueryProperty(WDFDEVICE Device, int Property, size_t Size, WCHAR *Buffer, ULONG *Required)
{
    NTSTATUS Status = NextStep();
    assert(Device == &ParentToken && Property == DevicePropertyEnumeratorName);
    *Required = (ULONG)((wcslen(Enumerator) + 1) * sizeof(WCHAR));
    assert(Size >= *Required);
    if (NT_SUCCESS(Status))
        memcpy(Buffer, Enumerator, *Required);
    return Status;
}

static NTSTATUS FdtDriverOpenByCompatible(PCSTR Name, FDT_DRIVER_TREE *Tree)
{
    NTSTATUS Status = NextStep();
    int Firmware = !strcmp(Name, "raspberrypi,rpi-firmware-kms-2711");
    assert(Firmware || !strcmp(Name, "brcm,bcm2711-hdmi0"));
    memset(Tree, 0, sizeof(*Tree));
    Tree->Node = Firmware ? 2 : 1;
    Tree->Blob = &InitToken;
    ++OpenTrees;
    return NT_SUCCESS(Status) ? (Firmware ? FirmwareOpenStatus : OpenStatus) : Status;
}

static PCSTR FdtGetProperty(unsigned *Fdt, ULONG Node, PCSTR Name, ULONG *Length)
{
    (void)Fdt;
    assert(Node < 3 && !strcmp(Name, "status"));
    *Length = NodeState[Node] ? (ULONG)strlen(NodeState[Node]) + 1 : 0;
    return NodeState[Node];
}

static ULONG FdtDriverFindParentNode(FDT_DRIVER_TREE *Tree, ULONG Node)
{
    (void)Tree;
    return Node ? 0 : FDT_NO_NODE;
}

static void FdtDriverClose(FDT_DRIVER_TREE *Tree)
{
    assert(OpenTrees == 1 && Tree->Blob == &InitToken);
    --OpenTrees;
    Tree->Blob = NULL;
}

static PWDFDEVICE_INIT WdfPdoInitAllocate(WDFDEVICE Device)
{
    assert(Device == &ParentToken && !Initializers);
    if (!NT_SUCCESS(NextStep()))
        return NULL;
    ++Initializers;
    return &InitToken;
}

static void WdfDeviceInitSetDeviceType(PWDFDEVICE_INIT Init, int Type)
{
    assert(Init == &InitToken && Type == FILE_DEVICE_SOUND);
}

static NTSTATUS WdfPdoInitAssignDeviceID(PWDFDEVICE_INIT Init, const UNICODE_STRING *Name)
{
    assert(Init == &InitToken && !wcscmp(Name->Buffer, L"RPIQ\\RPI4HDMI"));
    return NextStep();
}

static NTSTATUS WdfPdoInitAddHardwareID(PWDFDEVICE_INIT Init, const UNICODE_STRING *Name)
{
    return WdfPdoInitAssignDeviceID(Init, Name);
}

static NTSTATUS WdfPdoInitAssignInstanceID(PWDFDEVICE_INIT Init, const UNICODE_STRING *Name)
{
    assert(Init == &InitToken && !wcscmp(Name->Buffer, L"0"));
    return NextStep();
}

static NTSTATUS WdfPdoInitAddDeviceText(PWDFDEVICE_INIT Init, const UNICODE_STRING *Text,
                                      const UNICODE_STRING *Location, unsigned Locale)
{
    assert(Init == &InitToken && Text == Location && Locale == 0x409);
    return NextStep();
}

static void WdfPdoInitSetDefaultLocale(PWDFDEVICE_INIT Init, unsigned Locale)
{
    assert(Init == &InitToken && Locale == 0x409);
}

static void WdfDeviceInitFree(PWDFDEVICE_INIT Init)
{
    assert(Init == &InitToken && Initializers == 1);
    --Initializers;
}

static NTSTATUS WdfDeviceCreate(PWDFDEVICE_INIT *Init, void *Attributes, WDFDEVICE *Child)
{
    NTSTATUS Status = NextStep();
    assert(*Init == &InitToken && !Attributes && Initializers == 1);
    if (NT_SUCCESS(Status))
    {
        --Initializers;
        ++Objects;
        *Init = NULL;
        *Child = &ChildToken;
    }
    return Status;
}

static NTSTATUS WdfFdoAddStaticChild(WDFDEVICE Device, WDFDEVICE Child)
{
    NTSTATUS Status = NextStep();
    assert(Device == &ParentToken && Child == &ChildToken && Objects == 1);
    if (NT_SUCCESS(Status))
    {
        --Objects;
        ++Children;
    }
    return Status;
}

static void WdfObjectDelete(WDFDEVICE Child)
{
    assert(Child == &ChildToken && Objects == 1);
    --Objects;
}

#include "../../../drivers/platform/rpi3winsync/reactos-compat/mailbox/transport.c"

static void CheckChildEnumeration(void)
{
    unsigned Failure;
    for (Failure = 0; Failure <= 9; ++Failure)
    {
        Step = Children = 0;
        FailureStep = Failure;
        assert(NT_SUCCESS(RpiqCreateHdmiChild(&ParentToken)) == !Failure);
        assert(Children == !Failure);
        assert(!Initializers && !Objects && !OpenTrees);
    }
    FailureStep = 0;
    for (Failure = 0; Failure < 6; ++Failure)
    {
        Step = Children = 0;
        Enumerator = Failure == 0 ? L"FDT" : L"ACPI";
        OpenStatus = Failure == 1 ? STATUS_NOT_FOUND : STATUS_SUCCESS;
        NodeState[0] = Failure == 2 ? "disabled" : NULL;
        NodeState[1] = Failure == 3 ? "disabled" : Failure == 4 ? "okay" : "ok";
        assert(RpiqCreateHdmiChild(&ParentToken) == STATUS_SUCCESS);
        assert(Children == (Failure >= 4));
        assert(!Initializers && !Objects && !OpenTrees);
        if (Failure == 0)
            assert(Step == 1);
    }
    NodeState[1] = "disabled";
    NodeState[2] = "okay";
    FirmwareOpenStatus = STATUS_SUCCESS;
    for (Failure = 0; Failure <= 10; ++Failure)
    {
        Step = Children = 0;
        FailureStep = Failure;
        assert(NT_SUCCESS(RpiqCreateHdmiChild(&ParentToken)) == !Failure);
        assert(Children == !Failure);
        assert(!Initializers && !Objects && !OpenTrees);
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
        assert(RpiqCreateHdmiChild(&ParentToken) == STATUS_SUCCESS);
        assert(!Children && !Initializers && !Objects && !OpenTrees);
    }
    puts("Pi HDMI child enumeration and failure cleanup passed");
}

static void
CheckClock(unsigned PixelClock, unsigned Divider)
{
    unsigned long long Vco = (unsigned long long)PixelClock * Divider * 10;
    unsigned Rm = (unsigned)((Vco << 21) / 54000000) | 0x80000000u;
    unsigned long long Pi4 = RpiHdmiPixelClock(1, 0, 0, Divider << 8, Rm);
    unsigned long long Pi5 = RpiHdmiPixelClock(0, 4, 0, Divider | (1u << 10), Rm);
    assert(Pi4 + 1 >= PixelClock && Pi4 <= PixelClock + 1);
    assert(Pi5 + 1 >= PixelClock && Pi5 <= PixelClock + 1);
}

int main(void)
{
    CheckChildEnumeration();
    CheckClock(25175000, 12);
    CheckClock(65000000, 5);
    CheckClock(74250000, 5);
    CheckClock(148500000, 3);
    CheckClock(297000000, 2);
    CheckClock(594000000, 1);
    assert(!RpiHdmiPixelClock(1, 0, 0, 0, 0x90000000));
    assert(!RpiHdmiPixelClock(0, 0, 0, 5, 0x90000000));
    assert(!RpiHdmiPixelClock(1, 5, 0, 5 << 8, 0x90000000));
    assert(!RpiHdmiPixelClock(1, 0, 1, 5 << 8, 0x90000000));
    assert(!RpiHdmiPixelClock(1, 0, 0, 5 << 8, 0x10000000));
    assert(!RpiHdmiPixelClock(1, 0, 0, 5 << 8, 0x80000000));
    assert(!RpiHdmiPixelClock(1, 0, 0, 1 << 8, 0xffffffff));
    assert(RpiHdmiPeripheralAddress(1, 0xfef2001cull) == 0x47ef2001cull);
    assert(RpiHdmiPeripheralAddress(0, 0x107c72001cull) == 0x107c72001cull);
    puts("Pi 4/Pi 5 HDMI clock and DMA translation passed");
    return 0;
}
