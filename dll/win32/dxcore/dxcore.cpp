/*
 * PROJECT:     LiberNT DXCore
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     DXCore adapter enumeration over D3DKMT
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <ntstatus.h>
#define WIN32_NO_STATUS
#include <windows.h>
#include <winternl.h>
#include <d3dkmthk.h>
#include <stdint.h>
#include <string.h>
#include <assert.h>
#include <dxgi.h>
#include <initguid.h>
#include <dxcore.h>

extern "C" NTSYSAPI NTSTATUS NTAPI RtlGUIDFromString(PCUNICODE_STRING, GUID *);

#define DXCORE_MAX_ADAPTERS 16

class Factory;

struct AdapterData
{
    LUID Luid;
    D3DKMT_ADAPTERTYPE Type;
    D3DKMT_DEVICE_IDS Ids;
    char Description[sizeof(D3DKMT_DRIVER_DESCRIPTION::DriverDescription) / sizeof(WCHAR) * 3];
    LARGE_INTEGER DriverVersion;
    BOOL HaveDriverVersion;
    UINT KmdVersion;
    D3DKMDT_PREEMPTION_CAPS Preemption;
    D3DKMT_SEGMENTSIZEINFO Segments;
    UINT PhysicalCount;
    UINT Attributes;
};

/* Runtimes first, then the hardware types; an adapter reports the first hardware type it declares */
static const GUID *const known_attributes[] =
{
    &DXCORE_ADAPTER_ATTRIBUTE_D3D11_GRAPHICS,
    &DXCORE_ADAPTER_ATTRIBUTE_D3D12_GRAPHICS,
    &DXCORE_ADAPTER_ATTRIBUTE_D3D12_CORE_COMPUTE,
    &DXCORE_ADAPTER_ATTRIBUTE_D3D12_GENERIC_ML,
    &DXCORE_ADAPTER_ATTRIBUTE_D3D12_GENERIC_MEDIA,
    &DXCORE_HARDWARE_TYPE_ATTRIBUTE_GPU,
    &DXCORE_HARDWARE_TYPE_ATTRIBUTE_COMPUTE_ACCELERATOR,
    &DXCORE_HARDWARE_TYPE_ATTRIBUTE_NPU,
    &DXCORE_HARDWARE_TYPE_ATTRIBUTE_MEDIA_ACCELERATOR,
};

#define ATTRIBUTE_D3D11 (1u << 0)
#define ATTRIBUTE_D3D12 (1u << 1)
#define ATTRIBUTE_COMPUTE (1u << 2)
#define ATTRIBUTE_HARDWARE_SHIFT 5
#define ATTRIBUTE_RUNTIMES ((1u << ATTRIBUTE_HARDWARE_SHIFT) - 1)
#define ATTRIBUTE_GPU (1u << ATTRIBUTE_HARDWARE_SHIFT)
#define ATTRIBUTE_ACCELERATOR (1u << (ATTRIBUTE_HARDWARE_SHIFT + 1))

static NTSTATUS query_adapter(D3DKMT_HANDLE adapter, KMTQUERYADAPTERINFOTYPE type, void *data, UINT size)
{
    D3DKMT_QUERYADAPTERINFO query = {};

    query.hAdapter = adapter;
    query.Type = type;
    query.pPrivateDriverData = data;
    query.PrivateDriverDataSize = size;
    return D3DKMTQueryAdapterInfo(&query);
}

static void close_adapter(D3DKMT_HANDLE adapter)
{
    D3DKMT_CLOSEADAPTER close = {};

    close.hAdapter = adapter;
    D3DKMTCloseAdapter(&close);
}

static BOOL parse_version(const WCHAR *str, LARGE_INTEGER *version)
{
    ULONGLONG parts[4] = { 0, 0, 0, 0 };
    unsigned i = 0;

    for (; *str && i < 4; str++)
    {
        if (*str == '.')
            i++;
        else if (*str >= '0' && *str <= '9')
            parts[i] = parts[i] * 10 + (*str - '0');
        else
            return FALSE;
    }
    if (i != 3) return FALSE;
    version->QuadPart = (LONGLONG)(((parts[0] & 0xffff) << 48) | ((parts[1] & 0xffff) << 32) |
                                   ((parts[2] & 0xffff) << 16) | (parts[3] & 0xffff));
    return TRUE;
}

static BOOL query_driver_version(D3DKMT_HANDLE adapter, LARGE_INTEGER *version)
{
    D3DKMT_UMD_DRIVER_VERSION umd = {};
    BYTE buffer[sizeof(D3DDDI_QUERYREGISTRY_INFO) + MAX_PATH * sizeof(WCHAR)];
    D3DDDI_QUERYREGISTRY_INFO *info = (D3DDDI_QUERYREGISTRY_INFO *)buffer;

    if (NT_SUCCESS(query_adapter(adapter, KMTQAITYPE_UMD_DRIVER_VERSION, &umd, sizeof(umd))))
    {
        *version = umd.DriverVersion;
        return TRUE;
    }

    memset(buffer, 0, sizeof(buffer));
    info->QueryType = D3DDDI_QUERYREGISTRY_ADAPTERKEY;
    info->ValueType = REG_SZ;
    lstrcpyW(info->ValueName, L"DriverVersion");
    if (NT_SUCCESS(query_adapter(adapter, KMTQAITYPE_QUERYREGISTRY, buffer, sizeof(buffer))) &&
        info->Status == D3DDDI_QUERYREGISTRY_STATUS_SUCCESS)
    {
        info->OutputString[MAX_PATH - 1] = 0;
        return parse_version(info->OutputString, version);
    }
    return FALSE;
}

/* FALSE when the driver declares no list; *attributes holds the entries DXCore knows */
static BOOL read_attribute_list(D3DKMT_HANDLE adapter, const WCHAR *name, UINT *attributes)
{
    UINT size = 1024 * sizeof(WCHAR);
    D3DDDI_QUERYREGISTRY_INFO *info;
    const WCHAR *entry, *end;
    BOOL found = FALSE;
    UNICODE_STRING text;
    GUID guid;
    UINT i;

    *attributes = 0;
    for (;;)
    {
        UINT total = FIELD_OFFSET(D3DDDI_QUERYREGISTRY_INFO, OutputString) + size;

        if (total < sizeof(*info)) total = sizeof(*info);
        if (!(info = (D3DDDI_QUERYREGISTRY_INFO *)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, total + 2 * sizeof(WCHAR))))
            return FALSE;
        info->QueryType = D3DDDI_QUERYREGISTRY_ADAPTERKEY;
        info->ValueType = REG_MULTI_SZ;
        lstrcpynW(info->ValueName, name, ARRAYSIZE(info->ValueName));
        if (!NT_SUCCESS(query_adapter(adapter, KMTQAITYPE_QUERYREGISTRY, info, total)))
            info->Status = D3DDDI_QUERYREGISTRY_STATUS_FAIL;
        if (info->Status != D3DDDI_QUERYREGISTRY_STATUS_BUFFER_OVERFLOW || info->OutputValueSize <= size ||
            info->OutputValueSize > 0x10000)
            break;
        size = info->OutputValueSize;
        HeapFree(GetProcessHeap(), 0, info);
    }

    if (info->Status == D3DDDI_QUERYREGISTRY_STATUS_SUCCESS && info->OutputValueSize <= size)
    {
        /* Two terminators follow the buffer, so a value without its own still ends */
        end = info->OutputString + info->OutputValueSize / sizeof(WCHAR);
        for (entry = info->OutputString; entry < end && *entry; entry += lstrlenW(entry) + 1)
        {
            found = TRUE;
            RtlInitUnicodeString(&text, entry);
            if (!NT_SUCCESS(RtlGUIDFromString(&text, &guid))) continue;
            for (i = 0; i < ARRAYSIZE(known_attributes); i++)
                if (IsEqualGUID(guid, *known_attributes[i])) *attributes |= 1u << i;
        }
    }
    HeapFree(GetProcessHeap(), 0, info);
    return found;
}

