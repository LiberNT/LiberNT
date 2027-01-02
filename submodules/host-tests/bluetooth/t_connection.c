/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A paired device connects on request and stays disconnected after the user disconnects it
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#include <initguid.h>
#include "drivers/bluetooth/bthmini/radio.c"
#include "drivers/bluetooth/bthmini/conn.c"
#include "drivers/bluetooth/bthmini/le.c"
#include "drivers/bluetooth/bthmini/brb.c"
#include <hostrt.h>
#include <hostwdf.h>

#define CLASSIC 0x010203040506ULL
#define LE      0x410504030201ULL

static BTHMINI_DEVICE Dev;
static BTHMINI_CONNECTION Input;
static ULONG Completed, Creates, Disconnects, Accepts, LeCreates, LeCancels, Indications, Channels, Reports;
static NTSTATUS Result;
static BOOLEAN FailCreate, Cancelled;
static PBTHMINI_REMOTE Remote;
static WDFREQUEST Request = (WDFREQUEST)&Input;

static const UCHAR Connected[] = { 3, 11, 0, 9, 0, 6, 5, 4, 3, 2, 1, 1, 0 };
static const UCHAR PageTimeout[] = { 3, 11, 4, 0, 0, 6, 5, 4, 3, 2, 1, 1, 0 };
static const UCHAR Dropped[] = { 5, 4, 0, 9, 0, 0x16 };
static const UCHAR Incoming[] = { 4, 10, 6, 5, 4, 3, 2, 1, 4, 4, 0x24, 1 };
static const UCHAR LeConnected[] = { 0x3e, 19, 1, 0, 9, 0, 0, 1, 1, 2, 3, 4, 5, 0x41, 24, 0, 0, 0, 0xf4, 1, 0 };
static const UCHAR LeCancelled[] = { 0x3e, 19, 1, 2, 0, 0, 0, 1, 1, 2, 3, 4, 5, 0x41, 24, 0, 0, 0, 0xf4, 1, 0 };

static PDEVICE_OBJECT NTAPI Physical(PWDF_DRIVER_GLOBALS Globals, WDFDEVICE Device) { return (PDEVICE_OBJECT)&Dev; }
static BOOLEAN NTAPI IsCanceled(PWDF_DRIVER_GLOBALS Globals, WDFREQUEST From) { return Cancelled; }

static NTSTATUS NTAPI GetInput(PWDF_DRIVER_GLOBALS Globals, WDFREQUEST From, size_t Size, PVOID *Buffer, size_t *Length)
{
    HOST_CHECK(Size == sizeof(Input));
    *Buffer = &Input;
    return STATUS_SUCCESS;
}

static VOID NTAPI Complete(PWDF_DRIVER_GLOBALS Globals, WDFREQUEST From, NTSTATUS Status)
{
    Completed++;
    Result = Status;
}

static NTSTATUS NTAPI CreateQueue(PWDF_DRIVER_GLOBALS Globals, WDFDEVICE Device, PWDF_IO_QUEUE_CONFIG Config,
                                  PWDF_OBJECT_ATTRIBUTES Attributes, WDFQUEUE *Queue)
{
    *Queue = (WDFQUEUE)&Channels;
    return STATUS_SUCCESS;
}

static NTSTATUS NTAPI NextRequest(PWDF_DRIVER_GLOBALS Globals, WDFQUEUE Queue, WDFREQUEST *Next) { return STATUS_NO_MORE_ENTRIES; }
static VOID NTAPI DeleteQueue(PWDF_DRIVER_GLOBALS Globals, WDFOBJECT Object) { HOST_CHECK(Object == (WDFOBJECT)&Channels); }

NTSTATUS NTAPI IoReportTargetDeviceChangeAsynchronous(PDEVICE_OBJECT Pdo, PVOID Data,
                                                      PDEVICE_CHANGE_COMPLETE_CALLBACK Callback, PVOID Context)
{
    Reports++;
    return STATUS_SUCCESS;
}

