/*
 * PROJECT: ReactOS ACPI bus driver
 * FILE:    acpi/ospm/include/acpisys.h
 * PURPOSE: ACPI bus driver definitions
 */

extern LPWSTR ProcessorNameString;

NTSTATUS
AcpiProcessorIdsInitialize(VOID);

NTSTATUS
AcpiProcessorQueryId(
    _In_ BUS_QUERY_ID_TYPE IdType,
    _Out_ PWSTR *Ids);

typedef enum _DEVICE_PNP_STATE {

    NotStarted = 0,         // Not started yet
    Started,                // Device has received the START_DEVICE IRP
    StopPending,            // Device has received the QUERY_STOP IRP
    Stopped,                // Device has received the STOP_DEVICE IRP
    RemovalPending,         // Device has received the QUERY_REMOVE IRP
    UnKnown                 // Unknown state

} DEVICE_PNP_STATE;

//
// A common header for the device extensions of the PDOs and FDO
//

typedef struct _COMMON_DEVICE_DATA
{
    PDEVICE_OBJECT  Self;
    BOOLEAN         IsFDO;
    DEVICE_PNP_STATE DevicePnPState;
    DEVICE_PNP_STATE PreviousPnPState;
    SYSTEM_POWER_STATE  SystemPowerState;
    DEVICE_POWER_STATE  DevicePowerState;
} COMMON_DEVICE_DATA, *PCOMMON_DEVICE_DATA;

typedef struct _ACPI_NOTIFICATION_ENTRY
{
    LIST_ENTRY ListEntry;
    PDEVICE_NOTIFY_CALLBACK Callback;
    PVOID Context;
} ACPI_NOTIFICATION_ENTRY, *PACPI_NOTIFICATION_ENTRY;

#define ACPI_NOTIFY_TAG 'nIcA'

typedef struct _PDO_DEVICE_DATA
{
    COMMON_DEVICE_DATA Common;
    ACPI_HANDLE AcpiHandle;
    // A back pointer to the bus
    PDEVICE_OBJECT  ParentFdo;
    // An array of (zero terminated wide character strings).
    // The array itself also null terminated
    PWCHAR      HardwareIDs;
    BOOLEAN     DockDevice;
    // Link point to hold all the PDOs for a single bus together
    LIST_ENTRY  Link;
    ULONG       InterfaceRefCount;
    UNICODE_STRING InterfaceName;
    ULONG CachedBusNumber;
    BOOLEAN HasCachedBusNumber;
    BOOLEAN HasPciRootBusRange;
    BOOLEAN HasPciRootSegment;
    ULONG PciRootSegment;
    ULONG PciRootMinBus;
    ULONG PciRootMaxBus;
    /* Cached PCI root window information (from _CRS) */
#define ACPI_PCI_MAX_WINDOWS 8
    ULONG PciRootIoWindowCount;
    struct { ULONGLONG Start; ULONGLONG End; } PciRootIoWindows[ACPI_PCI_MAX_WINDOWS];
    BOOLEAN Reported;
    PDEVICE_OBJECT ParentPciRoot;
    LIST_ENTRY NotificationList;
    KSPIN_LOCK NotificationLock;
    ULONG NotificationRegistrationCount;
    BOOLEAN NotificationHandlersInstalled;
#define ACPI_GPIO_INT_MAX 64
    ULONG GpioIntCount;
    struct { ULONG ResourceIndex; ULONG PinIndex; ULONG Gsiv; } GpioInts[ACPI_GPIO_INT_MAX];
    BOOLEAN PciRootLogged;
    volatile LONG ThermalStamp;
    UCHAR ThermalCoolingPolicy;
    UCHAR ThermalPassiveLimit;
    UCHAR ThermalActiveLevel;
    BOOLEAN ThermalNotificationRegistered;
    LIST_ENTRY ThermalRequestList;
    FAST_MUTEX ThermalRequestMutex;
    IO_CSQ ThermalCsq;
    LIST_ENTRY ThermalPendingIrpList;
    KSPIN_LOCK ThermalPendingIrpLock;
    EX_RUNDOWN_REF ThermalWorkRundown;
    volatile LONG ThermalStopping;
    PVOID GpioRegion;
    PVOID GsbRegion;
    BOOLEAN GsbRegionClosed;
    PVOID GpioEvents;
    BOOLEAN Enumerated;
    BOOLEAN Missing;
    BOOLEAN ReportedMissing;

} PDO_DEVICE_DATA, *PPDO_DEVICE_DATA;

