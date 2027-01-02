/*
 * PROJECT:     LiberNT Special Administration Console Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Description of the machine for the console and the blue screen
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "sacdrv.h"
#include "registry.h"

#include <ntstrsafe.h>

#define MACHINE_INFO_BEGIN  L"<machine-info>\r\n"
#define MACHINE_INFO_END    L"</machine-info>\r\n"
#define MACHINE_INFO_FORMAT L"<%ws>%ws</%ws>\r\n"
#define BLUE_SCREEN_NAME    "MACHINEINFO"

typedef struct _SAC_MACHINE_ELEMENT
{
    ULONG Offset;
    PCWSTR Name;
} SAC_MACHINE_ELEMENT;

static const SAC_MACHINE_ELEMENT MachineElements[] =
{
    { FIELD_OFFSET(SAC_MACHINE_INFO, MachineName), L"name" },
    { FIELD_OFFSET(SAC_MACHINE_INFO, MachineGuid), L"guid" },
    { FIELD_OFFSET(SAC_MACHINE_INFO, ProcessorArchitecture), L"processor-architecture" },
    { FIELD_OFFSET(SAC_MACHINE_INFO, MajorVersion), L"os-version" },
    { FIELD_OFFSET(SAC_MACHINE_INFO, BuildNumber), L"os-build-number" },
    { FIELD_OFFSET(SAC_MACHINE_INFO, ProductType), L"os-product" },
    { FIELD_OFFSET(SAC_MACHINE_INFO, ServicePack), L"os-service-pack" },
};

static PSAC_MACHINE_INFO MachineInformation;

static
PWCHAR *
MachineString(
    _In_ PSAC_MACHINE_INFO Information,
    _In_ ULONG Element)
{
    return (PWCHAR *)((PUCHAR)Information + MachineElements[Element].Offset);
}

static
NTSTATUS
SetString(
    _Out_ PWCHAR *String,
    _In_ PCWSTR Text)
{
    SIZE_T Size = (wcslen(Text) + 1) * sizeof(WCHAR);

    *String = SacAllocatePool(Size, GLOBAL_BLOCK_TAG);
    if (!*String)
        return STATUS_NO_MEMORY;

    RtlCopyMemory(*String, Text, Size);
    return STATUS_SUCCESS;
}

static
NTSTATUS
SetStringFromMessage(
    _Out_ PWCHAR *String,
    _In_ ULONG MessageIndex)
{
    PCWSTR Text = GetMessage(MessageIndex);

    return Text ? SetString(String, Text) : STATUS_SUCCESS;
}

static
NTSTATUS
SetStringFromRegistry(
    _Out_ PWCHAR *String,
    _In_ PCWSTR KeyName,
    _In_ PCWSTR ValueName)
{
    PKEY_VALUE_PARTIAL_INFORMATION Value;
    NTSTATUS Status;

    if (!NT_SUCCESS(SacQueryRegistryValue(KeyName, ValueName, &Value)))
        return STATUS_SUCCESS;

    Status = SetString(String, (PCWSTR)Value->Data);
    SacFreePool(Value);
    return Status;
}

static
NTSTATUS
SetStringFromVersion(
    _Out_ PWCHAR *String,
    _In_ ULONG Major,
    _In_ ULONG Minor)
{
    WCHAR Text[sizeof("4294967295.4294967295")];

    RtlStringCbPrintfW(Text, sizeof(Text), L"%lu.%lu", Major, Minor);
    return SetString(String, Text);
}

static
BOOLEAN
IsSetupInProgress(VOID)
{
    PKEY_VALUE_PARTIAL_INFORMATION Value;
    ULONG InProgress;

    if (!NT_SUCCESS(SacQueryRegistryValue(L"\\Registry\\Machine\\System\\Setup", L"SystemSetupInProgress", &Value)))
        return FALSE;

    RtlCopyMemory(&InProgress, Value->Data, sizeof(InProgress));
    SacFreePool(Value);
    return InProgress != 0;
}

static
NTSTATUS
QueryMachineGuid(
    _Out_ PWCHAR *String)
{
    WCHAR Text[sizeof("00000000-0000-0000-0000-000000000000")];
    GUID Guid = { 0 };
    SIZE_T Size = sizeof(Guid);

    if (!NT_SUCCESS(HeadlessDispatch(HeadlessCmdQueryGUID, NULL, 0, &Guid, &Size)))
        return STATUS_SUCCESS;

    RtlStringCbPrintfW(Text,
                       sizeof(Text),
                       L"%08lx-%04x-%04x-%02x%02x-%02x%02x%02x%02x%02x%02x",
                       Guid.Data1,
                       Guid.Data2,
                       Guid.Data3,
                       Guid.Data4[0],
                       Guid.Data4[1],
                       Guid.Data4[2],
                       Guid.Data4[3],
                       Guid.Data4[4],
                       Guid.Data4[5],
                       Guid.Data4[6],
                       Guid.Data4[7]);
    return SetString(String, Text);
}

static
ULONG
GetEditionMessage(VOID)
{
    /* TODO: names for the server, IoT and Nano editions */
    if (ExVerifySuite(DataCenter))
        return SAC_DATACENTER_SUITE_MSG;

    if (ExVerifySuite(EmbeddedNT))
        return SAC_EMBEDDED_SUITE_MSG;

    if (ExVerifySuite(Enterprise))
        return SAC_ENTERPRISE_SUITE_MSG;

    return SAC_NO_SUITE_MSG;
}

