/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The configuration of a USB device, the settings of its interfaces, and the descriptors they come from
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "usbport_devices.h"

#define CONFIG(Interfaces)                 9, 2, 0, 0, Interfaces, 7, 0, 0x80, 50
#define INTERFACE(Number, Setting, Pipes)  9, 4, Number, Setting, Pipes, 0x10 + (Number), 0x20 + (Setting), 0x30, 0
#define ENDPOINT(Address, Type, Size, Interval) 7, 5, Address, Type, (Size) & 0xFF, (Size) >> 8, Interval
#define COMPANION(Burst, Attributes, Size) 6, 0x30, Burst, Attributes, (Size) & 0xFF, (Size) >> 8
#define CLASS                              5, 0x24, 1, 5, 4

#define CONTROL   USB_ENDPOINT_TYPE_CONTROL
#define ISO       USB_ENDPOINT_TYPE_ISOCHRONOUS
#define BULK      USB_ENDPOINT_TYPE_BULK
#define INTERRUPT USB_ENDPOINT_TYPE_INTERRUPT

#define INFO_SIZE(Count) (FIELD_OFFSET(USBD_INTERFACE_INFORMATION, Pipes) + (Count) * sizeof(USBD_PIPE_INFORMATION))

typedef struct _WANTED
{
    UCHAR Number;
    UCHAR Setting;
    UCHAR Pipes;
} WANTED;

/* A disk, and an interface with three settings */
static const UCHAR Disk[] =
{
    CONFIG(2), CLASS,
    INTERFACE(0, 0, 2), CLASS, ENDPOINT(0x81, BULK, 64, 0), CLASS, CLASS, ENDPOINT(0x02, BULK, 32, 0),
    8, 11, 1, 1, 0, 0, 0, 0,
    INTERFACE(1, 0, 0),
    INTERFACE(1, 1, 1), ENDPOINT(0x83, INTERRUPT, 8, 10),
    INTERFACE(1, 2, 2), CLASS, ENDPOINT(0x83, INTERRUPT, 16, 1), ENDPOINT(0x04, ISO, 200, 1), CLASS
};
static const WANTED DiskAndSecond[] = { { 0, 0, 2 }, { 1, 2, 2 } };
static const WANTED DiskAndFirst[] = { { 0, 0, 2 }, { 1, 1, 1 } };
static const WANTED DiskAndNone[] = { { 0, 0, 2 }, { 1, 0, 0 } };

static PUSBPORT_DEVICE_HANDLE Device;
static ULONG FreeTime[32];
static union
{
    URB Urb;
    UCHAR Bytes[2048];
} Request;
static PUCHAR Given; /* the configuration descriptor of the caller */

/* What the device answers */
static UCHAR RefusedRequest, ActiveValue;
static USBD_STATUS QueryStatus, ResetStatus;
static BOOLEAN IsAnswerEmpty;

static USBD_STATUS Answer(PUSBPORT_ENDPOINT Endpoint, PUSB_DEFAULT_PIPE_SETUP_PACKET Setup, PULONG Length)
{
    if (Setup->bRequest == RefusedRequest && Setup->wValue.W)
        return USBD_STATUS_STALL_PID;
    if (Setup->bRequest == USB_REQUEST_GET_CONFIGURATION || Setup->bRequest == USB_REQUEST_GET_INTERFACE)
    {
        if (ActiveValue == 0xFF)
            return USBD_STATUS_STALL_PID;
        HOST_CHECK(Setup->bmRequestType.B == (Setup->bRequest == USB_REQUEST_GET_INTERFACE ? 0x81 : 0x80) && *Length == 1 && !Setup->wValue.W);
        HOST_CHECK(Setup->wIndex.W == (Setup->bRequest == USB_REQUEST_GET_INTERFACE ? 1 : 0));
        if (IsAnswerEmpty)
            *Length = 0;
        else
            *ControlData = ActiveValue;
        return QueryStatus;
    }
    return USBD_STATUS_SUCCESS;
}

NTSTATUS NTAPI USBPORT_SyncResetPipeAndClearStall(PDEVICE_OBJECT FdoDevice, PIRP Irp, PURB Urb)
{
    PUSBPORT_PIPE_HANDLE Pipe = Urb->UrbPipeRequest.PipeHandle;

    HOST_CHECK(FdoDevice == &Fdo && Urb->UrbHeader.Function == URB_FUNCTION_SYNC_RESET_PIPE_AND_CLEAR_STALL &&
               Urb->UrbHeader.Length == sizeof(struct _URB_PIPE_REQUEST) && Urb->UrbHeader.UsbdDeviceHandle == Device && !Urb->UrbHeader.UsbdFlags);
    HOST_CHECK(USBPORT_ValidatePipeHandle(Device, Pipe) && !(Pipe->Flags & PIPE_HANDLE_FLAG_CLOSED));
    Record("reset%02x ", Pipe->EndpointDescriptor.bEndpointAddress);
    return USBPORT_USBDStatusToNtStatus(Urb, ResetStatus);
}

static VOID Start(ULONG MiniportFlags, ULONG Speed)
{
    StartBus(MiniportFlags, MiniportFlags & USB_MINIPORT_FLAGS_USB2 ? TOTAL_USB20_BUS_BANDWIDTH : TOTAL_USB11_BUS_BANDWIDTH);
    memcpy(FreeTime, Extension->Bandwidth, sizeof(FreeTime));
    Device = Attach(Root, 2, Speed);
    ControlHook = Answer;
    RefusedRequest = 0;
    ActiveValue = 0xFF;
    QueryStatus = ResetStatus = USBD_STATUS_SUCCESS;
    IsAnswerEmpty = FALSE;
    Calls[0] = 0;
}

static VOID CheckHeld(const char *Name)
{
    HOST_CHECK_MSG(IsSemaphoreFree && !HeldCount && !Device->DeviceHandleLock, "%s: something stays held", Name);
}

/* Only the default pipe is left */
static VOID CheckUnconfigured(const char *Name)
{
    Settle();
    CheckHeld(Name);
    HOST_CHECK_MSG(!Device->ConfigHandle, "%s: the device keeps a configuration", Name);
    HOST_CHECK_MSG(CountList(&Device->PipeHandleList) == 1 && CountList(&Extension->EndpointList) == 1, "%s: %u pipes and %u endpoints are open", Name,
                   (unsigned)CountList(&Device->PipeHandleList), (unsigned)CountList(&Extension->EndpointList));
}

static VOID End(const char *Name)
{
    ULONG i;

    USBPORT_RemoveDevice(&Fdo, Device, 0);
    Settle();
    HOST_CHECK_MSG(!PoolBlocks && IsListEmpty(&Extension->EndpointList), "%s: %d blocks of memory and %u endpoints are left", Name, (int)PoolBlocks,
                   (unsigned)CountList(&Extension->EndpointList));
    for (i = 0; i < 32 && Extension->Bandwidth[i] == FreeTime[i]; i++)
        ;
    HOST_CHECK_MSG(i == 32, "%s: frame %u has %u bit times free, not %u", Name, (unsigned)i, (unsigned)Extension->Bandwidth[i % 32], (unsigned)FreeTime[i % 32]);
    CheckLockOrder();
}