//
// The device extension of the bus itself.  From whence the PDO's are born.
//

typedef struct _FDO_DEVICE_DATA
{
    COMMON_DEVICE_DATA Common;
    PDEVICE_OBJECT  UnderlyingPDO;

    // The underlying bus PDO and the actual device object to which our
    // FDO is attached
    PDEVICE_OBJECT  NextLowerDriver;

    // List of PDOs created so far
    LIST_ENTRY      ListOfPDOs;

    // The PDOs currently enumerated.
    ULONG           NumPDOs;

    // A synchronization for access to the device extension.
    FAST_MUTEX      Mutex;

    // Device interface for PCI ACPI services
    // Registered when FDO starts, allows PCI driver to send IOCTLs
    UNICODE_STRING  PciInterfaceName;
    BOOLEAN         PciInterfaceRegistered;
    BOOLEAN         PciInterfaceEnabled;

    // Device interface for ACPI system table services
    UNICODE_STRING  SystemInterfaceName;
    BOOLEAN         SystemInterfaceRegistered;
    BOOLEAN         SystemInterfaceEnabled;

    PVOID           ControllerNotificationEntries[2];

    KMUTEX          GsbRegionLock;

} FDO_DEVICE_DATA, *PFDO_DEVICE_DATA;

#define FDO_FROM_PDO(pdoData) \
          ((PFDO_DEVICE_DATA) (pdoData)->ParentFdo->DeviceExtension)

#define INITIALIZE_PNP_STATE(_Data_)    \
        (_Data_).DevicePnPState =  NotStarted;\
        (_Data_).PreviousPnPState = NotStarted;

#define SET_NEW_PNP_STATE(_Data_, _state_) \
        (_Data_).PreviousPnPState =  (_Data_).DevicePnPState;\
        (_Data_).DevicePnPState = (_state_);

#define RESTORE_PREVIOUS_PNP_STATE(_Data_)   \
        (_Data_).DevicePnPState =   (_Data_).PreviousPnPState;\

/* acpienum.c */

NTSTATUS
ACPIEnumerateDevices(
  PFDO_DEVICE_DATA DeviceExtension);

struct acpi_device;

NTSTATUS
Bus_PlugInDevice(
    struct acpi_device *Device,
    PFDO_DEVICE_DATA FdoData);

BOOLEAN
Bus_ShouldPlugInDevice(
    _In_ struct acpi_device *Device);

/* devcheck.c */

VOID
AcpiSystemNotify(
    _In_ ACPI_HANDLE Handle,
    _In_ UINT32 Type,
    _In_opt_ PVOID Context);

VOID
AcpiDeviceCheckInitialize(
    _In_ PFDO_DEVICE_DATA FdoData);

VOID
AcpiDeviceCheckStart(VOID);

extern ACPI_HANDLE const AcpiDepartedHandle;

NTSTATUS
NTAPI
Bus_PDO_EvalMethod(
    _In_ PPDO_DEVICE_DATA DeviceData,
    _Inout_ PIRP Irp);

NTSTATUS
NTAPI
Bus_PDO_EvalMethodEx(
    _In_ PPDO_DEVICE_DATA DeviceData,
    _Inout_ PIRP Irp);

NTSTATUS
NTAPI
Bus_PDO_EnumChildren(
    _In_ PPDO_DEVICE_DATA DeviceData,
    _Inout_ PIRP Irp);

NTSTATUS
NTAPI
AcpiEvalMethodForPciDeviceIoctl(
    _In_ PFDO_DEVICE_DATA FdoData,
    _Inout_ PIRP Irp);

