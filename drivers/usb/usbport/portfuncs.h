/*
 * PROJECT:     LiberNT USB Port Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Functions that the files of the driver call in each other
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

/*
 * A request of a client whose device is held. STATUS_PENDING says that it has been queued, or is even over: its owner
 * has released the device then, and completes the IRP.
 */
typedef NTSTATUS (NTAPI USBPORT_URB_HANDLER)(_In_ PDEVICE_OBJECT FdoDevice, _In_ PIRP Irp, _Inout_ PURB Urb);
typedef USBPORT_URB_HANDLER *PUSBPORT_URB_HANDLER;

/* abort.c */
VOID NTAPI USBPORT_FlushAbortList(_In_ PUSBPORT_ENDPOINT Endpoint);
VOID NTAPI USBPORT_FlushCancelList(_In_ PUSBPORT_ENDPOINT Endpoint);
VOID NTAPI USBPORT_FlushController(_In_ PDEVICE_OBJECT FdoDevice);
VOID NTAPI USBPORT_AbortEndpoint(_In_ PDEVICE_OBJECT FdoDevice, _In_ PUSBPORT_ENDPOINT Endpoint, _In_opt_ PIRP Irp);

/* async.c */
VOID USBPORT_InitializeAsyncCallbacks(_Inout_ PUSBPORT_DEVICE_EXTENSION FdoExtension);
VOID USBPORT_AllowAsyncCallbacks(_Inout_ PUSBPORT_DEVICE_EXTENSION FdoExtension);
VOID USBPORT_StopAsyncCallbacks(_Inout_ PUSBPORT_DEVICE_EXTENSION FdoExtension);
ULONG NTAPI USBPORT_RequestAsyncCallback(
    _In_ PVOID MiniPortExtension, _In_ ULONG Milliseconds, _In_reads_bytes_(Length) PVOID Context, _In_ SIZE_T Length,
    _In_ ASYNC_TIMER_CALLBACK *Callback);

/* bandwidth.c */
VOID NTAPI USBPORT_FreeBandwidth(_In_ PDEVICE_OBJECT FdoDevice, _In_ PUSBPORT_ENDPOINT Endpoint);
ULONG USBPORT_GetConsumedBandwidth(_In_ PUSBPORT_DEVICE_EXTENSION FdoExtension);

/* complete.c */
NTSTATUS NTAPI USBPORT_USBDStatusToNtStatus(_Inout_opt_ PURB Urb, _In_ USBD_STATUS USBDStatus);
VOID NTAPI USBPORT_CompleteTransfer(_In_ PUSBPORT_TRANSFER Transfer, _In_ USBD_STATUS TransferStatus);

/* connect.c */
NTSTATUS USBPORT_ConnectInterrupt(_In_ PDEVICE_OBJECT FdoDevice, _Inout_ PUSBPORT_RESOURCES Resources);
VOID USBPORT_EnableLineInterrupt(_In_ PUSBPORT_DEVICE_EXTENSION FdoExtension);
VOID USBPORT_DisconnectInterrupt(_Inout_ PUSBPORT_DEVICE_EXTENSION FdoExtension);

/* setup.c */
NTSTATUS NTAPI USBPORT_SendSetupPacket(
    _In_ PUSBPORT_DEVICE_HANDLE DeviceHandle, _In_ PDEVICE_OBJECT FdoDevice, _In_ PUSB_DEFAULT_PIPE_SETUP_PACKET SetupPacket,
    _Inout_updates_bytes_opt_(Length) PVOID Buffer, _In_ ULONG Length, _Out_opt_ PULONG TransferredLength,
    _Out_opt_ PUSBD_STATUS UsbdStatus);
NTSTATUS NTAPI USBPORT_GetUsbDescriptor(
    _In_ PUSBPORT_DEVICE_HANDLE DeviceHandle, _In_ PDEVICE_OBJECT FdoDevice, _In_ UCHAR Type,
    _Out_writes_bytes_(*Length) PVOID Buffer, _Inout_ PULONG Length);

/* newdevice.c */
NTSTATUS NTAPI USBPORT_CreateDevice(
    _Out_ PUSB_DEVICE_HANDLE *UsbdDeviceHandle, _In_ PDEVICE_OBJECT FdoDevice, _In_ PUSBPORT_DEVICE_HANDLE HubDeviceHandle,
    _In_ USHORT PortStatus, _In_ USHORT Port);
NTSTATUS NTAPI USBPORT_InitializeDevice(_In_ PUSBPORT_DEVICE_HANDLE DeviceHandle, _In_ PDEVICE_OBJECT FdoDevice);

/* bos.c */
VOID USBPORT_ReadLinkPolicy(_In_ PDEVICE_OBJECT FdoDevice, _Inout_ PUSBPORT_DEVICE_HANDLE DeviceHandle);

