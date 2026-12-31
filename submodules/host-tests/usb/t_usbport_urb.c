/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Requests of the drivers of USB devices: which are taken, what the device gets, and how each one ends
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "usbport_requests.h"

typedef struct _CONTROL_REQUEST
{
    UCHAR Function;
    UCHAR RequestType;
    UCHAR Request;
    UCHAR Kind;
} CONTROL_REQUEST;

enum { Standard = 0, KeepsValue = 1, KeepsIndex = 2, IsFeature = 4, IsOwn = 8, IsStatus = 16, IsMs = 32 };
#define KEEPS (KeepsValue | KeepsIndex)

/* USB 2.0, 9.4 */
static const CONTROL_REQUEST ControlRequests[] =
{
    {0x0B, 0x80, 6, KEEPS}, {0x24, 0x82, 6, KEEPS}, {0x28, 0x81, 6, KEEPS},
    {0x0C, 0x00, 7, KEEPS}, {0x25, 0x02, 7, KEEPS}, {0x29, 0x01, 7, KEEPS},
    {0x0D, 0x00, 3, KEEPS | IsFeature}, {0x0E, 0x01, 3, KEEPS | IsFeature}, {0x0F, 0x02, 3, KEEPS | IsFeature}, {0x23, 0x03, 3, KEEPS | IsFeature},
    {0x10, 0x00, 1, KEEPS | IsFeature}, {0x11, 0x01, 1, KEEPS | IsFeature}, {0x12, 0x02, 1, KEEPS | IsFeature}, {0x22, 0x03, 1, KEEPS | IsFeature},
    {0x13, 0x80, 0, KeepsIndex | IsStatus}, {0x14, 0x81, 0, KeepsIndex | IsStatus}, {0x15, 0x82, 0, KeepsIndex | IsStatus},
    {0x21, 0x83, 0, KeepsIndex | IsStatus},
    {0x17, 0x40, 0, KEEPS | IsOwn}, {0x18, 0x41, 0, KEEPS | IsOwn}, {0x19, 0x42, 0, KEEPS | IsOwn}, {0x20, 0x43, 0, KEEPS | IsOwn},
    {0x1A, 0x20, 0, KEEPS | IsOwn}, {0x1B, 0x21, 0, KEEPS | IsOwn}, {0x1C, 0x22, 0, KEEPS | IsOwn}, {0x1F, 0x23, 0, KEEPS | IsOwn},
    {0x26, 0x80, 8, Standard}, {0x27, 0x81, 10, KeepsIndex},
    {0x2A, 0xC0, 0, KEEPS | IsMs},
};

static const char *NameOf(ULONG Function)
{
    static char Name[32];

    snprintf(Name, sizeof(Name), "function 0x%02x", (unsigned)Function);
    return Name;
}

/* The numbers that no driver uses, and those that are not implemented */
static VOID TestUnknown(VOID)
{
    static const USHORT Reserved[] = {0x16, 0x1D, 0x2B, 0x2C, 0x2D, 0x2E, 0x2F, 0x33, 0x34, 0x39, 0x3A, 0x3B, 0x3C, 0x3E, 0x3F, 0x40, 0xFF,
                                      0x100, 0xFFFF};
    static const struct
    {
        USHORT Function, Length;
    } Missing[] = {{0x03, 0x18}, {0x04, 0x18}, {0x05, 0x20}, {0x06, 0x20}, {0x37, 0x80}, {0x38, 0x98}, {0x3D, 0x28}};
    ULONG i;

    C_ASSERT(sizeof(struct _URB_HEADER) == 0x18 && sizeof(struct _URB_PIPE_REQUEST) == 0x28 && sizeof(struct _URB_FRAME_LENGTH_CONTROL) == 0x18);
    C_ASSERT(sizeof(struct _URB_GET_FRAME_LENGTH) == 0x20 && sizeof(struct _URB_SET_FRAME_LENGTH) == 0x20);
    C_ASSERT(sizeof(struct _URB_GET_CURRENT_FRAME_NUMBER) == 0x20 && sizeof(struct _URB_BULK_OR_INTERRUPT_TRANSFER) == 0x80);
    C_ASSERT(sizeof(struct _URB_CONTROL_TRANSFER) == 0x88 && sizeof(struct _URB_CONTROL_TRANSFER_EX) == 0x88);

    Start();
    for (i = 0; i < RTL_NUMBER_OF(Reserved); i++)
    {
        Make(&Clients[0], Reserved[i], 0x88, 0);
        CheckEnds(&Clients[0], USBD_STATUS_INVALID_URB_FUNCTION, NameOf(Reserved[i]));
    }
    for (i = 0; i < RTL_NUMBER_OF(Missing); i++)
    {
        Make(&Clients[0], Missing[i].Function, Missing[i].Length, URB_ROOM);
        CheckEnds(&Clients[0], USBD_STATUS_NOT_SUPPORTED, NameOf(Missing[i].Function));
    }
}

/* A request with another length than its function has is another structure */
static VOID TestLengths(VOID)
{
    static const USHORT Other[] = {0, 0x18, 0x20, 0x28, 0x30, 0x80, 0x88, 0x90, 0xFFFF};
    static const struct
    {
        USHORT Function, Length;
    } Functions[] = {{0x02, 0x28}, {0x1E, 0x28}, {0x30, 0x28}, {0x31, 0x28}, {0x07, 0x20}, {0x08, 0x88}, {0x09, 0x80},
                     {0x32, 0x88}, {0x35, 0x30}, {0x36, 0x28}};
    PUSBPORT_INTERFACE_HANDLE Handle;
    PIPE Pipes[] = {{USB_ENDPOINT_TYPE_BULK, 0x81, 64}};
    ULONG i, j, Count = RTL_NUMBER_OF(Functions) + RTL_NUMBER_OF(ControlRequests), Function, Length;
    PURB Urb;

    Start();
    Handle = AddInterface(Device, 0, 0, Pipes, 1);
    for (i = 0; i < Count; i++)
    {
        Function = i < RTL_NUMBER_OF(Functions) ? Functions[i].Function : ControlRequests[i - RTL_NUMBER_OF(Functions)].Function;
        Length = i < RTL_NUMBER_OF(Functions) ? Functions[i].Length : 0x88;
        for (j = 0; j < RTL_NUMBER_OF(Other); j++)
        {
            if (Other[j] == Length)
                continue;
            Urb = Make(&Clients[0], (USHORT)Function, Other[j], URB_ROOM);
            if (Function == 0x09 || Length != 0x88)
                Urb->UrbBulkOrInterruptTransfer.PipeHandle = &Handle->PipeHandle[0];
            else
                Urb->UrbControlTransfer.PipeHandle = &Device->PipeHandle;
            Calls[0] = 0;
            CheckEnds(&Clients[0], USBD_STATUS_INVALID_PARAMETER, NameOf(Function));
            CHECK_CALLS("", NameOf(Function));
        }
    }
}

