/*
 * COPYRIGHT:       See COPYING in the top level directory
 * PROJECT:         ReactOS Keyboard class driver
 * FILE:            drivers/kbdclass/kbdclass.c
 * PURPOSE:         Keyboard class driver
 *
 * PROGRAMMERS:     Hervé Poussineau (hpoussin@reactos.org)
 */

#include "kbdclass.h"

#include <stdio.h>
#include <pseh/pseh2.h>
#include <kbdmou.h>
#include <debug.h>

static DRIVER_UNLOAD DriverUnload;
static DRIVER_DISPATCH ClassCreate;
static DRIVER_DISPATCH ClassClose;
static DRIVER_DISPATCH ClassCleanup;
static DRIVER_DISPATCH ClassRead;
static DRIVER_DISPATCH ClassDeviceControl;
static DRIVER_DISPATCH ClassPower;
static DRIVER_ADD_DEVICE ClassAddDevice;
static DRIVER_STARTIO ClassStartIo;
static DRIVER_CANCEL ClassCancelRoutine;
static SIZE_T
ClassCopyInput(
	IN PCLASS_DEVICE_EXTENSION DeviceExtension,
	IN PIRP Irp,
	IN SIZE_T Offset);
static VOID
ClassConsumeInput(
	IN PCLASS_DEVICE_EXTENSION DeviceExtension,
	IN SIZE_T Count);

static VOID NTAPI
DriverUnload(IN PDRIVER_OBJECT DriverObject)
{
	// nothing to do here yet
}

static PDEVICE_OBJECT
ClassDeviceFor(
	IN PDEVICE_OBJECT DeviceObject)
{
	PPORT_DEVICE_EXTENSION PortExtension;
	PCLASS_DEVICE_EXTENSION ClassExtension;

	if (((PCOMMON_DEVICE_EXTENSION)DeviceObject->DeviceExtension)->IsClassDO)
		return DeviceObject;
	PortExtension = DeviceObject->DeviceExtension;
	if (!PortExtension->ClassDO)
		return NULL;
	ClassExtension = PortExtension->ClassDO->DeviceExtension;
	return ClassExtension->DriverExtension->ConnectMultiplePorts ? NULL : PortExtension->ClassDO;
}

static VOID
ClassCompleteReads(
	IN PLIST_ENTRY Reads,
	IN PDEVICE_OBJECT ClassDevice,
	IN CCHAR Boost)
{
	while (!IsListEmpty(Reads))
	{
		PLIST_ENTRY Entry = RemoveHeadList(Reads);
		PIRP Irp = CONTAINING_RECORD(Entry, IRP, Tail.Overlay.ListEntry);

		ASSERT(Irp->Tail.Overlay.DriverContext[0] == ClassDevice);
		Irp->Tail.Overlay.DriverContext[0] = NULL;
		IoCompleteRequest(Irp, Boost);
		ObDereferenceObject(ClassDevice);
	}
}

static VOID
ClassCompletePendingRead(
	IN PDEVICE_OBJECT ClassDeviceObject,
	IN PFILE_OBJECT FileObject,
	IN NTSTATUS Status)
{
	PCLASS_DEVICE_EXTENSION ClassExtension = ClassDeviceObject->DeviceExtension;
	LIST_ENTRY CompleteList;
	PLIST_ENTRY Entry, Next;
	KIRQL OldIrql;

	InitializeListHead(&CompleteList);
	KeAcquireSpinLock(&ClassExtension->SpinLock, &OldIrql);
	if (!FileObject)
		ClassExtension->ReadsStopped = TRUE;
	for (Entry = ClassExtension->PendingReads.Flink;
	     Entry != &ClassExtension->PendingReads;
	     Entry = Next)
	{
		PIRP Irp = CONTAINING_RECORD(Entry, IRP, Tail.Overlay.ListEntry);

		Next = Entry->Flink;
		if ((!FileObject || IoGetCurrentIrpStackLocation(Irp)->FileObject == FileObject) &&
		    IoSetCancelRoutine(Irp, NULL))
		{
			RemoveEntryList(Entry);
			Irp->IoStatus.Status = Status;
			Irp->IoStatus.Information = 0;
			InsertTailList(&CompleteList, Entry);
		}
	}
	KeReleaseSpinLock(&ClassExtension->SpinLock, OldIrql);
	ClassCompleteReads(&CompleteList, ClassDeviceObject, IO_NO_INCREMENT);
}

static NTSTATUS NTAPI
ClassCreate(
	IN PDEVICE_OBJECT DeviceObject,
	IN PIRP Irp)
{
	TRACE_(CLASS_NAME, "IRP_MJ_CREATE\n");

	if (!((PCOMMON_DEVICE_EXTENSION)DeviceObject->DeviceExtension)->IsClassDO)
		return ForwardIrpAndForget(DeviceObject, Irp);

	/* FIXME: open all associated Port devices */
	Irp->IoStatus.Status = STATUS_SUCCESS;
	Irp->IoStatus.Information = 0;
	IoCompleteRequest(Irp, IO_NO_INCREMENT);
	return STATUS_SUCCESS;
}

static NTSTATUS NTAPI
ClassClose(
	IN PDEVICE_OBJECT DeviceObject,
	IN PIRP Irp)
{
	TRACE_(CLASS_NAME, "IRP_MJ_CLOSE\n");

	if (!((PCOMMON_DEVICE_EXTENSION)DeviceObject->DeviceExtension)->IsClassDO)
		return ForwardIrpAndForget(DeviceObject, Irp);

	/* FIXME: close all associated Port devices */
	Irp->IoStatus.Status = STATUS_SUCCESS;
	Irp->IoStatus.Information = 0;
	IoCompleteRequest(Irp, IO_NO_INCREMENT);
	return STATUS_SUCCESS;
}

static NTSTATUS NTAPI
ClassCleanup(
	IN PDEVICE_OBJECT DeviceObject,
	IN PIRP Irp)
{
	PDEVICE_OBJECT ClassDevice = ClassDeviceFor(DeviceObject);
	PFILE_OBJECT FileObject = IoGetCurrentIrpStackLocation(Irp)->FileObject;

	TRACE_(CLASS_NAME, "IRP_MJ_CLEANUP\n");

	if (ClassDevice && FileObject)
		ClassCompletePendingRead(ClassDevice, FileObject, STATUS_CANCELLED);
	if (!((PCOMMON_DEVICE_EXTENSION)DeviceObject->DeviceExtension)->IsClassDO)
		return ForwardIrpAndForget(DeviceObject, Irp);

	/* FIXME: cleanup all associated Port devices */
	Irp->IoStatus.Status = STATUS_SUCCESS;
	Irp->IoStatus.Information = 0;
	IoCompleteRequest(Irp, IO_NO_INCREMENT);
	return STATUS_SUCCESS;
}

static NTSTATUS NTAPI
ClassRead(
	IN PDEVICE_OBJECT DeviceObject,
	IN PIRP Irp)
{
	PDEVICE_OBJECT ClassDevice = ClassDeviceFor(DeviceObject);
	PCLASS_DEVICE_EXTENSION DeviceExtension;
	KIRQL OldIrql;
	NTSTATUS Status;
	CCHAR Boost = IO_NO_INCREMENT;

	TRACE_(CLASS_NAME, "IRP_MJ_READ\n");

	if (!ClassDevice)
		return ForwardIrpAndForget(DeviceObject, Irp);

	DeviceExtension = ClassDevice->DeviceExtension;
	ASSERT(DeviceExtension->Common.IsClassDO);

	if (IoGetCurrentIrpStackLocation(Irp)->Parameters.Read.Length < sizeof(KEYBOARD_INPUT_DATA))
	{
		Irp->IoStatus.Status = STATUS_BUFFER_TOO_SMALL;
		Irp->IoStatus.Information = 0;
		IoCompleteRequest(Irp, IO_NO_INCREMENT);

		return STATUS_BUFFER_TOO_SMALL;
	}

	KeAcquireSpinLock(&DeviceExtension->SpinLock, &OldIrql);
	if (DeviceExtension->ReadsStopped)
	{
		Status = STATUS_DEVICE_NOT_CONNECTED;
	}
	else if (DeviceExtension->InputCount)
	{
		ClassConsumeInput(DeviceExtension, ClassCopyInput(DeviceExtension, Irp, 0));
		Status = Irp->IoStatus.Status;
		Boost = IO_KEYBOARD_INCREMENT;
	}
	else
	{
		KIRQL CancelIrql;

		IoAcquireCancelSpinLock(&CancelIrql);
		if (Irp->Cancel)
		{
			Status = STATUS_CANCELLED;
		}
		else
		{
			ObReferenceObject(ClassDevice);
			Irp->Tail.Overlay.DriverContext[0] = ClassDevice;
			IoMarkIrpPending(Irp);
			InsertTailList(&DeviceExtension->PendingReads, &Irp->Tail.Overlay.ListEntry);
			IoSetCancelRoutine(Irp, ClassCancelRoutine);
			Status = STATUS_PENDING;
		}
		IoReleaseCancelSpinLock(CancelIrql);
	}
	KeReleaseSpinLock(&DeviceExtension->SpinLock, OldIrql);
	if (Status != STATUS_PENDING)
	{
		if (Boost == IO_NO_INCREMENT)
		{
			Irp->IoStatus.Status = Status;
			Irp->IoStatus.Information = 0;
		}
		IoCompleteRequest(Irp, Boost);
	}
	return Status;
}

