/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     StorPort HwDeviceExtension alignment, PDO claim release on remove, and SRB_FUNCTION_FLUSH handling
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/storage/port/storport/pdo.c"
#include <hostrt.h>
#include <stddef.h>

static ULONG MiniportStartCount;
static UCHAR LastMiniportFunction;
static UCHAR MiniportReturnStatus = SRB_STATUS_INVALID_REQUEST;
static ULONG DumpPollCount;

static BOOLEAN
TestHwStartIo(
    _In_ PVOID DeviceExtension,
    _In_ PSCSI_REQUEST_BLOCK Srb)
{
    MiniportStartCount++;
    LastMiniportFunction = Srb->Function;
    Srb->SrbStatus = MiniportReturnStatus;
    return TRUE;
}

static BOOLEAN
TestHwBuildIo(
    _In_ PVOID DeviceExtension,
    _In_ PSCSI_REQUEST_BLOCK Srb)
{
    return TRUE;
}

static BOOLEAN
TestHwInterrupt(
    _In_ PVOID DeviceExtension)
{
    DumpPollCount++;
    return TRUE;
}

static VOID
TestCompleteNotify(
    _In_ PMINIPORT Miniport,
    _In_ PSCSI_REQUEST_BLOCK Srb)
{
}

static BOOLEAN
TestStartRequest(
    _In_ PFDO_DEVICE_EXTENSION Fdo,
    _In_ PIRP Irp,
    _In_ BOOLEAN Bypass)
{
    return TRUE;
}

VOID PortFdoEndRequest(_In_ PFDO_DEVICE_EXTENSION Fdo, _In_ PIRP Irp)
{
}

BOOLEAN PortFdoStartRequest(_In_ PFDO_DEVICE_EXTENSION Fdo, _In_ PIRP Irp, _In_ BOOLEAN PortRequest)
{
    return TestStartRequest(Fdo, Irp, PortRequest);
}

VOID PortFdoQueueActiveRequest(_In_ PFDO_DEVICE_EXTENSION Fdo, _In_ PSTOR_SRB_CONTEXT Context)
{
}

VOID PortFdoRemoveActiveRequest(_In_ PFDO_DEVICE_EXTENSION Fdo, _In_ PSTOR_SRB_CONTEXT Context)
{
}

BOOLEAN PortFdoClaimRequest(_In_ PSTOR_SRB_CONTEXT Context, _In_ BOOLEAN Timeout)
{
    return InterlockedCompareExchange(&Context->State, 1, 0) == 0;
}

VOID PortFdoScheduleRequestRestart(_In_ PFDO_DEVICE_EXTENSION Fdo)
{
}

VOID PortFdoTrackRequest(_In_ PFDO_DEVICE_EXTENSION Fdo, _In_ PSTOR_SRB_CONTEXT Context)
{
}

VOID PortFdoUntrackRequest(_In_ PFDO_DEVICE_EXTENSION Fdo, _In_ PSTOR_SRB_CONTEXT Context)
{
}

BOOLEAN MiniportBuildIo(_In_ PMINIPORT Miniport, _In_ PSCSI_REQUEST_BLOCK Srb)
{
    return TRUE;
}

BOOLEAN MiniportStartIo(_In_ PMINIPORT Miniport, _In_ PSCSI_REQUEST_BLOCK Srb)
{
    MiniportStartCount++;
    LastMiniportFunction = Srb->Function;
    Srb->SrbStatus = MiniportReturnStatus;
    return TRUE;
}

VOID PortFdoWaitForRequestDrain(_In_ PFDO_DEVICE_EXTENSION Fdo)
{
}