/* config.c */
PUSB_COMMON_DESCRIPTOR USBPORT_NextDescriptor(_In_ PVOID Descriptor, _In_ PVOID End);
VOID USBPORT_SelectConfigurationAgain(_In_ PDEVICE_OBJECT FdoDevice, _In_ PUSBPORT_DEVICE_HANDLE DeviceHandle);
VOID NTAPI USBPORT_CloseConfiguration(_In_ PUSBPORT_DEVICE_HANDLE DeviceHandle, _In_ PDEVICE_OBJECT FdoDevice);
USBPORT_URB_HANDLER USBPORT_HandleSelectConfiguration;
USBPORT_URB_HANDLER USBPORT_HandleSelectInterface;

/* devhandle.c */
VOID NTAPI USBPORT_AddDeviceHandle(_In_ PDEVICE_OBJECT FdoDevice, _In_ PUSBPORT_DEVICE_HANDLE DeviceHandle);
VOID NTAPI USBPORT_RemoveDeviceHandle(_In_ PDEVICE_OBJECT FdoDevice, _In_ PUSBPORT_DEVICE_HANDLE DeviceHandle);
BOOLEAN NTAPI USBPORT_ValidateDeviceHandle(_In_ PDEVICE_OBJECT FdoDevice, _In_ PUSBPORT_DEVICE_HANDLE DeviceHandle);
BOOLEAN NTAPI USBPORT_HoldDeviceHandle(_In_ PDEVICE_OBJECT FdoDevice, _In_ PUSBPORT_DEVICE_HANDLE DeviceHandle);
USHORT USBPORT_AllocateUsbAddress(_In_ PDEVICE_OBJECT FdoDevice);
VOID USBPORT_FreeUsbAddress(_In_ PDEVICE_OBJECT FdoDevice, _In_ USHORT DeviceAddress);
VOID NTAPI USBPORT_NotifyMiniportRemoveDevice(_In_ PDEVICE_OBJECT FdoDevice, _In_ PUSBPORT_DEVICE_HANDLE DeviceHandle);
BOOLEAN USBPORT_RetireDevice(_In_ PDEVICE_OBJECT FdoDevice, _In_ PUSBPORT_DEVICE_HANDLE DeviceHandle);
VOID USBPORT_DeleteDevice(
    _In_ PDEVICE_OBJECT FdoDevice, _In_ PUSBPORT_DEVICE_HANDLE DeviceHandle,
    _In_opt_ PUSBPORT_DEVICE_HANDLE NewDeviceHandle);
NTSTATUS NTAPI USBPORT_RemoveDevice(_In_ PDEVICE_OBJECT FdoDevice, _Inout_ PUSBPORT_DEVICE_HANDLE DeviceHandle, _In_ ULONG Flags);

/* dispatch.c */
DRIVER_DISPATCH USBPORT_Dispatch;

/* done.c */
VOID USBPORT_InsertDoneTransfer(_In_ PUSBPORT_TRANSFER Transfer, _In_ USBD_STATUS USBDStatus);
VOID USBPORT_QueueDoneTransfer(_In_ PUSBPORT_TRANSFER Transfer, _In_ USBD_STATUS USBDStatus);
VOID NTAPI USBPORT_MiniportCompleteTransfer(
    _In_ PVOID MiniPortExtension, _In_ PVOID MiniPortEndpoint, _In_ PVOID TransferParameters, _In_ USBD_STATUS USBDStatus,
    _In_ ULONG TransferLength);
VOID NTAPI USBPORT_DoneTransfer(_In_ PUSBPORT_TRANSFER Transfer);
VOID NTAPI USBPORT_FlushDoneTransfers(_In_ PDEVICE_OBJECT FdoDevice);
VOID NTAPI USBPORT_TransferFlushDpc(
    _In_ PRKDPC Dpc, _In_opt_ PVOID DeferredContext, _In_opt_ PVOID SystemArgument1, _In_opt_ PVOID SystemArgument2);

/* dump.c */
NTSTATUS USBPORT_GetDumpInterface(_Inout_ PROS_USB_DUMP_INTERFACE Interface);
NTSTATUS USBPORT_GetKeyboardInterface(_Inout_ PROS_USB_KEYBOARD_INTERFACE Interface);
VOID USBPORT_FreeDumpContext(_In_opt_ PUSBPORT_DUMP_CONTEXT DumpContext);
VOID USBPORT_DetachDumpEndpoint(_Inout_opt_ PUSBPORT_DUMP_CONTEXT DumpContext, _In_ PUSBPORT_ENDPOINT Endpoint);
VOID USBPORT_RetargetDumpContext(
    _Inout_opt_ PUSBPORT_DUMP_CONTEXT DumpContext, _In_ PUSBPORT_DEVICE_HANDLE OldDeviceHandle,
    _In_opt_ PUSBPORT_DEVICE_HANDLE NewDeviceHandle);