static NTSTATUS NTAPI
ClassDeviceControl(
	IN PDEVICE_OBJECT DeviceObject,
	IN PIRP Irp)
{
	PDEVICE_OBJECT ClassDevice = ClassDeviceFor(DeviceObject);
	NTSTATUS Status = STATUS_NOT_SUPPORTED;

	TRACE_(CLASS_NAME, "IRP_MJ_DEVICE_CONTROL\n");

	if (!ClassDevice)
		return ForwardIrpAndForget(DeviceObject, Irp);

	if (ClassDevice != DeviceObject)
	{
		switch (IoGetCurrentIrpStackLocation(Irp)->Parameters.DeviceIoControl.IoControlCode)
		{
			case IOCTL_KEYBOARD_QUERY_ATTRIBUTES:
			case IOCTL_KEYBOARD_QUERY_INDICATOR_TRANSLATION:
			case IOCTL_KEYBOARD_QUERY_INDICATORS:
			case IOCTL_KEYBOARD_QUERY_TYPEMATIC:
			case IOCTL_KEYBOARD_SET_INDICATORS:
			case IOCTL_KEYBOARD_SET_TYPEMATIC:
				break;
			default:
				return ForwardIrpAndForget(DeviceObject, Irp);
		}
	}

	//DeviceExtension = (PCLASS_DEVICE_EXTENSION)DeviceObject->DeviceExtension;

	switch (IoGetCurrentIrpStackLocation(Irp)->Parameters.DeviceIoControl.IoControlCode)
	{
		case IOCTL_KEYBOARD_QUERY_ATTRIBUTES:
		case IOCTL_KEYBOARD_QUERY_INDICATOR_TRANSLATION:
		case IOCTL_KEYBOARD_QUERY_INDICATORS:
		case IOCTL_KEYBOARD_QUERY_TYPEMATIC:
		{
			/* FIXME: We hope that all devices will return the same result.
			 * Ask only the first one */
			PLIST_ENTRY Head = &((PCLASS_DEVICE_EXTENSION)ClassDevice->DeviceExtension)->ListHead;
			if (Head->Flink != Head)
			{
				/* We have at least one device */
				PPORT_DEVICE_EXTENSION DevExt = CONTAINING_RECORD(Head->Flink, PORT_DEVICE_EXTENSION, ListEntry);
				IoGetCurrentIrpStackLocation(Irp)->MajorFunction = IRP_MJ_INTERNAL_DEVICE_CONTROL;
				IoSkipCurrentIrpStackLocation(Irp);
				return IoCallDriver(DevExt->DeviceObject, Irp);
			}
			break;
		}
		case IOCTL_KEYBOARD_SET_INDICATORS:
		case IOCTL_KEYBOARD_SET_TYPEMATIC: /* not in MSDN, would seem logical */
		{
			/* Send it to all associated Port devices */
			PLIST_ENTRY Head = &((PCLASS_DEVICE_EXTENSION)ClassDevice->DeviceExtension)->ListHead;
			PLIST_ENTRY Entry = Head->Flink;
			Status = STATUS_SUCCESS;
			while (Entry != Head)
			{
				PPORT_DEVICE_EXTENSION DevExt = CONTAINING_RECORD(Entry, PORT_DEVICE_EXTENSION, ListEntry);

				IoGetCurrentIrpStackLocation(Irp)->MajorFunction = IRP_MJ_INTERNAL_DEVICE_CONTROL;

				if (IoForwardIrpSynchronously(DevExt->LowerDevice, Irp))
				{
					if (!NT_SUCCESS(Irp->IoStatus.Status))
					{
						Status = Irp->IoStatus.Status;
					}
				}
				else
				{
					Status = STATUS_UNSUCCESSFUL;
				}
				
				Entry = Entry->Flink;
			}
			break;
		}
		default:
			WARN_(CLASS_NAME, "IRP_MJ_DEVICE_CONTROL / unknown I/O control code 0x%lx\n",
				IoGetCurrentIrpStackLocation(Irp)->Parameters.DeviceIoControl.IoControlCode);
			ASSERT(FALSE);
			break;
	}

	Irp->IoStatus.Status = Status;
	Irp->IoStatus.Information = 0;
	IoCompleteRequest(Irp, IO_NO_INCREMENT);

	return Status;
}

static VOID
ClassArmWaitWake(
	IN PPORT_DEVICE_EXTENSION DeviceExtension);

static BOOLEAN
ClassCancelWaitWake(
	IN PPORT_DEVICE_EXTENSION DeviceExtension);

static IO_COMPLETION_ROUTINE ClassWaitWakeEnded;

static NTSTATUS NTAPI
ClassWaitWakeEnded(
	IN PDEVICE_OBJECT DeviceObject,
	IN PIRP Irp,
	IN PVOID Context)
{
	PPORT_DEVICE_EXTENSION DeviceExtension = Context;

	UNREFERENCED_PARAMETER(DeviceObject);
	UNREFERENCED_PARAMETER(Irp);

	/* A cancelled request that ends now is kept until IoCancelIrp has returned */
	if (InterlockedCompareExchange(&DeviceExtension->WakeState, CLASS_WAKE_ARMED, CLASS_WAKE_SENT) == CLASS_WAKE_STOPPING &&
		InterlockedCompareExchange(&DeviceExtension->WakeState, CLASS_WAKE_HELD, CLASS_WAKE_STOPPING) == CLASS_WAKE_STOPPING)
	{
		return STATUS_MORE_PROCESSING_REQUIRED;
	}

	return STATUS_CONTINUE_COMPLETION;
}

static NTSTATUS
ClassPassWaitWake(
	IN PPORT_DEVICE_EXTENSION DeviceExtension,
	IN PIRP Irp)
{
	LONG WakeState = CLASS_WAKE_IDLE;

	if (Irp == DeviceExtension->WakeIrp)
		WakeState = InterlockedCompareExchange(&DeviceExtension->WakeState, CLASS_WAKE_SENT, CLASS_WAKE_ARMED);

	if (WakeState == CLASS_WAKE_CANCELLING)
	{
		Irp->IoStatus.Status = STATUS_CANCELLED;
		IoCompleteRequest(Irp, IO_NO_INCREMENT);
		return STATUS_CANCELLED;
	}

	if (WakeState != CLASS_WAKE_ARMED)
	{
		IoSkipCurrentIrpStackLocation(Irp);
		return PoCallDriver(DeviceExtension->LowerDevice, Irp);
	}

	IoMarkIrpPending(Irp);
	IoCopyCurrentIrpStackLocationToNext(Irp);
	IoSetCompletionRoutine(Irp, ClassWaitWakeEnded, DeviceExtension, TRUE, TRUE, TRUE);
	PoCallDriver(DeviceExtension->LowerDevice, Irp);
	return STATUS_PENDING;
}

static IO_COMPLETION_ROUTINE ClassSystemPowerUpComplete;

