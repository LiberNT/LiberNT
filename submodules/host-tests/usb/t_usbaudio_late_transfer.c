/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A sound stream whose transfers came too late for their frames goes on, one whose device fails does not
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "sdk/lib/drivers/usbaudio/pipe.c"
#include <hostrt.h>

#define PACKETS 5
#define PACKET_BYTES 192
#define LATE USBD_STATUS_ISO_NOT_ACCESSED_LATE
#define LATE_SENT USBD_STATUS_ISO_NA_LATE_USBPORT

static UA_DEVICE Device;
static UA_SETTING Setting;
static UA_CABLE Cable;
static UA_PIPE Pipe;
static DEVICE_OBJECT Bus;
static PIRP Sent;
static ULONG SentCount, CompletedCount;

NTSTATUS FASTCALL IofCallDriver(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    HOST_CHECK(DeviceObject == &Bus);
    Sent = Irp;
    SentCount++;
    return STATUS_PENDING;
}

BOOLEAN UaPaceFeedback(PUA_PACE Pace, const UCHAR *Data, ULONG Bytes)
{
    HostFail("a packet that did not arrive is used");
    return FALSE;
}

static VOID Completed(PVOID Context, PUA_TRANSFER Transfer)
{
    HOST_CHECK(Context == &Pipe && Transfer == &Pipe.Transfers[0] && !Transfer->Busy);
    CompletedCount++;
}

static VOID Start(BOOLEAN IsInput, BOOLEAN IsCable)
{
    Pipe.Feedback.Busy = FALSE;
    FreeTransfer(&Pipe.Transfers[0]);
    FreeTransfer(&Pipe.Feedback);
    memset(&Pipe, 0, sizeof(Pipe));
    Bus.StackSize = 1;
    Device.Lower = &Bus;
    Setting.Input = IsInput;
    Setting.MaximumPacket = PACKET_BYTES;
    Setting.FeedbackPacket = 3;
    Cable.Input = IsInput;
    Cable.MaximumPacket = 64;
    Pipe.Device = &Device;
    Pipe.Setting = IsCable ? NULL : &Setting;
    Pipe.Cable = IsCable ? &Cable : NULL;
    Pipe.Input = IsInput;
    Pipe.Completed = Completed;
    Pipe.Context = &Pipe;
    Pipe.Pace.FrameBytes = 4;
    Pipe.TransferCount = 1;
    KeInitializeSpinLock(&Pipe.Lock);
    KeInitializeEvent(&Pipe.Idle, NotificationEvent, TRUE);
    HOST_CHECK(AllocateTransfer(&Pipe, &Pipe.Transfers[0], PACKETS, PACKET_BYTES) == STATUS_SUCCESS);
    if (!IsCable)
        HOST_CHECK(AllocateTransfer(&Pipe, &Pipe.Feedback, PACKETS, 3) == STATUS_SUCCESS);
    Sent = NULL;
    SentCount = CompletedCount = 0;
}

/* The bus ends the request that is under way */
static VOID EndRequest(const USBD_STATUS *Packets, USBD_STATUS UrbStatus)
{
    PIO_STACK_LOCATION Stack = IoGetNextIrpStackLocation(Sent);
    PURB Urb = Stack->Parameters.Others.Argument1;
    PIRP Irp = Sent;
    ULONG i;

    for (i = 0; Packets != NULL && i < PACKETS; i++)
    {
        Urb->UrbIsochronousTransfer.IsoPacket[i].Status = Packets[i];
        Urb->UrbIsochronousTransfer.IsoPacket[i].Length = 0;
    }
    Urb->UrbHeader.Status = UrbStatus;
    Irp->IoStatus.Status = USBD_SUCCESS(UrbStatus) ? STATUS_SUCCESS : STATUS_UNSUCCESSFUL;
    Sent = NULL;
    HOST_CHECK(Stack->CompletionRoutine(NULL, Irp, Stack->Context) == STATUS_MORE_PROCESSING_REQUIRED);
}