/* eplife.c */
MPSTATUS NTAPI MiniportOpenEndpoint(_In_ PDEVICE_OBJECT FdoDevice, _In_ PUSBPORT_ENDPOINT Endpoint);
VOID NTAPI MiniportCloseEndpoint(_In_ PDEVICE_OBJECT FdoDevice, _In_ PUSBPORT_ENDPOINT Endpoint);
BOOLEAN NTAPI USBPORT_IsEndpointOnList(_In_opt_ PUSBPORT_DEVICE_EXTENSION FdoExtension, _In_opt_ PUSBPORT_ENDPOINT Endpoint);
VOID NTAPI USBPORT_FlushClosedEndpointList(_In_ PDEVICE_OBJECT FdoDevice);
VOID NTAPI USBPORT_ReleaseEndpointLock(_In_ PUSBPORT_ENDPOINT Endpoint);
VOID NTAPI USBPORT_ReleaseEndpointPin(_In_ PUSBPORT_ENDPOINT Endpoint);
VOID NTAPI USBPORT_NukeAllEndpoints(_In_ PDEVICE_OBJECT FdoDevice);

/* epstate.c */
VOID NTAPI USBPORT_QueueEndpointStateChange(_In_ PUSBPORT_ENDPOINT Endpoint);
VOID NTAPI USBPORT_SetEndpointState(_In_ PUSBPORT_ENDPOINT Endpoint, _In_ ULONG State);
ULONG NTAPI USBPORT_GetEndpointState(_In_ PUSBPORT_ENDPOINT Endpoint);
VOID NTAPI USBPORT_InvalidateEndpointHandler(_In_ PDEVICE_OBJECT FdoDevice, _In_opt_ PUSBPORT_ENDPOINT Endpoint, _In_ ULONG Type);
BOOLEAN NTAPI USBPORT_EndpointHasQueuedTransfers(
    _In_ PDEVICE_OBJECT FdoDevice, _In_ PUSBPORT_ENDPOINT Endpoint, _Out_opt_ PULONG TransferCount);

/* epworker.c */
VOID NTAPI USBPORT_EndpointWorker(_In_ PUSBPORT_ENDPOINT Endpoint, _In_ BOOLEAN IsLocked);

/* hcinfo.c */
VOID USBPORT_IdentifyController(_In_ PDEVICE_OBJECT FdoDevice);
NTSTATUS USBPORT_LocateController(_In_ PDEVICE_OBJECT FdoDevice);
VOID USBPORT_ReadOptions(_In_ PDEVICE_OBJECT FdoDevice);

/* idle.c */
VOID USBPORT_QueueIdleNotification(_In_ PDEVICE_OBJECT FdoDevice);
NTSTATUS NTAPI USBPORT_IdleNotification(_In_ PDEVICE_OBJECT PdoDevice, _In_ PIRP Irp);
VOID USBPORT_EndIdleNotification(_In_ PDEVICE_OBJECT FdoDevice);

/* iface.c */
NTSTATUS NTAPI USBPORT_PdoQueryInterface(_In_ PDEVICE_OBJECT FdoDevice, _In_ PDEVICE_OBJECT PdoDevice, _In_ PIRP Irp);

/* interrupt.c */
VOID NTAPI USBPORT_MiniportInterrupts(_In_ PDEVICE_OBJECT FdoDevice, _In_ BOOLEAN IsEnable);
VOID USBPORT_StartIsrDpcRundown(_In_ PUSBPORT_DEVICE_EXTENSION FdoExtension);
VOID USBPORT_StopIsrDpcRundown(_In_ PUSBPORT_DEVICE_EXTENSION FdoExtension);
VOID NTAPI USBPORT_InvalidateControllerHandler(_In_ PDEVICE_OBJECT FdoDevice, _In_ ULONG Type);
ULONG NTAPI USBPORT_InvalidateController(_In_ PVOID MiniPortExtension, _In_ ULONG Type);
VOID NTAPI USBPORT_DpcHandler(_In_ PDEVICE_OBJECT FdoDevice);
VOID NTAPI USBPORT_WorkerRequestDpc(
    _In_ PRKDPC Dpc, _In_opt_ PVOID DeferredContext, _In_opt_ PVOID SystemArgument1, _In_opt_ PVOID SystemArgument2);
VOID NTAPI USBPORT_IsrDpcHandler(_In_ PDEVICE_OBJECT FdoDevice, _In_ BOOLEAN IsInterrupt);
VOID NTAPI USBPORT_IsrDpc(
    _In_ PRKDPC Dpc, _In_opt_ PVOID DeferredContext, _In_opt_ PVOID SystemArgument1, _In_opt_ PVOID SystemArgument2);
BOOLEAN NTAPI USBPORT_InterruptService(_In_ PKINTERRUPT Interrupt, _In_ PVOID ServiceContext);
BOOLEAN NTAPI USBPORT_MessageInterruptService(_In_ PKINTERRUPT Interrupt, _In_ PVOID ServiceContext, _In_ ULONG MessageId);

/* ioctl.c */
NTSTATUS NTAPI USBPORT_GetSymbolicName(_In_ PDEVICE_OBJECT PdoDevice, _Out_ PUNICODE_STRING SymbolicName);
NTSTATUS NTAPI USBPORT_FdoDeviceControl(_In_ PDEVICE_OBJECT FdoDevice, _In_ PIRP Irp);
NTSTATUS NTAPI USBPORT_FdoInternalDeviceControl(_In_ PDEVICE_OBJECT FdoDevice, _In_ PIRP Irp);
NTSTATUS NTAPI USBPORT_PdoDeviceControl(_In_ PDEVICE_OBJECT PdoDevice, _In_ PIRP Irp);
NTSTATUS NTAPI USBPORT_PdoInternalDeviceControl(_In_ PDEVICE_OBJECT PdoDevice, _In_ PIRP Irp);