static NTSTATUS NTAPI
ClassSystemPowerUpComplete(
	IN PDEVICE_OBJECT DeviceObject,
	IN PIRP Irp,
	IN PVOID Context)
{
	UNREFERENCED_PARAMETER(DeviceObject);

	if (Irp->PendingReturned)
		IoMarkIrpPending(Irp);

	if (NT_SUCCESS(Irp->IoStatus.Status))
		ClassArmWaitWake(Context);

	return STATUS_CONTINUE_COMPLETION;
}

static NTSTATUS NTAPI
ClassPower(
	IN PDEVICE_OBJECT DeviceObject,
	IN PIRP Irp)
{
	NTSTATUS Status;
	PPORT_DEVICE_EXTENSION DeviceExtension;
	PIO_STACK_LOCATION Stack;

	DeviceExtension = DeviceObject->DeviceExtension;
	if (!DeviceExtension->Common.IsClassDO)
	{
		Stack = IoGetCurrentIrpStackLocation(Irp);
		if (Stack->MinorFunction == IRP_MN_WAIT_WAKE)
			return ClassPassWaitWake(DeviceExtension, Irp);

		if (Stack->MinorFunction == IRP_MN_SET_POWER && Stack->Parameters.Power.Type == SystemPowerState)
		{
			if (Stack->Parameters.Power.State.SystemState == PowerSystemWorking)
			{
				PoStartNextPowerIrp(Irp);
				IoCopyCurrentIrpStackLocationToNext(Irp);
				IoSetCompletionRoutine(Irp, ClassSystemPowerUpComplete, DeviceExtension, TRUE, TRUE, TRUE);
				return PoCallDriver(DeviceExtension->LowerDevice, Irp);
			}

			if (Stack->Parameters.Power.State.SystemState > DeviceExtension->SystemWake)
				ClassCancelWaitWake(DeviceExtension);
		}

		/* Forward port DO IRPs to lower device */
		PoStartNextPowerIrp(Irp);
		IoSkipCurrentIrpStackLocation(Irp);
		return PoCallDriver(DeviceExtension->LowerDevice, Irp);
	}

	switch (IoGetCurrentIrpStackLocation(Irp)->MinorFunction)
	{
		case IRP_MN_SET_POWER:
		case IRP_MN_QUERY_POWER:
			Irp->IoStatus.Status = STATUS_SUCCESS;
			break;
	}
	Status = Irp->IoStatus.Status;
	PoStartNextPowerIrp(Irp);
	IoCompleteRequest(Irp, IO_NO_INCREMENT);
	return Status;
}

static NTSTATUS
ReadRegistryEntries(
	IN PUNICODE_STRING RegistryPath,
	IN PCLASS_DRIVER_EXTENSION DriverExtension)
{
	UNICODE_STRING ParametersRegistryKey;
	RTL_QUERY_REGISTRY_TABLE Parameters[4];
	NTSTATUS Status;

	ULONG DefaultConnectMultiplePorts = 0;
	ULONG DefaultDataQueueSize = 0x64;
	PCWSTR DefaultDeviceBaseName = L"KeyboardClass";

	ParametersRegistryKey.Length = 0;
	ParametersRegistryKey.MaximumLength = RegistryPath->Length + sizeof(L"\\Parameters") + sizeof(UNICODE_NULL);
	ParametersRegistryKey.Buffer = ExAllocatePoolWithTag(PagedPool, ParametersRegistryKey.MaximumLength, CLASS_TAG);
	if (!ParametersRegistryKey.Buffer)
	{
		WARN_(CLASS_NAME, "ExAllocatePoolWithTag() failed\n");
		return STATUS_NO_MEMORY;
	}
	RtlCopyUnicodeString(&ParametersRegistryKey, RegistryPath);
	RtlAppendUnicodeToString(&ParametersRegistryKey, L"\\Parameters");
	ParametersRegistryKey.Buffer[ParametersRegistryKey.Length / sizeof(WCHAR)] = UNICODE_NULL;

	RtlZeroMemory(Parameters, sizeof(Parameters));

	Parameters[0].Flags = RTL_QUERY_REGISTRY_DIRECT | RTL_QUERY_REGISTRY_TYPECHECK;
	Parameters[0].Name = L"ConnectMultiplePorts";
	Parameters[0].EntryContext = &DriverExtension->ConnectMultiplePorts;
	Parameters[0].DefaultType = (REG_DWORD << RTL_QUERY_REGISTRY_TYPECHECK_SHIFT) | REG_DWORD;
	Parameters[0].DefaultData = &DefaultConnectMultiplePorts;
	Parameters[0].DefaultLength = sizeof(ULONG);

	Parameters[1].Flags = RTL_QUERY_REGISTRY_DIRECT | RTL_QUERY_REGISTRY_TYPECHECK;
	Parameters[1].Name = L"KeyboardDataQueueSize";
	Parameters[1].EntryContext = &DriverExtension->DataQueueSize;
	Parameters[1].DefaultType = (REG_DWORD << RTL_QUERY_REGISTRY_TYPECHECK_SHIFT) | REG_DWORD;
	Parameters[1].DefaultData = &DefaultDataQueueSize;
	Parameters[1].DefaultLength = sizeof(ULONG);

	Parameters[2].Flags = RTL_QUERY_REGISTRY_DIRECT | RTL_QUERY_REGISTRY_TYPECHECK;
	Parameters[2].Name = L"KeyboardDeviceBaseName";
	Parameters[2].EntryContext = &DriverExtension->DeviceBaseName;
	Parameters[2].DefaultType = (REG_SZ << RTL_QUERY_REGISTRY_TYPECHECK_SHIFT) | REG_SZ;
	Parameters[2].DefaultData = (PVOID)DefaultDeviceBaseName;
	Parameters[2].DefaultLength = 0;

	Status = RtlQueryRegistryValues(
		RTL_REGISTRY_ABSOLUTE | RTL_REGISTRY_OPTIONAL,
		ParametersRegistryKey.Buffer,
		Parameters,
		NULL,
		NULL);

	if (NT_SUCCESS(Status))
	{
		/* Check values */
		if (DriverExtension->ConnectMultiplePorts != 0
			&& DriverExtension->ConnectMultiplePorts != 1)
		{
			DriverExtension->ConnectMultiplePorts = DefaultConnectMultiplePorts;
		}
		if (DriverExtension->DataQueueSize == 0)
		{
			DriverExtension->DataQueueSize = DefaultDataQueueSize;
		}
	}
	else if (Status == STATUS_OBJECT_NAME_NOT_FOUND || Status == STATUS_OBJECT_TYPE_MISMATCH)
	{
		/* Registry path doesn't exist. Set defaults */
		RtlFreeUnicodeString(&DriverExtension->DeviceBaseName);
		DriverExtension->ConnectMultiplePorts = DefaultConnectMultiplePorts;
		DriverExtension->DataQueueSize = DefaultDataQueueSize;
		if (RtlCreateUnicodeString(&DriverExtension->DeviceBaseName, DefaultDeviceBaseName))
			Status = STATUS_SUCCESS;
		else
			Status = STATUS_NO_MEMORY;
	}

	ExFreePoolWithTag(ParametersRegistryKey.Buffer, CLASS_TAG);
	return Status;
}