/* What the device gets for every function that has a request of its own */
static VOID TestSetup(VOID)
{
    static const UCHAR Patterns[][8] = {{0}, {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF}, {0x04, 0x5B, 0x34, 0x12, 0x78, 0x56, 0x9A, 0xBC},
                                        {0x1D, 1, 2, 3, 4, 5, 6, 7}};
    static const ULONG FirstFlags[] = {0, 1, 0xFFFFFFFF, 0xFFFFFFFE, 0x10};
    const CONTROL_REQUEST *Request;
    ULONG i, j, k, d, m, Length, Flags;
    UCHAR Expected[8];
    BOOLEAN IsIn;
    PURB Urb;

    Start();
    for (i = 0; i < RTL_NUMBER_OF(ControlRequests); i++)
    for (j = 0; j < RTL_NUMBER_OF(Patterns); j++)
    for (k = 0; k < RTL_NUMBER_OF(FirstFlags); k++)
    for (m = 0; m < 3; m++)
    {
        Request = &ControlRequests[i];
        Length = Request->Kind & IsStatus ? 2 : m == 2 && !(Request->Kind & IsMs) ? 0 : 18 + i;
        Urb = Make(&Clients[0], Request->Function, 0x88, 0);
        Urb->UrbControlTransfer.PipeHandle = (PVOID)0x77; /* a reserved member for all of these */
        Urb->UrbControlTransfer.TransferFlags = FirstFlags[k];
        Urb->UrbControlTransfer.TransferBufferLength = Length;
        if (Length || m == 1)
            Urb->UrbControlTransfer.TransferBuffer = Memory;
        if (m == 1 && Length)
            Urb->UrbControlTransfer.TransferBufferMDL = DescribeMemory(0, Length);
        memcpy(Urb->UrbControlTransfer.SetupPacket, Patterns[j], 8);
        memset(Memory, FILL, 64);

        IsIn = Request->Kind & IsOwn ? FirstFlags[k] & 1 : Request->RequestType >> 7;
        if (Request->Kind & IsFeature)
            Length = 0;
        memcpy(Expected, Patterns[j], 8);
        Expected[0] = Request->RequestType;
        if (Request->Kind & IsOwn)
            Expected[0] |= (Patterns[j][0] & 0x1C) | (IsIn ? 0x80 : 0);
        else if (Request->Kind & IsMs)
            Expected[0] |= Patterns[j][0] & 0x1F;
        else
            Expected[1] = Request->Request;
        if (!(Request->Kind & KeepsValue))
            Expected[2] = Expected[3] = 0;
        if (!(Request->Kind & KeepsIndex))
            Expected[4] = Expected[5] = 0;
        Expected[6] = (UCHAR)Length;
        Expected[7] = 0;

        SetupCount = 0;
        CheckRuns(&Clients[0], USBD_STATUS_SUCCESS, NameOf(Request->Function));
        HOST_CHECK_MSG(SetupCount == 1 && SetupEndpoint == Device->PipeHandle.Endpoint, "function 0x%02x: the device got %u requests", Request->Function,
                       (unsigned)SetupCount);
        for (d = 0; d < 8 && Setup[d] == Expected[d]; d++)
            ;
        HOST_CHECK_MSG(d == 8, "function 0x%02x, pattern %u, flags 0x%x: byte %u of the setup packet is 0x%02x, not 0x%02x", Request->Function, (unsigned)j,
                       (unsigned)FirstFlags[k], (unsigned)d, d < 8 ? Setup[d] : 0, d < 8 ? Expected[d] : 0);
        Flags = MiniportFlagsSeen;
        HOST_CHECK_MSG((Flags & 1) == IsIn && (Flags & USBD_SHORT_TRANSFER_OK) && (Flags & USBD_DEFAULT_PIPE_TRANSFER),
                       "function 0x%02x: the controller gets the flags 0x%x", Request->Function, (unsigned)Flags);
        HOST_CHECK(MiniportLength == Length && MiniportTimeout == 5000);
        HOST_CHECK_MSG(Urb->UrbControlTransfer.TransferBufferLength == Length, "function 0x%02x: %u of %u bytes", Request->Function,
                       (unsigned)Urb->UrbControlTransfer.TransferBufferLength, (unsigned)Length);
        HOST_CHECK(!Length || Memory[0] == (IsIn ? ANSWER : FILL));
        if (Request->Kind & IsFeature)
            HOST_CHECK_MSG(!Urb->UrbControlTransfer.TransferBuffer && !Urb->UrbControlTransfer.TransferBufferMDL,
                           "function 0x%02x has a buffer", Request->Function);
        else
            HOST_CHECK_MSG(Urb->UrbControlTransfer.TransferBufferMDL == (m == 1 && Length ? &ClientMdl.Mdl : NULL),
                           "function 0x%02x: another MDL", Request->Function);
        HOST_CHECK_MSG(!(Urb->UrbHeader.UsbdFlags & DRIVER_MDL), "function 0x%02x: flags 0x%x are left", Request->Function,
                       (unsigned)Urb->UrbHeader.UsbdFlags);
    }

    /* USB 2.0, 9.4.5: a status has two bytes */
    for (Length = 0; Length < 5; Length++)
    {
        if (Length == 2)
            continue;
        for (i = 0; i < RTL_NUMBER_OF(ControlRequests); i++)
        {
            if (!(ControlRequests[i].Kind & IsStatus))
                continue;
            Urb = Make(&Clients[0], ControlRequests[i].Function, 0x88, 0);
            Urb->UrbControlTransfer.TransferBuffer = Length ? Memory : NULL;
            Urb->UrbControlTransfer.TransferBufferLength = Length;
            CheckEnds(&Clients[0], USBD_STATUS_INVALID_PARAMETER, "a status of another length");
            HOST_CHECK(!Urb->UrbControlTransfer.TransferBufferMDL && Urb->UrbControlTransfer.TransferBufferLength == Length);
        }
    }

    /* What the device answers is what the client gets */
    DeviceStatus = USBD_STATUS_STALL_PID;
    Urb = Make(&Clients[0], 0x0B, 0x88, 0);
    Urb->UrbControlTransfer.TransferBuffer = Memory;
    Urb->UrbControlTransfer.TransferBufferLength = 18;
    CheckRuns(&Clients[0], USBD_STATUS_STALL_PID, "a request that the device refuses");
}

/* A control transfer with a setup packet of the client */
static VOID TestControlTransfer(VOID)
{
    static const UCHAR Packet[8] = {0xC1, 0x33, 0x11, 0x22, 0x44, 0x55, 100, 0};
    static const ULONG Timeouts[] = {0, 1, 5000, 123456};
    PIPE Pipes[] = {{USB_ENDPOINT_TYPE_CONTROL, 0x03, 8}};
    PUSBPORT_INTERFACE_HANDLE Handle;
    ULONG i, Function, IsDefault, Expected;
    PURB Urb;

    Start();
    Handle = AddInterface(Device, 0, 0, Pipes, 1);
    for (Function = 0x08; Function <= 0x32; Function += 0x32 - 0x08)
    for (IsDefault = 0; IsDefault < 3; IsDefault++)
    for (i = 0; i < RTL_NUMBER_OF(Timeouts); i++)
    {
        Urb = Make(&Clients[0], (USHORT)Function, 0x88, 0);
        /* 0: a pipe of the device, 1: the default pipe by its flag, 2: the default pipe by its handle */
        Urb->UrbControlTransfer.PipeHandle = IsDefault == 0 ? (PVOID)&Handle->PipeHandle[0] : IsDefault == 1 ? (PVOID)0x55 : (PVOID)&Device->PipeHandle;
        Urb->UrbControlTransfer.TransferFlags = USBD_TRANSFER_DIRECTION_IN | (IsDefault == 1 ? USBD_DEFAULT_PIPE_TRANSFER : 0);
        Urb->UrbControlTransfer.TransferBuffer = Memory;
        Urb->UrbControlTransfer.TransferBufferLength = 100;
        memcpy(Urb->UrbControlTransfer.SetupPacket, Packet, 8);
        if (Function == 0x32)
            Urb->UrbControlTransferEx.Timeout = Timeouts[i];
        Expected = Function == 0x32 ? Timeouts[i] : 5000;
        CheckRuns(&Clients[0], USBD_STATUS_SUCCESS, NameOf(Function));
        HOST_CHECK(!memcmp(Setup, Packet, 8) && SetupEndpoint == (IsDefault ? Device->PipeHandle.Endpoint : Handle->PipeHandle[0].Endpoint));
        HOST_CHECK_MSG(MiniportTimeout == Expected, "function 0x%02x: a time limit of %u ms, not %u", (unsigned)Function,
                       (unsigned)MiniportTimeout, (unsigned)Expected);
        HOST_CHECK_MSG(Urb->UrbControlTransfer.TransferBufferLength == 100, "function 0x%02x: %u bytes", (unsigned)Function,
                       (unsigned)Urb->UrbControlTransfer.TransferBufferLength);
    }
}