static PUSBD_INTERFACE_INFORMATION InfoAt(ULONG Number)
{
    PUSBD_INTERFACE_INFORMATION Info = &Request.Urb.UrbSelectConfiguration.Interface;

    while (Number--)
        Info = (PVOID)((PUCHAR)Info + Info->Length);
    return Info;
}

static VOID Describe(const UCHAR *Descriptor, ULONG Length)
{
    free(Given);
    Given = malloc(Length);
    memcpy(Given, Descriptor, Length);
    ((PUSB_CONFIGURATION_DESCRIPTOR)Given)->wTotalLength = (USHORT)Length;
}

static VOID PrepareUrb(const WANTED *Wanted, ULONG Count)
{
    PUSBD_INTERFACE_INFORMATION Info = &Request.Urb.UrbSelectConfiguration.Interface;
    ULONG i;

    memset(&Request, 0, sizeof(Request));
    Request.Urb.UrbHeader.Function = URB_FUNCTION_SELECT_CONFIGURATION;
    Request.Urb.UrbHeader.UsbdDeviceHandle = Device;
    Request.Urb.UrbHeader.Status = 0x12345;
    Request.Urb.UrbSelectConfiguration.ConfigurationDescriptor = (PUSB_CONFIGURATION_DESCRIPTOR)Given;
    for (i = 0; i < Count; i++)
    {
        Info->Length = INFO_SIZE(Wanted[i].Pipes);
        Info->InterfaceNumber = Wanted[i].Number;
        Info->AlternateSetting = Wanted[i].Setting;
        Info->InterfaceHandle = (PVOID)0x5555;
        Info->Reserved = 0x55;
        Info = (PVOID)((PUCHAR)Info + Info->Length);
    }
    Request.Urb.UrbHeader.Length = (USHORT)((PUCHAR)Info - Request.Bytes);
}

static NTSTATUS SendUrb(VOID)
{
    Calls[0] = 0;
    return USBPORT_HandleSelectConfiguration(&Fdo, NULL, &Request.Urb);
}

static NTSTATUS Configure(const UCHAR *Descriptor, ULONG Length, const WANTED *Wanted, ULONG Count)
{
    Describe(Descriptor, Length);
    PrepareUrb(Wanted, Count);
    return SendUrb();
}

#define CONFIGURE(Descriptor, Wanted) Configure(Descriptor, sizeof(Descriptor), Wanted, RTL_NUMBER_OF(Wanted))

static VOID CheckRefused(NTSTATUS Status, USBD_STATUS Expected, const char *Name)
{
    HOST_CHECK_MSG(!NT_SUCCESS(Status) && Request.Urb.UrbHeader.Status == Expected, "%s: status 0x%x, 0x%x in the request", Name, (unsigned)Status,
                   (unsigned)Request.Urb.UrbHeader.Status);
    CheckUnconfigured(Name);
}

static PUSBPORT_INTERFACE_HANDLE HandleAt(ULONG Number)
{
    PLIST_ENTRY Entry = Device->ConfigHandle->InterfaceHandleList.Flink;

    while (Number--)
        Entry = Entry->Flink;
    return CONTAINING_RECORD(Entry, USBPORT_INTERFACE_HANDLE, InterfaceLink);
}

static VOID CheckInfo(PUSBD_INTERFACE_INFORMATION Info, const WANTED *Wanted, const char *Name)
{
    PUSBPORT_INTERFACE_HANDLE Handle = Info->InterfaceHandle;
    ULONG i;

    HOST_CHECK_MSG(Device->ConfigHandle != NULL, "%s: the device has no configuration", Name);
    if (!Device->ConfigHandle)
        return;
    HOST_CHECK_MSG(Info->Length == INFO_SIZE(Wanted->Pipes) && Info->NumberOfPipes == Wanted->Pipes, "%s: interface %u has %u pipes in %u bytes", Name,
                   Wanted->Number, (unsigned)Info->NumberOfPipes, Info->Length);
    HOST_CHECK_MSG(Info->Class == 0x10 + Wanted->Number && Info->SubClass == 0x20 + Wanted->Setting && Info->Protocol == 0x30 && !Info->Reserved,
                   "%s: interface %u has the class %02x %02x %02x", Name, Wanted->Number, Info->Class, Info->SubClass, Info->Protocol);
    for (i = 0; i < CountList(&Device->ConfigHandle->InterfaceHandleList) && HandleAt(i) != Handle; i++)
        ;
    HOST_CHECK_MSG(i < CountList(&Device->ConfigHandle->InterfaceHandleList), "%s: the handle of interface %u is not known", Name, Wanted->Number);
    if (i == CountList(&Device->ConfigHandle->InterfaceHandleList))
        return;
    HOST_CHECK(Handle->InterfaceDescriptor.bInterfaceNumber == Wanted->Number && Handle->InterfaceDescriptor.bAlternateSetting == Wanted->Setting &&
               Handle->InterfaceDescriptor.bNumEndpoints == Wanted->Pipes);
    for (i = 0; i < Wanted->Pipes; i++)
    {
        HOST_CHECK_MSG(Info->Pipes[i].PipeHandle == &Handle->PipeHandle[i] && USBPORT_ValidatePipeHandle(Device, Info->Pipes[i].PipeHandle),
                       "%s: pipe %u of interface %u is not open", Name, (unsigned)i, Wanted->Number);
        HOST_CHECK(Info->Pipes[i].EndpointAddress == Handle->PipeHandle[i].EndpointDescriptor.bEndpointAddress);
    }
}

static VOID CheckPipeInfo(PUSBD_PIPE_INFORMATION Pipe, UCHAR Address, USBD_PIPE_TYPE Type, USHORT Size, UCHAR Interval, const char *Name)
{
    HOST_CHECK_MSG(Pipe->EndpointAddress == Address && Pipe->PipeType == Type && Pipe->MaximumPacketSize == Size && Pipe->Interval == Interval,
                   "%s: pipe %02x of type %u has packets of %u bytes and the interval %u, not %02x, %u, %u, %u", Name, Pipe->EndpointAddress, Pipe->PipeType,
                   Pipe->MaximumPacketSize, Pipe->Interval, Address, Type, Size, Interval);
}