NTSTATUS
NTAPI
AcpiEnumChildrenForPciDeviceIoctl(
    _In_ PFDO_DEVICE_DATA FdoData,
    _Inout_ PIRP Irp);

NTSTATUS
NTAPI
AcpiEvalMethodForPciChildIoctl(
    _In_ PFDO_DEVICE_DATA FdoData,
    _Inout_ PIRP Irp);

NTSTATUS
NTAPI
AcpiEvalMethodForDisplayChildIoctl(
    _In_ PPDO_DEVICE_DATA PdoData,
    _Inout_ PIRP Irp);

NTSTATUS
NTAPI
AcpiSetPowerForPciDeviceIoctl(_In_ PFDO_DEVICE_DATA FdoData, _Inout_ PIRP Irp);

NTSTATUS
NTAPI
Bus_CreateClose (
    PDEVICE_OBJECT  DeviceObject,
    PIRP            Irp
    );

VOID
Bus_DriverUnload (
    PDRIVER_OBJECT DriverObject
    );

PCHAR
PnPMinorFunctionString (
    UCHAR MinorFunction
);

NTSTATUS
Bus_SendIrpSynchronously (
    PDEVICE_OBJECT DeviceObject,
    PIRP Irp
    );

NTSTATUS
NTAPI
Bus_PnP (
    PDEVICE_OBJECT   DeviceObject,
    PIRP             Irp
    );

NTSTATUS
NTAPI
Bus_CompletionRoutine(
     PDEVICE_OBJECT   DeviceObject,
     PIRP             Irp,
     PVOID            Context
    );

VOID
Bus_InitializePdo (
    PDEVICE_OBJECT      Pdo,
    PFDO_DEVICE_DATA    FdoData
    );


void
Bus_RemoveFdo (
     PFDO_DEVICE_DATA    FdoData
    );

NTSTATUS
Bus_DestroyPdo (
    PDEVICE_OBJECT      Device,
    PPDO_DEVICE_DATA    PdoData
    );

BOOLEAN
Bus_UnlinkMissingPdo(
    _In_ PPDO_DEVICE_DATA PdoData);

VOID
AcpiInterfaceResetNotifications(
    PPDO_DEVICE_DATA DeviceData
    );

NTSTATUS NTAPI AcpiInterfaceNotificationsRegister(PDEVICE_OBJECT Context, PDEVICE_NOTIFY_CALLBACK NotificationHandler, PVOID NotificationContext);
VOID NTAPI AcpiInterfaceNotificationsUnregister(PDEVICE_OBJECT Context, PDEVICE_NOTIFY_CALLBACK NotificationHandler);

BOOLEAN AcpiHardwareIdContains(PPDO_DEVICE_DATA DeviceData, PCWSTR HardwareId);

ULONG
AcpiFormatCompatibleId(
    _Out_writes_to_(Count, return) PWCHAR Buffer,
    _In_ ULONG Count,
    _In_ PCSTR Cid);

ULONG
AcpiFormatVendorHardwareIds(
    _Out_writes_to_(Count, return) PWCHAR Buffer,
    _In_ ULONG Count,
    _In_ PCSTR Hid,
    _In_opt_ PCSTR Sub,
    _In_ BOOLEAN HasRevision,
    _In_ ULONG Revision);

ULONG
AcpiFormatVendorCompatibleIds(
    _Out_writes_to_(Count, return) PWCHAR Buffer,
    _In_ ULONG Count,
    _In_ PCSTR Hid,
    _In_opt_ PCSTR Sub,
    _In_ BOOLEAN HasRevision,
    _In_ ULONG Revision);
ACPI_STATUS BuspGetCurrentResources(_In_ ACPI_HANDLE Handle, _Inout_ ACPI_BUFFER *Buffer);
ACPI_STATUS BuspGetPossibleResources(_In_ ACPI_HANDLE Handle, _Inout_ ACPI_BUFFER *Buffer);
ACPI_STATUS BuspSetCurrentResources(_In_ ACPI_HANDLE Handle, _In_ ACPI_BUFFER *Buffer);
ACPI_STATUS BuspGetIrqRoutingTable(_In_ ACPI_HANDLE Handle, _Inout_ ACPI_BUFFER *Buffer);
ACPI_STATUS BuspWalkResources(_In_ ACPI_HANDLE Handle, _In_ char *Name, _In_ ACPI_WALK_RESOURCE_CALLBACK Callback, _In_opt_ void *Context);
struct acpi_device;