/* irpqueue.c */
VOID NTAPI USBPORT_InsertIdleIrp(_In_ PIO_CSQ Csq, _In_ PIRP Irp);
VOID NTAPI USBPORT_RemoveIdleIrp(_In_ PIO_CSQ Csq, _In_ PIRP Irp);
PIRP NTAPI USBPORT_PeekNextIdleIrp(_In_ PIO_CSQ Csq, _In_opt_ PIRP Irp, _In_opt_ PVOID PeekContext);
VOID NTAPI USBPORT_AcquireIdleLock(_In_ PIO_CSQ Csq, _Out_ PKIRQL Irql);
VOID NTAPI USBPORT_ReleaseIdleLock(_In_ PIO_CSQ Csq, _In_ KIRQL Irql);
VOID NTAPI USBPORT_CompleteCanceledIdleIrp(_In_ PIO_CSQ Csq, _In_ PIRP Irp);
VOID NTAPI USBPORT_InsertIrpInTable(_In_ PUSBPORT_IRP_TABLE IrpTable, _In_ PIRP Irp);
PIRP NTAPI USBPORT_RemovePendingTransferIrp(_In_ PDEVICE_OBJECT FdoDevice, _In_ PIRP Irp);
PIRP NTAPI USBPORT_RemoveActiveTransferIrp(_In_ PDEVICE_OBJECT FdoDevice, _In_ PIRP Irp);
BOOLEAN USBPORT_IsTransferIrpActive(_In_ PDEVICE_OBJECT FdoDevice, _In_ PIRP Irp);
VOID NTAPI USBPORT_FindUrbInIrpTable(_In_ PUSBPORT_IRP_TABLE IrpTable, _In_ PURB Urb, _In_ PIRP Irp);

/* iso.c */
BOOLEAN USBPORT_GetCurrentFrame(_In_ PUSBPORT_DEVICE_EXTENSION FdoExtension, _Out_ PULONG CurrentFrame);
USBD_STATUS USBPORT_CheckIsoTransfer(_In_ PUSBPORT_ENDPOINT Endpoint, _In_ const struct _URB_ISOCH_TRANSFER *Request);
USBD_STATUS USBPORT_ScheduleIsoTransfer(_In_ PDEVICE_OBJECT FdoDevice, _Inout_ struct _URB_ISOCH_TRANSFER *Request);
VOID USBPORT_InitializeIsoBlock(_Inout_ PUSBPORT_TRANSFER Transfer);
BOOLEAN USBPORT_FitsFrameList(_In_ PUSBPORT_TRANSFER Transfer);
MPSTATUS USBPORT_SubmitIsoTransfer(_Inout_ PUSBPORT_TRANSFER Transfer);
ULONG USBPORT_GetIsoEndFrame(_In_ PUSBPORT_TRANSFER Transfer);
USBD_STATUS USBPORT_EndIsoTransfer(_Inout_ PUSBPORT_TRANSFER Transfer, _In_ USBD_STATUS Status);
ULONG NTAPI USBPORT_CompleteIsoTransfer(
    _In_ PVOID MiniPortExtension, _In_ PVOID MiniPortEndpoint, _In_ PVOID TransferParameters, _In_ ULONG TransferLength);

/* miniport.c */
extern KSPIN_LOCK USBPORT_SpinLock;

/* names.c */
VOID USBPORT_EnableInterface(
    _In_ PDEVICE_OBJECT PdoDevice, _Inout_ PUSBPORT_COMMON_DEVICE_EXTENSION CommonExtension,
    _In_ const GUID *InterfaceClass);
VOID USBPORT_DisableInterface(_Inout_ PUSBPORT_COMMON_DEVICE_EXTENSION CommonExtension);
VOID USBPORT_CreateLegacyLink(_In_ PDEVICE_OBJECT FdoDevice);
VOID USBPORT_DeleteLegacyLink(_Inout_ PUSBPORT_DEVICE_EXTENSION FdoExtension);

/* pipe.c */
VOID NTAPI USBPORT_ComputeTopologyProperties(
    _In_ PUSBPORT_DEVICE_HANDLE DeviceHandle, _Inout_ PUSBPORT_ENDPOINT_PROPERTIES EndpointProperties);
NTSTATUS NTAPI USBPORT_OpenPipe(
    _In_ PDEVICE_OBJECT FdoDevice, _In_ PUSBPORT_DEVICE_HANDLE DeviceHandle, _In_ PUSBPORT_PIPE_HANDLE PipeHandle,
    _Out_opt_ PUSBD_STATUS UsbdStatus);