static VOID TestConfigure(VOID)
{
    const char *Name = "a disk with settings";
    NTSTATUS Status;

    Start(0, UsbFullSpeed);
    Status = CONFIGURE(Disk, DiskAndSecond);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS && Request.Urb.UrbHeader.Status == USBD_STATUS_SUCCESS, "%s: 0x%x", Name, (unsigned)Status);
    HOST_CHECK_MSG(Request.Urb.UrbSelectConfiguration.ConfigurationHandle && Request.Urb.UrbSelectConfiguration.ConfigurationHandle == Device->ConfigHandle,
                   "%s: no configuration", Name);
    HOST_CHECK(CountList(&Device->ConfigHandle->InterfaceHandleList) == 2 && HandleAt(0) == InfoAt(0)->InterfaceHandle && HandleAt(1) == InfoAt(1)->InterfaceHandle);
    HOST_CHECK(!memcmp(Device->ConfigHandle->ConfigurationDescriptor, Given, sizeof(Disk)) && (PUCHAR)Device->ConfigHandle->ConfigurationDescriptor != Given);
    HOST_CHECK_MSG(!strncmp(Calls, "config7@1 query open81@1 activate query open02@1 activate ", 58) && strstr(Calls, "if1.2@1 query open83@1 activate query open04@1 "),
                   "%s: \"%s\"", Name, Calls);
    CheckInfo(InfoAt(0), &DiskAndSecond[0], Name);
    CheckInfo(InfoAt(1), &DiskAndSecond[1], Name);
    CheckPipeInfo(&InfoAt(0)->Pipes[0], 0x81, UsbdPipeTypeBulk, 64, 0, Name);
    CheckPipeInfo(&InfoAt(0)->Pipes[1], 0x02, UsbdPipeTypeBulk, 32, 0, Name);
    CheckPipeInfo(&InfoAt(1)->Pipes[0], 0x83, UsbdPipeTypeInterrupt, 16, 1, Name);
    CheckPipeInfo(&InfoAt(1)->Pipes[1], 0x04, UsbdPipeTypeIsochronous, 200, 1, Name);
    CheckHeld(Name);
    HOST_CHECK(SemaphoreUses == 1);

    USBPORT_CloseConfiguration(Device, &Fdo);
    CheckUnconfigured(Name);
    USBPORT_CloseConfiguration(Device, &Fdo);
    End(Name);
}

/* A device can keep what its settings have changed, so the first setting is asked for as well */
static VOID TestFirstSetting(VOID)
{
    Start(0, UsbFullSpeed);
    HOST_CHECK(CONFIGURE(Disk, DiskAndNone) == STATUS_SUCCESS);
    HOST_CHECK_MSG(strstr(Calls, "if1.0@1 ") != NULL, "setting 0 of an interface with three settings is not asked for: \"%s\"", Calls);
    HOST_CHECK_MSG(!strstr(Calls, "if0."), "an interface without other settings is asked for one: \"%s\"", Calls);
    CheckInfo(InfoAt(1), &DiskAndNone[1], "a setting without pipes");
    End("the first setting");
}

static VOID TestSecondConfiguration(VOID)
{
    const char *Name = "a second configuration";
    PUSBPORT_CONFIGURATION_HANDLE Configuration;

    Start(0, UsbFullSpeed);
    HOST_CHECK(CONFIGURE(Disk, DiskAndSecond) == STATUS_SUCCESS);
    Configuration = Device->ConfigHandle;
    HOST_CHECK(CONFIGURE(Disk, DiskAndFirst) == STATUS_SUCCESS);
    HOST_CHECK(Device->ConfigHandle != Configuration);
    CheckInfo(InfoAt(1), &DiskAndFirst[1], Name);
    Settle();
    HOST_CHECK_MSG(CountList(&Device->PipeHandleList) == 4 && CountList(&Extension->EndpointList) == 4, "%s: %u pipes and %u endpoints are open", Name,
                   (unsigned)CountList(&Device->PipeHandleList), (unsigned)CountList(&Extension->EndpointList));

    /* The last configuration has ended even when the next one is refused */
    RefusedRequest = USB_REQUEST_SET_CONFIGURATION;
    CheckRefused(CONFIGURE(Disk, DiskAndSecond), USBD_STATUS_SET_CONFIG_FAILED, "a second configuration that the device refuses");
    End(Name);
}

static USBD_STATUS RefuseAll(PUSBPORT_ENDPOINT Endpoint, PUSB_DEFAULT_PIPE_SETUP_PACKET Setup, PULONG Length)
{
    return USBD_STATUS_STALL_PID;
}

static VOID TestUnconfigure(VOID)
{
    const char *Name = "a device that is unconfigured";
    ULONG i;

    for (i = 0; i < 2; i++)
    {
        Start(0, UsbFullSpeed);
        HOST_CHECK(CONFIGURE(Disk, DiskAndSecond) == STATUS_SUCCESS);
        ControlHook = i ? RefuseAll : Answer;
        PrepareUrb(NULL, 0);
        Request.Urb.UrbSelectConfiguration.ConfigurationDescriptor = NULL;
        Request.Urb.UrbSelectConfiguration.ConfigurationHandle = (PVOID)0x5555;
        HOST_CHECK_MSG(SendUrb() == STATUS_SUCCESS && Request.Urb.UrbHeader.Status == USBD_STATUS_SUCCESS, "%s: status 0x%x", Name,
                       (unsigned)Request.Urb.UrbHeader.Status);
        HOST_CHECK_MSG(strstr(Calls, "config0@1 ") && !Request.Urb.UrbSelectConfiguration.ConfigurationHandle, "%s: \"%s\"", Name, Calls);
        CheckUnconfigured(Name);
        End(Name);
    }
}

static VOID TestRefusedConfiguration(VOID)
{
    NTSTATUS Status;

    Start(0, UsbFullSpeed);
    RefusedRequest = USB_REQUEST_SET_CONFIGURATION;
    CheckRefused(CONFIGURE(Disk, DiskAndSecond), USBD_STATUS_SET_CONFIG_FAILED, "a refused configuration");
    HOST_CHECK_MSG(!strstr(Calls, "open"), "a refused configuration: \"%s\"", Calls);
    ActiveValue = 6;
    CheckRefused(CONFIGURE(Disk, DiskAndSecond), USBD_STATUS_SET_CONFIG_FAILED, "a refused configuration, another one is active");

    ActiveValue = 7;
    QueryStatus = USBD_STATUS_BABBLE_DETECTED;
    CheckRefused(CONFIGURE(Disk, DiskAndSecond), USBD_STATUS_SET_CONFIG_FAILED, "a refused configuration, a broken answer");
    QueryStatus = USBD_STATUS_SUCCESS;
    IsAnswerEmpty = TRUE;
    CheckRefused(CONFIGURE(Disk, DiskAndSecond), USBD_STATUS_SET_CONFIG_FAILED, "a refused configuration, an empty answer");
    IsAnswerEmpty = FALSE;

    /* It is active already, and the pipes go on where they were. Those of a new setting do not. */
    Status = CONFIGURE(Disk, DiskAndSecond);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS, "a configuration that is active: 0x%x", (unsigned)Status);
    HOST_CHECK_MSG(strstr(Calls, "reset81 ") && strstr(Calls, "reset02 ") && !strstr(Calls, "reset83 "), "a configuration that is active: \"%s\"", Calls);
    CheckInfo(InfoAt(0), &DiskAndSecond[0], "a configuration that is active");
    CheckHeld("a configuration that is active");

    FailedOpen = 0x02;
    CheckRefused(CONFIGURE(Disk, DiskAndSecond), USBD_STATUS_INSUFFICIENT_RESOURCES, "a pipe that does not open");
    FailedOpen = 0;
    ResetStatus = USBD_STATUS_STALL_PID;
    CheckRefused(CONFIGURE(Disk, DiskAndSecond), USBD_STATUS_STALL_PID, "a pipe that is not reset");
    End("a refused configuration");
}