static VOID InitTestAdapter(
    _Out_ PFDO_DEVICE_EXTENSION Fdo,
    _Out_ PPDO_DEVICE_EXTENSION Pdo,
    _Out_ PDEVICE_OBJECT PdoDevice,
    _In_ BOOLEAN CachesData)
{
    static HW_INITIALIZATION_DATA InitData;
    static MINIPORT_DEVICE_EXTENSION MiniportExt;

    RtlZeroMemory(Fdo, sizeof(*Fdo));
    RtlZeroMemory(Pdo, sizeof(*Pdo));
    RtlZeroMemory(PdoDevice, sizeof(*PdoDevice));
    RtlZeroMemory(&InitData, sizeof(InitData));
    RtlZeroMemory(&MiniportExt, sizeof(MiniportExt));

    InitData.HwStartIo = TestHwStartIo;
    InitData.HwBuildIo = TestHwBuildIo;
    InitData.HwInterrupt = TestHwInterrupt;

    Fdo->ExtensionType = FdoExtension;
    Fdo->RequestPoolsReady = FALSE;
    InitializeListHead(&Fdo->ActiveRequests);
    InitializeListHead(&Fdo->HeldRequests);
    KeInitializeSpinLock(&Fdo->PdoListLock);
    KeInitializeSpinLock(&Fdo->RequestHoldLock);
    Fdo->Miniport.DeviceExtension = Fdo;
    Fdo->Miniport.InitData = &InitData;
    Fdo->Miniport.MiniportExtension = &MiniportExt;
    Fdo->Miniport.PortConfig.CachesData = CachesData;
    Fdo->Miniport.PortConfig.VirtualDevice = TRUE;
    Fdo->Miniport.PortConfig.MapBuffers = STOR_MAP_ALL_BUFFERS;
    MiniportExt.Miniport = &Fdo->Miniport;

    Pdo->ExtensionType = PdoExtension;
    Pdo->FdoExtension = Fdo;
    Pdo->Device = PdoDevice;
    Pdo->PnpState = dsStarted;
    PdoDevice->DeviceExtension = Pdo;

    MiniportStartCount = 0;
    LastMiniportFunction = 0xFF;
    DumpPollCount = 0;
    (void)TestCompleteNotify;
}

static NTSTATUS SendScsiFunction(
    _In_ PDEVICE_OBJECT PdoDevice,
    _In_ UCHAR Function,
    _Out_ PUCHAR OutSrbStatus)
{
    SCSI_REQUEST_BLOCK Srb;
    PIRP Irp = IoAllocateIrp(2, FALSE);
    PIO_STACK_LOCATION Sp;
    NTSTATUS Status;

    RtlZeroMemory(&Srb, sizeof(Srb));
    Srb.Length = sizeof(Srb);
    Srb.Function = Function;
    Srb.SrbStatus = SRB_STATUS_PENDING;

    IoSetNextIrpStackLocation(Irp);
    Sp = IoGetCurrentIrpStackLocation(Irp);
    Sp->MajorFunction = IRP_MJ_SCSI;
    Sp->Parameters.Scsi.Srb = &Srb;

    Status = PortPdoScsi(PdoDevice, Irp);
    *OutSrbStatus = Srb.SrbStatus;
    if (Status == STATUS_PENDING)
        PortFreeSrbContext(Irp);
    IoFreeIrp(Irp);
    return Status;
}

static NTSTATUS SendPnpMinor(_In_ PDEVICE_OBJECT PdoDevice, _In_ UCHAR Minor)
{
    PIRP Irp = IoAllocateIrp(2, FALSE);
    PIO_STACK_LOCATION Sp;
    NTSTATUS Status;

    IoSetNextIrpStackLocation(Irp);
    Sp = IoGetCurrentIrpStackLocation(Irp);
    Sp->MajorFunction = IRP_MJ_PNP;
    Sp->MinorFunction = Minor;

    Status = PortPdoPnp(PdoDevice, Irp);
    IoFreeIrp(Irp);
    return Status;
}

static VOID TestHwDeviceExtensionAlignment(VOID)
{
    HOST_CHECK_MSG((offsetof(MINIPORT_DEVICE_EXTENSION, HwDeviceExtension) % 16) == 0,
                   "HwDeviceExtension offset %lu is not 16-byte aligned",
                   (unsigned long)offsetof(MINIPORT_DEVICE_EXTENSION, HwDeviceExtension));
}