static BOOL has_user_mode_driver(D3DKMT_HANDLE adapter, KMTUMDVERSION version)
{
    D3DKMT_UMDFILENAMEINFO name = {};

    name.Version = version;
    return NT_SUCCESS(query_adapter(adapter, KMTQAITYPE_UMDRIVERNAME, &name, sizeof(name)));
}

static UINT read_attributes(D3DKMT_HANDLE adapter, const D3DKMT_ADAPTERTYPE *type)
{
    UINT attributes, hardware;

    if (!read_attribute_list(adapter, L"DXCoreAttributes", &attributes) &&
        !read_attribute_list(adapter, L"DXAttributes", &attributes) && type->RenderSupported && !type->ComputeOnly)
    {
        if (has_user_mode_driver(adapter, KMTUMDVERSION_DX12))
            attributes = ATTRIBUTE_D3D11 | ATTRIBUTE_D3D12 | ATTRIBUTE_COMPUTE;
        else if (has_user_mode_driver(adapter, KMTUMDVERSION_DX11) || has_user_mode_driver(adapter, KMTUMDVERSION_DX10) ||
                 has_user_mode_driver(adapter, KMTUMDVERSION_DX9))
            attributes = ATTRIBUTE_D3D11;
    }

    hardware = attributes & ~ATTRIBUTE_RUNTIMES;
    attributes &= ATTRIBUTE_RUNTIMES;
    if (hardware)
        attributes |= hardware & (0u - hardware);
    else if (attributes & (ATTRIBUTE_D3D11 | ATTRIBUTE_D3D12))
        attributes |= ATTRIBUTE_GPU;
    else if (attributes & ATTRIBUTE_COMPUTE)
        attributes |= ATTRIBUTE_ACCELERATOR;
    hardware = attributes & ~ATTRIBUTE_RUNTIMES;
    assert(!(hardware & (hardware - 1)));
    return attributes;
}

static BOOL read_adapter(D3DKMT_HANDLE adapter, const LUID *luid, AdapterData *data)
{
    D3DKMT_QUERY_DEVICE_IDS ids = {};
    D3DKMT_DRIVER_DESCRIPTION *description;
    D3DKMT_ADAPTERREGISTRYINFO *registry;
    D3DKMT_WDDM_1_2_CAPS caps = {};
    D3DKMT_DRIVERVERSION kmd = (D3DKMT_DRIVERVERSION)0;

    memset(data, 0, sizeof(*data));
    data->Luid = *luid;
    if (!NT_SUCCESS(query_adapter(adapter, KMTQAITYPE_ADAPTERTYPE, &data->Type, sizeof(data->Type))))
        return FALSE;

    if (NT_SUCCESS(query_adapter(adapter, KMTQAITYPE_PHYSICALADAPTERDEVICEIDS, &ids, sizeof(ids))))
        data->Ids = ids.DeviceIds;

    description = (D3DKMT_DRIVER_DESCRIPTION *)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*description));
    if (description)
    {
        if (NT_SUCCESS(query_adapter(adapter, KMTQAITYPE_DRIVER_DESCRIPTION, description, sizeof(*description))))
        {
            description->DriverDescription[ARRAYSIZE(description->DriverDescription) - 1] = 0;
            WideCharToMultiByte(CP_ACP, 0, description->DriverDescription, -1, data->Description,
                                sizeof(data->Description), NULL, NULL);
        }
        HeapFree(GetProcessHeap(), 0, description);
    }

    registry = data->Description[0] ? NULL :
        (D3DKMT_ADAPTERREGISTRYINFO *)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*registry));
    if (registry)
    {
        if (NT_SUCCESS(query_adapter(adapter, KMTQAITYPE_ADAPTERREGISTRYINFO, registry, sizeof(*registry))))
        {
            registry->AdapterString[MAX_PATH - 1] = 0;
            WideCharToMultiByte(CP_ACP, 0, registry->AdapterString, -1, data->Description,
                                sizeof(data->Description), NULL, NULL);
        }
        HeapFree(GetProcessHeap(), 0, registry);
    }

    data->HaveDriverVersion = query_driver_version(adapter, &data->DriverVersion);
    if (NT_SUCCESS(query_adapter(adapter, KMTQAITYPE_DRIVERVERSION, &kmd, sizeof(kmd))))
        data->KmdVersion = (UINT)kmd;
    if (NT_SUCCESS(query_adapter(adapter, KMTQAITYPE_WDDM_1_2_CAPS, &caps, sizeof(caps))))
        data->Preemption = caps.PreemptionCaps;
    query_adapter(adapter, KMTQAITYPE_GETSEGMENTSIZE, &data->Segments, sizeof(data->Segments));
    if (!NT_SUCCESS(query_adapter(adapter, KMTQAITYPE_PHYSICALADAPTERCOUNT, &data->PhysicalCount,
                                  sizeof(data->PhysicalCount))) || !data->PhysicalCount)
        data->PhysicalCount = 1;
    data->Attributes = read_attributes(adapter, &data->Type);
    return TRUE;
}

static BOOL adapter_visible(const AdapterData *data)
{
    return data->Type.RenderSupported || data->Type.ComputeOnly;
}

static BOOL adapter_has_attribute(const AdapterData *data, REFGUID attribute)
{
    UINT i;

    for (i = 0; i < ARRAYSIZE(known_attributes); i++)
        if (IsEqualGUID(attribute, *known_attributes[i])) return !!(data->Attributes & (1u << i));
    return FALSE;
}

static UINT enum_adapters(D3DKMT_ADAPTERINFO *infos, UINT count)
{
    D3DKMT_ENUMADAPTERS2 enumerate = {};

    enumerate.NumAdapters = count;
    enumerate.pAdapters = infos;
    if (!NT_SUCCESS(D3DKMTEnumAdapters2(&enumerate)))
        return 0;
    return enumerate.NumAdapters;
}

static size_t property_size(const AdapterData *data, DXCoreAdapterProperty property)
{
    switch (property)
    {
        case DXCoreAdapterProperty::InstanceLuid: return sizeof(LUID);
        case DXCoreAdapterProperty::DriverVersion: return sizeof(LARGE_INTEGER);
        case DXCoreAdapterProperty::DriverDescription: return strlen(data->Description) + 1;
        case DXCoreAdapterProperty::HardwareID: return sizeof(DXCoreHardwareID);
        case DXCoreAdapterProperty::KmdModelVersion: return sizeof(uint32_t);
        case DXCoreAdapterProperty::ComputePreemptionGranularity: return sizeof(uint32_t);
        case DXCoreAdapterProperty::GraphicsPreemptionGranularity: return sizeof(uint32_t);
        case DXCoreAdapterProperty::DedicatedAdapterMemory: return sizeof(uint64_t);
        case DXCoreAdapterProperty::DedicatedSystemMemory: return sizeof(uint64_t);
        case DXCoreAdapterProperty::SharedSystemMemory: return sizeof(uint64_t);
        case DXCoreAdapterProperty::AcgCompatible: return sizeof(bool);
        case DXCoreAdapterProperty::IsHardware: return sizeof(bool);
        case DXCoreAdapterProperty::IsIntegrated: return sizeof(bool);
        case DXCoreAdapterProperty::IsDetachable: return sizeof(bool);
        case DXCoreAdapterProperty::HardwareIDParts: return sizeof(DXCoreHardwareIDParts);
        case DXCoreAdapterProperty::PhysicalAdapterCount: return sizeof(uint32_t);
        case DXCoreAdapterProperty::AdapterEngineCount: return sizeof(uint32_t);
        case DXCoreAdapterProperty::AdapterEngineName: return sizeof(uint32_t);
        default: return 0;
    }
}

