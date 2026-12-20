/*
 * PROJECT:     LiberNT DirectX Graphics Kernel
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     GRAPHICSPOWER interface for shared power components
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "dxgkrnl_private.h"
#include "sharedpower_core.h"
#include <initguid.h>

DEFINE_GUID(GUID_DEVINTERFACE_GRAPHICSPOWER, 0xea5c6870, 0xe93c, 0x4588, 0xbe, 0xf1, 0xfe, 0xc4, 0x2f, 0xc9, 0x42, 0x9a);

C_ASSERT(DXGK_SHAREDPOWER_INPUT_SIZE_1_0 ==
         FIELD_OFFSET(DXGK_GRAPHICSPOWER_REGISTER_INPUT_V_1_2, FStateNotificationCb));
C_ASSERT(DXGK_SHAREDPOWER_INPUT_SIZE_1_1 ==
         FIELD_OFFSET(DXGK_GRAPHICSPOWER_REGISTER_INPUT_V_1_2, InitialComponentStateCb));
C_ASSERT(DXGK_SHAREDPOWER_INPUT_SIZE_1_2 == sizeof(DXGK_GRAPHICSPOWER_REGISTER_INPUT_V_1_2));
C_ASSERT(DXGK_SHAREDPOWER_OUTPUT_SIZE == sizeof(DXGK_GRAPHICSPOWER_REGISTER_OUTPUT));
C_ASSERT(DXGK_SHAREDPOWER_VERSION_1_0 == DXGK_GRAPHICSPOWER_VERSION_1_0);
C_ASSERT(DXGK_SHAREDPOWER_VERSION_1_2 == DXGK_GRAPHICSPOWER_VERSION_1_2);

typedef struct _DXGKP_SHARED_POWER_REGISTRATION
{
    LIST_ENTRY ListEntry;
    PVOID PrivateHandle;
    PDXGK_POWER_NOTIFICATION PowerNotificationCb;
    PDXGK_REMOVAL_NOTIFICATION RemovalNotificationCb;
    PDXGK_FSTATE_NOTIFICATION FStateNotificationCb;
    ULONG ComponentCount;
    BOOLEAN Active[ANYSIZE_ARRAY];
} DXGKP_SHARED_POWER_REGISTRATION, *PDXGKP_SHARED_POWER_REGISTRATION;

static BOOLEAN
DxgkpIsSharedPowerComponent(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ ULONG Component)
{
    return Component < Adapter->PowerComponentCount &&
           Adapter->PowerComponents[Component].Info.ComponentMapping.ComponentType ==
               DXGK_POWER_COMPONENT_SHARED;
}

static PDXGKP_SHARED_POWER_REGISTRATION
DxgkpFindSharedPowerRegistrationLocked(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ PVOID PrivateHandle)
{
    PLIST_ENTRY Entry;

    ASSERT(KeGetCurrentIrql() == DISPATCH_LEVEL);

    for (Entry = Adapter->SharedPowerRegistrations.Flink;
         Entry != &Adapter->SharedPowerRegistrations;
         Entry = Entry->Flink)
    {
        PDXGKP_SHARED_POWER_REGISTRATION Registration =
            CONTAINING_RECORD(Entry, DXGKP_SHARED_POWER_REGISTRATION, ListEntry);

        if (Registration->PrivateHandle == PrivateHandle)
            return Registration;
    }
    return NULL;
}

static VOID
DxgkpIdleSharedPowerRegistrationLocked(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _Inout_ PDXGKP_SHARED_POWER_REGISTRATION Registration)
{
    ULONG Component;

    ASSERT(KeGetCurrentIrql() == DISPATCH_LEVEL);
    ASSERT(Registration->ComponentCount == Adapter->PowerComponentCount);

    for (Component = 0; Component < Registration->ComponentCount; ++Component)
    {
        if (!Registration->Active[Component])
            continue;
        ASSERT(DxgkpIsSharedPowerComponent(Adapter, Component));
        Registration->Active[Component] = FALSE;
        if (Adapter->PoFxHandle != NULL)
            PoFxIdleComponent(Adapter->PoFxHandle, Component, 0);
    }
}

static NTSTATUS
DxgkpSetSharedPowerComponentState(
    _In_ PVOID DeviceHandle,
    _In_ PVOID PrivateHandle,
    _In_ ULONG ComponentIndex,
    _In_ BOOLEAN Active)
{
    PDXGKRNL_ADAPTER Adapter = (PDXGKRNL_ADAPTER)DeviceHandle;
    PDXGKP_SHARED_POWER_REGISTRATION Registration;
    NTSTATUS Status = STATUS_INVALID_PARAMETER;
    KIRQL OldIrql;

    ASSERT(KeGetCurrentIrql() <= APC_LEVEL);

    if (!DxgkReferenceAdapterObject(Adapter))
        return STATUS_DEVICE_REMOVED;

    KeAcquireSpinLock(&Adapter->SharedPowerLock, &OldIrql);
    if (!Adapter->SharedPowerOpen)
    {
        Status = STATUS_DEVICE_REMOVED;
    }
    /* TODO: map the HIWORD physical adapter index of a linked adapter */
    else if (HIWORD(ComponentIndex) == 0 &&
             DxgkpIsSharedPowerComponent(Adapter, LOWORD(ComponentIndex)))
    {
        Registration = DxgkpFindSharedPowerRegistrationLocked(Adapter, PrivateHandle);
        if (Registration != NULL)
        {
            ULONG Component = LOWORD(ComponentIndex);

            ASSERT(Component < Registration->ComponentCount);
            if (Registration->Active[Component] != Active)
            {
                Registration->Active[Component] = Active;
                ASSERT(Adapter->PoFxHandle != NULL);
                if (Active)
                    PoFxActivateComponent(Adapter->PoFxHandle, Component, 0);
                else
                    PoFxIdleComponent(Adapter->PoFxHandle, Component, 0);
            }
            Status = STATUS_SUCCESS;
        }
    }
    KeReleaseSpinLock(&Adapter->SharedPowerLock, OldIrql);

    DxgkDereferenceAdapter(Adapter);
    return Status;
}