static NTSTATUS
CreateClassDeviceObject(
	IN PDRIVER_OBJECT DriverObject,
	OUT PDEVICE_OBJECT *ClassDO OPTIONAL)
{
	PCLASS_DRIVER_EXTENSION DriverExtension;
	ULONG DeviceId = 0;
	ULONG PrefixLength;
	UNICODE_STRING DeviceNameU;
	PWSTR DeviceIdW = NULL; /* Pointer into DeviceNameU.Buffer */
	PDEVICE_OBJECT Fdo;
	PCLASS_DEVICE_EXTENSION DeviceExtension;
	NTSTATUS Status;

	TRACE_(CLASS_NAME, "CreateClassDeviceObject(0x%p)\n", DriverObject);

	/* Create new device object */
	DriverExtension = IoGetDriverObjectExtension(DriverObject, DriverObject);
	DeviceNameU.Length = 0;
	DeviceNameU.MaximumLength =
		(USHORT)wcslen(L"\\Device\\") * sizeof(WCHAR) /* "\Device\" */
		+ DriverExtension->DeviceBaseName.Length /* "KeyboardClass" */
		+ 4 * sizeof(WCHAR)                      /* Id between 0 and 9999 */
		+ sizeof(UNICODE_NULL);                  /* Final NULL char */
	DeviceNameU.Buffer = ExAllocatePoolWithTag(PagedPool, DeviceNameU.MaximumLength, CLASS_TAG);
	if (!DeviceNameU.Buffer)
	{
		WARN_(CLASS_NAME, "ExAllocatePoolWithTag() failed\n");
		return STATUS_NO_MEMORY;
	}
	Status = RtlAppendUnicodeToString(&DeviceNameU, L"\\Device\\");
	if (!NT_SUCCESS(Status))
	{
		WARN_(CLASS_NAME, "RtlAppendUnicodeToString() failed with status 0x%08lx\n", Status);
		goto cleanup;
	}
	Status = RtlAppendUnicodeStringToString(&DeviceNameU, &DriverExtension->DeviceBaseName);
	if (!NT_SUCCESS(Status))
	{
		WARN_(CLASS_NAME, "RtlAppendUnicodeStringToString() failed with status 0x%08lx\n", Status);
		goto cleanup;
	}
	PrefixLength = DeviceNameU.MaximumLength - 4 * sizeof(WCHAR) - sizeof(UNICODE_NULL);
	DeviceIdW = &DeviceNameU.Buffer[PrefixLength / sizeof(WCHAR)];
	while (DeviceId < 9999)
	{
		DeviceNameU.Length = (USHORT)(PrefixLength + _swprintf(DeviceIdW, L"%lu", DeviceId) * sizeof(WCHAR));
		Status = IoCreateDevice(
			DriverObject,
			sizeof(CLASS_DEVICE_EXTENSION),
			&DeviceNameU,
			FILE_DEVICE_KEYBOARD,
			FILE_DEVICE_SECURE_OPEN,
			FALSE,
			&Fdo);
		if (NT_SUCCESS(Status))
			goto cleanup;
		else if (Status != STATUS_OBJECT_NAME_COLLISION)
		{
			WARN_(CLASS_NAME, "IoCreateDevice() failed with status 0x%08lx\n", Status);
			goto cleanup;
		}
		DeviceId++;
	}
	WARN_(CLASS_NAME, "Too many devices starting with '\\Device\\%wZ'\n", &DriverExtension->DeviceBaseName);
	Status = STATUS_TOO_MANY_NAMES;
cleanup:
	if (!NT_SUCCESS(Status))
	{
		ExFreePoolWithTag(DeviceNameU.Buffer, CLASS_TAG);
		return Status;
	}

	DeviceExtension = (PCLASS_DEVICE_EXTENSION)Fdo->DeviceExtension;
	RtlZeroMemory(DeviceExtension, sizeof(CLASS_DEVICE_EXTENSION));
	DeviceExtension->Common.IsClassDO = TRUE;
	DeviceExtension->DriverExtension = DriverExtension;
	InitializeListHead(&DeviceExtension->ListHead);
	InitializeListHead(&DeviceExtension->PendingReads);
	KeInitializeSpinLock(&DeviceExtension->ListSpinLock);
	KeInitializeSpinLock(&DeviceExtension->SpinLock);
	DeviceExtension->InputCount = 0;
	DeviceExtension->PortData = ExAllocatePoolWithTag(NonPagedPool, DeviceExtension->DriverExtension->DataQueueSize * sizeof(KEYBOARD_INPUT_DATA), CLASS_TAG);
	if (!DeviceExtension->PortData)
	{
		IoDeleteDevice(Fdo);
		ExFreePoolWithTag(DeviceNameU.Buffer, CLASS_TAG);
		return STATUS_NO_MEMORY;
	}
	DeviceExtension->DeviceName = DeviceNameU.Buffer;
	Fdo->Flags |= DO_POWER_PAGABLE;
	Fdo->Flags |= DO_BUFFERED_IO; /* FIXME: Why is it needed for 1st stage setup? */
	Fdo->Flags &= ~DO_DEVICE_INITIALIZING;

	/* Add entry entry to HKEY_LOCAL_MACHINE\HARDWARE\DEVICEMAP\[DeviceBaseName] */
	RtlWriteRegistryValue(
		RTL_REGISTRY_DEVICEMAP,
		DriverExtension->DeviceBaseName.Buffer,
		DeviceExtension->DeviceName,
		REG_SZ,
		DriverExtension->RegistryPath.Buffer,
		DriverExtension->RegistryPath.MaximumLength);

	if (ClassDO)
		*ClassDO = Fdo;

	return STATUS_SUCCESS;
}

static NTSTATUS
FillEntries(
	IN PIRP Irp,
	IN PKEYBOARD_INPUT_DATA DataStart,
	IN SIZE_T NumberOfEntries)
{
	PDEVICE_OBJECT TargetDevice = IoGetCurrentIrpStackLocation(Irp)->DeviceObject;
	NTSTATUS Status = STATUS_SUCCESS;

	if (TargetDevice->Flags & DO_BUFFERED_IO)
	{
		RtlCopyMemory(
			Irp->AssociatedIrp.SystemBuffer,
			DataStart,
			NumberOfEntries * sizeof(KEYBOARD_INPUT_DATA));
	}
	else if (TargetDevice->Flags & DO_DIRECT_IO)
	{
		PVOID DestAddress = MmGetSystemAddressForMdlSafe(Irp->MdlAddress, NormalPagePriority);
		if (DestAddress)
		{
			RtlCopyMemory(
				DestAddress,
				DataStart,
				NumberOfEntries * sizeof(KEYBOARD_INPUT_DATA));
		}
		else
			Status = STATUS_UNSUCCESSFUL;
	}
	else
	{
		_SEH2_TRY
		{
			RtlCopyMemory(
				Irp->UserBuffer,
				DataStart,
				NumberOfEntries * sizeof(KEYBOARD_INPUT_DATA));
		}
		_SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
		{
			Status = _SEH2_GetExceptionCode();
		}
		_SEH2_END;
	}

	return Status;
}

static BOOLEAN NTAPI
ClassCallback(
	IN PDEVICE_OBJECT ClassDeviceObject,
	IN OUT PKEYBOARD_INPUT_DATA DataStart,
	IN PKEYBOARD_INPUT_DATA DataEnd,
	IN OUT PULONG ConsumedCount)
{
	PCLASS_DEVICE_EXTENSION ClassDeviceExtension = ClassDeviceObject->DeviceExtension;
	KIRQL OldIrql;
	SIZE_T InputCount = DataEnd - DataStart;
	SIZE_T ReadSize;
	LIST_ENTRY CompleteList;

	TRACE_(CLASS_NAME, "ClassCallback()\n");

	ASSERT(ClassDeviceExtension->Common.IsClassDO);

	InitializeListHead(&CompleteList);
	KeAcquireSpinLock(&ClassDeviceExtension->SpinLock, &OldIrql);
	if (InputCount && !ClassDeviceExtension->ReadsStopped)
	{
		PLIST_ENTRY Entry, Next;
		SIZE_T Offset = 0;

		if (ClassDeviceExtension->InputCount + InputCount > ClassDeviceExtension->DriverExtension->DataQueueSize)
		{
			/*
			 * We're exceeding the buffer, and data will be thrown away...
			 * FIXME: What could we do, as we are at DISPATCH_LEVEL?
			 */
			ReadSize = ClassDeviceExtension->DriverExtension->DataQueueSize - ClassDeviceExtension->InputCount;
		}
		else
			ReadSize = InputCount;

		/*
		 * Move the input data from the port data queue to our class data
		 * queue.
		 */
		RtlCopyMemory(
			&ClassDeviceExtension->PortData[ClassDeviceExtension->InputCount],
			(PCHAR)DataStart,
			sizeof(KEYBOARD_INPUT_DATA) * ReadSize);

		/* Move the counter up */
		ClassDeviceExtension->InputCount += ReadSize;

		(*ConsumedCount) += (ULONG)ReadSize;

		for (Entry = ClassDeviceExtension->PendingReads.Flink;
		     Entry != &ClassDeviceExtension->PendingReads && Offset < ClassDeviceExtension->InputCount;
		     Entry = Next)
		{
			PIRP Irp = CONTAINING_RECORD(Entry, IRP, Tail.Overlay.ListEntry);

			Next = Entry->Flink;
			if (IoSetCancelRoutine(Irp, NULL))
			{
				RemoveEntryList(Entry);
				Offset += ClassCopyInput(ClassDeviceExtension, Irp, Offset);
				InsertTailList(&CompleteList, Entry);
			}
		}
		ClassConsumeInput(ClassDeviceExtension, Offset);
	}
	KeReleaseSpinLock(&ClassDeviceExtension->SpinLock, OldIrql);
	ClassCompleteReads(&CompleteList, ClassDeviceObject, IO_KEYBOARD_INCREMENT);

	TRACE_(CLASS_NAME, "Leaving ClassCallback()\n");
	return TRUE;
}

