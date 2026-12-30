/*
 * PROJECT:     ReactOS i8042 (ps/2 keyboard-mouse controller) driver
 * LICENSE:     GPL - See COPYING in the top level directory
 * FILE:        drivers/input/i8042prt/i8042prt.c
 * PURPOSE:     Driver entry function
 * PROGRAMMERS: Copyright Victor Kirhenshtein (sauros@iname.com)
                Copyright Jason Filby (jasonfilby@yahoo.com)
                Copyright Martijn Vernooij (o112w8r02@sneakemail.com)
                Copyright 2006-2007 Hervé Poussineau (hpoussin@reactos.org)
 */

/* INCLUDES ******************************************************************/

#include "i8042prt.h"

#include <debug.h>

/* FUNCTIONS *****************************************************************/

static DRIVER_STARTIO i8042StartIo;
_Dispatch_type_(IRP_MJ_DEVICE_CONTROL)
static DRIVER_DISPATCH i8042DeviceControl;
_Dispatch_type_(IRP_MJ_INTERNAL_DEVICE_CONTROL)
static DRIVER_DISPATCH i8042InternalDeviceControl;
_Dispatch_type_(IRP_MJ_SYSTEM_CONTROL)
static DRIVER_DISPATCH i8042SystemControl;
_Dispatch_type_(IRP_MJ_POWER)
static DRIVER_DISPATCH i8042Power;
DRIVER_INITIALIZE DriverEntry;

static KDEFERRED_ROUTINE i8042RetryDpcRoutine;

NTSTATUS NTAPI
i8042AddDevice(
	IN PDRIVER_OBJECT DriverObject,
	IN PDEVICE_OBJECT Pdo)
{
	PI8042_DRIVER_EXTENSION DriverExtension;
	PFDO_DEVICE_EXTENSION DeviceExtension = NULL;
	PDEVICE_OBJECT Fdo = NULL;
	ULONG DeviceExtensionSize;
	NTSTATUS Status;

	TRACE_(I8042PRT, "i8042AddDevice(%p %p)\n", DriverObject, Pdo);

	DriverExtension = (PI8042_DRIVER_EXTENSION)IoGetDriverObjectExtension(DriverObject, DriverObject);

	if (Pdo == NULL)
	{
		/* We're getting a NULL Pdo at the first call as
		 * we are a legacy driver. Ignore it */
		return STATUS_SUCCESS;
	}

	/* Create new device object. As we don't know if the device would be a keyboard
	 * or a mouse, we have to allocate the biggest device extension. */
	DeviceExtensionSize = MAX(sizeof(I8042_KEYBOARD_EXTENSION), sizeof(I8042_MOUSE_EXTENSION));
	Status = IoCreateDevice(
		DriverObject,
		DeviceExtensionSize,
		NULL,
		Pdo->DeviceType,
		FILE_DEVICE_SECURE_OPEN,
		TRUE,
		&Fdo);
	if (!NT_SUCCESS(Status))
	{
		WARN_(I8042PRT, "IoCreateDevice() failed with status 0x%08lx\n", Status);
		goto cleanup;
	}

	DeviceExtension = (PFDO_DEVICE_EXTENSION)Fdo->DeviceExtension;
	RtlZeroMemory(DeviceExtension, DeviceExtensionSize);
	KeInitializeSpinLock(&DeviceExtension->MouseTimerLock);
	DeviceExtension->Type = Unknown;
	DeviceExtension->Fdo = Fdo;
	DeviceExtension->Pdo = Pdo;
	DeviceExtension->PortDeviceExtension = &DriverExtension->Port;
	Status = IoAttachDeviceToDeviceStackSafe(Fdo, Pdo, &DeviceExtension->LowerDevice);
	if (!NT_SUCCESS(Status))
	{
		WARN_(I8042PRT, "IoAttachDeviceToDeviceStackSafe() failed with status 0x%08lx\n", Status);
		goto cleanup;
	}

	IoInitializeRemoveLock(&DeviceExtension->RemoveLock, I8042PRT_TAG, 0, 0);
	KeInitializeSemaphore(&DeviceExtension->ResumeSemaphore, 1, 1);
	KeInitializeSpinLock(&DeviceExtension->RetryLock);
	KeInitializeTimer(&DeviceExtension->RetryTimer);
	KeInitializeDpc(&DeviceExtension->RetryDpc, i8042RetryDpcRoutine, DeviceExtension);
	DeviceExtension->ResumeWorkItem = IoAllocateWorkItem(Fdo);
	DeviceExtension->RetryWorkItem = IoAllocateWorkItem(Fdo);
	DeviceExtension->SettingsIrp = IoAllocateIrp(Fdo->StackSize, FALSE);
	if (!DeviceExtension->ResumeWorkItem || !DeviceExtension->RetryWorkItem || !DeviceExtension->SettingsIrp)
	{
		WARN_(I8042PRT, "No memory to wake the device later\n");
		Status = STATUS_INSUFFICIENT_RESOURCES;
		goto cleanup;
	}

	ExInterlockedInsertTailList(
		&DriverExtension->DeviceListHead,
		&DeviceExtension->ListEntry,
		&DriverExtension->DeviceListLock);

	Fdo->Flags &= ~DO_DEVICE_INITIALIZING;
	return STATUS_SUCCESS;

cleanup:
	if (DeviceExtension && DeviceExtension->SettingsIrp)
		IoFreeIrp(DeviceExtension->SettingsIrp);
	if (DeviceExtension && DeviceExtension->RetryWorkItem)
		IoFreeWorkItem(DeviceExtension->RetryWorkItem);
	if (DeviceExtension && DeviceExtension->ResumeWorkItem)
		IoFreeWorkItem(DeviceExtension->ResumeWorkItem);
	if (DeviceExtension && DeviceExtension->LowerDevice)
		IoDetachDevice(DeviceExtension->LowerDevice);
	if (Fdo)
		IoDeleteDevice(Fdo);
	return Status;
}

