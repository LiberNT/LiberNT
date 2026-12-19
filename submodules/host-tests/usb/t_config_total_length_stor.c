/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     USB drivers keep a configuration descriptor only when its total length fits what they read
 * COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>
 */

#include "drivers/usb/usbstor/descriptor.c"
#include <hostrt.h>
#include "usbdescmodel.h"

PVOID AllocateItem(IN POOL_TYPE PoolType, IN ULONG ItemSize) { (void)PoolType; return Allocate(ItemSize); }
VOID FreeItem(IN PVOID Item) { Release(Item); }
NTSTATUS USBSTOR_SyncUrbRequest(IN PDEVICE_OBJECT DeviceObject, OUT PURB UrbRequest) { (void)DeviceObject; return AnswerUrb(UrbRequest); }

int main(void)
{
    ULONG i;

    for (i = 0; i < RTL_NUMBER_OF(Cases); i++)
    {
        static FDO_DEVICE_EXTENSION Extension;
        static DEVICE_OBJECT Object, Lower;
        NTSTATUS Status;

        RtlZeroMemory(&Extension, sizeof(Extension));
        Extension.LowerDeviceObject = &Lower;
        Object.DeviceExtension = &Extension;
        Start(i);
        Status = USBSTOR_GetDescriptors(&Object);
        CheckKept(Status, Extension.ConfigurationDescriptor, Cases[i].Good);
        Release(Extension.ConfigurationDescriptor);
        Release(Extension.DeviceDescriptor);
    }
    return HOST_CHECK_DONE();
}
