/*
 * PROJECT:     LiberNT Windows Runtime
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Windows.System.Power.PowerManager
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#define CONST_VTABLE
#include <initguid.h>
#include <windef.h>
#include <winbase.h>
#include <winuser.h>
#include <winreg.h>
#include <powrprof.h>
#include <objbase.h>
#include <roapi.h>
#include <winstring.h>
#define WIDL_using_Windows_Foundation
#define WIDL_using_Windows_System_Power
#include <windows.system.power.h>

static const GUID AcDcPowerSource = {0x5d3e9a59, 0xe9d5, 0x4b00, {0xa6, 0xbd, 0xff, 0x34, 0xff, 0x51, 0x65, 0x48}};
static const GUID BatteryPercentageRemaining = {0xa7ad8041, 0xb45a, 0x4cae, {0x87, 0xa3, 0xee, 0xcb, 0xb4, 0x68, 0xa9, 0xe1}};

typedef enum
{
    Saver,
    Battery,
    Supply,
    Charge,
    DischargeTime
} POWER_PROPERTY;

static HRESULT
ReadProperty(POWER_PROPERTY Property, LONGLONG *Value)
{
    SYSTEM_POWER_STATUS Power;
    SYSTEM_BATTERY_STATE State;
    NTSTATUS Status;

    if (Property == Saver)
    {
        if (!GetSystemPowerStatus(&Power))
        {
            HRESULT hr = HRESULT_FROM_WIN32(GetLastError());
            return FAILED(hr) ? hr : E_FAIL;
        }
        if (Power.SystemStatusFlag)
            *Value = EnergySaverStatus_On;
        else if (Power.ACLineStatus == AC_LINE_ONLINE || Power.BatteryFlag == BATTERY_FLAG_NO_BATTERY)
            *Value = EnergySaverStatus_Disabled;
        else
            *Value = EnergySaverStatus_Off;
        return S_OK;
    }

    Status = CallNtPowerInformation(SystemBatteryState, NULL, 0, &State, sizeof(State));
    if (Status < 0)
        return HRESULT_FROM_NT(Status);

    switch (Property)
    {
        case Battery:
            if (!State.BatteryPresent)
                *Value = BatteryStatus_NotPresent;
            else if (State.Discharging)
                *Value = BatteryStatus_Discharging;
            else if (State.Charging)
                *Value = BatteryStatus_Charging;
            else
                *Value = BatteryStatus_Idle;
            break;

        case Supply:
            if (!State.AcOnLine)
                *Value = PowerSupplyStatus_NotPresent;
            else
                *Value = State.Discharging ? PowerSupplyStatus_Inadequate : PowerSupplyStatus_Adequate;
            break;

        case Charge:
            if (!State.BatteryPresent)
                *Value = 100;
            else if (!State.MaxCapacity)
                return HRESULT_FROM_WIN32(ERROR_NO_DATA);
            else
                *Value = (100ULL * min(State.MaxCapacity, State.RemainingCapacity) + State.MaxCapacity / 2) / State.MaxCapacity;
            break;

        case DischargeTime:
            if (!State.BatteryPresent || !State.Discharging || State.EstimatedTime == BATTERY_LIFE_UNKNOWN)
                *Value = MAXLONGLONG;
            else
                *Value = State.EstimatedTime * 10000000LL;
            break;

        default:
            return E_INVALIDARG;
    }
    return S_OK;
}

typedef struct _SUBSCRIPTION
{
    struct _SUBSCRIPTION *Next;
    ULONG_PTR Id;
    POWER_PROPERTY Property;
    IAgileReference *Handler;
    HPOWERNOTIFY SourceNotify;
    HPOWERNOTIFY SettingNotify;
    LONGLONG LastValue;
} SUBSCRIPTION;

static SRWLOCK SubscriptionLock = SRWLOCK_INIT;
static SUBSCRIPTION *Subscriptions;
static ULONG_PTR NextId;

static ULONG WINAPI
PowerChanged(PVOID Context, ULONG Type, PVOID Setting)
{
    SUBSCRIPTION *Entry;
    IAgileReference *Reference = NULL;
    IEventHandler_IInspectable *Handler;
    LONGLONG Value;
    HRESULT hr;

    AcquireSRWLockExclusive(&SubscriptionLock);
    for (Entry = Subscriptions; Entry; Entry = Entry->Next)
    {
        if (Entry->Id != (ULONG_PTR)Context)
            continue;
        if (SUCCEEDED(ReadProperty(Entry->Property, &Value)) && Entry->LastValue != Value)
        {
            Entry->LastValue = Value;
            Reference = Entry->Handler;
            IAgileReference_AddRef(Reference);
        }
        break;
    }
    ReleaseSRWLockExclusive(&SubscriptionLock);

    if (Reference)
    {
        hr = RoInitialize(RO_INIT_MULTITHREADED);
        if (SUCCEEDED(hr))
        {
            if (SUCCEEDED(IAgileReference_Resolve(Reference, &IID_IEventHandler_IInspectable, (void **)&Handler)))
            {
                IEventHandler_IInspectable_Invoke(Handler, NULL, NULL);
                IEventHandler_IInspectable_Release(Handler);
            }
            RoUninitialize();
        }
        IAgileReference_Release(Reference);
    }
    return ERROR_SUCCESS;
}

static void
FreeSubscription(SUBSCRIPTION *Entry)
{
    if (Entry->SettingNotify)
        PowerSettingUnregisterNotification(Entry->SettingNotify);
    if (Entry->SourceNotify)
        PowerSettingUnregisterNotification(Entry->SourceNotify);
    if (Entry->Handler)
        IAgileReference_Release(Entry->Handler);
    HeapFree(GetProcessHeap(), 0, Entry);
}

static HRESULT
Subscribe(POWER_PROPERTY Property, IEventHandler_IInspectable *Handler, EventRegistrationToken *Token)
{
    DEVICE_NOTIFY_SUBSCRIBE_PARAMETERS Callback;
    SUBSCRIPTION *Entry;
    DWORD Error;
    HRESULT hr;

    if (!Handler || !Token)
        return E_POINTER;
    Token->value = 0;
    Entry = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*Entry));
    if (!Entry)
        return E_OUTOFMEMORY;
    Entry->Property = Property;
    hr = RoGetAgileReference(AGILEREFERENCE_DEFAULT, &IID_IEventHandler_IInspectable, (IUnknown *)Handler, &Entry->Handler);
    if (FAILED(hr))
        goto Failed;

    AcquireSRWLockExclusive(&SubscriptionLock);
    if (NextId != MAXULONG_PTR)
        Entry->Id = ++NextId;
    ReleaseSRWLockExclusive(&SubscriptionLock);
    if (!Entry->Id)
    {
        hr = E_OUTOFMEMORY;
        goto Failed;
    }

    Callback.Callback = PowerChanged;
    Callback.Context = (PVOID)Entry->Id;
    Error = PowerSettingRegisterNotification(&AcDcPowerSource, DEVICE_NOTIFY_CALLBACK, &Callback, &Entry->SourceNotify);
    if (Error == ERROR_SUCCESS)
    {
        const GUID *Setting = Property == Saver ? &GUID_POWER_SAVING_STATUS : &BatteryPercentageRemaining;

        Error = PowerSettingRegisterNotification(Setting, DEVICE_NOTIFY_CALLBACK, &Callback, &Entry->SettingNotify);
    }
    if (Error != ERROR_SUCCESS)
    {
        hr = HRESULT_FROM_WIN32(Error);
        goto Failed;
    }

    AcquireSRWLockExclusive(&SubscriptionLock);
    hr = ReadProperty(Property, &Entry->LastValue);
    if (SUCCEEDED(hr))
    {
        Entry->Next = Subscriptions;
        Subscriptions = Entry;
        Token->value = Entry->Id;
    }
    ReleaseSRWLockExclusive(&SubscriptionLock);
    if (SUCCEEDED(hr))
        return S_OK;

Failed:
    FreeSubscription(Entry);
    return hr;
}

static HRESULT
Unsubscribe(POWER_PROPERTY Property, EventRegistrationToken Token)
{
    SUBSCRIPTION **Link, *Entry = NULL;

    AcquireSRWLockExclusive(&SubscriptionLock);
    for (Link = &Subscriptions; *Link; Link = &(*Link)->Next)
    {
        if ((*Link)->Property == Property && (*Link)->Id == (ULONGLONG)Token.value)
        {
            Entry = *Link;
            *Link = Entry->Next;
            break;
        }
    }
    ReleaseSRWLockExclusive(&SubscriptionLock);
    if (Entry)
        FreeSubscription(Entry);
    return S_OK;
}

static IActivationFactory Factory;
static IPowerManagerStatics PowerManager;
static LONG References = 1;

static ULONG WINAPI
FactoryAddRef(IActivationFactory *This)
{
    return InterlockedIncrement(&References);
}

static ULONG WINAPI
FactoryRelease(IActivationFactory *This)
{
    return InterlockedDecrement(&References);
}

static HRESULT WINAPI
FactoryQueryInterface(IActivationFactory *This, REFIID Iid, void **Out)
{
    if (!Out)
        return E_POINTER;
    *Out = NULL;
    if (IsEqualIID(Iid, &IID_IUnknown) || IsEqualIID(Iid, &IID_IInspectable) ||
        IsEqualIID(Iid, &IID_IAgileObject) || IsEqualIID(Iid, &IID_IActivationFactory))
        *Out = This;
    else if (IsEqualIID(Iid, &IID_IPowerManagerStatics))
        *Out = &PowerManager;
    else
        return E_NOINTERFACE;
    FactoryAddRef(This);
    return S_OK;
}

static HRESULT WINAPI
FactoryGetIids(IActivationFactory *This, ULONG *Count, IID **Ids)
{
    if (!Count || !Ids)
        return E_POINTER;
    *Count = 0;
    *Ids = CoTaskMemAlloc(2 * sizeof(IID));
    if (!*Ids)
        return E_OUTOFMEMORY;
    (*Ids)[0] = IID_IActivationFactory;
    (*Ids)[1] = IID_IPowerManagerStatics;
    *Count = 2;
    return S_OK;
}

static HRESULT WINAPI
FactoryGetRuntimeClassName(IActivationFactory *This, HSTRING *Name)
{
    if (!Name)
        return E_POINTER;
    *Name = NULL;
    return E_ILLEGAL_METHOD_CALL;
}

static HRESULT WINAPI
FactoryGetTrustLevel(IActivationFactory *This, TrustLevel *Trust)
{
    if (!Trust)
        return E_POINTER;
    *Trust = BaseTrust;
    return S_OK;
}

static HRESULT WINAPI
FactoryActivateInstance(IActivationFactory *This, IInspectable **Instance)
{
    if (!Instance)
        return E_POINTER;
    *Instance = NULL;
    return E_NOTIMPL;
}

static const IActivationFactoryVtbl FactoryVtbl =
{
    FactoryQueryInterface,
    FactoryAddRef,
    FactoryRelease,
    FactoryGetIids,
    FactoryGetRuntimeClassName,
    FactoryGetTrustLevel,
    FactoryActivateInstance
};

static IActivationFactory Factory = { &FactoryVtbl };

static HRESULT WINAPI
PowerQueryInterface(IPowerManagerStatics *This, REFIID Iid, void **Out)
{
    return FactoryQueryInterface(&Factory, Iid, Out);
}

static ULONG WINAPI PowerAddRef(IPowerManagerStatics *This)
{
    return FactoryAddRef(&Factory);
}

static ULONG WINAPI PowerRelease(IPowerManagerStatics *This)
{
    return FactoryRelease(&Factory);
}

static HRESULT WINAPI
PowerGetIids(IPowerManagerStatics *This, ULONG *Count, IID **Ids)
{
    return FactoryGetIids(&Factory, Count, Ids);
}

static HRESULT WINAPI
PowerGetRuntimeClassName(IPowerManagerStatics *This, HSTRING *Name)
{
    return FactoryGetRuntimeClassName(&Factory, Name);
}

static HRESULT WINAPI
PowerGetTrustLevel(IPowerManagerStatics *This, TrustLevel *Trust)
{
    return FactoryGetTrustLevel(&Factory, Trust);
}

#define POWER_PROPERTY_METHODS(Property, Type, Field) \
    static HRESULT WINAPI Get##Property(IPowerManagerStatics *This, Type *Out) \
    { \
        LONGLONG Value; \
        HRESULT hr; \
        if (!Out) \
            return E_POINTER; \
        hr = ReadProperty(Property, &Value); \
        if (SUCCEEDED(hr)) \
            (*Out)Field = Value; \
        return hr; \
    } \
    static HRESULT WINAPI Add##Property(IPowerManagerStatics *This, IEventHandler_IInspectable *Handler, EventRegistrationToken *Token) \
    { \
        return Subscribe(Property, Handler, Token); \
    } \
    static HRESULT WINAPI Remove##Property(IPowerManagerStatics *This, EventRegistrationToken Token) \
    { \
        return Unsubscribe(Property, Token); \
    }

POWER_PROPERTY_METHODS(Saver, EnergySaverStatus, )
POWER_PROPERTY_METHODS(Battery, BatteryStatus, )
POWER_PROPERTY_METHODS(Supply, PowerSupplyStatus, )
POWER_PROPERTY_METHODS(Charge, INT32, )
POWER_PROPERTY_METHODS(DischargeTime, TimeSpan, .Duration)
#undef POWER_PROPERTY_METHODS

static const IPowerManagerStaticsVtbl PowerVtbl =
{
    PowerQueryInterface,
    PowerAddRef,
    PowerRelease,
    PowerGetIids,
    PowerGetRuntimeClassName,
    PowerGetTrustLevel,
    GetSaver, AddSaver, RemoveSaver,
    GetBattery, AddBattery, RemoveBattery,
    GetSupply, AddSupply, RemoveSupply,
    GetCharge, AddCharge, RemoveCharge,
    GetDischargeTime, AddDischargeTime, RemoveDischargeTime
};

static IPowerManagerStatics PowerManager = { &PowerVtbl };

HRESULT WINAPI
DllGetActivationFactory(HSTRING Name, IActivationFactory **Out)
{
    UINT32 Length;
    const WCHAR *Buffer;

    if (!Out)
        return E_POINTER;
    *Out = NULL;
    Buffer = WindowsGetStringRawBuffer(Name, &Length);
    if (Length != ARRAYSIZE(RuntimeClass_Windows_System_Power_PowerManager) - 1 ||
        memcmp(Buffer, RuntimeClass_Windows_System_Power_PowerManager, Length * sizeof(WCHAR)) != 0)
        return CLASS_E_CLASSNOTAVAILABLE;
    FactoryAddRef(&Factory);
    *Out = &Factory;
    return S_OK;
}

HRESULT WINAPI
DllGetClassObject(REFCLSID Class, REFIID Iid, void **Out)
{
    if (!Out)
        return E_POINTER;
    *Out = NULL;
    return CLASS_E_CLASSNOTAVAILABLE;
}
