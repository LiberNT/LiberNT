/*
 * PROJECT:     LiberNT USB Port Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Names that programs find a host controller and its root hub by
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "usbport.h"

/* A device without its interface works, only programs that look for it do not find it */
VOID
USBPORT_EnableInterface(
    _In_ PDEVICE_OBJECT PdoDevice,
    _Inout_ PUSBPORT_COMMON_DEVICE_EXTENSION CommonExtension,
    _In_ const GUID *InterfaceClass)
{
    PUNICODE_STRING Name = &CommonExtension->SymbolicLinkName;

    PAGED_CODE();

    if (!NT_SUCCESS(IoRegisterDeviceInterface(PdoDevice, InterfaceClass, NULL, Name)))
        return;

    if (!NT_SUCCESS(IoSetDeviceInterfaceState(Name, TRUE)))
    {
        RtlFreeUnicodeString(Name);
        return;
    }

    CommonExtension->IsInterfaceEnabled = TRUE;
    USBPORT_SetRegistryKeyValue(PdoDevice, FALSE, REG_SZ, L"SymbolicName", Name->Buffer, Name->Length);
}

VOID
USBPORT_DisableInterface(
    _Inout_ PUSBPORT_COMMON_DEVICE_EXTENSION CommonExtension)
{
    PAGED_CODE();

    if (!CommonExtension->IsInterfaceEnabled)
        return;

    CommonExtension->IsInterfaceEnabled = FALSE;
    (VOID)IoSetDeviceInterfaceState(&CommonExtension->SymbolicLinkName, FALSE); /* the name is given up either way */
    RtlFreeUnicodeString(&CommonExtension->SymbolicLinkName);
}

/* HCD0 to HCD9 and then HCDA: programs from before the interfaces try these names one after the other */
VOID
USBPORT_CreateLegacyLink(
    _In_ PDEVICE_OBJECT FdoDevice)
{
    PUSBPORT_DEVICE_EXTENSION FdoExtension = FdoDevice->DeviceExtension;
    PUNICODE_STRING Link = &FdoExtension->DosDeviceSymbolicName;
    ULONG Number = FdoExtension->FdoNameNumber;
    WCHAR LinkBuffer[] = L"\\DosDevices\\HCDn";
    WCHAR DeviceBuffer[32];
    UNICODE_STRING DeviceName, LinkName;

    PAGED_CODE();

    RtlStringCbPrintfW(DeviceBuffer, sizeof(DeviceBuffer), L"\\Device\\USBFDO-%lu", Number);
    RtlInitUnicodeString(&DeviceName, DeviceBuffer);

    LinkBuffer[RTL_NUMBER_OF(LinkBuffer) - 2] = (WCHAR)(Number < 10 ? L'0' + Number : L'A' + Number - 10);
    RtlInitUnicodeString(&LinkName, LinkBuffer);

    Link->Buffer = ExAllocatePoolWithTag(PagedPool, sizeof(LinkBuffer), USB_PORT_TAG);
    if (!Link->Buffer)
        return;

    Link->Length = 0;
    Link->MaximumLength = sizeof(LinkBuffer);
    RtlCopyUnicodeString(Link, &LinkName);

    if (NT_SUCCESS(IoCreateSymbolicLink(Link, &DeviceName)))
    {
        InterlockedOr((PLONG)&FdoExtension->Flags, USBPORT_FLAG_DOS_SYMBOLIC_NAME);
        return;
    }

    ExFreePoolWithTag(Link->Buffer, USB_PORT_TAG);
    RtlZeroMemory(Link, sizeof(*Link));
}

VOID
USBPORT_DeleteLegacyLink(
    _Inout_ PUSBPORT_DEVICE_EXTENSION FdoExtension)
{
    PUNICODE_STRING Link = &FdoExtension->DosDeviceSymbolicName;

    PAGED_CODE();

    if (!(FdoExtension->Flags & USBPORT_FLAG_DOS_SYMBOLIC_NAME))
        return;

    InterlockedAnd((PLONG)&FdoExtension->Flags, ~USBPORT_FLAG_DOS_SYMBOLIC_NAME);
    IoDeleteSymbolicLink(Link);
    ExFreePoolWithTag(Link->Buffer, USB_PORT_TAG);
    RtlZeroMemory(Link, sizeof(*Link));
}
