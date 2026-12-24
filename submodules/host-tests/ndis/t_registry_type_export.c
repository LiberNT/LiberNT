/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check that NDIS refuses an Export value that is not a string
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/network/ndis/ndis/60adapter.c"
#include <hostrt.h>
#include "ndisregistry.h"

int main(void)
{
    struct { UCHAR Before[16]; UNICODE_STRING Name; UCHAR After[16]; } Slot;
    UCHAR Guard[16];
    NTSTATUS Status;

    RtlFillMemory(&Slot, sizeof(Slot), 0xA5);
    RtlFillMemory(Guard, sizeof(Guard), 0xA5);
    StoreDword();
    Status = Ndis6ReadExportName(NULL, &Slot.Name);
    HOST_CHECK_MSG(!NT_SUCCESS(Status), "an Export value of type REG_DWORD was read as the adapter's name");
    HOST_CHECK_MSG(RtlCompareMemory(Slot.Before, Guard, 16) == 16 && RtlCompareMemory(Slot.After, Guard, 16) == 16, "the read wrote outside the name");
    HOST_CHECK_MSG(Slot.Name.Length == 0 && Slot.Name.MaximumLength == 0 && Slot.Name.Buffer == NULL, "the name did not keep its empty default");
    HOST_CHECK_MSG(HostPoolAllocations == HostPoolFrees, "the linkage key path was not freed");
    return HOST_CHECK_DONE();
}
