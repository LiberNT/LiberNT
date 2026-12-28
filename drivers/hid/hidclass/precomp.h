#ifndef _HIDCLASS_PCH_
#define _HIDCLASS_PCH_

#define _HIDPI_NO_FUNCTION_MACROS_
#include <wdm.h>
#include <hidpddi.h>
#include <stdio.h>
#include <hidport.h>
#include <pseh/pseh2.h>

#define HIDCLASS_TAG 'CdiH'

DEFINE_GUID(GUID_DEVINTERFACE_WINEXINPUT, 0x6c53d5fd, 0x6480, 0x440f, 0xb6, 0x18, 0x47, 0x67, 0x50, 0xc5, 0xe1, 0xa6);

typedef struct
{
    PDRIVER_OBJECT DriverObject;
    ULONG DeviceExtensionSize;
    BOOLEAN DevicesArePolled;
    PDRIVER_DISPATCH MajorFunction[IRP_MJ_MAXIMUM_FUNCTION + 1];
    PDRIVER_ADD_DEVICE AddDevice;
    PDRIVER_UNLOAD DriverUnload;
    KSPIN_LOCK Lock;

} HIDCLASS_DRIVER_EXTENSION, *PHIDCLASS_DRIVER_EXTENSION;

typedef struct
{
    //
    // hid device extension
    //
    HID_DEVICE_EXTENSION HidDeviceExtension;

    //
    // if it is a pdo
    //
    BOOLEAN IsFDO;

    //
    // driver extension
    //
    PHIDCLASS_DRIVER_EXTENSION DriverExtension;

    //
    // device description
    //
    HIDP_DEVICE_DESC DeviceDescription;

    //
    // hid attributes
    //
    HID_DEVICE_ATTRIBUTES Attributes;

} HIDCLASS_COMMON_DEVICE_EXTENSION, *PHIDCLASS_COMMON_DEVICE_EXTENSION;

typedef struct
{
    //
    // parts shared by fdo and pdo
    //
    HIDCLASS_COMMON_DEVICE_EXTENSION Common;

    //
    // device capabilities
    //
    DEVICE_CAPABILITIES Capabilities;

    //
    // hid descriptor
    //
    HID_DESCRIPTOR HidDescriptor;

    //
    // report descriptor
    //
    PUCHAR ReportDescriptor;

    //
    // device relations
    //
    PDEVICE_RELATIONS DeviceRelations;

    KSPIN_LOCK ReadLock;
    LIST_ENTRY OpenFileList;
    PIRP ReadIrp;
    PUCHAR ReadBuffer;
    ULONG ReadBufferLength;
    ULONG WaitingReads;
    BOOLEAN ReadActive;
    BOOLEAN ReadStopped;
    BOOLEAN ReadSuspended; /* the system sleeps */
    BOOLEAN ReadRestart;   /* the read under way was sent before a sleep */
    KEVENT ReadIdleEvent;
    KDPC ReadDpc;
    KTIMER PollTimer;
    ULONG PollInterval;

    KSPIN_LOCK WakeLock;
    volatile LONG WakeState;
    PIRP WakeIrp;
    KEVENT WakeDone;

} HIDCLASS_FDO_EXTENSION, *PHIDCLASS_FDO_EXTENSION;

typedef struct
{
    //
    // parts shared by fdo and pdo
    //
    HIDCLASS_COMMON_DEVICE_EXTENSION Common;

    //
    // device capabilities
    //
    DEVICE_CAPABILITIES Capabilities;

    //
    // collection index
    //
    ULONG CollectionNumber;

    //
    // device interface
    //
    UNICODE_STRING DeviceInterface;

    BOOLEAN IsXInput;

    //
    // FDO device object
    //
    PDEVICE_OBJECT FDODeviceObject;

    //
    // fdo device extension
    //
    PHIDCLASS_FDO_EXTENSION FDODeviceExtension;

    PIRP WaitWakeIrp;

    BOOLEAN Removed;

    /* file opens of the collection, under the FDO ReadLock */
    ULONG OpenCount;
    ULONG ReaderCount;
    ULONG WriterCount;
    ULONG DenyReadCount;
    ULONG DenyWriteCount;
    ULONG ExclusiveCount;

} HIDCLASS_PDO_DEVICE_EXTENSION, *PHIDCLASS_PDO_DEVICE_EXTENSION;