NTSTATUS NTAPI USBPORT_ReopenPipe(_In_ PDEVICE_OBJECT FdoDevice, _In_ PUSBPORT_ENDPOINT Endpoint);
VOID NTAPI USBPORT_AddPipeHandle(_In_ PUSBPORT_DEVICE_HANDLE DeviceHandle, _In_ PUSBPORT_PIPE_HANDLE PipeHandle);
VOID NTAPI USBPORT_RemovePipeHandle(_In_ PUSBPORT_DEVICE_HANDLE DeviceHandle, _In_ PUSBPORT_PIPE_HANDLE PipeHandle);
PUSBPORT_ENDPOINT USBPORT_PinEndpoint(_In_ PUSBPORT_DEVICE_HANDLE DeviceHandle, _In_ ULONG Number);
VOID USBPORT_MovePipes(
    _In_ PDEVICE_OBJECT FdoDevice, _In_ PUSBPORT_DEVICE_HANDLE OldDeviceHandle, _In_ PUSBPORT_DEVICE_HANDLE NewDeviceHandle);
BOOLEAN NTAPI USBPORT_ValidatePipeHandle(_In_ PUSBPORT_DEVICE_HANDLE DeviceHandle, _In_opt_ PUSBPORT_PIPE_HANDLE PipeHandle);

/* piperequest.c */
USBPORT_URB_HANDLER USBPORT_HandleAbortPipe;
USBPORT_URB_HANDLER USBPORT_HandleResetPipe;
USBPORT_URB_HANDLER USBPORT_HandleClearStall;
USBPORT_URB_HANDLER USBPORT_HandleResetPipeAndClearStall;
USBPORT_URB_HANDLER USBPORT_HandleGetCurrentFrame;
USBD_STATUS USBPORT_ResetPipeAndClearStall(
    _In_ PDEVICE_OBJECT FdoDevice, _In_ PUSBPORT_DEVICE_HANDLE DeviceHandle, _In_ PUSBPORT_PIPE_HANDLE PipeHandle);

/* pnp.c */
NTSTATUS USBPORT_SendPnpRequest(_In_ PDEVICE_OBJECT DeviceObject, _In_ const IO_STACK_LOCATION *Request);
NTSTATUS NTAPI USBPORT_FdoPnP(_In_ PDEVICE_OBJECT FdoDevice, _In_ PIRP Irp);
NTSTATUS NTAPI USBPORT_PdoPnP(_In_ PDEVICE_OBJECT PdoDevice, _In_ PIRP Irp);

/* portattr.c */
VOID USBPORT_DescribeRootHubPorts(_In_ PDEVICE_OBJECT PdoDevice, _Out_ PUSB_EXTHUB_INFORMATION_0 Information);

/* power.c */
NTSTATUS NTAPI USBPORT_PdoPower(_In_ PDEVICE_OBJECT PdoDevice, _In_ PIRP Irp);
NTSTATUS NTAPI USBPORT_FdoPower(_In_ PDEVICE_OBJECT FdoDevice, _In_ PIRP Irp);
VOID NTAPI USBPORT_AdjustDeviceCapabilities(_In_ PDEVICE_OBJECT FdoDevice, _In_ PDEVICE_OBJECT PdoDevice);
VOID USBPORT_ResumeController(_In_ PDEVICE_OBJECT FdoDevice);

/* queue.c */
VOID NTAPI USBPORT_QueueTransferUrb(_In_ PURB Urb);
VOID NTAPI USBPORT_FlushAllEndpoints(_In_ PDEVICE_OBJECT FdoDevice);
VOID NTAPI USBPORT_FlushPendingTransfers(_In_ PUSBPORT_ENDPOINT Endpoint);

/* resources.c */
VOID USBPORT_ReleaseResources(_Inout_ PUSBPORT_DEVICE_EXTENSION FdoExtension);
VOID USBPORT_LimitMessageInterrupts(_Inout_opt_ PIO_RESOURCE_REQUIREMENTS_LIST Requirements);

/* restore.c */
NTSTATUS NTAPI USBPORT_RestoreDevice(
    _In_ PDEVICE_OBJECT FdoDevice, _Inout_ PUSBPORT_DEVICE_HANDLE OldDeviceHandle,
    _Inout_ PUSBPORT_DEVICE_HANDLE NewDeviceHandle);

/* rhpdo.c */
NTSTATUS USBPORT_CreateRootHubDevice(_In_ PDEVICE_OBJECT FdoDevice);
VOID USBPORT_StopRootHub(_In_ PDEVICE_OBJECT PdoDevice);
VOID USBPORT_DeleteRootHubDevice(_In_ PDEVICE_OBJECT FdoDevice);

/* rhstatus.c */
VOID NTAPI USBPORT_RootHubEndpointWorker(_In_ PUSBPORT_ENDPOINT Endpoint);
ULONG NTAPI USBPORT_InvalidateRootHub(_In_ PVOID MiniPortExtension);

/* roothub.c */
NTSTATUS NTAPI USBPORT_RootHubCreateDevice(_In_ PDEVICE_OBJECT FdoDevice, _In_ PDEVICE_OBJECT PdoDevice);
VOID NTAPI USBPORT_RootHubPowerAndChirpAllCcPorts(_In_ PDEVICE_OBJECT FdoDevice);