static VOID TestInvalidRequest(VOID)
{
    PUSB_CONFIGURATION_DESCRIPTOR Descriptor;
    static const USHORT Lengths[] = { 0, 1, INFO_SIZE(0) - 1, INFO_SIZE(2) + 1, 0xFFFF };
    static const USHORT Totals[] = { 0, 8 };
    PURB Last;
    ULONG i;

    Start(0, UsbFullSpeed);
    for (i = 0; i < RTL_NUMBER_OF(Lengths); i++)
    {
        Describe(Disk, sizeof(Disk));
        PrepareUrb(DiskAndSecond, 2);
        InfoAt(1)->Length = Lengths[i];
        CheckRefused(SendUrb(), USBD_STATUS_INVALID_CONFIGURATION_DESCRIPTOR, "an interface of a wrong length");
        HOST_CHECK_MSG(!Calls[0], "an interface of a wrong length: \"%s\"", Calls);
    }
    CheckRefused(Configure(Disk, sizeof(Disk), DiskAndSecond, 1), USBD_STATUS_INVALID_CONFIGURATION_DESCRIPTOR, "an interface too few");
    CheckRefused(Configure(Disk, sizeof(Disk), DiskAndSecond, 0), USBD_STATUS_INVALID_CONFIGURATION_DESCRIPTOR, "no interface");
    for (i = 0; i < RTL_NUMBER_OF(Totals); i++)
    {
        Describe(Disk, sizeof(Disk));
        PrepareUrb(DiskAndSecond, 2);
        Descriptor = (PUSB_CONFIGURATION_DESCRIPTOR)Given;
        Descriptor->wTotalLength = Totals[i];
        CheckRefused(SendUrb(), USBD_STATUS_INVALID_CONFIGURATION_DESCRIPTOR, "a descriptor without a length");
        HOST_CHECK(!Calls[0]);
    }
    Describe((const UCHAR[]){ CONFIG(0) }, 9);
    PrepareUrb(NULL, 0);
    CheckRefused(SendUrb(), USBD_STATUS_INVALID_CONFIGURATION_DESCRIPTOR, "a configuration without interfaces");

    /* The memory of the request ends with the only interface that it has */
    Describe(Disk, sizeof(Disk));
    PrepareUrb(DiskAndNone + 1, 1);
    HOST_CHECK(Request.Urb.UrbHeader.Length % 16 == 0);
    Last = USBPORT_AllocPoolWithTagDbg(NonPagedPool, Request.Urb.UrbHeader.Length, USB_PORT_TAG, __FILE__, __LINE__);
    memcpy(Last, &Request, Request.Urb.UrbHeader.Length);
    HOST_CHECK(!NT_SUCCESS(USBPORT_HandleSelectConfiguration(&Fdo, NULL, Last)) && Last->UrbHeader.Status == USBD_STATUS_INVALID_CONFIGURATION_DESCRIPTOR);
    USBPORT_FreePoolWithTagDbg(Last, USB_PORT_TAG, __FILE__, __LINE__);

    /* What follows the last interface does not matter */
    Describe(Disk, sizeof(Disk));
    PrepareUrb(DiskAndSecond, 2);
    Request.Urb.UrbHeader.Length += 100;
    HOST_CHECK_MSG(SendUrb() == STATUS_SUCCESS, "a request that is too long: 0x%x", (unsigned)Request.Urb.UrbHeader.Status);
    End("an invalid request");
}

static VOID TestInvalidInterface(VOID)
{
    PUSBD_INTERFACE_INFORMATION Info;
    NTSTATUS Status;
    ULONG i;

    Start(0, UsbFullSpeed);
    Describe(Disk, sizeof(Disk));
    PrepareUrb((const WANTED[]){ { 0, 0, 2 }, { 1, 2, 1 } }, 2);
    CheckRefused(SendUrb(), USBD_STATUS_BUFFER_TOO_SMALL, "room for one pipe of two");
    HOST_CHECK_MSG(InfoAt(1)->Length == INFO_SIZE(2), "room for %u bytes is needed", InfoAt(1)->Length);
    HOST_CHECK_MSG(strstr(Calls, "config0@1 ") != NULL, "a configuration that fails late stays active: \"%s\"", Calls);

    for (i = 1; i < 32; i++)
    {
        PrepareUrb(DiskAndSecond, 2);
        InfoAt(1)->Pipes[1].PipeFlags = 1UL << i;
        Status = SendUrb();
        if (1UL << i & 0x13F)
        {
            HOST_CHECK_MSG(Status == STATUS_SUCCESS, "pipe flag 0x%lx: 0x%x", 1UL << i, (unsigned)Request.Urb.UrbHeader.Status);
            HOST_CHECK(Status != STATUS_SUCCESS || ((PUSBPORT_PIPE_HANDLE)InfoAt(1)->Pipes[1].PipeHandle)->PipeFlags == 1UL << i);
        }
        else
        {
            CheckRefused(Status, USBD_STATUS_INVALID_PIPE_FLAGS, "an unknown pipe flag");
        }
    }

    CheckRefused(CONFIGURE(Disk, ((const WANTED[]){ { 0, 0, 2 }, { 2, 0, 0 } })), USBD_STATUS_INTERFACE_NOT_FOUND, "an unknown interface");
    CheckRefused(CONFIGURE(Disk, ((const WANTED[]){ { 0, 1, 2 }, { 1, 0, 0 } })), USBD_STATUS_INTERFACE_NOT_FOUND, "an unknown setting");
    Info = InfoAt(0);
    HOST_CHECK_MSG(Info->Length == INFO_SIZE(0), "an unknown setting: %u bytes are needed", Info->Length);

    RefusedRequest = USB_REQUEST_SET_INTERFACE;
    CheckRefused(CONFIGURE(Disk, DiskAndSecond), USBD_STATUS_STALL_PID, "a refused setting");
    ActiveValue = 1;
    CheckRefused(CONFIGURE(Disk, DiskAndSecond), USBD_STATUS_STALL_PID, "a refused setting, another one is active");
    ActiveValue = 2;
    HOST_CHECK(CONFIGURE(Disk, DiskAndSecond) == STATUS_SUCCESS);
    HOST_CHECK_MSG(strstr(Calls, "reset83 ") && !strstr(Calls, "reset81 "), "a setting that is active: \"%s\"", Calls);
    End("an invalid interface");
}

