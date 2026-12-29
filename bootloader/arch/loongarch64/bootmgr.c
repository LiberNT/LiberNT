/*
 * PROJECT:     LiberNT boot loader
 * LICENSE:     GPL-3.0 (https://spdx.org/licenses/GPL-3.0)
 * PURPOSE:     Start the LoongArch64 OS loader from the boot manager's own volume
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "firmware.h"

static EFI_GUID DevicePathGuid = EFI_DEVICE_PATH_PROTOCOL_GUID;
static const CHAR16 LoaderName[] = L"\\EFI\\LiberNT\\Boot\\winload.efi";

static EFI_STATUS
BlStartLoader(EFI_HANDLE Parent, EFI_SYSTEM_TABLE *System, EFI_HANDLE Device)
{
    EFI_BOOT_SERVICES *Boot = System->BootServices;
    EFI_DEVICE_PATH_PROTOCOL *DevicePath, *Node, *Path, *File;
    EFI_HANDLE Child = NULL;
    const UINTN FileSize = sizeof(*File) + sizeof(LoaderName);
    UINTN Prefix = 0;
    EFI_STATUS Status, FreeStatus;

    Status = Boot->HandleProtocol(Device, &DevicePathGuid, (VOID **)&DevicePath);
    if (EFI_ERROR(Status))
        return Status;

    if (!DevicePath)
        return EFI_NOT_FOUND;

    Node = DevicePath;
    while (!IsDevicePathEndType(Node))
    {
        UINTN Size = Node->Length[0] | ((UINTN)Node->Length[1] << 8);
        if (Size < sizeof(*Node) || Size > MAX_ADDRESS - Prefix ||
            Size > MAX_ADDRESS - (UINTN)Node)
        {
            return EFI_COMPROMISED_DATA;
        }
        Prefix += Size;
        Node = (EFI_DEVICE_PATH_PROTOCOL *)((UINT8 *)Node + Size);
    }

    if (!IsDevicePathEnd(Node) || Node->Length[0] != sizeof(*Node) || Node->Length[1] ||
        Prefix > MAX_ADDRESS - FileSize - sizeof(*Node))
    {
        return EFI_COMPROMISED_DATA;
    }

    Status = Boot->AllocatePool(EfiLoaderData, Prefix + FileSize + sizeof(*Node), (VOID **)&Path);
    if (EFI_ERROR(Status))
        return Status;

    Boot->CopyMem(Path, DevicePath, Prefix);
    File = (EFI_DEVICE_PATH_PROTOCOL *)((UINT8 *)Path + Prefix);
    File->Type = MEDIA_DEVICE_PATH;
    File->SubType = MEDIA_FILEPATH_DP;
    File->Length[0] = (UINT8)FileSize;
    File->Length[1] = (UINT8)(FileSize >> 8);
    Boot->CopyMem(File + 1, (VOID *)LoaderName, sizeof(LoaderName));
    Boot->CopyMem((UINT8 *)File + FileSize, Node, sizeof(*Node));

    Status = Boot->LoadImage(0, Parent, Path, NULL, 0, &Child);
    FreeStatus = Boot->FreePool(Path);
    if (EFI_ERROR(Status))
    {
        if (Status == EFI_SECURITY_VIOLATION && Child)
            Boot->UnloadImage(Child);
        return Status;
    }
    if (EFI_ERROR(FreeStatus))
    {
        Boot->UnloadImage(Child);
        return FreeStatus;
    }

    BlPrint(System, L"LA64 StartImage \\EFI\\LiberNT\\Boot\\winload.efi\r\n");
    return Boot->StartImage(Child, NULL, NULL);
}

EFI_STATUS
EFIAPI
EfiMain(EFI_HANDLE Handle, EFI_SYSTEM_TABLE *System)
{
    EFI_LOADED_IMAGE_PROTOCOL *Image;
    EFI_STATUS Status;

    Status = BlCheckImage(Handle, System, &Image);
    if (EFI_ERROR(Status))
        return Status;

    BlPrint(System, L"LA64 bootmgr LiberNT base=");
    BlPrintHex(System, (UINTN)Image->ImageBase);
    BlPrint(System, L"\r\n");
    Status = BlStartLoader(Handle, System, Image->DeviceHandle);
    if (EFI_ERROR(Status))
    {
        BlPrint(System, L"LA64 ERROR winload status=");
        BlPrintHex(System, Status);
        BlPrint(System, L"\r\n");
    }
    else
    {
        BlPrint(System, L"LA64 winload returned successfully\r\n");
    }

    return Status;
}