class Adapter final : public IDXCoreAdapter1
{
public:
    static void *operator new(size_t size) noexcept { return HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, size); }
    static void operator delete(void *ptr) noexcept { HeapFree(GetProcessHeap(), 0, ptr); }

    Adapter(Factory *factory, const AdapterData &data);
    ~Adapter();

    const AdapterData &Data() const { return m_data; }

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void **out) override;
    ULONG STDMETHODCALLTYPE AddRef() override { return InterlockedIncrement(&m_ref); }
    ULONG STDMETHODCALLTYPE Release() override;

    bool STDMETHODCALLTYPE IsValid() override;
    bool STDMETHODCALLTYPE IsAttributeSupported(REFGUID attributeGUID) override
    {
        return adapter_has_attribute(&m_data, attributeGUID) != FALSE;
    }
    bool STDMETHODCALLTYPE IsPropertySupported(DXCoreAdapterProperty property) override;
    HRESULT STDMETHODCALLTYPE GetProperty(DXCoreAdapterProperty property, size_t bufferSize, void *propertyData) override;
    HRESULT STDMETHODCALLTYPE GetPropertySize(DXCoreAdapterProperty property, size_t *bufferSize) override;
    bool STDMETHODCALLTYPE IsQueryStateSupported(DXCoreAdapterState state) override;
    HRESULT STDMETHODCALLTYPE QueryState(DXCoreAdapterState state, size_t inputStateDetailsSize,
                                         const void *inputStateDetails, size_t outputBufferSize,
                                         void *outputBuffer) override;
    bool STDMETHODCALLTYPE IsSetStateSupported(DXCoreAdapterState state) override
    {
        return state == DXCoreAdapterState::AdapterMemoryBudget;
    }
    HRESULT STDMETHODCALLTYPE SetState(DXCoreAdapterState state, size_t inputStateDetailsSize,
                                       const void *inputStateDetails, size_t inputDataSize,
                                       const void *inputData) override;
    HRESULT STDMETHODCALLTYPE GetFactory(REFIID riid, void **ppvFactory) override;
    HRESULT STDMETHODCALLTYPE GetPropertyWithInput(DXCoreAdapterProperty property, size_t inputPropertyDetailsSize,
                                                   const void *inputPropertyDetails, size_t outputBufferSize,
                                                   void *outputBuffer) override;

private:
    LONG m_ref;
    Factory *m_factory;
    AdapterData m_data;
};

class AdapterList final : public IDXCoreAdapterList
{
public:
    static void *operator new(size_t size) noexcept { return HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, size); }
    static void operator delete(void *ptr) noexcept { HeapFree(GetProcessHeap(), 0, ptr); }

    AdapterList(Factory *factory);
    ~AdapterList();

    void Add(Adapter *adapter)
    {
        if (m_count < DXCORE_MAX_ADAPTERS)
        {
            adapter->AddRef();
            m_adapters[m_count++] = adapter;
        }
    }

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void **out) override;
    ULONG STDMETHODCALLTYPE AddRef() override { return InterlockedIncrement(&m_ref); }
    ULONG STDMETHODCALLTYPE Release() override;

    HRESULT STDMETHODCALLTYPE GetAdapter(uint32_t index, REFIID riid, void **ppvAdapter) override;
    uint32_t STDMETHODCALLTYPE GetAdapterCount() override { return m_count; }
    bool STDMETHODCALLTYPE IsStale() override;
    HRESULT STDMETHODCALLTYPE GetFactory(REFIID riid, void **ppvFactory) override;
    HRESULT STDMETHODCALLTYPE Sort(uint32_t numPreferences, const DXCoreAdapterPreference *preferences) override;
    bool STDMETHODCALLTYPE IsAdapterPreferenceSupported(DXCoreAdapterPreference preference) override
    {
        return (uint32_t)preference <= (uint32_t)DXCoreAdapterPreference::HighPerformance;
    }

private:
    LONG m_ref;
    Factory *m_factory;
    UINT m_count;
    Adapter *m_adapters[DXCORE_MAX_ADAPTERS];
};

struct Notification
{
    uint32_t Cookie;
    IUnknown *Object;
    DXCoreNotificationType Type;
    PFN_DXCORE_NOTIFICATION_CALLBACK Callback;
    void *Context;
    LONG Pending;
    BOOL Removed;
    DWORD RunningThread;
};

class Factory final : public IDXCoreAdapterFactory1
{
public:
    static void *operator new(size_t size) noexcept { return HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, size); }
    static void operator delete(void *ptr) noexcept { HeapFree(GetProcessHeap(), 0, ptr); }

    Factory() : m_ref(1)
    {
        InitializeSRWLock(&m_lock);
        InitializeConditionVariable(&m_idle);
    }

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void **out) override;
    ULONG STDMETHODCALLTYPE AddRef() override { return InterlockedIncrement(&m_ref); }
    ULONG STDMETHODCALLTYPE Release() override;

    HRESULT STDMETHODCALLTYPE CreateAdapterList(uint32_t numAttributes, const GUID *filterAttributes,
                                                REFIID riid, void **ppvAdapterList) override;
    HRESULT STDMETHODCALLTYPE GetAdapterByLuid(const LUID &adapterLUID, REFIID riid, void **ppvAdapter) override;
    bool STDMETHODCALLTYPE IsNotificationTypeSupported(DXCoreNotificationType notificationType) override
    {
        return (uint32_t)notificationType <=
               (uint32_t)DXCoreNotificationType::AdapterHardwareContentProtectionTeardown;
    }
    HRESULT STDMETHODCALLTYPE RegisterEventNotification(IUnknown *dxCoreObject, DXCoreNotificationType notificationType,
                                                        PFN_DXCORE_NOTIFICATION_CALLBACK callbackFunction,
                                                        void *callbackContext, uint32_t *eventCookie) override;
    HRESULT STDMETHODCALLTYPE UnregisterEventNotification(uint32_t eventCookie) override;
    HRESULT STDMETHODCALLTYPE CreateAdapterListByWorkload(DXCoreWorkload workload,
                                                          DXCoreRuntimeFilterFlags runtimeFilter,
                                                          DXCoreHardwareTypeFilterFlags hardwareTypeFilter,
                                                          REFIID riid, void **ppvAdapterList) override;

    void QueueDelivery(UINT index, uint32_t cookie);
    void Deliver(UINT index, uint32_t cookie);
    Adapter *FindOrCreate(const LUID &luid, const AdapterData *data);
    ULONG ReleaseAdapter(Adapter *adapter, LONG *ref);
    UINT Snapshot(LUID *luids, UINT count);