VOID NTAPI
i8042SendHookWorkItem(
	IN PDEVICE_OBJECT DeviceObject,
	IN PVOID Context)
{
	PI8042_HOOK_WORKITEM WorkItemData;
	PFDO_DEVICE_EXTENSION FdoDeviceExtension;
	PPORT_DEVICE_EXTENSION PortDeviceExtension;
	PDEVICE_OBJECT TopOfStack = NULL;
	ULONG IoControlCode;
	PVOID InputBuffer;
	ULONG InputBufferLength;
	IO_STATUS_BLOCK IoStatus;
	KEVENT Event;
	PIRP NewIrp;
	NTSTATUS Status;

	TRACE_(I8042PRT, "i8042SendHookWorkItem(%p %p)\n", DeviceObject, Context);

	WorkItemData = (PI8042_HOOK_WORKITEM)Context;
	FdoDeviceExtension = (PFDO_DEVICE_EXTENSION)DeviceObject->DeviceExtension;
	PortDeviceExtension = FdoDeviceExtension->PortDeviceExtension;

	switch (FdoDeviceExtension->Type)
	{
		case Keyboard:
		{
			PI8042_KEYBOARD_EXTENSION DeviceExtension;
			DeviceExtension = (PI8042_KEYBOARD_EXTENSION)FdoDeviceExtension;
			IoControlCode = IOCTL_INTERNAL_I8042_HOOK_KEYBOARD;
			InputBuffer = &DeviceExtension->KeyboardHook;
			InputBufferLength = sizeof(INTERNAL_I8042_HOOK_KEYBOARD);
			break;
		}
		case Mouse:
		{
			PI8042_MOUSE_EXTENSION DeviceExtension;
			DeviceExtension = (PI8042_MOUSE_EXTENSION)FdoDeviceExtension;
			IoControlCode = IOCTL_INTERNAL_I8042_HOOK_MOUSE;
			InputBuffer = &DeviceExtension->MouseHook;
			InputBufferLength = sizeof(INTERNAL_I8042_HOOK_MOUSE);
			break;
		}
		default:
		{
			ERR_(I8042PRT, "Unknown FDO type %u\n", FdoDeviceExtension->Type);
			ASSERT(FALSE);
			WorkItemData->Irp->IoStatus.Status = STATUS_INTERNAL_ERROR;
			goto cleanup;
		}
	}

	KeInitializeEvent(&Event, NotificationEvent, FALSE);
	TopOfStack = IoGetAttachedDeviceReference(DeviceObject);

	NewIrp = IoBuildDeviceIoControlRequest(
		IoControlCode,
		TopOfStack,
		InputBuffer,
		InputBufferLength,
		NULL,
		0,
		TRUE,
		&Event,
		&IoStatus);

	if (!NewIrp)
	{
		WARN_(I8042PRT, "IoBuildDeviceIoControlRequest() failed\n");
		WorkItemData->Irp->IoStatus.Status = STATUS_INSUFFICIENT_RESOURCES;
		goto cleanup;
	}

	Status = IoCallDriver(TopOfStack, NewIrp);
	if (Status == STATUS_PENDING)
	{
		KeWaitForSingleObject(
			&Event,
			Executive,
			KernelMode,
			FALSE,
			NULL);
		Status = IoStatus.Status;
	}
	if (!NT_SUCCESS(Status))
	{
		WARN_(I8042PRT, "IoCallDriver() failed with status 0x%08lx\n", Status);
		goto cleanup;
	}

	if (FdoDeviceExtension->Type == Keyboard)
	{
		PI8042_KEYBOARD_EXTENSION DeviceExtension;

		DeviceExtension = (PI8042_KEYBOARD_EXTENSION)FdoDeviceExtension;
		/* Call the hooked initialization if it exists */
		if (DeviceExtension->KeyboardHook.InitializationRoutine)
		{
			BOOLEAN TurnTranslationOn;

			Status = I8042CoreKeyboardInitialization(
				DeviceExtension->KeyboardHook.InitializationRoutine,
				DeviceExtension->KeyboardHook.Context,
				PortDeviceExtension,
				i8042SynchReadPort,
				i8042SynchWritePortKbd,
				&TurnTranslationOn);
			if (!NT_SUCCESS(Status))
			{
				WARN_(I8042PRT, "KeyboardHook.InitializationRoutine() failed with status 0x%08lx\n", Status);
				WorkItemData->Irp->IoStatus.Status = Status;
				goto cleanup;
			}
			if (!TurnTranslationOn)
			{
				/* FIXME: a filter's request to turn keyboard translation off is not applied; translation stays on */
				WARN_(I8042PRT, "KeyboardHook.InitializationRoutine() asked for translation off\n");
			}
		}
	}

	WorkItemData->Irp->IoStatus.Status = STATUS_SUCCESS;

cleanup:
	if (TopOfStack != NULL)
		ObDereferenceObject(TopOfStack);
	WorkItemData->Irp->IoStatus.Information = 0;
	IoCompleteRequest(WorkItemData->Irp, IO_NO_INCREMENT);

	IoFreeWorkItem(WorkItemData->WorkItem);
	ExFreePoolWithTag(WorkItemData, I8042PRT_TAG);
}