typedef struct _BAD_TRANSFER
{
    const char *Name;
    USHORT Function;
    ULONG Pipe;
    ULONG Length;
    UCHAR Buffer; /* 1 address, 2 MDL */
    ULONG Status;
} BAD_TRANSFER;

enum { PipeControl, PipeBulkIn, PipeBulkOut, PipeInterrupt, PipeIso, PipeNothing, PipeClosed, PipeOfOther, PipeNull, PipeCount };

/* What a client can do wrong with a transfer */
static VOID TestTransferChecks(VOID)
{
    static const BAD_TRANSFER Bad[] =
    {
        {"a bulk transfer on a control pipe", 0x09, PipeControl, 8, 1, USBD_STATUS_INVALID_PIPE_HANDLE},
        {"a bulk transfer on an isochronous pipe", 0x09, PipeIso, 8, 1, USBD_STATUS_INVALID_PIPE_HANDLE},
        {"a control transfer on a bulk pipe", 0x08, PipeBulkIn, 8, 1, USBD_STATUS_INVALID_PIPE_HANDLE},
        {"a control transfer on an interrupt pipe", 0x32, PipeInterrupt, 8, 1, USBD_STATUS_INVALID_PIPE_HANDLE},
        {"a transfer on a closed pipe", 0x09, PipeClosed, 8, 1, USBD_STATUS_INVALID_PIPE_HANDLE},
        {"a transfer on a pipe of another device", 0x09, PipeOfOther, 8, 1, USBD_STATUS_INVALID_PIPE_HANDLE},
        {"a transfer without a pipe", 0x09, PipeNull, 8, 1, USBD_STATUS_INVALID_PIPE_HANDLE},
        {"a transfer on a pipe without bandwidth", 0x09, PipeNothing, 8, 1, USBD_STATUS_INVALID_PARAMETER},
        {"a length without a buffer", 0x09, PipeBulkIn, 8, 0, USBD_STATUS_INVALID_PARAMETER},
        {"a length without a buffer on a control pipe", 0x08, PipeControl, 8, 0, USBD_STATUS_INVALID_PARAMETER},
        {"an MDL without a length", 0x09, PipeBulkOut, 0, 2, USBD_STATUS_INVALID_PARAMETER},
        {"a buffer and an MDL without a length", 0x09, PipeBulkOut, 0, 3, USBD_STATUS_INVALID_PARAMETER},
        {"more than 4 MB", 0x09, PipeBulkIn, 0x400001, 1, USBD_STATUS_INVALID_PARAMETER},
        {"far more than 4 MB", 0x09, PipeInterrupt, 0xFFFFFFFF, 1, USBD_STATUS_INVALID_PARAMETER},
        {"more than 64 KB on a control pipe", 0x08, PipeControl, 0x10001, 1, USBD_STATUS_INVALID_PARAMETER},
    };
    PIPE Pipes[] = {{USB_ENDPOINT_TYPE_BULK, 0x81, 64}, {USB_ENDPOINT_TYPE_BULK, 0x02, 64}, {USB_ENDPOINT_TYPE_INTERRUPT, 0x83, 8},
                    {USB_ENDPOINT_TYPE_ISOCHRONOUS, 0x84, 100}};
    PIPE None[] = {{USB_ENDPOINT_TYPE_ISOCHRONOUS, 0x85, 0}};
    USBPORT_PIPE_HANDLE Closed;
    PVOID Handles[PipeCount] = {0};
    PUSBPORT_INTERFACE_HANDLE Handle, Empty;
    PUSBPORT_DEVICE_HANDLE Other;
    ULONG i, IsLinked;
    PURB Urb;

    Start();
    Handle = AddInterface(Device, 0, 0, Pipes, RTL_NUMBER_OF(Pipes));
    Empty = AddInterface(Device, 1, 0, None, 1);
    Other = Attach(Root, 2, UsbFullSpeed);
    InitPipe(&Closed, USB_ENDPOINT_TYPE_BULK, 0x86, 64, 0);
    Handles[PipeControl] = &Device->PipeHandle;
    Handles[PipeBulkIn] = &Handle->PipeHandle[0];
    Handles[PipeBulkOut] = &Handle->PipeHandle[1];
    Handles[PipeInterrupt] = &Handle->PipeHandle[2];
    Handles[PipeIso] = &Handle->PipeHandle[3];
    Handles[PipeNothing] = &Empty->PipeHandle[0];
    Handles[PipeClosed] = &Closed;
    Handles[PipeOfOther] = &Other->PipeHandle;

    for (i = 0; i < RTL_NUMBER_OF(Bad); i++)
    for (IsLinked = 0; IsLinked < 2; IsLinked++)
    {
        Urb = Make(&Clients[0], Bad[i].Function, Bad[i].Function == 0x09 ? 0x80 : 0x88, 0);
        Urb->UrbControlTransfer.PipeHandle = Handles[Bad[i].Pipe];
        Urb->UrbControlTransfer.TransferBufferLength = Bad[i].Length;
        if (Bad[i].Buffer & 1)
            Urb->UrbControlTransfer.TransferBuffer = Memory;
        if (Bad[i].Buffer & 2)
            Urb->UrbControlTransfer.TransferBufferMDL = DescribeMemory(0, 64);
        if (IsLinked && Bad[i].Function != 0x32)
            Urb->UrbControlTransfer.UrbLink = Urb;
        CheckEnds(&Clients[0], IsLinked && Bad[i].Function != 0x32 ? USBD_STATUS_INVALID_PARAMETER : Bad[i].Status, Bad[i].Name);
        HOST_CHECK(Urb->UrbControlTransfer.TransferBufferLength == Bad[i].Length);
        HOST_CHECK_MSG(Urb->UrbControlTransfer.TransferBufferMDL == (Bad[i].Buffer & 2 ? &ClientMdl.Mdl : NULL), "%s: another MDL", Bad[i].Name);
    }

    /* The next one behind it is not looked at, so a good request with a link is not taken either */
    Urb = Make(&Clients[0], 0x09, 0x80, 0);
    Urb->UrbControlTransfer.PipeHandle = Handles[PipeBulkIn];
    Urb->UrbControlTransfer.UrbLink = Urb;
    CheckEnds(&Clients[0], USBD_STATUS_INVALID_PARAMETER, "a linked request");
    Urb = Make(&Clients[0], 0x0B, 0x88, 0);
    Urb->UrbControlTransfer.UrbLink = Urb;
    CheckEnds(&Clients[0], USBD_STATUS_INVALID_PARAMETER, "a linked descriptor request");
}

