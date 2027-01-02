/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Relations between two power-framework devices
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <kmt_test.h>

typedef NTSTATUS (NTAPI *PADD_RELATION)(POHANDLE, PDEVICE_OBJECT, LPCGUID, ULONG);
typedef NTSTATUS (NTAPI *PREMOVE_RELATION)(POHANDLE, PDEVICE_OBJECT, LPCGUID);

static POHANDLE Handles[2];

static VOID NTAPI ActiveCallback(PVOID Context, ULONG Component)
{
    UNREFERENCED_PARAMETER(Context);
    UNREFERENCED_PARAMETER(Component);
}

static VOID NTAPI IdleConditionCallback(PVOID Context, ULONG Component)
{
    PoFxCompleteIdleCondition(*(POHANDLE *)Context, Component);
}

static VOID NTAPI IdleStateCallback(PVOID Context, ULONG Component, ULONG State)
{
    UNREFERENCED_PARAMETER(State);
    PoFxCompleteIdleState(*(POHANDLE *)Context, Component);
}

static VOID NTAPI PowerRequiredCallback(PVOID Context)
{
    PoFxReportDevicePoweredOn(*(POHANDLE *)Context);
}

static VOID NTAPI PowerNotRequiredCallback(PVOID Context)
{
    PoFxCompleteDevicePowerNotRequired(*(POHANDLE *)Context);
}

static
NTSTATUS
RegisterOne(
    _In_ PDEVICE_OBJECT Device,
    _In_ LPCGUID ComponentId,
    _In_ ULONG Index)
{
    PO_FX_COMPONENT_IDLE_STATE IdleState;
    PO_FX_DEVICE Registration;

    RtlZeroMemory(&IdleState, sizeof(IdleState));
    RtlZeroMemory(&Registration, sizeof(Registration));
    Registration.Version = PO_FX_VERSION;
    Registration.ComponentCount = 1;
    Registration.ComponentActiveConditionCallback = ActiveCallback;
    Registration.ComponentIdleConditionCallback = IdleConditionCallback;
    Registration.ComponentIdleStateCallback = IdleStateCallback;
    Registration.DevicePowerRequiredCallback = PowerRequiredCallback;
    Registration.DevicePowerNotRequiredCallback = PowerNotRequiredCallback;
    Registration.DeviceContext = &Handles[Index];
    Registration.Components[0].Id = *ComponentId;
    Registration.Components[0].IdleStateCount = 1;
    Registration.Components[0].IdleStates = &IdleState;

    return PoFxRegisterDevice(Device, &Registration, &Handles[Index]);
}

/* The physical devices under the disks and volumes of the system: devices the PnP manager enumerated and nobody registered */
static
ULONG
CollectPdos(
    _Out_writes_(Capacity) PDEVICE_OBJECT *Pdos,
    _In_ ULONG Capacity)
{
    static const GUID Classes[] =
    {
        {0x53f56307, 0xb6bf, 0x11d0, {0x94, 0xf2, 0x00, 0xa0, 0xc9, 0x1e, 0xfb, 0x8b}},
        {0x53f5630d, 0xb6bf, 0x11d0, {0x94, 0xf2, 0x00, 0xa0, 0xc9, 0x1e, 0xfb, 0x8b}},
    };
    UNICODE_STRING Link;
    PDEVICE_OBJECT Top, Pdo;
    PFILE_OBJECT FileObject;
    ULONG Count = 0, Class, Index;
    PWSTR List, Name;

    for (Class = 0; Class < RTL_NUMBER_OF(Classes); Class++)
    {
        List = NULL;
        if (!NT_SUCCESS(IoGetDeviceInterfaces(&Classes[Class], NULL, 0, &List)) || List == NULL)
            continue;

        for (Name = List; *Name != UNICODE_NULL && Count < Capacity; Name += wcslen(Name) + 1)
        {
            RtlInitUnicodeString(&Link, Name);
            if (!NT_SUCCESS(IoGetDeviceObjectPointer(&Link, FILE_READ_ATTRIBUTES, &FileObject, &Top)))
                continue;

            Pdo = IoGetDeviceAttachmentBaseRef(Top);
            ObDereferenceObject(FileObject);

            for (Index = 0; Index < Count; Index++)
            {
                if (Pdos[Index] == Pdo)
                    break;
            }
            if (Index == Count)
                Pdos[Count++] = Pdo;
            else
                ObDereferenceObject(Pdo);
        }
        ExFreePool(List);
    }

    return Count;
}

