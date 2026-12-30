/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The software GPU engine picks the integrated panel from _DOD, also when its entry uses the legacy id
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "sdk/lib/drivers/softgpu/softgpu.c"
#include <hostrt.h>

#define MAX_DOD 8
#define BCL_ENTRIES 103

static ULONG Dod[MAX_DOD];
static ULONG DodCount;
static ULONG BclUid;
static ULONG DdcUid;
static UCHAR Edid[SOFTGPU_EDID_SIZE];
static ULONG Evaluations;
static ULONG BclEvaluations;
static ULONG LastDdcUid;
static SOFTGPU_DEVICE Device;
static DXGK_INTERFACE Interface;

static PACPI_METHOD_ARGUMENT
Next(PACPI_METHOD_ARGUMENT Argument)
{
    return ACPI_METHOD_NEXT_ARGUMENT(Argument);
}

static NTSTATUS
FinishOutput(PACPI_EVAL_OUTPUT_BUFFER Output, PACPI_METHOD_ARGUMENT End, ULONG Count)
{
    Output->Signature = ACPI_EVAL_OUTPUT_BUFFER_SIGNATURE;
    Output->Length = (ULONG)((PUCHAR)End - (PUCHAR)Output);
    Output->Count = Count;
    return STATUS_SUCCESS;
}

static NTSTATUS
APIENTRY
EvalAcpiMethod(
    HANDLE DeviceHandle,
    ULONG DeviceUid,
    PACPI_EVAL_INPUT_BUFFER_COMPLEX Input,
    ULONG InputSize,
    PACPI_EVAL_OUTPUT_BUFFER Output,
    ULONG OutputSize)
{
    PACPI_METHOD_ARGUMENT Argument = Output->Argument;
    ULONG Index;

    Evaluations++;
    RtlZeroMemory(Output, OutputSize);
    switch (Input->MethodNameAsUlong)
    {
        case ACPI_METHOD_DISPLAY_DOD:
            HOST_CHECK(DeviceUid == DISPLAY_ADAPTER_HW_ID);
            for (Index = 0; Index < DodCount; Index++)
            {
                ACPI_METHOD_SET_ARGUMENT_INTEGER(Argument, Dod[Index]);
                Argument = Next(Argument);
            }
            return FinishOutput(Output, Argument, DodCount);

        case ACPI_METHOD_OUTPUT_BCL:
            BclEvaluations++;
            if (DeviceUid != BclUid)
                return STATUS_OBJECT_NAME_NOT_FOUND;
            /* The Surface RT package: two defaults and the levels 0 to 100 */
            for (Index = 0; Index < BCL_ENTRIES; Index++)
            {
                if ((PUCHAR)Next(Argument) > (PUCHAR)Output + OutputSize)
                    return STATUS_BUFFER_OVERFLOW;
                ACPI_METHOD_SET_ARGUMENT_INTEGER(Argument, Index < 2 ? 100 : Index - 2);
                Argument = Next(Argument);
            }
            return FinishOutput(Output, Argument, BCL_ENTRIES);

        case ACPI_METHOD_OUTPUT_DDC:
            LastDdcUid = DeviceUid;
            if (DeviceUid != DdcUid)
                return STATUS_OBJECT_NAME_NOT_FOUND;
            ACPI_METHOD_SET_ARGUMENT_BUFFER(Argument, Edid, sizeof(Edid));
            return FinishOutput(Output, Next(Argument), 1);
    }
    return STATUS_OBJECT_NAME_NOT_FOUND;
}

static VOID
Start(VOID)
{
    UCHAR Sum = 0;
    ULONG Index;

    RtlZeroMemory(&Device, sizeof(Device));
    RtlZeroMemory(&Interface, sizeof(Interface));
    Interface.DxgkCbEvalAcpiMethod = EvalAcpiMethod;
    Interface.DeviceHandle = (HANDLE)1;
    RtlZeroMemory(Dod, sizeof(Dod));
    DodCount = 0;
    BclUid = 0xFFFFFFFF;
    DdcUid = 0xFFFFFFFF;
    Evaluations = 0;
    BclEvaluations = 0;
    LastDdcUid = 0xFFFFFFFF;

    RtlZeroMemory(Edid, sizeof(Edid));
    RtlCopyMemory(Edid, "\x00\xFF\xFF\xFF\xFF\xFF\xFF\x00", 8);
    Edid[8] = 0x4C;
    Edid[9] = 0x2D;
    for (Index = 0; Index < sizeof(Edid) - 1; Index++)
        Sum += Edid[Index];
    Edid[sizeof(Edid) - 1] = (UCHAR)-Sum;
}