static
NTSTATUS
QueryMachineInformation(
    _Inout_ PSAC_MACHINE_INFO Information)
{
    RTL_OSVERSIONINFOEXW Version = { sizeof(Version) };
    WCHAR Build[sizeof("4294967295")];
    NTSTATUS Status;

    Status = RtlGetVersion((PRTL_OSVERSIONINFOW)&Version);
    if (!NT_SUCCESS(Status))
        return Status;

    if (IsSetupInProgress())
    {
        Status = SetStringFromMessage(&Information->MachineName, SAC_UNINITIALIZED_MSG);
    }
    else
    {
        Status = SetStringFromRegistry(&Information->MachineName,
                                       L"\\Registry\\Machine\\System\\CurrentControlSet\\Control\\ComputerName\\ComputerName",
                                       L"ComputerName");
    }

    if (NT_SUCCESS(Status))
        Status = QueryMachineGuid(&Information->MachineGuid);

    if (NT_SUCCESS(Status))
    {
        Status = SetStringFromRegistry(&Information->ProcessorArchitecture,
                                       L"\\Registry\\Machine\\System\\CurrentControlSet\\Control\\Session Manager\\Environment",
                                       L"PROCESSOR_ARCHITECTURE");
    }

    if (NT_SUCCESS(Status))
        Status = SetStringFromVersion(&Information->MajorVersion, Version.dwMajorVersion, Version.dwMinorVersion);

    if (NT_SUCCESS(Status))
    {
        RtlStringCbPrintfW(Build, sizeof(Build), L"%lu", Version.dwBuildNumber);
        Status = SetString(&Information->BuildNumber, Build);
    }

    if (NT_SUCCESS(Status))
        Status = SetStringFromMessage(&Information->ProductType, GetEditionMessage());

    if (!NT_SUCCESS(Status))
        return Status;

    if (Version.wServicePackMajor == 0)
        return SetStringFromMessage(&Information->ServicePack, SAC_NO_DATA_MSG);

    return SetStringFromVersion(&Information->ServicePack, Version.wServicePackMajor, Version.wServicePackMinor);
}

