/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The memory of a USB transfer: its layout, its reuse, its number and the buffer in place of the client's one
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "usbport_fixture.h"
#include "drivers/usb/usbport/urb.c"

#define MAX_PAGES 20
#define FILL 0x5A
#define STREAM 7

typedef struct _REQUEST
{
    URB Urb;
    IRP Irp;
    IO_STACK_LOCATION Stack[2];
    MDL Mdl;
    PFN_NUMBER Pages[MAX_PAGES];
} REQUEST;

/* One bit, so that a set of them fits a mask */
enum { Read = 1, HighPages = 2, Unmapped = 4, OwnMdl = 8 };

static PUSBPORT_DEVICE_EXTENSION Extension = &Controller.Extension;
static USBPORT_DEVICE_HANDLE Device;
static USBPORT_PIPE_HANDLE Pipe;
static PUSBPORT_ENDPOINT Endpoint;
static REQUEST Requests[24];
static UCHAR Memory[MAX_PAGES * PAGE_SIZE] __attribute__((aligned(PAGE_SIZE)));
static ULONG Mdls, Allocations, Alignment, BaseBuffers;
static LONG FailMdls;

/* The common buffers of the controller */
static struct
{
    PUCHAR Block;
    ULONG Length;
    PHYSICAL_ADDRESS Address;
} Common[64];

PMDL NTAPI IoAllocateMdl(PVOID VirtualAddress, ULONG Length, BOOLEAN SecondaryBuffer, BOOLEAN ChargeQuota, PIRP Irp)
{
    PMDL Mdl;

    if (FailMdls >= 0 && FailMdls-- == 0)
        return NULL;
    Mdl = calloc(1, sizeof(*Mdl) + (ADDRESS_AND_SIZE_TO_SPAN_PAGES(VirtualAddress, Length) + 1) * sizeof(PFN_NUMBER));
    Mdl->StartVa = PAGE_ALIGN(VirtualAddress);
    Mdl->ByteOffset = BYTE_OFFSET(VirtualAddress);
    Mdl->ByteCount = Length;
    Mdls++;
    return Mdl;
}

VOID NTAPI MmBuildMdlForNonPagedPool(PMDL Mdl)
{
    Mdl->MappedSystemVa = MmGetMdlVirtualAddress(Mdl);
    Mdl->MdlFlags |= MDL_SOURCE_IS_NONPAGED_POOL;
}

VOID NTAPI IoFreeMdl(PMDL Mdl)
{
    ULONG i;

    for (i = 0; i < RTL_NUMBER_OF(Requests); i++)
        HOST_CHECK_MSG(Mdl != &Requests[i].Mdl, "the MDL of the client is freed");
    Mdls--;
    free(Mdl);
}

PVOID NTAPI MmMapLockedPagesSpecifyCache(PMDL Mdl, KPROCESSOR_MODE AccessMode, MEMORY_CACHING_TYPE CacheType, PVOID RequestedAddress,
                                         ULONG BugCheckOnFailure, ULONG Priority)
{
    HOST_CHECK(!BugCheckOnFailure);
    return NULL;
}

VOID NTAPI IofCompleteRequest(PIRP Irp, CCHAR PriorityBoost)
{
    Record("end ");
}

BOOLEAN NTAPI USBPORT_HoldDeviceHandle(PDEVICE_OBJECT FdoDevice, PUSBPORT_DEVICE_HANDLE DeviceHandle)
{
    InterlockedIncrement(&DeviceHandle->DeviceHandleLock);
    return TRUE;
}

VOID NTAPI USBPORT_DumpingSetupPacket(PUSB_DEFAULT_PIPE_SETUP_PACKET SetupPacket)
{
}

static PVOID NTAPI AllocateCommon(PDMA_ADAPTER DmaAdapter, ULONG Length, PPHYSICAL_ADDRESS LogicalAddress, BOOLEAN Cached)
{
    ULONG i;

    HOST_CHECK_MSG(KeGetCurrentIrql() == PASSIVE_LEVEL, "a common buffer is allocated at IRQL %u", KeGetCurrentIrql());
    HOST_CHECK(DmaAdapter == &Adapter && Cached && Length && !(Length & (PAGE_SIZE - 1)));
    if (FailBuffers >= 0 && FailBuffers-- == 0)
        return NULL;
    for (i = 0; i < RTL_NUMBER_OF(Common) && Common[i].Block; i++)
        ;
    if (i == RTL_NUMBER_OF(Common) || posix_memalign((PVOID *)&Common[i].Block, PAGE_SIZE, Length))
        HostFail("no memory");
    memset(Common[i].Block, 0xCC, Length);
    Common[i].Length = Length;
    Common[i].Address.QuadPart = 0x10000000 + i * 0x100000;
    *LogicalAddress = Common[i].Address;
    Allocations++;
    Buffers++;
    return Common[i].Block;
}

static VOID NTAPI FreeCommon(PDMA_ADAPTER DmaAdapter, ULONG Length, PHYSICAL_ADDRESS LogicalAddress, PVOID VirtualAddress, BOOLEAN Cached)
{
    ULONG i;

    HOST_CHECK_MSG(KeGetCurrentIrql() == PASSIVE_LEVEL && !HeldCount, "a common buffer is freed at IRQL %u", KeGetCurrentIrql());
    for (i = 0; i < RTL_NUMBER_OF(Common) && Common[i].Block != VirtualAddress; i++)
        ;
    if (i == RTL_NUMBER_OF(Common))
        HostFail("%p is no common buffer", VirtualAddress);
    HOST_CHECK(DmaAdapter == &Adapter && Cached && Length == Common[i].Length && LogicalAddress.QuadPart == Common[i].Address.QuadPart);
    free(Common[i].Block);
    Common[i].Block = NULL;
    Buffers--;
}

static ULONG NTAPI GetAlignment(PDMA_ADAPTER DmaAdapter)
{
    return Alignment;
}

static VOID FreeAllCommon(VOID)
{
    ULONG i;

    for (i = 0; i < RTL_NUMBER_OF(Common); i++)
    {
        free(Common[i].Block);
        Common[i].Block = NULL;
    }
}