private:
    HRESULT BuildList(const GUID *const *attributes, uint32_t count, REFIID riid, void **out);

    LONG m_ref;
    SRWLOCK m_lock;
    CONDITION_VARIABLE m_idle;
    Adapter *m_adapters[DXCORE_MAX_ADAPTERS];
    Notification m_notifications[32];
    uint32_t m_next_cookie;
};

static SRWLOCK g_factory_lock = SRWLOCK_INIT;
static Factory *g_factory;

Adapter::Adapter(Factory *factory, const AdapterData &data) : m_ref(1), m_factory(factory), m_data(data)
{
    m_factory->AddRef();
}

Adapter::~Adapter()
{
    m_factory->Release();
}

HRESULT STDMETHODCALLTYPE Adapter::QueryInterface(REFIID riid, void **out)
{
    if (!out) return E_POINTER;
    if (IsEqualGUID(riid, IID_IUnknown) || IsEqualGUID(riid, IID_IDXCoreAdapter) ||
        IsEqualGUID(riid, IID_IDXCoreAdapter1))
    {
        AddRef();
        *out = static_cast<IDXCoreAdapter1 *>(this);
        return S_OK;
    }
    *out = NULL;
    return E_NOINTERFACE;
}

ULONG STDMETHODCALLTYPE Adapter::Release()
{
    ULONG ref = m_factory->ReleaseAdapter(this, &m_ref);

    if (!ref) delete this;
    return ref;
}

bool STDMETHODCALLTYPE Adapter::IsValid()
{
    D3DKMT_OPENADAPTERFROMLUID open = {};

    open.AdapterLuid = m_data.Luid;
    if (!NT_SUCCESS(D3DKMTOpenAdapterFromLuid(&open)))
        return false;
    close_adapter(open.hAdapter);
    return true;
}

bool STDMETHODCALLTYPE Adapter::IsPropertySupported(DXCoreAdapterProperty property)
{
    if (property == DXCoreAdapterProperty::DriverVersion)
        return m_data.HaveDriverVersion != FALSE;
    return property_size(&m_data, property) != 0;
}

HRESULT STDMETHODCALLTYPE Adapter::GetPropertySize(DXCoreAdapterProperty property, size_t *bufferSize)
{
    if (!bufferSize) return E_POINTER;
    if (!IsPropertySupported(property))
    {
        *bufferSize = 0;
        return DXGI_ERROR_INVALID_CALL;
    }
    *bufferSize = property_size(&m_data, property);
    return S_OK;
}

HRESULT STDMETHODCALLTYPE Adapter::GetProperty(DXCoreAdapterProperty property, size_t bufferSize, void *propertyData)
{
    union
    {
        LUID luid;
        LARGE_INTEGER version;
        DXCoreHardwareID id;
        DXCoreHardwareIDParts parts;
        uint32_t u32;
        uint64_t u64;
        bool flag;
    } value;
    const void *source = &value;
    size_t size;

    if (!propertyData) return E_POINTER;
    if (!IsPropertySupported(property))
    {
        memset(propertyData, 0, bufferSize);
        return DXGI_ERROR_INVALID_CALL;
    }
    size = property_size(&m_data, property);
    memset(&value, 0, sizeof(value));

    switch (property)
    {
        case DXCoreAdapterProperty::InstanceLuid: value.luid = m_data.Luid; break;
        case DXCoreAdapterProperty::DriverVersion: value.version = m_data.DriverVersion; break;
        case DXCoreAdapterProperty::DriverDescription: source = m_data.Description; break;
        case DXCoreAdapterProperty::HardwareID:
            value.id.vendorID = m_data.Ids.VendorID;
            value.id.deviceID = m_data.Ids.DeviceID;
            value.id.subSysID = (m_data.Ids.SubSystemID << 16) | (m_data.Ids.SubVendorID & 0xffff);
            value.id.revision = m_data.Ids.RevisionID;
            break;
        case DXCoreAdapterProperty::KmdModelVersion: value.u32 = m_data.KmdVersion; break;
        case DXCoreAdapterProperty::ComputePreemptionGranularity:
        case DXCoreAdapterProperty::GraphicsPreemptionGranularity:
            value.u32 = (property == DXCoreAdapterProperty::ComputePreemptionGranularity)
                        ? (uint32_t)m_data.Preemption.ComputePreemptionGranularity
                        : (uint32_t)m_data.Preemption.GraphicsPreemptionGranularity;
            memcpy(propertyData, &value, bufferSize < size ? bufferSize : size);
            return S_OK;
        case DXCoreAdapterProperty::DedicatedAdapterMemory: value.u64 = m_data.Segments.DedicatedVideoMemorySize; break;
        case DXCoreAdapterProperty::DedicatedSystemMemory: value.u64 = m_data.Segments.DedicatedSystemMemorySize; break;
        case DXCoreAdapterProperty::SharedSystemMemory: value.u64 = m_data.Segments.SharedSystemMemorySize; break;
        case DXCoreAdapterProperty::AcgCompatible: value.flag = m_data.Type.ACGSupported != 0; break;
        case DXCoreAdapterProperty::IsHardware: value.flag = !m_data.Type.SoftwareDevice; break;
        case DXCoreAdapterProperty::IsIntegrated: value.flag = m_data.Type.HybridIntegrated != 0; break;
        case DXCoreAdapterProperty::IsDetachable: value.flag = m_data.Type.Detachable != 0; break;
        case DXCoreAdapterProperty::HardwareIDParts:
            value.parts.vendorID = m_data.Ids.VendorID;
            value.parts.deviceID = m_data.Ids.DeviceID;
            value.parts.subSystemID = m_data.Ids.SubSystemID;
            value.parts.subVendorID = m_data.Ids.SubVendorID;
            value.parts.revisionID = m_data.Ids.RevisionID;
            break;
        case DXCoreAdapterProperty::PhysicalAdapterCount: value.u32 = m_data.PhysicalCount; break;
        case DXCoreAdapterProperty::AdapterEngineCount:
        case DXCoreAdapterProperty::AdapterEngineName:
            return E_INVALIDARG;
        default:
            return DXGI_ERROR_INVALID_CALL;
    }

    if (bufferSize < size) return E_INVALIDARG;
    memcpy(propertyData, source, size);
    return S_OK;
}

HRESULT STDMETHODCALLTYPE Adapter::GetPropertyWithInput(DXCoreAdapterProperty property, size_t inputPropertyDetailsSize,
                                                        const void *inputPropertyDetails, size_t outputBufferSize,
                                                        void *outputBuffer)
{
    D3DKMT_OPENADAPTERFROMLUID open = {};
    D3DKMT_NODEMETADATA node;
    uint32_t physical, count;

    if (property != DXCoreAdapterProperty::AdapterEngineCount)
        return GetProperty(property, outputBufferSize, outputBuffer);
    if (!inputPropertyDetails || inputPropertyDetailsSize < sizeof(uint32_t) || !outputBuffer ||
        outputBufferSize < sizeof(uint32_t))
        return E_INVALIDARG;
    physical = *(const uint32_t *)inputPropertyDetails;
    if (physical >= m_data.PhysicalCount) return E_INVALIDARG;

    open.AdapterLuid = m_data.Luid;
    if (!NT_SUCCESS(D3DKMTOpenAdapterFromLuid(&open)))
        return DXGI_ERROR_DEVICE_REMOVED;
    for (count = 0; count < 0xffff; count++)
    {
        memset(&node, 0, sizeof(node));
        node.NodeOrdinalAndAdapterIndex = (physical << 16) | count;
        if (!NT_SUCCESS(query_adapter(open.hAdapter, KMTQAITYPE_NODEMETADATA, &node, sizeof(node))))
            break;
    }
    close_adapter(open.hAdapter);
    *(uint32_t *)outputBuffer = count;
    return S_OK;
}

