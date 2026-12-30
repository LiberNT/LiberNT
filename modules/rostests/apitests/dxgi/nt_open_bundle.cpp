/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test what the kernel hands out for the NT handle of a shared texture
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#undef DXGKDDI_INTERFACE_VERSION
#define DXGKDDI_INTERFACE_VERSION 0x11007
#include <apitest.h>
#define WIN32_NO_STATUS
#include <initguid.h>
#include <d3d11_1.h>
#include <dxgi1_2.h>
#include <d3dkmthk.h>
#include <ndk/rtlfuncs.h>

#define DROP(Object) do { if (Object) (Object)->Release(); (Object) = NULL; } while (0)

struct Opened
{
    D3DKMT_OPENRESOURCEFROMNTHANDLE Open;
    D3DDDI_OPENALLOCATIONINFO2 Allocations[8];
    BYTE Runtime[512], Resource[4096], Driver[16384];
};

static NTSTATUS OpenBundle(D3DKMT_HANDLE Device, HANDLE Shared, void *MutexData, UINT MutexSize, Opened *Result)
{
    D3DKMT_QUERYRESOURCEINFOFROMNTHANDLE Query = {};
    NTSTATUS Status;

    ZeroMemory(Result, sizeof(*Result));
    Query.hDevice = Device;
    Query.hNtHandle = Shared;
    Status = D3DKMTQueryResourceInfoFromNtHandle(&Query);
    ok(Status == STATUS_SUCCESS, "D3DKMTQueryResourceInfoFromNtHandle returned %#lx\n", Status);
    if (!NT_SUCCESS(Status))
        return Status;
    ok(Query.NumAllocations && Query.NumAllocations <= ARRAYSIZE(Result->Allocations) && Query.PrivateRuntimeDataSize <= sizeof(Result->Runtime) &&
       Query.ResourcePrivateDriverDataSize <= sizeof(Result->Resource) && Query.TotalPrivateDriverDataSize <= sizeof(Result->Driver),
       "%u allocations, sizes %u %u %u\n", Query.NumAllocations, Query.PrivateRuntimeDataSize, Query.ResourcePrivateDriverDataSize, Query.TotalPrivateDriverDataSize);
    Result->Open.hDevice = Device;
    Result->Open.hNtHandle = Shared;
    Result->Open.NumAllocations = Query.NumAllocations;
    Result->Open.pOpenAllocationInfo2 = Result->Allocations;
    Result->Open.PrivateRuntimeDataSize = Query.PrivateRuntimeDataSize;
    Result->Open.pPrivateRuntimeData = Result->Runtime;
    Result->Open.ResourcePrivateDriverDataSize = Query.ResourcePrivateDriverDataSize;
    Result->Open.pResourcePrivateDriverData = Result->Resource;
    Result->Open.TotalPrivateDriverDataBufferSize = Query.TotalPrivateDriverDataSize;
    Result->Open.pTotalPrivateDriverDataBuffer = Result->Driver;
    Result->Open.hKeyedMutex = Result->Open.hSyncObject = 0xdeadbeef;
    Result->Open.pKeyedMutexPrivateRuntimeData = MutexData;
    Result->Open.KeyedMutexPrivateRuntimeDataSize = MutexSize;
    return D3DKMTOpenResourceFromNtHandle(&Result->Open);
}

static void CloseBundle(D3DKMT_HANDLE Device, Opened *Result)
{
    D3DKMT_DESTROYALLOCATION Destroy = {};
    D3DKMT_DESTROYKEYEDMUTEX Mutex = {};
    D3DKMT_DESTROYSYNCHRONIZATIONOBJECT Sync = {};
    NTSTATUS Status;

    if (Result->Open.hSyncObject)
    {
        Sync.hSyncObject = Result->Open.hSyncObject;
        Status = D3DKMTDestroySynchronizationObject(&Sync);
        ok(Status == STATUS_SUCCESS, "D3DKMTDestroySynchronizationObject returned %#lx\n", Status);
    }
    if (Result->Open.hKeyedMutex)
    {
        Mutex.hKeyedMutex = Result->Open.hKeyedMutex;
        Status = D3DKMTDestroyKeyedMutex(&Mutex);
        ok(Status == STATUS_SUCCESS, "D3DKMTDestroyKeyedMutex returned %#lx\n", Status);
    }
    Destroy.hDevice = Device;
    Destroy.hResource = Result->Open.hResource;
    Status = D3DKMTDestroyAllocation(&Destroy);
    ok(Status == STATUS_SUCCESS, "D3DKMTDestroyAllocation returned %#lx\n", Status);
}

