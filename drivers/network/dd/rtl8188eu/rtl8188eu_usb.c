/*
 * PROJECT:     LiberNT Realtek RTL8188EU USB Native 802.11 Miniport
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     USB transport, register access, firmware download and TX/RX descriptors
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "rtl8188eu.h"
#include <rsna_ccmp.h>

#define NDEBUG
#include <debug.h>

#define R8E_USB_CONTROL_REQUEST          0x05
#define R8E_CPU_TO_FRAME_MAX             4096

static IO_COMPLETION_ROUTINE Rtl8ReceiveComplete;
static IO_COMPLETION_ROUTINE Rtl8TransmitComplete;

static
NTSTATUS
Rtl8SubmitUrbSync(
    _In_ PR8E_ADAPTER Adapter,
    _Inout_ PURB Urb)
{
    IO_STATUS_BLOCK IoStatus;
    PIO_STACK_LOCATION IoStack;
    KEVENT Event;
    NTSTATUS Status;
    PIRP Irp;

    KeInitializeEvent(&Event, NotificationEvent, FALSE);
    Irp = IoBuildDeviceIoControlRequest(IOCTL_INTERNAL_USB_SUBMIT_URB,
                                        Adapter->LowerDeviceObject,
                                        NULL,
                                        0,
                                        NULL,
                                        0,
                                        TRUE,
                                        &Event,
                                        &IoStatus);
    if (!Irp)
        return STATUS_INSUFFICIENT_RESOURCES;

    IoStack = IoGetNextIrpStackLocation(Irp);
    IoStack->Parameters.Others.Argument1 = Urb;

    Status = IoCallDriver(Adapter->LowerDeviceObject, Irp);
    if (Status == STATUS_PENDING)
    {
        KeWaitForSingleObject(&Event, Executive, KernelMode, FALSE, NULL);
        Status = IoStatus.Status;
    }

    return Status;
}

NTSTATUS
Rtl8VendorRequest(
    _In_ PR8E_ADAPTER Adapter,
    _In_ UCHAR Request,
    _In_ BOOLEAN In,
    _In_ USHORT Value,
    _In_ USHORT Index,
    _Inout_updates_bytes_opt_(Length) PVOID Buffer,
    _In_ USHORT Length)
{
    PVOID Bounce = NULL;
    NTSTATUS Status;
    URB Urb;

    if (Length)
    {
        Bounce = Rtl8Allocate(Length);
        if (!Bounce)
            return STATUS_INSUFFICIENT_RESOURCES;

        if (!In)
            RtlCopyMemory(Bounce, Buffer, Length);
    }

    RtlZeroMemory(&Urb, sizeof(Urb));
    Urb.UrbControlVendorClassRequest.Hdr.Length = sizeof(struct _URB_CONTROL_VENDOR_OR_CLASS_REQUEST);
    Urb.UrbControlVendorClassRequest.Hdr.Function = URB_FUNCTION_VENDOR_DEVICE;
    Urb.UrbControlVendorClassRequest.TransferFlags =
        In ? (USBD_TRANSFER_DIRECTION_IN | USBD_SHORT_TRANSFER_OK) : USBD_TRANSFER_DIRECTION_OUT;
    Urb.UrbControlVendorClassRequest.Request = Request;
    Urb.UrbControlVendorClassRequest.Value = Value;
    Urb.UrbControlVendorClassRequest.Index = Index;
    Urb.UrbControlVendorClassRequest.TransferBuffer = Bounce;
    Urb.UrbControlVendorClassRequest.TransferBufferLength = Length;

    Status = Rtl8SubmitUrbSync(Adapter, &Urb);
    if (NT_SUCCESS(Status) && In && Length)
    {
        if (Urb.UrbControlVendorClassRequest.TransferBufferLength != Length)
            Status = STATUS_DEVICE_DATA_ERROR;
        else
            RtlCopyMemory(Buffer, Bounce, Length);
    }

    Rtl8Free(Bounce);
    return Status;
}

UCHAR
Rtl8Read8(
    _In_ PR8E_ADAPTER Adapter,
    _In_ USHORT Offset)
{
    UCHAR Value = 0xFF;
    NTSTATUS Status;

    Status = Rtl8VendorRequest(Adapter, R8E_USB_CONTROL_REQUEST, TRUE, Offset, 0, &Value, sizeof(Value));
    if (!NT_SUCCESS(Status))
        return 0xFF;

    return Value;
}

USHORT
Rtl8Read16(
    _In_ PR8E_ADAPTER Adapter,
    _In_ USHORT Offset)
{
    USHORT Value = 0xFFFF;
    NTSTATUS Status;

    Status = Rtl8VendorRequest(Adapter, R8E_USB_CONTROL_REQUEST, TRUE, Offset, 0, &Value, sizeof(Value));
    if (!NT_SUCCESS(Status))
        return 0xFFFF;

    return Value;
}

ULONG
Rtl8Read32(
    _In_ PR8E_ADAPTER Adapter,
    _In_ USHORT Offset)
{
    ULONG Value = 0xFFFFFFFF;
    NTSTATUS Status;

    Status = Rtl8VendorRequest(Adapter, R8E_USB_CONTROL_REQUEST, TRUE, Offset, 0, &Value, sizeof(Value));
    if (!NT_SUCCESS(Status))
        return 0xFFFFFFFF;

    return Value;
}

VOID
Rtl8Write8(
    _In_ PR8E_ADAPTER Adapter,
    _In_ USHORT Offset,
    _In_ UCHAR Value)
{
    Rtl8VendorRequest(Adapter, R8E_USB_CONTROL_REQUEST, FALSE, Offset, 0, &Value, sizeof(Value));
}

VOID
Rtl8Write16(
    _In_ PR8E_ADAPTER Adapter,
    _In_ USHORT Offset,
    _In_ USHORT Value)
{
    Rtl8VendorRequest(Adapter, R8E_USB_CONTROL_REQUEST, FALSE, Offset, 0, &Value, sizeof(Value));
}

VOID
Rtl8Write32(
    _In_ PR8E_ADAPTER Adapter,
    _In_ USHORT Offset,
    _In_ ULONG Value)
{
    Rtl8VendorRequest(Adapter, R8E_USB_CONTROL_REQUEST, FALSE, Offset, 0, &Value, sizeof(Value));
}

NTSTATUS
Rtl8WriteBlock(
    _In_ PR8E_ADAPTER Adapter,
    _In_ USHORT Offset,
    _In_reads_bytes_(Length) const VOID* Buffer,
    _In_ ULONG Length)
{
    const UCHAR* Bytes = Buffer;
    ULONG Chunk;
    NTSTATUS Status;

    while (Length)
    {
        Chunk = min(Length, R8E_FW_WRITE_BLOCK_SIZE);
        Status = Rtl8VendorRequest(Adapter, R8E_USB_CONTROL_REQUEST, FALSE, Offset, 0, (PVOID)Bytes, (USHORT)Chunk);
        if (!NT_SUCCESS(Status))
            return Status;

        Bytes += Chunk;
        Offset = (USHORT)(Offset + Chunk);
        Length -= Chunk;
    }

    return STATUS_SUCCESS;
}

static
NTSTATUS
Rtl8GetDescriptor(
    _In_ PR8E_ADAPTER Adapter,
    _In_ UCHAR Type,
    _Out_writes_bytes_(Length) PVOID Buffer,
    _In_ ULONG Length,
    _Out_ PULONG Returned)
{
    NTSTATUS Status;
    URB Urb;

    RtlZeroMemory(&Urb, sizeof(Urb));
    UsbBuildGetDescriptorRequest(&Urb,
                                 sizeof(struct _URB_CONTROL_DESCRIPTOR_REQUEST),
                                 Type,
                                 0,
                                 0,
                                 Buffer,
                                 NULL,
                                 Length,
                                 NULL);

    Status = Rtl8SubmitUrbSync(Adapter, &Urb);
    *Returned = Urb.UrbControlDescriptorRequest.TransferBufferLength;
    return Status;
}

NTSTATUS
Rtl8UsbInitialize(
    _In_ PR8E_ADAPTER Adapter)
{
    USB_CONFIGURATION_DESCRIPTOR Header;
    USBD_INTERFACE_LIST_ENTRY Interfaces[2];
    PUSB_INTERFACE_DESCRIPTOR Interface;
    PUSBD_INTERFACE_INFORMATION Info;
    PUSBD_PIPE_INFORMATION Pipe;
    NTSTATUS Status;
    ULONG Returned, i;
    PURB Urb;

    RtlZeroMemory(&Header, sizeof(Header));
    Status = Rtl8GetDescriptor(Adapter, USB_CONFIGURATION_DESCRIPTOR_TYPE, &Header, sizeof(Header), &Returned);
    if (!NT_SUCCESS(Status) || Returned < sizeof(Header) || Header.wTotalLength < sizeof(Header))
        return NT_SUCCESS(Status) ? STATUS_DEVICE_DATA_ERROR : Status;

    Adapter->ConfigurationDescriptor = Rtl8Allocate(Header.wTotalLength);
    if (!Adapter->ConfigurationDescriptor)
        return STATUS_INSUFFICIENT_RESOURCES;

    Status = Rtl8GetDescriptor(Adapter,
                               USB_CONFIGURATION_DESCRIPTOR_TYPE,
                               Adapter->ConfigurationDescriptor,
                               Header.wTotalLength,
                               &Returned);
    if (!NT_SUCCESS(Status) || Returned != Header.wTotalLength)
        return NT_SUCCESS(Status) ? STATUS_DEVICE_DATA_ERROR : Status;

    Interface = USBD_ParseConfigurationDescriptorEx(Adapter->ConfigurationDescriptor,
                                                    Adapter->ConfigurationDescriptor,
                                                    0,
                                                    0,
                                                    -1,
                                                    -1,
                                                    -1);
    if (!Interface)
        return STATUS_DEVICE_CONFIGURATION_ERROR;

    RtlZeroMemory(Interfaces, sizeof(Interfaces));
    Interfaces[0].InterfaceDescriptor = Interface;

    Urb = USBD_CreateConfigurationRequestEx(Adapter->ConfigurationDescriptor, Interfaces);
    if (!Urb)
        return STATUS_INSUFFICIENT_RESOURCES;

    Info = Interfaces[0].Interface;
    for (i = 0; i < Info->NumberOfPipes; i++)
        Info->Pipes[i].MaximumTransferSize = R8E_RX_BUFFER_SIZE;

    Status = Rtl8SubmitUrbSync(Adapter, Urb);
    if (NT_SUCCESS(Status))
    {
        Adapter->ConfigurationHandle = Urb->UrbSelectConfiguration.ConfigurationHandle;
        Info = Interfaces[0].Interface;
        for (i = 0; i < Info->NumberOfPipes; i++)
        {
            Pipe = &Info->Pipes[i];
            if (Pipe->PipeType != UsbdPipeTypeBulk)
                continue;

            if (USB_ENDPOINT_DIRECTION_IN(Pipe->EndpointAddress))
            {
                if (!Adapter->BulkInPipe)
                    Adapter->BulkInPipe = Pipe->PipeHandle;
            }
            else if (!Adapter->BulkOutPipe)
            {
                Adapter->BulkOutPipe = Pipe->PipeHandle;
                Adapter->BulkOutPacketSize = Pipe->MaximumPacketSize;
            }
        }
    }

    ExFreePool(Urb);
    if (!NT_SUCCESS(Status))
        return Status;

    if (!Adapter->BulkInPipe || !Adapter->BulkOutPipe)
        return STATUS_DEVICE_CONFIGURATION_ERROR;

    for (i = 0; i < R8E_RX_URBS; i++)
    {
        Adapter->Rx[i].Adapter = Adapter;
        Adapter->Rx[i].Index = i;
        Adapter->Rx[i].Buffer = Rtl8Allocate(R8E_RX_BUFFER_SIZE);
        Adapter->Rx[i].Irp = IoAllocateIrp(Adapter->LowerDeviceObject->StackSize, FALSE);
        if (!Adapter->Rx[i].Buffer || !Adapter->Rx[i].Irp)
            return STATUS_INSUFFICIENT_RESOURCES;
    }

    for (i = 0; i < R8E_TX_URBS; i++)
    {
        Adapter->Tx[i].Adapter = Adapter;
        Adapter->Tx[i].Index = i;
        Adapter->Tx[i].Buffer = Rtl8Allocate(R8E_TX_BUFFER_SIZE);
        Adapter->Tx[i].Irp = IoAllocateIrp(Adapter->LowerDeviceObject->StackSize, FALSE);
        if (!Adapter->Tx[i].Buffer || !Adapter->Tx[i].Irp)
            return STATUS_INSUFFICIENT_RESOURCES;
    }

    return STATUS_SUCCESS;
}

VOID
Rtl8UsbCleanup(
    _In_ PR8E_ADAPTER Adapter)
{
    ULONG i;

    for (i = 0; i < R8E_RX_URBS; i++)
    {
        if (Adapter->Rx[i].Irp)
            IoFreeIrp(Adapter->Rx[i].Irp);
        Rtl8Free(Adapter->Rx[i].Buffer);
    }

    for (i = 0; i < R8E_TX_URBS; i++)
    {
        if (Adapter->Tx[i].Irp)
            IoFreeIrp(Adapter->Tx[i].Irp);
        Rtl8Free(Adapter->Tx[i].Buffer);
    }

    Rtl8Free(Adapter->ConfigurationDescriptor);
    Adapter->ConfigurationDescriptor = NULL;
}

static
VOID
Rtl8SubmitBulk(
    _In_ PR8E_URB_CONTEXT Context,
    _In_ USBD_PIPE_HANDLE Pipe,
    _In_ ULONG Length,
    _In_ BOOLEAN In,
    _In_ PIO_COMPLETION_ROUTINE Completion)
{
    PIO_STACK_LOCATION IoStack;

    IoReuseIrp(Context->Irp, STATUS_SUCCESS);
    RtlZeroMemory(&Context->Urb, sizeof(Context->Urb));
    UsbBuildInterruptOrBulkTransferRequest(&Context->Urb,
                                           sizeof(struct _URB_BULK_OR_INTERRUPT_TRANSFER),
                                           Pipe,
                                           Context->Buffer,
                                           NULL,
                                           Length,
                                           In ? (USBD_TRANSFER_DIRECTION_IN | USBD_SHORT_TRANSFER_OK)
                                              : USBD_TRANSFER_DIRECTION_OUT,
                                           NULL);

    IoStack = IoGetNextIrpStackLocation(Context->Irp);
    IoStack->MajorFunction = IRP_MJ_INTERNAL_DEVICE_CONTROL;
    IoStack->Parameters.DeviceIoControl.IoControlCode = IOCTL_INTERNAL_USB_SUBMIT_URB;
    IoStack->Parameters.Others.Argument1 = &Context->Urb;
    IoSetCompletionRoutine(Context->Irp, Completion, Context, TRUE, TRUE, TRUE);

    IoCallDriver(Context->Adapter->LowerDeviceObject, Context->Irp);
}

static
ULONG
Rtl8FrameHeaderLength(
    _In_reads_bytes_(Length) const UCHAR* Frame,
    _In_ ULONG Length)
{
    ULONG HeaderLength = DOT11_HEADER_LENGTH;

    if (Length < 2)
        return Length;

    if ((Frame[0] & DOT11_FC0_TYPE_MASK) == DOT11_FC0_TYPE_CTRL)
        return min(Length, 16);

    if ((Frame[0] & DOT11_FC0_TYPE_MASK) == DOT11_FC0_TYPE_DATA)
    {
        if ((Frame[1] & (DOT11_FC1_TODS | DOT11_FC1_FROMDS)) == (DOT11_FC1_TODS | DOT11_FC1_FROMDS))
            HeaderLength += R8E_ADDRESS_LENGTH;
        if (Frame[0] & DOT11_QOS_SUBTYPE)
        {
            HeaderLength += 2;
            if (Frame[1] & 0x80)
                HeaderLength += 4;
        }
    }
    else if (Frame[1] & 0x80)
    {
        HeaderLength += 4;
    }

    return min(HeaderLength, Length);
}

static
BOOLEAN
Rtl8InsertTxCryptoHeader(
    _Inout_updates_bytes_(*Length + 8) PUCHAR Frame,
    _Inout_ PULONG Length,
    _In_ ULONG HeaderLength,
    _In_ ULONG Cipher,
    _In_ UCHAR KeyIndex,
    _In_ ULONGLONG Pn,
    _In_ ULONG MaxLength)
{
    PUCHAR Header;

    if (*Length < HeaderLength || *Length > MaxLength - 8)
        return FALSE;

    RtlMoveMemory(Frame + HeaderLength + 8, Frame + HeaderLength, *Length - HeaderLength);
    Header = Frame + HeaderLength;
    if (Cipher == R8E_CIPHER_AES)
    {
        Header[0] = (UCHAR)Pn;
        Header[1] = (UCHAR)(Pn >> 8);
        Header[2] = 0;
        Header[3] = (UCHAR)(0x20 | ((KeyIndex & 3) << 6));
        Header[4] = (UCHAR)(Pn >> 16);
        Header[5] = (UCHAR)(Pn >> 24);
        Header[6] = (UCHAR)(Pn >> 32);
        Header[7] = (UCHAR)(Pn >> 40);
    }
    else if (Cipher == R8E_CIPHER_TKIP)
    {
        USHORT Iv16 = (USHORT)Pn;
        ULONG Iv32 = (ULONG)(Pn >> 16);

        Header[0] = (UCHAR)(Iv16 >> 8);
        Header[1] = (UCHAR)(((Iv16 >> 8) | 0x20) & 0x7f);
        Header[2] = (UCHAR)Iv16;
        Header[3] = (UCHAR)(((KeyIndex & 3) << 6) | 0x20);
        Header[4] = (UCHAR)Iv32;
        Header[5] = (UCHAR)(Iv32 >> 8);
        Header[6] = (UCHAR)(Iv32 >> 16);
        Header[7] = (UCHAR)(Iv32 >> 24);
    }
    else
    {
        RtlMoveMemory(Frame + HeaderLength, Frame + HeaderLength + 8, *Length - HeaderLength);
        return FALSE;
    }

    *Length += 8;
    return TRUE;
}

static
BOOLEAN
Rtl8StripRxCrypto(
    _Inout_updates_bytes_(*Length) PUCHAR Frame,
    _Inout_ PULONG Length,
    _In_ ULONG HeaderLength,
    _In_ ULONG Security)
{
    if (*Length < HeaderLength)
        return FALSE;

    if (Security == 4)
    {
        if (*Length < HeaderLength + 16)
            return FALSE;
        RtlMoveMemory(Frame + HeaderLength,
                      Frame + HeaderLength + 8,
                      *Length - HeaderLength - 16);
        *Length -= 16;
    }
    else if (Security == 2 || Security == 3)
    {
        if (*Length < HeaderLength + 12)
            return FALSE;
        RtlMoveMemory(Frame + HeaderLength,
                      Frame + HeaderLength + 8,
                      *Length - HeaderLength - 12);
        *Length -= 12;
    }
    else if (Security == 1 || Security == 5)
    {
        if (*Length < HeaderLength + 4)
            return FALSE;
        *Length -= 4;
    }
    else
    {
        return FALSE;
    }

    return TRUE;
}

static
BOOLEAN
Rtl8SoftwareDecrypt(
    _In_ PR8E_ADAPTER Adapter,
    _Inout_updates_bytes_(*Length) PUCHAR Frame,
    _Inout_ PULONG Length)
{
    ULONG HeaderLength = Rtl8FrameHeaderLength(Frame, *Length);
    PUCHAR Body = Frame + HeaderLength;
    BOOLEAN Group = (Frame[4] & 0x01) != 0;
    ULONGLONG Pn = 0;
    UCHAR KeyId, Tk[16];
    BOOLEAN Valid;

    if (*Length < HeaderLength + RSNA_CCMP_HDR_LEN + RSNA_CCMP_MIC_LEN)
        return FALSE;
    KeyId = Body[3] >> 6;

    NdisAcquireSpinLock(&Adapter->Lock);
    Valid = Adapter->SoftwareCrypto && (Group ? Adapter->GroupKeyValid[KeyId] : Adapter->MgmtKeyValid);
    if (Valid)
        RtlCopyMemory(Tk, Group ? Adapter->GroupKey[KeyId] : Adapter->MgmtTk, sizeof(Tk));
    NdisReleaseSpinLock(&Adapter->Lock);
    if (!Valid)
        return FALSE;

    Valid = RsnaCcmpDecrypt(Tk, Frame, HeaderLength, Body, *Length - HeaderLength, Body, &Pn) == 0;
    RtlSecureZeroMemory(Tk, sizeof(Tk));
    if (!Valid)
        return FALSE;

    NdisAcquireSpinLock(&Adapter->Lock);
    if (Group)
    {
        Valid = Pn > Adapter->GroupRxPn[KeyId];
        if (Valid)
            Adapter->GroupRxPn[KeyId] = Pn;
    }
    else
    {
        Valid = Pn > Adapter->DataRxPn;
        if (Valid)
            Adapter->DataRxPn = Pn;
    }
    NdisReleaseSpinLock(&Adapter->Lock);
    if (!Valid)
        return FALSE;

    Frame[1] &= ~DOT11_FC1_PROTECTED;
    *Length -= RSNA_CCMP_HDR_LEN + RSNA_CCMP_MIC_LEN;
    return TRUE;
}

static
BOOLEAN
Rtl8SoftwareEncrypt(
    _In_ PR8E_ADAPTER Adapter,
    _Inout_updates_bytes_(*Length + RSNA_CCMP_HDR_LEN + RSNA_CCMP_MIC_LEN) PUCHAR Frame,
    _Inout_ PULONG Length)
{
    ULONG HeaderLength, BodyLength;
    ULONGLONG Pn = 0;
    UCHAR Tk[16];
    BOOLEAN Valid;

    if ((Frame[0] & DOT11_FC0_TYPE_MASK) != DOT11_FC0_TYPE_DATA || (Frame[4] & 0x01))
        return FALSE;

    NdisAcquireSpinLock(&Adapter->Lock);
    Valid = Adapter->SoftwareCrypto && Adapter->MgmtKeyValid;
    if (Valid)
    {
        Pn = ++Adapter->MgmtTxPn;
        RtlCopyMemory(Tk, Adapter->MgmtTk, sizeof(Tk));
    }
    NdisReleaseSpinLock(&Adapter->Lock);
    if (!Valid)
        return FALSE;

    HeaderLength = Rtl8FrameHeaderLength(Frame, *Length);
    BodyLength = *Length - HeaderLength;
    RtlMoveMemory(Frame + HeaderLength + RSNA_CCMP_HDR_LEN, Frame + HeaderLength, BodyLength);
    Frame[1] |= DOT11_FC1_PROTECTED;
    RsnaCcmpEncrypt(Tk, Frame, HeaderLength, Pn, 0,
                    Frame + HeaderLength + RSNA_CCMP_HDR_LEN, BodyLength,
                    Frame + HeaderLength);
    RtlSecureZeroMemory(Tk, sizeof(Tk));
    *Length += RSNA_CCMP_HDR_LEN + RSNA_CCMP_MIC_LEN;
    return TRUE;
}

static
LONG
Rtl8RssiFromPhyStats(
    _In_ PR8E_ADAPTER Adapter,
    _In_reads_bytes_opt_(32) const UCHAR* Stats,
    _In_ ULONG RxMcs)
{
    static const CHAR Lna0[8] = { 17, -1, -13, -29, -32, -35, -38, -41 };
    static const CHAR Lna1[8] = { 29, 20, 12, 3, -6, -15, -24, -33 };
    UCHAR Agc, LnaIndex, VgaIndex;
    LONG Gain;

    if (!Stats)
        return -100;

    if (RxMcs < 4)
    {
        Agc = Stats[5];
        LnaIndex = (Agc >> 5) & 0x7;
        VgaIndex = Agc & 0x1f;
        Gain = Adapter->ChipCut >= 8 ? Lna0[LnaIndex] : Lna1[LnaIndex];
        return Gain - (2 * VgaIndex);
    }

    return ((LONG)(Stats[4] >> 1)) - 110;
}

static
VOID
Rtl8ProcessReceiveBuffer(
    _In_ PR8E_ADAPTER Adapter,
    _In_reads_bytes_(Length) PUCHAR Buffer,
    _In_ ULONG Length)
{
    ULONG Offset = 0, PktOffset, PacketLength, DrvInfo, ShiftField;
    ULONG RxMcs, Rate, Security;
    LONG Rssi;
    PUCHAR Frame, Stats;
    BOOLEAN HwDecrypted, PhyStats;
    int Packets = -1;

    while (Length - Offset >= R8E_RX_DESC_SIZE)
    {
        ULONG W0 = *(PULONG)(Buffer + Offset);
        ULONG W2 = *(PULONG)(Buffer + Offset + 8);
        ULONG W3 = *(PULONG)(Buffer + Offset + 12);

        PacketLength = W0 & R8E_RXD_PKT_LEN_MASK;
        DrvInfo = ((W0 >> R8E_RXD_DRVINFO_SHIFT) & 0xf) * 8;
        Security = (W0 >> R8E_RXD_SECURITY_SHIFT) & 0x7;
        ShiftField = (W0 >> R8E_RXD_SHIFT_SHIFT) & 0x3;
        PhyStats = (W0 & R8E_RXD_PHY_STATS) != 0;
        if (Packets == -1)
            Packets = (int)((W2 >> R8E_RXD_PKT_CNT_SHIFT) & 0xff);

        PktOffset = (PacketLength + DrvInfo + ShiftField + R8E_RX_DESC_SIZE + 127) & ~127UL;
        if (PktOffset > Length - Offset)
            PktOffset = Length - Offset;

        if (PacketLength >= 10 && PacketLength <= R8E_MAX_80211_FRAME &&
            R8E_RX_DESC_SIZE + DrvInfo + ShiftField + PacketLength <= Length - Offset &&
            !(W0 & (R8E_RXD_CRC32 | R8E_RXD_ICVERR)))
        {
            Stats = PhyStats ? Buffer + Offset + R8E_RX_DESC_SIZE : NULL;
            Frame = Buffer + Offset + R8E_RX_DESC_SIZE + DrvInfo + ShiftField;
            HwDecrypted = (Security != 0) && !(W0 & R8E_RXD_SWDEC);
            RxMcs = W3 & R8E_RXD_RXMCS_MASK;
            Rate = (W3 & R8E_RXD_RXMCS_RXHT) ? (R8E_DESC_RATE_MCS0 + RxMcs) : RxMcs;
            Rssi = Rtl8RssiFromPhyStats(Adapter, Stats, RxMcs);

            if ((W3 & R8E_RXD_RPT_SEL_MASK) == 0)
            {
                if ((Frame[0] & DOT11_FC0_TYPE_MASK) == DOT11_FC0_TYPE_MGMT)
                {
                    Rtl8MlmeReceive(Adapter, Frame, PacketLength, Rssi, HwDecrypted);
                }
                else if ((Frame[0] & DOT11_FC0_TYPE_MASK) == DOT11_FC0_TYPE_DATA)
                {
                    ULONG FrameLength = PacketLength;

                    if (Frame[1] & DOT11_FC1_PROTECTED)
                    {
                        if (HwDecrypted)
                        {
                            ULONG HeaderLength;

                            HeaderLength = Rtl8FrameHeaderLength(Frame, FrameLength);
                            if (!Rtl8StripRxCrypto(Frame, &FrameLength, HeaderLength, Security))
                                goto NextPacket;
                            Frame[1] &= ~DOT11_FC1_PROTECTED;
                        }
                        else if (Adapter->SoftwareCrypto)
                        {
                            if (!Rtl8SoftwareDecrypt(Adapter, Frame, &FrameLength))
                                goto NextPacket;
                        }
                        else
                            goto NextPacket;
                    }

                    Rtl8ReceiveData(Adapter, Frame, FrameLength, Rssi, Rate);
                }
            }
            else if (W0 & R8E_RXD_RPT_SEL_MASK)
            {
                Adapter->RxOk++;
            }
        }
        else if (W0 & (R8E_RXD_CRC32 | R8E_RXD_ICVERR))
        {
            Adapter->RxError++;
        }

NextPacket:
        Packets--;
        if (Packets <= 0 || PktOffset == 0)
            return;
        Offset += PktOffset;
    }
}

static
NTSTATUS
NTAPI
Rtl8ReceiveComplete(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp,
    _In_reads_opt_(_Inexpressible_("varies")) PVOID Context)
{
    PR8E_URB_CONTEXT Rx = Context;
    PR8E_ADAPTER Adapter = Rx->Adapter;

    UNREFERENCED_PARAMETER(DeviceObject);

    if (NT_SUCCESS(Irp->IoStatus.Status) && !Adapter->Halting)
    {
        Rtl8ProcessReceiveBuffer(Adapter,
                                 Rx->Buffer,
                                 Rx->Urb.UrbBulkOrInterruptTransfer.TransferBufferLength);
    }

    if (!Adapter->Halting && Irp->IoStatus.Status != STATUS_CANCELLED &&
        Irp->IoStatus.Status != STATUS_DEVICE_NOT_CONNECTED &&
        Irp->IoStatus.Status != STATUS_NO_SUCH_DEVICE)
    {
        Rtl8SubmitBulk(Rx, Adapter->BulkInPipe, R8E_RX_BUFFER_SIZE, TRUE, Rtl8ReceiveComplete);
    }
    else
    {
        Rx->InUse = FALSE;
        InterlockedDecrement(&Adapter->RxPending);
    }

    return STATUS_MORE_PROCESSING_REQUIRED;
}

NTSTATUS
Rtl8StartReceive(
    _In_ PR8E_ADAPTER Adapter)
{
    ULONG i;

    for (i = 0; i < R8E_RX_URBS; i++)
    {
        if (Adapter->Rx[i].InUse)
            continue;

        Adapter->Rx[i].InUse = TRUE;
        InterlockedIncrement(&Adapter->RxPending);
        Rtl8SubmitBulk(&Adapter->Rx[i], Adapter->BulkInPipe, R8E_RX_BUFFER_SIZE, TRUE, Rtl8ReceiveComplete);
    }

    return STATUS_SUCCESS;
}

VOID
Rtl8StopIo(
    _In_ PR8E_ADAPTER Adapter)
{
    ULONG i, Wait;

    for (i = 0; i < R8E_RX_URBS; i++)
    {
        if (Adapter->Rx[i].InUse)
            IoCancelIrp(Adapter->Rx[i].Irp);
    }

    for (i = 0; i < R8E_TX_URBS; i++)
    {
        if (Adapter->Tx[i].InUse)
            IoCancelIrp(Adapter->Tx[i].Irp);
    }

    for (Wait = 0; Wait < 500 && (Adapter->RxPending || Adapter->TxPending); Wait++)
        Rtl8Sleep(10);
}

static
NTSTATUS
NTAPI
Rtl8TransmitComplete(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp,
    _In_reads_opt_(_Inexpressible_("varies")) PVOID Context)
{
    PR8E_URB_CONTEXT Tx = Context;
    PR8E_ADAPTER Adapter = Tx->Adapter;
    PNET_BUFFER_LIST Nbl = Tx->Nbl;

    UNREFERENCED_PARAMETER(DeviceObject);

    if (NT_SUCCESS(Irp->IoStatus.Status))
        Adapter->TxOk++;
    else
        Adapter->TxError++;

    Tx->Nbl = NULL;
    NdisAcquireSpinLock(&Adapter->TxLock);
    Tx->InUse = FALSE;
    NdisReleaseSpinLock(&Adapter->TxLock);
    InterlockedDecrement(&Adapter->TxPending);

    if (Nbl)
    {
        NET_BUFFER_LIST_STATUS(Nbl) = NT_SUCCESS(Irp->IoStatus.Status) ? NDIS_STATUS_SUCCESS : NDIS_STATUS_FAILURE;
        NdisMSendNetBufferListsComplete(Adapter->MiniportAdapterHandle, Nbl, NDIS_SEND_COMPLETE_FLAGS_DISPATCH_LEVEL);
    }

    if (!Adapter->Halting)
        Rtl8TxPump(Adapter, TRUE);

    return STATUS_MORE_PROCESSING_REQUIRED;
}

static
PR8E_URB_CONTEXT
Rtl8AcquireTx(
    _In_ PR8E_ADAPTER Adapter)
{
    PR8E_URB_CONTEXT Tx = NULL;
    ULONG i;

    NdisAcquireSpinLock(&Adapter->TxLock);
    for (i = 0; i < R8E_TX_URBS; i++)
    {
        if (!Adapter->Tx[i].InUse)
        {
            Tx = &Adapter->Tx[i];
            Tx->InUse = TRUE;
            break;
        }
    }
    NdisReleaseSpinLock(&Adapter->TxLock);

    return Tx;
}

static
VOID
Rtl8ReleaseTx(
    _In_ PR8E_ADAPTER Adapter,
    _In_ PR8E_URB_CONTEXT Tx)
{
    NdisAcquireSpinLock(&Adapter->TxLock);
    Tx->InUse = FALSE;
    NdisReleaseSpinLock(&Adapter->TxLock);
}

typedef struct _R8E_TX_DESC
{
    USHORT PktSize;
    UCHAR PktOffset;
    UCHAR TxDw0;
    ULONG TxDw1;
    ULONG TxDw2;
    ULONG TxDw3;
    ULONG TxDw4;
    ULONG TxDw5;
    ULONG TxDw6;
    USHORT Csum;
    USHORT TxDw7;
} R8E_TX_DESC, *PR8E_TX_DESC;

static
VOID
Rtl8FillTxChecksum(
    _Inout_ PR8E_TX_DESC Desc)
{
    PUSHORT Words = (PUSHORT)Desc;
    USHORT Sum = 0;
    ULONG i;

    Desc->Csum = 0;
    for (i = 0; i < sizeof(*Desc) / sizeof(USHORT); i++)
        Sum ^= Words[i];
    Desc->Csum = Sum;
}

static
VOID
Rtl8SubmitTx(
    _In_ PR8E_ADAPTER Adapter,
    _In_ PR8E_URB_CONTEXT Tx,
    _In_ ULONG Length,
    _In_ BOOLEAN Management,
    _In_ BOOLEAN Exempt,
    _In_opt_ PNET_BUFFER_LIST Nbl)
{
    PR8E_TX_DESC Desc = (PR8E_TX_DESC)Tx->Buffer;
    PUCHAR Frame = Tx->Buffer + R8E_TX_DESC_SIZE;
    BOOLEAN Multicast = (Frame[4] & 0x01) != 0;
    BOOLEAN Protected;
    ULONG Cipher = R8E_CIPHER_NONE;
    ULONG Queue;
    ULONG Rate;
    ULONG Seq;
    ULONG SecBits = 0;
    ULONG Total;
    ULONG HeaderLength;
    ULONGLONG Pn = 0;
    UCHAR KeyIndex = 0;

    if (Management)
    {
        Queue = R8E_TXDESC_QUEUE_MGNT;
        Rate = R8E_DESC_RATE_1M;
        Protected = FALSE;
    }
    else
    {
        Queue = R8E_TXDESC_QUEUE_BE;
        Rate = R8E_DESC_RATE_54M;
        Protected = !Exempt &&
                    (Multicast ? Adapter->GroupKeyInstalled : Adapter->PairwiseKeyInstalled) &&
                    (Frame[0] & DOT11_FC0_TYPE_MASK) == DOT11_FC0_TYPE_DATA;
        Cipher = Multicast ? Adapter->GroupCipher : Adapter->PairwiseCipher;
    }

    if (Protected)
    {
        HeaderLength = Rtl8FrameHeaderLength(Frame, Length);
        if (Length < HeaderLength ||
            Length > R8E_TX_BUFFER_SIZE - R8E_TX_DESC_SIZE - 8 ||
            (Cipher != R8E_CIPHER_AES && Cipher != R8E_CIPHER_TKIP))
        {
            Protected = FALSE;
        }
    }

    if (Protected)
    {
        NdisAcquireSpinLock(&Adapter->Lock);
        if (Multicast)
        {
            KeyIndex = (UCHAR)Adapter->GroupKeyIndex;
            if (KeyIndex < RTL_NUMBER_OF(Adapter->GroupTxPn))
                Pn = ++Adapter->GroupTxPn[KeyIndex];
        }
        else
        {
            KeyIndex = (UCHAR)Adapter->PairwiseKeyIndex;
            Pn = ++Adapter->PairwiseTxPn;
        }
        NdisReleaseSpinLock(&Adapter->Lock);

        if (Rtl8InsertTxCryptoHeader(Frame, &Length, HeaderLength, Cipher, KeyIndex, Pn,
                                     R8E_TX_BUFFER_SIZE - R8E_TX_DESC_SIZE))
        {
            Frame[1] |= DOT11_FC1_PROTECTED;
            SecBits = (Cipher == R8E_CIPHER_TKIP) ? R8E_TXDESC_SEC_RC4 : R8E_TXDESC_SEC_AES;
        }
    }

    NdisAcquireSpinLock(&Adapter->Lock);
    Seq = Adapter->SequenceNumber++ & 0x0fff;
    NdisReleaseSpinLock(&Adapter->Lock);
    Frame[22] = (UCHAR)(Seq << 4);
    Frame[23] = (UCHAR)((Seq >> 4) & 0x0f);

    RtlZeroMemory(Desc, sizeof(*Desc));
    Desc->PktSize = (USHORT)Length;
    Desc->PktOffset = R8E_TX_DESC_SIZE;
    Desc->TxDw0 = (UCHAR)(R8E_TXDESC_OWN | R8E_TXDESC_FIRST_SEGMENT | R8E_TXDESC_LAST_SEGMENT);
    if (Multicast)
        Desc->TxDw0 |= R8E_TXDESC_BROADMULTICAST;
    Desc->TxDw1 = (Queue << R8E_TXDESC_QUEUE_SHIFT) | SecBits | R8E_TXDESC_AGG_BREAK;
    Desc->TxDw2 = R8E_TXDESC_ANTENNA_SELECT_A | R8E_TXDESC_ANTENNA_SELECT_B;
    Desc->TxDw3 = Seq << R8E_TXDESC_SEQ_SHIFT;
    Desc->TxDw4 = R8E_TXDESC_USE_DRIVER_RATE;
    Desc->TxDw5 = Rate;
    if (Management)
        Desc->TxDw5 |= R8E_TXDESC_RETRY_LIMIT_ENABLE | (6UL << R8E_TXDESC_RETRY_LIMIT_SHIFT);
    else
        Desc->TxDw5 |= R8E_TXDESC_DATA_RATE_FB;
    Desc->TxDw7 = (USHORT)(R8E_TXDESC_ANTENNA_SELECT_C >> 16);
    Rtl8FillTxChecksum(Desc);

    Total = R8E_TX_DESC_SIZE + Length;
    Tx->Nbl = Nbl;
    InterlockedIncrement(&Adapter->TxPending);
    Adapter->TxBytes += Length;
    Rtl8SubmitBulk(Tx, Adapter->BulkOutPipe, Total, FALSE, Rtl8TransmitComplete);
}

NTSTATUS
Rtl8SendFrame(
    _In_ PR8E_ADAPTER Adapter,
    _In_reads_bytes_(Length) const UCHAR* Frame,
    _In_ ULONG Length,
    _In_ BOOLEAN Management,
    _In_opt_ PNET_BUFFER_LIST Nbl)
{
    PR8E_URB_CONTEXT Tx;

    if (Length < DOT11_HEADER_LENGTH || Length > R8E_MAX_80211_FRAME)
        return STATUS_INVALID_PARAMETER;

    Tx = Rtl8AcquireTx(Adapter);
    if (!Tx)
        return STATUS_DEVICE_BUSY;

    RtlCopyMemory(Tx->Buffer + R8E_TX_DESC_SIZE, Frame, Length);
    Rtl8SubmitTx(Adapter, Tx, Length, Management, FALSE, Nbl);
    return STATUS_PENDING;
}

NTSTATUS
Rtl8SendNetBuffer(
    _In_ PR8E_ADAPTER Adapter,
    _In_ PNET_BUFFER NetBuffer,
    _In_ BOOLEAN Exempt,
    _In_opt_ PNET_BUFFER_LIST Nbl)
{
    ULONG Length = NET_BUFFER_DATA_LENGTH(NetBuffer);
    PR8E_URB_CONTEXT Tx;
    PUCHAR Storage, Data;

    if (Length < DOT11_HEADER_LENGTH || Length > R8E_MAX_80211_FRAME)
        return STATUS_INVALID_PARAMETER;

    Tx = Rtl8AcquireTx(Adapter);
    if (!Tx)
        return STATUS_DEVICE_BUSY;

    Storage = Tx->Buffer + R8E_TX_DESC_SIZE;
    Data = NdisGetDataBuffer(NetBuffer, Length, Storage, 1, 0);
    if (!Data)
    {
        Rtl8ReleaseTx(Adapter, Tx);
        return STATUS_INVALID_PARAMETER;
    }

    if (Data != Storage)
        RtlCopyMemory(Storage, Data, Length);

    if (!Exempt)
        Rtl8SoftwareEncrypt(Adapter, Storage, &Length);

    Rtl8SubmitTx(Adapter, Tx, Length, FALSE, Exempt, Nbl);
    return STATUS_PENDING;
}

ULONG
Rtl8FreeTxCount(
    _In_ PR8E_ADAPTER Adapter)
{
    ULONG Count = 0, i;

    NdisAcquireSpinLock(&Adapter->TxLock);
    for (i = 0; i < R8E_TX_URBS; i++)
    {
        if (!Adapter->Tx[i].InUse)
            Count++;
    }
    NdisReleaseSpinLock(&Adapter->TxLock);

    return Count;
}