/* A controller for USB 3 takes bulk transfers up to 32 MB. A length that is taken fails later, there is no memory */
static VOID TestLargeTransfers(VOID)
{
    static const struct
    {
        ULONG Flags, Pipe, Length, Status;
    } Cases[] =
    {
        {0, 0, 0x400000, USBD_STATUS_INSUFFICIENT_RESOURCES}, {0, 0, 0x400001, USBD_STATUS_INVALID_PARAMETER},
        {0, 1, 0x400000, USBD_STATUS_INSUFFICIENT_RESOURCES}, {0, 1, 0x400001, USBD_STATUS_INVALID_PARAMETER},
        {USB_MINIPORT_FLAGS_USB3, 0, 0x400001, USBD_STATUS_INSUFFICIENT_RESOURCES},
        {USB_MINIPORT_FLAGS_USB3, 0, 0x2000000, USBD_STATUS_INSUFFICIENT_RESOURCES},
        {USB_MINIPORT_FLAGS_USB3, 0, 0x2000001, USBD_STATUS_INVALID_PARAMETER},
        {USB_MINIPORT_FLAGS_USB3, 1, 0x400000, USBD_STATUS_INSUFFICIENT_RESOURCES},
        {USB_MINIPORT_FLAGS_USB3, 1, 0x400001, USBD_STATUS_INVALID_PARAMETER},
    };
    PIPE Pipes[] = {{USB_ENDPOINT_TYPE_BULK, 0x81, 64}, {USB_ENDPOINT_TYPE_INTERRUPT, 0x82, 8}};
    PUSBPORT_INTERFACE_HANDLE Handle;
    char Name[64];
    ULONG i;
    PURB Urb;

    for (i = 0; i < RTL_NUMBER_OF(Cases); i++)
    {
        StartWith(Cases[i].Flags, UsbFullSpeed);
        Handle = AddInterface(Device, 0, 0, Pipes, RTL_NUMBER_OF(Pipes));
        Urb = Make(&Clients[0], 0x09, 0x80, 0);
        Urb->UrbBulkOrInterruptTransfer.PipeHandle = &Handle->PipeHandle[Cases[i].Pipe];
        Urb->UrbBulkOrInterruptTransfer.TransferBuffer = Memory;
        Urb->UrbBulkOrInterruptTransfer.TransferBufferLength = Cases[i].Length;
        snprintf(Name, sizeof(Name), "flags 0x%x, pipe %u, 0x%x bytes", (unsigned)Cases[i].Flags, (unsigned)Cases[i].Pipe, (unsigned)Cases[i].Length);
        HostPoolFailAfter = 0;
        CheckEnds(&Clients[0], Cases[i].Status, Name);
        HostPoolFailAfter = -1;
    }
}

/* The controller tells how much a control pipe takes */
static VOID TestControlSizes(VOID)
{
    static const ULONG Limits[] = {0x1000, 0x10000, 0x4000};
    ULONG i, Length;
    PURB Urb;

    for (i = 0; i < RTL_NUMBER_OF(Limits); i++)
    for (Length = Limits[i] - 1; Length <= Limits[i] + 1; Length++)
    {
        Start();
        Device->PipeHandle.Endpoint->EndpointProperties.MaxTransferSize = Limits[i];
        if (Length >= 0x10000)
        {
            Urb = Make(&Clients[0], 0x17, 0x88, 0);
            Urb->UrbControlTransfer.TransferBuffer = Memory;
            Urb->UrbControlTransfer.TransferBufferLength = Length;
            if (Length > 0x10000)
                CheckEnds(&Clients[0], USBD_STATUS_INVALID_PARAMETER, "a request above 64 KB");
            continue;
        }
        Urb = Make(&Clients[0], 0x0B, 0x88, 0);
        Urb->UrbControlTransfer.TransferBuffer = Memory;
        Urb->UrbControlTransfer.TransferBufferLength = Length;
        if (Length > Limits[i])
            CheckEnds(&Clients[0], USBD_STATUS_INVALID_PARAMETER, "a request that is too long for the controller");
        else
            CheckRuns(&Clients[0], USBD_STATUS_SUCCESS, "a long request");
        HOST_CHECK(Length > Limits[i] || (Setup[6] | Setup[7] << 8) == (USHORT)Length);
    }
}

/* Bulk and interrupt transfers know their direction from the pipe */
static VOID TestDirections(VOID)
{
    static const ULONG FirstFlags[] = {0, 1, 2, 3, 8, 11, 0xFFFFFFF7, 0xFFFFFFFE};
    PIPE Pipes[] = {{USB_ENDPOINT_TYPE_BULK, 0x81, 64}, {USB_ENDPOINT_TYPE_BULK, 0x02, 64}, {USB_ENDPOINT_TYPE_INTERRUPT, 0x83, 8},
                    {USB_ENDPOINT_TYPE_INTERRUPT, 0x04, 8}};
    PUSBPORT_INTERFACE_HANDLE Handle;
    PUSBPORT_ENDPOINT Endpoint;
    ULONG i, k, Length;
    KIRQL OldIrql;
    PURB Urb;

    Start();
    Handle = AddInterface(Device, 0, 0, Pipes, RTL_NUMBER_OF(Pipes));
    for (i = 0; i < RTL_NUMBER_OF(Pipes); i++)
    for (k = 0; k < RTL_NUMBER_OF(FirstFlags); k++)
    for (Length = 0; Length <= 200; Length += 100)
    {
        Endpoint = Handle->PipeHandle[i].Endpoint;
        Urb = Make(&Clients[0], 0x09, 0x80, 0);
        Urb->UrbBulkOrInterruptTransfer.PipeHandle = &Handle->PipeHandle[i];
        Urb->UrbBulkOrInterruptTransfer.TransferFlags = FirstFlags[k];
        Urb->UrbBulkOrInterruptTransfer.TransferBuffer = Length ? Memory + 8 : NULL;
        Urb->UrbBulkOrInterruptTransfer.TransferBufferLength = Length;
        Locks = 0;
        SubmittedCount = 0;
        HOST_CHECK(Submit(&Clients[0]) == STATUS_PENDING && !Clients[0].Ended && SubmittedCount == 1);
        if (SubmittedCount != 1)
            continue;
        HOST_CHECK_MSG(Submitted[0].Endpoint == Endpoint && MiniportFlagsSeen == ((FirstFlags[k] & ~9U) | (Pipes[i].Address >> 7)),
                       "pipe %02x: the controller gets the flags 0x%x for 0x%x", Pipes[i].Address, (unsigned)MiniportFlagsSeen, (unsigned)FirstFlags[k]);
        HOST_CHECK_MSG(!Length || (Locks == 1 && LastLock == (Pipes[i].Address & 0x80 ? IoWriteAccess : IoReadAccess)), "pipe %02x: %u locks, the last for %d",
                       Pipes[i].Address, (unsigned)Locks, (int)LastLock);
        KeAcquireSpinLock(&Extension->MiniportSpinLock, &OldIrql);
        USBPORT_MiniportCompleteTransfer(Controller.Miniport, Endpoint + 1, Submitted[--SubmittedCount].Parameters, USBD_STATUS_SUCCESS, Length / 2);
        KeReleaseSpinLock(&Extension->MiniportSpinLock, OldIrql);
        HOST_CHECK(WaitFor(&Clients[0]) && Clients[0].UrbStatus == USBD_STATUS_SUCCESS && !Locked);
        HOST_CHECK(Urb->UrbBulkOrInterruptTransfer.TransferBufferLength == Length / 2 && !Urb->UrbBulkOrInterruptTransfer.TransferBufferMDL);
    }
}