static VOID Start(ULONG Version, UCHAR Type, USHORT PacketSize)
{
    FreeAllCommon();
    StartController(0, TOTAL_USB20_BUS_BANDWIDTH);
    Interface.Packet.MiniPortVersion = Version;
    AdapterOperations.AllocateCommonBuffer = AllocateCommon;
    AdapterOperations.FreeCommonBuffer = FreeCommon;
    AdapterOperations.GetDmaAlignment = GetAlignment;
    Alignment = 1;
    Extension->NumberMapRegs = MAX_PAGES;
    RootHub.CommonExtension.IsPDO = TRUE;
    RootHub.FdoDevice = &Fdo;
    InitializeListHead(&Extension->DeviceHandleList);
    InitDevice(&Device, UsbFullSpeed, 1);
    InsertTailList(&Extension->DeviceHandleList, &Device.DeviceHandleLink);
    InitPipe(&Pipe, Type, Type == USB_ENDPOINT_TYPE_CONTROL ? 0 : 0x81, PacketSize, 1);
    Endpoint = OpenEndpointOf(&Device, &Pipe);
    memset(Requests, 0, sizeof(Requests));
    memset(Memory, FILL, sizeof(Memory));
    Allocations = Mdls = 0;
    FailMdls = -1;
    BaseBuffers = Buffers;
}

/* Buffers of 0 bytes have no MDL */
static PURB Prepare(ULONG Number, USHORT Function, ULONG Offset, ULONG Length, ULONG Flags)
{
    REQUEST *Request = &Requests[Number];
    struct _URB_CONTROL_TRANSFER *Transfer = &Request->Urb.UrbControlTransfer;
    ULONG i;

    memset(Request, 0, sizeof(*Request));
    Request->Mdl.StartVa = Memory + (Offset & ~(PAGE_SIZE - 1));
    Request->Mdl.ByteOffset = BYTE_OFFSET(Offset);
    Request->Mdl.ByteCount = Length;
    if (!(Flags & Unmapped))
    {
        Request->Mdl.MappedSystemVa = Memory + Offset;
        Request->Mdl.MdlFlags = MDL_MAPPED_TO_SYSTEM_VA;
    }
    for (i = 0; i < MAX_PAGES; i++)
        Request->Pages[i] = (Flags & HighPages ? 0x100000 : 0x100) + i;
    Request->Urb.UrbHeader.Function = Function;
    Request->Urb.UrbHeader.Status = USBD_STATUS_PENDING;
    Request->Urb.UrbHeader.UsbdFlags = 0x100;
    Request->Urb.UrbHeader.UsbdDeviceHandle = &Device;
    Transfer->PipeHandle = &Pipe;
    Transfer->TransferFlags = Flags & Read ? USBD_TRANSFER_DIRECTION_IN | USBD_SHORT_TRANSFER_OK : 0;
    Transfer->TransferBufferLength = Length;
    if (Length)
    {
        Transfer->TransferBuffer = Memory + Offset;
        Transfer->TransferBufferMDL = &Request->Mdl;
    }
    if (Length && (Flags & OwnMdl))
    {
        Transfer->TransferBufferMDL = IoAllocateMdl(Memory + Offset, Length, FALSE, FALSE, NULL);
        MmBuildMdlForNonPagedPool(Transfer->TransferBufferMDL);
        for (i = 0; i < ADDRESS_AND_SIZE_TO_SPAN_PAGES(Memory + Offset, Length); i++)
            MmGetMdlPfnArray(Transfer->TransferBufferMDL)[i] = Request->Pages[i];
        Request->Urb.UrbHeader.UsbdFlags |= USBD_FLAG_ALLOCATED_MDL;
    }
    return &Request->Urb;
}

static PUSBPORT_TRANSFER Allocate(PURB Urb)
{
    if (USBPORT_AllocateTransfer(&Fdo, Urb, &Device, NULL, NULL) != USBD_STATUS_SUCCESS)
        HostFail("no transfer");
    return Urb->UrbControlTransfer.hca.Reserved8[0];
}

/* The controller has moved Length bytes */
static VOID End(PUSBPORT_TRANSFER Transfer, USBD_STATUS Status, ULONG Length)
{
    KIRQL OldIrql;

    Transfer->CompletedTransferLen = Length;
    KeRaiseIrql(DISPATCH_LEVEL, &OldIrql);
    USBPORT_CompleteTransfer(Transfer, Status);
    KeLowerIrql(OldIrql);
}

static ULONG LengthOfBlock(PVOID Memory)
{
    ULONG i;

    for (i = 0; i < BlockCount; i++)
    {
        if (Blocks[i].Base == Memory)
            return (ULONG)Blocks[i].Length;
    }
    HostFail("%p is no block", Memory);
}

