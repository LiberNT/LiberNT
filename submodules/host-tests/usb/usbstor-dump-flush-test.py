#!/usr/bin/env python3
# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
# PURPOSE:     A crash-dump flush succeeds on a device that does not implement SYNCHRONIZE CACHE
# COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
import argparse
import pathlib
import re
import subprocess
import sys
import tempfile

parser = argparse.ArgumentParser()
parser.add_argument('--root', required=True)
parser.add_argument('--cc', required=True)
args = parser.parse_args()
disk = (pathlib.Path(args.root) / 'drivers/usb/usbstor/disk.c').read_text()

source = ''
for name in ('USBSTOR_DumpCommandFailed', 'USBSTOR_DumpRequestSense', 'USBSTOR_DumpFlush'):
    found = re.search(r'(?ms)^static (?:BOOLEAN|NTSTATUS)(?: NTAPI)? ' + name + r'\(.*?^\}\n', disk)
    if not found and name == 'USBSTOR_DumpFlush':
        print('FAIL ' + name + ' not found')
        print('usbstor dump flush: FAIL')
        sys.exit(1)
    if found:
        source += found.group(0) + '\n'

fixture = r'''
#include <stdio.h>
#include <string.h>
typedef unsigned char UCHAR, *PUCHAR, BOOLEAN;
typedef unsigned int ULONG;
typedef int NTSTATUS;
typedef void *PVOID;
typedef struct { long long QuadPart; } PHYSICAL_ADDRESS;
#define NTAPI
#define TRUE 1
#define FALSE 0
#define NULL ((void *)0)
#define MAXUCHAR 0xFF
#define _In_
#define NT_SUCCESS(s) ((NTSTATUS)(s) >= 0)
#define STATUS_SUCCESS ((NTSTATUS)0)
#define STATUS_IO_DEVICE_ERROR ((NTSTATUS)0xC0000185)
#define STATUS_IO_TIMEOUT ((NTSTATUS)0xC00000B5)
#define STATUS_DEVICE_PROTOCOL_ERROR ((NTSTATUS)0xC0000186)
#define C_ASSERT(e) typedef char __C_ASSERT__[(e) ? 1 : -1]
#define ASSERT(x) do { if (!(x)) { printf("ASSERT %s\n", #x); Failures++; } } while (0)
#define RtlZeroMemory(d, l) memset((d), 0, (l))
#define CSW_SIGNATURE 0x53425355
#define CSW_STATUS_COMMAND_PASSED 0x00
#define CSW_STATUS_COMMAND_FAILED 0x01
#define SCSIOP_REQUEST_SENSE 0x03
#define SCSIOP_SYNCHRONIZE_CACHE 0x35
#define SCSI_SENSE_ILLEGAL_REQUEST 0x05
#define SCSI_SENSE_MEDIUM_ERROR 0x03
#define SCSI_ADSENSE_ILLEGAL_COMMAND 0x20
#define SCSI_ADSENSE_INVALID_CDB 0x24
#define SCSI_SENSE_ERRORCODE_FIXED_CURRENT 0x70
#define SCSI_SENSE_ERRORCODE_FIXED_DEFERRED 0x71
static int Failures;
typedef union _CDB { struct { UCHAR OperationCode; UCHAR Rest[9]; } CDB10; struct { UCHAR OperationCode; UCHAR Rest[5]; } CDB6GENERIC; UCHAR AsByte[16]; } CDB;
typedef struct _SENSE_DATA
{
    UCHAR ErrorCode:7; UCHAR Valid:1; UCHAR SegmentNumber; UCHAR SenseKey:4; UCHAR Reserved:1; UCHAR IncorrectLength:1; UCHAR EndOfMedia:1; UCHAR FileMark:1;
    UCHAR Information[4]; UCHAR AdditionalSenseLength; UCHAR CommandSpecificInformation[4]; UCHAR AdditionalSenseCode; UCHAR AdditionalSenseCodeQualifier;
    UCHAR FieldReplaceableUnitCode; UCHAR SenseKeySpecific[3];
} SENSE_DATA;
typedef struct { ULONG Signature; ULONG Tag; ULONG DataTransferLength; UCHAR Flags; UCHAR LUN; UCHAR CommandBlockLength; UCHAR CommandBlock[16]; } CBW;
typedef struct { ULONG Signature; ULONG Tag; ULONG DataResidue; UCHAR Status; } CSW;
typedef struct { CBW Cbw; CSW Csw; ULONG Tag; SENSE_DATA Sense; BOOLEAN NoSynchronizeCache; } USBSTOR_DUMP_CONTEXT, *PUSBSTOR_DUMP_CONTEXT;

/* The simulated device. */
static int SyncPasses, SyncTransportFails, SenseErrorCode, SenseKey, SenseAsc, Commands, SyncCommands, SenseCommands;
static NTSTATUS USBSTOR_DumpCommand(PUSBSTOR_DUMP_CONTEXT DumpContext, PUCHAR Cdb, UCHAR CdbLength, PVOID DataBuffer, PHYSICAL_ADDRESS DataPhysicalAddress, BOOLEAN DataIsPhysical, ULONG DataLength, BOOLEAN DataIn)
{
    (void)DataPhysicalAddress;
    Commands++;
    memset(&DumpContext->Csw, 0, sizeof(DumpContext->Csw));
    DumpContext->Cbw.Tag = ++DumpContext->Tag;
    if (Cdb[0] == SCSIOP_SYNCHRONIZE_CACHE)
    {
        SyncCommands++;
        if (CdbLength != 10 || DataLength != 0 || DataIsPhysical)
            Failures++, printf("FAIL synchronize cache is a 10-byte command without data\n");
        if (SyncTransportFails)
            return STATUS_IO_TIMEOUT;
        DumpContext->Csw.Signature = CSW_SIGNATURE;
        DumpContext->Csw.Tag = DumpContext->Cbw.Tag;
        DumpContext->Csw.Status = SyncPasses ? CSW_STATUS_COMMAND_PASSED : CSW_STATUS_COMMAND_FAILED;
        return SyncPasses ? STATUS_SUCCESS : STATUS_IO_DEVICE_ERROR;
    }
    if (Cdb[0] == SCSIOP_REQUEST_SENSE)
    {
        SenseCommands++;
        if (CdbLength != 6 || !DataIn || DataLength != sizeof(SENSE_DATA) || Cdb[4] != sizeof(SENSE_DATA) || DataBuffer == NULL)
            Failures++, printf("FAIL request sense asks for one fixed-format sense block\n");
        memset(DataBuffer, 0, DataLength);
        ((UCHAR *)DataBuffer)[0] = (UCHAR)SenseErrorCode;
        ((UCHAR *)DataBuffer)[2] = (UCHAR)SenseKey;
        ((UCHAR *)DataBuffer)[12] = (UCHAR)SenseAsc;
        DumpContext->Csw.Signature = CSW_SIGNATURE;
        DumpContext->Csw.Tag = DumpContext->Cbw.Tag;
        return STATUS_SUCCESS;
    }
    Failures++;
    printf("FAIL unexpected command 0x%02x\n", Cdb[0]);
    return STATUS_IO_DEVICE_ERROR;
}
''' + source + r'''
static void Check(int Condition, const char *What) { if (!Condition) { printf("FAIL %s\n", What); Failures++; } }
static void Device(int Passes, int TransportFails, int ErrorCode, int Key, int Asc, USBSTOR_DUMP_CONTEXT *Context)
{
    SyncPasses = Passes; SyncTransportFails = TransportFails; SenseErrorCode = ErrorCode; SenseKey = Key; SenseAsc = Asc;
    Commands = SyncCommands = SenseCommands = 0;
    memset(Context, 0, sizeof(*Context));
}
int main(void)
{
    USBSTOR_DUMP_CONTEXT Context;
    NTSTATUS Status;

    /* Measured on the K12 stick: write cache off, SYNCHRONIZE CACHE -> CHECK CONDITION, ILLEGAL REQUEST / INVALID COMMAND OPERATION CODE. */
    Device(0, 0, 0x70, SCSI_SENSE_ILLEGAL_REQUEST, SCSI_ADSENSE_ILLEGAL_COMMAND, &Context);
    Status = USBSTOR_DumpFlush(&Context);
    Check(Status == STATUS_SUCCESS, "a device without SYNCHRONIZE CACHE flushes successfully");
    Check(SyncCommands == 1 && SenseCommands == 1, "the rejection is confirmed with one REQUEST SENSE");
    Check(Context.NoSynchronizeCache, "the device is remembered as having no SYNCHRONIZE CACHE");
    Commands = 0;
    Status = USBSTOR_DumpFlush(&Context);
    Check(Status == STATUS_SUCCESS && Commands == 0, "later flushes send nothing to that device");

    Device(1, 0, 0x70, 0, 0, &Context);
    Check(USBSTOR_DumpFlush(&Context) == STATUS_SUCCESS && SyncCommands == 1 && SenseCommands == 0, "a device that synchronizes passes with one command");
    Check(USBSTOR_DumpFlush(&Context) == STATUS_SUCCESS && SyncCommands == 2 && !Context.NoSynchronizeCache, "a device that synchronizes keeps being asked to");

    Device(0, 0, 0x70, SCSI_SENSE_MEDIUM_ERROR, 0x0C, &Context);
    Check(USBSTOR_DumpFlush(&Context) == STATUS_IO_DEVICE_ERROR && !Context.NoSynchronizeCache, "a medium error fails the flush");

    Device(0, 0, 0x70, SCSI_SENSE_ILLEGAL_REQUEST, SCSI_ADSENSE_INVALID_CDB, &Context);
    Check(USBSTOR_DumpFlush(&Context) == STATUS_IO_DEVICE_ERROR && !Context.NoSynchronizeCache, "an invalid field in the command still fails the flush");

    Device(0, 0, 0x72, SCSI_SENSE_ILLEGAL_REQUEST, SCSI_ADSENSE_ILLEGAL_COMMAND, &Context);
    Check(USBSTOR_DumpFlush(&Context) == STATUS_IO_DEVICE_ERROR && !Context.NoSynchronizeCache, "sense in an unrequested format proves nothing");

    Device(0, 1, 0x70, SCSI_SENSE_ILLEGAL_REQUEST, SCSI_ADSENSE_ILLEGAL_COMMAND, &Context);
    Check(USBSTOR_DumpFlush(&Context) == STATUS_IO_TIMEOUT && SenseCommands == 0 && !Context.NoSynchronizeCache, "a transport failure is not a rejected command");

    return Failures != 0;
}
'''

with tempfile.TemporaryDirectory() as temp:
    path = pathlib.Path(temp) / 'dump_flush.c'
    binary = pathlib.Path(temp) / 'dump_flush'
    path.write_text(fixture)
    build = subprocess.run([args.cc, '-std=c99', '-Wall', '-Wno-unused-local-typedefs', '-Wno-unused-function', '-o', str(binary), str(path)], capture_output=True, text=True)
    if build.returncode != 0:
        print(build.stdout + build.stderr)
        print('FAIL fixture does not build')
        print('usbstor dump flush: FAIL')
        sys.exit(1)
    run = subprocess.run([str(binary)], capture_output=True, text=True)
    sys.stdout.write(run.stdout)
    failed = run.returncode != 0

print('usbstor dump flush: %s' % ('FAIL' if failed else 'PASS'))
sys.exit(1 if failed else 0)