/* The opened mutex and the one of the creating texture are the same object */
static void TestOneMutex(ID3D11Texture2D *Texture, D3DKMT_HANDLE Handle)
{
    D3DKMT_ACQUIREKEYEDMUTEX Acquire = {};
    D3DKMT_RELEASEKEYEDMUTEX Release = {};
    LARGE_INTEGER Now = {};
    IDXGIKeyedMutex *Mutex = NULL;
    NTSTATUS Status;
    HRESULT hr;

    hr = Texture->QueryInterface(IID_PPV_ARGS(&Mutex));
    ok(hr == S_OK, "IDXGIKeyedMutex returned %#lx\n", hr);
    if (!Mutex)
        return;
    Acquire.hKeyedMutex = Handle;
    Acquire.pTimeout = &Now;
    Status = D3DKMTAcquireKeyedMutex(&Acquire);
    ok(Status == STATUS_SUCCESS, "D3DKMTAcquireKeyedMutex returned %#lx\n", Status);
    hr = Mutex->AcquireSync(0, 0);
    ok(hr == WAIT_TIMEOUT, "AcquireSync of a held mutex returned %#lx\n", hr);
    Release.hKeyedMutex = Handle;
    Release.Key = 5;
    Release.FenceValue = Acquire.FenceValue;
    Status = D3DKMTReleaseKeyedMutex(&Release);
    ok(Status == STATUS_SUCCESS, "D3DKMTReleaseKeyedMutex returned %#lx\n", Status);
    hr = Mutex->AcquireSync(5, 0);
    ok(hr == S_OK, "AcquireSync with the released key returned %#lx\n", hr);
    Status = D3DKMTAcquireKeyedMutex(&Acquire);
    ok(Status == STATUS_TIMEOUT, "D3DKMTAcquireKeyedMutex of a held mutex returned %#lx\n", Status);
    hr = Mutex->ReleaseSync(0);
    ok(hr == S_OK, "ReleaseSync returned %#lx\n", hr);
    Status = D3DKMTAcquireKeyedMutex(&Acquire);
    ok(Status == STATUS_SUCCESS, "D3DKMTAcquireKeyedMutex after ReleaseSync returned %#lx\n", Status);
    Status = D3DKMTReleaseKeyedMutex(&Release);
    ok(Status == STATUS_SUCCESS, "D3DKMTReleaseKeyedMutex returned %#lx\n", Status);
    Mutex->Release();
}

/* An NT handle carries one object, or a resource with its mutex and its synchronization object */
static void TestShareRules(const D3DKMT_OPENRESOURCEFROMNTHANDLE *Open)
{
    const D3DKMT_HANDLE Resource = Open->hResource, Mutex = Open->hKeyedMutex, Sync = Open->hSyncObject;
    const struct { UINT Count; D3DKMT_HANDLE Objects[4]; NTSTATUS Expected; } Cases[] =
    {
        { 1, { Resource }, STATUS_SUCCESS },
        { 2, { Resource, Mutex }, STATUS_INVALID_PARAMETER },
        { 2, { Resource, Sync }, STATUS_INVALID_PARAMETER },
        { 3, { Resource, Mutex, Sync }, STATUS_SUCCESS },
        { 3, { Resource, Sync, Mutex }, STATUS_INVALID_PARAMETER },
        { 3, { Resource, Mutex, 0 }, STATUS_INVALID_PARAMETER },
        { 3, { Mutex, Resource, Sync }, STATUS_INVALID_PARAMETER },
        { 4, { Resource, Mutex, Sync, Sync }, STATUS_INVALID_PARAMETER },
        { 0, { Resource }, STATUS_INVALID_PARAMETER },
        { 1, { Mutex }, STATUS_INVALID_PARAMETER },
        { 2, { Mutex, Sync }, STATUS_INVALID_PARAMETER },
        { 1, { Sync }, STATUS_SUCCESS },
        { 2, { Sync, Mutex }, STATUS_INVALID_PARAMETER },
    };
    OBJECT_ATTRIBUTES Attributes;

    InitializeObjectAttributes(&Attributes, NULL, 0, NULL, NULL);
    for (UINT i = 0; i < ARRAYSIZE(Cases); ++i)
    {
        HANDLE Shared = NULL;
        NTSTATUS Status = D3DKMTShareObjects(Cases[i].Count, Cases[i].Objects, &Attributes, GENERIC_ALL, &Shared);

        ok(Status == Cases[i].Expected, "%u: D3DKMTShareObjects returned %#lx, expected %#lx\n", i, Status, Cases[i].Expected);
        ok(!Shared == !NT_SUCCESS(Status), "%u: handle %p\n", i, Shared);
        if (NT_SUCCESS(Status) && Shared)
            CloseHandle(Shared);
    }
}

