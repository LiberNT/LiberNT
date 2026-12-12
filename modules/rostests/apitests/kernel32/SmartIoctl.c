/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests the SMART disk requests
 * COPYRIGHT:   Copyright 2026 Anton Gerber <cagerber@gmail.com>
 */

#define WIN32_NO_STATUS
#define _INC_WINDOWS
#define COM_NO_WINDOWS_H

#include <apitest.h>
#include <devioctl.h>
#include <ntdddisk.h>

#define SMART_OUT_SIZE(DataSize) (sizeof(SENDCMDOUTPARAMS) - 1 + (DataSize))

static
VOID
TestSmartRequest(
    _In_ HANDLE Disk,
    _In_ BYTE Feature,
    _In_ DWORD IoControlCode,
    _In_ DWORD DataSize)
{
    SENDCMDINPARAMS In;
    BYTE Out[SMART_OUT_SIZE(READ_ATTRIBUTE_BUFFER_SIZE)];
    PSENDCMDOUTPARAMS CmdOut = (PSENDCMDOUTPARAMS)Out;
    DWORD Bytes = 0xdeadbeef;
    BOOL Ret;

    ZeroMemory(&In, sizeof(In));
    FillMemory(Out, sizeof(Out), 0xcc);
    In.cBufferSize = DataSize;
    In.irDriveRegs.bFeaturesReg = Feature;
    In.irDriveRegs.bSectorCountReg = 1;
    In.irDriveRegs.bSectorNumberReg = 1;
    In.irDriveRegs.bCylLowReg = SMART_CYL_LOW;
    In.irDriveRegs.bCylHighReg = SMART_CYL_HI;
    In.irDriveRegs.bDriveHeadReg = 0xA0;
    In.irDriveRegs.bCommandReg = SMART_CMD;

    SetLastError(0xdeadbeef);
    Ret = DeviceIoControl(Disk, IoControlCode, &In, sizeof(In) - 1,
                          Out, SMART_OUT_SIZE(DataSize), &Bytes, NULL);
    ok(Ret, "Feature 0x%02x: DeviceIoControl failed with %lu\n", Feature, GetLastError());
    ok(Bytes == SMART_OUT_SIZE(DataSize), "Feature 0x%02x: Bytes = %lu\n", Feature, Bytes);
    ok(CmdOut->cBufferSize == DataSize, "Feature 0x%02x: cBufferSize = %lu\n", Feature, CmdOut->cBufferSize);
    ok(CmdOut->DriverStatus.bDriverError == 0, "Feature 0x%02x: bDriverError = %u\n",
       Feature, CmdOut->DriverStatus.bDriverError);
    ok(CmdOut->DriverStatus.bIDEError == 0, "Feature 0x%02x: bIDEError = %u\n",
       Feature, CmdOut->DriverStatus.bIDEError);

    if (Feature != RETURN_SMART_STATUS)
    {
        USHORT Revision = CmdOut->bBuffer[0] | (CmdOut->bBuffer[1] << 8);

        ok(Revision != 0 && Revision != 0xcccc, "Feature 0x%02x: revision = 0x%04x\n", Feature, Revision);
    }
    else
    {
        PIDEREGS Regs = (PIDEREGS)CmdOut->bBuffer;

        ok(Regs->bCylLowReg == SMART_CYL_LOW, "bCylLowReg = 0x%02x\n", Regs->bCylLowReg);
        ok(Regs->bCylHighReg == SMART_CYL_HI, "bCylHighReg = 0x%02x\n", Regs->bCylHighReg);
    }
}

START_TEST(SmartIoctl)
{
    GETVERSIONINPARAMS Version;
    DWORD Bytes;
    HANDLE Disk;
    BOOL Ret;

    Disk = CreateFileW(L"\\\\.\\PhysicalDrive0", GENERIC_READ | GENERIC_WRITE,
                       FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    if (Disk == INVALID_HANDLE_VALUE)
    {
        skip("Cannot open PhysicalDrive0 for writing: %lu\n", GetLastError());
        return;
    }

    ZeroMemory(&Version, sizeof(Version));
    Ret = DeviceIoControl(Disk, SMART_GET_VERSION, NULL, 0, &Version, sizeof(Version), &Bytes, NULL);
    if (!Ret || !(Version.fCapabilities & CAP_SMART_CMD))
    {
        skip("PhysicalDrive0 has no SMART support: %d, %lu, 0x%lx\n", Ret, GetLastError(), Version.fCapabilities);
        CloseHandle(Disk);
        return;
    }
    ok(Bytes == sizeof(Version), "Bytes = %lu\n", Bytes);
    ok(Version.bIDEDeviceMap & 1, "bIDEDeviceMap = 0x%02x\n", Version.bIDEDeviceMap);

    TestSmartRequest(Disk, READ_ATTRIBUTES, SMART_RCV_DRIVE_DATA, READ_ATTRIBUTE_BUFFER_SIZE);
    TestSmartRequest(Disk, READ_THRESHOLDS, SMART_RCV_DRIVE_DATA, READ_THRESHOLD_BUFFER_SIZE);
    TestSmartRequest(Disk, RETURN_SMART_STATUS, SMART_SEND_DRIVE_COMMAND, sizeof(IDEREGS));

    CloseHandle(Disk);
}