static VOID NTAPI
i8042StartIo(
	IN PDEVICE_OBJECT DeviceObject,
	IN PIRP Irp)
{
	PFDO_DEVICE_EXTENSION DeviceExtension;

	DeviceExtension = (PFDO_DEVICE_EXTENSION)DeviceObject->DeviceExtension;
	switch (DeviceExtension->Type)
	{
		case Keyboard:
			i8042KbdStartIo(DeviceObject, Irp);
			break;
		default:
			ERR_(I8042PRT, "Unknown FDO type %u\n", DeviceExtension->Type);
			ASSERT(FALSE);
			break;
	}
}

/* Write the current byte of the packet. Returns FALSE in case
 * of problems.
 */
static BOOLEAN
i8042PacketWrite(
	IN PPORT_DEVICE_EXTENSION DeviceExtension)
{
	UCHAR Port = DeviceExtension->PacketPort;

	if (Port)
	{
		if (!i8042Write(DeviceExtension,
		                DeviceExtension->ControlPort,
		                Port))
		{
			/* something is really wrong! */
			WARN_(I8042PRT, "Failed to send packet byte!\n");
			return FALSE;
		}
	}

	return i8042Write(DeviceExtension,
	                  DeviceExtension->DataPort,
	                  DeviceExtension->Packet.Bytes[DeviceExtension->Packet.CurrentByte]);
}

BOOLEAN
i8042PacketIsr(
	IN PPORT_DEVICE_EXTENSION DeviceExtension,
	IN UCHAR Output,
	IN BOOLEAN MouseInput)
{
	if (DeviceExtension->Packet.State == Idle ||
	    ((DeviceExtension->PacketPort == CTRL_WRITE_MOUSE) != (MouseInput != FALSE)))
		return FALSE;
	if (Output != KBD_ACK && Output != KBD_RESEND && Output != KBD_NACK)
		return FALSE;
	if (!DeviceExtension->Packet.Bytes || !DeviceExtension->Packet.ByteCount ||
	    !DeviceExtension->Packet.CurrentByte ||
	    DeviceExtension->Packet.CurrentByte > DeviceExtension->Packet.ByteCount)
	{
		DeviceExtension->Packet.State = Idle;
		DeviceExtension->PacketComplete = TRUE;
		DeviceExtension->PacketResult = STATUS_UNEXPECTED_IO_ERROR;
		DeviceExtension->PacketResends = 0;
		return TRUE;
	}

	switch (Output)
	{
		case KBD_RESEND:
			DeviceExtension->PacketResends++;
			if (DeviceExtension->PacketResends > DeviceExtension->Settings.ResendIterations)
			{
				DeviceExtension->Packet.State = Idle;
				DeviceExtension->PacketComplete = TRUE;
				DeviceExtension->PacketResult = STATUS_IO_TIMEOUT;
				DeviceExtension->PacketResends = 0;
				return TRUE;
			}
			DeviceExtension->Packet.CurrentByte--;
			break;

		case KBD_NACK:
			DeviceExtension->Packet.State = Idle;
			DeviceExtension->PacketComplete = TRUE;
			DeviceExtension->PacketResult = STATUS_UNEXPECTED_IO_ERROR;
			DeviceExtension->PacketResends = 0;
			return TRUE;

		case KBD_ACK:
			DeviceExtension->PacketResends = 0;
			break;

		default:
			return FALSE;
	}

	if (DeviceExtension->Packet.CurrentByte >= DeviceExtension->Packet.ByteCount)
	{
		DeviceExtension->Packet.State = Idle;
		DeviceExtension->PacketComplete = TRUE;
		DeviceExtension->PacketResult = STATUS_SUCCESS;
		return TRUE;
	}

	if (!i8042PacketWrite(DeviceExtension))
	{
		DeviceExtension->Packet.State = Idle;
		DeviceExtension->PacketComplete = TRUE;
		DeviceExtension->PacketResult = STATUS_IO_TIMEOUT;
		return TRUE;
	}
	DeviceExtension->Packet.CurrentByte++;

	return TRUE;
}