/* Send IOCTL_INTERNAL_*_CONNECT to port */
static NTSTATUS
ConnectPortDriver(
	IN PDEVICE_OBJECT PortDO,
	IN PDEVICE_OBJECT ClassDO)
{
	KEVENT Event;
	PIRP Irp;
	IO_STATUS_BLOCK IoStatus;
	CONNECT_DATA ConnectData;
	NTSTATUS Status;

	TRACE_(CLASS_NAME, "Connecting PortDO %p to ClassDO %p\n", PortDO, ClassDO);

	KeInitializeEvent(&Event, NotificationEvent, FALSE);

	ConnectData.ClassDeviceObject = ClassDO;
	ConnectData.ClassService      = ClassCallback;

	Irp = IoBuildDeviceIoControlRequest(
		IOCTL_INTERNAL_KEYBOARD_CONNECT,
		PortDO,
		&ConnectData, sizeof(CONNECT_DATA),
		NULL, 0,
		TRUE, &Event, &IoStatus);
	if (!Irp)
		return STATUS_INSUFFICIENT_RESOURCES;

	Status = IoCallDriver(PortDO, Irp);

	if (Status == STATUS_PENDING)
		KeWaitForSingleObject(&Event, Suspended, KernelMode, FALSE, NULL);
	else
		IoStatus.Status = Status;

	if (NT_SUCCESS(IoStatus.Status))
		((PPORT_DEVICE_EXTENSION)PortDO->DeviceExtension)->Connected = TRUE;
	else
		WARN_(CLASS_NAME, "The port refused the connection with status 0x%08lx\n", IoStatus.Status);
	ObReferenceObject(PortDO);
	ExInterlockedInsertTailList(
		&((PCLASS_DEVICE_EXTENSION)ClassDO->DeviceExtension)->ListHead,
		&((PPORT_DEVICE_EXTENSION)PortDO->DeviceExtension)->ListEntry,
		&((PCLASS_DEVICE_EXTENSION)ClassDO->DeviceExtension)->ListSpinLock);
	if (ClassDO->StackSize <= PortDO->StackSize)
		ClassDO->StackSize = PortDO->StackSize + 1;

	return STATUS_SUCCESS;
}

/* Send IOCTL_INTERNAL_*_DISCONNECT to port + destroy the Port DO */
static VOID
DestroyPortDriver(
	IN PDEVICE_OBJECT PortDO)
{
	PPORT_DEVICE_EXTENSION DeviceExtension;
	PCLASS_DEVICE_EXTENSION ClassDeviceExtension;
	PCLASS_DRIVER_EXTENSION DriverExtension;
	KEVENT Event;
	PIRP Irp;
	IO_STATUS_BLOCK IoStatus;
	KIRQL OldIrql;
	NTSTATUS Status;

	TRACE_(CLASS_NAME, "Destroying PortDO %p\n", PortDO);

	DeviceExtension = (PPORT_DEVICE_EXTENSION)PortDO->DeviceExtension;
	DriverExtension = IoGetDriverObjectExtension(PortDO->DriverObject, PortDO->DriverObject);

	if (DeviceExtension->Connected)
	{
		/* Send IOCTL_INTERNAL_*_DISCONNECT */
		KeInitializeEvent(&Event, NotificationEvent, FALSE);
		Irp = IoBuildDeviceIoControlRequest(
			IOCTL_INTERNAL_KEYBOARD_DISCONNECT,
			PortDO,
			NULL, 0,
			NULL, 0,
			TRUE, &Event, &IoStatus);
		if (Irp)
		{
			Status = IoCallDriver(PortDO, Irp);
			if (Status == STATUS_PENDING)
				KeWaitForSingleObject(&Event, Suspended, KernelMode, FALSE, NULL);
		}
	}

	if (DeviceExtension->ListEntry.Flink)
	{
		ClassDeviceExtension = DeviceExtension->ClassDO->DeviceExtension;

		/* Remove from ClassDeviceExtension->ListHead list */
		KeAcquireSpinLock(&ClassDeviceExtension->ListSpinLock, &OldIrql);
		RemoveEntryList(&DeviceExtension->ListEntry);
		KeReleaseSpinLock(&ClassDeviceExtension->ListSpinLock, OldIrql);

		ObDereferenceObject(PortDO);
	}

	if (DeviceExtension->LowerDevice)
		IoDetachDevice(DeviceExtension->LowerDevice);

	if (!DriverExtension->ConnectMultiplePorts && DeviceExtension->ClassDO)
	{
		ClassDeviceExtension = DeviceExtension->ClassDO->DeviceExtension;

		/* Remove entry from HKEY_LOCAL_MACHINE\HARDWARE\DEVICEMAP\[DeviceBaseName] */
		RtlDeleteRegistryValue(
			RTL_REGISTRY_DEVICEMAP,
			DriverExtension->DeviceBaseName.Buffer,
			ClassDeviceExtension->DeviceName);

		ClassCompletePendingRead(DeviceExtension->ClassDO, NULL, STATUS_DEVICE_NOT_CONNECTED);
		ExFreePoolWithTag(ClassDeviceExtension->PortData, CLASS_TAG);
		ExFreePoolWithTag((PVOID)ClassDeviceExtension->DeviceName, CLASS_TAG);
		IoDeleteDevice(DeviceExtension->ClassDO);
	}

	IoDeleteDevice(PortDO);
}

