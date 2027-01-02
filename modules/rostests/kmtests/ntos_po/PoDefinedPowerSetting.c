/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A power setting defined in the registry reaches a kernel callback with the value of its active index
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <kmt_test.h>

static const GUID WirelessPowerSavingMode = {0x12bbebe6, 0x58d6, 0x4636, {0x95, 0xbb, 0x32, 0x17, 0xef, 0x86, 0x7c, 0x1a}};

static const GUID WirelessPowerSavingModes[] =
{
    {0xc1ab164f, 0x834f, 0x463d, {0x85, 0x44, 0xa4, 0x0e, 0x93, 0xab, 0x54, 0x72}},
    {0x787cbccb, 0xcd4b, 0x4776, {0x8b, 0xe5, 0x5f, 0x8a, 0xe4, 0x72, 0x6f, 0x2b}},
    {0x6728e412, 0x40d1, 0x4ab0, {0x8d, 0x15, 0xf3, 0xc5, 0x6f, 0x30, 0x3e, 0xb5}},
    {0xe012dc0f, 0x8397, 0x46b5, {0xa0, 0x60, 0x0d, 0xe8, 0x4f, 0x96, 0x38, 0x8e}}
};

typedef struct _DEFINED_SETTING_CONTEXT
{
    KEVENT Called;
    volatile LONG Calls;
    ULONG Length;
    GUID Value;
} DEFINED_SETTING_CONTEXT, *PDEFINED_SETTING_CONTEXT;

static
NTSTATUS
NTAPI
DefinedSettingCallback(
    _In_ LPCGUID SettingGuid,
    _In_reads_bytes_(ValueLength) PVOID Value,
    _In_ ULONG ValueLength,
    _Inout_opt_ PVOID Context)
{
    PDEFINED_SETTING_CONTEXT Setting = Context;

    ok_irql(PASSIVE_LEVEL);
    ok(Setting != NULL, "no context\n");
    if (Setting == NULL)
        return STATUS_INVALID_PARAMETER;
    ok(RtlCompareMemory(SettingGuid, &WirelessPowerSavingMode, sizeof(GUID)) == sizeof(GUID), "callback for another setting\n");
    Setting->Length = ValueLength;
    if (Value != NULL && ValueLength == sizeof(GUID))
        RtlCopyMemory(&Setting->Value, Value, sizeof(GUID));
    InterlockedIncrement(&Setting->Calls);
    KeSetEvent(&Setting->Called, IO_NO_INCREMENT, FALSE);
    return STATUS_SUCCESS;
}

START_TEST(PoDefinedPowerSetting)
{
    UNICODE_STRING KeyName = RTL_CONSTANT_STRING(L"\\Registry\\Machine\\SYSTEM\\CurrentControlSet\\Control\\Power\\PowerSettings"
                                                 L"\\19cbb8fa-5279-450e-9fac-8a3d5fedd0c1\\12bbebe6-58d6-4636-95bb-3217ef867c1a");
    OBJECT_ATTRIBUTES Attributes;
    HANDLE Key;
    DEFINED_SETTING_CONTEXT Context;
    PVOID Handle = NULL;
    NTSTATUS Status;
    ULONG Index;
    BOOLEAN Defined;
    BOOLEAN Known = FALSE;

    InitializeObjectAttributes(&Attributes, &KeyName, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, NULL, NULL);
    Status = ZwOpenKey(&Key, KEY_QUERY_VALUE, &Attributes);
    Defined = NT_SUCCESS(Status);
    if (Defined)
        ZwClose(Key);
    else if (Status != STATUS_OBJECT_NAME_NOT_FOUND && Status != STATUS_OBJECT_PATH_NOT_FOUND)
    {
        ok(FALSE, "Could not open %wZ, status 0x%08lx\n", &KeyName, Status);
        return;
    }

    RtlZeroMemory(&Context, sizeof(Context));
    KeInitializeEvent(&Context.Called, NotificationEvent, FALSE);
    Status = PoRegisterPowerSettingCallback(NULL, &WirelessPowerSavingMode, DefinedSettingCallback, &Context, &Handle);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return;
    ok(Handle != NULL, "no registration handle\n");

    if (Defined)
        KeWaitForSingleObject(&Context.Called, Executive, KernelMode, FALSE, NULL);
    ok_eq_long(Context.Calls, Defined ? 1 : 0);
    if (!skip(Defined, "Wireless Power Saving Mode is not defined, no initial value to check\n"))
    {
        ok_eq_ulong(Context.Length, sizeof(GUID));
        for (Index = 0; Index < RTL_NUMBER_OF(WirelessPowerSavingModes); Index++)
        {
            if (RtlCompareMemory(&Context.Value, &WirelessPowerSavingModes[Index], sizeof(GUID)) == sizeof(GUID))
                Known = TRUE;
        }
        ok(Known, "the value is none of the setting's possible values\n");
    }

    if (Handle != NULL)
    {
        Status = PoUnregisterPowerSettingCallback(Handle);
        ok_eq_hex(Status, STATUS_SUCCESS);
    }
}