/* The driver makes an MDL for a buffer without one. Such a buffer can be pageable unless the client is at DISPATCH_LEVEL */
static VOID TestBuffers(VOID)
{
    ULONG AtDispatch, Offset;
    KIRQL OldIrql;
    PURB Urb;

    Start();
    for (AtDispatch = 0; AtDispatch < 2; AtDispatch++)
    for (Offset = 0; Offset < PAGE_SIZE + 2; Offset += 1023)
    {
        Urb = Make(&Clients[0], 0x0B, 0x88, 0);
        Urb->UrbControlTransfer.TransferBuffer = Memory + Offset;
        Urb->UrbControlTransfer.TransferBufferLength = 300;
        Locks = Descriptions = 0;
        KeRaiseIrql(AtDispatch ? DISPATCH_LEVEL : PASSIVE_LEVEL, &OldIrql);
        HOST_CHECK(Submit(&Clients[0]) == STATUS_PENDING);
        KeLowerIrql(OldIrql);
        HOST_CHECK_MSG(AtDispatch ? !Locks && Descriptions == 1 : Locks == 1 && !Descriptions && Locked == 1 && LastLock == IoWriteAccess,
                       "a buffer at IRQL %u: %u times locked, %u times taken as nonpaged", AtDispatch ? 2 : 0, (unsigned)Locks, (unsigned)Descriptions);
        HOST_CHECK(WaitFor(&Clients[0]) && Clients[0].UrbStatus == USBD_STATUS_SUCCESS);
        HOST_CHECK_MSG(!Locked && !Urb->UrbControlTransfer.TransferBufferMDL && Urb->UrbControlTransfer.TransferBuffer == Memory + Offset &&
                       !(Urb->UrbHeader.UsbdFlags & DRIVER_MDL), "%d buffers stay locked, flags 0x%x", (int)Locked, (unsigned)Urb->UrbHeader.UsbdFlags);
    }

    /* The buffer is not there */
    IsLockFailing = TRUE;
    Urb = Make(&Clients[0], 0x0B, 0x88, 0);
    Urb->UrbControlTransfer.TransferBuffer = Memory;
    Urb->UrbControlTransfer.TransferBufferLength = 18;
    CheckEnds(&Clients[0], USBD_STATUS_INSUFFICIENT_RESOURCES, "a buffer that cannot be locked");
    HOST_CHECK(!Urb->UrbControlTransfer.TransferBufferMDL);
    IsLockFailing = FALSE;

    /* There is nothing to lock */
    Locks = Descriptions = 0;
    Urb = Make(&Clients[0], 0x0B, 0x88, 0);
    Urb->UrbControlTransfer.TransferBuffer = Memory;
    CheckRuns(&Clients[0], USBD_STATUS_SUCCESS, "a buffer without a length");
    HOST_CHECK(!Locks && !Descriptions && !Urb->UrbControlTransfer.TransferBufferMDL);

    /* The MDL of the client is used as it is */
    Locks = Descriptions = 0;
    Urb = Make(&Clients[0], 0x0B, 0x88, 0);
    Urb->UrbControlTransfer.TransferBufferMDL = DescribeMemory(100, 300);
    Urb->UrbControlTransfer.TransferBufferLength = 200;
    Urb->UrbControlTransfer.TransferBuffer = (PVOID)0x1234;
    CheckRuns(&Clients[0], USBD_STATUS_SUCCESS, "a request with an MDL");
    HOST_CHECK(!Locks && !Descriptions && Urb->UrbControlTransfer.TransferBufferMDL == &ClientMdl.Mdl && ClientMdl.Mdl.ByteCount == 300);
}

/* Every allocation fails once. Nothing is left of the request */
static VOID TestNoMemory(VOID)
{
    ULONG i, Failed = 0;
    PURB Urb;

    for (i = 0; i < 4; i++)
    {
        Start();
        Urb = Make(&Clients[0], 0x0B, 0x88, 0);
        Urb->UrbControlTransfer.TransferBuffer = Memory;
        Urb->UrbControlTransfer.TransferBufferLength = 18;
        HostPoolFailAfter = i;
        if (i < 2)
        {
            CheckEnds(&Clients[0], USBD_STATUS_INSUFFICIENT_RESOURCES, "a request without memory");
            Failed++;
        }
        else
        {
            CheckRuns(&Clients[0], USBD_STATUS_SUCCESS, "a request with memory");
        }
        HostPoolFailAfter = -1;
        HOST_CHECK(!Urb->UrbControlTransfer.TransferBufferMDL && Urb->UrbControlTransfer.TransferBufferLength == 18);
    }
    HOST_CHECK(Failed == 2);
}

/* The device or its controller is not there any more, so no timer and no other request may be needed for the end */
static VOID TestGone(VOID)
{
    static const USHORT Functions[][2] = {{0x0B, 0x88}, {0x09, 0x80}, {0x02, 0x28}, {0x1E, 0x28}, {0x07, 0x20}, {0x00, 0x40}, {0x01, 0x60},
                                          {0x35, 0x30}, {0x03, 0x18}};
    USBPORT_DEVICE_HANDLE Unknown;
    ULONG i, Mode;
    PURB Urb;

    for (Mode = 0; Mode < 3; Mode++)
    for (i = 0; i < RTL_NUMBER_OF(Functions); i++)
    {
        Start();
        memset(&Unknown, 0x5A, sizeof(Unknown));
        Urb = Make(&Clients[0], Functions[i][0], Functions[i][1], URB_ROOM);
        Urb->UrbPipeRequest.PipeHandle = &Device->PipeHandle;
        if (Mode == 0)
            Urb->UrbHeader.UsbdDeviceHandle = &Unknown;
        else
            Extension->TimerFlags |= USBPORT_TMFLAG_RH_SUSPENDED;
        if (Mode == 2)
            Urb->UrbHeader.UsbdDeviceHandle = NULL;
        CheckEnds(&Clients[0], USBD_STATUS_DEVICE_GONE, Mode ? "a request to a suspended controller" : "a request to an unknown device");
        HOST_CHECK(Unknown.DeviceHandleLock == 0x5A5A5A5A);
    }
}

static VOID MakePipeRequest(CLIENT *Client, USHORT Function, PVOID PipeHandle)
{
    Make(Client, Function, 0x28, 0)->UrbPipeRequest.PipeHandle = PipeHandle;
}

