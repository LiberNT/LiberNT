/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     The CDC-NCM receive NTB size is never below 2048 bytes nor above the receive buffer
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "drivers/usb/usbrndis/rndisusb.c"
#include <hostrt.h>

static VOID Expect(PCSTR Case, ULONG DeviceMax, ULONG Buffer, ULONG Expected)
{
    ULONG Size = RndisNcmRxNtbSize(DeviceMax, Buffer);

    HOST_CHECK_MSG(Size == Expected, "%s: device %u, buffer %u: got %u, expected %u", Case, DeviceMax, Buffer, Size, Expected);
}

int main(void)
{
    HOST_CHECK_MSG(NCM_NTB_MIN_IN_SIZE == 2048, "NCM_NTB_MIN_IN_SIZE is %u, the CDC-NCM minimum is 2048", (ULONG)NCM_NTB_MIN_IN_SIZE);
    HOST_CHECK_MSG(NCM_RX_BUFFER_SIZE >= 65535, "NCM_RX_BUFFER_SIZE %u cannot hold an NTB16 of 65535 bytes", (ULONG)NCM_RX_BUFFER_SIZE);
    Expect("Pixel 6a (dwNtbInMaxSize 16384)", 16384, NCM_RX_BUFFER_SIZE, 16384);
    Expect("device maximum equal to the buffer", NCM_RX_BUFFER_SIZE, NCM_RX_BUFFER_SIZE, NCM_RX_BUFFER_SIZE);
    Expect("device maximum above the buffer", 131072, NCM_RX_BUFFER_SIZE, NCM_RX_BUFFER_SIZE);
    Expect("device maximum at the minimum", 2048, NCM_RX_BUFFER_SIZE, 2048);
    Expect("device maximum below the minimum", 1590, NCM_RX_BUFFER_SIZE, 2048);
    Expect("device maximum zero", 0, NCM_RX_BUFFER_SIZE, 2048);
    return HOST_CHECK_DONE();
}