/* services.c */
NTSTATUS NTAPI USBPORT_SetRegistryKeyValue(
    _In_ PDEVICE_OBJECT PdoDevice, _In_ BOOL IsDriverKey, _In_ ULONG Type, _In_ PCWSTR Name,
    _In_reads_bytes_(Length) PVOID Data, _In_ ULONG Length);
NTSTATUS NTAPI USBPORT_GetRegistryKeyValueFullInfo(
    _In_ PDEVICE_OBJECT FdoDevice, _In_ PDEVICE_OBJECT PdoDevice, _In_ BOOL IsDriverKey, _In_ PCWSTR Name,
    _In_ ULONG NameLength, _Out_writes_bytes_(Length) PVOID Buffer, _In_ ULONG Length);
MPSTATUS NTAPI USBPORT_GetMiniportRegistryKeyValue(
    _In_ PVOID MiniPortExtension, _In_ BOOL IsDriverKey, _In_ PCWSTR Name, _In_ SIZE_T NameLength,
    _Out_writes_bytes_(Length) PVOID Buffer, _In_ SIZE_T Length);
MPSTATUS NTAPI USBPORT_ReadWriteConfigSpace(
    _In_ PVOID MiniPortExtension, _In_ BOOLEAN IsRead, _Inout_updates_bytes_(Length) PVOID Buffer, _In_ ULONG Offset,
    _In_ ULONG Length);
LONGLONG USBPORT_GetDueTime(_In_ ULONG Milliseconds);
NTSTATUS NTAPI USBPORT_Wait(_In_ PVOID MiniPortExtension, _In_ ULONG Milliseconds);
ULONG NTAPI USBPORT_InvalidateEndpoint(_In_ PVOID MiniPortExtension, _In_opt_ PVOID MiniPortEndpoint);
ULONG USBPORT_DbgPrint(_In_ PVOID MiniPortExtension, _In_ ULONG Level, _In_ PCH Format, ...);
ULONG NTAPI USBPORT_TestDebugBreak(_In_ PVOID MiniPortExtension);
ULONG NTAPI USBPORT_AssertFailure(
    _In_ PVOID MiniPortExtension, _In_ PVOID FailedAssertion, _In_ PVOID FileName, _In_ ULONG LineNumber,
    _In_opt_ PCHAR Message);
VOID NTAPI USBPORT_BugCheck(_In_ PVOID MiniPortExtension);
ULONG NTAPI USBPORT_LogEntry(
    _In_ PVOID MiniPortExtension, _In_ ULONG DriverTag, _In_ ULONG EnumTag, _In_ ULONG P1, _In_ ULONG P2, _In_ ULONG P3);

/* streams.c */
VOID NTAPI USBPORT_ClosePipe(
    _In_ PUSBPORT_DEVICE_HANDLE DeviceHandle, _In_ PDEVICE_OBJECT FdoDevice, _In_ PUSBPORT_PIPE_HANDLE PipeHandle);
USBPORT_URB_HANDLER USBPORT_HandleOpenStreams;
USBPORT_URB_HANDLER USBPORT_HandleCloseStreams;

/* split.c */
VOID NTAPI USBPORT_SplitTransfer(
    _In_ PDEVICE_OBJECT FdoDevice, _In_ PUSBPORT_ENDPOINT Endpoint, _In_ PUSBPORT_TRANSFER Transfer,
    _Inout_ PLIST_ENTRY List);
BOOLEAN USBPORT_CompletePart(_In_ PUSBPORT_TRANSFER Part);
BOOLEAN USBPORT_IsPartCompleted(_In_ PUSBPORT_TRANSFER Part);
VOID NTAPI USBPORT_DoneSplitTransfer(_In_ PUSBPORT_TRANSFER SplitTransfer);
VOID NTAPI USBPORT_CancelSplitTransfer(_In_ PUSBPORT_TRANSFER SplitTransfer);

/* timer.c */
VOID USBPORT_StartTimer(_In_ PDEVICE_OBJECT FdoDevice, _In_ ULONG Period);
VOID USBPORT_StopControllerTimer(_In_ PUSBPORT_DEVICE_EXTENSION FdoExtension);
VOID USBPORT_ClearTimerFlags(_In_ PUSBPORT_DEVICE_EXTENSION FdoExtension);
VOID USBPORT_SuspendTimer(_In_ PUSBPORT_DEVICE_EXTENSION FdoExtension, _In_ ULONG TimerFlags);

/* transport.c */
VOID NTAPI USBPORT_SignalTransportChange(_In_ PUSBPORT_DEVICE_EXTENSION FdoExtension, _In_ ULONG ChangeFlags);
VOID NTAPI USBPORT_CompleteTransportNotificationIrp(
    _In_ PUSBPORT_DEVICE_EXTENSION FdoExtension, _In_ PIRP Irp, _In_ NTSTATUS Status, _In_ BOOLEAN UpdateData);
