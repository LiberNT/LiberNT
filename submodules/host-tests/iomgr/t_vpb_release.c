/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The last reference frees a replaced VPB only when no file system has it mounted
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntos/io/iomgr/iovolume.c"
#include <hostrt.h>

static void
TestRelease(const char *Name, USHORT Flags, ULONG References, BOOLEAN Attached, BOOLEAN Freed)
{
    DEVICE_OBJECT Disk = { 0 };
    ULONG Frees = HostPoolFrees;
    PVPB Vpb = ExAllocatePoolZero(NonPagedPool, sizeof(VPB), TAG_VPB);

    HOST_CHECK(Vpb != NULL);
    if (!Vpb)
        return;
    Vpb->Type = IO_TYPE_VPB;
    Vpb->Size = sizeof(VPB);
    Vpb->RealDevice = &Disk;
    Vpb->Flags = Flags;
    Vpb->ReferenceCount = References;
    Disk.Vpb = Attached ? Vpb : NULL;

    IopDereferenceVpbAndFree(Vpb);
    HOST_CHECK_MSG(HostPoolFrees - Frees == Freed, "%s: %lu frees", Name, (unsigned long)(HostPoolFrees - Frees));
    if (HostPoolFrees != Frees)
        return;
    HOST_CHECK_MSG(Vpb->ReferenceCount == References - 1, "%s: %lu references", Name,
                   (unsigned long)Vpb->ReferenceCount);
    HOST_CHECK_MSG(Vpb->Flags == Flags, "%s: flags 0x%x", Name, Vpb->Flags);
    ExFreePoolWithTag(Vpb, TAG_VPB);
}

int main(void)
{
    TestRelease("replaced", 0, 1, FALSE, TRUE);
    TestRelease("replaced and mounted", VPB_MOUNTED, 1, FALSE, FALSE);
    TestRelease("replaced and persistent", VPB_PERSISTENT, 1, FALSE, FALSE);
    TestRelease("replaced and referenced", 0, 2, FALSE, FALSE);
    TestRelease("in the device", 0, 1, TRUE, FALSE);
    TestRelease("in the device and mounted", VPB_MOUNTED, 1, TRUE, FALSE);
    return HOST_CHECK_DONE();
}
