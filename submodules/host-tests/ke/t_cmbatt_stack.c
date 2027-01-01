/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The battery driver keeps its static battery information and string buffers off the kernel stack
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/acpi/cmbatt/cmbatt.c"
#include "drivers/acpi/cmbatt/cmbpnp.c"
#include "drivers/acpi/cmbatt/cmbwmi.c"
#include "drivers/acpi/cmbatt/cmexec.c"
#include <hostrt.h>

/* The compiler refuses a frame above STACK_LIMIT, the limit of ke.cmbatt_stack in CMakeLists.txt */
#define STACK_LIMIT 640

C_ASSERT(sizeof(ACPI_BIF_DATA) > STACK_LIMIT);
C_ASSERT(sizeof(ACPI_BIX_DATA) > STACK_LIMIT);
C_ASSERT(sizeof(ACPI_BATT_STATIC_INFO) > STACK_LIMIT);

#define TAG 1

static CMBATT_DEVICE_EXTENSION Battery;
static PACPI_EVAL_OUTPUT_BUFFER Output;
static ULONG OutputLength;
static char *Top;
static size_t Depth;
static IRP Request;

PIRP NTAPI IoBuildDeviceIoControlRequest(ULONG Code, PDEVICE_OBJECT Device, PVOID Input, ULONG InputSize, PVOID Buffer,
                                         ULONG Size, BOOLEAN Internal, PKEVENT Event, PIO_STATUS_BLOCK IoStatus)
{
    char Here;

    Depth = Top - &Here;
    HOST_CHECK(Code == IOCTL_ACPI_EVAL_METHOD);
    Output = Buffer;
    OutputLength = Size;
    return &Request;
}

/* The _BIX package: 16 numbers, 4 strings and the swap capability */
NTSTATUS FASTCALL IofCallDriver(PDEVICE_OBJECT Device, PIRP Irp)
{
    PACPI_METHOD_ARGUMENT Argument = Output->Argument;
    ULONG i;

    Output->Signature = ACPI_EVAL_OUTPUT_BUFFER_SIGNATURE;
    Output->Count = 21;
    for (i = 0; i < Output->Count; i++)
    {
        if (i >= 16 && i < 20)
        {
            Argument->Type = ACPI_METHOD_ARGUMENT_STRING;
            Argument->DataLength = sizeof("LiberNT");
            RtlCopyMemory(Argument->Data, "LiberNT", sizeof("LiberNT"));
        }
        else
        {
            Argument->Type = ACPI_METHOD_ARGUMENT_INTEGER;
            Argument->DataLength = sizeof(ULONG);
            Argument->Argument = i;
        }
        Argument = ACPI_METHOD_NEXT_ARGUMENT(Argument);
    }
    HOST_CHECK((PUCHAR)Argument <= (PUCHAR)Output + OutputLength);
    return STATUS_SUCCESS;
}

int main(void)
{
    ULONG DesignVoltage = 0;
    char Here;

    CmBattDebug = 0;
    KeInitializeMutex(&Battery.StaticInfoMutex, 0);
    Battery.FdoType = CmBattBattery;
    Battery.Tag = TAG;
    Top = &Here;
    HOST_CHECK(CmBattVerifyStaticInfo(&Battery, TAG, NULL, NULL, NULL, &DesignVoltage) == STATUS_SUCCESS);
    HOST_CHECK_MSG(Depth && Depth < sizeof(ACPI_BATT_STATIC_INFO), "the query uses %u bytes of stack", (unsigned)Depth);
    HOST_CHECK(Battery.CachedInfoTag == TAG && Battery.BattInfo.ExtendedData && DesignVoltage == 5);
    HOST_CHECK(!strcmp(Battery.BattInfo.BixData.OemInfo, "LiberNT"));
    HOST_CHECK(HostPoolAllocations && HostPoolAllocations == HostPoolFrees);
    return HOST_CHECK_DONE();
}