/* All that has to fit into the block, and that nothing is left from its last use */
static VOID CheckMemory(PUSBPORT_TRANSFER Transfer, PURB Urb, const char *Name)
{
    struct _URB_CONTROL_TRANSFER *Request = &Urb->UrbControlTransfer;
    BOOLEAN IsIso = Urb->UrbHeader.Function == URB_FUNCTION_ISOCH_TRANSFER;
    ULONG_PTR End = (ULONG_PTR)Transfer + sizeof(*Transfer), MiniportPart = (ULONG_PTR)Transfer->MiniportTransfer;
    PMDL Mdl = Transfer->TransferBufferMDL;
    PUSBPORT_TRANSFER_PARAMETERS Parameters = &Transfer->TransferParameters;
    ULONG i, Length = Parameters->TransferBufferLength;
    static const UCHAR Zero[MINIPORT_TRANSFER_SIZE];

    if (Length)
        End = (ULONG_PTR)&Transfer->SgList.SgElement[ADDRESS_AND_SIZE_TO_SPAN_PAGES(MmGetMdlVirtualAddress(Mdl), Length)];
    if (IsIso)
    {
        HOST_CHECK_MSG((ULONG_PTR)Transfer->IsoBlockPtr >= End && !((ULONG_PTR)Transfer->IsoBlockPtr & 7),
                       "%s: the elements reach 0x%zx bytes into the packets", Name, (size_t)(End - (ULONG_PTR)Transfer->IsoBlockPtr));
        End = (ULONG_PTR)&Transfer->IsoBlockPtr->Packets[Urb->UrbIsochronousTransfer.NumberOfPackets];
    }
    HOST_CHECK_MSG(End <= (ULONG_PTR)USBPORT_GetMiniportTransferHeader(Transfer->MiniportTransfer),
                   "%s: 0x%zx bytes of the port driver reach into the miniport's part", Name,
                   (size_t)(End - (ULONG_PTR)USBPORT_GetMiniportTransferHeader(Transfer->MiniportTransfer)));
    HOST_CHECK(USBPORT_GetMiniportTransferHeader(Transfer->MiniportTransfer)->Transfer == Transfer);
    HOST_CHECK_MSG(MiniportPart + MINIPORT_TRANSFER_SIZE <= (ULONG_PTR)Transfer + Transfer->FullTransferLength &&
                   Transfer->FullTransferLength <= LengthOfBlock(Transfer), "%s: the block is too short", Name);
    HOST_CHECK_MSG(!memcmp((PVOID)MiniportPart, Zero, sizeof(Zero)), "%s: the miniport gets the data of another transfer", Name);

    HOST_CHECK(Transfer->Urb == Urb && Transfer->Endpoint == Endpoint && Transfer->FdoDevice == &Fdo && Transfer->ParentTransfer == Transfer);
    HOST_CHECK(Urb->UrbHeader.UsbdFlags & USBD_FLAG_ALLOCATED_TRANSFER);
    HOST_CHECK_MSG(!!(Transfer->Flags & TRANSFER_FLAG_ISO) == IsIso, "%s: flags 0x%x", Name, Transfer->Flags);
    HOST_CHECK(!(Transfer->Flags & (TRANSFER_FLAG_COMPLETED | TRANSFER_FLAG_SUBMITED | TRANSFER_FLAG_DMA_MAPPED | TRANSFER_FLAG_CANCELED)));
    HOST_CHECK(!Transfer->CompletedTransferLen && !Transfer->USBDStatus && !Transfer->Time.QuadPart && !Transfer->MapRegisterBase);
    HOST_CHECK(Transfer->Direction == (Request->TransferFlags & USBD_TRANSFER_DIRECTION_IN ? USBPORT_DMA_DIRECTION_FROM_DEVICE
                                                                                           : USBPORT_DMA_DIRECTION_TO_DEVICE));
    HOST_CHECK_MSG(Transfer->TimeOut == (Urb->UrbHeader.Function == URB_FUNCTION_CONTROL_TRANSFER ||
                                         Request->TransferFlags & USBD_DEFAULT_PIPE_TRANSFER ? 5000 : 0), "%s: ends after %u ms", Name,
                   (unsigned)Transfer->TimeOut);
    HOST_CHECK(Parameters->TransferFlags == Request->TransferFlags && !Parameters->IsTransferSplited);
    HOST_CHECK(Transfer->Period == (IsIso ? Endpoint->EndpointProperties.Period : 0));
    if (!IsIso)
        return;
    for (i = 0; i < Urb->UrbIsochronousTransfer.NumberOfPackets; i++)
        HOST_CHECK(!Transfer->IsoBlockPtr->Packets[i].Length && !Transfer->IsoBlockPtr->Packets[i].Status);
}

static VOID TestMemory(VOID)
{
    static const struct { UCHAR Type; USHORT Function; ULONG More; } Kinds[] =
    {
        {USB_ENDPOINT_TYPE_CONTROL, URB_FUNCTION_CONTROL_TRANSFER, 0},
        {USB_ENDPOINT_TYPE_CONTROL, URB_FUNCTION_CONTROL_TRANSFER, USBD_DEFAULT_PIPE_TRANSFER},
        {USB_ENDPOINT_TYPE_CONTROL, URB_FUNCTION_GET_DESCRIPTOR_FROM_DEVICE, USBD_DEFAULT_PIPE_TRANSFER},
        {USB_ENDPOINT_TYPE_BULK, URB_FUNCTION_BULK_OR_INTERRUPT_TRANSFER, 0},
        {USB_ENDPOINT_TYPE_INTERRUPT, URB_FUNCTION_BULK_OR_INTERRUPT_TRANSFER, 0},
        {USB_ENDPOINT_TYPE_ISOCHRONOUS, URB_FUNCTION_ISOCH_TRANSFER, 0},
    };
    static const ULONG Lengths[] = {0, 1, 8, 4096, 4097, 8193, 60000}, Offsets[] = {0, 1, 4095};
    static const ULONG Packets[] = {1, 2, 32, 255};
    PUSBPORT_TRANSFER Transfer;
    ULONG i, j, k, n, Flags;
    char Name[96];
    PURB Urb;

    for (i = 0; i < RTL_NUMBER_OF(Kinds); i++)
    for (j = 0; j < RTL_NUMBER_OF(Lengths); j++)
    for (k = 0; k < RTL_NUMBER_OF(Offsets); k++)
    for (n = 0; n < (Kinds[i].Type == USB_ENDPOINT_TYPE_ISOCHRONOUS ? RTL_NUMBER_OF(Packets) : 1); n++)
    for (Flags = 0; Flags <= Read; Flags++)
    {
        sprintf(Name, "function 0x%x, %u bytes at 0x%x, flags %u", Kinds[i].Function, (unsigned)Lengths[j], (unsigned)Offsets[k],
                (unsigned)Flags);
        Start(USB_MINIPORT_VERSION_OHCI, Kinds[i].Type, 64);
        Urb = Prepare(0, Kinds[i].Function, Offsets[k], Lengths[j], Flags);
        Urb->UrbControlTransfer.TransferFlags |= Kinds[i].More;
        if (Kinds[i].Type == USB_ENDPOINT_TYPE_ISOCHRONOUS)
            Urb->UrbIsochronousTransfer.NumberOfPackets = Packets[n];
        Transfer = Allocate(Urb);
        HOST_CHECK(Transfer->TransferParameters.TransferBufferLength == Lengths[j]);
        HOST_CHECK(Transfer->TransferBufferMDL == (Lengths[j] ? &Requests[0].Mdl : NULL));
        CheckMemory(Transfer, Urb, Name);
        /* It is only used when it was asked for */
        HOST_CHECK(!Transfer->TransferParameters.Reserved2 && !Transfer->Irp && !Transfer->Event && Buffers == BaseBuffers);
        BlockCount = 0;
    }

    /* The stream of a bulk pipe, for a controller that knows them */
    for (i = 0; i < 3; i++)
    {
        Start(USB_MINIPORT_VERSION_XHCI, i == 2 ? USB_ENDPOINT_TYPE_INTERRUPT : USB_ENDPOINT_TYPE_BULK, 1024);
        Pipe.StreamId = STREAM;
        Endpoint->EndpointProperties.DeviceSpeed = i == 1 ? UsbHighSpeed : UsbSuperSpeed;
        Urb = Prepare(0, URB_FUNCTION_BULK_OR_INTERRUPT_TRANSFER, 0, 8, Read);
        if (USBPORT_AllocateTransfer(&Fdo, Urb, NULL, &Requests[0].Irp, (PRKEVENT)&Requests[1]) != USBD_STATUS_SUCCESS)
            HostFail("no transfer");
        Transfer = Urb->UrbControlTransfer.hca.Reserved8[0];
        HOST_CHECK_MSG(Transfer->TransferParameters.Reserved2 == (i ? 0 : STREAM), "pipe %u: stream %u", (unsigned)i,
                       (unsigned)Transfer->TransferParameters.Reserved2);
        HOST_CHECK(Transfer->Irp == &Requests[0].Irp && Transfer->Event == (PRKEVENT)&Requests[1]);
    }
}