NTSTATUS
i8042StartPacket(
	IN PPORT_DEVICE_EXTENSION DeviceExtension,
	IN PFDO_DEVICE_EXTENSION FdoDeviceExtension,
	IN PUCHAR Bytes,
	IN ULONG ByteCount,
	IN PIRP Irp)
{
	I8042_INTERRUPT_LOCK Lock;
	ULONG Initialized = (FdoDeviceExtension->Type == Mouse) ? MOUSE_INITIALIZED : KEYBOARD_INITIALIZED;
	LARGE_INTEGER Timeout;
	KIRQL TimerIrql;
	NTSTATUS Status;

	if (!Bytes || !ByteCount)
	{
		i8042FailPacket(FdoDeviceExtension->Fdo, Irp, STATUS_INVALID_PARAMETER);
		return STATUS_INVALID_PARAMETER;
	}

	KeAcquireSpinLock(&DeviceExtension->PacketTimerLock, &TimerIrql);
	if (!i8042AcquireInterrupt(DeviceExtension, &Lock))
	{
		Status = STATUS_DEVICE_NOT_READY;
		goto unlock_timer;
	}

	Status = I8042CorePacketStatus((ReadULongAcquire(&DeviceExtension->Flags) & Initialized) != 0, Lock.Interrupt);
	if (!NT_SUCCESS(Status))
		goto unlock_interrupt;
	if (DeviceExtension->Packet.State != Idle || DeviceExtension->CurrentIrp != NULL)
	{
		Status = STATUS_DEVICE_BUSY;
		goto unlock_interrupt;
	}

	switch (FdoDeviceExtension->Type)
	{
		case Keyboard: DeviceExtension->PacketPort = 0; break;
		case Mouse: DeviceExtension->PacketPort = CTRL_WRITE_MOUSE; break;
		default:
			ERR_(I8042PRT, "Unknown FDO type %u\n", FdoDeviceExtension->Type);
			ASSERT(FALSE);
			Status = STATUS_INTERNAL_ERROR;
			goto done;
	}

	DeviceExtension->Packet.Bytes = Bytes;
	DeviceExtension->Packet.CurrentByte = 0;
	DeviceExtension->Packet.ByteCount = ByteCount;
	DeviceExtension->Packet.State = SendingBytes;
	DeviceExtension->PacketResult = Status = STATUS_PENDING;
	DeviceExtension->CurrentIrp = Irp;
	DeviceExtension->CurrentIrpDevice = FdoDeviceExtension->Fdo;

	if (!i8042PacketWrite(DeviceExtension))
	{
		Status = STATUS_IO_TIMEOUT;
		DeviceExtension->Packet.State = Idle;
		DeviceExtension->PacketResult = STATUS_ABANDONED;
		goto done;
	}

	DeviceExtension->Packet.CurrentByte++;

done:
	if (Status != STATUS_PENDING && DeviceExtension->CurrentIrp == Irp)
	{
		DeviceExtension->CurrentIrp = NULL;
		DeviceExtension->CurrentIrpDevice = NULL;
	}
unlock_interrupt:
	i8042ReleaseInterrupt(DeviceExtension, &Lock);
	if (Status == STATUS_PENDING)
	{
		Timeout.QuadPart = -(LONGLONG)I8042_PACKET_TIMEOUT_MS * 10000;
		KeSetTimer(&DeviceExtension->PacketTimer, Timeout, &DeviceExtension->PacketTimeoutDpc);
	}
unlock_timer:
	KeReleaseSpinLock(&DeviceExtension->PacketTimerLock, TimerIrql);
	if (Status != STATUS_PENDING)
		i8042FailPacket(FdoDeviceExtension->Fdo, Irp, Status);
	return Status;
}

