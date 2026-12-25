/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The HD Audio bus fills its device information as the bus interface contract gives it
 * COPYRIGHT:   Copyright 2026 LiberNT
 *
 * hdaudio.h gives CodecsDetected as the "mask of codecs present. Bit number == SDI line number": the codecs STATESTS
 * signalled, including one that then fails enumeration. A structure smaller than HDAUDIO_DEVICE_INFORMATION is refused,
 * and Size returns the part of the structure that was filled.
 */

#include "drivers/wdm/audio/hdaudbus/hdac_controller.cpp"
#include "drivers/wdm/audio/hdaudbus/hdaudio.cpp"
#include <hostrt.h>

static UINT8 Registers[0x200];
static FDO_CONTEXT Fdo;
static PDO_DEVICE_DATA Pdo;

static VOID Controller(UINT16 CodecMask, UINT16 EnumeratedMask, USHORT CodecCount)
{
    USHORT Gcap = 0x4401;
    NTSTATUS Status;

    RtlZeroMemory(Registers, sizeof(Registers));
    RtlZeroMemory(&Fdo, sizeof(Fdo));
    RtlZeroMemory(&Pdo, sizeof(Pdo));
    RtlCopyMemory(&Registers[HDA_REG_GCAP], &Gcap, sizeof(Gcap));
    Registers[HDA_REG_VMAJ] = 1;
    Registers[HDA_REG_CORBSIZE] = 0x42;
    Registers[HDA_REG_RIRBSIZE] = 0x42;
    Fdo.m_BAR0.Base.baseptr = Registers;
    Status = GetHDACapabilities(&Fdo);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS, "capabilities 0x%08X", (unsigned)Status);
    Fdo.codecMask = CodecMask;
    Fdo.enumeratedCodecMask = EnumeratedMask;
    Fdo.numCodecs = CodecCount;
    Fdo.venId = 0x1022;
    Fdo.devId = 0x15E3;
    Fdo.revId = 0x5A;
    Pdo.FdoContext = &Fdo;
}

int main()
{
    HDAUDIO_DEVICE_INFORMATION_V2 Information;
    NTSTATUS Status;

    Controller(0x0005, 0x0005, 2);
    RtlFillMemory(&Information, sizeof(Information), 0xCC);
    Information.Size = sizeof(HDAUDIO_DEVICE_INFORMATION);
    Status = HDA_GetDeviceInformation(&Pdo, (PHDAUDIO_DEVICE_INFORMATION)&Information);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS, "V1: 0x%08X", (unsigned)Status);
    HOST_CHECK_MSG(Information.CodecsDetected == 0x0005, "codecs at SDI 0 and 2 reported as 0x%04X", Information.CodecsDetected);
    HOST_CHECK_MSG(Information.DeviceVersion == 0x0100, "device version 0x%04X", Information.DeviceVersion);
    HOST_CHECK_MSG(Information.DriverVersion == 0x0100, "driver version 0x%04X", Information.DriverVersion);
    HOST_CHECK_MSG(Information.Size == sizeof(HDAUDIO_DEVICE_INFORMATION), "V1 size returned %u", Information.Size);
    HOST_CHECK_MSG(Information.CtrlVendorId == 0xCCCC, "V1 caller got V2 fields: vendor 0x%04X", Information.CtrlVendorId);

    Controller(0x0004, 0x0004, 1);
    RtlFillMemory(&Information, sizeof(Information), 0xCC);
    Information.Size = sizeof(Information);
    Status = HDA_GetDeviceInformation(&Pdo, (PHDAUDIO_DEVICE_INFORMATION)&Information);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS, "V2: 0x%08X", (unsigned)Status);
    HOST_CHECK_MSG(Information.CodecsDetected == 0x0004, "codec at SDI 2 reported as 0x%04X", Information.CodecsDetected);
    HOST_CHECK_MSG(Information.Size == sizeof(Information), "V2 size returned %u", Information.Size);
    HOST_CHECK_MSG(Information.CtrlVendorId == 0x1022 && Information.CtrlDeviceId == 0x15E3 && Information.CtrlRevision == 0x5A,
                   "V2 controller %04X:%04X rev %02X", Information.CtrlVendorId, Information.CtrlDeviceId, Information.CtrlRevision);

    Controller(0x0005, 0x0004, 1);
    RtlFillMemory(&Information, sizeof(Information), 0xCC);
    Information.Size = sizeof(HDAUDIO_DEVICE_INFORMATION);
    Status = HDA_GetDeviceInformation(&Pdo, (PHDAUDIO_DEVICE_INFORMATION)&Information);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS, "codec that failed enumeration: 0x%08X", (unsigned)Status);
    HOST_CHECK_MSG(Information.CodecsDetected == 0x0005, "codecs at SDI 0 (not enumerated) and 2 reported as 0x%04X",
                   Information.CodecsDetected);

    RtlFillMemory(&Information, sizeof(Information), 0xCC);
    Information.Size = sizeof(Information) + 8;
    Status = HDA_GetDeviceInformation(&Pdo, (PHDAUDIO_DEVICE_INFORMATION)&Information);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS, "larger structure: 0x%08X", (unsigned)Status);
    HOST_CHECK_MSG(Information.Size == sizeof(Information), "larger structure: size returned %u", Information.Size);

    RtlFillMemory(&Information, sizeof(Information), 0xCC);
    Information.Size = sizeof(HDAUDIO_DEVICE_INFORMATION) - 2;
    Status = HDA_GetDeviceInformation(&Pdo, (PHDAUDIO_DEVICE_INFORMATION)&Information);
    HOST_CHECK_MSG(Status == STATUS_BUFFER_TOO_SMALL, "short structure: 0x%08X", (unsigned)Status);
    HOST_CHECK_MSG(Information.CodecsDetected == 0xCCCC, "short structure: codecs written 0x%04X", Information.CodecsDetected);
    return HOST_CHECK_DONE();
}
