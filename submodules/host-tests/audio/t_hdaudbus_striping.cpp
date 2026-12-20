/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The HD Audio bus reports striping only for a controller with two SDO lines
 * COPYRIGHT:   Copyright 2026 LiberNT
 *
 * hdaudio.h gives IsStripingSupported as "TRUE if striping (2 SDO lines) is supported", and a render DMA engine
 * allocated with Stripe set drives two SDO lines. The controller states its SDO lines in GCAP.NSDO, bits 2:1.
 */

#include "drivers/wdm/audio/hdaudbus/hdac_controller.cpp"
#include "drivers/wdm/audio/hdaudbus/hdaudio.cpp"
#include <hostrt.h>

static UINT8 Registers[0x200];
static FDO_CONTEXT Fdo;
static PDO_DEVICE_DATA Pdo;

static BOOLEAN Striping(USHORT Gcap)
{
    HDAUDIO_DEVICE_INFORMATION Information;
    NTSTATUS Status;

    RtlZeroMemory(Registers, sizeof(Registers));
    RtlZeroMemory(&Fdo, sizeof(Fdo));
    RtlZeroMemory(&Pdo, sizeof(Pdo));
    RtlCopyMemory(&Registers[HDA_REG_GCAP], &Gcap, sizeof(Gcap));
    Registers[HDA_REG_CORBSIZE] = 0x42;
    Registers[HDA_REG_RIRBSIZE] = 0x42;
    Fdo.m_BAR0.Base.baseptr = Registers;
    Status = GetHDACapabilities(&Fdo);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS, "GCAP 0x%04X: capabilities 0x%08X", Gcap, (unsigned)Status);

    Pdo.FdoContext = &Fdo;
    RtlFillMemory(&Information, sizeof(Information), 0xCC);
    Information.Size = sizeof(Information);
    Status = HDA_GetDeviceInformation(&Pdo, &Information);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS, "GCAP 0x%04X: device information 0x%08X", Gcap, (unsigned)Status);
    HOST_CHECK_MSG(Information.IsStripingSupported == FALSE || Information.IsStripingSupported == TRUE,
                   "GCAP 0x%04X: IsStripingSupported %u", Gcap, Information.IsStripingSupported);
    return Information.IsStripingSupported;
}

int main()
{
    HOST_CHECK_MSG(!Striping(0x4001), "one SDO line, 4 output streams: striping reported");
    HOST_CHECK_MSG(!Striping(0x4401), "one SDO line, 4 input and 4 output streams: striping reported");
    HOST_CHECK_MSG(Striping(0x4403), "two SDO lines: striping not reported");
    HOST_CHECK_MSG(!Striping(0x4405), "four SDO lines: striping over two lines reported");
    HOST_CHECK_MSG(Striping(0x9703), "two SDO lines, 64-bit, 7 input and 9 output streams: striping not reported");
    return HOST_CHECK_DONE();
}