/* What a device sends is not always complete */
static VOID TestBadDescriptors(VOID)
{
    static const WANTED First[] = { { 0, 0, 2 } }, Later[] = { { 1, 0, 1 } }, Setting[] = { { 0, 1, 1 } }, Empty[] = { { 0, 0, 0 } };
    static const UCHAR NoEndpoints[] = { CONFIG(1), INTERFACE(0, 0, 2) };
    static const UCHAR OneEndpoint[] = { CONFIG(1), INTERFACE(0, 0, 2), ENDPOINT(0x81, BULK, 64, 0) };
    static const UCHAR OtherSetting[] = { CONFIG(1), INTERFACE(0, 0, 2), ENDPOINT(0x81, BULK, 64, 0), INTERFACE(0, 1, 1), ENDPOINT(0x02, BULK, 64, 0) };
    static const UCHAR LastSetting[] = { CONFIG(1), INTERFACE(0, 0, 1), ENDPOINT(0x81, BULK, 64, 0), INTERFACE(0, 1, 1) };
    static const UCHAR ShortConfig[] = { 8, 2, 0, 0, 1, 7, 0, 0x80, INTERFACE(0, 0, 0), INTERFACE(0, 1, 2), ENDPOINT(0x81, BULK, 64, 0) };
    static const UCHAR OtherConfig[] = { 9, 3, 0, 0, 1, 7, 0, 0x80, 50, INTERFACE(0, 0, 2), ENDPOINT(0x81, BULK, 64, 0), ENDPOINT(0x02, BULK, 64, 0) };
    static const UCHAR OtherEndpoint[] = { CONFIG(1), INTERFACE(0, 0, 2), ENDPOINT(0x81, BULK, 64, 0), INTERFACE(1, 0, 1), ENDPOINT(0x02, BULK, 64, 0) };
    static const UCHAR ShortEndpoint[] = { CONFIG(1), INTERFACE(0, 0, 2), 6, 5, 0x81, BULK, 64, 0, ENDPOINT(0x02, BULK, 64, 0), ENDPOINT(0x03, BULK, 64, 0) };
    static const UCHAR CutEndpoint[] = { CONFIG(1), INTERFACE(0, 0, 2), ENDPOINT(0x81, BULK, 64, 0), 7, 5, 0x02, BULK };
    static const UCHAR ShortInterface[] = { CONFIG(1), 8, 4, 0, 0, 2, 0x10, 0x20, 0x30, ENDPOINT(0x81, BULK, 64, 0), ENDPOINT(0x02, BULK, 64, 0) };
    static const UCHAR NoLength[] = { CONFIG(1), 0, 0, INTERFACE(0, 0, 2), ENDPOINT(0x81, BULK, 64, 0), ENDPOINT(0x02, BULK, 64, 0) };
    static const UCHAR NoLengthLater[] = { CONFIG(1), INTERFACE(0, 0, 2), ENDPOINT(0x81, BULK, 64, 0), 0, 5, ENDPOINT(0x02, BULK, 64, 0) };
    static const UCHAR TooLong[] = { CONFIG(1), INTERFACE(0, 0, 2), ENDPOINT(0x81, BULK, 64, 0), 200, 0x24, ENDPOINT(0x02, BULK, 64, 0) };
    static const UCHAR OnlyConfig[] = { CONFIG(1) };
    static const UCHAR OneByte[] = { CONFIG(1), 9 };
    static const UCHAR Apart[] = { CONFIG(1), INTERFACE(0, 0, 0), INTERFACE(1, 0, 0), INTERFACE(0, 1, 1), ENDPOINT(0x81, BULK, 64, 0) };
    static const UCHAR NoInterface[] = { CONFIG(1), CLASS, ENDPOINT(0x81, BULK, 64, 0), ENDPOINT(0x02, BULK, 64, 0) };
    static const UCHAR LaterShort[] = { CONFIG(1), INTERFACE(0, 0, 0), INTERFACE(1, 0, 1), CLASS };
    static const struct
    {
        const char *Name;
        const UCHAR *Descriptor;
        ULONG Length;
        const WANTED *Wanted;
    } Cases[] =
    {
#define CASE(Name, Descriptor, Wanted) { Name, Descriptor, sizeof(Descriptor), Wanted }
        CASE("no endpoints", NoEndpoints, First), CASE("an endpoint too few", OneEndpoint, First), CASE("an endpoint of another interface", OtherEndpoint, First),
        CASE("an endpoint of another setting", OtherSetting, First), CASE("an endpoint of the last setting", LastSetting, Setting),
        CASE("a configuration that is too short", ShortConfig, Empty), CASE("a descriptor of another type", OtherConfig, First),
        CASE("an endpoint that is too short", ShortEndpoint, First), CASE("an endpoint that is cut off", CutEndpoint, First),
        CASE("an interface that is too short", ShortInterface, First), CASE("a descriptor without a length", NoLength, First),
        CASE("an endpoint without a length", NoLengthLater, First), CASE("a descriptor past the end", TooLong, First),
        CASE("nothing but the configuration", OnlyConfig, First), CASE("one byte more", OneByte, First), CASE("settings that are apart", Apart, Setting),
        CASE("endpoints without an interface", NoInterface, First), CASE("a later interface without endpoints", LaterShort, Later)
    };
    ULONG i;

    Start(0, UsbFullSpeed);
    for (i = 0; i < RTL_NUMBER_OF(Cases); i++)
        CheckRefused(Configure(Cases[i].Descriptor, Cases[i].Length, Cases[i].Wanted, 1), USBD_STATUS_INTERFACE_NOT_FOUND, Cases[i].Name);
    End("bad descriptors");
}

/* The copy of the driver ends where its memory ends */
static VOID TestLastDescriptor(VOID)
{
    static const UCHAR Edge[] = { CONFIG(1), INTERFACE(0, 0, 2), ENDPOINT(0x81, BULK, 64, 0), ENDPOINT(0x02, BULK, 64, 0), 8, 0x24, 1, 2, 3, 4, 5, 6 };
    static const WANTED Wanted[] = { { 0, 0, 2 } };

    HOST_CHECK((sizeof(USBPORT_CONFIGURATION_HANDLE) + sizeof(Edge)) % 16 == 0);
    Start(0, UsbFullSpeed);
    HOST_CHECK(CONFIGURE(Edge, Wanted) == STATUS_SUCCESS);
    CheckInfo(InfoAt(0), &Wanted[0], "the last descriptor");
    HOST_CHECK(CONFIGURE(Edge, ((const WANTED[]){ { 1, 0, 0 } })) != STATUS_SUCCESS);
    End("the last descriptor");
}

