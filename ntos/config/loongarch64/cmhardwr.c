/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-3.0 (https://spdx.org/licenses/GPL-3.0)
 * PURPOSE:     LoongArch64 processor description in the hardware registry
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntoskrnl.h>
#define NDEBUG
#include <debug.h>

static
ULONG
CmpLaCpucfg(_In_ ULONG Word)
{
    ULONG_PTR Value;

    __asm__ __volatile__("cpucfg %0, %1" : "=r"(Value) : "r"((ULONG_PTR)Word));
    return (ULONG)Value;
}

static
VOID
CmpLaSetString(_In_ HANDLE KeyHandle, _In_ PCWSTR Name, _In_ PCWSTR Value)
{
    UNICODE_STRING ValueName;
    NTSTATUS Status;

    RtlInitUnicodeString(&ValueName, Name);
    Status = NtSetValueKey(KeyHandle, &ValueName, 0, REG_SZ, (PVOID)Value,
                           (ULONG)((wcslen(Value) + 1) * sizeof(WCHAR)));
    if (!NT_SUCCESS(Status))
        DPRINT1("LA64: failed to set %S: 0x%lx\n", Name, Status);
}

static
VOID
CmpLaSetDword(_In_ HANDLE KeyHandle, _In_ PCWSTR Name, _In_ ULONG Value)
{
    UNICODE_STRING ValueName;

    RtlInitUnicodeString(&ValueName, Name);
    NtSetValueKey(KeyHandle, &ValueName, 0, REG_DWORD, &Value, sizeof(Value));
}

static
BOOLEAN
CmpLaUsableString(_In_z_ PCSTR Value)
{
    while (*Value == ' ')
        ++Value;
    return *Value != ANSI_NULL;
}

NTSTATUS
NTAPI
CmpInitializeMachineDependentConfiguration(_In_ PLOADER_PARAMETER_BLOCK LoaderBlock)
{
    USHORT IndexTable[MaximumType + 1] = {0};
    CONFIGURATION_COMPONENT_DATA ConfigData;
    OBJECT_ATTRIBUTES ObjectAttributes;
    UNICODE_STRING KeyName;
    HANDLE SystemHandle, KeyHandle;
    CHAR SmbiosManufacturer[64];
    CHAR SmbiosVersion[64];
    CHAR Identifier[64];
    WCHAR VendorName[64];
    WCHAR ProcessorName[64];
    ULONG Processor, Disposition, Prid = CmpLaCpucfg(0);
    NTSTATUS Status;

    RtlInitUnicodeString(&KeyName, L"\\Registry\\Machine\\Hardware\\Description\\System");
    InitializeObjectAttributes(&ObjectAttributes, &KeyName, OBJ_CASE_INSENSITIVE, NULL, NULL);
    Status = NtOpenKey(&SystemHandle, KEY_READ | KEY_WRITE, &ObjectAttributes);
    if (!NT_SUCCESS(Status))
        return Status;

    RtlInitUnicodeString(&KeyName, L"CentralProcessor");
    InitializeObjectAttributes(&ObjectAttributes, &KeyName, OBJ_CASE_INSENSITIVE, SystemHandle, NULL);
    Status = NtCreateKey(&KeyHandle, KEY_READ | KEY_WRITE, &ObjectAttributes, 0, NULL, REG_OPTION_VOLATILE,
                         &Disposition);
    if (!NT_SUCCESS(Status))
    {
        NtClose(SystemHandle);
        return Status;
    }
    NtClose(KeyHandle);
    if (Disposition != REG_CREATED_NEW_KEY)
    {
        NtClose(SystemHandle);
        return STATUS_SUCCESS;
    }

    CmpGetSmbiosProcessorStrings(LoaderBlock, SmbiosManufacturer, sizeof(SmbiosManufacturer), SmbiosVersion,
                                 sizeof(SmbiosVersion));
    if (CmpLaUsableString(SmbiosManufacturer))
        RtlStringCbPrintfW(VendorName, sizeof(VendorName), L"%hs", SmbiosManufacturer);
    else
        RtlStringCbCopyW(VendorName, sizeof(VendorName), L"LoongArch");
    if (CmpLaUsableString(SmbiosVersion))
        RtlStringCbPrintfW(ProcessorName, sizeof(ProcessorName), L"%hs", SmbiosVersion);
    else
        RtlStringCbPrintfW(ProcessorName, sizeof(ProcessorName), L"LoongArch64 processor %08lx", Prid);

    CmpConfigurationData = ExAllocatePoolWithTag(PagedPool, CmpConfigurationAreaSize, TAG_CM);
    if (!CmpConfigurationData)
    {
        NtClose(SystemHandle);
        return STATUS_INSUFFICIENT_RESOURCES;
    }

    for (Processor = 0; Processor < (ULONG)KeNumberProcessors; Processor++)
    {
        RtlZeroMemory(&ConfigData, sizeof(ConfigData));
        ConfigData.ComponentEntry.Class = ProcessorClass;
        ConfigData.ComponentEntry.Type = CentralProcessor;
        ConfigData.ComponentEntry.Key = Processor;
        ConfigData.ComponentEntry.AffinityMask = AFFINITY_MASK(Processor);
        RtlStringCbPrintfA(Identifier, sizeof(Identifier), "LoongArch64 PRID %08lx", Prid);
        ConfigData.ComponentEntry.Identifier = Identifier;
        ConfigData.ComponentEntry.IdentifierLength = (ULONG)strlen(Identifier) + 1;

        Status = CmpInitializeRegistryNode(&ConfigData, SystemHandle, &KeyHandle, InterfaceTypeUndefined,
                                           0xFFFFFFFF, IndexTable);
        if (!NT_SUCCESS(Status))
        {
            ExFreePoolWithTag(CmpConfigurationData, TAG_CM);
            NtClose(SystemHandle);
            return Status;
        }

        CmpLaSetString(KeyHandle, L"VendorIdentifier", VendorName);
        CmpLaSetString(KeyHandle, L"ProcessorNameString", ProcessorName);
        CmpLaSetDword(KeyHandle, L"FeatureSet", CmpLaCpucfg(2));
        if (KiProcessorBlock[Processor]->MHz)
            CmpLaSetDword(KeyHandle, L"~MHz", KiProcessorBlock[Processor]->MHz);
        NtClose(KeyHandle);
    }

    ExFreePoolWithTag(CmpConfigurationData, TAG_CM);
    NtClose(SystemHandle);
    return STATUS_SUCCESS;
}
