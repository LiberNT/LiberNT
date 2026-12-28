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
#include <ntddscsi.h>

#define IOCTL_SCSI_MINIPORT_SMART_VERSION      ((FILE_DEVICE_SCSI << 16) + 0x0500)
#define IOCTL_SCSI_MINIPORT_READ_SMART_ATTRIBS ((FILE_DEVICE_SCSI << 16) + 0x0502)

#define MINIPORT_BUFFER_SIZE 2048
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

static
BOOL
SendMiniportSmart(
    _In_ HANDLE Adapter,
    _In_ ULONG ControlCode,
    _In_ BYTE Feature,
    _In_ ULONG Length,
    _In_ DWORD InSize,
    _In_ DWORD OutSize,
    _Out_writes_bytes_(MINIPORT_BUFFER_SIZE) PBYTE Output,
    _Out_ PDWORD Bytes,
    _Out_ PDWORD Error)
{
    static BYTE Input[MINIPORT_BUFFER_SIZE];
    PSRB_IO_CONTROL SrbControl = (PSRB_IO_CONTROL)Input;
    PSENDCMDINPARAMS In = (PSENDCMDINPARAMS)(SrbControl + 1);
    BOOL Ret;

    FillMemory(Output, MINIPORT_BUFFER_SIZE, 0xcc);
    ZeroMemory(Input, sizeof(Input));
    SrbControl->HeaderLength = sizeof(*SrbControl);
    CopyMemory(SrbControl->Signature, "SCSIDISK", sizeof(SrbControl->Signature));
    SrbControl->Timeout = 30;
    SrbControl->ControlCode = ControlCode;
    SrbControl->Length = Length;
    In->cBufferSize = READ_ATTRIBUTE_BUFFER_SIZE;
    In->irDriveRegs.bFeaturesReg = Feature;
    In->irDriveRegs.bSectorCountReg = 1;
    In->irDriveRegs.bSectorNumberReg = 1;
    In->irDriveRegs.bCylLowReg = SMART_CYL_LOW;
    In->irDriveRegs.bCylHighReg = SMART_CYL_HI;
    In->irDriveRegs.bDriveHeadReg = 0xA0;
    In->irDriveRegs.bCommandReg = SMART_CMD;

    *Bytes = 0xdeadbeef;
    SetLastError(0xdeadbeef);
    Ret = DeviceIoControl(Adapter, IOCTL_SCSI_MINIPORT, Input, InSize, Output, OutSize, Bytes, NULL);
    *Error = GetLastError();
    return Ret;
}

static
VOID
TestMiniport(VOID)
{
    static BYTE Buffer[MINIPORT_BUFFER_SIZE];
    const DWORD Header = sizeof(SRB_IO_CONTROL);
    const DWORD InSize = Header + sizeof(SENDCMDINPARAMS) - 1;
    const DWORD Full = Header + SMART_OUT_SIZE(READ_ATTRIBUTE_BUFFER_SIZE);
    const DWORD Version = Header + sizeof(GETVERSIONINPARAMS);
    const DWORD Larger = Header + 1000;
    const DWORD Short[][2] =
    {
        { Full, Header }, { Full, 100 }, { Full, 0 }, { InSize, Full }
    };
    DWORD Bytes, Error, i, j;
    HANDLE Adapter;
    BOOL Ret;

    Adapter = CreateFileW(L"\\\\.\\Scsi0:", GENERIC_READ | GENERIC_WRITE,
                          FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    ok(Adapter != INVALID_HANDLE_VALUE, "Cannot open Scsi0: %lu\n", GetLastError());
    if (Adapter == INVALID_HANDLE_VALUE)
        return;

    Ret = SendMiniportSmart(Adapter, IOCTL_SCSI_MINIPORT_READ_SMART_ATTRIBS, READ_ATTRIBUTES,
                            Full - Header, Full, Full, Buffer, &Bytes, &Error);
    ok(Ret, "Full reply failed with %lu\n", Error);
    ok(Bytes == Full, "Full reply: Bytes = %lu\n", Bytes);

    for (i = 0; i < ARRAYSIZE(Short); i++)
    {
        Ret = SendMiniportSmart(Adapter, IOCTL_SCSI_MINIPORT_READ_SMART_ATTRIBS, READ_ATTRIBUTES,
                                Full - Header, Short[i][0], Short[i][1], Buffer, &Bytes, &Error);
        ok(Ret, "in %lu out %lu failed with %lu\n", Short[i][0], Short[i][1], Error);
        ok(Bytes == Short[i][1], "in %lu out %lu: Bytes = %lu\n", Short[i][0], Short[i][1], Bytes);

        for (j = Short[i][1]; j < MINIPORT_BUFFER_SIZE && Buffer[j] == 0xcc; j++)
            ;
        ok(j == MINIPORT_BUFFER_SIZE, "in %lu out %lu: byte %lu was written\n", Short[i][0], Short[i][1], j);
    }

    Ret = SendMiniportSmart(Adapter, IOCTL_SCSI_MINIPORT_READ_SMART_ATTRIBS, READ_ATTRIBUTES,
                            Full - Header, InSize, Header, Buffer, &Bytes, &Error);
    ok(!Ret, "Short buffers succeeded\n");
    ok(Error == ERROR_INSUFFICIENT_BUFFER, "Short buffers: error %lu\n", Error);
    ok(Bytes == 0xdeadbeef, "Short buffers: Bytes = %lu\n", Bytes);

    Ret = SendMiniportSmart(Adapter, IOCTL_SCSI_MINIPORT_SMART_VERSION, 0,
                            Version - Header, Version, Version, Buffer, &Bytes, &Error);
    ok(Ret, "Version failed with %lu\n", Error);
    ok(Bytes == Version, "Version: Bytes = %lu\n", Bytes);

    Ret = SendMiniportSmart(Adapter, IOCTL_SCSI_MINIPORT_SMART_VERSION, 0,
                            Larger - Header, Larger, Larger, Buffer, &Bytes, &Error);
    ok(Ret, "Version in a larger buffer failed with %lu\n", Error);
    ok(Bytes == Larger, "Version in a larger buffer: Bytes = %lu\n", Bytes);

    Ret = SendMiniportSmart(Adapter, IOCTL_SCSI_MINIPORT_READ_SMART_ATTRIBS, 0x7F,
                            Full - Header, Full, Full, Buffer, &Bytes, &Error);
    ok(!Ret, "Bad feature succeeded\n");
    ok(Error == ERROR_INVALID_FUNCTION, "Bad feature: error %lu\n", Error);
    ok(Bytes == 0xdeadbeef, "Bad feature: Bytes = %lu\n", Bytes);

    CloseHandle(Adapter);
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

    TestMiniport();
}