VOID AcpiWakeInitialize(VOID);
VOID AcpiWakeProbeDevice(struct acpi_device *Device);
VOID AcpiWakeRemoveDevice(struct acpi_device *Device);
VOID AcpiWakeQueryCapabilities(struct acpi_device *Device, PDEVICE_CAPABILITIES Capabilities);
NTSTATUS AcpiWakeQueueIrp(PPDO_DEVICE_DATA PdoData, PIRP Irp);
VOID AcpiWakeSignal(ACPI_HANDLE Handle);
VOID AcpiPciSlotNotify(ACPI_HANDLE Handle, UINT32 Value);
VOID AcpiWakeCancelDevice(ACPI_HANDLE Handle);
VOID AcpiWakeCheckSources(VOID);
VOID AcpiWakePrepareSleep(SYSTEM_POWER_STATE SystemState);
VOID AcpiWakeFinishSleep(VOID);
NTSTATUS AcpiQueryWakeForPciDeviceIoctl(PIRP Irp);
NTSTATUS AcpiQueryD3ColdForPciDeviceIoctl(PIRP Irp);
NTSTATUS AcpiWaitWakeForPciDeviceIoctl(PIRP Irp);
VOID AcpiThermalInitialize(PPDO_DEVICE_DATA DeviceData);
NTSTATUS AcpiThermalStart(PPDO_DEVICE_DATA DeviceData);
VOID AcpiThermalStop(PPDO_DEVICE_DATA DeviceData);
NTSTATUS AcpiThermalSetPower(ACPI_HANDLE Handle, BOOLEAN Engaged);
NTSTATUS AcpiThermalDeviceControl(PPDO_DEVICE_DATA DeviceData, PIRP Irp);


NTSTATUS
Bus_FDO_PnP (
     PDEVICE_OBJECT       DeviceObject,
     PIRP                 Irp,
     PIO_STACK_LOCATION   IrpStack,
     PFDO_DEVICE_DATA     DeviceData
    );


NTSTATUS
Bus_StartFdo (
      PFDO_DEVICE_DATA            FdoData,
      PIRP   Irp );

BOOLEAN
BuspAreConnectionControllersReady(
    PPDO_DEVICE_DATA DeviceData);

BOOLEAN
BuspDeclaresRegionSpace(
    ACPI_HANDLE Device,
    UINT8 SpaceId);

VOID
Bus_InvalidateUnreportedRelations(
    PFDO_DEVICE_DATA FdoData);

PCHAR
DbgDeviceIDString(
    BUS_QUERY_ID_TYPE Type
    );

PCHAR
DbgDeviceRelationString(
     DEVICE_RELATION_TYPE Type
    );

extern BOOLEAN AcpiPmHalSleep;

VOID
AcpiPmRegisterWithHal(VOID);

NTSTATUS
Bus_FDO_Power (
    PFDO_DEVICE_DATA    FdoData,
    PIRP                Irp
    );

NTSTATUS
Bus_PDO_Power (
    PPDO_DEVICE_DATA    PdoData,
    PIRP                Irp
    );

NTSTATUS
NTAPI
Bus_Power (
     PDEVICE_OBJECT DeviceObject,
     PIRP Irp
    );

PCHAR
PowerMinorFunctionString (
    UCHAR MinorFunction
);

PCHAR
DbgSystemPowerString(
     SYSTEM_POWER_STATE Type
    );

PCHAR
DbgDevicePowerString(
     DEVICE_POWER_STATE Type
    );

NTSTATUS
Bus_PDO_PnP (
     PDEVICE_OBJECT       DeviceObject,
     PIRP                 Irp,
     PIO_STACK_LOCATION   IrpStack,
     PPDO_DEVICE_DATA     DeviceData
    );