static NTSTATUS NTAPI
ClassAddDevice(
	IN PDRIVER_OBJECT DriverObject,
	IN PDEVICE_OBJECT Pdo)
{
	PCLASS_DRIVER_EXTENSION DriverExtension;
	PDEVICE_OBJECT Fdo = NULL;
	PPORT_DEVICE_EXTENSION DeviceExtension = NULL;
	NTSTATUS Status;

	TRACE_(CLASS_NAME, "ClassAddDevice called. Pdo = 0x%p\n", Pdo);

	DriverExtension = IoGetDriverObjectExtension(DriverObject, DriverObject);

	if (Pdo == NULL)
		/* We may get a NULL Pdo at the first call as we're a legacy driver. Ignore it */
		return STATUS_SUCCESS;

	/* Create new device object */
	Status = IoCreateDevice(
		DriverObject,
		sizeof(PORT_DEVICE_EXTENSION),
		NULL,
		Pdo->DeviceType,
		Pdo->Characteristics & FILE_DEVICE_SECURE_OPEN ? FILE_DEVICE_SECURE_OPEN : 0,
		FALSE,
		&Fdo);
	if (!NT_SUCCESS(Status))
	{
		WARN_(CLASS_NAME, "IoCreateDevice() failed with status 0x%08lx\n", Status);
		goto cleanup;
	}
	IoSetStartIoAttributes(Fdo, TRUE, TRUE);

	DeviceExtension = (PPORT_DEVICE_EXTENSION)Fdo->DeviceExtension;
	RtlZeroMemory(DeviceExtension, sizeof(PORT_DEVICE_EXTENSION));
	DeviceExtension->Common.IsClassDO = FALSE;
	DeviceExtension->DeviceObject = Fdo;
	DeviceExtension->PnpState = dsStopped;
	DeviceExtension->Pdo = Pdo;
	KeInitializeEvent(&DeviceExtension->WakeDone, NotificationEvent, FALSE);
	Status = IoAttachDeviceToDeviceStackSafe(Fdo, Pdo, &DeviceExtension->LowerDevice);
	if (!NT_SUCCESS(Status))
	{
		WARN_(CLASS_NAME, "IoAttachDeviceToDeviceStackSafe() failed with status 0x%08lx\n", Status);
		goto cleanup;
	}
	if (DeviceExtension->LowerDevice->Flags & DO_POWER_PAGABLE)
		Fdo->Flags |= DO_POWER_PAGABLE;
	if (DeviceExtension->LowerDevice->Flags & DO_BUFFERED_IO)
		Fdo->Flags |= DO_BUFFERED_IO;
	if (DeviceExtension->LowerDevice->Flags & DO_DIRECT_IO)
		Fdo->Flags |= DO_DIRECT_IO;

	if (DriverExtension->ConnectMultiplePorts)
		DeviceExtension->ClassDO = DriverExtension->MainClassDeviceObject;
	else
	{
		Fdo->Flags |= DO_BUFFERED_IO;
		Fdo->Flags &= ~DO_DIRECT_IO;
		/* We need a new class device object for this Fdo */
		Status = CreateClassDeviceObject(
			DriverObject,
			&DeviceExtension->ClassDO);
		if (!NT_SUCCESS(Status))
		{
			WARN_(CLASS_NAME, "CreateClassDeviceObject() failed with status 0x%08lx\n", Status);
			goto cleanup;
		}
	}
	Status = ConnectPortDriver(Fdo, DeviceExtension->ClassDO);
	if (!NT_SUCCESS(Status))
	{
		WARN_(CLASS_NAME, "ConnectPortDriver() failed with status 0x%08lx\n", Status);
		goto cleanup;
	}
	Fdo->Flags &= ~DO_DEVICE_INITIALIZING;

	/* Register interface ; ignore the error (if any) as having
	 * a registered interface is not so important... */
	Status = IoRegisterDeviceInterface(
		Pdo,
		&GUID_DEVINTERFACE_KEYBOARD,
		NULL,
		&DeviceExtension->InterfaceName);
	if (!NT_SUCCESS(Status))
		DeviceExtension->InterfaceName.Length = 0;

	return STATUS_SUCCESS;

cleanup:
	if (Fdo)
		DestroyPortDriver(Fdo);
	return Status;
}

static VOID NTAPI
ClassCancelRoutine(
	IN PDEVICE_OBJECT DeviceObject,
	IN PIRP Irp)
{
	PDEVICE_OBJECT ClassDevice = Irp->Tail.Overlay.DriverContext[0];
	PCLASS_DEVICE_EXTENSION ClassExtension = ClassDevice->DeviceExtension;
	KIRQL OldIrql;

	UNREFERENCED_PARAMETER(DeviceObject);
	ASSERT(ClassExtension->Common.IsClassDO);
	IoReleaseCancelSpinLock(Irp->CancelIrql);
	KeAcquireSpinLock(&ClassExtension->SpinLock, &OldIrql);
	RemoveEntryList(&Irp->Tail.Overlay.ListEntry);
	KeReleaseSpinLock(&ClassExtension->SpinLock, OldIrql);

	Irp->Tail.Overlay.DriverContext[0] = NULL;
	Irp->IoStatus.Status = STATUS_CANCELLED;
	Irp->IoStatus.Information = 0;
	IoCompleteRequest(Irp, IO_NO_INCREMENT);
	ObDereferenceObject(ClassDevice);
}

static SIZE_T
ClassCopyInput(
	IN PCLASS_DEVICE_EXTENSION DeviceExtension,
	IN PIRP Irp,
	IN SIZE_T Offset)
{
	SIZE_T Count;

	ASSERT(Offset < DeviceExtension->InputCount);
	Count = MIN(DeviceExtension->InputCount - Offset,
		    IoGetCurrentIrpStackLocation(Irp)->Parameters.Read.Length / sizeof(KEYBOARD_INPUT_DATA));
	ASSERT(Count != 0);
	Irp->IoStatus.Status = FillEntries(Irp, &DeviceExtension->PortData[Offset], Count);
	if (!NT_SUCCESS(Irp->IoStatus.Status))
		Count = 0;
	Irp->IoStatus.Information = Count * sizeof(KEYBOARD_INPUT_DATA);
	return Count;
}

static VOID
ClassConsumeInput(
	IN PCLASS_DEVICE_EXTENSION DeviceExtension,
	IN SIZE_T Count)
{
	ASSERT(Count <= DeviceExtension->InputCount);
	DeviceExtension->InputCount -= Count;
	if (Count && DeviceExtension->InputCount)
	{
		RtlMoveMemory(DeviceExtension->PortData,
			      &DeviceExtension->PortData[Count],
			      DeviceExtension->InputCount * sizeof(KEYBOARD_INPUT_DATA));
	}
}

static REQUEST_POWER_COMPLETE ClassWaitWakeComplete;

static VOID
ClassArmWaitWake(
	IN PPORT_DEVICE_EXTENSION DeviceExtension)
{
	POWER_STATE PowerState;
	IO_STATUS_BLOCK IoStatus;

	if (!DeviceExtension->WakeAllowed ||
		InterlockedCompareExchange(&DeviceExtension->WakeState, CLASS_WAKE_ARMED, CLASS_WAKE_IDLE) != CLASS_WAKE_IDLE)
	{
		return;
	}

	PowerState.SystemState = DeviceExtension->SystemWake;
	IoStatus.Information = 0;
	IoStatus.Status = PoRequestPowerIrp(DeviceExtension->Pdo,
										IRP_MN_WAIT_WAKE,
										PowerState,
										ClassWaitWakeComplete,
										DeviceExtension,
										&DeviceExtension->WakeIrp);

	/* Nobody else calls it for a request that was not sent */
	if (!NT_SUCCESS(IoStatus.Status))
		ClassWaitWakeComplete(DeviceExtension->Pdo, IRP_MN_WAIT_WAKE, PowerState, DeviceExtension, &IoStatus);
}

static VOID NTAPI
ClassWaitWakeComplete(
	IN PDEVICE_OBJECT DeviceObject,
	IN UCHAR MinorFunction,
	IN POWER_STATE PowerState,
	IN PVOID Context,
	IN PIO_STATUS_BLOCK IoStatus)
{
	PPORT_DEVICE_EXTENSION DeviceExtension = Context;

	UNREFERENCED_PARAMETER(DeviceObject);
	UNREFERENCED_PARAMETER(MinorFunction);
	UNREFERENCED_PARAMETER(PowerState);

	if (InterlockedExchange(&DeviceExtension->WakeState, CLASS_WAKE_IDLE) == CLASS_WAKE_CANCELLING)
	{
		KeSetEvent(&DeviceExtension->WakeDone, IO_NO_INCREMENT, FALSE);
		return;
	}

	if (NT_SUCCESS(IoStatus->Status))
		ClassArmWaitWake(DeviceExtension);
}

/* Returns TRUE if ClassWaitWakeComplete is going to set WakeDone */
static BOOLEAN
ClassCancelWaitWake(
	IN PPORT_DEVICE_EXTENSION DeviceExtension)
{
	LONG WakeState;

	do
	{
		/* The request is not here yet, and is turned back when it comes, or it has ended already */
		WakeState = InterlockedCompareExchange(&DeviceExtension->WakeState, CLASS_WAKE_CANCELLING, CLASS_WAKE_ARMED);
		if (WakeState != CLASS_WAKE_SENT)
			return WakeState != CLASS_WAKE_IDLE;
	} while (InterlockedCompareExchange(&DeviceExtension->WakeState, CLASS_WAKE_STOPPING, CLASS_WAKE_SENT) != CLASS_WAKE_SENT);

	IoCancelIrp(DeviceExtension->WakeIrp);
	if (InterlockedExchange(&DeviceExtension->WakeState, CLASS_WAKE_CANCELLING) == CLASS_WAKE_HELD)
		IoCompleteRequest(DeviceExtension->WakeIrp, IO_NO_INCREMENT);
	return TRUE;
}

static VOID
ClassDisarmWaitWake(
	IN PPORT_DEVICE_EXTENSION DeviceExtension)
{
	DeviceExtension->WakeAllowed = FALSE;
	KeClearEvent(&DeviceExtension->WakeDone);
	if (ClassCancelWaitWake(DeviceExtension))
		KeWaitForSingleObject(&DeviceExtension->WakeDone, Executive, KernelMode, FALSE, NULL);
}