/* A client that polls an interrupt pipe can use another buffer each time */
static VOID TestReuse(VOID)
{
    static const struct { ULONG Offset, Length; } Reads[] =
    {
        {0, 8}, {8, 8}, {PAGE_SIZE - 4, 8}, {PAGE_SIZE - 4, 8}, {0, 8}, {0, 0}, {0, 3000}, {0, 8}, {PAGE_SIZE - 1, 3000}, {0, 3000},
        {1, 5 * PAGE_SIZE}, {0, 5 * PAGE_SIZE}, {0, 8},
    };
    PUSBPORT_TRANSFER Transfer, Last = NULL;
    ULONG i, j, Kept = 0;
    char Name[96];
    PURB Urb;

    Start(USB_MINIPORT_VERSION_OHCI, USB_ENDPOINT_TYPE_INTERRUPT, 64);
    for (i = 0; i < RTL_NUMBER_OF(Reads); i++)
    {
        sprintf(Name, "read %u, %u bytes at 0x%x", (unsigned)i, (unsigned)Reads[i].Length, (unsigned)Reads[i].Offset);
        Urb = Prepare(i, URB_FUNCTION_BULK_OR_INTERRUPT_TRANSFER, Reads[i].Offset, Reads[i].Length, Read);
        Transfer = Allocate(Urb);
        CheckMemory(Transfer, Urb, Name);
        HOST_CHECK(Transfer->TransferParameters.TransferBufferLength == Reads[i].Length);
        HOST_CHECK(Transfer->TransferBufferMDL == Urb->UrbControlTransfer.TransferBufferMDL && !Endpoint->ReusableTransfer);
        Kept += Transfer == Last;
        HOST_CHECK_MSG(PoolBlocks == 2, "%s: %d blocks", Name, (int)PoolBlocks);
        /* What the miniport and the port driver leave in it */
        memset(Transfer->MiniportTransfer, 0x77, MINIPORT_TRANSFER_SIZE);
        Transfer->Flags |= TRANSFER_FLAG_SUBMITED;
        Transfer->Time.QuadPart = 5;
        End(Transfer, USBD_STATUS_SUCCESS, Reads[i].Length);
        HOST_CHECK(Endpoint->ReusableTransfer == Transfer);
        Last = Transfer;
    }
    HOST_CHECK_MSG(Kept >= 6, "the memory was reused %u times", (unsigned)Kept);

    /* A short read does not make the memory shorter */
    for (i = 0; i < 4; i++)
    {
        Transfer = Allocate(Prepare(0, URB_FUNCTION_BULK_OR_INTERRUPT_TRANSFER, 0, i % 2 ? 8 : 5 * PAGE_SIZE, Read));
        HOST_CHECK(!i || Transfer == Last);
        End(Transfer, USBD_STATUS_SUCCESS, 8);
        Last = Transfer;
    }

    /* Two at once: only one of them is kept */
    Transfer = Allocate(Prepare(0, URB_FUNCTION_BULK_OR_INTERRUPT_TRANSFER, 0, 8, Read));
    Last = Allocate(Prepare(1, URB_FUNCTION_BULK_OR_INTERRUPT_TRANSFER, 0, 8, Read));
    HOST_CHECK(Transfer != Last && PoolBlocks == 3);
    End(Transfer, USBD_STATUS_SUCCESS, 8);
    End(Last, USBD_STATUS_SUCCESS, 8);
    HOST_CHECK(Endpoint->ReusableTransfer == Transfer && PoolBlocks == 2);

    /* A buffer that the controller cannot reach is replaced for the reused memory as well */
    for (j = 0; j < 2; j++)
    {
        Transfer = Allocate(Prepare(0, URB_FUNCTION_BULK_OR_INTERRUPT_TRANSFER, 0, 8, Read | HighPages));
        HOST_CHECK_MSG(Transfer->BounceBuffer && Transfer->BounceMdl, "the client's buffer is not replaced when the memory is reused");
        if (!Transfer->BounceBuffer)
            break;
        memset((PVOID)Transfer->BounceBuffer->VirtualAddress, 0x33, 8);
        End(Transfer, USBD_STATUS_SUCCESS, 5);
        HOST_CHECK(Memory[0] == 0x33 && Memory[4] == 0x33 && Memory[5] == FILL && Endpoint->ReusableTransfer == Transfer);
        memset(Memory, FILL, 8);
    }
    Transfer = Allocate(Prepare(0, URB_FUNCTION_BULK_OR_INTERRUPT_TRANSFER, 0, 8, Read));
    HOST_CHECK(!Transfer->BounceBuffer && !Transfer->BounceMdl);
    End(Transfer, USBD_STATUS_SUCCESS, 8);
    HOST_CHECK(Memory[0] == FILL);
    USBPORT_FreeReusableTransfer(Endpoint);
    HOST_CHECK(!Endpoint->ReusableTransfer && PoolBlocks == 1 && !Mdls);
}