static NTSTATUS NTAPI
i8042DeviceControl(
	IN PDEVICE_OBJECT DeviceObject,
	IN PIRP Irp)
{
	PFDO_DEVICE_EXTENSION DeviceExtension;

	TRACE_(I8042PRT, "i8042DeviceControl(%p %p)\n", DeviceObject, Irp);
	DeviceExtension = (PFDO_DEVICE_EXTENSION)DeviceObject->DeviceExtension;

	switch (DeviceExtension->Type)
	{
		case Keyboard:
			return i8042KbdDeviceControl(DeviceObject, Irp);
		default:
			Irp->IoStatus.Status = STATUS_INVALID_DEVICE_REQUEST;
			IoCompleteRequest(Irp, IO_NO_INCREMENT);
			return STATUS_INVALID_DEVICE_REQUEST;
	}
}

static NTSTATUS NTAPI
i8042InternalDeviceControl(
	IN PDEVICE_OBJECT DeviceObject,
	IN PIRP Irp)
{
	PFDO_DEVICE_EXTENSION DeviceExtension;
	ULONG ControlCode;
	NTSTATUS Status;

	TRACE_(I8042PRT, "i8042InternalDeviceControl(%p %p)\n", DeviceObject, Irp);
	DeviceExtension = (PFDO_DEVICE_EXTENSION)DeviceObject->DeviceExtension;

	switch (DeviceExtension->Type)
	{
		case Unknown:
		{
			ControlCode = IoGetCurrentIrpStackLocation(Irp)->Parameters.DeviceIoControl.IoControlCode;
			switch (ControlCode)
			{
				case IOCTL_INTERNAL_KEYBOARD_CONNECT:
					Status = i8042KbdInternalDeviceControl(DeviceObject, Irp);
					break;
				case IOCTL_INTERNAL_MOUSE_CONNECT:
					Status = i8042MouInternalDeviceControl(DeviceObject, Irp);
					break;
				default:
					ERR_(I8042PRT, "Unknown IO control code 0x%lx\n", ControlCode);
					Status = STATUS_INVALID_DEVICE_REQUEST;
					Irp->IoStatus.Status = Status;
					Irp->IoStatus.Information = 0;
					IoCompleteRequest(Irp, IO_NO_INCREMENT);
					break;
			}
			break;
		}
		case Keyboard:
			Status = i8042KbdInternalDeviceControl(DeviceObject, Irp);
			break;
		case Mouse:
			Status = i8042MouInternalDeviceControl(DeviceObject, Irp);
			break;
		default:
			ERR_(I8042PRT, "Unknown FDO type %u\n", DeviceExtension->Type);
			ASSERT(FALSE);
			Status = STATUS_INTERNAL_ERROR;
			Irp->IoStatus.Status = Status;
			Irp->IoStatus.Information = 0;
			IoCompleteRequest(Irp, IO_NO_INCREMENT);
			break;
	}

	return Status;
}

/* Growing pauses, 102.3 s in all */
#define RESUME_RETRIES        10
#define RESUME_RETRY_FIRST_MS 100

/* RetryLock is held */
static VOID
i8042SetResumeTimer(
	IN PFDO_DEVICE_EXTENSION DeviceExtension)
{
	LARGE_INTEGER DueTime;

	ASSERT(!DeviceExtension->ResumeBlocks);
	ASSERT(!DeviceExtension->RetryActive);
	ASSERT(DeviceExtension->Retries < RESUME_RETRIES);

	if (!NT_SUCCESS(IoAcquireRemoveLock(&DeviceExtension->RemoveLock, &DeviceExtension->RetryTimer)))
		return;

	DeviceExtension->RetryActive = TRUE;
	DueTime.QuadPart = -10000LL * ((LONGLONG)RESUME_RETRY_FIRST_MS << DeviceExtension->Retries);
	KeSetTimer(&DeviceExtension->RetryTimer, DueTime, &DeviceExtension->RetryDpc);
}

static VOID
i8042StartResumeRetry(
	IN PFDO_DEVICE_EXTENSION DeviceExtension)
{
	KIRQL Irql;

	KeAcquireSpinLock(&DeviceExtension->RetryLock, &Irql);
	if (!DeviceExtension->ResumeBlocks && !DeviceExtension->RetryActive)
	{
		DeviceExtension->Retries = 0;
		i8042SetResumeTimer(DeviceExtension);
	}
	KeReleaseSpinLock(&DeviceExtension->RetryLock, Irql);
}