static VOID
ClassStartWaitWake(
	IN PPORT_DEVICE_EXTENSION DeviceExtension)
{
	DEVICE_CAPABILITIES Capabilities;
	IO_STATUS_BLOCK Iosb;
	PIO_STACK_LOCATION Stack;
	KEVENT Event;
	HANDLE KeyHandle;
	UNICODE_STRING ValueName = RTL_CONSTANT_STRING(L"WaitWakeEnabled");
	UCHAR Buffer[FIELD_OFFSET(KEY_VALUE_PARTIAL_INFORMATION, Data) + sizeof(ULONG)];
	PKEY_VALUE_PARTIAL_INFORMATION Value = (PKEY_VALUE_PARTIAL_INFORMATION)Buffer;
	ULONG Length;
	NTSTATUS Status;
	PIRP Irp;

	RtlZeroMemory(&Capabilities, sizeof(Capabilities));
	Capabilities.Size = sizeof(Capabilities);
	Capabilities.Version = 1;
	Capabilities.Address = MAXULONG;
	Capabilities.UINumber = MAXULONG;

	KeInitializeEvent(&Event, NotificationEvent, FALSE);
	Irp = IoBuildSynchronousFsdRequest(IRP_MJ_PNP, DeviceExtension->LowerDevice, NULL, 0, NULL, &Event, &Iosb);
	if (Irp == NULL)
		return;

	Irp->IoStatus.Status = STATUS_NOT_SUPPORTED;
	Stack = IoGetNextIrpStackLocation(Irp);
	Stack->MinorFunction = IRP_MN_QUERY_CAPABILITIES;
	Stack->Parameters.DeviceCapabilities.Capabilities = &Capabilities;

	Status = IoCallDriver(DeviceExtension->LowerDevice, Irp);
	if (Status == STATUS_PENDING)
	{
		KeWaitForSingleObject(&Event, Executive, KernelMode, FALSE, NULL);
		Status = Iosb.Status;
	}

	if (!NT_SUCCESS(Status) ||
		Capabilities.SystemWake <= PowerSystemWorking ||
		Capabilities.DeviceWake == PowerDeviceUnspecified)
	{
		return;
	}

	Status = IoOpenDeviceRegistryKey(DeviceExtension->Pdo, PLUGPLAY_REGKEY_DEVICE, KEY_READ, &KeyHandle);
	if (NT_SUCCESS(Status))
	{
		Status = ZwQueryValueKey(KeyHandle, &ValueName, KeyValuePartialInformation, Value, sizeof(Buffer), &Length);
		ZwClose(KeyHandle);
		if (NT_SUCCESS(Status) && Value->Type == REG_DWORD && Value->DataLength == sizeof(ULONG) &&
			*(PULONG)Value->Data == 0)
		{
			return;
		}
	}

	DeviceExtension->SystemWake = Capabilities.SystemWake;
	DeviceExtension->WakeAllowed = TRUE;
	ClassArmWaitWake(DeviceExtension);
}

static NTSTATUS NTAPI
ClassPnp(
	IN PDEVICE_OBJECT DeviceObject,
	IN PIRP Irp)
{
	PPORT_DEVICE_EXTENSION DeviceExtension = DeviceObject->DeviceExtension;
	PIO_STACK_LOCATION IrpSp = IoGetCurrentIrpStackLocation(Irp);
	OBJECT_ATTRIBUTES ObjectAttributes;
	IO_STATUS_BLOCK Iosb;
	NTSTATUS Status;

	switch (IrpSp->MinorFunction)
	{
		case IRP_MN_START_DEVICE:
			if (IoForwardIrpSynchronously(DeviceExtension->LowerDevice, Irp))
			{
				Status = Irp->IoStatus.Status;
			}
			else
			{
				Status = STATUS_UNSUCCESSFUL;
			}

			if (DeviceExtension->InterfaceName.Length != 0)
				if (!NT_SUCCESS(IoSetDeviceInterfaceState(&DeviceExtension->InterfaceName, TRUE)))
				    DPRINT1("IoSetDeviceInterfaceState(%wZ) failed\n", &DeviceExtension->InterfaceName);
			if (NT_SUCCESS(Status))
			{
				InitializeObjectAttributes(&ObjectAttributes,
										   &DeviceExtension->InterfaceName,
										   OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE,
										   NULL,
										   NULL);

				Status = ZwOpenFile(&DeviceExtension->FileHandle,
									FILE_READ_DATA,
									&ObjectAttributes,
									&Iosb,
									0,
									0);
				/* FIXME: creates fail until the start completes, so this open of the class's own interface cannot succeed here */
				if (!NT_SUCCESS(Status))
				{
					DeviceExtension->FileHandle = NULL;
					Status = STATUS_SUCCESS;
				}
			}
			else
				DeviceExtension->FileHandle = NULL;
			if (NT_SUCCESS(Status))
				ClassStartWaitWake(DeviceExtension);
			Irp->IoStatus.Status = Status;
			IoCompleteRequest(Irp, IO_NO_INCREMENT);
			return Status;

		case IRP_MN_SURPRISE_REMOVAL:
			if (DeviceExtension->InterfaceName.Length != 0)
				if (!NT_SUCCESS(IoSetDeviceInterfaceState(&DeviceExtension->InterfaceName, FALSE)))
					DPRINT1("IoSetDeviceInterfaceState(%wZ) failed\n", &DeviceExtension->InterfaceName);
			if (ClassDeviceFor(DeviceObject))
				ClassCompletePendingRead(DeviceExtension->ClassDO, NULL, STATUS_DEVICE_NOT_CONNECTED);
			ClassDisarmWaitWake(DeviceExtension);
			if (DeviceExtension->FileHandle)
			{
				ZwClose(DeviceExtension->FileHandle);
				DeviceExtension->FileHandle = NULL;
			}
			Status = STATUS_SUCCESS;
			break;

		case IRP_MN_STOP_DEVICE:
			ClassDisarmWaitWake(DeviceExtension);
			if (DeviceExtension->FileHandle)
			{
				ZwClose(DeviceExtension->FileHandle);
				DeviceExtension->FileHandle = NULL;
			}
			Status = STATUS_SUCCESS;
			break;

        case IRP_MN_REMOVE_DEVICE:
			ClassDisarmWaitWake(DeviceExtension);
			if (DeviceExtension->InterfaceName.Length != 0)
				if (!NT_SUCCESS(IoSetDeviceInterfaceState(&DeviceExtension->InterfaceName, FALSE)))
				    DPRINT1("IoSetDeviceInterfaceState(%wZ) failed\n", &DeviceExtension->InterfaceName);
            if (DeviceExtension->FileHandle)
			{
				ZwClose(DeviceExtension->FileHandle);
				DeviceExtension->FileHandle = NULL;
			}
            IoSkipCurrentIrpStackLocation(Irp);
		    Status = IoCallDriver(DeviceExtension->LowerDevice, Irp);
            DestroyPortDriver(DeviceObject);
			return Status;

		default:
			Status = Irp->IoStatus.Status;
			break;
	}

	Irp->IoStatus.Status = Status;
	if (NT_SUCCESS(Status) || Status == STATUS_NOT_SUPPORTED)
	{
		IoSkipCurrentIrpStackLocation(Irp);
		return IoCallDriver(DeviceExtension->LowerDevice, Irp);
	}
	else
	{
		IoCompleteRequest(Irp, IO_NO_INCREMENT);
		return Status;
	}
}

static VOID NTAPI
ClassStartIo(
	IN PDEVICE_OBJECT DeviceObject,
	IN PIRP Irp)
{
	(VOID)ClassRead(DeviceObject, Irp);
}

