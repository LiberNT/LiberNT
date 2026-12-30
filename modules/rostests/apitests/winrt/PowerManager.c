/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Windows.System.Power.PowerManager activation, state and subscriptions
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "winrt_apitest.h"
#define WIDL_using_Windows_System_Power
#include <windows.system.power.h>

static LONG References = 1;

static HRESULT WINAPI
HandlerQueryInterface(IEventHandler_IInspectable *Handler, REFIID Iid, void **Out)
{
    *Out = NULL;
    if (!IsEqualIID(Iid, &IID_IUnknown) && !IsEqualIID(Iid, &IID_IAgileObject) && !IsEqualIID(Iid, &IID_IEventHandler_IInspectable))
        return E_NOINTERFACE;
    IEventHandler_IInspectable_AddRef(Handler);
    *Out = Handler;
    return S_OK;
}

static ULONG WINAPI HandlerAddRef(IEventHandler_IInspectable *Handler)
{
    return InterlockedIncrement(&References);
}

static ULONG WINAPI HandlerRelease(IEventHandler_IInspectable *Handler)
{
    return InterlockedDecrement(&References);
}

static HRESULT WINAPI HandlerInvoke(IEventHandler_IInspectable *Handler, IInspectable *Sender, IInspectable *Args)
{
    return S_OK;
}

static IEventHandler_IInspectableVtbl HandlerVtbl =
{
    HandlerQueryInterface,
    HandlerAddRef,
    HandlerRelease,
    HandlerInvoke
};

static IEventHandler_IInspectable Handler = { &HandlerVtbl };

static void
TestSubscription(IPowerManagerStatics *Power, PCSTR Name,
                 HRESULT (WINAPI *Add)(IPowerManagerStatics *, IEventHandler_IInspectable *, EventRegistrationToken *),
                 HRESULT (WINAPI *Remove)(IPowerManagerStatics *, EventRegistrationToken))
{
    EventRegistrationToken First = {0}, Second = {0};
    HRESULT hr;

    hr = Add(Power, &Handler, &First);
    ok(hr == S_OK, "%s registration returned %#lx\n", Name, hr);
    if (FAILED(hr))
        return;
    hr = Add(Power, &Handler, &Second);
    ok(hr == S_OK, "%s second registration returned %#lx\n", Name, hr);
    if (SUCCEEDED(hr))
    {
        ok(First.value != Second.value, "%s reused a live token\n", Name);
        ok(InterlockedCompareExchange(&References, 0, 0) >= 3, "%s did not retain both handlers\n", Name);
        ok(Remove(Power, Second) == S_OK, "%s second removal failed\n", Name);
        ok(Remove(Power, Second) == S_OK, "%s repeated removal failed\n", Name);
    }
    ok(Remove(Power, First) == S_OK, "%s first removal failed\n", Name);
}

static void
TestFactory(IPowerManagerStatics *Power)
{
    IActivationFactory *Factory = NULL;
    IInspectable *Instance = NULL;
    IUnknown *Agile = NULL;
    TrustLevel Trust = FullTrust;
    HSTRING Name = NULL;
    BOOL HasFactory = FALSE, HasStatics = FALSE;
    ULONG Count = 0;
    IID *Ids = NULL;
    HRESULT hr;

    hr = IPowerManagerStatics_GetRuntimeClassName(Power, &Name);
    ok(hr == E_ILLEGAL_METHOD_CALL && !Name, "GetRuntimeClassName returned %#lx, %p\n", hr, Name);
    WindowsDeleteString(Name);
    hr = IPowerManagerStatics_GetTrustLevel(Power, &Trust);
    ok(hr == S_OK && Trust == BaseTrust, "GetTrustLevel returned %#lx, %d\n", hr, Trust);
    hr = IPowerManagerStatics_GetIids(Power, &Count, &Ids);
    ok(hr == S_OK && Count >= 2 && Ids, "GetIids returned %#lx, %lu\n", hr, Count);
    if (hr == S_OK && Ids)
    {
        for (ULONG i = 0; i < Count; ++i)
        {
            IUnknown *Interface = NULL;

            if (IsEqualIID(&Ids[i], &IID_IActivationFactory))
                HasFactory = TRUE;
            if (IsEqualIID(&Ids[i], &IID_IPowerManagerStatics))
                HasStatics = TRUE;
            hr = IPowerManagerStatics_QueryInterface(Power, &Ids[i], (void **)&Interface);
            ok(hr == S_OK && Interface, "QueryInterface(%s) returned %#lx, %p\n", wine_dbgstr_guid(&Ids[i]), hr, Interface);
            if (Interface)
                IUnknown_Release(Interface);
        }
        ok(HasFactory, "GetIids did not report IActivationFactory\n");
        ok(HasStatics, "GetIids did not report IPowerManagerStatics\n");
    }
    CoTaskMemFree(Ids);
    hr = IPowerManagerStatics_QueryInterface(Power, &IID_IAgileObject, (void **)&Agile);
    ok(hr == S_OK, "IAgileObject returned %#lx\n", hr);
    if (Agile)
        IUnknown_Release(Agile);
    hr = IPowerManagerStatics_QueryInterface(Power, &IID_IActivationFactory, (void **)&Factory);
    ok(hr == S_OK, "IActivationFactory returned %#lx\n", hr);
    if (Factory)
    {
        hr = IActivationFactory_ActivateInstance(Factory, &Instance);
        ok(hr == E_NOTIMPL && !Instance, "ActivateInstance returned %#lx, %p\n", hr, Instance);
        if (Instance)
            IInspectable_Release(Instance);
        IActivationFactory_Release(Factory);
    }
}