/* A miniport tells the transfers of an endpoint apart by their numbers */
static VOID TestNumbers(VOID)
{
    PUSBPORT_TRANSFER Transfer;
    ULONG i, j, Numbers[12];

    Start(USB_MINIPORT_VERSION_UHCI, USB_ENDPOINT_TYPE_INTERRUPT, 64);
    for (i = 0; i < RTL_NUMBER_OF(Numbers); i++)
    {
        Transfer = Allocate(Prepare(i, URB_FUNCTION_BULK_OR_INTERRUPT_TRANSFER, 0, 8, Read));
        Numbers[i] = Transfer->TransferParameters.TransferCounter;
        for (j = 0; j < i; j++)
            HOST_CHECK_MSG(Numbers[i] != Numbers[j], "transfers %u and %u have the number %u", (unsigned)j, (unsigned)i, (unsigned)Numbers[i]);
        if (i & 1)
            End(Transfer, USBD_STATUS_SUCCESS, 8);
    }
}

/* What the buffer of a request is for each controller */
static VOID TestBounce(VOID)
{
    static const ULONG Versions[] = {USB_MINIPORT_VERSION_OHCI, USB_MINIPORT_VERSION_UHCI, USB_MINIPORT_VERSION_EHCI, USB_MINIPORT_VERSION_XHCI};
    static const UCHAR Types[] = {USB_ENDPOINT_TYPE_CONTROL, USB_ENDPOINT_TYPE_BULK, USB_ENDPOINT_TYPE_INTERRUPT, USB_ENDPOINT_TYPE_ISOCHRONOUS};
    static const ULONG Lengths[] = {1, 8, 64, 65, 4096, 4160, 8192, 9000}, Offsets[] = {0, 5, 64, 4032, 4036, 4090, 4095};
    static const USHORT PacketSizes[] = {8, 64, 60};
    ULONG v, t, l, o, p, h, a, Flags, Pages, Position;
    BOOLEAN Split, Needed, Expected;
    PUSBPORT_TRANSFER Transfer;
    char Name[128];
    PURB Urb;

    for (v = 0; v < RTL_NUMBER_OF(Versions); v++)
    for (t = 0; t < RTL_NUMBER_OF(Types); t++)
    for (p = 0; p < RTL_NUMBER_OF(PacketSizes); p++)
    for (a = 0; a < 2; a++)
    {
        Start(Versions[v], Types[t], PacketSizes[p]);
        Alignment = a ? 64 : 1;
        for (l = 0; l < RTL_NUMBER_OF(Lengths); l++)
        for (o = 0; o < RTL_NUMBER_OF(Offsets); o++)
        for (h = 0; h < 6; h++)
        for (Flags = 0; Flags <= Read; Flags++)
        {
            Pages = ADDRESS_AND_SIZE_TO_SPAN_PAGES((ULONG_PTR)Offsets[o], Lengths[l]);
            /* No page, one page, the page behind the buffer, or a buffer with more pages than map registers */
            if (h && h < 5 && h > Pages + 1)
                continue;
            sprintf(Name, "version %u, type %u, packets of %u, alignment %u, %u bytes at 0x%x, page %u, read %u", (unsigned)Versions[v],
                    Types[t], PacketSizes[p], (unsigned)Alignment, (unsigned)Lengths[l], (unsigned)Offsets[o], (unsigned)h, (unsigned)Flags);
            Urb = Prepare(0, Types[t] == USB_ENDPOINT_TYPE_ISOCHRONOUS ? URB_FUNCTION_ISOCH_TRANSFER : URB_FUNCTION_BULK_OR_INTERRUPT_TRANSFER,
                          Offsets[o], Lengths[l], Flags);
            Extension->NumberMapRegs = h == 5 ? Pages - 1 : Pages;
            if (h && h < 5)
                Requests[0].Pages[h - 1] = 0x100000;

            Split = FALSE;
            for (Position = PacketSizes[p]; Position < Lengths[l] + PacketSizes[p]; Position += PacketSizes[p])
            {
                if ((Offsets[o] + Position - PacketSizes[p]) / PAGE_SIZE != (Offsets[o] + min(Position, Lengths[l]) - 1) / PAGE_SIZE)
                    Split = TRUE;
            }
            if (Types[t] == USB_ENDPOINT_TYPE_ISOCHRONOUS)
                Expected = Needed = FALSE;
            else if (Versions[v] == USB_MINIPORT_VERSION_XHCI)
                Expected = Needed = Types[t] == USB_ENDPOINT_TYPE_CONTROL && Flags & Read && Alignment > 1;
            else
            {
                Needed = h == 5 || (h && h <= Pages) || (Versions[v] == USB_MINIPORT_VERSION_UHCI && Split);
                /* A page that does not end with a packet is enough, whether or not the buffer goes on for another page */
                Expected = Needed || (Versions[v] == USB_MINIPORT_VERSION_UHCI && Pages > 1 && PAGE_SIZE % PacketSizes[p]);
            }

            Transfer = Allocate(Urb);
            HOST_CHECK_MSG(!Transfer->BounceBuffer == !Expected && (Transfer->BounceBuffer || !Needed), "%s: %s", Name,
                           Transfer->BounceBuffer ? "copied for nothing" : "the controller cannot use the client's buffer");
            if (!Transfer->BounceBuffer)
            {
                ExFreePoolWithTag(Transfer, USB_PORT_TAG);
                BlockCount = 1;
                continue;
            }
            for (Position = 0; Position < Lengths[l]; Position++)
            {
                if (((PUCHAR)Transfer->BounceBuffer->VirtualAddress)[Position] != (Flags & Read ? 0 : FILL))
                    break;
            }
            HOST_CHECK_MSG(Position == Lengths[l], "%s: byte %u of the copy is wrong", Name, (unsigned)Position);
            HOST_CHECK(MmGetMdlVirtualAddress(Transfer->BounceMdl) == (PVOID)Transfer->BounceBuffer->VirtualAddress &&
                       MmGetMdlByteCount(Transfer->BounceMdl) == Lengths[l] && Transfer->BounceMdl->MappedSystemVa);
            memset((PVOID)Transfer->BounceBuffer->VirtualAddress, 0x33, Lengths[l]);
            End(Transfer, USBD_STATUS_STALL_PID, Lengths[l]);
            for (Position = 0; Position < Lengths[l] + 2 && Memory[Offsets[o] + Position] == (Flags & Read && Position < Lengths[l] ? 0x33 : FILL);
                 Position++)
                ;
            HOST_CHECK_MSG(Position == Lengths[l] + 2, "%s: byte %u of the buffer is 0x%x", Name, (unsigned)Position,
                           Memory[Offsets[o] + Position]);
            memset(Memory + Offsets[o], FILL, Lengths[l]);
            HOST_CHECK_MSG(!Mdls && PoolBlocks == 1, "%s: %u MDLs and %d blocks are left", Name, (unsigned)Mdls, (int)PoolBlocks);
            HOST_CHECK(Urb->UrbControlTransfer.TransferBuffer == Memory + Offsets[o]);
            HOST_CHECK(Urb->UrbControlTransfer.TransferBufferMDL == &Requests[0].Mdl);
            BlockCount = 1;
        }
    }

    /* A device can say that its packets have no length, and a client can send none */
    Start(USB_MINIPORT_VERSION_UHCI, USB_ENDPOINT_TYPE_BULK, 64);
    Endpoint->EndpointProperties.TotalMaxPacketSize = 0;
    HOST_CHECK(!Allocate(Prepare(0, URB_FUNCTION_BULK_OR_INTERRUPT_TRANSFER, 4090, 100, Read))->BounceBuffer);
    Urb = Prepare(1, URB_FUNCTION_BULK_OR_INTERRUPT_TRANSFER, 5, 0, HighPages);
    Urb->UrbControlTransfer.TransferBufferMDL = (PMDL)1;
    HOST_CHECK(!Allocate(Urb)->BounceBuffer);

    /* A device can send more than it was asked for */
    Start(USB_MINIPORT_VERSION_EHCI, USB_ENDPOINT_TYPE_BULK, 64);
    Transfer = Allocate(Prepare(0, URB_FUNCTION_BULK_OR_INTERRUPT_TRANSFER, 0, 100, Read | HighPages));
    memset((PVOID)Transfer->BounceBuffer->VirtualAddress, 0x33, 120);
    End(Transfer, USBD_STATUS_SUCCESS, 120);
    HOST_CHECK_MSG(Memory[99] == 0x33 && Memory[100] == FILL, "more than the buffer is written");
    memset(Memory, FILL, 100);

    /* The root hub is no device on the bus */
    Start(USB_MINIPORT_VERSION_EHCI, USB_ENDPOINT_TYPE_CONTROL, 64);
    Endpoint->Flags = (Endpoint->Flags & ~ENDPOINT_FLAG_DMA_TYPE) | ENDPOINT_FLAG_ROOTHUB_EP0;
    HOST_CHECK(!Allocate(Prepare(0, URB_FUNCTION_CONTROL_TRANSFER, 0, 8, Read | HighPages))->BounceBuffer);
}