bool STDMETHODCALLTYPE Adapter::IsQueryStateSupported(DXCoreAdapterState state)
{
    return state == DXCoreAdapterState::IsDriverUpdateInProgress ||
           state == DXCoreAdapterState::AdapterMemoryBudget;
}

HRESULT STDMETHODCALLTYPE Adapter::QueryState(DXCoreAdapterState state, size_t inputStateDetailsSize,
                                              const void *inputStateDetails, size_t outputBufferSize,
                                              void *outputBuffer)
{
    if (!outputBuffer) return E_POINTER;
    memset(outputBuffer, 0, outputBufferSize);
    if (state == DXCoreAdapterState::IsDriverUpdateInProgress)
    {
        if (outputBufferSize < sizeof(bool)) return E_INVALIDARG;
        *(bool *)outputBuffer = false;
        return S_OK;
    }
    if (state == DXCoreAdapterState::AdapterMemoryBudget)
    {
        const DXCoreAdapterMemoryBudgetNodeSegmentGroup *input =
            (const DXCoreAdapterMemoryBudgetNodeSegmentGroup *)inputStateDetails;
        DXCoreAdapterMemoryBudget *output = (DXCoreAdapterMemoryBudget *)outputBuffer;
        D3DKMT_OPENADAPTERFROMLUID open = {};
        D3DKMT_QUERYVIDEOMEMORYINFO info = {};
        NTSTATUS status;

        if (!input && inputStateDetailsSize) return E_POINTER;
        if (!input || inputStateDetailsSize < sizeof(*input) || outputBufferSize < sizeof(*output))
            return E_INVALIDARG;
        if (input->segmentGroup != DXCoreSegmentGroup::Local && input->segmentGroup != DXCoreSegmentGroup::NonLocal)
            return E_INVALIDARG;
        open.AdapterLuid = m_data.Luid;
        if (!NT_SUCCESS(D3DKMTOpenAdapterFromLuid(&open)))
            return DXGI_ERROR_DEVICE_REMOVED;
        info.hAdapter = open.hAdapter;
        info.MemorySegmentGroup = (input->segmentGroup == DXCoreSegmentGroup::Local)
                                  ? D3DKMT_MEMORY_SEGMENT_GROUP_LOCAL : D3DKMT_MEMORY_SEGMENT_GROUP_NON_LOCAL;
        info.PhysicalAdapterIndex = input->nodeIndex;
        status = D3DKMTQueryVideoMemoryInfo(&info);
        close_adapter(open.hAdapter);
        if (!NT_SUCCESS(status)) return E_INVALIDARG;
        output->budget = info.Budget;
        output->currentUsage = info.CurrentUsage;
        output->availableForReservation = info.AvailableForReservation;
        output->currentReservation = info.CurrentReservation;
        return S_OK;
    }
    return DXGI_ERROR_INVALID_CALL;
}

HRESULT STDMETHODCALLTYPE Adapter::SetState(DXCoreAdapterState state, size_t inputStateDetailsSize,
                                            const void *inputStateDetails, size_t inputDataSize,
                                            const void *inputData)
{
    const DXCoreAdapterMemoryBudgetNodeSegmentGroup *input =
        (const DXCoreAdapterMemoryBudgetNodeSegmentGroup *)inputStateDetails;
    D3DKMT_OPENADAPTERFROMLUID open = {};
    D3DKMT_CHANGEVIDEOMEMORYRESERVATION change = {};
    NTSTATUS status;

    if (state != DXCoreAdapterState::AdapterMemoryBudget) return DXGI_ERROR_INVALID_CALL;
    if (!input) return E_POINTER;
    if (inputStateDetailsSize < sizeof(*input)) return E_INVALIDARG;
    if (!inputData) return E_POINTER;
    if (inputDataSize < sizeof(uint64_t)) return E_INVALIDARG;
    if (input->segmentGroup != DXCoreSegmentGroup::Local && input->segmentGroup != DXCoreSegmentGroup::NonLocal)
        return E_INVALIDARG;
    open.AdapterLuid = m_data.Luid;
    if (!NT_SUCCESS(D3DKMTOpenAdapterFromLuid(&open)))
        return DXGI_ERROR_DEVICE_REMOVED;
    change.hAdapter = open.hAdapter;
    change.MemorySegmentGroup = (input->segmentGroup == DXCoreSegmentGroup::Local)
                                ? D3DKMT_MEMORY_SEGMENT_GROUP_LOCAL : D3DKMT_MEMORY_SEGMENT_GROUP_NON_LOCAL;
    change.Reservation = *(const uint64_t *)inputData;
    change.PhysicalAdapterIndex = input->nodeIndex;
    status = D3DKMTChangeVideoMemoryReservation(&change);
    close_adapter(open.hAdapter);
    return NT_SUCCESS(status) ? S_OK : HRESULT_FROM_NT(status);
}

HRESULT STDMETHODCALLTYPE Adapter::GetFactory(REFIID riid, void **ppvFactory)
{
    if (!ppvFactory) return E_POINTER;
    return m_factory->QueryInterface(riid, ppvFactory);
}

AdapterList::AdapterList(Factory *factory) : m_ref(1), m_factory(factory), m_count(0)
{
    m_factory->AddRef();
}

AdapterList::~AdapterList()
{
    UINT i;

    for (i = 0; i < m_count; i++)
        m_adapters[i]->Release();
    m_factory->Release();
}

HRESULT STDMETHODCALLTYPE AdapterList::QueryInterface(REFIID riid, void **out)
{
    if (!out) return E_POINTER;
    if (IsEqualGUID(riid, IID_IUnknown) || IsEqualGUID(riid, IID_IDXCoreAdapterList))
    {
        AddRef();
        *out = static_cast<IDXCoreAdapterList *>(this);
        return S_OK;
    }
    *out = NULL;
    return E_NOINTERFACE;
}

ULONG STDMETHODCALLTYPE AdapterList::Release()
{
    ULONG ref = InterlockedDecrement(&m_ref);

    if (!ref) delete this;
    return ref;
}

HRESULT STDMETHODCALLTYPE AdapterList::GetAdapter(uint32_t index, REFIID riid, void **ppvAdapter)
{
    if (!ppvAdapter) return E_POINTER;
    *ppvAdapter = NULL;
    if (index >= m_count) return E_INVALIDARG;
    return m_adapters[index]->QueryInterface(riid, ppvAdapter);
}

bool STDMETHODCALLTYPE AdapterList::IsStale()
{
    LUID current[DXCORE_MAX_ADAPTERS];
    UINT count = m_factory->Snapshot(current, DXCORE_MAX_ADAPTERS), i, j;

    for (i = 0; i < m_count; i++)
    {
        const LUID &luid = m_adapters[i]->Data().Luid;
        for (j = 0; j < count; j++)
        {
            if (current[j].LowPart == luid.LowPart && current[j].HighPart == luid.HighPart)
                break;
        }
        if (j == count) return true;
    }
    return false;
}

HRESULT STDMETHODCALLTYPE AdapterList::GetFactory(REFIID riid, void **ppvFactory)
{
    if (!ppvFactory) return E_POINTER;
    return m_factory->QueryInterface(riid, ppvFactory);
}