static NTSTATUS
DxgkpUnregisterSharedPower(
    _In_ PVOID DeviceHandle,
    _In_ PVOID PrivateHandle)
{
    PDXGKRNL_ADAPTER Adapter = (PDXGKRNL_ADAPTER)DeviceHandle;
    PDXGKP_SHARED_POWER_REGISTRATION Registration = NULL;
    KIRQL OldIrql;

    ASSERT(KeGetCurrentIrql() <= APC_LEVEL);

    if (!DxgkReferenceAdapterObject(Adapter))
        return STATUS_DEVICE_REMOVED;

    KeAcquireSpinLock(&Adapter->SharedPowerLock, &OldIrql);
    if (Adapter->SharedPowerOpen)
    {
        Registration = DxgkpFindSharedPowerRegistrationLocked(Adapter, PrivateHandle);
        if (Registration != NULL)
        {
            DxgkpIdleSharedPowerRegistrationLocked(Adapter, Registration);
            RemoveEntryList(&Registration->ListEntry);
        }
    }
    KeReleaseSpinLock(&Adapter->SharedPowerLock, OldIrql);

    DxgkDereferenceAdapter(Adapter);

    if (Registration == NULL)
        return STATUS_INVALID_PARAMETER;
    ExFreePoolWithTag(Registration, DXGKRNL_POOL_TAG);
    return STATUS_SUCCESS;
}

VOID
DxgkpSharedPowerRegisterInterface(
    _In_ PDXGKRNL_ADAPTER Adapter)
{
    ULONG Component;
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(Adapter->GraphicsPowerInterfaceName.Buffer == NULL);
    ASSERT(!Adapter->GraphicsPowerInterfaceEnabled);

    for (Component = 0; Component < Adapter->PowerComponentCount; ++Component)
    {
        if (DxgkpIsSharedPowerComponent(Adapter, Component))
            break;
    }
    if (Component == Adapter->PowerComponentCount)
        return;

    Status = IoRegisterDeviceInterface(Adapter->PhysicalDeviceObject,
                                       &GUID_DEVINTERFACE_GRAPHICSPOWER,
                                       NULL,
                                       &Adapter->GraphicsPowerInterfaceName);
    if (!NT_SUCCESS(Status))
    {
        /* FIXME: Windows fails power management initialisation here */
        DXGKRNL_ERR("PoFx: GRAPHICSPOWER interface registration failed 0x%08lX\n", Status);
        RtlInitUnicodeString(&Adapter->GraphicsPowerInterfaceName, NULL);
    }
}