/* Reset, clear stall and abort of a pipe */
static VOID TestPipeRequests(VOID)
{
    static const UCHAR ClearHalt[8] = {0x02, 1, 0, 0, 0x81, 0, 0, 0};
    PIPE Pipes[] = {{USB_ENDPOINT_TYPE_BULK, 0x81, 64}, {USB_ENDPOINT_TYPE_ISOCHRONOUS, 0x82, 100}};
    PIPE None[] = {{USB_ENDPOINT_TYPE_ISOCHRONOUS, 0x85, 0}};
    PUSBPORT_INTERFACE_HANDLE Handle, Empty;
    PUSBPORT_ENDPOINT Endpoint;
    USBPORT_PIPE_HANDLE Closed, StatusPipe;
    ULONG i;
    KIRQL OldIrql;
    PURB Urb;
    static const USHORT Functions[] = {0x02, 0x1E, 0x30, 0x31};

    Start();
    Handle = AddInterface(Device, 0, 0, Pipes, RTL_NUMBER_OF(Pipes));
    Empty = AddInterface(Device, 1, 0, None, 1);
    InitPipe(&Closed, USB_ENDPOINT_TYPE_BULK, 0x86, 64, 0);
    Endpoint = Handle->PipeHandle[0].Endpoint;

    for (i = 0; i < RTL_NUMBER_OF(Functions); i++)
    {
        MakePipeRequest(&Clients[0], Functions[i], &Closed);
        CheckEnds(&Clients[0], USBD_STATUS_INVALID_PIPE_HANDLE, "a closed pipe");
        MakePipeRequest(&Clients[0], Functions[i], NULL);
        CheckEnds(&Clients[0], USBD_STATUS_INVALID_PIPE_HANDLE, "no pipe");
        MakePipeRequest(&Clients[0], Functions[i], &Empty->PipeHandle[0]);
        CheckEnds(&Clients[0], USBD_STATUS_SUCCESS, "a pipe without bandwidth");
    }
    Calls[0] = 0;

    /* The host's side only */
    InterlockedAnd((PLONG)&Endpoint->Flags, ~ENDPOINT_FLAG_QUEUENE_EMPTY);
    MakePipeRequest(&Clients[0], 0x30, &Handle->PipeHandle[0]);
    CheckEnds(&Clients[0], USBD_STATUS_SUCCESS, "reset of a pipe");
    CHECK_CALLS("status0 ", "reset of a pipe");
    HOST_CHECK(Endpoint->Flags & ENDPOINT_FLAG_QUEUENE_EMPTY);

    /* The device's side only */
    SetupCount = 0;
    MakePipeRequest(&Clients[0], 0x31, &Handle->PipeHandle[0]);
    HOST_CHECK(Submit(&Clients[0]) == STATUS_SUCCESS && Clients[0].Ended == 1 && Clients[0].UrbStatus == USBD_STATUS_SUCCESS);
    HOST_CHECK(SetupCount == 1 && !memcmp(Setup, ClearHalt, 8) && !Device->DeviceHandleLock);
    HOST_CHECK_MSG(!strstr(Calls, "status") && !strstr(Calls, "toggle"), "clearing the stall: %s", Calls);
    Calls[0] = 0;

    /* Both, the host first: a controller for USB 3 has to be ready when the device goes on */
    SetupCount = 0;
    InterlockedAnd((PLONG)&Endpoint->Flags, ~ENDPOINT_FLAG_QUEUENE_EMPTY);
    MakePipeRequest(&Clients[0], 0x1E, &Handle->PipeHandle[0]);
    HOST_CHECK(Submit(&Clients[0]) == STATUS_SUCCESS && Clients[0].Ended == 1 && Clients[0].UrbStatus == USBD_STATUS_SUCCESS);
    HOST_CHECK(SetupCount == 1 && !memcmp(Setup, ClearHalt, 8) && !Device->DeviceHandleLock);
    HOST_CHECK_MSG(!strncmp(Calls, "toggle0 status0 request", 23), "reset and clear stall: %s", Calls);
    HOST_CHECK(Endpoint->Flags & ENDPOINT_FLAG_QUEUENE_EMPTY);
    Calls[0] = 0;

    /* The device does not answer */
    DeviceStatus = USBD_STATUS_DEV_NOT_RESPONDING;
    MakePipeRequest(&Clients[0], 0x1E, &Handle->PipeHandle[0]);
    HOST_CHECK(Submit(&Clients[0]) == STATUS_UNSUCCESSFUL && Clients[0].UrbStatus == USBD_STATUS_DEV_NOT_RESPONDING && !Device->DeviceHandleLock);
    DeviceStatus = USBD_STATUS_SUCCESS;
    Calls[0] = 0;

    /* An isochronous pipe has no halt and no toggle, and it is not waited for: here it stays paused */
    SetupCount = 0;
    SetStateOf(Handle->PipeHandle[1].Endpoint, USBPORT_ENDPOINT_PAUSED);
    for (i = 0; i < 3; i++)
        Serve();
    Calls[0] = 0;
    Waits = 0;
    MakePipeRequest(&Clients[0], 0x1E, &Handle->PipeHandle[1]);
    CheckEnds(&Clients[0], USBD_STATUS_SUCCESS, "reset of an isochronous pipe");
    CHECK_CALLS("status0 ", "reset of an isochronous pipe");
    HOST_CHECK_MSG(!SetupCount && !Waits, "an isochronous pipe: %u requests to the device, %u waits", (unsigned)SetupCount, (unsigned)Waits);

    /* A pipe with a transfer that has not ended stays as it is */
    Urb = Make(&Clients[1], 0x09, 0x80, 0);
    Urb->UrbBulkOrInterruptTransfer.PipeHandle = &Handle->PipeHandle[0];
    HOST_CHECK(Submit(&Clients[1]) == STATUS_PENDING && SubmittedCount == 1);
    Calls[0] = 0;
    MakePipeRequest(&Clients[0], 0x30, &Handle->PipeHandle[0]);
    CheckEnds(&Clients[0], USBD_STATUS_ERROR_BUSY, "reset of a busy pipe");
    MakePipeRequest(&Clients[0], 0x1E, &Handle->PipeHandle[0]);
    CheckEnds(&Clients[0], USBD_STATUS_ERROR_BUSY, "reset and clear stall of a busy pipe");
    CHECK_CALLS("", "a busy pipe");
    HOST_CHECK(!(Endpoint->Flags & ENDPOINT_FLAG_QUEUENE_EMPTY));

    /* A transfer that has ended can still be on the list, its client can already be told */
    KeAcquireSpinLock(&Extension->MiniportSpinLock, &OldIrql);
    USBPORT_MiniportCompleteTransfer(Controller.Miniport, Endpoint + 1, Submitted[--SubmittedCount].Parameters, USBD_STATUS_STALL_PID, 0);
    KeReleaseSpinLock(&Extension->MiniportSpinLock, OldIrql);
    HOST_CHECK(!IsListEmpty(&Endpoint->TransferList));
    MakePipeRequest(&Clients[0], 0x30, &Handle->PipeHandle[0]);
    CheckEnds(&Clients[0], USBD_STATUS_SUCCESS, "reset of a pipe whose transfer has just ended");
    HOST_CHECK(WaitFor(&Clients[1]) && Clients[1].UrbStatus == USBD_STATUS_STALL_PID);

    /* Abort: the transfer comes back first, then the request itself */
    Urb = Make(&Clients[1], 0x09, 0x80, 0);
    Urb->UrbBulkOrInterruptTransfer.PipeHandle = &Handle->PipeHandle[0];
    HOST_CHECK(Submit(&Clients[1]) == STATUS_PENDING && SubmittedCount == 1);
    MakePipeRequest(&Clients[0], 0x02, &Handle->PipeHandle[0]);
    HOST_CHECK(Submit(&Clients[0]) == STATUS_PENDING);
    HOST_CHECK(!Clients[0].Ended && (Clients[0].Stack[0].Control & SL_PENDING_RETURNED));
    HOST_CHECK(WaitFor(&Clients[0]) && Clients[1].Ended == 1 && Clients[1].UrbStatus == USBD_STATUS_CANCELED);
    HOST_CHECK(Clients[0].Irp.IoStatus.Status == STATUS_SUCCESS && Clients[0].UrbStatus == USBD_STATUS_SUCCESS && !SubmittedCount &&
               !Device->DeviceHandleLock);

    /* The controller knows nothing of a pipe of the root hub */
    InitPipe(&StatusPipe, USB_ENDPOINT_TYPE_INTERRUPT, 0x81, 1, 10);
    HOST_CHECK(USBPORT_OpenPipe(&Fdo, Root, &StatusPipe, NULL) == STATUS_SUCCESS);
    Calls[0] = 0;
    SetupCount = 0;
    for (i = 1; i < RTL_NUMBER_OF(Functions); i++)
    {
        MakePipeRequest(&Clients[0], Functions[i], &StatusPipe);
        Clients[0].Urb->UrbHeader.UsbdDeviceHandle = NULL;
        CheckEnds(&Clients[0], USBD_STATUS_SUCCESS, "a pipe of the root hub");
    }
    CHECK_CALLS("", "a pipe of the root hub");
    HOST_CHECK(!SetupCount && !Root->DeviceHandleLock);
    End();
}

/* The controller was started anew, and one pipe did not open again. Its miniport knows nothing of this endpoint */
static VOID TestLostPipe(VOID)
{
    static const USHORT Functions[] = {0x30, 0x1E, 0x31};
    PIPE Pipes[] = {{USB_ENDPOINT_TYPE_BULK, 0x81, 64}, {USB_ENDPOINT_TYPE_ISOCHRONOUS, 0x82, 100}};
    PUSBPORT_INTERFACE_HANDLE Handle;
    PUSBPORT_DEVICE_HANDLE NewDevice;
    ULONG i, p, IsRestored;

    for (p = 0; p < RTL_NUMBER_OF(Pipes); p++)
    for (IsRestored = 0; IsRestored < 2; IsRestored++)
    {
        Start();
        Handle = AddInterface(Device, 0, 0, Pipes, RTL_NUMBER_OF(Pipes));
        USBPORT_NukeAllEndpoints(&Fdo);
        NewDevice = Attach(Root, 1, UsbFullSpeed);
        FailedOpen = IsRestored ? 0 : Pipes[p].Address;
        HOST_CHECK(USBPORT_RestoreDevice(&Fdo, Device, NewDevice) == STATUS_SUCCESS);
        Device = NewDevice;
        FailedOpen = 0;
        for (i = 0; i < RTL_NUMBER_OF(Functions); i++)
        {
            Calls[0] = 0;
            SetupCount = 0;
            MakePipeRequest(&Clients[0], Functions[i], &Handle->PipeHandle[p]);
            HOST_CHECK(Submit(&Clients[0]) == STATUS_SUCCESS && Clients[0].Ended == 1 && Clients[0].UrbStatus == USBD_STATUS_SUCCESS);
            HOST_CHECK(!Device->DeviceHandleLock);
            if (IsRestored)
                HOST_CHECK_MSG(!!strstr(Calls, "status0") == (Functions[i] != 0x31), "function 0x%x of a restored pipe: %s", Functions[i], Calls);
            else
                HOST_CHECK_MSG(!strstr(Calls, "status") && !strstr(Calls, "toggle"), "function 0x%x of a lost pipe: %s", Functions[i], Calls);
            HOST_CHECK(SetupCount == (Functions[i] == 0x31 || (Functions[i] == 0x1E && !p)));
        }
        End();
    }
}