static int preference_rank(const AdapterData &data, DXCoreAdapterPreference preference)
{
    switch (preference)
    {
        case DXCoreAdapterPreference::Hardware: return data.Type.SoftwareDevice ? 1 : 0;
        case DXCoreAdapterPreference::MinimumPower: return data.Type.HybridIntegrated ? 0 : 1;
        case DXCoreAdapterPreference::HighPerformance: return data.Type.HybridIntegrated ? 1 : 0;
        default: return 0;
    }
}

HRESULT STDMETHODCALLTYPE AdapterList::Sort(uint32_t numPreferences, const DXCoreAdapterPreference *preferences)
{
    UINT i, j, k;

    if (!numPreferences || !preferences) return E_INVALIDARG;
    for (i = 1; i < m_count; i++)
    {
        Adapter *adapter = m_adapters[i];
        for (j = i; j > 0; j--)
        {
            int order = 0;
            for (k = 0; k < numPreferences && !order; k++)
                order = preference_rank(adapter->Data(), preferences[k]) -
                        preference_rank(m_adapters[j - 1]->Data(), preferences[k]);
            if (order >= 0) break;
            m_adapters[j] = m_adapters[j - 1];
        }
        m_adapters[j] = adapter;
    }
    return S_OK;
}

HRESULT STDMETHODCALLTYPE Factory::QueryInterface(REFIID riid, void **out)
{
    if (!out) return E_POINTER;
    if (IsEqualGUID(riid, IID_IUnknown) || IsEqualGUID(riid, IID_IDXCoreAdapterFactory) ||
        IsEqualGUID(riid, IID_IDXCoreAdapterFactory1))
    {
        AddRef();
        *out = static_cast<IDXCoreAdapterFactory1 *>(this);
        return S_OK;
    }
    *out = NULL;
    return E_NOINTERFACE;
}

ULONG STDMETHODCALLTYPE Factory::Release()
{
    ULONG ref;

    AcquireSRWLockExclusive(&g_factory_lock);
    ref = InterlockedDecrement(&m_ref);
    if (!ref && g_factory == this) g_factory = NULL;
    ReleaseSRWLockExclusive(&g_factory_lock);
    if (!ref) delete this;
    return ref;
}

UINT Factory::Snapshot(LUID *luids, UINT count)
{
    D3DKMT_ADAPTERINFO infos[DXCORE_MAX_ADAPTERS];
    UINT found = enum_adapters(infos, DXCORE_MAX_ADAPTERS), i;

    for (i = 0; i < found; i++)
    {
        if (i < count) luids[i] = infos[i].AdapterLuid;
        close_adapter(infos[i].hAdapter);
    }
    return found < count ? found : count;
}

Adapter *Factory::FindOrCreate(const LUID &luid, const AdapterData *data)
{
    Adapter *adapter = NULL;
    UINT i, slot = DXCORE_MAX_ADAPTERS;

    AcquireSRWLockExclusive(&m_lock);
    for (i = 0; i < DXCORE_MAX_ADAPTERS; i++)
    {
        Adapter *cached = m_adapters[i];
        if (!cached)
        {
            if (slot == DXCORE_MAX_ADAPTERS) slot = i;
            continue;
        }
        if (cached->Data().Luid.LowPart == luid.LowPart && cached->Data().Luid.HighPart == luid.HighPart)
        {
            adapter = cached;
            adapter->AddRef();
            break;
        }
    }
    if (!adapter && data && slot < DXCORE_MAX_ADAPTERS && (adapter = new Adapter(this, *data)))
        m_adapters[slot] = adapter;
    ReleaseSRWLockExclusive(&m_lock);
    return adapter;
}

ULONG Factory::ReleaseAdapter(Adapter *adapter, LONG *ref)
{
    ULONG count;
    UINT i;

    AcquireSRWLockExclusive(&m_lock);
    count = InterlockedDecrement(ref);
    for (i = 0; !count && i < DXCORE_MAX_ADAPTERS; i++)
    {
        if (m_adapters[i] == adapter) m_adapters[i] = NULL;
    }
    ReleaseSRWLockExclusive(&m_lock);
    return count;
}

HRESULT Factory::BuildList(const GUID *const *attributes, uint32_t count, REFIID riid, void **out)
{
    D3DKMT_ADAPTERINFO infos[DXCORE_MAX_ADAPTERS];
    AdapterList *list;
    UINT found, i, j;
    HRESULT hr;

    if (!(list = new AdapterList(this))) return E_OUTOFMEMORY;
    found = enum_adapters(infos, DXCORE_MAX_ADAPTERS);
    for (i = 0; i < found; i++)
    {
        AdapterData data;
        Adapter *adapter;

        if (read_adapter(infos[i].hAdapter, &infos[i].AdapterLuid, &data) && adapter_visible(&data))
        {
            for (j = 0; j < count; j++)
            {
                if (!adapter_has_attribute(&data, *attributes[j])) break;
            }
            if (j == count && (adapter = FindOrCreate(data.Luid, &data)))
            {
                list->Add(adapter);
                adapter->Release();
            }
        }
        close_adapter(infos[i].hAdapter);
    }
    hr = list->QueryInterface(riid, out);
    list->Release();
    return hr;
}

HRESULT STDMETHODCALLTYPE Factory::CreateAdapterList(uint32_t numAttributes, const GUID *filterAttributes,
                                                     REFIID riid, void **ppvAdapterList)
{
    const GUID *attributes[DXCORE_MAX_ADAPTERS];
    uint32_t i;

    if (!ppvAdapterList) return E_POINTER;
    *ppvAdapterList = NULL;
    if (!numAttributes || !filterAttributes || numAttributes > DXCORE_MAX_ADAPTERS) return E_INVALIDARG;
    for (i = 0; i < numAttributes; i++)
        attributes[i] = &filterAttributes[i];
    return BuildList(attributes, numAttributes, riid, ppvAdapterList);
}

HRESULT STDMETHODCALLTYPE Factory::CreateAdapterListByWorkload(DXCoreWorkload workload,
                                                               DXCoreRuntimeFilterFlags runtimeFilter,
                                                               DXCoreHardwareTypeFilterFlags hardwareTypeFilter,
                                                               REFIID riid, void **ppvAdapterList)
{
    const GUID *attributes[4];
    uint32_t count = 0;

    if (!ppvAdapterList) return E_POINTER;
    *ppvAdapterList = NULL;
    switch (workload)
    {
        case DXCoreWorkload::Graphics:
            attributes[count++] = ((uint32_t)runtimeFilter & (uint32_t)DXCoreRuntimeFilterFlags::D3D12)
                                  ? &DXCORE_ADAPTER_ATTRIBUTE_D3D12_GRAPHICS : &DXCORE_ADAPTER_ATTRIBUTE_D3D11_GRAPHICS;
            break;
        case DXCoreWorkload::Compute:
            attributes[count++] = &DXCORE_ADAPTER_ATTRIBUTE_D3D12_CORE_COMPUTE;
            break;
        case DXCoreWorkload::Media:
            attributes[count++] = &DXCORE_ADAPTER_ATTRIBUTE_D3D12_GENERIC_MEDIA;
            break;
        case DXCoreWorkload::MachineLearning:
            attributes[count++] = &DXCORE_ADAPTER_ATTRIBUTE_D3D12_GENERIC_ML;
            break;
        default:
            return E_INVALIDARG;
    }
    if ((uint32_t)hardwareTypeFilter == (uint32_t)DXCoreHardwareTypeFilterFlags::GPU)
        attributes[count++] = &DXCORE_HARDWARE_TYPE_ATTRIBUTE_GPU;
    else if ((uint32_t)hardwareTypeFilter == (uint32_t)DXCoreHardwareTypeFilterFlags::ComputeAccelerator)
        attributes[count++] = &DXCORE_HARDWARE_TYPE_ATTRIBUTE_COMPUTE_ACCELERATOR;
    return BuildList(attributes, count, riid, ppvAdapterList);
}