VOID
DxgkpSharedPowerArmInterfaceLocked(
    _In_ PDXGKRNL_ADAPTER Adapter)
{
    PAGED_CODE();
    ASSERT(Adapter->AdapterMutex.Header.SignalState <= 0);
    ASSERT(Adapter->State == DxgkAdapterStateStarted);
    ASSERT(!Adapter->GraphicsPowerInterfacePending);

    if (Adapter->GraphicsPowerInterfaceName.Buffer == NULL || Adapter->PoFxHandle == NULL)
        return;
    ASSERT(!Adapter->GraphicsPowerInterfaceEnabled);
    Adapter->GraphicsPowerInterfacePending = TRUE;
}

/* Announced once the first hot-plug pass has read the children, as Windows announces it only after the adapter start. */
VOID
DxgkpSharedPowerEnableInterface(
    _In_ PDXGKRNL_ADAPTER Adapter)
{
    NTSTATUS Status;
    KIRQL OldIrql;

    PAGED_CODE();

    (VOID)KeWaitForSingleObject(&Adapter->AdapterMutex, Executive, KernelMode, FALSE, NULL);
    if (!Adapter->GraphicsPowerInterfacePending || Adapter->State != DxgkAdapterStateStarted)
    {
        KeReleaseMutex(&Adapter->AdapterMutex, FALSE);
        return;
    }
    Adapter->GraphicsPowerInterfacePending = FALSE;
    ASSERT(Adapter->GraphicsPowerInterfaceName.Buffer != NULL);
    ASSERT(Adapter->PoFxHandle != NULL);
    ASSERT(!Adapter->GraphicsPowerInterfaceEnabled);

    KeAcquireSpinLock(&Adapter->SharedPowerLock, &OldIrql);
    ASSERT(!Adapter->SharedPowerOpen);
    ASSERT(IsListEmpty(&Adapter->SharedPowerRegistrations));
    Adapter->SharedPowerOpen = TRUE;
    KeReleaseSpinLock(&Adapter->SharedPowerLock, OldIrql);

    Status = IoSetDeviceInterfaceState(&Adapter->GraphicsPowerInterfaceName, TRUE);
    if (NT_SUCCESS(Status))
        Adapter->GraphicsPowerInterfaceEnabled = TRUE;
    else
        DXGKRNL_WARN("PoFx: GRAPHICSPOWER interface enable failed 0x%08lX\n", Status);
    KeReleaseMutex(&Adapter->AdapterMutex, FALSE);
}