NTSTATUS BthHciQueueCommand(PBTHMINI_DEVICE Device, USHORT Opcode, const UCHAR *Data, UCHAR Length)
{
    switch (Opcode)
    {
        case HCI_CREATE_CONNECTION:
            if (FailCreate)
                return STATUS_INSUFFICIENT_RESOURCES;
            Creates++;
            break;
        case HCI_DISCONNECT:
            HOST_CHECK(Data[0] == 9 && Data[2] == HCI_REMOTE_USER_TERMINATED);
            Disconnects++;
            break;
        case HCI_LE_ADD_TO_ACCEPT_LIST:
            Accepts++;
            break;
        case HCI_LE_CREATE_CONNECTION:
            LeCreates++;
            break;
        case HCI_LE_CREATE_CONNECTION_CANCEL:
            LeCancels++;
            break;
    }
    return STATUS_SUCCESS;
}

NTSTATUS BthL2capConnect(PBTHMINI_DEVICE Device, PBTHMINI_REMOTE To, USHORT Psm, const BTHMINI_CHANNEL_CALLBACKS *Callbacks,
                         PVOID Context, PBTHMINI_CHANNEL *Channel)
{
    Channels++;
    return STATUS_UNSUCCESSFUL;
}

VOID BthL2capLinkChanged(PBTHMINI_DEVICE Device, PBTHMINI_REMOTE From, NTSTATUS Status) {}
VOID BthL2capLeLinkDown(PBTHMINI_DEVICE Device, PBTHMINI_REMOTE From) {}
VOID BthGattLinkReady(PBTHMINI_DEVICE Device, PBTHMINI_REMOTE From) {}
VOID BthGattLinkDown(PBTHMINI_DEVICE Device, PBTHMINI_REMOTE From, NTSTATUS Status) {}
VOID BthGattTick(PBTHMINI_DEVICE Device) {}
VOID BthGattFree(PBTHMINI_REMOTE From) {}
VOID BthSmpLinkUp(PBTHMINI_DEVICE Device, PBTHMINI_REMOTE From) {}
VOID BthSmpLinkDown(PBTHMINI_DEVICE Device, PBTHMINI_REMOTE From, NTSTATUS Status) {}
VOID BthSmpTick(PBTHMINI_DEVICE Device) {}

NTSTATUS NTAPI ZwCreateKey(PHANDLE Key, ACCESS_MASK Access, POBJECT_ATTRIBUTES Attributes,
                           ULONG Index, PUNICODE_STRING Class, ULONG Options, PULONG Disposition)
{
    return STATUS_UNSUCCESSFUL;
}

BOOLEAN BthGattConnectionParameters(PBTHMINI_REMOTE From, PBTHMINI_LE_PARAMETERS Settings) { return FALSE; }

static VOID Indicate(PVOID Context, INDICATION_CODE Code, PINDICATION_PARAMETERS Parameters)
{
    HOST_CHECK(Context == &Dev && Code == BTHMINI_INDICATION_CONNECT && Parameters->BtAddress == CLASSIC);
    Indications++;
}

static VOID Begin(BTH_ADDR Address, ULONG Flags)
{
    RtlZeroMemory(&Dev, sizeof(Dev));
    InitializeListHead(&Dev.Remotes);
    InitializeListHead(&Dev.ProfileServers);
    InitializeListHead(&Dev.ProfileChannels);
    InitializeListHead(&Dev.ProfilePsms);
    Dev.LeEnabled = TRUE;
    Dev.LeAcceptListSize = 8;
    Dev.LeAcceptListDirty = TRUE;
    Completed = Creates = Disconnects = Accepts = LeCreates = LeCancels = Indications = Channels = Reports = 0;
    FailCreate = Cancelled = FALSE;
    Result = STATUS_PENDING;
    HostSetInterruptTime(0);
    Remote = BthRadioGetRemote(&Dev, Address);
    Remote->Flags |= Flags;
    Input.Address = Address;
}

static NTSTATUS Set(BOOLEAN Connect)
{
    Input.Connect = Connect;
    return BthConnSetConnection(&Dev, Request);
}

static NTSTATUS Open(VOID)
{
    struct _BRB_L2CA_OPEN_CHANNEL Channel = { 0 };

    Channel.Psm = PSM_AVDTP;
    Channel.BtAddress = CLASSIC;
    return BthBrbOpenChannel(&Dev, Request, &Channel);
}