static VOID NTAPI
SearchForLegacyDrivers(
	IN PDRIVER_OBJECT DriverObject,
	IN PVOID Context, /* PCLASS_DRIVER_EXTENSION */
	IN ULONG Count)
{
	UNICODE_STRING DeviceMapKeyU = RTL_CONSTANT_STRING(L"\\REGISTRY\\MACHINE\\HARDWARE\\DEVICEMAP");
	PCLASS_DRIVER_EXTENSION DriverExtension;
	UNICODE_STRING PortBaseName = { 0, 0, NULL };
	PKEY_VALUE_BASIC_INFORMATION KeyValueInformation = NULL;
	OBJECT_ATTRIBUTES ObjectAttributes;
	HANDLE hDeviceMapKey = (HANDLE)-1;
	HANDLE hPortKey = (HANDLE)-1;
	ULONG Index = 0;
	ULONG Size, ResultLength;
	NTSTATUS Status;

	TRACE_(CLASS_NAME, "SearchForLegacyDrivers(%p %p %lu)\n",
		DriverObject, Context, Count);

	if (Count != 1)
		return;
	DriverExtension = (PCLASS_DRIVER_EXTENSION)Context;

	/* Create port base name, by replacing Class by Port at the end of the class base name */
	Status = DuplicateUnicodeString(
		RTL_DUPLICATE_UNICODE_STRING_NULL_TERMINATE,
		&DriverExtension->DeviceBaseName,
		&PortBaseName);
	if (!NT_SUCCESS(Status))
	{
		WARN_(CLASS_NAME, "DuplicateUnicodeString() failed with status 0x%08lx\n", Status);
		goto cleanup;
	}
	PortBaseName.Length -= (sizeof(L"Class") - sizeof(UNICODE_NULL));
	RtlAppendUnicodeToString(&PortBaseName, L"Port");

	/* Allocate memory */
	Size = sizeof(KEY_VALUE_BASIC_INFORMATION) + MAX_PATH;
	KeyValueInformation = ExAllocatePoolWithTag(PagedPool, Size, CLASS_TAG);
	if (!KeyValueInformation)
	{
		WARN_(CLASS_NAME, "ExAllocatePoolWithTag() failed\n");
		Status = STATUS_NO_MEMORY;
		goto cleanup;
	}

	/* Open HKEY_LOCAL_MACHINE\HARDWARE\DEVICEMAP */
	InitializeObjectAttributes(&ObjectAttributes, &DeviceMapKeyU, OBJ_KERNEL_HANDLE | OBJ_CASE_INSENSITIVE, NULL, NULL);
	Status = ZwOpenKey(&hDeviceMapKey, 0, &ObjectAttributes);
	if (Status == STATUS_OBJECT_NAME_NOT_FOUND)
	{
		INFO_(CLASS_NAME, "HKLM\\HARDWARE\\DEVICEMAP is non-existent\n");
		Status = STATUS_SUCCESS;
		goto cleanup;
	}
	else if (!NT_SUCCESS(Status))
	{
		WARN_(CLASS_NAME, "ZwOpenKey() failed with status 0x%08lx\n", Status);
		goto cleanup;
	}

	/* Open sub key */
	InitializeObjectAttributes(&ObjectAttributes, &PortBaseName, OBJ_KERNEL_HANDLE | OBJ_CASE_INSENSITIVE, hDeviceMapKey, NULL);
	Status = ZwOpenKey(&hPortKey, KEY_QUERY_VALUE, &ObjectAttributes);
	if (Status == STATUS_OBJECT_NAME_NOT_FOUND)
	{
		INFO_(CLASS_NAME, "HKLM\\HARDWARE\\DEVICEMAP\\%wZ is non-existent\n", &PortBaseName);
		Status = STATUS_SUCCESS;
		goto cleanup;
	}
	else if (!NT_SUCCESS(Status))
	{
		WARN_(CLASS_NAME, "ZwOpenKey() failed with status 0x%08lx\n", Status);
		goto cleanup;
	}

	/* Read each value name */
	while (ZwEnumerateValueKey(hPortKey, Index++, KeyValueBasicInformation, KeyValueInformation, Size, &ResultLength) == STATUS_SUCCESS)
	{
		UNICODE_STRING PortName;
		PDEVICE_OBJECT PortDeviceObject = NULL;
		PFILE_OBJECT FileObject = NULL;

		PortName.Length = PortName.MaximumLength = (USHORT)KeyValueInformation->NameLength;
		PortName.Buffer = KeyValueInformation->Name;

		/* Open the device object pointer */
		Status = IoGetDeviceObjectPointer(&PortName, FILE_READ_ATTRIBUTES, &FileObject, &PortDeviceObject);
		if (!NT_SUCCESS(Status))
		{
			WARN_(CLASS_NAME, "IoGetDeviceObjectPointer(%wZ) failed with status 0x%08lx\n", &PortName, Status);
			continue;
		}
		INFO_(CLASS_NAME, "Legacy driver found\n");

		Status = ClassAddDevice(DriverObject, PortDeviceObject);
		if (!NT_SUCCESS(Status))
		{
			/* FIXME: Log the error */
			WARN_(CLASS_NAME, "ClassAddDevice() failed with status 0x%08lx\n", Status);
		}

		ObDereferenceObject(FileObject);
	}

cleanup:
	if (KeyValueInformation != NULL)
		ExFreePoolWithTag(KeyValueInformation, CLASS_TAG);
	if (hDeviceMapKey != (HANDLE)-1)
		ZwClose(hDeviceMapKey);
	if (hPortKey != (HANDLE)-1)
		ZwClose(hPortKey);
}

/*
 * Standard DriverEntry method.
 */
NTSTATUS NTAPI
DriverEntry(
	IN PDRIVER_OBJECT DriverObject,
	IN PUNICODE_STRING RegistryPath)
{
	PCLASS_DRIVER_EXTENSION DriverExtension;
	NTSTATUS Status;

	Status = IoAllocateDriverObjectExtension(
		DriverObject,
		DriverObject,
		sizeof(CLASS_DRIVER_EXTENSION),
		(PVOID*)&DriverExtension);
	if (!NT_SUCCESS(Status))
	{
		WARN_(CLASS_NAME, "IoAllocateDriverObjectExtension() failed with status 0x%08lx\n", Status);
		return Status;
	}
	RtlZeroMemory(DriverExtension, sizeof(CLASS_DRIVER_EXTENSION));

	Status = DuplicateUnicodeString(
		RTL_DUPLICATE_UNICODE_STRING_NULL_TERMINATE,
		RegistryPath,
		&DriverExtension->RegistryPath);
	if (!NT_SUCCESS(Status))
	{
		WARN_(CLASS_NAME, "DuplicateUnicodeString() failed with status 0x%08lx\n", Status);
		return Status;
	}

	Status = ReadRegistryEntries(RegistryPath, DriverExtension);
	if (!NT_SUCCESS(Status))
	{
		WARN_(CLASS_NAME, "ReadRegistryEntries() failed with status 0x%08lx\n", Status);
		return Status;
	}

	if (DriverExtension->ConnectMultiplePorts == 1)
	{
		Status = CreateClassDeviceObject(
			DriverObject,
			&DriverExtension->MainClassDeviceObject);
		if (!NT_SUCCESS(Status))
		{
			WARN_(CLASS_NAME, "CreateClassDeviceObject() failed with status 0x%08lx\n", Status);
			return Status;
		}
	}

	DriverObject->DriverExtension->AddDevice = ClassAddDevice;
	DriverObject->DriverUnload = DriverUnload;

	DriverObject->MajorFunction[IRP_MJ_CREATE]         = ClassCreate;
	DriverObject->MajorFunction[IRP_MJ_CLOSE]          = ClassClose;
	DriverObject->MajorFunction[IRP_MJ_CLEANUP]        = ClassCleanup;
	DriverObject->MajorFunction[IRP_MJ_READ]           = ClassRead;
	DriverObject->MajorFunction[IRP_MJ_POWER]          = ClassPower;
	DriverObject->MajorFunction[IRP_MJ_PNP]            = ClassPnp;
	DriverObject->MajorFunction[IRP_MJ_DEVICE_CONTROL] = ClassDeviceControl;
	DriverObject->MajorFunction[IRP_MJ_INTERNAL_DEVICE_CONTROL] = ForwardIrpAndForget;
	DriverObject->DriverStartIo                        = ClassStartIo;

	/* We will detect the legacy devices later */
	IoRegisterDriverReinitialization(
		DriverObject,
		SearchForLegacyDrivers,
		DriverExtension);

	return STATUS_SUCCESS;
}
