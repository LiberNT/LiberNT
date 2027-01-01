/*
 * PROJECT:     LiberNT host tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Exercise the production HDMI0 resource builder and rollback
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */

#include "drivers/wdm/audio/drivers/rpi5hdmi/resources.c"
#include "sdk/lib/drivers/fdtdrv/fdtdrv.c"
#include "sdk/lib/drivers/fdtdrv/fdtnode.c"
#include <hostrt.h>
#include <hostfdt.h>

static BOOLEAN MissingNode, MissingReg;
static ULONG ChannelMask = 0x7000, DmaSize = 0x400;
static ULONG Interrupts[] = {0, 89, 4, 0, 90, 4, 0, 91, 4, 0, 92, 4};
static ULONG InterruptCells = RTL_NUMBER_OF(Interrupts);

/* The bus addresses of the display, clock and DMA blocks, which the bus node turns into processor addresses */
static VOID BuildTree(VOID)
{
    static const ULONG Two[] = {2}, One[] = {1}, Ranges[] = {0x7e000000, 0, 0xfe000000, 0x01800000};
    static const ULONG Hdmi[] = {0x7ef00700, 0x300, 0x7ef01b00, 0x200, 0x7ef20000, 0x100, 0x7ef00f00, 0x80, 0x7ef00f80, 0x80};
    static const ULONG Dvp[] = {0x7ef00000, 0x10};
    const ULONG Dma[] = {0x7e007b00, DmaSize};

    HostFdtStart();
    HostFdtBegin("");
    HostFdtCells("#address-cells", Two, 1);
    HostFdtCells("#size-cells", One, 1);
    HostFdtBegin("soc");
    HostFdtCells("#address-cells", One, 1);
    HostFdtCells("#size-cells", One, 1);
    HostFdtCells("ranges", Ranges, RTL_NUMBER_OF(Ranges));
    if (!MissingNode)
    {
        HostFdtBegin("hdmi@7ef00700");
        HostFdtString("compatible", "brcm,bcm2711-hdmi0");
        HostFdtCells("reg", Hdmi, RTL_NUMBER_OF(Hdmi));
        if (!MissingReg)
            HostFdtBytes("reg-names", "hdmi\0packet\0hd\0phy\0rm", 23);
        HostFdtEnd();
    }
    HostFdtBegin("clock@7ef00000");
    HostFdtString("compatible", "brcm,brcm2711-dvp");
    HostFdtCells("reg", Dvp, RTL_NUMBER_OF(Dvp));
    HostFdtEnd();
    HostFdtBegin("dma@7e007b00");
    HostFdtString("compatible", "brcm,bcm2711-dma");
    HostFdtCells("reg", Dma, RTL_NUMBER_OF(Dma));
    HostFdtCells("interrupts", Interrupts, InterruptCells);
    HostFdtCells("brcm,dma-channel-mask", &ChannelMask, 1);
    HostFdtEnd();
    HostFdtEnd();
    HostFdtEnd();
    HostFdtFinish();
}

static void CheckFailure(NTSTATUS Expected)
{
    PIO_RESOURCE_REQUIREMENTS_LIST List = (PVOID)(ULONG_PTR)1;

    BuildTree();
    HOST_CHECK(Rpi4HdmiRequirements(&List) == Expected);
    HOST_CHECK(!List && HostPoolAllocations == HostPoolFrees);
}

int main(void)
{
    PIO_RESOURCE_REQUIREMENTS_LIST List;
    PIO_RESOURCE_DESCRIPTOR Desc;

    BuildTree();
    HOST_CHECK(Rpi4HdmiRequirements(&List) == STATUS_SUCCESS);
    HOST_CHECK(HostPoolAllocations == HostPoolFrees + 1);
    HOST_CHECK(List->AlternativeLists == 1 && List->List[0].Count == 9);
    Desc = List->List[0].Descriptors;
    HOST_CHECK(Desc[0].u.Memory.MinimumAddress.QuadPart == 0xfef00700);
    HOST_CHECK(Desc[3].u.Memory.MinimumAddress.QuadPart == 0xfe007c00);
    HOST_CHECK(Desc[3].u.Memory.MaximumAddress.QuadPart == 0xfe007cff);
    HOST_CHECK(Desc[7].Type == CmResourceTypeInterrupt);
    HOST_CHECK(Desc[7].u.Interrupt.MinimumVector == 122);
    HOST_CHECK(Desc[8].Type == CmResourceTypeDma && Desc[8].u.DmaV3.Channel == 12);
    HOST_CHECK(Desc[8].u.DmaV3.RequestLine == 10);
    ExFreePoolWithTag(List, HDMI_RES_TAG);

    HostPoolFailAfter = 0;
    CheckFailure(STATUS_INSUFFICIENT_RESOURCES);
    HostPoolFailAfter = -1;
    MissingNode = TRUE;
    CheckFailure(STATUS_NOT_FOUND);
    MissingNode = FALSE;
    MissingReg = TRUE;
    CheckFailure(STATUS_DEVICE_CONFIGURATION_ERROR);
    MissingReg = FALSE;
    ChannelMask = 0x6800;
    CheckFailure(STATUS_DEVICE_CONFIGURATION_ERROR);
    ChannelMask = 0x7000;
    DmaSize = 0x100;
    CheckFailure(STATUS_DEVICE_CONFIGURATION_ERROR);
    DmaSize = 0x400;
    InterruptCells = 5;
    CheckFailure(STATUS_DEVICE_CONFIGURATION_ERROR);
    InterruptCells = RTL_NUMBER_OF(Interrupts);
    Interrupts[3] = 1;
    CheckFailure(STATUS_DEVICE_CONFIGURATION_ERROR);
    Interrupts[3] = 0;
    Interrupts[5] = 1;
    CheckFailure(STATUS_DEVICE_CONFIGURATION_ERROR);
    return HOST_CHECK_DONE();
}