/* USB 2.0, 5.5.3 to 5.8.3 */
static VOID TestPacketSizes(VOID)
{
    static const struct
    {
        UCHAR Speed, Type;
        USHORT Size;
        BOOLEAN IsValid;
    } Cases[] =
    {
        { UsbLowSpeed, INTERRUPT, 8, TRUE }, { UsbLowSpeed, INTERRUPT, 1, TRUE }, { UsbLowSpeed, INTERRUPT, 9, FALSE }, { UsbLowSpeed, INTERRUPT, 0, FALSE },
        { UsbLowSpeed, CONTROL, 8, TRUE }, { UsbLowSpeed, CONTROL, 16, FALSE }, { UsbLowSpeed, BULK, 8, FALSE }, { UsbLowSpeed, ISO, 8, FALSE },
        { UsbFullSpeed, INTERRUPT, 64, TRUE }, { UsbFullSpeed, INTERRUPT, 65, FALSE }, { UsbFullSpeed, INTERRUPT, 0, TRUE },
        { UsbFullSpeed, CONTROL, 64, TRUE }, { UsbFullSpeed, CONTROL, 65, FALSE }, { UsbFullSpeed, CONTROL, 0, FALSE },
        { UsbFullSpeed, BULK, 64, TRUE }, { UsbFullSpeed, BULK, 512, FALSE }, { UsbFullSpeed, BULK, 0, FALSE },
        { UsbFullSpeed, ISO, 1023, TRUE }, { UsbFullSpeed, ISO, 1024, FALSE }, { UsbFullSpeed, ISO, 0, TRUE },
        { UsbHighSpeed, BULK, 512, TRUE }, { UsbHighSpeed, INTERRUPT, 1024, TRUE }, { UsbHighSpeed, ISO, 0, TRUE }
    };
    static const WANTED Wanted[] = { { 0, 0, 1 } };
    char Name[80];
    NTSTATUS Status;
    ULONG i;

    for (i = 0; i < RTL_NUMBER_OF(Cases); i++)
    {
        UCHAR Descriptor[] = { CONFIG(1), INTERFACE(0, 0, 1), ENDPOINT(0x81, Cases[i].Type, Cases[i].Size, 4) };

        sprintf(Name, "speed %u, type %u, %u bytes", Cases[i].Speed, Cases[i].Type, Cases[i].Size);
        Start(Cases[i].Speed == UsbHighSpeed ? USB_MINIPORT_FLAGS_USB2 : 0, Cases[i].Speed);
        Status = CONFIGURE(Descriptor, Wanted);
        if (Cases[i].IsValid)
        {
            HOST_CHECK_MSG(Status == STATUS_SUCCESS, "%s: 0x%x", Name, (unsigned)Request.Urb.UrbHeader.Status);
            if (Status == STATUS_SUCCESS)
                CheckInfo(InfoAt(0), &Wanted[0], Name);
        }
        else
        {
            CheckRefused(Status, USBD_STATUS_INVALID_PARAMETER, Name);
            HOST_CHECK_MSG(!strstr(Calls, "open"), "%s: \"%s\"", Name, Calls);
        }
        End(Name);
    }
}

static VOID TestPipeInformation(VOID)
{
    static const struct
    {
        UCHAR Speed, Type;
        USHORT Size;
        UCHAR Interval;
        USHORT ExpectedSize;
        UCHAR ExpectedInterval;
    } Cases[] =
    {
        { UsbHighSpeed, INTERRUPT, 64, 9, 64, 6 }, { UsbHighSpeed, INTERRUPT, 64, 6, 64, 6 }, { UsbHighSpeed, INTERRUPT, 64, 4, 64, 4 },
        { UsbHighSpeed, INTERRUPT, 0x0C00, 4, 2048, 4 }, { UsbHighSpeed, ISO, 0x1400, 9, 3072, 9 }, { UsbHighSpeed, BULK, 512, 9, 512, 9 },
        { UsbFullSpeed, INTERRUPT, 8, 255, 8, 32 }, { UsbFullSpeed, INTERRUPT, 8, 10, 8, 8 }, { UsbFullSpeed, INTERRUPT, 8, 1, 8, 1 },
        { UsbFullSpeed, INTERRUPT, 0, 10, 0, 10 }, { UsbFullSpeed, ISO, 100, 10, 100, 10 }, { UsbLowSpeed, INTERRUPT, 8, 10, 8, 8 },
        { UsbSuperSpeed, INTERRUPT, 1024, 9, 1024, 9 }
    };
    static const WANTED Wanted[] = { { 0, 0, 1 } };
    PUSBPORT_PIPE_HANDLE Pipe;
    char Name[80];
    ULONG i;

    for (i = 0; i < RTL_NUMBER_OF(Cases); i++)
    {
        UCHAR Descriptor[] = { CONFIG(1), INTERFACE(0, 0, 1), ENDPOINT(0x81, 0xF0 | Cases[i].Type, Cases[i].Size, Cases[i].Interval) };

        sprintf(Name, "speed %u, type %u, %u bytes, interval %u", Cases[i].Speed, Cases[i].Type, Cases[i].Size, Cases[i].Interval);
        Start(Cases[i].Speed == UsbHighSpeed ? USB_MINIPORT_FLAGS_USB2 : 0, Cases[i].Speed);
        HOST_CHECK_MSG(CONFIGURE(Descriptor, Wanted) == STATUS_SUCCESS, "%s: 0x%x", Name, (unsigned)Request.Urb.UrbHeader.Status);
        CheckPipeInfo(&InfoAt(0)->Pipes[0], 0x81, (USBD_PIPE_TYPE)Cases[i].Type, Cases[i].ExpectedSize, Cases[i].ExpectedInterval, Name);
        Pipe = InfoAt(0)->Pipes[0].PipeHandle;
        HOST_CHECK_MSG(!memcmp(&Pipe->EndpointDescriptor, Descriptor + 18, 7), "%s: the pipe has another descriptor", Name);
        End(Name);
    }

    /* The caller can set another size, it stays for the next one */
    Start(0, UsbFullSpeed);
    Describe(Disk, sizeof(Disk));
    PrepareUrb(DiskAndSecond, 2);
    InfoAt(1)->Pipes[1].PipeFlags = USBD_PF_CHANGE_MAX_PACKET;
    InfoAt(1)->Pipes[1].MaximumPacketSize = 300;
    InfoAt(1)->Pipes[0].MaximumPacketSize = 40;
    HOST_CHECK(SendUrb() == STATUS_SUCCESS);
    CheckPipeInfo(&InfoAt(1)->Pipes[0], 0x83, UsbdPipeTypeInterrupt, 16, 1, "another packet size");
    CheckPipeInfo(&InfoAt(1)->Pipes[1], 0x04, UsbdPipeTypeIsochronous, 300, 1, "another packet size");
    Pipe = InfoAt(1)->Pipes[1].PipeHandle;
    HOST_CHECK(Pipe->Endpoint->EndpointProperties.TotalMaxPacketSize == 300 && Pipe->PipeFlags == USBD_PF_CHANGE_MAX_PACKET);
    HOST_CHECK_MSG(!memcmp(Given, Disk, 2) && !memcmp(Given + 4, Disk + 4, sizeof(Disk) - 4), "the descriptor of the caller is changed");
    End("another packet size");
}

