/*
 * PROJECT:     LiberNT Kernel-Mode Tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for the runtime power interface of the port drivers
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "PcTest.hpp"

static const GUID ControlCode = { 0x8c2f6e4d, 0xa075, 0x414c, { 0xad, 0x93, 0x4f, 0x50, 0x61, 0x72, 0x83, 0x61 } };
static LONG Calls;

static
NTSTATUS
NTAPI
Control(
    _In_ LPCGUID PowerControlCode,
    _In_opt_ PVOID InBuffer,
    _In_ SIZE_T InBufferSize,
    _Out_opt_ PVOID OutBuffer,
    _In_ SIZE_T OutBufferSize,
    _Out_opt_ PSIZE_T BytesReturned,
    _In_opt_ PVOID Context)
{
    UNREFERENCED_PARAMETER(PowerControlCode);
    UNREFERENCED_PARAMETER(InBuffer);
    UNREFERENCED_PARAMETER(InBufferSize);
    UNREFERENCED_PARAMETER(OutBuffer);
    UNREFERENCED_PARAMETER(OutBufferSize);
    UNREFERENCED_PARAMETER(BytesReturned);
    UNREFERENCED_PARAMETER(Context);
    InterlockedIncrement(&Calls);
    return STATUS_SUCCESS;
}

static
VOID
CheckRuntimePower(
    _In_ PDEVICE_OBJECT DeviceObject)
{
    PPORTCLSRUNTIMEPOWER Power = NULL;
    SIZE_T Returned = 77;
    ULONG Value = 5;
    PPORT Port;

    if (skip(NT_SUCCESS(PcNewPort(&Port, CLSID_PortWaveRT)), "No port\n"))
        return;
    ok_eq_hex(Port->QueryInterface(IID_IPortClsRuntimePower, reinterpret_cast<PVOID *>(&Power)), STATUS_SUCCESS);
    if (!skip(Power != NULL, "The port has no runtime power interface\n"))
    {
        Calls = 0;
        ok_eq_hex(Power->UnregisterPowerControlCallback(DeviceObject), STATUS_SUCCESS);
        ok_eq_hex(Power->RegisterPowerControlCallback(DeviceObject, NULL, NULL), STATUS_INVALID_PARAMETER);
        ok_eq_hex(Power->RegisterPowerControlCallback(DeviceObject, Control, &Calls), STATUS_SUCCESS);
        ok_eq_hex(Power->RegisterPowerControlCallback(DeviceObject, Control, NULL), STATUS_SUCCESS);

        /* The request goes to the platform, which does not know the code, and not to the callback */
        ok_eq_hex(Power->SendPowerControl(DeviceObject, &ControlCode, &Value, sizeof(Value), &Value, sizeof(Value), &Returned), STATUS_NOT_SUPPORTED);
        ok_eq_size(Returned, static_cast<SIZE_T>(0));
        ok_eq_ulong(Value, 5UL);
        ok_eq_hex(Power->SendPowerControl(DeviceObject, &ControlCode, NULL, 0, NULL, 0, NULL), STATUS_NOT_SUPPORTED);
        ok_eq_long(Calls, 0L);
        ok_eq_hex(Power->UnregisterPowerControlCallback(DeviceObject), STATUS_SUCCESS);
        ok_eq_hex(Power->UnregisterPowerControlCallback(DeviceObject), STATUS_SUCCESS);
        Power->Release();
    }
    Port->Release();
}

static
NTSTATUS
StartPower(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp,
    _In_ PRESOURCELIST ResourceList)
{
    UNREFERENCED_PARAMETER(Irp);
    UNREFERENCED_PARAMETER(ResourceList);
    CheckRuntimePower(DeviceObject);
    return STATUS_SUCCESS;
}

/* Adapter drivers use the interface while their device starts and afterwards */
START_TEST(PcRuntimePower)
{
    if (AdapterRun(StartPower))
        CheckRuntimePower(Kav.Object->DeviceObject);
    KavDelete();
}