START_TEST(PoFxDeviceRelation)
{
    static const GUID First = {0x0a0a0a0a, 0x0001, 0x0001, {1, 1, 1, 1, 1, 1, 1, 1}};
    static const GUID Second = {0x0b0b0b0b, 0x0002, 0x0002, {2, 2, 2, 2, 2, 2, 2, 2}};
    UNICODE_STRING AddName = RTL_CONSTANT_STRING(L"PoFxAddDeviceRelation");
    UNICODE_STRING RemoveName = RTL_CONSTANT_STRING(L"PoFxRemoveDeviceRelation");
    PADD_RELATION pAdd = MmGetSystemRoutineAddress(&AddName);
    PREMOVE_RELATION pRemove = MmGetSystemRoutineAddress(&RemoveName);
    PDEVICE_OBJECT Pdos[8], Devices[2] = {NULL, NULL};
    PDEVICE_OBJECT Unregistered = NULL, Unenumerated = NULL;
    ULONG Count, Index, Registered = 0;
    NTSTATUS Status;

    if (!pAdd || !pRemove)
    {
        skip(FALSE, "device relation routines missing\n");
        return;
    }

    Status = IoCreateDevice(KmtDriverObject, 0, NULL, FILE_DEVICE_UNKNOWN, 0, FALSE, &Unenumerated);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return;

    Handles[0] = (POHANDLE)1;
    ok_eq_hex(RegisterOne(Unenumerated, &First, 0), STATUS_INVALID_PARAMETER);
    ok_eq_pointer(Handles[0], NULL);

    Handles[0] = Handles[1] = NULL;
    Count = CollectPdos(Pdos, RTL_NUMBER_OF(Pdos));
    for (Index = 0; Index < Count; Index++)
    {
        if (Registered < 2 && NT_SUCCESS(RegisterOne(Pdos[Index], Registered == 0 ? &First : &Second, Registered)))
            Devices[Registered++] = Pdos[Index];
        else if (Unregistered == NULL)
            Unregistered = Pdos[Index];
    }
    trace("%lu physical devices, %lu registered\n", Count, Registered);

    if (Registered != 2)
    {
        skip(FALSE, "two devices to relate are needed, %lu of %lu could be registered\n", Registered, Count);
    }
    else
    {
        ok_eq_hex(pAdd(NULL, Devices[1], &Second, 2), STATUS_INVALID_PARAMETER_1);
        ok_eq_hex(pAdd(Handles[0], NULL, &Second, 2), STATUS_INVALID_PARAMETER_2);
        ok_eq_hex(pAdd(Handles[0], Devices[0], &First, 2), STATUS_INVALID_PARAMETER_2);
        ok_eq_hex(pAdd(Handles[0], Unenumerated, &Second, 2), STATUS_INVALID_PARAMETER_2);
        if (Unregistered != NULL)
            ok_eq_hex(pAdd(Handles[0], Unregistered, &Second, 2), STATUS_INVALID_PARAMETER_2);
        ok_eq_hex(pAdd(Handles[0], Devices[1], &First, 2), STATUS_INVALID_PARAMETER_3);
        ok_eq_hex(pAdd(Handles[0], Devices[1], &Second, 1), STATUS_INVALID_PARAMETER_4);
        ok_eq_hex(pAdd(Handles[0], Devices[1], &Second, 5), STATUS_INVALID_PARAMETER_4);

        ok_eq_hex(pRemove(Handles[0], Devices[1], &Second), STATUS_INVALID_PARAMETER);

        ok_eq_hex(pAdd(Handles[0], Devices[1], &Second, 2), STATUS_SUCCESS);
        ok_eq_hex(pAdd(Handles[1], Devices[0], &First, 4), STATUS_SUCCESS);

        ok_eq_hex(pRemove(NULL, Devices[1], &Second), STATUS_INVALID_PARAMETER_1);
        ok_eq_hex(pRemove(Handles[0], NULL, &Second), STATUS_INVALID_PARAMETER_2);
        ok_eq_hex(pRemove(Handles[0], Unenumerated, &Second), STATUS_INVALID_PARAMETER_2);
        ok_eq_hex(pRemove(Handles[0], Devices[1], &First), STATUS_INVALID_PARAMETER_3);
        ok_eq_hex(pRemove(Handles[0], Devices[1], &Second), STATUS_SUCCESS);
        ok_eq_hex(pRemove(Handles[0], Devices[1], &Second), STATUS_INVALID_PARAMETER);
    }

    /* The relation the second device still holds goes with its registration */
    if (Handles[1] != NULL) PoFxUnregisterDevice(Handles[1]);
    if (Handles[0] != NULL) PoFxUnregisterDevice(Handles[0]);

    for (Index = 0; Index < Count; Index++)
        ObDereferenceObject(Pdos[Index]);
    IoDeleteDevice(Unenumerated);
}