START_TEST(PowerManager)
{
    IPowerManagerStatics *Power = NULL;
    SYSTEM_POWER_STATUS Status;
    EnergySaverStatus Saver = EnergySaverStatus_Off;
    BatteryStatus Battery = BatteryStatus_Charging;
    PowerSupplyStatus Supply = PowerSupplyStatus_NotPresent;
    INT32 Percent = -1;
    TimeSpan Time = { -1 };
    HRESULT hr;

    hr = RoInitialize(RO_INIT_MULTITHREADED);
    ok(SUCCEEDED(hr), "RoInitialize returned %#lx\n", hr);
    if (FAILED(hr))
        return;
    hr = GetFactory(RuntimeClass_Windows_System_Power_PowerManager, &IID_IPowerManagerStatics, (void **)&Power);
    ok(hr == S_OK && Power, "PowerManager returned %#lx, %p\n", hr, Power);
    if (!Power)
    {
        RoUninitialize();
        return;
    }
    TestFactory(Power);
    hr = IPowerManagerStatics_get_EnergySaverStatus(Power, &Saver);
    ok(hr == S_OK && Saver >= EnergySaverStatus_Disabled && Saver <= EnergySaverStatus_On, "Saver hr %#lx, %d\n", hr, Saver);
    hr = IPowerManagerStatics_get_BatteryStatus(Power, &Battery);
    ok(hr == S_OK && Battery >= BatteryStatus_NotPresent && Battery <= BatteryStatus_Charging, "Battery hr %#lx, %d\n", hr, Battery);
    hr = IPowerManagerStatics_get_PowerSupplyStatus(Power, &Supply);
    ok(hr == S_OK && Supply >= PowerSupplyStatus_NotPresent && Supply <= PowerSupplyStatus_Adequate, "Supply hr %#lx, %d\n", hr, Supply);
    hr = IPowerManagerStatics_get_RemainingChargePercent(Power, &Percent);
    ok(hr == S_OK && Percent >= 0 && Percent <= 100, "Charge hr %#lx, %d\n", hr, Percent);
    hr = IPowerManagerStatics_get_RemainingDischargeTime(Power, &Time);
    ok(hr == S_OK && Time.Duration >= 0, "Discharge time hr %#lx, %I64d\n", hr, Time.Duration);
    if (GetSystemPowerStatus(&Status) && Status.BatteryFlag == BATTERY_FLAG_NO_BATTERY && Status.ACLineStatus == AC_LINE_ONLINE)
    {
        ok(Battery == BatteryStatus_NotPresent, "Battery %d without a battery\n", Battery);
        ok(Supply == PowerSupplyStatus_Adequate, "Supply %d on AC\n", Supply);
        ok(Percent == 100, "Charge %d without a battery\n", Percent);
        ok(Time.Duration == MAXLONGLONG, "Discharge time %I64d without a battery\n", Time.Duration);
        if (!Status.SystemStatusFlag)
            ok(Saver == EnergySaverStatus_Disabled, "Saver %d on AC\n", Saver);
    }
#define CHECK_EVENT(Name) TestSubscription(Power, #Name, Power->lpVtbl->add_##Name##Changed, Power->lpVtbl->remove_##Name##Changed)
    CHECK_EVENT(EnergySaverStatus);
    CHECK_EVENT(BatteryStatus);
    CHECK_EVENT(PowerSupplyStatus);
    CHECK_EVENT(RemainingChargePercent);
    CHECK_EVENT(RemainingDischargeTime);
#undef CHECK_EVENT
    IPowerManagerStatics_Release(Power);
    RoUninitialize();
}