static BOOLEAN
i8042IsResumeBlocked(
	IN PFDO_DEVICE_EXTENSION DeviceExtension,
	IN ULONG Reasons)
{
	BOOLEAN IsBlocked;
	KIRQL Irql;

	KeAcquireSpinLock(&DeviceExtension->RetryLock, &Irql);
	IsBlocked = (DeviceExtension->ResumeBlocks & Reasons) != 0;
	KeReleaseSpinLock(&DeviceExtension->RetryLock, Irql);
	return IsBlocked;
}

/* A worker that is queued does nothing any more. A removal also waits for the one that uses the controller, and is never undone */
VOID
i8042BlockResume(
	IN PFDO_DEVICE_EXTENSION DeviceExtension,
	IN ULONG Reason)
{
	BOOLEAN IsCancelled;
	KIRQL Irql;

	KeAcquireSpinLock(&DeviceExtension->RetryLock, &Irql);
	DeviceExtension->ResumeBlocks |= Reason;
	IsCancelled = KeCancelTimer(&DeviceExtension->RetryTimer);
	ASSERT(!IsCancelled || DeviceExtension->RetryActive);
	if (IsCancelled)
		DeviceExtension->RetryActive = FALSE;
	KeReleaseSpinLock(&DeviceExtension->RetryLock, Irql);

	if (IsCancelled)
		IoReleaseRemoveLock(&DeviceExtension->RemoveLock, &DeviceExtension->RetryTimer);

	if (Reason == RESUME_REMOVED)
	{
		ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
		KeWaitForSingleObject(&DeviceExtension->ResumeSemaphore, Executive, KernelMode, FALSE, NULL);
		KeReleaseSemaphore(&DeviceExtension->ResumeSemaphore, IO_NO_INCREMENT, 1, FALSE);
	}
}

/* Returns FALSE when the controller or the device did not answer. ResumeSemaphore is held */
static BOOLEAN
i8042ResumeDevice(
	IN PFDO_DEVICE_EXTENSION DeviceExtension)
{
	PPORT_DEVICE_EXTENSION PortDeviceExtension = DeviceExtension->PortDeviceExtension;
	PFDO_DEVICE_EXTENSION KeyboardExtension;
	BOOLEAN IsMouse = DeviceExtension->Type == Mouse;
	BOOLEAN IsRestored = FALSE, IsFailed, IsSettings = FALSE;

	KeWaitForSingleObject(&PortDeviceExtension->PnpMutex, Executive, KernelMode, FALSE, NULL);
	if (PortDeviceExtension->ControllerSleeping || PortDeviceExtension->ControllerFailed || (IsMouse && PortDeviceExtension->MouseFailed))
	{
		i8042RestoreController(PortDeviceExtension);
		/* A sleep that began meanwhile takes the setup again */
		if (i8042IsResumeBlocked(DeviceExtension, RESUME_SLEEPING))
			InterlockedExchange(&PortDeviceExtension->ControllerSleeping, TRUE);
		IsRestored = TRUE;
	}
	IsFailed = PortDeviceExtension->ControllerFailed || (IsMouse && PortDeviceExtension->MouseFailed);
	if (!PortDeviceExtension->ControllerFailed && (PortDeviceExtension->Flags & KEYBOARD_INITIALIZED))
	{
		KeyboardExtension = &PortDeviceExtension->KeyboardExtension->Common;
		if (KeyboardExtension == DeviceExtension)
		{
			IsSettings = DeviceExtension->SettingsLost;
			DeviceExtension->SettingsLost = FALSE;
		}
		else if (IsRestored && KeyboardExtension->SettingsLost)
		{
			/* The keyboard may have used up its own retries */
			i8042StartResumeRetry(KeyboardExtension);
		}
	}
	if (!IsMouse && IsRestored && !PortDeviceExtension->ControllerFailed && PortDeviceExtension->MouseFailed)
		i8042StartResumeRetry(&PortDeviceExtension->MouseExtension->Common);
	KeReleaseMutex(&PortDeviceExtension->PnpMutex, FALSE);

	if (IsSettings && !i8042KbdRestoreSettings((PI8042_KEYBOARD_EXTENSION)DeviceExtension))
	{
		KeWaitForSingleObject(&PortDeviceExtension->PnpMutex, Executive, KernelMode, FALSE, NULL);
		DeviceExtension->SettingsLost = TRUE;
		KeReleaseMutex(&PortDeviceExtension->PnpMutex, FALSE);
		IsFailed = TRUE;
	}
	return !IsFailed;
}