static const struct
{
    const char *Name;
    USBD_STATUS Packets[PACKETS], Status;
    BOOLEAN GoesOn;
} Cases[] =
{
    {"late when it was sent", {LATE, LATE, LATE, LATE, LATE}, USBD_STATUS_ISOCH_REQUEST_FAILED, TRUE},
    {"late at the controller", {LATE_SENT, LATE_SENT, LATE_SENT, LATE_SENT, LATE_SENT}, USBD_STATUS_ISOCH_REQUEST_FAILED, TRUE},
    {"late at both", {LATE, LATE, LATE_SENT, LATE_SENT, LATE_SENT}, USBD_STATUS_ISOCH_REQUEST_FAILED, TRUE},
    {"no answer to the last packet", {LATE, LATE, LATE, LATE, USBD_STATUS_DEV_NOT_RESPONDING}, USBD_STATUS_ISOCH_REQUEST_FAILED, FALSE},
    {"no answer at all", {USBD_STATUS_DEV_NOT_RESPONDING, USBD_STATUS_DEV_NOT_RESPONDING, USBD_STATUS_DEV_NOT_RESPONDING,
     USBD_STATUS_DEV_NOT_RESPONDING, USBD_STATUS_DEV_NOT_RESPONDING}, USBD_STATUS_ISOCH_REQUEST_FAILED, FALSE},
    {"a device that is gone", {LATE, LATE, LATE, LATE, LATE}, USBD_STATUS_DEVICE_GONE, FALSE},
    {"cancelled", {LATE, LATE, LATE, LATE, LATE}, USBD_STATUS_CANCELED, FALSE},
};

int main(void)
{
    ULONG i, IsInput;

    for (i = 0; i < RTL_NUMBER_OF(Cases); i++)
    {
        for (IsInput = 0; IsInput < 2; IsInput++)
        {
            Start((BOOLEAN)IsInput, FALSE);
            Pipe.Transfers[0].Bytes = PACKETS * PACKET_BYTES;
            HOST_CHECK(UaSubmitTransfer(&Pipe.Transfers[0]) && SentCount == 1);
            EndRequest(Cases[i].Packets, Cases[i].Status);
            HOST_CHECK(CompletedCount == 1 && Pipe.Pending == 0);
            HOST_CHECK_MSG(NT_SUCCESS(Pipe.Transfers[0].Status) == Cases[i].GoesOn, "%s, %s: 0x%x", Cases[i].Name, IsInput ? "in" : "out",
                           (unsigned)Pipe.Transfers[0].Status);
            HOST_CHECK_MSG(Pipe.Transfers[0].Bytes == 0, "%s: %u bytes", Cases[i].Name, (unsigned)Pipe.Transfers[0].Bytes);
        }

        /* The device tells its pace all the time */
        Start(FALSE, FALSE);
        SubmitFeedback(&Pipe);
        HOST_CHECK(SentCount == 1);
        EndRequest(Cases[i].Packets, Cases[i].Status);
        HOST_CHECK_MSG(SentCount == (Cases[i].GoesOn ? 2 : 1), "%s: the feedback %s", Cases[i].Name, SentCount == 1 ? "has stopped" : "goes on");
        HOST_CHECK(Pipe.Pending == (Cases[i].GoesOn ? 1 : 0));
    }

    /* A MIDI cable has no frames */
    Start(TRUE, TRUE);
    HOST_CHECK(UaSubmitTransfer(&Pipe.Transfers[0]));
    EndRequest(NULL, USBD_STATUS_ISOCH_REQUEST_FAILED);
    HOST_CHECK(!NT_SUCCESS(Pipe.Transfers[0].Status) && CompletedCount == 1);
    Start(FALSE, FALSE);
    FreeTransfer(&Pipe.Transfers[0]);
    FreeTransfer(&Pipe.Feedback);
    return HOST_CHECK_DONE();
}