static ULONG NTAPI GetFrameAsleep(PVOID MiniPortExtension)
{
    HOST_CHECK_MSG(FALSE, "a sleeping controller is asked for its frame");
    return 1;
}

static VOID TestFrameNumber(VOID)
{
    static const ULONG Frames[] = {0, 0x12345678, 0xFFFFFFFF};
    static const ULONG Asleep[] = {USBPORT_FLAG_HC_STARTED | USBPORT_FLAG_HC_SUSPEND, USBPORT_FLAG_HC_SUSPEND, 0};
    ULONG i;
    PURB Urb;

    Start();
    for (i = 0; i < RTL_NUMBER_OF(Frames); i++)
    {
        Frame = Frames[i];
        Urb = Make(&Clients[0], 0x07, 0x20, 0);
        if (i == 1)
            Urb->UrbHeader.UsbdDeviceHandle = NULL;
        CheckEnds(&Clients[0], USBD_STATUS_SUCCESS, "the frame number");
        HOST_CHECK_MSG(Urb->UrbGetCurrentFrameNumber.FrameNumber == Frames[i], "frame 0x%x", (unsigned)Urb->UrbGetCurrentFrameNumber.FrameNumber);
    }

    for (i = 0; i < RTL_NUMBER_OF(Asleep); i++)
    {
        Start();
        Interface.Packet.Get32BitFrameNumber = GetFrameAsleep;
        Extension->Flags = Asleep[i];
        Urb = Make(&Clients[0], 0x07, 0x20, 0);
        CheckEnds(&Clients[0], USBD_STATUS_SUCCESS, "the frame number of a sleeping controller");
        HOST_CHECK(Urb->UrbGetCurrentFrameNumber.FrameNumber == MAXULONG);
        Interface.Packet.Get32BitFrameNumber = GetFrame;
        Extension->Flags = USBPORT_FLAG_HC_STARTED;
    }
}

/* A request without a device is for the root hub */
static VOID TestRootHub(VOID)
{
    PUSBPORT_TRANSFER Transfer;
    PURB Urb;

    Start();
    InitPipe(&Root->PipeHandle, USB_ENDPOINT_TYPE_CONTROL, 0, 64, 0);
    HOST_CHECK(USBPORT_OpenPipe(&Fdo, Root, &Root->PipeHandle, NULL) == STATUS_SUCCESS);
    Urb = Make(&Clients[0], 0x0B, 0x88, 0);
    Urb->UrbHeader.UsbdDeviceHandle = NULL;
    Urb->UrbControlTransfer.TransferBuffer = Memory;
    Urb->UrbControlTransfer.TransferBufferLength = 18;
    HOST_CHECK(Submit(&Clients[0]) == STATUS_PENDING && !Clients[0].Ended);
    HOST_CHECK(Urb->UrbHeader.UsbdDeviceHandle == Root && Urb->UrbControlTransfer.PipeHandle == &Root->PipeHandle);
    HOST_CHECK_MSG(strstr(Calls, "rhworker"), "the root hub does not see it: %s", Calls);
    Transfer = Urb->UrbControlTransfer.hca.Reserved8[0];
    USBPORT_QueueDoneTransfer(Transfer, USBD_STATUS_SUCCESS);
    HOST_CHECK(WaitFor(&Clients[0]) && !Root->DeviceHandleLock);
}

typedef struct _STREAM_URB
{
    USHORT Version, Size;
    ULONG Count;
    ULONG Status;
} STREAM_URB;

static USBD_STREAM_INFORMATION Streams[64];
static ULONG ReopenStreams, Reopens;

static MPSTATUS NTAPI ReopenForStreams(PVOID MiniPortExtension, PUSBPORT_ENDPOINT_PROPERTIES Properties, PVOID MiniPortEndpoint)
{
    /* The one for xHCI allocates memory here */
    HOST_CHECK_MSG(KeGetCurrentIrql() == PASSIVE_LEVEL && !HeldCount, "ReopenEndpoint was called at IRQL %u with %u locks", KeGetCurrentIrql(),
                   (unsigned)HeldCount);
    ReopenStreams = Properties->Reserved6;
    Reopens++;
    return ReopenStatus;
}

static PURB MakeStreams(CLIENT *Client, PVOID PipeHandle, ULONG Count)
{
    PURB Urb = Make(Client, 0x35, 0x30, 0);

    memset(Streams, 0xEE, sizeof(Streams));
    Urb->UrbOpenStaticStreams.PipeHandle = PipeHandle;
    Urb->UrbOpenStaticStreams.NumberOfStreams = Count;
    Urb->UrbOpenStaticStreams.StreamInfoVersion = URB_OPEN_STATIC_STREAMS_VERSION_100;
    Urb->UrbOpenStaticStreams.StreamInfoSize = sizeof(USBD_STREAM_INFORMATION);
    Urb->UrbOpenStaticStreams.Streams = Streams;
    return Urb;
}