NTSTATUS
Bus_PDO_QueryDeviceCaps(
     PPDO_DEVICE_DATA     DeviceData,
      PIRP   Irp );

NTSTATUS
Bus_PDO_QueryDeviceId(
     PPDO_DEVICE_DATA     DeviceData,
      PIRP   Irp );


NTSTATUS
Bus_PDO_QueryDeviceText(
     PPDO_DEVICE_DATA     DeviceData,
      PIRP   Irp );

NTSTATUS
Bus_PDO_QueryResources(
     PPDO_DEVICE_DATA     DeviceData,
      PIRP   Irp );

NTSTATUS
Bus_PDO_QueryResourceRequirements(
     PPDO_DEVICE_DATA     DeviceData,
      PIRP   Irp );

NTSTATUS
Bus_PDO_QueryDeviceRelations(
     PPDO_DEVICE_DATA     DeviceData,
      PIRP   Irp );

NTSTATUS
Bus_QueryChildRelations(
    _In_ PFDO_DEVICE_DATA FdoData,
    _In_opt_ PDEVICE_OBJECT ParentPciRoot,
    _Inout_ PIRP Irp);

BOOLEAN
BuspIsPciRootDevice(
    _In_ PPDO_DEVICE_DATA DeviceData);

NTSTATUS
Bus_PDO_QueryBusInformation(
     PPDO_DEVICE_DATA     DeviceData,
      PIRP   Irp );

NTSTATUS
Bus_GetDeviceCapabilities(
      PDEVICE_OBJECT          DeviceObject,
      PDEVICE_CAPABILITIES    DeviceCapabilities
    );

NTSTATUS
Bus_PDO_QueryInterface(
     PPDO_DEVICE_DATA     DeviceData,
      PIRP   Irp );

BOOLEAN
Bus_GetCrispinessLevel(
       PVOID Context,
      PUCHAR Level
    );
BOOLEAN
Bus_SetCrispinessLevel(
       PVOID Context,
      UCHAR Level
    );
BOOLEAN
Bus_IsSafetyLockEnabled(
     PVOID Context
    );
VOID
Bus_InterfaceReference (
    PVOID Context
   );
VOID
Bus_InterfaceDereference (
    PVOID Context
   );

NTSTATUS
NTAPI
AcpiGpioRegionConnect(
    _In_ PVOID InterfaceContext,
    _In_ PACPI_GPIO_REGION_ACCESS Access,
    _In_ PVOID AccessContext);

VOID
NTAPI
AcpiGpioRegionDisconnect(
    _In_ PVOID InterfaceContext);

NTSTATUS
NTAPI
AcpiOpRegionAcpiStatusToNtStatus(
    _In_ ACPI_STATUS Status);

BOOLEAN
BuspControllerHasInterface(
    _In_ PDEVICE_OBJECT ControllerPdo,
    _In_ const GUID *InterfaceGuid);

VOID
AcpiGsbRegionUpdate(
    _In_ PPDO_DEVICE_DATA DeviceData,
    _In_ BOOLEAN ControllerReady);

VOID
AcpiGsbRegionClose(
    _In_ PPDO_DEVICE_DATA DeviceData);

NTSTATUS
BuspAllocateSecondaryGsiv(
    _In_ PDEVICE_OBJECT Controller,
    _Out_ PULONG Gsiv);

NTSTATUS
BuspRegisterConnectionResource(
    _In_ PPDO_DEVICE_DATA DeviceData,
    _In_ ACPI_RESOURCE *Resource,
    _In_ ULONGLONG ConnectionId,
    _In_ UCHAR ConnectionClass,
    _In_ UCHAR ConnectionType);

VOID
AcpiGpioEventsConnect(
    _In_ PPDO_DEVICE_DATA DeviceData);

VOID
AcpiGpioEventsDisconnect(
    _In_ PPDO_DEVICE_DATA DeviceData);

VOID
AcpiGpioEventsFree(
    _In_ PPDO_DEVICE_DATA DeviceData);

/* EOF */