HRESULT STDMETHODCALLTYPE Factory::GetAdapterByLuid(const LUID &adapterLUID, REFIID riid, void **ppvAdapter)
{
    D3DKMT_OPENADAPTERFROMLUID open = {};
    AdapterData data;
    Adapter *adapter;
    HRESULT hr;

    if (!ppvAdapter) return E_POINTER;
    *ppvAdapter = NULL;
    if (!(adapter = FindOrCreate(adapterLUID, NULL)))
    {
        open.AdapterLuid = adapterLUID;
        if (!NT_SUCCESS(D3DKMTOpenAdapterFromLuid(&open))) return E_INVALIDARG;
        if (read_adapter(open.hAdapter, &adapterLUID, &data) && adapter_visible(&data))
            adapter = FindOrCreate(adapterLUID, &data);
        close_adapter(open.hAdapter);
        if (!adapter) return E_INVALIDARG;
    }
    hr = adapter->QueryInterface(riid, ppvAdapter);
    adapter->Release();
    return hr;
}

HRESULT STDMETHODCALLTYPE Factory::RegisterEventNotification(IUnknown *dxCoreObject,
                                                             DXCoreNotificationType notificationType,
                                                             PFN_DXCORE_NOTIFICATION_CALLBACK callbackFunction,
                                                             void *callbackContext, uint32_t *eventCookie)
{
    IDXCoreAdapterList *list = NULL;
    IDXCoreAdapter *adapter = NULL;
    bool matches;
    UINT i;

    if (!eventCookie) return E_POINTER;
    *eventCookie = 0;
    if (!callbackFunction) return E_POINTER;
    if (!dxCoreObject) return E_INVALIDARG;
    if (!IsNotificationTypeSupported(notificationType)) return DXGI_ERROR_INVALID_CALL;
    if (SUCCEEDED(dxCoreObject->QueryInterface(IID_IDXCoreAdapterList, (void **)&list)))
        list->Release();
    else if (SUCCEEDED(dxCoreObject->QueryInterface(IID_IDXCoreAdapter, (void **)&adapter)))
        adapter->Release();
    else
        return E_INVALIDARG;
    matches = notificationType == DXCoreNotificationType::AdapterListStale ? list != NULL : adapter != NULL;

    /* TODO: deliver adapter list, adapter removal, budget and teardown events as they happen */
    AcquireSRWLockExclusive(&m_lock);
    if (!++m_next_cookie) ++m_next_cookie;
    for (i = 0; matches && i < ARRAYSIZE(m_notifications); i++)
    {
        if (!m_notifications[i].Cookie)
        {
            m_notifications[i].Cookie = m_next_cookie;
            m_notifications[i].Object = dxCoreObject;
            m_notifications[i].Type = notificationType;
            m_notifications[i].Callback = callbackFunction;
            m_notifications[i].Context = callbackContext;
            *eventCookie = m_next_cookie;
            if (notificationType == DXCoreNotificationType::AdapterBudgetChange
                    || notificationType == DXCoreNotificationType::AdapterHardwareContentProtectionTeardown)
                QueueDelivery(i, m_next_cookie);
            break;
        }
    }
    ReleaseSRWLockExclusive(&m_lock);
    if (!matches) return E_INVALIDARG;
    return i < ARRAYSIZE(m_notifications) ? S_OK : E_OUTOFMEMORY;
}

struct NotificationDelivery
{
    Factory *Owner;
    UINT Index;
    uint32_t Cookie;
};

static VOID CALLBACK deliver_notification(PTP_CALLBACK_INSTANCE instance, void *parameter)
{
    NotificationDelivery *delivery = (NotificationDelivery *)parameter;

    delivery->Owner->Deliver(delivery->Index, delivery->Cookie);
    delivery->Owner->Release();
    HeapFree(GetProcessHeap(), 0, delivery);
}

void Factory::QueueDelivery(UINT index, uint32_t cookie)
{
    NotificationDelivery *delivery;

    delivery = (NotificationDelivery *)HeapAlloc(GetProcessHeap(), 0, sizeof(*delivery));
    if (!delivery) return;
    delivery->Owner = this;
    delivery->Index = index;
    delivery->Cookie = cookie;
    AddRef();
    m_notifications[index].Pending++;
    if (!TrySubmitThreadpoolCallback(deliver_notification, delivery, NULL))
    {
        LONG ref;

        m_notifications[index].Pending--;
        ref = InterlockedDecrement(&m_ref);
        assert(ref > 0);
        (void)ref;
        HeapFree(GetProcessHeap(), 0, delivery);
    }
}

void Factory::Deliver(UINT index, uint32_t cookie)
{
    Notification *entry = &m_notifications[index];
    Notification call = {};

    AcquireSRWLockExclusive(&m_lock);
    assert(entry->Cookie == cookie);
    assert(entry->Pending > 0);
    if (!entry->Removed)
    {
        call = *entry;
        entry->RunningThread = GetCurrentThreadId();
        ReleaseSRWLockExclusive(&m_lock);
        call.Callback(call.Type, call.Object, call.Context);
        AcquireSRWLockExclusive(&m_lock);
        assert(entry->Cookie == cookie);
        entry->RunningThread = 0;
    }
    if (!--entry->Pending && entry->Removed)
        memset(entry, 0, sizeof(*entry));
    WakeAllConditionVariable(&m_idle);
    ReleaseSRWLockExclusive(&m_lock);
}

HRESULT STDMETHODCALLTYPE Factory::UnregisterEventNotification(uint32_t eventCookie)
{
    Notification *entry = NULL;
    UINT i;

    AcquireSRWLockExclusive(&m_lock);
    for (i = 0; eventCookie && i < ARRAYSIZE(m_notifications); i++)
    {
        if (m_notifications[i].Cookie == eventCookie && !m_notifications[i].Removed)
        {
            entry = &m_notifications[i];
            break;
        }
    }
    if (!entry)
    {
        ReleaseSRWLockExclusive(&m_lock);
        return E_INVALIDARG;
    }
    entry->Removed = TRUE;
    if (entry->RunningThread != GetCurrentThreadId())
    {
        while (entry->Cookie == eventCookie && entry->Pending)
            SleepConditionVariableSRW(&m_idle, &m_lock, INFINITE, 0);
        if (entry->Cookie == eventCookie)
            memset(entry, 0, sizeof(*entry));
    }
    ReleaseSRWLockExclusive(&m_lock);
    return S_OK;
}

extern "C" HRESULT WINAPI DXCoreCreateAdapterFactory(REFIID riid, void **ppvFactory)
{
    Factory *factory;
    HRESULT hr;

    if (!ppvFactory) return E_POINTER;
    *ppvFactory = NULL;

    AcquireSRWLockExclusive(&g_factory_lock);
    if ((factory = g_factory))
        factory->AddRef();
    else if ((factory = g_factory = new Factory()))
        ;
    ReleaseSRWLockExclusive(&g_factory_lock);
    if (!factory) return E_OUTOFMEMORY;

    hr = factory->QueryInterface(riid, ppvFactory);
    factory->Release();
    return hr;
}

