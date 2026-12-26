/*
 * PROJECT:     LiberNT host tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Verify CDFS completion, saved device and prompt behavior
 * COPYRIGHT:   Copyright 2026 LiberNT
 */
#include <ntddk.h>
#include <stdio.h>
#include "drivers/filesystems/cdfs/harderr.h"

static int Failures;
static int Step, Pending, Prompt, Clear, Complete;
static IRP Request;
static IO_STACK_LOCATION Location;
static int Context, SavedDevice, Volume, Owner;
static PIRP CompletedIrp;
static NTSTATUS CompletedStatus;

static void
RecordCompletion(int *IrpContext, PIRP Irp, NTSTATUS Status)
{
    if (IrpContext != &Context || Complete)
        ++Failures;
    Complete = ++Step;
    CompletedIrp = Irp;
    CompletedStatus = Status;
}

static void
RecordPrompt(PIRP Irp, int *Vpb, int *Device)
{
    if (Irp != &Request || Vpb != &Volume || Device != &SavedDevice || Prompt)
        ++Failures;
    Prompt = ++Step;
}

#undef IoGetCurrentIrpStackLocation
#undef IoMarkIrpPending
#undef IoRaiseHardError
#undef IoSetDeviceToVerify
#define IoGetCurrentIrpStackLocation(irp) (&Location)
#define IoMarkIrpPending(irp) ((void)(Pending = ++Step))
#define IoRaiseHardError RecordPrompt
#define IoSetDeviceToVerify(thread, device) RecordClear(thread, device)
#define CdCompleteRequest RecordCompletion

static void
RecordClear(int *Thread, int *Device)
{
    if (Thread != &Owner || Device != NULL || Clear)
        ++Failures;
    Clear = ++Step;
}

static NTSTATUS
Dispatch(NTSTATUS ExceptionCode, int *Device)
{
    PIRP Irp = &Request;
    int *IrpContext = &Context, *Thread = &Owner, *Vpb = &Volume;
#include "cdfs_dispatch.inc"
}

static void
Check(const char *Name, NTSTATUS Status, BOOLEAN ExpectPrompt, int *Device)
{
    NTSTATUS Result;
    Step = Pending = Prompt = Clear = Complete = 0;
    CompletedIrp = NULL;
    CompletedStatus = STATUS_SUCCESS;
    Result = Dispatch(Status, Device);

    if (ExpectPrompt)
    {
        if (Result == STATUS_PENDING && Pending == 1 && Prompt == 2 && Clear == 3 &&
            Complete == 4 && !CompletedIrp && CompletedStatus == STATUS_SUCCESS)
            return;
    }
    else if (Result == Status && !Pending && !Prompt && Clear == (Device ? 1 : 0) &&
             Complete == Clear + 1 && CompletedIrp == &Request && CompletedStatus == Status)
        return;

    fprintf(stderr, "%s: pending %d prompt %d clear %d complete %d, status %#x/%#x\n",
            Name, Pending, Prompt, Clear, Complete, (unsigned)Result, (unsigned)CompletedStatus);
    ++Failures;
}

int main(void)
{
    FILE_OBJECT File = {0}, Parent = {0};
    Location.MajorFunction = IRP_MJ_CREATE;
    Location.FileObject = &File;
    Check("empty drive", STATUS_NO_MEDIA_IN_DEVICE, FALSE, &SavedDevice);
    Check("drive not ready", STATUS_DEVICE_NOT_READY, FALSE, &SavedDevice);
    Check("wrong volume", STATUS_WRONG_VOLUME, TRUE, &SavedDevice);
    Check("no verify device", STATUS_DEVICE_NOT_READY, FALSE, NULL);
    File.RelatedFileObject = &Parent;
    Check("relative open", STATUS_NO_MEDIA_IN_DEVICE, TRUE, &SavedDevice);
    File.RelatedFileObject = NULL;
    Location.MajorFunction = IRP_MJ_READ;
    Check("open file", STATUS_DEVICE_NOT_READY, TRUE, &SavedDevice);
    Location.MajorFunction = IRP_MJ_CREATE;
    Location.FileObject = NULL;
    Check("no file object", STATUS_NO_MEDIA_IN_DEVICE, TRUE, &SavedDevice);
    return Failures != 0;
}