static void TestTexture(ID3D11Device *Device, D3DKMT_HANDLE KernelDevice, BOOL Keyed)
{
    D3D11_TEXTURE2D_DESC Desc = { 16, 16, 1, 1, DXGI_FORMAT_R8G8B8A8_UNORM, { 1, 0 }, D3D11_USAGE_DEFAULT, D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE, 0,
                                  (UINT)(D3D11_RESOURCE_MISC_SHARED_NTHANDLE | (Keyed ? D3D11_RESOURCE_MISC_SHARED_KEYEDMUTEX : D3D11_RESOURCE_MISC_SHARED)) };
    static Opened First, Second;
    ID3D11Texture2D *Texture = NULL;
    IDXGIResource1 *Resource = NULL;
    HANDLE Shared = NULL;
    BYTE Data[4] = {};
    NTSTATUS Status;
    HRESULT hr;

    hr = Device->CreateTexture2D(&Desc, NULL, &Texture);
    ok(hr == S_OK, "keyed %u: CreateTexture2D returned %#lx\n", Keyed, hr);
    if (!Texture)
        return;
    hr = Texture->QueryInterface(IID_PPV_ARGS(&Resource));
    ok(hr == S_OK, "keyed %u: IDXGIResource1 returned %#lx\n", Keyed, hr);
    if (Resource)
    {
        hr = Resource->CreateSharedHandle(NULL, DXGI_SHARED_RESOURCE_READ | DXGI_SHARED_RESOURCE_WRITE, NULL, &Shared);
        ok(hr == S_OK, "keyed %u: CreateSharedHandle returned %#lx\n", Keyed, hr);
    }
    if (Shared)
    {
        /* The private data of the mutex is optional, the handles are not */
        Status = OpenBundle(KernelDevice, Shared, NULL, 0, &First);
        ok(Status == STATUS_SUCCESS, "keyed %u: opened without mutex data: %#lx\n", Keyed, Status);
        if (NT_SUCCESS(Status))
        {
            ok(First.Open.hResource != 0, "keyed %u: no resource\n", Keyed);
            ok(!First.Open.hKeyedMutex == !Keyed, "keyed %u: mutex %#x\n", Keyed, First.Open.hKeyedMutex);
            ok(!First.Open.hSyncObject == !Keyed, "keyed %u: synchronization object %#x\n", Keyed, First.Open.hSyncObject);
            Status = OpenBundle(KernelDevice, Shared, Data, sizeof(Data), &Second);
            ok(Status == STATUS_SUCCESS, "keyed %u: opened with mutex data: %#lx\n", Keyed, Status);
            if (NT_SUCCESS(Status))
            {
                ok(!Second.Open.hKeyedMutex == !Keyed, "keyed %u: mutex %#x\n", Keyed, Second.Open.hKeyedMutex);
                ok(!Second.Open.hSyncObject == !Keyed, "keyed %u: synchronization object %#x\n", Keyed, Second.Open.hSyncObject);
                CloseBundle(KernelDevice, &Second);
            }
            if (First.Open.hKeyedMutex)
            {
                TestOneMutex(Texture, First.Open.hKeyedMutex);
                TestShareRules(&First.Open);
            }
            CloseBundle(KernelDevice, &First);
        }
        CloseHandle(Shared);
    }
    DROP(Resource);
    DROP(Texture);
}

START_TEST(nt_open_bundle)
{
    PFN_D3D11_CREATE_DEVICE CreateDevice = (PFN_D3D11_CREATE_DEVICE)(void *)GetProcAddress(LoadLibraryW(L"d3d11.dll"), "D3D11CreateDevice");
    D3D_FEATURE_LEVEL Level = D3D_FEATURE_LEVEL_11_0;
    D3DKMT_OPENADAPTERFROMLUID Open = {};
    D3DKMT_CREATEDEVICE Create = {};
    D3DKMT_DESTROYDEVICE Destroy = {};
    D3DKMT_CLOSEADAPTER Close = {};
    DXGI_ADAPTER_DESC Desc = {};
    ID3D11Device *Device = NULL;
    IDXGIDevice *DxgiDevice = NULL;
    IDXGIAdapter *Adapter = NULL;
    NTSTATUS Status;
    HRESULT hr;

    ok(CreateDevice != NULL, "D3D11CreateDevice is missing\n");
    if (!CreateDevice)
        return;
    hr = CreateDevice(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, 0, &Level, 1, D3D11_SDK_VERSION, &Device, NULL, NULL);
    if (FAILED(hr))
    {
        skip("no Direct3D 11 device: %#lx\n", hr);
        return;
    }
    if (SUCCEEDED(Device->QueryInterface(IID_PPV_ARGS(&DxgiDevice))) && SUCCEEDED(DxgiDevice->GetAdapter(&Adapter)))
        Adapter->GetDesc(&Desc);
    Open.AdapterLuid = Desc.AdapterLuid;
    Status = D3DKMTOpenAdapterFromLuid(&Open);
    ok(Status == STATUS_SUCCESS, "D3DKMTOpenAdapterFromLuid returned %#lx\n", Status);
    Create.hAdapter = Open.hAdapter;
    if (NT_SUCCESS(Status))
    {
        Status = D3DKMTCreateDevice(&Create);
        ok(Status == STATUS_SUCCESS, "D3DKMTCreateDevice returned %#lx\n", Status);
        if (NT_SUCCESS(Status))
        {
            TestTexture(Device, Create.hDevice, FALSE);
            TestTexture(Device, Create.hDevice, TRUE);
            Destroy.hDevice = Create.hDevice;
            Status = D3DKMTDestroyDevice(&Destroy);
            ok(Status == STATUS_SUCCESS, "D3DKMTDestroyDevice returned %#lx\n", Status);
        }
        Close.hAdapter = Open.hAdapter;
        D3DKMTCloseAdapter(&Close);
    }
    DROP(Adapter);
    DROP(DxgiDevice);
    DROP(Device);
}