/* A request that fails leaves nothing behind, and the client gets it as it was */
static VOID TestNoMemory(VOID)
{
    static const char *Missing[] = {"block", "system address", "common buffer", "MDL"};
    USBD_STATUS Status;
    ULONG i, j;
    PURB Urb;

    for (i = 0; i < RTL_NUMBER_OF(Missing); i++)
    for (j = 0; j < 2; j++)
    {
        Start(USB_MINIPORT_VERSION_EHCI, USB_ENDPOINT_TYPE_BULK, 64);
        Urb = Prepare(0, URB_FUNCTION_BULK_OR_INTERRUPT_TRANSFER, 0, 100, HighPages | Read | (i == 1 ? Unmapped : j ? OwnMdl : 0));
        HostPoolFailAfter = i == 0 ? 0 : -1;
        FailBuffers = i == 2 ? 0 : -1;
        FailMdls = i == 3 ? 0 : -1;
        Status = USBPORT_AllocateTransfer(&Fdo, Urb, &Device, NULL, NULL);
        HOST_CHECK_MSG(Status == USBD_STATUS_INSUFFICIENT_RESOURCES, "no %s: 0x%x", Missing[i], (unsigned)Status);
        HOST_CHECK_MSG(PoolBlocks == 1 && !Mdls, "no %s: %d blocks and %u MDLs are left", Missing[i], (int)PoolBlocks - 1, (unsigned)Mdls);
        HOST_CHECK_MSG(!Urb->UrbControlTransfer.hca.Reserved8[0] && Urb->UrbHeader.UsbdFlags == 0x100, "no %s: flags 0x%x", Missing[i],
                       (unsigned)Urb->UrbHeader.UsbdFlags);
        HOST_CHECK(Urb->UrbControlTransfer.TransferBuffer == Memory && Urb->UrbControlTransfer.TransferBufferLength == 100);
        USBPORT_FreeKeptBuffers(&Fdo, TRUE);
        HOST_CHECK(Buffers == BaseBuffers);
        HostPoolFailAfter = FailBuffers = FailMdls = -1;
    }
}

/* A request that the driver refuses when it has a transfer already */
static VOID TestRefused(VOID)
{
    NTSTATUS Status;
    PURB Urb;

    Start(USB_MINIPORT_VERSION_EHCI, USB_ENDPOINT_TYPE_CONTROL, 64);
    memset(&Device.PipeHandle, 0, sizeof(Device.PipeHandle));
    Device.PipeHandle.Endpoint = Endpoint;
    InsertTailList(&Device.PipeHandleList, &Device.PipeHandle.PipeLink);
    Urb = Prepare(0, URB_FUNCTION_GET_STATUS_FROM_DEVICE, 0, 4, 0);
    Urb->UrbControlTransfer.TransferBufferMDL = NULL;
    Status = USBPORT_HandleSubmitURB(&RootHubPdo, &Requests[0].Irp, Urb);
    HOST_CHECK_MSG(Status == STATUS_INVALID_PARAMETER, "a status of 4 bytes gives 0x%x", (unsigned)Status);
    CHECK_CALLS("end ", "a refused request");
    HOST_CHECK_MSG(!Mdls && PoolBlocks == 1, "%u MDLs and %d blocks are left", (unsigned)Mdls, (int)PoolBlocks - 1);
    HOST_CHECK(!Urb->UrbControlTransfer.TransferBufferMDL && !Device.DeviceHandleLock);

    Urb = Prepare(0, URB_FUNCTION_GET_STATUS_FROM_DEVICE, 0, 4, HighPages);
    Urb->UrbControlTransfer.TransferBuffer = NULL;
    Status = USBPORT_HandleSubmitURB(&RootHubPdo, &Requests[0].Irp, Urb);
    HOST_CHECK(Status == STATUS_INVALID_PARAMETER);
    HOST_CHECK_MSG(!Mdls && PoolBlocks == 1 && Urb->UrbControlTransfer.TransferBufferMDL == &Requests[0].Mdl,
                   "%u MDLs and %d blocks are left of a request with a copy", (unsigned)Mdls, (int)PoolBlocks - 1);
    HOST_CHECK_MSG(Memory[0] == FILL, "the client's buffer has changed");
    USBPORT_FreeKeptBuffers(&Fdo, TRUE);
    HOST_CHECK_MSG(Buffers == BaseBuffers, "%u common buffers are left", (unsigned)(Buffers - BaseBuffers));
    RemoveEntryList(&Device.PipeHandle.PipeLink);
}