VOID NTAPI USBPORT_InvalidateTimeSyncGeneration(_In_ PUSBPORT_DEVICE_EXTENSION FdoExtension);
NTSTATUS USBPORT_TransportDeviceControl(_In_ PDEVICE_OBJECT FdoDevice, _In_ PIRP Irp, _Inout_ PULONG_PTR Information);

/* tt.c */
PUSB2_TT_EXTENSION NTAPI USBPORT_GetTt(
    _In_ PDEVICE_OBJECT FdoDevice, _In_ PUSBPORT_DEVICE_HANDLE HubDeviceHandle, _Inout_ PUSHORT Port,
    _Out_ PUSBPORT_DEVICE_HANDLE *TtHubDeviceHandle);
VOID USBPORT_RemoveTts(_In_ PUSBPORT_DEVICE_EXTENSION FdoExtension, _Inout_ PUSBPORT_DEVICE_HANDLE HubDeviceHandle);
VOID USBPORT_MoveTts(
    _In_ PUSBPORT_DEVICE_EXTENSION FdoExtension, _Inout_ PUSBPORT_DEVICE_HANDLE OldDeviceHandle,
    _Inout_ PUSBPORT_DEVICE_HANDLE NewDeviceHandle);
VOID USBPORT_ReleaseTt(_In_ PUSBPORT_DEVICE_EXTENSION FdoExtension, _In_ PUSBPORT_ENDPOINT Endpoint);
NTSTATUS NTAPI USBPORT_InitializeRootHubTts(
    _In_ PDEVICE_OBJECT FdoDevice, _In_ PUSBPORT_DEVICE_HANDLE RootHubDeviceHandle, _In_ ULONG NumberOfPorts);
NTSTATUS NTAPI USBPORT_Initialize20Hub(
    _In_ PDEVICE_OBJECT FdoDevice, _In_ PUSBPORT_DEVICE_HANDLE HubDeviceHandle, _In_ ULONG TtCount);

/* ttclear.c */
NTSTATUS USBPORT_StartTtClear(_In_ PDEVICE_OBJECT FdoDevice);
VOID USBPORT_StopTtClear(_In_ PUSBPORT_DEVICE_EXTENSION FdoExtension);
BOOLEAN NTAPI USBPORT_QueueTtClear(_In_ PUSBPORT_ENDPOINT Endpoint);
BOOLEAN USBPORT_HasTtBuffer(_In_ PUSBPORT_ENDPOINT Endpoint);
VOID USBPORT_ClearTtOfEndpoint(_In_ PDEVICE_OBJECT FdoDevice, _In_ PUSBPORT_ENDPOINT Endpoint);

/* urb.c */
NTSTATUS NTAPI USBPORT_HandleSubmitURB(_In_ PDEVICE_OBJECT PdoDevice, _In_ PIRP Irp, _Inout_ PURB Urb);

/* userreq.c */
NTSTATUS USBPORT_HandleUserRequest(_In_ PDEVICE_OBJECT FdoDevice, _In_ PIRP Irp, _Out_ PULONG_PTR Information);
NTSTATUS USBPORT_GetLegacyName(
    _In_ PDEVICE_OBJECT FdoDevice, _In_ PIRP Irp, _In_ ULONG UserRequest, _Out_ PULONG_PTR Information);

/* usb2.c */
BOOLEAN NTAPI USBPORT_AllocateBandwidthUSB2(_In_ PDEVICE_OBJECT FdoDevice, _In_ PUSBPORT_ENDPOINT Endpoint);
VOID NTAPI USBPORT_FreeBandwidthUSB2(_In_ PDEVICE_OBJECT FdoDevice, _In_ PUSBPORT_ENDPOINT Endpoint);
VOID NTAPI USB2_InitTT(_In_ PUSB2_HC_EXTENSION HcExtension, _Out_ PUSB2_TT Tt);
VOID NTAPI USB2_InitController(_Out_ PUSB2_HC_EXTENSION HcExtension);

/* companion.c */
VOID USBPORT_ReferenceRootHubCallbackData(_Inout_opt_ PUSBPORT_ROOT_HUB_CALLBACK_DATA CallbackData);
VOID USBPORT_DereferenceRootHubCallbackData(_Inout_opt_ PUSBPORT_ROOT_HUB_CALLBACK_DATA CallbackData);
VOID NTAPI USBPORT_AddUSB1Fdo(_In_ PDEVICE_OBJECT FdoDevice);
VOID NTAPI USBPORT_AddUSB2Fdo(_In_ PDEVICE_OBJECT FdoDevice);
VOID NTAPI USBPORT_RemoveUSBxFdo(_In_ PDEVICE_OBJECT FdoDevice);
BOOLEAN NTAPI USBPORT_FindUSB2Controller(_In_ PDEVICE_OBJECT FdoDevice);
PDEVICE_RELATIONS NTAPI USBPORT_FindCompanionControllers(
    _In_ PDEVICE_OBJECT USB2FdoDevice, _In_ BOOLEAN IsObRefer, _In_ BOOLEAN IsFDOsReturned);