static VOID TestCompanions(VOID)
{
    static const UCHAR Fast[] =
    {
        CONFIG(1), INTERFACE(0, 0, 5),
        ENDPOINT(0x81, BULK, 1024, 0), COMPANION(15, 4, 0),
        ENDPOINT(0x02, BULK, 1024, 0), 7, 0x24, 1, 5, 4, 3, 2, COMPANION(7, 0, 0),
        ENDPOINT(0x05, BULK, 1024, 0), 4, 0x30, 3, 1,
        ENDPOINT(0x83, ISO, 1024, 1), COMPANION(2, 1, 6144),
        ENDPOINT(0x04, BULK, 1024, 0), 6, 0x30, 3
    };
    static const WANTED Wanted[] = { { 0, 0, 5 } };
    PUSBPORT_PIPE_HANDLE Pipes;
    ULONG i;

    for (i = 0; i < 2; i++)
    {
        Start(i ? USB_MINIPORT_FLAGS_USB2 : 0, i ? UsbHighSpeed : UsbSuperSpeed);
        HOST_CHECK_MSG(CONFIGURE(Fast, Wanted) == STATUS_SUCCESS, "SuperSpeed: 0x%x", (unsigned)Request.Urb.UrbHeader.Status);
        Pipes = HandleAt(0)->PipeHandle;
        if (i)
        {
            HOST_CHECK(!Pipes[0].SsCompanionValid && !Pipes[0].SsCompanionMaxBurst && !Pipes[3].SsCompanionValid);
        }
        else
        {
            HOST_CHECK(Pipes[0].SsCompanionValid && Pipes[0].SsCompanionMaxBurst == 15 && Pipes[0].SsCompanionAttributes == 4 && !Pipes[0].SsCompanionBytesPerInterval);
            HOST_CHECK(Pipes[3].SsCompanionValid && Pipes[3].SsCompanionMaxBurst == 2 && Pipes[3].SsCompanionAttributes == 1 && Pipes[3].SsCompanionBytesPerInterval == 6144);
            HOST_CHECK(Pipes[0].Endpoint->EndpointProperties.TransactionPerMicroframe == 16 && Pipes[3].Endpoint->EndpointProperties.TotalMaxPacketSize == 6144);
        }
        HOST_CHECK_MSG(!Pipes[1].SsCompanionValid && !Pipes[1].SsCompanionMaxBurst, "a companion that does not follow its endpoint is used");
        HOST_CHECK_MSG(!Pipes[2].SsCompanionValid && !Pipes[2].SsCompanionMaxBurst, "a companion that is too short is used");
        HOST_CHECK_MSG(!Pipes[4].SsCompanionValid && !Pipes[4].SsCompanionMaxBurst, "a companion that is cut off is used");
        End("SuperSpeed");
    }
}

static VOID TestLostPipe(VOID)
{
    static const USHORT Addresses[] = { 0x81, 0x02, 0x83, 0x04 };
    ULONG i;

    for (i = 0; i < RTL_NUMBER_OF(Addresses); i++)
    {
        Start(0, UsbFullSpeed);
        FailedOpen = Addresses[i];
        CheckRefused(CONFIGURE(Disk, DiskAndSecond), USBD_STATUS_INSUFFICIENT_RESOURCES, "a pipe that does not open");
        HOST_CHECK(InfoAt(i / 2)->Pipes[i % 2].PipeHandle == (PVOID)-1 && InfoAt(i / 2)->Pipes[i % 2].EndpointAddress == Addresses[i]);
        HOST_CHECK_MSG(strstr(Calls, "config0@1 ") != NULL, "a configuration that fails late stays active: \"%s\"", Calls);
        End("a pipe that does not open");
    }
}

static VOID TestLowMemory(VOID)
{
    ULONG i, Refused, Failures = 0;
    NTSTATUS Status;

    for (Refused = i = 0; i < 100; i++)
    {
        Start(0, UsbFullSpeed);
        ActiveValue = Refused == USB_REQUEST_SET_CONFIGURATION ? 7 : 2;
        RefusedRequest = (UCHAR)Refused;
        Describe(Disk, sizeof(Disk));
        PrepareUrb(DiskAndSecond, 2);
        HostPoolFailAfter = i;
        Status = SendUrb();
        if (HostPoolFailAfter >= 0)
        {
            HostPoolFailAfter = -1;
            HOST_CHECK(Status == STATUS_SUCCESS);
            End("enough memory");
            if (Refused == USB_REQUEST_SET_INTERFACE)
                break;
            Refused = Refused ? USB_REQUEST_SET_INTERFACE : USB_REQUEST_SET_CONFIGURATION;
            i = MAXULONG;
            continue;
        }
        Failures++;
        HOST_CHECK_MSG(!NT_SUCCESS(Status) && USBD_ERROR(Request.Urb.UrbHeader.Status), "allocation %u fails: 0x%x", (unsigned)i, (unsigned)Status);
        CheckUnconfigured("low memory");
        End("low memory");
    }
    HOST_CHECK_MSG(Failures > 30 && i < 100, "%u allocations", (unsigned)Failures);
}

static VOID PrepareInterface(const WANTED *Wanted)
{
    PUSBD_INTERFACE_INFORMATION Info = &Request.Urb.UrbSelectInterface.Interface;

    memset(&Request, 0, sizeof(Request));
    Request.Urb.UrbHeader.Function = URB_FUNCTION_SELECT_INTERFACE;
    Request.Urb.UrbHeader.UsbdDeviceHandle = Device;
    Request.Urb.UrbHeader.Status = 0x12345;
    Request.Urb.UrbSelectInterface.ConfigurationHandle = Device->ConfigHandle;
    Info->Length = INFO_SIZE(Wanted->Pipes);
    Info->InterfaceNumber = Wanted->Number;
    Info->AlternateSetting = Wanted->Setting;
    Request.Urb.UrbHeader.Length = 0x1111;
    Calls[0] = 0;
}

static NTSTATUS SelectInterface(const WANTED *Wanted)
{
    PrepareInterface(Wanted);
    return USBPORT_HandleSelectInterface(&Fdo, NULL, &Request.Urb);
}

static VOID CheckSelected(NTSTATUS Status, const WANTED *Wanted, const char *Name)
{
    PUSBPORT_INTERFACE_HANDLE Handle;

    HOST_CHECK_MSG(Status == STATUS_SUCCESS && Request.Urb.UrbHeader.Status == USBD_STATUS_SUCCESS, "%s: 0x%x", Name, (unsigned)Request.Urb.UrbHeader.Status);
    HOST_CHECK_MSG(Request.Urb.UrbHeader.Length == FIELD_OFFSET(struct _URB_SELECT_INTERFACE, Interface) + INFO_SIZE(Wanted->Pipes),
                   "%s: the request has %u bytes", Name, Request.Urb.UrbHeader.Length);
    CheckInfo(&Request.Urb.UrbSelectInterface.Interface, Wanted, Name);
    Handle = Request.Urb.UrbSelectInterface.Interface.InterfaceHandle;
    HOST_CHECK_MSG(CountList(&Device->ConfigHandle->InterfaceHandleList) == 2 && HandleAt(1) == Handle, "%s: the configuration has %u interfaces", Name,
                   (unsigned)CountList(&Device->ConfigHandle->InterfaceHandleList));
    Settle();
    HOST_CHECK_MSG(CountList(&Extension->EndpointList) == 3u + Wanted->Pipes, "%s: %u endpoints are open", Name, (unsigned)CountList(&Extension->EndpointList));
    CheckHeld(Name);
}

