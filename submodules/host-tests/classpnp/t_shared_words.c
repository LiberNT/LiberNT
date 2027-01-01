/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     A new medium sets the verify bit, and a closed handle drops its disable count, by atomic updates
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define DEBUG_MAIN_SOURCE 1
#include <ntddk.h>
#include <hostatomic.h>
#include "drivers/storage/class/classpnp/autorun.c"
#include <hostrt.h>

VOID ClasspCleanupDisableMcn(PFILE_OBJECT_EXTENSION FsContext);

static DEVICE_OBJECT Device;

/* Another thread is changing the media state */
NTSTATUS NTAPI KeWaitForSingleObject(PVOID Object, KWAIT_REASON WaitReason, KPROCESSOR_MODE WaitMode, BOOLEAN Alertable,
                                     PLARGE_INTEGER Timeout)
{
    return STATUS_TIMEOUT;
}

PVPB NTAPI ClassGetVpb(PDEVICE_OBJECT DeviceObject)
{
    return DeviceObject->Vpb;
}

int main(void)
{
    static struct
    {
        NOTIFICATION_EVENT_STATUS_HEADER Header;
        NOTIFICATION_MEDIA_STATUS Media;
    } Event;
    static FUNCTIONAL_DEVICE_EXTENSION Extension;
    static MEDIA_CHANGE_DETECTION_INFO Info;
    static FILE_OBJECT_EXTENSION Handle;
    static VPB Vpb;
    BOOLEAN Resend;

    Vpb.Flags = VPB_MOUNTED;
    Device.Vpb = &Vpb;
    Device.DeviceExtension = &Extension;
    Device.Characteristics = FILE_REMOVABLE_MEDIA;
    Device.Flags = DO_DIRECT_IO;
    Extension.DeviceObject = &Device;
    Extension.CommonExtension.PartitionZeroExtension = &Extension;
    Extension.MediaChangeDetectionInfo = &Info;
    Event.Header.NotificationClass = NOTIFICATION_MEDIA_STATUS_CLASS_EVENTS;
    Event.Header.EventDataLength[1] = sizeof(Event) - sizeof(Event.Header.EventDataLength);
    Event.Media.MediaEvent = NOTIFICATION_MEDIA_EVENT_NEW_MEDIA;
    HostAtomicWatch(&Device.Flags);
    ClasspInterpretGesnData(&Extension, &Event.Header, &Resend);
    HOST_CHECK(Extension.MediaChangeCount == 1);
    HOST_CHECK_MSG(Device.Flags == (DO_DIRECT_IO | DO_VERIFY_VOLUME), "a new medium left the device flags at 0x%X",
                   (unsigned)Device.Flags);
    HOST_CHECK_MSG(HostAtomicOnly(), "a new medium wrote the whole flags word, over the change of a file system");

    Extension.MediaChangeDetectionInfo = NULL;
    Handle.DeviceObject = &Device;
    Handle.McnDisableCount = 2;
    HostAtomicWatch(&Handle.McnDisableCount);
    ClasspCleanupDisableMcn(&Handle);
    HOST_CHECK(Handle.McnDisableCount == 0);
    HOST_CHECK_MSG(HostAtomicOnly(), "closing a handle wrote its whole disable count, over the change of another thread");
    return HOST_CHECK_DONE();
}