VOID
DxgkpSharedPowerShutdown(
    _In_ PDXGKRNL_ADAPTER Adapter)
{
    LIST_ENTRY Removed;
    KIRQL OldIrql;

    PAGED_CODE();

    (VOID)KeWaitForSingleObject(&Adapter->AdapterMutex, Executive, KernelMode, FALSE, NULL);
    Adapter->GraphicsPowerInterfacePending = FALSE;
    if (Adapter->GraphicsPowerInterfaceEnabled)
    {
        NTSTATUS Status = IoSetDeviceInterfaceState(&Adapter->GraphicsPowerInterfaceName, FALSE);

        if (!NT_SUCCESS(Status))
            DXGKRNL_WARN("PoFx: GRAPHICSPOWER interface disable failed 0x%08lX\n", Status);
        Adapter->GraphicsPowerInterfaceEnabled = FALSE;
    }
    if (Adapter->GraphicsPowerInterfaceName.Buffer != NULL)
    {
        RtlFreeUnicodeString(&Adapter->GraphicsPowerInterfaceName);
        RtlInitUnicodeString(&Adapter->GraphicsPowerInterfaceName, NULL);
    }
    KeReleaseMutex(&Adapter->AdapterMutex, FALSE);

    InitializeListHead(&Removed);
    KeAcquireSpinLock(&Adapter->SharedPowerLock, &OldIrql);
    Adapter->SharedPowerOpen = FALSE;
    while (!IsListEmpty(&Adapter->SharedPowerRegistrations))
    {
        PDXGKP_SHARED_POWER_REGISTRATION Registration =
            CONTAINING_RECORD(RemoveHeadList(&Adapter->SharedPowerRegistrations),
                              DXGKP_SHARED_POWER_REGISTRATION, ListEntry);

        DxgkpIdleSharedPowerRegistrationLocked(Adapter, Registration);
        InsertTailList(&Removed, &Registration->ListEntry);
    }
    KeReleaseSpinLock(&Adapter->SharedPowerLock, OldIrql);

    while (!IsListEmpty(&Removed))
    {
        PDXGKP_SHARED_POWER_REGISTRATION Registration =
            CONTAINING_RECORD(RemoveHeadList(&Removed),
                              DXGKP_SHARED_POWER_REGISTRATION, ListEntry);

        ASSERT(Registration->RemovalNotificationCb != NULL);
        Registration->RemovalNotificationCb(Adapter, Registration->PrivateHandle);
        ExFreePoolWithTag(Registration, DXGKRNL_POOL_TAG);
    }
}

VOID
DxgkpSharedPowerNotifyFState(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ ULONG Component,
    _In_ ULONG FState,
    _In_ BOOLEAN PreNotification)
{
    PLIST_ENTRY Entry;
    KIRQL OldIrql;

    ASSERT(KeGetCurrentIrql() <= DISPATCH_LEVEL);

    if (!DxgkpIsSharedPowerComponent(Adapter, Component))
        return;

    KeAcquireSpinLock(&Adapter->SharedPowerLock, &OldIrql);
    if (Adapter->SharedPowerOpen)
    {
        for (Entry = Adapter->SharedPowerRegistrations.Flink;
             Entry != &Adapter->SharedPowerRegistrations;
             Entry = Entry->Flink)
        {
            PDXGKP_SHARED_POWER_REGISTRATION Registration =
                CONTAINING_RECORD(Entry, DXGKP_SHARED_POWER_REGISTRATION, ListEntry);

            if (Registration->FStateNotificationCb != NULL)
            {
                Registration->FStateNotificationCb(Adapter, Component, FState,
                                                   PreNotification,
                                                   Registration->PrivateHandle);
            }
        }
    }
    KeReleaseSpinLock(&Adapter->SharedPowerLock, OldIrql);
}