VOID USBPORT_DoRootHubCallback(_In_ PUSBPORT_DEVICE_EXTENSION FdoExtension);
VOID USBPORT_StartRootHub(_In_ PDEVICE_OBJECT FdoDevice);
VOID NTAPI USBPORT_SynchronizeControllersStart(_In_ PDEVICE_OBJECT FdoDevice);

/* buffer.c */
PUSBPORT_COMMON_BUFFER_HEADER NTAPI USBPORT_AllocateCommonBuffer(_In_ PDEVICE_OBJECT FdoDevice, _In_ SIZE_T BufferLength);
VOID NTAPI USBPORT_FreeCommonBuffer(_In_ PDEVICE_OBJECT FdoDevice, _In_ PUSBPORT_COMMON_BUFFER_HEADER HeaderBuffer);
VOID USBPORT_InitializeKeptBuffers(_Out_ PUSBPORT_DEVICE_EXTENSION FdoExtension);
PUSBPORT_COMMON_BUFFER_HEADER USBPORT_TakeKeptBuffer(_Inout_ PUSBPORT_DEVICE_EXTENSION FdoExtension, _In_ SIZE_T BufferLength);
VOID USBPORT_KeepCommonBuffer(_In_ PDEVICE_OBJECT FdoDevice, _Inout_ PUSBPORT_COMMON_BUFFER_HEADER HeaderBuffer);
VOID USBPORT_FreeKeptBuffers(_In_ PDEVICE_OBJECT FdoDevice, _In_ BOOLEAN IsAll);
PVOID NTAPI USBPORT_GetMappedVirtualAddress(
    _In_ ULONG PhysicalAddress, _In_ PVOID MiniPortExtension, _In_opt_ PVOID MiniPortEndpoint);

/* bounce.c */
BOOLEAN USBPORT_SetUpBounceBuffer(_Inout_ PUSBPORT_TRANSFER Transfer);
VOID USBPORT_ReleaseBounceBuffer(_Inout_ PUSBPORT_TRANSFER Transfer, _In_ ULONG ReadLength);

/* transfer.c */
USBD_STATUS NTAPI USBPORT_AllocateTransfer(
    _In_ PDEVICE_OBJECT FdoDevice, _In_ PURB Urb, _In_opt_ PUSBPORT_DEVICE_HANDLE DeviceHandle, _In_opt_ PIRP Irp,
    _In_opt_ PRKEVENT Event);
VOID USBPORT_ReleaseUrb(_Inout_ PURB Urb);
BOOLEAN USBPORT_KeepTransfer(_In_ PUSBPORT_TRANSFER Transfer);
VOID NTAPI USBPORT_FreeReusableTransfer(_In_ PUSBPORT_ENDPOINT Endpoint);

/* map.c */
VOID NTAPI USBPORT_FlushMapTransfers(_In_ PDEVICE_OBJECT FdoDevice);
VOID NTAPI USBPORT_MapTransferDpc(
    _In_ PRKDPC Dpc, _In_opt_ PVOID DeferredContext, _In_opt_ PVOID SystemArgument1, _In_opt_ PVOID SystemArgument2);
VOID USBPORT_UnmapTransfer(_Inout_ PUSBPORT_TRANSFER Transfer, _In_ ULONG FlushLength);
ULONG NTAPI USBPORT_NotifyDoubleBuffer(
    _In_ PVOID MiniPortExtension, _In_ PVOID TransferParameters, _In_ PVOID Buffer, _In_ SIZE_T Length);

/* waitwake.c */
NTSTATUS USBPORT_PdoWaitWake(_In_ PDEVICE_OBJECT PdoDevice, _In_ PIRP Irp);
VOID USBPORT_EndPdoWaitWake(_In_ PDEVICE_OBJECT FdoDevice, _In_ NTSTATUS Status);
VOID NTAPI USBPORT_CompletePdoWaitWake(_In_ PDEVICE_OBJECT FdoDevice);
NTSTATUS USBPORT_HcWake(_In_ PDEVICE_OBJECT FdoDevice, _In_ PIRP Irp);
VOID NTAPI USBPORT_DisarmHcWake(_In_ PDEVICE_OBJECT FdoDevice);
VOID NTAPI USBPORT_HcWakeDpc(
    _In_ PRKDPC Dpc, _In_opt_ PVOID DeferredContext, _In_opt_ PVOID SystemArgument1, _In_opt_ PVOID SystemArgument2);
VOID NTAPI USBPORT_HcQueueWakeDpc(_In_ PDEVICE_OBJECT FdoDevice);

/* worker.c */
VOID NTAPI USBPORT_SignalWorkerThread(_In_ PDEVICE_OBJECT FdoDevice);
VOID NTAPI USBPORT_WorkerThreadHandler(_In_ PDEVICE_OBJECT FdoDevice);
NTSTATUS NTAPI USBPORT_CreateWorkerThread(_In_ PDEVICE_OBJECT FdoDevice);
VOID NTAPI USBPORT_StopWorkerThread(_In_ PDEVICE_OBJECT FdoDevice);