static VOID Classic(VOID)
{
    struct _BRB_L2CA_REGISTER_SERVER Server = { 0 }, Other = { 0 };

    Begin(CLASSIC, BDIF_PAIRED);
    Server.BtAddress = CLASSIC;
    Other.BtAddress = CLASSIC + 1;
    Server.IndicationCallback = Other.IndicationCallback = Indicate;
    Server.IndicationCallbackContext = &Dev;
    HOST_CHECK(BthBrbRegisterServer(&Dev, &Server) == STATUS_SUCCESS);
    HOST_CHECK(BthBrbRegisterServer(&Dev, &Other) == STATUS_SUCCESS);

    HOST_CHECK(Set(TRUE) == STATUS_PENDING && Creates == 1 && Indications == 1 && !Completed);
    HOST_CHECK(Set(TRUE) == STATUS_DEVICE_BUSY && Creates == 1 && Indications == 1);
    BthConnEvent(&Dev, Connected, sizeof(Connected));
    HOST_CHECK(Completed == 1 && Result == STATUS_SUCCESS && (Remote->Flags & BDIF_CONNECTED) && Reports == 1);
    HOST_CHECK(Set(TRUE) == STATUS_SUCCESS && Creates == 1 && Indications == 2 && Completed == 1);

    HOST_CHECK(Set(FALSE) == STATUS_SUCCESS && Disconnects == 1);
    BthConnEvent(&Dev, Dropped, sizeof(Dropped));
    HOST_CHECK(!(Remote->Flags & BDIF_CONNECTED) && Reports == 2);
    HOST_CHECK(Open() == STATUS_DEVICE_NOT_CONNECTED && !Channels && Creates == 1);

    HOST_CHECK(Set(TRUE) == STATUS_PENDING && Creates == 2);
    HOST_CHECK(Open() == STATUS_UNSUCCESSFUL && Channels == 1);
    BthConnEvent(&Dev, PageTimeout, sizeof(PageTimeout));
    HOST_CHECK(Completed == 2 && Result == STATUS_IO_TIMEOUT && !Remote->ConnectRequest);

    FailCreate = TRUE;
    HOST_CHECK(!NT_SUCCESS(Set(TRUE)) && Completed == 2 && !Remote->ConnectRequest);
    FailCreate = FALSE;
    HOST_CHECK(Set(TRUE) == STATUS_PENDING);
    BthConnCommandFailed(&Dev, HCI_CREATE_CONNECTION);
    HOST_CHECK(Completed == 3 && Result == STATUS_UNSUCCESSFUL);
    HOST_CHECK(Set(TRUE) == STATUS_PENDING);
    Cancelled = TRUE;
    BthConnTick(&Dev);
    HOST_CHECK(Completed == 4 && Result == STATUS_CANCELLED && !Remote->ConnectRequest);
    BthBrbCleanup(&Dev);
    BthRadioFreeRemotes(&Dev);
    HOST_CHECK(Completed == 4);
}

static VOID ClassicRaces(VOID)
{
    Begin(CLASSIC, BDIF_PAIRED);
    HOST_CHECK(Set(TRUE) == STATUS_PENDING);
    HOST_CHECK(Set(FALSE) == STATUS_SUCCESS && Completed == 1 && Result == STATUS_CANCELLED && !Disconnects);
    BthConnEvent(&Dev, Connected, sizeof(Connected));
    HOST_CHECK(Disconnects == 1 && Completed == 1);
    BthConnEvent(&Dev, Dropped, sizeof(Dropped));
    HOST_CHECK(Open() == STATUS_DEVICE_NOT_CONNECTED);

    Dev.ScanEnable = HCI_SCAN_PAGE;
    BthConnEvent(&Dev, Incoming, sizeof(Incoming));
    BthConnEvent(&Dev, Connected, sizeof(Connected));
    HOST_CHECK(Disconnects == 1 && (Remote->Flags & BDIF_CONNECTED));
    HOST_CHECK(Open() == STATUS_UNSUCCESSFUL && Channels == 1);
    BthConnEvent(&Dev, Dropped, sizeof(Dropped));

    HOST_CHECK(Set(TRUE) == STATUS_PENDING);
    BthRadioFreeRemotes(&Dev);
    HOST_CHECK(Completed == 2 && Result == STATUS_CANCELLED);

    Begin(CLASSIC, 0);
    HOST_CHECK(Set(TRUE) == STATUS_NOT_FOUND && Set(FALSE) == STATUS_NOT_FOUND && !Creates && !Disconnects);
    Input.Address++;
    HOST_CHECK(Set(TRUE) == STATUS_NOT_FOUND);
    BthRadioFreeRemotes(&Dev);
}