static VOID
SetDod(ULONG First, ULONG Second, ULONG Third)
{
    Dod[0] = First;
    Dod[1] = Second;
    Dod[2] = Third;
    DodCount = 3;
}

static VOID
TestSurfaceLegacyPanel(VOID)
{
    Start();
    SetDod(0x110, 0x80000100, 0x80007330);
    BclUid = 0x110;
    DdcUid = 0x110;
    SoftGpuQueryAcpiPanel(&Device, &Interface);
    HOST_CHECK_MSG(Device.ChildAcpiUid == 0x110, "the legacy id that has _BCL is the panel");
    HOST_CHECK_MSG(Device.ChildOutputTechnology == D3DKMDT_VOT_INTERNAL, "the panel is an internal output");
    HOST_CHECK_MSG(Device.EdidLength == SOFTGPU_EDID_SIZE, "the panel's _DDC is read");
    HOST_CHECK_MSG(RtlEqualMemory(Device.Edid, Edid, sizeof(Edid)), "the panel's own EDID is kept");
    HOST_CHECK_MSG(LastDdcUid == 0x110, "_DDC is evaluated on the panel");
    HOST_CHECK_MSG(HostPoolAllocations == HostPoolFrees, "nothing is left over");
}

static VOID
TestSchemeEntryComesFirst(VOID)
{
    Start();
    SetDod(0x110, 0x80000410, 0x80007330);
    BclUid = 0x110;
    DdcUid = 0x410;
    SoftGpuQueryAcpiPanel(&Device, &Interface);
    HOST_CHECK_MSG(Device.ChildAcpiUid == 0x410, "an entry with the id scheme and the internal type is still taken first");
    HOST_CHECK_MSG(Device.ChildOutputTechnology == D3DKMDT_VOT_INTERNAL, "that panel is an internal output");
    HOST_CHECK_MSG(Device.EdidLength == SOFTGPU_EDID_SIZE, "that panel's _DDC is read");
    HOST_CHECK_MSG(BclEvaluations == 0, "_BCL is not probed when the scheme entry names the panel");
}

static VOID
TestNoPanel(VOID)
{
    Start();
    SetDod(0x80000100, 0x80007330, 0x80000200);
    DdcUid = 0x100;
    SoftGpuQueryAcpiPanel(&Device, &Interface);
    HOST_CHECK_MSG(Device.ChildAcpiUid == 0, "no output with _BCL leaves the child alone");
    HOST_CHECK_MSG(Device.ChildOutputTechnology == D3DKMDT_VOT_OTHER, "no output with _BCL is no internal output");
    HOST_CHECK_MSG(Device.EdidLength == 0, "no EDID is read from an output that is not the panel");
    HOST_CHECK_MSG(LastDdcUid == 0xFFFFFFFF, "_DDC is not evaluated");
    HOST_CHECK_MSG(HostPoolAllocations == HostPoolFrees, "nothing is left over");
}

static VOID
TestPanelWithoutDdc(VOID)
{
    Start();
    SetDod(0x80000100, 0x110, 0x80007330);
    BclUid = 0x110;
    SoftGpuQueryAcpiPanel(&Device, &Interface);
    HOST_CHECK_MSG(Device.ChildAcpiUid == 0x110, "a panel in the middle of _DOD is found");
    HOST_CHECK_MSG(Device.ChildOutputTechnology == D3DKMDT_VOT_INTERNAL, "that panel is an internal output");
    HOST_CHECK_MSG(Device.EdidLength == 0, "a panel whose _DDC fails keeps no EDID");
}

static VOID
TestFirmwareEdidKept(VOID)
{
    Start();
    SetDod(0x110, 0x80000100, 0x80007330);
    BclUid = 0x110;
    DdcUid = 0x110;
    Device.EdidLength = SOFTGPU_EDID_SIZE;
    Device.Edid[0] = 0x5A;
    SoftGpuQueryAcpiPanel(&Device, &Interface);
    HOST_CHECK_MSG(Device.ChildAcpiUid == 0x110, "the panel is found with an EDID already known");
    HOST_CHECK_MSG(Device.Edid[0] == 0x5A && LastDdcUid == 0xFFFFFFFF, "an EDID the platform gave is not replaced");
}

int
main(void)
{
    TestSurfaceLegacyPanel();
    TestSchemeEntryComesFirst();
    TestNoPanel();
    TestPanelWithoutDdc();
    TestFirmwareEdidKept();
    return HOST_CHECK_DONE();
}