#define DXC_D3DKMT_ENTRY(Name, Type) \
extern "C" NTSTATUS APIENTRY DxcD3DKMT##Name(Type *Args) \
{ \
    return D3DKMT##Name(Args); \
}

DXC_D3DKMT_ENTRY(CreateAllocation, D3DKMT_CREATEALLOCATION)
DXC_D3DKMT_ENTRY(OpenResource, D3DKMT_OPENRESOURCE)
DXC_D3DKMT_ENTRY(CreateSynchronizationObject, D3DKMT_CREATESYNCHRONIZATIONOBJECT)
DXC_D3DKMT_ENTRY(WaitForSynchronizationObject, const D3DKMT_WAITFORSYNCHRONIZATIONOBJECT)
DXC_D3DKMT_ENTRY(SignalSynchronizationObject, const D3DKMT_SIGNALSYNCHRONIZATIONOBJECT)
DXC_D3DKMT_ENTRY(SetVidPnSourceOwner, const D3DKMT_SETVIDPNSOURCEOWNER)
DXC_D3DKMT_ENTRY(SetVidPnSourceOwner1, const D3DKMT_SETVIDPNSOURCEOWNER1)

#undef DXC_D3DKMT_ENTRY

/* No graphics kernel service stands behind this entry any more */
extern "C" NTSTATUS APIENTRY DxcD3DKMTSetDisplayPrivateDriverFormat(const D3DKMT_SETDISPLAYPRIVATEDRIVERFORMAT *Args)
{
    UNREFERENCED_PARAMETER(Args);
    return STATUS_PROCEDURE_NOT_FOUND;
}

struct TrimRegistration
{
    TrimRegistration *next;
    PFND3DKMT_TRIMNOTIFICATIONCALLBACK callback;
    void *context;
};

static SRWLOCK g_trim_lock = SRWLOCK_INIT;
static TrimRegistration *g_trim_registrations;

/* TODO: call the registered callbacks when video memory has to be trimmed */
extern "C" NTSTATUS APIENTRY DxcD3DKMTRegisterTrimNotification(D3DKMT_REGISTERTRIMNOTIFICATION *Args)
{
    PFND3DKMT_TRIMNOTIFICATIONCALLBACK callback = Args->Callback;
    void *context = Args->Context;
    TrimRegistration *registration;

    registration = static_cast<TrimRegistration *>(HeapAlloc(GetProcessHeap(), 0, sizeof(*registration)));
    if (!registration)
        return STATUS_NO_MEMORY;
    registration->callback = callback;
    registration->context = context;
    AcquireSRWLockExclusive(&g_trim_lock);
    registration->next = g_trim_registrations;
    g_trim_registrations = registration;
    ReleaseSRWLockExclusive(&g_trim_lock);
    Args->Handle = registration;
    return STATUS_SUCCESS;
}

/* A handle removes its registration, a callback without a handle all registrations of that callback */
extern "C" NTSTATUS APIENTRY DxcD3DKMTUnregisterTrimNotification(D3DKMT_UNREGISTERTRIMNOTIFICATION *Args)
{
    PFND3DKMT_TRIMNOTIFICATIONCALLBACK callback = Args->Callback;
    void *handle = Args->Handle;
    TrimRegistration *removed = NULL;
    TrimRegistration **link;
    TrimRegistration *registration;
    NTSTATUS status = handle ? STATUS_INVALID_PARAMETER : STATUS_SUCCESS;

    AcquireSRWLockExclusive(&g_trim_lock);
    for (link = &g_trim_registrations; (registration = *link);)
    {
        if (handle ? registration != handle : registration->callback != callback)
        {
            link = &registration->next;
            continue;
        }
        *link = registration->next;
        registration->next = removed;
        removed = registration;
        status = STATUS_SUCCESS;
    }
    ReleaseSRWLockExclusive(&g_trim_lock);
    while ((registration = removed))
    {
        removed = registration->next;
        HeapFree(GetProcessHeap(), 0, registration);
    }
    return status;
}

/* FIXME: every resource list tried is refused; whether a list of primary resources can ever be pinned is not known */
extern "C" NTSTATUS APIENTRY DxcD3DKMTPinDirectFlipResources(const D3DKMT_PINDIRECTFLIPRESOURCES *Args)
{
    UNREFERENCED_PARAMETER(Args);
    return STATUS_INVALID_PARAMETER;
}

/* FIXME: every resource list tried is refused; whether a pinned list can ever be unpinned is not known */
extern "C" NTSTATUS APIENTRY DxcD3DKMTUnpinDirectFlipResources(const D3DKMT_UNPINDIRECTFLIPRESOURCES *Args)
{
    UNREFERENCED_PARAMETER(Args);
    return STATUS_INVALID_PARAMETER;
}

/* TODO: starting a Miracast display device; its argument structure is not public, the call fails as without a sink */
extern "C" NTSTATUS APIENTRY DxcD3DKMTNetDispStartMiracastDisplayDevice(void *Argument1, void *Argument2)
{
    UNREFERENCED_PARAMETER(Argument1);
    UNREFERENCED_PARAMETER(Argument2);
    return (NTSTATUS)0x80000008;
}

/* TODO: starting a Miracast display device; its argument structure is not public, the call fails as without a sink */
extern "C" NTSTATUS APIENTRY DxcD3DKMTNetDispStartMiracastDisplayDevice2(void *Argument1, void *Argument2, void *Argument3)
{
    UNREFERENCED_PARAMETER(Argument1);
    UNREFERENCED_PARAMETER(Argument2);
    UNREFERENCED_PARAMETER(Argument3);
    return (NTSTATUS)0x80000008;
}

/* TODO: the interfaces of the object ordinal 218 creates; only IUnknown is known */
class Ordinal218Object final : public IUnknown
{
    LONG m_refs = 1;

public:
    static void *operator new(size_t size) noexcept { return HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, size); }
    static void operator delete(void *ptr) noexcept { HeapFree(GetProcessHeap(), 0, ptr); }

    STDMETHODIMP QueryInterface(REFIID riid, void **ppv) override
    {
        if (!ppv)
            return E_POINTER;
        *ppv = NULL;
        if (!IsEqualGUID(riid, IID_IUnknown))
            return E_NOINTERFACE;
        *ppv = static_cast<IUnknown *>(this);
        AddRef();
        return S_OK;
    }
    STDMETHODIMP_(ULONG) AddRef() override
    {
        LONG refs = InterlockedIncrement(&m_refs);

        assert(refs > 1);
        return (ULONG)refs;
    }
    STDMETHODIMP_(ULONG) Release() override
    {
        LONG refs = InterlockedDecrement(&m_refs);

        assert(refs >= 0);
        if (!refs)
            delete this;
        return (ULONG)refs;
    }
};

extern "C" HRESULT WINAPI DxcCreateOrdinal218Object(REFIID riid, void **ppv)
{
    Ordinal218Object *object;
    HRESULT hr;

    if (!ppv)
        return E_POINTER;
    *ppv = NULL;
    if (!IsEqualGUID(riid, IID_IUnknown))
        return E_NOINTERFACE;
    if (!(object = new Ordinal218Object()))
        return E_OUTOFMEMORY;
    hr = object->QueryInterface(riid, ppv);
    object->Release();
    return hr;
}
