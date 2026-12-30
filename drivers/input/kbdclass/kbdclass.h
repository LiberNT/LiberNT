#ifndef _KBDCLASS_PCH_
#define _KBDCLASS_PCH_

#include <ntifs.h>
#include <ntddkbd.h>

#define MAX_PATH 260

#define MIN(a, b) ((a) < (b) ? (a) : (b))

#define CLASS_TAG 'CdbK'
#define DPFLTR_CLASS_NAME_ID DPFLTR_KBDCLASS_ID

#define CLASS_WAKE_IDLE       0
#define CLASS_WAKE_ARMED      1
#define CLASS_WAKE_CANCELLING 2
#define CLASS_WAKE_SENT       3 /* passed down, WakeIrp can be cancelled */
#define CLASS_WAKE_STOPPING   4 /* IoCancelIrp is called for it */
#define CLASS_WAKE_HELD       5 /* it ended meanwhile, whoever cancels completes it */

typedef enum
{
	dsStopped,
	dsStarted,
	dsPaused,
	dsRemoved,
	dsSurpriseRemoved
} PORT_DEVICE_STATE;

typedef struct _CLASS_DRIVER_EXTENSION
{
	UNICODE_STRING RegistryPath;

	/* Registry settings */
	ULONG ConnectMultiplePorts;
	ULONG DataQueueSize;
	UNICODE_STRING DeviceBaseName;

	PDEVICE_OBJECT MainClassDeviceObject;
} CLASS_DRIVER_EXTENSION, *PCLASS_DRIVER_EXTENSION;

typedef struct _COMMON_DEVICE_EXTENSION
{
	BOOLEAN IsClassDO;
} COMMON_DEVICE_EXTENSION, *PCOMMON_DEVICE_EXTENSION;

typedef struct _PORT_DEVICE_EXTENSION
{
	COMMON_DEVICE_EXTENSION Common;

	LIST_ENTRY ListEntry;
	PDEVICE_OBJECT DeviceObject;
	PORT_DEVICE_STATE PnpState;
	PDEVICE_OBJECT LowerDevice;
	PDEVICE_OBJECT ClassDO;
	BOOLEAN Connected;
	HANDLE FileHandle;
	UNICODE_STRING InterfaceName;
	PDEVICE_OBJECT Pdo;
	SYSTEM_POWER_STATE SystemWake;
	BOOLEAN WakeAllowed;
	volatile LONG WakeState;
	PIRP WakeIrp;
	KEVENT WakeDone;
} PORT_DEVICE_EXTENSION, *PPORT_DEVICE_EXTENSION;

typedef struct _CLASS_DEVICE_EXTENSION
{
	COMMON_DEVICE_EXTENSION Common;

	PCLASS_DRIVER_EXTENSION DriverExtension;

	LIST_ENTRY ListHead;
	KSPIN_LOCK ListSpinLock;
	KSPIN_LOCK SpinLock;
	LIST_ENTRY PendingReads;
	BOOLEAN ReadsStopped;
	SIZE_T InputCount;
	PKEYBOARD_INPUT_DATA PortData;
	LPCWSTR DeviceName;
} CLASS_DEVICE_EXTENSION, *PCLASS_DEVICE_EXTENSION;

/* misc.c */

DRIVER_DISPATCH ForwardIrpAndForget;

NTSTATUS
DuplicateUnicodeString(
	IN ULONG Flags,
	IN PCUNICODE_STRING SourceString,
	OUT PUNICODE_STRING DestinationString);

#endif /* _KBDCLASS_PCH_ */
