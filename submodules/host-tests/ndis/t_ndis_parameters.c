/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Open miniport configuration with and without a Parameters key
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/network/ndis/ndis/60config.c"
#include <hostrt.h>

static const WCHAR Expected[] = L"\\Registry\\Machine\\System\\CurrentControlSet\\Services\\Test\\Parameters";
static NTSTATUS OpenStatus, CreateStatus;
static ULONG Opens, Creates;
static ULONG Key;

static VOID
CheckName(POBJECT_ATTRIBUTES Attributes, ACCESS_MASK Access)
{
    PUNICODE_STRING Name = Attributes->ObjectName;

    HOST_CHECK(Access == KEY_ALL_ACCESS && Attributes->Attributes == (OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE));
    HOST_CHECK(Name->Length == sizeof(Expected) - sizeof(WCHAR) && !memcmp(Name->Buffer, Expected, Name->Length));
}

NTSTATUS NTAPI
ZwOpenKey(PHANDLE Handle, ACCESS_MASK Access, POBJECT_ATTRIBUTES Attributes)
{
    CheckName(Attributes, Access);
    Opens++;
    if (NT_SUCCESS(OpenStatus))
        *Handle = &Key;
    return OpenStatus;
}

NTSTATUS NTAPI
ZwCreateKey(PHANDLE Handle, ACCESS_MASK Access, POBJECT_ATTRIBUTES Attributes, ULONG Title, PUNICODE_STRING Class, ULONG Options,
            PULONG Disposition)
{
    CheckName(Attributes, Access);
    HOST_CHECK(Options == REG_OPTION_NON_VOLATILE);
    Creates++;
    if (NT_SUCCESS(CreateStatus))
        *Handle = &Key;
    return CreateStatus;
}

static VOID
Check(PNDIS6_DRIVER_BLOCK Driver, NTSTATUS Open, NTSTATUS Create, ULONG ExpectedCreates, BOOLEAN Success)
{
    NDIS_CONFIGURATION_OBJECT Config = {0};
    NDIS_HANDLE Handle = &Config;
    ULONG Used = HostPoolAllocations - HostPoolFrees;

    Config.NdisHandle = Driver;
    Opens = Creates = 0;
    OpenStatus = Open;
    CreateStatus = Create;
    HOST_CHECK((NdisOpenConfigurationEx(&Config, &Handle) == NDIS_STATUS_SUCCESS) == Success);
    HOST_CHECK(Opens == 1 && Creates == ExpectedCreates);
    if (Success)
    {
        PMINIPORT_CONFIGURATION_CONTEXT Context = Handle;

        HOST_CHECK(Context && Context->Handle == &Key && !Context->AdapterDefaults);
        ExFreePool(Context);
    }
    else
    {
        HOST_CHECK(!Handle);
    }
    HOST_CHECK(HostPoolAllocations - HostPoolFrees == Used);
}

int main(void)
{
    static NDIS6_DRIVER_BLOCK Driver;
    NDIS_CONFIGURATION_OBJECT Config = {0};
    NDIS_HANDLE Handle = &Key;

    Driver.Signature = NDIS6_DRIVER_BLOCK_SIGNATURE;
    RtlInitUnicodeString(&Driver.RegistryPath, L"\\Registry\\Machine\\System\\CurrentControlSet\\Services\\Test");
    Check(&Driver, STATUS_SUCCESS, STATUS_SUCCESS, 0, TRUE);
    Check(&Driver, STATUS_OBJECT_NAME_NOT_FOUND, STATUS_SUCCESS, 1, TRUE);
    Check(&Driver, STATUS_OBJECT_NAME_NOT_FOUND, STATUS_ACCESS_DENIED, 1, FALSE);
    Check(&Driver, STATUS_ACCESS_DENIED, STATUS_SUCCESS, 0, FALSE);
    Check(&Driver, STATUS_OBJECT_PATH_NOT_FOUND, STATUS_SUCCESS, 0, FALSE);

    Driver.RegistryPath.Length = MAXUSHORT - 1;
    Opens = Creates = 0;
    Config.NdisHandle = &Driver;
    HOST_CHECK(NdisOpenConfigurationEx(&Config, &Handle) != NDIS_STATUS_SUCCESS);
    HOST_CHECK(!Handle && !Opens && !Creates);
    return HOST_CHECK_DONE();
}