static VOID TestSelectInterface(VOID)
{
    PUSBPORT_CONFIGURATION_HANDLE Configuration;
    PUSBPORT_INTERFACE_HANDLE Before;

    Start(0, UsbFullSpeed);
    HOST_CHECK(CONFIGURE(Disk, DiskAndNone) == STATUS_SUCCESS);
    CheckSelected(SelectInterface(&DiskAndFirst[1]), &DiskAndFirst[1], "setting 1");
    HOST_CHECK_MSG(!strncmp(Calls, "if1.1@1 query open83@1 ", 23), "setting 1: \"%s\"", Calls);
    CheckSelected(SelectInterface(&DiskAndSecond[1]), &DiskAndSecond[1], "setting 2");
    CheckSelected(SelectInterface(&DiskAndNone[1]), &DiskAndNone[1], "setting 0");
    HOST_CHECK_MSG(strstr(Calls, "if1.0@1 ") != NULL, "setting 0: \"%s\"", Calls);

    /* The new pipes start with DATA0, so the device has to start again as well */
    CheckSelected(SelectInterface(&DiskAndFirst[1]), &DiskAndFirst[1], "setting 1");
    ActiveValue = 1;
    CheckSelected(SelectInterface(&DiskAndFirst[1]), &DiskAndFirst[1], "the same setting");
    HOST_CHECK_MSG(strstr(Calls, "if1.1@1 ") != NULL, "the same setting is not asked for again: \"%s\"", Calls);
    RefusedRequest = USB_REQUEST_SET_INTERFACE;
    CheckSelected(SelectInterface(&DiskAndFirst[1]), &DiskAndFirst[1], "the same setting, refused");
    HOST_CHECK_MSG(strstr(Calls, "reset83 ") != NULL, "the same setting, refused: \"%s\"", Calls);
    RefusedRequest = 0;

    PrepareInterface(&DiskAndSecond[1]);
    Configuration = Device->ConfigHandle;
    Request.Urb.UrbSelectInterface.ConfigurationHandle = NULL;
    CheckSelected(USBPORT_HandleSelectInterface(&Fdo, NULL, &Request.Urb), &DiskAndSecond[1], "no configuration handle");
    HOST_CHECK(Request.Urb.UrbSelectInterface.ConfigurationHandle == Configuration);

    /* An interface without other settings is only opened again */
    HOST_CHECK(SelectInterface(&DiskAndNone[0]) == STATUS_SUCCESS);
    CheckInfo(&Request.Urb.UrbSelectInterface.Interface, &DiskAndNone[0], "the disk again");
    HOST_CHECK_MSG(!strstr(Calls, "if") && !strstr(Calls, "reset") && strstr(Calls, "open81@1 "), "the disk again: \"%s\"", Calls);
    CheckSelected(SelectInterface(&DiskAndSecond[1]), &DiskAndSecond[1], "setting 2 again");

    /* A request with mistakes changes nothing */
    Before = HandleAt(1);
    HOST_CHECK(!NT_SUCCESS(SelectInterface(&(const WANTED){ 1, 1, 0 })) && Request.Urb.UrbHeader.Status == USBD_STATUS_BUFFER_TOO_SMALL);
    HOST_CHECK(Request.Urb.UrbSelectInterface.Interface.InterfaceHandle == (PVOID)-1 && Request.Urb.UrbSelectInterface.Interface.Length == INFO_SIZE(1));
    HOST_CHECK(!NT_SUCCESS(SelectInterface(&(const WANTED){ 1, 3, 1 })) && Request.Urb.UrbHeader.Status == USBD_STATUS_INTERFACE_NOT_FOUND);
    HOST_CHECK(HandleAt(1) == Before && USBPORT_ValidatePipeHandle(Device, &Before->PipeHandle[0]) && !Calls[0]);
    CheckHeld("a wrong request");
    End("settings");
}

static VOID TestRefusedInterface(VOID)
{
    const char *Name = "a refused setting";
    ULONG i;

    for (i = 0; i < 2; i++)
    {
        Start(0, UsbFullSpeed);
        HOST_CHECK(CONFIGURE(Disk, DiskAndFirst) == STATUS_SUCCESS);
        if (i)
            FailedOpen = 0x04;
        else
            RefusedRequest = USB_REQUEST_SET_INTERFACE;
        HOST_CHECK(!NT_SUCCESS(SelectInterface(&DiskAndSecond[1])));
        HOST_CHECK_MSG(Request.Urb.UrbHeader.Status == (i ? USBD_STATUS_INSUFFICIENT_RESOURCES : USBD_STATUS_STALL_PID), "%s: 0x%x", Name,
                       (unsigned)Request.Urb.UrbHeader.Status);
        HOST_CHECK(Request.Urb.UrbSelectInterface.Interface.InterfaceHandle == (PVOID)-1);
        Settle();
        CheckHeld(Name);
        HOST_CHECK_MSG(CountList(&Device->ConfigHandle->InterfaceHandleList) == 1 && CountList(&Extension->EndpointList) == 3, "%s: %u interfaces, %u endpoints",
                       Name, (unsigned)CountList(&Device->ConfigHandle->InterfaceHandleList), (unsigned)CountList(&Extension->EndpointList));
        FailedOpen = RefusedRequest = 0;
        CheckSelected(SelectInterface(&DiskAndFirst[1]), &DiskAndFirst[1], "the setting after a refused one");
        End(Name);
    }
}

static VOID TestNoConfiguration(VOID)
{
    Start(0, UsbFullSpeed);
    HOST_CHECK(!NT_SUCCESS(SelectInterface(&DiskAndFirst[1])) && USBD_ERROR(Request.Urb.UrbHeader.Status) && !Calls[0]);
    CheckUnconfigured("a setting without a configuration");
    End("a setting without a configuration");
}

/* A device goes on with its settings after a reset, the first one included */
static VOID TestReset(VOID)
{
    PUSBPORT_DEVICE_HANDLE Before;

    Start(0, UsbFullSpeed);
    HOST_CHECK(CONFIGURE(Disk, DiskAndNone) == STATUS_SUCCESS);
    Before = Device;
    Device = Attach(Root, 2, UsbFullSpeed);
    HOST_CHECK(USBPORT_RestoreDevice(&Fdo, Before, Device) == STATUS_SUCCESS);
    HOST_CHECK_MSG(!strncmp(Calls, "config7@2 if1.0@2 ", 18) && !strstr(Calls, "if0."), "a reset: \"%s\"", Calls);
    CheckSelected(SelectInterface(&DiskAndSecond[1]), &DiskAndSecond[1], "a setting after a reset");
    End("a reset");
}

static VOID (*const Tests[])(VOID) =
{
    TestConfigure, TestFirstSetting, TestSecondConfiguration, TestUnconfigure, TestRefusedConfiguration, TestInvalidRequest, TestInvalidInterface,
    TestBadDescriptors, TestLastDescriptor, TestPacketSizes, TestPipeInformation, TestCompanions, TestLostPipe, TestLowMemory, TestSelectInterface, TestRefusedInterface,
    TestNoConfiguration, TestReset
};

/* With a number only that test runs */
int main(int argc, char **argv)
{
    ULONG i;

    for (i = 0; i < RTL_NUMBER_OF(Tests); i++)
    {
        if (argc < 2 || (ULONG)atoi(argv[1]) == i)
            Tests[i]();
    }
    free(Given);
    return HOST_CHECK_DONE();
}