VOID
NTAPI
InitializeMachineInformation(VOID)
{
    NTSTATUS Status;

    if (MachineInformation)
        return;

    MachineInformation = SacAllocatePool(sizeof(*MachineInformation), GLOBAL_BLOCK_TAG);
    if (!MachineInformation)
        return;

    Status = QueryMachineInformation(MachineInformation);
    if (!NT_SUCCESS(Status))
    {
        SAC_DBG(SAC_DBG_MACHINE, "No machine information, status 0x%x\n", Status);
        FreeMachineInformation();
    }
}

VOID
NTAPI
FreeMachineInformation(VOID)
{
    ULONG i;

    if (!MachineInformation)
        return;

    for (i = 0; i < RTL_NUMBER_OF(MachineElements); i++)
    {
        PWCHAR *String = MachineString(MachineInformation, i);

        if (*String)
            SacFreePool(*String);
    }

    SacFreePool(MachineInformation);
}

NTSTATUS
NTAPI
TranslateMachineInformationXML(
    _Out_ PWCHAR *Buffer,
    _In_opt_ PWCHAR ExtraData)
{
    size_t Characters = RTL_NUMBER_OF(MACHINE_INFO_BEGIN) + RTL_NUMBER_OF(MACHINE_INFO_END) - 1;
    PWCHAR Strings[RTL_NUMBER_OF(MachineElements)] = { NULL };
    PWCHAR Next;
    ULONG i;

    for (i = 0; MachineInformation && i < RTL_NUMBER_OF(MachineElements); i++)
    {
        Strings[i] = *MachineString(MachineInformation, i);
        if (Strings[i])
            Characters += wcslen(Strings[i]) + 2 * wcslen(MachineElements[i].Name) + wcslen(L"<></>\r\n");
    }

    if (ExtraData)
        Characters += wcslen(ExtraData);

    *Buffer = SacAllocatePool(Characters * sizeof(WCHAR), GLOBAL_BLOCK_TAG);
    if (!*Buffer)
        return STATUS_NO_MEMORY;

    RtlStringCchCopyExW(*Buffer, Characters, MACHINE_INFO_BEGIN, &Next, &Characters, 0);

    for (i = 0; i < RTL_NUMBER_OF(MachineElements); i++)
    {
        PCWSTR Name = MachineElements[i].Name;

        if (Strings[i])
            RtlStringCchPrintfExW(Next, Characters, &Next, &Characters, 0, MACHINE_INFO_FORMAT, Name, Strings[i], Name);
    }

    if (ExtraData)
        RtlStringCchCopyExW(Next, Characters, ExtraData, &Next, &Characters, 0);

    return RtlStringCchCopyW(Next, Characters, MACHINE_INFO_END);
}

NTSTATUS
NTAPI
RegisterBlueScreenMachineInformation(VOID)
{
    PHEADLESS_CMD_SET_BLUE_SCREEN_DATA Data;
    SIZE_T Length, Size, i;
    NTSTATUS Status;
    PWCHAR Xml;

    Status = TranslateMachineInformationXML(&Xml, NULL);
    if (!NT_SUCCESS(Status))
        return Status;

    Length = wcslen(Xml);
    Size = sizeof(*Data) + sizeof(BLUE_SCREEN_NAME) + Length + sizeof(ANSI_NULL);

    Data = SacAllocatePool(Size, GLOBAL_BLOCK_TAG);
    if (Data)
    {
        Data->ValueIndex = sizeof(BLUE_SCREEN_NAME);
        RtlCopyMemory(Data->Data, BLUE_SCREEN_NAME, sizeof(BLUE_SCREEN_NAME));

        for (i = 0; i <= Length; i++)
            Data->Data[Data->ValueIndex + i] = (UCHAR)Xml[i];

        Status = HeadlessDispatch(HeadlessCmdSetBlueScreenData, Data, Size, NULL, NULL);
        SacFreePool(Data);
    }
    else
    {
        Status = STATUS_NO_MEMORY;
    }

    SacFreePool(Xml);
    return Status;
}