NTSTATUS
DxgkpSharedPowerRegister(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _Inout_ PIRP Irp)
{
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    PDXGK_GRAPHICSPOWER_REGISTER_INPUT_V_1_2 Input =
        Stack->Parameters.DeviceIoControl.Type3InputBuffer;
    PDXGK_GRAPHICSPOWER_REGISTER_OUTPUT Output = Irp->UserBuffer;
    DXGK_SHAREDPOWER_REGISTER_REQUEST Request;
    PDXGKP_SHARED_POWER_REGISTRATION Registration;
    PDXGK_INITIAL_COMPONENT_STATE InitialComponentStateCb = NULL;
    ULONG ComponentCount;
    ULONG Component;
    NTSTATUS Status;
    KIRQL OldIrql;

    PAGED_CODE();
    ASSERT(Stack->MajorFunction == IRP_MJ_INTERNAL_DEVICE_CONTROL);
    ASSERT(Irp->RequestorMode == KernelMode);

    Irp->IoStatus.Information = 0;

    RtlZeroMemory(&Request, sizeof(Request));
    Request.InputLength = Stack->Parameters.DeviceIoControl.InputBufferLength;
    Request.InputPresent = (Input != NULL);
    Request.OutputLength = Stack->Parameters.DeviceIoControl.OutputBufferLength;
    Request.OutputPresent = (Output != NULL);
    if (Request.InputPresent && Request.InputLength >= DXGK_SHAREDPOWER_INPUT_SIZE_1_0)
    {
        Request.Version = Input->Version;
        Request.PrivateHandlePresent = (Input->PrivateHandle != NULL);
        Request.RemovalCallbackPresent = (Input->RemovalNotificationCb != NULL);
    }
    Status = DxgkSharedPowerValidateRegister(&Request);
    if (!NT_SUCCESS(Status))
        return Status;

    if (Input->Version >= DXGK_SHAREDPOWER_VERSION_1_2)
        InitialComponentStateCb = Input->InitialComponentStateCb;

    if (!DxgkReferenceAdapterObject(Adapter))
        return STATUS_DEVICE_REMOVED;

    ComponentCount = Adapter->PowerComponentCount;
    Registration = ExAllocatePoolZero(NonPagedPool,
                                      FIELD_OFFSET(DXGKP_SHARED_POWER_REGISTRATION, Active) +
                                          (ComponentCount != 0 ? ComponentCount : 1) * sizeof(BOOLEAN),
                                      DXGKRNL_POOL_TAG);
    if (Registration == NULL)
    {
        DxgkDereferenceAdapter(Adapter);
        return STATUS_NO_MEMORY;
    }
    Registration->PrivateHandle = Input->PrivateHandle;
    /* TODO: call PowerNotificationCb around graphics device power transitions */
    Registration->PowerNotificationCb = Input->PowerNotificationCb;
    Registration->RemovalNotificationCb = Input->RemovalNotificationCb;
    if (Input->Version > DXGK_SHAREDPOWER_VERSION_1_0)
        Registration->FStateNotificationCb = Input->FStateNotificationCb;
    Registration->ComponentCount = ComponentCount;

    KeAcquireSpinLock(&Adapter->SharedPowerLock, &OldIrql);
    if (!Adapter->SharedPowerOpen || Adapter->PowerComponentCount != ComponentCount)
    {
        Status = STATUS_DEVICE_REMOVED;
    }
    else if (DxgkpFindSharedPowerRegistrationLocked(Adapter, Input->PrivateHandle) != NULL)
    {
        Status = STATUS_ALREADY_REGISTERED;
    }
    else
    {
        InsertTailList(&Adapter->SharedPowerRegistrations, &Registration->ListEntry);
        for (Component = 0; InitialComponentStateCb != NULL && Component < ComponentCount; ++Component)
        {
            const DXGK_POWER_RUNTIME_COMPONENT *Info;

            if (!DxgkpIsSharedPowerComponent(Adapter, Component))
                continue;
            Info = &Adapter->PowerComponents[Component].Info;
            InitialComponentStateCb(Adapter,
                                    Registration->PrivateHandle,
                                    Component,
                                    !Info->Flags.ActiveInD3,
                                    (UINT)InterlockedCompareExchange(
                                        &Adapter->PowerComponents[Component].LastFState, 0, 0),
                                    Info->ComponentGuid,
                                    Info->ComponentMapping.SharedDesc.SharedType);
            ASSERT(KeGetCurrentIrql() == DISPATCH_LEVEL);
        }
        Registration = NULL;
        Status = STATUS_SUCCESS;
    }
    KeReleaseSpinLock(&Adapter->SharedPowerLock, OldIrql);

    if (Registration != NULL)
        ExFreePoolWithTag(Registration, DXGKRNL_POOL_TAG);

    if (NT_SUCCESS(Status))
    {
        Output->DeviceHandle = Adapter;
        Output->InitialGrfxPowerState =
            (Adapter->DevicePowerState == PowerDeviceD0) ? PowerDeviceD0 : PowerDeviceD3;
        Output->SetSharedPowerComponentStateCb = DxgkpSetSharedPowerComponentState;
        Output->UnregisterCb = DxgkpUnregisterSharedPower;
        Irp->IoStatus.Information = sizeof(*Output);
        DXGKRNL_INFO("PoFx: shared power driver %p registered\n", Input->PrivateHandle);
    }

    DxgkDereferenceAdapter(Adapter);
    return Status;
}