static VOID TestStreams(VOID)
{
    static const ULONG Counts[] = {0, 3, 6, 0x10000, 0x80000000, 0xFFFFFFFF};
    PIPE Pipes[] = {{USB_ENDPOINT_TYPE_BULK, 0x81, 1024}, {USB_ENDPOINT_TYPE_INTERRUPT, 0x82, 8}};
    PUSBPORT_INTERFACE_HANDLE Handle;
    PUSBPORT_PIPE_HANDLE Pipe, Stream;
    ULONG i, Count, Fail;
    KIRQL OldIrql;
    PURB Urb;

    StartWith(USB_MINIPORT_FLAGS_USB3, UsbSuperSpeed);
    Handle = AddInterface(Device, 0, 0, Pipes, RTL_NUMBER_OF(Pipes));
    Pipe = &Handle->PipeHandle[0];
    InitializeListHead(&Pipe->StreamList);
    Pipe->PipeFlags = 0x40;
    Pipe->SsCompanionValid = TRUE;
    Pipe->SsCompanionMaxBurst = 7;
    Pipe->SsCompanionAttributes = 5;
    Interface.Packet.ReopenEndpoint = ReopenForStreams;
    Reopens = 0;

    for (i = 0; i < RTL_NUMBER_OF(Counts); i++)
    {
        MakeStreams(&Clients[0], Pipe, Counts[i]);
        CheckEnds(&Clients[0], USBD_STATUS_INVALID_PARAMETER, "a wrong number of streams");
    }
    MakeStreams(&Clients[0], Pipe, 4)->UrbOpenStaticStreams.StreamInfoVersion = 0x200;
    CheckEnds(&Clients[0], USBD_STATUS_INVALID_PARAMETER, "another version of the stream information");
    MakeStreams(&Clients[0], Pipe, 4)->UrbOpenStaticStreams.StreamInfoSize = 16;
    CheckEnds(&Clients[0], USBD_STATUS_INVALID_PARAMETER, "another size of the stream information");
    MakeStreams(&Clients[0], Pipe, 4)->UrbOpenStaticStreams.Streams = NULL;
    CheckEnds(&Clients[0], USBD_STATUS_INVALID_PARAMETER, "no stream information");
    MakeStreams(&Clients[0], &Handle->PipeHandle[1], 4);
    CheckEnds(&Clients[0], USBD_STATUS_INVALID_PIPE_HANDLE, "streams of an interrupt pipe");
    MakeStreams(&Clients[0], &Clients[1], 4);
    CheckEnds(&Clients[0], USBD_STATUS_INVALID_PIPE_HANDLE, "streams of an unknown pipe");
    KeRaiseIrql(DISPATCH_LEVEL, &OldIrql);
    MakeStreams(&Clients[0], Pipe, 4);
    CheckEnds(&Clients[0], USBD_STATUS_INVALID_PARAMETER, "streams at DISPATCH_LEVEL");
    KeLowerIrql(OldIrql);
    HOST_CHECK_MSG(!Reopens, "the controller saw %u wrong requests", (unsigned)Reopens);

    for (Count = 1; Count <= 32; Count *= 2)
    {
        ULONG Blocks;

        MakeStreams(&Clients[0], Pipe, Count);
        Blocks = PoolBlocks;
        Reopens = 0;
        HOST_CHECK(Submit(&Clients[0]) == STATUS_SUCCESS && Clients[0].Ended == 1 && Clients[0].UrbStatus == USBD_STATUS_SUCCESS);
        HOST_CHECK_MSG(Reopens == 1 && ReopenStreams == Count && Pipe->StreamCount == Count && PoolBlocks == Blocks + Count, "%u streams: %u calls with %u",
                       (unsigned)Count, (unsigned)Reopens, (unsigned)ReopenStreams);
        for (i = 0; i < Count; i++)
        {
            Stream = Streams[i].PipeHandle;
            HOST_CHECK(Streams[i].StreamID == i + 1 && Streams[i].MaximumTransferSize == Pipe->Endpoint->EndpointProperties.MaxTransferSize &&
                       Streams[i].PipeFlags == 0x40);
            HOST_CHECK(USBPORT_ValidatePipeHandle(Device, Stream) && Stream->BasePipe == Pipe && Stream->Endpoint == Pipe->Endpoint &&
                       Stream->StreamId == i + 1);
            HOST_CHECK(Stream->SsCompanionValid && Stream->SsCompanionMaxBurst == 7 && Stream->SsCompanionAttributes == 5);
        }
        MakeStreams(&Clients[1], Pipe, Count);
        CheckEnds(&Clients[1], USBD_STATUS_ERROR_BUSY, "streams that are open already");
        MakeStreams(&Clients[1], Stream, Count);
        CheckEnds(&Clients[1], USBD_STATUS_INVALID_PIPE_HANDLE, "streams of a stream");
        MakePipeRequest(&Clients[1], 0x36, Stream);
        CheckEnds(&Clients[1], USBD_STATUS_INVALID_PIPE_HANDLE, "closing the streams of a stream");

        /* A transfer on a stream tells the controller which one it is */
        Urb = Make(&Clients[1], 0x09, 0x80, 0);
        Urb->UrbBulkOrInterruptTransfer.PipeHandle = Stream;
        HOST_CHECK(Submit(&Clients[1]) == STATUS_PENDING && SubmittedCount == 1 && Submitted[0].Parameters->Reserved2 == Count);

        /* The streams stay while the controller works for one of them */
        MakePipeRequest(&Clients[2], 0x36, Pipe);
        Reopens = 0;
        CheckEnds(&Clients[2], USBD_STATUS_ERROR_BUSY, "closing streams with a transfer");
        HOST_CHECK(!Reopens && Pipe->StreamCount == Count);
        if (SubmittedCount == 1)
        {
            KeAcquireSpinLock(&Extension->MiniportSpinLock, &OldIrql);
            USBPORT_MiniportCompleteTransfer(Controller.Miniport, Pipe->Endpoint + 1, Submitted[--SubmittedCount].Parameters, USBD_STATUS_SUCCESS, 0);
            KeReleaseSpinLock(&Extension->MiniportSpinLock, OldIrql);
        }
        HOST_CHECK(WaitFor(&Clients[1]));

        KeRaiseIrql(DISPATCH_LEVEL, &OldIrql);
        MakePipeRequest(&Clients[1], 0x36, Pipe);
        CheckEnds(&Clients[1], USBD_STATUS_INVALID_PARAMETER, "closing streams at DISPATCH_LEVEL");
        KeLowerIrql(OldIrql);
        HOST_CHECK(!Reopens && Pipe->StreamCount == Count);

        MakePipeRequest(&Clients[1], 0x36, Pipe);
        HOST_CHECK(Submit(&Clients[1]) == STATUS_SUCCESS && Clients[1].UrbStatus == USBD_STATUS_SUCCESS);
        HOST_CHECK_MSG(Reopens == 1 && !ReopenStreams && !Pipe->StreamCount && IsListEmpty(&Pipe->StreamList), "closing: %u calls with %u, %u streams are left",
                       (unsigned)Reopens, (unsigned)ReopenStreams, (unsigned)Pipe->StreamCount);
        MakePipeRequest(&Clients[1], 0x36, Pipe);
        HOST_CHECK_MSG(Submit(&Clients[1]) == STATUS_INVALID_DEVICE_STATE && Clients[1].UrbStatus == USBD_STATUS_INVALID_PARAMETER &&
                       Clients[1].Irp.IoStatus.Status == STATUS_INVALID_DEVICE_STATE && Clients[1].Ended == 1, "closing no streams: 0x%x",
                       (unsigned)Clients[1].Irp.IoStatus.Status);
        HOST_CHECK(Reopens == 1 && !Device->DeviceHandleLock);
    }

    /* The controller has no room for them */
    ReopenStatus = MP_STATUS_NO_RESOURCES;
    MakeStreams(&Clients[0], Pipe, 8);
    CheckEnds(&Clients[0], USBD_STATUS_NOT_SUPPORTED, "streams that the controller does not take");
    HOST_CHECK(!Pipe->StreamCount && !Pipe->Endpoint->EndpointProperties.Reserved6);
    ReopenStatus = MP_STATUS_SUCCESS;
    for (Fail = 0; Fail < 8; Fail++)
    {
        MakeStreams(&Clients[0], Pipe, 8);
        ReopenStreams = 0;
        HostPoolFailAfter = Fail;
        CheckEnds(&Clients[0], USBD_STATUS_INSUFFICIENT_RESOURCES, "streams without memory");
        HostPoolFailAfter = -1;
        HOST_CHECK(!Pipe->StreamCount && !ReopenStreams && IsListEmpty(&Pipe->StreamList));
    }

    /* USB 3.2, 8.12.1.4: only bulk endpoints of SuperSpeed have streams */
    Start();
    Pipes[0].MaxPacketSize = 64;
    Handle = AddInterface(Device, 0, 0, Pipes, 1);
    InitializeListHead(&Handle->PipeHandle[0].StreamList);
    MakeStreams(&Clients[0], &Handle->PipeHandle[0], 4);
    CheckEnds(&Clients[0], USBD_STATUS_INVALID_PIPE_HANDLE, "streams at full speed");
}

int main(int argc, char **argv)
{
    static VOID (*const Tests[])(VOID) =
    {
        TestUnknown, TestLengths, TestSetup, TestControlTransfer, TestTransferChecks, TestControlSizes, TestDirections, TestBuffers, TestNoMemory,
        TestGone, TestPipeRequests, TestFrameNumber, TestRootHub, TestStreams, TestLargeTransfers, TestLostPipe,
    };
    ULONG i;

    for (i = 0; i < RTL_NUMBER_OF(Tests); i++)
    {
        if (argc < 2 || (ULONG)atoi(argv[1]) == i)
            Tests[i]();
    }
    End();
    CheckLockOrder();
    return HOST_CHECK_DONE();
}