static VOID NTAPI
i8042RetryWorkItem(
	IN PDEVICE_OBJECT DeviceObject,
	IN PVOID Context)
{
	PFDO_DEVICE_EXTENSION DeviceExtension = DeviceObject->DeviceExtension;
	BOOLEAN IsDone = TRUE;
	KIRQL Irql;

	UNREFERENCED_PARAMETER(Context);
	ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
	ASSERT(DeviceExtension->RetryActive);

	KeWaitForSingleObject(&DeviceExtension->ResumeSemaphore, Executive, KernelMode, FALSE, NULL);
	if (!i8042IsResumeBlocked(DeviceExtension, MAXULONG))
		IsDone = i8042ResumeDevice(DeviceExtension);

	KeAcquireSpinLock(&DeviceExtension->RetryLock, &Irql);
	DeviceExtension->RetryActive = FALSE;
	if (!IsDone && !DeviceExtension->ResumeBlocks)
	{
		if (++DeviceExtension->Retries < RESUME_RETRIES)
			i8042SetResumeTimer(DeviceExtension);
		else
			WARN_(I8042PRT, "The device did not come back, the next sleep tries again\n");
	}
	KeReleaseSpinLock(&DeviceExtension->RetryLock, Irql);
	KeReleaseSemaphore(&DeviceExtension->ResumeSemaphore, IO_NO_INCREMENT, 1, FALSE);
	IoReleaseRemoveLock(&DeviceExtension->RemoveLock, &DeviceExtension->RetryTimer);
}

static VOID NTAPI
i8042RetryDpcRoutine(
	IN PKDPC Dpc,
	IN PVOID Context,
	IN PVOID SystemArgument1,
	IN PVOID SystemArgument2)
{
	PFDO_DEVICE_EXTENSION DeviceExtension = Context;

	UNREFERENCED_PARAMETER(Dpc);
	UNREFERENCED_PARAMETER(SystemArgument1);
	UNREFERENCED_PARAMETER(SystemArgument2);
	ASSERT(DeviceExtension->RetryActive);
	IoQueueWorkItem(DeviceExtension->RetryWorkItem, i8042RetryWorkItem, DelayedWorkQueue, NULL);
}

static VOID NTAPI
i8042ResumeWorkItem(
	IN PDEVICE_OBJECT DeviceObject,
	IN PVOID Context)
{
	PFDO_DEVICE_EXTENSION DeviceExtension = DeviceObject->DeviceExtension;
	PIRP Irp = Context;

	ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
	ASSERT(DeviceExtension->WakeIrp == Irp);

	KeWaitForSingleObject(&DeviceExtension->ResumeSemaphore, Executive, KernelMode, FALSE, NULL);
	DeviceExtension->SettingsLost = DeviceExtension->Type == Keyboard;
	if (!i8042IsResumeBlocked(DeviceExtension, MAXULONG) && !i8042ResumeDevice(DeviceExtension))
		i8042StartResumeRetry(DeviceExtension);
	KeReleaseSemaphore(&DeviceExtension->ResumeSemaphore, IO_NO_INCREMENT, 1, FALSE);

	/* The next wake may use the work item again as soon as this one is completed */
	DeviceExtension->WakeIrp = NULL;
	PoStartNextPowerIrp(Irp);
	IoCompleteRequest(Irp, IO_NO_INCREMENT);
	IoReleaseRemoveLock(&DeviceExtension->RemoveLock, Irp);
}

static NTSTATUS NTAPI
i8042ResumeCompletion(
	IN PDEVICE_OBJECT DeviceObject,
	IN PIRP Irp,
	IN PVOID Context)
{
	PFDO_DEVICE_EXTENSION DeviceExtension = Context;
	KIRQL Irql;

	UNREFERENCED_PARAMETER(DeviceObject);

	ASSERT(DeviceExtension->WakeIrp == Irp);

	KeAcquireSpinLock(&DeviceExtension->RetryLock, &Irql);
	DeviceExtension->ResumeBlocks &= ~RESUME_SLEEPING;
	KeReleaseSpinLock(&DeviceExtension->RetryLock, Irql);

	IoQueueWorkItem(DeviceExtension->ResumeWorkItem, i8042ResumeWorkItem, DelayedWorkQueue, Irp);
	return STATUS_MORE_PROCESSING_REQUIRED;
}