static VOID TestDeviceClaimReleasedOnRemove(VOID)
{
    FDO_DEVICE_EXTENSION Fdo;
    PDO_DEVICE_EXTENSION Pdo;
    DEVICE_OBJECT PdoDevice;
    UCHAR SrbStatus = 0;

    InitTestAdapter(&Fdo, &Pdo, &PdoDevice, FALSE);

    HOST_CHECK(SendScsiFunction(&PdoDevice, SRB_FUNCTION_CLAIM_DEVICE, &SrbStatus) == STATUS_SUCCESS);
    HOST_CHECK(SrbStatus == SRB_STATUS_SUCCESS);
    HOST_CHECK(Pdo.DeviceClaimed);

    HOST_CHECK(SendScsiFunction(&PdoDevice, SRB_FUNCTION_CLAIM_DEVICE, &SrbStatus) == STATUS_DEVICE_BUSY);
    HOST_CHECK(SrbStatus == SRB_STATUS_BUSY);

    HOST_CHECK(SendPnpMinor(&PdoDevice, IRP_MN_REMOVE_DEVICE) == STATUS_SUCCESS);
    HOST_CHECK_MSG(!Pdo.DeviceClaimed, "DeviceClaimed stayed TRUE after IRP_MN_REMOVE_DEVICE");

    HOST_CHECK(SendScsiFunction(&PdoDevice, SRB_FUNCTION_CLAIM_DEVICE, &SrbStatus) == STATUS_SUCCESS);
    HOST_CHECK(SrbStatus == SRB_STATUS_SUCCESS);
    HOST_CHECK(Pdo.DeviceClaimed);
}

static VOID TestFlushHandlingByCachesData(VOID)
{
    FDO_DEVICE_EXTENSION Fdo;
    PDO_DEVICE_EXTENSION Pdo;
    DEVICE_OBJECT PdoDevice;
    PORT_DUMP_CONTEXT DumpContext;
    UCHAR SrbStatus = 0;

    InitTestAdapter(&Fdo, &Pdo, &PdoDevice, FALSE);
    MiniportReturnStatus = SRB_STATUS_INVALID_REQUEST;

    HOST_CHECK_MSG(SendScsiFunction(&PdoDevice, SRB_FUNCTION_FLUSH, &SrbStatus) == STATUS_SUCCESS,
                   "CachesData=FALSE flush failed");
    HOST_CHECK(SrbStatus == SRB_STATUS_SUCCESS);
    HOST_CHECK_MSG(MiniportStartCount == 0,
                   "CachesData=FALSE forwarded SRB_FUNCTION_FLUSH to miniport");

    MiniportReturnStatus = SRB_STATUS_SUCCESS;
    HOST_CHECK(SendScsiFunction(&PdoDevice, SRB_FUNCTION_SHUTDOWN, &SrbStatus) == STATUS_PENDING);
    HOST_CHECK_MSG(MiniportStartCount == 1 && LastMiniportFunction == SRB_FUNCTION_SHUTDOWN,
                   "SRB_FUNCTION_SHUTDOWN was not forwarded");

    RtlZeroMemory(&DumpContext, sizeof(DumpContext));
    DumpContext.PdoExtension = &Pdo;
    MiniportStartCount = 0;
    HOST_CHECK_MSG(PortDumpFlush(&DumpContext) == STATUS_SUCCESS,
                   "PortDumpFlush failed when CachesData=FALSE");
    HOST_CHECK_MSG(MiniportStartCount == 0 && DumpPollCount == 0,
                   "PortDumpFlush touched miniport when CachesData=FALSE");

    InitTestAdapter(&Fdo, &Pdo, &PdoDevice, TRUE);
    MiniportReturnStatus = SRB_STATUS_SUCCESS;
    HOST_CHECK(SendScsiFunction(&PdoDevice, SRB_FUNCTION_FLUSH, &SrbStatus) == STATUS_PENDING);
    HOST_CHECK_MSG(MiniportStartCount == 1 && LastMiniportFunction == SRB_FUNCTION_FLUSH,
                   "CachesData=TRUE did not forward SRB_FUNCTION_FLUSH");
}

int main(void)
{
    TestHwDeviceExtensionAlignment();
    TestDeviceClaimReleasedOnRemove();
    TestFlushHandlingByCachesData();
    return HOST_CHECK_DONE();
}