static VOID LowEnergy(VOID)
{
    Begin(LE, BDIF_LE | BDIF_LE_PAIRED);
    Remote->HasLeKey = TRUE;
    BthLeTick(&Dev);
    HOST_CHECK(Accepts == 1 && LeCreates == 1 && Dev.LeInitiator == LE_INITIATOR_ACCEPT_LIST);
    BthLeEvent(&Dev, LeConnected, sizeof(LeConnected));
    HOST_CHECK(Remote->LeConnected && Reports == 1);

    HOST_CHECK(Set(FALSE) == STATUS_SUCCESS && Disconnects == 1);
    BthLeLinkEvent(&Dev, Dropped, sizeof(Dropped));
    HOST_CHECK(!Remote->LeConnected && Reports == 2);
    BthLeTick(&Dev);
    HOST_CHECK(Accepts == 1 && LeCreates == 1 && Dev.LeInitiator == LE_INITIATOR_IDLE);
    HOST_CHECK(BthLeConnect(&Dev, Remote) == STATUS_DEVICE_NOT_CONNECTED && LeCreates == 1);

    HOST_CHECK(Set(TRUE) == STATUS_PENDING && LeCreates == 2 && !Completed);
    BthLeEvent(&Dev, LeConnected, sizeof(LeConnected));
    HOST_CHECK(Completed == 1 && Result == STATUS_SUCCESS && Remote->LeConnected && Disconnects == 1);
    HOST_CHECK(Set(TRUE) == STATUS_SUCCESS && LeCreates == 2);
    BthLeLinkEvent(&Dev, Dropped, sizeof(Dropped));
    BthLeTick(&Dev);
    HOST_CHECK(Accepts == 2 && LeCreates == 3 && Dev.LeInitiator == LE_INITIATOR_ACCEPT_LIST);

    HOST_CHECK(Set(FALSE) == STATUS_SUCCESS && LeCancels == 1 && Disconnects == 1);
    BthLeEvent(&Dev, LeConnected, sizeof(LeConnected));
    HOST_CHECK(Disconnects == 2);
    BthLeLinkEvent(&Dev, Dropped, sizeof(Dropped));
    BthLeTick(&Dev);
    HOST_CHECK(LeCreates == 3);

    HOST_CHECK(Set(TRUE) == STATUS_PENDING && LeCreates == 4);
    HostSetInterruptTime((ULONGLONG)(LE_CONNECT_TIMEOUT_MS + 1) * 10000);
    BthLeTick(&Dev);
    HOST_CHECK(LeCancels == 2);
    BthLeEvent(&Dev, LeCancelled, sizeof(LeCancelled));
    HOST_CHECK(Completed == 2 && Result == STATUS_IO_TIMEOUT && !Remote->ConnectRequest);
    BthRadioFreeRemotes(&Dev);
}

int main(void)
{
    HostWdfSet(WdfDeviceWdmGetPhysicalDevice, Physical);
    HostWdfSet(WdfRequestRetrieveInputBuffer, GetInput);
    HostWdfSet(WdfRequestComplete, Complete);
    HostWdfSet(WdfRequestIsCanceled, IsCanceled);
    HostWdfSet(WdfIoQueueCreate, CreateQueue);
    HostWdfSet(WdfIoQueueRetrieveNextRequest, NextRequest);
    HostWdfSet(WdfObjectDelete, DeleteQueue);
    Classic();
    ClassicRaces();
    LowEnergy();
    return HOST_CHECK_DONE();
}