static NTSTATUS NTAPI
i8042Power(
	IN PDEVICE_OBJECT DeviceObject,
	IN PIRP Irp)
{
	PFDO_DEVICE_EXTENSION DeviceExtension = DeviceObject->DeviceExtension;
	PDEVICE_OBJECT LowerDevice = DeviceExtension->LowerDevice;
	PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);

	if (Stack->MinorFunction == IRP_MN_SET_POWER && Stack->Parameters.Power.Type == SystemPowerState)
	{
		if (Stack->Parameters.Power.State.SystemState != PowerSystemWorking)
		{
			i8042BlockResume(DeviceExtension, RESUME_SLEEPING);
			InterlockedExchange(&DeviceExtension->PortDeviceExtension->ControllerSleeping, TRUE);
		}
		else if (NT_SUCCESS(IoAcquireRemoveLock(&DeviceExtension->RemoveLock, Irp)))
		{
			ASSERT(DeviceExtension->WakeIrp == NULL);
			DeviceExtension->WakeIrp = Irp;

			IoMarkIrpPending(Irp);
			IoCopyCurrentIrpStackLocationToNext(Irp);
			IoSetCompletionRoutine(Irp, i8042ResumeCompletion, DeviceExtension, TRUE, TRUE, TRUE);
			PoCallDriver(LowerDevice, Irp);
			return STATUS_PENDING;
		}
	}

	PoStartNextPowerIrp(Irp);
	IoSkipCurrentIrpStackLocation(Irp);
	return PoCallDriver(LowerDevice, Irp);
}

static NTSTATUS NTAPI
i8042SystemControl(
	IN PDEVICE_OBJECT DeviceObject,
	IN PIRP Irp)
{
	return ForwardIrpAndForget(DeviceObject, Irp);
}

NTSTATUS NTAPI
DriverEntry(
	IN PDRIVER_OBJECT DriverObject,
	IN PUNICODE_STRING RegistryPath)
{
	PI8042_DRIVER_EXTENSION DriverExtension;
	NTSTATUS Status;

	Status = IoAllocateDriverObjectExtension(
		DriverObject,
		DriverObject,
		sizeof(I8042_DRIVER_EXTENSION),
		(PVOID*)&DriverExtension);
	if (!NT_SUCCESS(Status))
	{
		WARN_(I8042PRT, "IoAllocateDriverObjectExtension() failed with status 0x%08lx\n", Status);
		return Status;
	}
	RtlZeroMemory(DriverExtension, sizeof(I8042_DRIVER_EXTENSION));
	KeInitializeSpinLock(&DriverExtension->Port.SpinLock);
	KeInitializeSpinLock(&DriverExtension->Port.InterruptObjectLock);
	KeInitializeMutex(&DriverExtension->Port.PnpMutex, 0);
	KeInitializeSpinLock(&DriverExtension->Port.PacketTimerLock);
	KeInitializeTimer(&DriverExtension->Port.PacketTimer);
	KeInitializeDpc(&DriverExtension->Port.PacketTimeoutDpc, i8042PacketTimeoutDpc, &DriverExtension->Port);
	InitializeListHead(&DriverExtension->DeviceListHead);
	KeInitializeSpinLock(&DriverExtension->DeviceListLock);

	Status = DuplicateUnicodeString(
		RTL_DUPLICATE_UNICODE_STRING_NULL_TERMINATE,
		RegistryPath,
		&DriverExtension->RegistryPath);
	if (!NT_SUCCESS(Status))
	{
		WARN_(I8042PRT, "DuplicateUnicodeString() failed with status 0x%08lx\n", Status);
		return Status;
	}

	Status = ReadRegistryEntries(&DriverExtension->RegistryPath, &DriverExtension->Port.Settings);
	if (!NT_SUCCESS(Status))
	{
		WARN_(I8042PRT, "ReadRegistryEntries() failed with status 0x%08lx\n", Status);
		return Status;
	}

	DriverObject->DriverExtension->AddDevice = i8042AddDevice;
	DriverObject->DriverStartIo = i8042StartIo;

	DriverObject->MajorFunction[IRP_MJ_CREATE]  = i8042Create;
	DriverObject->MajorFunction[IRP_MJ_CLEANUP] = i8042Cleanup;
	DriverObject->MajorFunction[IRP_MJ_CLOSE]   = i8042Close;
	DriverObject->MajorFunction[IRP_MJ_DEVICE_CONTROL] = i8042DeviceControl;
	DriverObject->MajorFunction[IRP_MJ_INTERNAL_DEVICE_CONTROL] = i8042InternalDeviceControl;
	DriverObject->MajorFunction[IRP_MJ_POWER]   = i8042Power;
	DriverObject->MajorFunction[IRP_MJ_SYSTEM_CONTROL] = i8042SystemControl;
	DriverObject->MajorFunction[IRP_MJ_PNP]     = i8042Pnp;

    i8042InitializeHwHacks();

	return STATUS_SUCCESS;
}