/* Lengths of the common buffers that are left, sorted, the one of the endpoint is not counted */
static ULONG ListCommon(PULONG Lengths)
{
    ULONG i, j, Count = 0, Length;

    for (i = 0; i < RTL_NUMBER_OF(Common); i++)
    {
        if (!Common[i].Block || Common[i].Block == (PVOID)Endpoint->HeaderBuffer->VirtualAddress)
            continue;
        Length = Common[i].Length;
        for (j = Count++; j && Lengths[j - 1] > Length; j--)
            Lengths[j] = Lengths[j - 1];
        Lengths[j] = Length;
    }
    return Count;
}

static VOID BounceMany(const ULONG *Pages, ULONG Count, PUSBPORT_TRANSFER *Transfers)
{
    ULONG i;

    for (i = 0; i < Count; i++)
    {
        /* The header is in the last page */
        Transfers[i] = Allocate(Prepare(i, URB_FUNCTION_BULK_OR_INTERRUPT_TRANSFER, 0, (Pages[i] - 1) * PAGE_SIZE + 100, HighPages | Read));
        if (!Transfers[i]->BounceBuffer)
            HostFail("no copy");
    }
}

/* Common buffers cannot be freed when a transfer ends, so some are kept and the worker thread frees the others */
static VOID TestKeptBuffers(VOID)
{
    static const ULONG Pages[] = {3, 1, 17, 16, 2, 5, 18, 4, 1, 20, 7, 6, 19, 1, 17, 8, 9};
    static const ULONG Left[] = {3, 4, 5, 6, 7, 8, 9, 16, 17, 18, 19, 20};
    PUSBPORT_TRANSFER Transfers[RTL_NUMBER_OF(Pages)], Transfer;
    ULONG i, Count, Lengths[RTL_NUMBER_OF(Common)];
    PVOID Block;
    KIRQL OldIrql;

    Start(USB_MINIPORT_VERSION_EHCI, USB_ENDPOINT_TYPE_BULK, 64);
    BounceMany(Pages, RTL_NUMBER_OF(Pages), Transfers);
    HOST_CHECK(Allocations == RTL_NUMBER_OF(Pages));
    Signals = 0;
    for (i = 0; i < RTL_NUMBER_OF(Pages); i++)
    {
        End(Transfers[i], USBD_STATUS_SUCCESS, 100);
        /* 8 short ones and 4 long ones are kept */
        HOST_CHECK_MSG(!Signals == (i < 11), "the worker thread is%s woken for %u buffers", Signals ? "" : " not", (unsigned)i + 1);
    }
    HOST_CHECK_MSG(Signals && ListCommon(Lengths) == RTL_NUMBER_OF(Pages), "%u buffers are left before the worker thread has run, %u signals",
                   (unsigned)ListCommon(Lengths), (unsigned)Signals);
    USBPORT_WorkerThreadHandler(&Fdo);
    Count = ListCommon(Lengths);
    HOST_CHECK_MSG(Count == RTL_NUMBER_OF(Left), "%u buffers are left after the worker thread has run", (unsigned)Count);
    for (i = 0; i < min(Count, RTL_NUMBER_OF(Left)); i++)
        HOST_CHECK_MSG(Lengths[i] == Left[i] * PAGE_SIZE, "buffer %u has %u pages", (unsigned)i, (unsigned)Lengths[i] / PAGE_SIZE);

    /* The shortest one that is long enough is used again, also at DISPATCH_LEVEL */
    Allocations = 0;
    KeRaiseIrql(DISPATCH_LEVEL, &OldIrql);
    Transfer = Allocate(Prepare(0, URB_FUNCTION_BULK_OR_INTERRUPT_TRANSFER, 0, 2 * PAGE_SIZE - 10, HighPages | Read));
    HOST_CHECK_MSG(!Allocations && Transfer->BounceBuffer->Length == 3 * PAGE_SIZE, "a buffer of 3 pages: %u pages, %u allocations",
                   (unsigned)Transfer->BounceBuffer->Length / PAGE_SIZE, (unsigned)Allocations);
    KeLowerIrql(OldIrql);
    Block = (PVOID)Transfer->BounceBuffer->VirtualAddress;
    for (i = 0; i < 2 * PAGE_SIZE - 10 && !((PUCHAR)Block)[i]; i++)
        ;
    HOST_CHECK_MSG(i == 2 * PAGE_SIZE - 10, "a read gets byte %u of an older one", (unsigned)i);
    End(Transfer, USBD_STATUS_SUCCESS, 0);

    /* Nothing that is long enough */
    Allocations = 0;
    Extension->NumberMapRegs = 0;
    for (i = 0; i < 2; i++)
    {
        Transfer = Allocate(Prepare(i, URB_FUNCTION_BULK_OR_INTERRUPT_TRANSFER, 0, i ? 14 * PAGE_SIZE : 17 * PAGE_SIZE - 1, Read));
        HOST_CHECK_MSG(Transfer->BounceBuffer->Length == (i ? 16 : 18) * PAGE_SIZE && !Allocations, "%u pages",
                       (unsigned)Transfer->BounceBuffer->Length / PAGE_SIZE);
        Transfers[i] = Transfer;
    }
    Transfer = Allocate(Prepare(2, URB_FUNCTION_BULK_OR_INTERRUPT_TRANSFER, 0, 12 * PAGE_SIZE, Read));
    HOST_CHECK_MSG(Transfer->BounceBuffer->Length == 13 * PAGE_SIZE && Allocations == 1, "a long buffer is used for a short transfer");
    End(Transfer, USBD_STATUS_SUCCESS, 0);
    End(Transfers[1], USBD_STATUS_SUCCESS, 0);
    End(Transfers[0], USBD_STATUS_SUCCESS, 0);

    USBPORT_FreeKeptBuffers(&Fdo, TRUE);
    HOST_CHECK_MSG(Buffers == BaseBuffers, "%u buffers are left", (unsigned)(Buffers - BaseBuffers));
    USBPORT_FreeKeptBuffers(&Fdo, TRUE);
}