#define HIDCLASS_WAKE_IDLE       0
#define HIDCLASS_WAKE_ARMED      1
#define HIDCLASS_WAKE_CANCELLING 2
#define HIDCLASS_WAKE_SENT       3 /* passed down, the IRP can be cancelled */
#define HIDCLASS_WAKE_STOPPING   4 /* IoCancelIrp is called for it */
#define HIDCLASS_WAKE_HELD       5 /* it ended meanwhile, whoever cancels completes it */

VOID
HidClassFDO_DisarmWake(
    IN PHIDCLASS_FDO_EXTENSION FDODeviceExtension);

VOID
HidClassPDO_CompleteWake(
    IN PHIDCLASS_PDO_DEVICE_EXTENSION PDODeviceExtension,
    IN NTSTATUS Status);

#define HIDCLASS_DEFAULT_POLL_INTERVAL 5
#define HIDCLASS_MAX_POLL_INTERVAL 10000

#define HIDCLASS_QUEUED_REPORTS 32
#define HIDCLASS_MIN_QUEUED_REPORTS 2
#define HIDCLASS_MAX_QUEUED_REPORTS 512

typedef struct __HIDCLASS_FILEOP_CONTEXT__
{
    //
    // device extension
    //
    PHIDCLASS_PDO_DEVICE_EXTENSION DeviceExtension;

    LIST_ENTRY FdoListEntry;

    //
    // read irp pending list
    //
    LIST_ENTRY PendingReads;

    PUCHAR ReportQueue;
    ULONG ReportSlotLength;
    ULONG ReportQueueHead;
    ULONG ReportQueueCount;
    ULONG ReportQueueCapacity;

    //
    // stop in progress indicator
    //
    BOOLEAN StopInProgress;

    BOOLEAN ReadAccess;
    BOOLEAN WriteAccess;
    USHORT ShareAccess;

} HIDCLASS_FILEOP_CONTEXT, *PHIDCLASS_FILEOP_CONTEXT;

/* fdo.c */
NTSTATUS
HidClassFDO_PnP(
    IN PDEVICE_OBJECT DeviceObject,
    IN PIRP Irp);

NTSTATUS
HidClassFDO_DispatchRequest(
    IN PDEVICE_OBJECT DeviceObject,
    IN PIRP Irp);

NTSTATUS
HidClassFDO_DispatchRequestSynchronous(
    IN PDEVICE_OBJECT DeviceObject,
    IN PIRP Irp);

VOID
HidClassFDO_InitializeRead(
    IN PDEVICE_OBJECT FDODeviceObject);

NTSTATUS
HidClassFDO_StartRead(
    IN PDEVICE_OBJECT FDODeviceObject);

VOID
HidClassFDO_StopRead(
    IN PDEVICE_OBJECT FDODeviceObject,
    IN BOOLEAN Wait);

VOID
HidClassPDO_SurpriseRemoval(
    IN PHIDCLASS_PDO_DEVICE_EXTENSION PDODeviceExtension);

VOID
HidClassFDO_KickRead(
    IN PDEVICE_OBJECT FDODeviceObject);

/* pdo.c */
NTSTATUS
HidClassPDO_CreatePDO(
    IN PDEVICE_OBJECT DeviceObject,
    OUT PDEVICE_RELATIONS *OutDeviceRelations);

NTSTATUS
HidClassPDO_PnP(
    IN PDEVICE_OBJECT DeviceObject,
    IN PIRP Irp);

PHIDP_COLLECTION_DESC
HidClassPDO_GetCollectionDescription(
    PHIDP_DEVICE_DESC DeviceDescription,
    ULONG CollectionNumber);

PHIDP_REPORT_IDS
HidClassPDO_GetReportDescription(
    PHIDP_DEVICE_DESC DeviceDescription,
    ULONG CollectionNumber);

#endif /* _HIDCLASS_PCH_ */
