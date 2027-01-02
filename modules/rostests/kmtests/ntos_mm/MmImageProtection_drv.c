/*
 * PROJECT:     LiberNT Kernel-Mode Tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Exercise the text, data and INIT sections of a demand-loaded driver
 * COPYRIGHT:   Copyright 2026 xor2003 <xor2003@users.noreply.github.com>
 */

#include <ntifs.h>
#include <ndk/section_attribs.h>

static volatile ULONG ImageValue = 41;

static DECLSPEC_NOINLINE ULONG
ReadImageValue(VOID)
{
    return ImageValue;
}

static CODE_SEG("INIT") DECLSPEC_NOINLINE VOID
InitializeImageValue(VOID)
{
    ++ImageValue;
}

static VOID NTAPI
UnloadImage(_In_ PDRIVER_OBJECT DriverObject)
{
    UNREFERENCED_PARAMETER(DriverObject);
}

DRIVER_INITIALIZE DriverEntry;

NTSTATUS NTAPI
DriverEntry(_In_ PDRIVER_OBJECT DriverObject, _In_ PUNICODE_STRING RegistryPath)
{
    UNREFERENCED_PARAMETER(RegistryPath);
    InitializeImageValue();
    if (ReadImageValue() != 42)
        return STATUS_DATA_ERROR;
    DriverObject->DriverUnload = UnloadImage;
    return STATUS_SUCCESS;
}
