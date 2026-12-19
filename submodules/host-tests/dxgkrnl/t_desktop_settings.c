/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Exercise the registry defaults used when a display adapter starts
 * COPYRIGHT:   Copyright 2026 Vivyy <21315274+enginelesscc@users.noreply.github.com>
 */

#include "drivers/directx/dxgkrnl/display.c"
#include <hostrt.h>

/* A registry key: its DWORD values by name, how often it was written, and which write fails */
typedef struct
{
    WCHAR Name[64];
    USHORT Length;
    ULONG Data;
} VALUE;

typedef struct
{
    VALUE Values[16];
    ULONG Count, Writes;
    ULONG FailWrite;
    NTSTATUS QueryError;
} KEY;

static VALUE *FindName(KEY *Key, PCUNICODE_STRING Name)
{
    ULONG i;

    for (i = 0; i < Key->Count; ++i)
    {
        if (Key->Values[i].Length == Name->Length && RtlCompareMemory(Key->Values[i].Name, Name->Buffer, Name->Length) == Name->Length)
            return &Key->Values[i];
    }
    return NULL;
}

static VALUE *FindValue(KEY *Key, PCWSTR Name)
{
    UNICODE_STRING String;

    RtlInitUnicodeString(&String, Name);
    return FindName(Key, &String);
}

NTSTATUS NTAPI ZwSetValueKey(HANDLE KeyHandle, PUNICODE_STRING ValueName, ULONG TitleIndex, ULONG Type, PVOID Data, ULONG DataSize)
{
    KEY *Key = KeyHandle;
    VALUE *Value = FindName(Key, ValueName);

    HOST_CHECK(TitleIndex == 0 && Type == REG_DWORD && DataSize == sizeof(ULONG));
    if (++Key->Writes == Key->FailWrite)
        return STATUS_UNSUCCESSFUL;
    if (!Value)
    {
        HOST_CHECK(Key->Count < RTL_NUMBER_OF(Key->Values) && ValueName->Length < sizeof(Value->Name));
        Value = &Key->Values[Key->Count++];
        RtlCopyMemory(Value->Name, ValueName->Buffer, ValueName->Length);
        Value->Length = ValueName->Length;
    }
    Value->Data = *(PULONG)Data;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ZwQueryValueKey(HANDLE KeyHandle, PUNICODE_STRING ValueName, KEY_VALUE_INFORMATION_CLASS KeyValueInformationClass,
                               PVOID KeyValueInformation, ULONG Length, PULONG ResultLength)
{
    KEY *Key = KeyHandle;

    HOST_CHECK(KeyValueInformationClass == KeyValuePartialInformation && !KeyValueInformation && !Length && ResultLength);
    if (Key->QueryError)
        return Key->QueryError;
    if (!FindName(Key, ValueName))
        return STATUS_OBJECT_NAME_NOT_FOUND;
    *ResultLength = sizeof(ULONG) * 4;
    return STATUS_BUFFER_TOO_SMALL;
}

int main(void)
{
    static DXGKRNL_ADAPTER Adapter;
    static KEY Key, Repaired;
    ULONG Writes, Failure;

    KeInitializeMutex(&Adapter.VidPnMutex, 0);
    Adapter.CommittedWidth = 1280;
    Adapter.CommittedHeight = 800;
    Adapter.PostDisplayWidth = 1920;
    Adapter.PostDisplayHeight = 1080;
    HOST_CHECK(DxgkpDisplaySeedDesktopSettings(&Adapter, &Key, FALSE) == STATUS_SUCCESS);
    HOST_CHECK(Key.Count == 12);
    HOST_CHECK(FindValue(&Key, L"DefaultSettings.XResolution")->Data == 1280);
    HOST_CHECK(FindValue(&Key, L"DefaultSettings.YResolution")->Data == 800);
    HOST_CHECK(FindValue(&Key, L"Attach.ToDesktop")->Data == 1);

    /* Values already there are kept */
    FindValue(&Key, L"DefaultSettings.XResolution")->Data = 1024;
    FindValue(&Key, L"Attach.RelativeX")->Data = 256;
    FindValue(&Key, L"Attach.ToDesktop")->Data = 0;
    Writes = Key.Writes;
    HOST_CHECK(DxgkpDisplaySeedDesktopSettings(&Adapter, &Key, TRUE) == STATUS_SUCCESS);
    HOST_CHECK(Key.Writes == Writes);
    HOST_CHECK(FindValue(&Key, L"DefaultSettings.XResolution")->Data == 1024);
    HOST_CHECK(FindValue(&Key, L"Attach.RelativeX")->Data == 256);
    HOST_CHECK(FindValue(&Key, L"Attach.ToDesktop")->Data == 0);

    /* A write that fails part way is completed by the next start */
    for (Failure = 1; Failure <= 12; ++Failure)
    {
        RtlZeroMemory(&Repaired, sizeof(Repaired));
        Repaired.FailWrite = Failure;
        HOST_CHECK(DxgkpDisplaySeedDesktopSettings(&Adapter, &Repaired, FALSE) == STATUS_UNSUCCESSFUL);
        HOST_CHECK(Repaired.Count == Failure - 1);
        Repaired.FailWrite = 0;
        HOST_CHECK(DxgkpDisplaySeedDesktopSettings(&Adapter, &Repaired, TRUE) == STATUS_SUCCESS);
        HOST_CHECK_MSG(Repaired.Count == 12 && Repaired.Writes == 13, "failure at write %u: %u values after %u writes", Failure, Repaired.Count, Repaired.Writes);
        HOST_CHECK(FindValue(&Repaired, L"DefaultSettings.VRefresh")->Data == 60);
        HOST_CHECK(FindValue(&Repaired, L"Attach.ToDesktop")->Data == 1);
    }

    /* A display the firmware did not start is not stored as one that the user took off the desktop */
    Adapter.PostDisplayWidth = Adapter.PostDisplayHeight = 0;
    RtlZeroMemory(&Repaired, sizeof(Repaired));
    HOST_CHECK(DxgkpDisplaySeedDesktopSettings(&Adapter, &Repaired, FALSE) == STATUS_SUCCESS);
    HOST_CHECK(Repaired.Count == 11);
    HOST_CHECK(FindValue(&Repaired, L"Attach.ToDesktop") == NULL);
    Adapter.PostDisplayWidth = 1920;
    Adapter.PostDisplayHeight = 1080;

    /* A key that cannot be read is left alone */
    Key.QueryError = STATUS_UNSUCCESSFUL;
    HOST_CHECK(DxgkpDisplaySeedDesktopSettings(&Adapter, &Key, TRUE) == STATUS_UNSUCCESSFUL);
    HOST_CHECK(Key.Writes == Writes);
    HOST_CHECK(FindValue(&Key, L"Attach.ToDesktop")->Data == 0);
    return HOST_CHECK_DONE();
}