static VOID TestCommonBuffers(VOID)
{
    static const SIZE_T Lengths[] = {1, 100, PAGE_SIZE - 200, PAGE_SIZE, PAGE_SIZE + 1, 0x10000, 0xFFFFF};
    static const SIZE_T Bad[] = {0, MAXULONG, 0xFFFFFFF0, 0xFFFFF000, 0xFFFFEFD0, 0x100000000, 0x100001000, ~(SIZE_T)0};
    PUSBPORT_COMMON_BUFFER_HEADER Header, Last;
    PUCHAR Block;
    ULONG i, j, Address;

    Start(USB_MINIPORT_VERSION_EHCI, USB_ENDPOINT_TYPE_BULK, 64);
    for (i = 0; i < RTL_NUMBER_OF(Lengths); i++)
    {
        Header = USBPORT_AllocateCommonBuffer(&Fdo, Lengths[i]);
        if (!Header)
            HostFail("no common buffer");
        Block = (PUCHAR)Header->VirtualAddress;
        HOST_CHECK(Block + Header->BufferLength == (PUCHAR)Header && Header->BufferLength >= Lengths[i]);
        HOST_CHECK(Header->BufferLength + sizeof(*Header) == Header->Length && Header->Length - Lengths[i] < PAGE_SIZE + sizeof(*Header));
        for (j = 0; j < Header->BufferLength && !Block[j]; j++)
            ;
        HOST_CHECK_MSG(j == Header->BufferLength, "byte %u of a new buffer is 0x%x", (unsigned)j, Block[j]);
        HOST_CHECK(Header->PhysicalAddress == (ULONGLONG)Header->LogicalAddress.QuadPart);

        /* The miniport asks for the address of what the controller has written */
        Last = Endpoint->HeaderBuffer;
        Endpoint->HeaderBuffer = Header;
        Address = (ULONG)Header->PhysicalAddress;
        HOST_CHECK(USBPORT_GetMappedVirtualAddress(Address, Controller.Miniport, Endpoint + 1) == Block);
        HOST_CHECK(USBPORT_GetMappedVirtualAddress(Address + 77, Controller.Miniport, Endpoint + 1) == Block + 77);
        HOST_CHECK(USBPORT_GetMappedVirtualAddress(Address + (ULONG)Header->BufferLength - 1, Controller.Miniport, Endpoint + 1) ==
                   Block + Header->BufferLength - 1);
        HOST_CHECK(USBPORT_GetMappedVirtualAddress(Address + (ULONG)Header->BufferLength, Controller.Miniport, Endpoint + 1) == Block);
        HOST_CHECK(USBPORT_GetMappedVirtualAddress(Address - 1, Controller.Miniport, Endpoint + 1) == Block);
        HOST_CHECK(USBPORT_GetMappedVirtualAddress(0, Controller.Miniport, Endpoint + 1) == Block);
        Endpoint->HeaderBuffer = NULL;
        HOST_CHECK(!USBPORT_GetMappedVirtualAddress(Address, Controller.Miniport, Endpoint + 1));
        Endpoint->HeaderBuffer = Last;
        USBPORT_FreeCommonBuffer(&Fdo, Header);
    }
    HOST_CHECK(Buffers == BaseBuffers);

    FailBuffers = 0;
    HOST_CHECK(!USBPORT_AllocateCommonBuffer(&Fdo, 8));
    Extension->DmaAdapter = NULL;
    HOST_CHECK(!USBPORT_AllocateCommonBuffer(&Fdo, 8));
    Extension->DmaAdapter = &Adapter;

    /* The real adapter would refuse them as well: the first allocation ends the test */
    for (i = 0; i < RTL_NUMBER_OF(Bad); i++)
    {
        Allocations = 0;
        FailBuffers = 0;
        HOST_CHECK(!USBPORT_AllocateCommonBuffer(&Fdo, Bad[i]));
        HOST_CHECK_MSG(FailBuffers == 0, "a buffer of 0x%llx bytes is taken for a shorter one", (unsigned long long)Bad[i]);
    }
    FailBuffers = -1;
}

static VOID TestNoEndpoint(VOID)
{
    Start(USB_MINIPORT_VERSION_EHCI, USB_ENDPOINT_TYPE_BULK, 64);
    HOST_CHECK(!USBPORT_GetMappedVirtualAddress(0x10000000, Controller.Miniport, NULL));
}

/* A request that is not queued leaves the buffer alone */
static VOID TestDiscarded(VOID)
{
    PURB Urb;

    Start(USB_MINIPORT_VERSION_EHCI, USB_ENDPOINT_TYPE_BULK, 64);
    Urb = Prepare(0, URB_FUNCTION_BULK_OR_INTERRUPT_TRANSFER, 0, 100, Read | HighPages);
    HOST_CHECK(Allocate(Urb)->BounceBuffer);
    USBPORT_DiscardTransfer(Urb);
    HOST_CHECK(Memory[0] == FILL && !Urb->UrbControlTransfer.hca.Reserved8[0] && !Mdls && PoolBlocks == 1);
    HOST_CHECK(!(Urb->UrbHeader.UsbdFlags & (USBD_FLAG_ALLOCATED_TRANSFER | USBD_FLAG_ALLOCATED_MDL)));
}

int main(void)
{
    TestMemory();
    TestReuse();
    TestNumbers();
    TestBounce();
    TestNoMemory();
    TestRefused();
    TestKeptBuffers();
    TestCommonBuffers();
    TestNoEndpoint();
    TestDiscarded();
    CheckLockOrder();
    FreeAllCommon();
    return HOST_CHECK_DONE();
}
