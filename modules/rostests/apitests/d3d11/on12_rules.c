/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the argument rules of D3D11On12CreateDevice and the interfaces of its device
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#define COBJMACROS
#define INITGUID
#include <d3d11_4.h>
#include <d3d12.h>
#include <d3d11on12.h>

static PFN_D3D11ON12_CREATE_DEVICE CreateOn12;
static ID3D12Device *Device12;
static ID3D12CommandQueue *Queue;

#define check_on12(Wanted, Text, ...) do { HRESULT HrGot; \
    Device = NULL; \
    HrGot = CreateOn12((IUnknown *)Device12, __VA_ARGS__); \
    ok(HrGot == (HRESULT)(Wanted), "%s returned %#lx, expected %#lx\n", Text, HrGot, (HRESULT)(Wanted)); \
    if (Device) ID3D11Device_Release(Device); } while (0)

static void TestArguments(void)
{
    D3D_FEATURE_LEVEL Levels[2] = { D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0 }, High = D3D_FEATURE_LEVEL_12_2, Chosen;
    D3D12_COMMAND_QUEUE_DESC Desc = { D3D12_COMMAND_LIST_TYPE_COMPUTE };
    ID3D12CommandQueue *Compute = NULL, *Copy = NULL, *Second = NULL, *Endless = NULL;
    IUnknown *Queues[2] = { (IUnknown *)Queue, NULL };
    ID3D11DeviceContext *Context = NULL;
    ID3D11Device *Device;

    check_on12(E_INVALIDARG, "the level output inside the level list", 0, Levels, 2, Queues, 1, 0, &Device, NULL, &Levels[1]);
    ok(Levels[1] == D3D_FEATURE_LEVEL_11_0, "the level list was written, %#x\n", Levels[1]);
    Chosen = 0x77;
    check_on12(E_INVALIDARG, "two nodes", 0, NULL, 0, Queues, 1, 3, &Device, NULL, &Chosen);
    ok(Chosen == 0, "two nodes: level %#x\n", Chosen);
    check_on12(E_INVALIDARG, "a missing node", 0, NULL, 0, Queues, 1, 2, &Device, NULL, NULL);
    check_on12(E_INVALIDARG, "a count without queues", 0, NULL, 0, NULL, 1, 0, &Device, NULL, NULL);
    check_on12(E_INVALIDARG, "queues without a count", 0, NULL, 0, Queues, 0, 0, &Device, NULL, NULL);

    Queues[1] = (IUnknown *)Device12;
    check_on12(E_INVALIDARG, "a device as the second queue", 0, NULL, 0, Queues, 2, 0, &Device, NULL, NULL);
    Queues[0] = (IUnknown *)Device12;
    check_on12(E_INVALIDARG, "a device as the only queue", 0, NULL, 0, Queues, 1, 0, &Device, NULL, NULL);
    Queues[0] = (IUnknown *)Queue;

    ID3D12Device_CreateCommandQueue(Device12, &Desc, &IID_ID3D12CommandQueue, (void **)&Compute);
    Queues[1] = (IUnknown *)Compute;
    check_on12(E_INVALIDARG, "a direct and a compute queue", 0, NULL, 0, Queues, 2, 0, &Device, NULL, NULL);
    check_on12(E_INVALIDARG, "a compute queue", 0, NULL, 0, &Queues[1], 1, 0, &Device, NULL, NULL);
    Desc.Type = D3D12_COMMAND_LIST_TYPE_COPY;
    ID3D12Device_CreateCommandQueue(Device12, &Desc, &IID_ID3D12CommandQueue, (void **)&Copy);
    Queues[1] = (IUnknown *)Copy;
    check_on12(E_INVALIDARG, "a direct and a copy queue", 0, NULL, 0, Queues, 2, 0, &Device, NULL, NULL);
    check_on12(E_INVALIDARG, "a copy queue", 0, NULL, 0, &Queues[1], 1, 0, &Device, NULL, NULL);
    Desc.Type = D3D12_COMMAND_LIST_TYPE_DIRECT;
    ID3D12Device_CreateCommandQueue(Device12, &Desc, &IID_ID3D12CommandQueue, (void **)&Second);
    Queues[1] = (IUnknown *)Second;
    check_on12(E_INVALIDARG, "two direct queues", 0, NULL, 0, Queues, 2, 0, &Device, NULL, NULL);

    check_on12(E_INVALIDARG, "a timed queue without timeouts", D3D11_CREATE_DEVICE_DISABLE_GPU_TIMEOUT, NULL, 0, Queues, 1, 0, &Device, NULL, NULL);
    Desc.Flags = D3D12_COMMAND_QUEUE_FLAG_DISABLE_GPU_TIMEOUT;
    if (SUCCEEDED(ID3D12Device_CreateCommandQueue(Device12, &Desc, &IID_ID3D12CommandQueue, (void **)&Endless)))
    {
        Queues[1] = (IUnknown *)Endless;
        check_on12(S_OK, "an endless queue without timeouts", D3D11_CREATE_DEVICE_DISABLE_GPU_TIMEOUT, NULL, 0, &Queues[1], 1, 0, &Device, NULL, NULL);
        check_on12(S_OK, "an endless queue with timeouts", 0, NULL, 0, &Queues[1], 1, 0, &Device, NULL, NULL);
    }

    Chosen = 0x77;
    check_on12(DXGI_ERROR_UNSUPPORTED, "level 12_2", 0, &High, 1, Queues, 1, 0, &Device, NULL, &Chosen);
    ok(Chosen == 0, "level 12_2: level %#x\n", Chosen);
    Chosen = 0x77;
    check_on12(S_FALSE, "no outputs", 0, NULL, 0, Queues, 1, 0, NULL, NULL, &Chosen);
    ok(Chosen == D3D_FEATURE_LEVEL_11_0, "no outputs: level %#x\n", Chosen);
    check_on12(S_OK, "only a context", 0, NULL, 0, Queues, 1, 0, NULL, &Context, &Chosen);
    ok(Context != NULL, "only a context: none returned\n");
    if (Context)
        ID3D11DeviceContext_Release(Context);
    Chosen = 0x77;
    check_on12(S_OK, "two levels", 0, Levels, 2, Queues, 1, 0, &Device, NULL, &Chosen);
    ok(Chosen == D3D_FEATURE_LEVEL_11_1, "two levels: level %#x\n", Chosen);
    check_on12(S_OK, "no queue", 0, NULL, 0, NULL, 0, 0, &Device, NULL, &Chosen);
    ok(Chosen == D3D_FEATURE_LEVEL_11_0, "no queue: level %#x\n", Chosen);
    check_on12(S_OK, "the first node", 0, NULL, 0, Queues, 1, 1, &Device, NULL, NULL);

    if (Compute) ID3D12CommandQueue_Release(Compute);
    if (Copy) ID3D12CommandQueue_Release(Copy);
    if (Second) ID3D12CommandQueue_Release(Second);
    if (Endless) ID3D12CommandQueue_Release(Endless);
}

static void TestInterfaces(void)
{
    static const struct { const char *Name; const GUID *Iid; HRESULT Result; } Cases[] =
    {
        { "ID3D11On12Device", &IID_ID3D11On12Device, S_OK },
        { "ID3D11On12Device1", &IID_ID3D11On12Device1, S_OK },
        { "ID3D11On12Device2", &IID_ID3D11On12Device2, S_OK },
        { "ID3D11Device5", &IID_ID3D11Device5, S_OK },
        { "ID3D11VideoDevice", &IID_ID3D11VideoDevice, E_NOINTERFACE },
        { "ID3D11VideoDevice1", &IID_ID3D11VideoDevice1, E_NOINTERFACE },
        { "ID3D12Device", &IID_ID3D12Device, E_NOINTERFACE },
    };
    ID3D11DeviceContext *Context = NULL;
    ID3D11On12Device1 *On12 = NULL;
    ID3D12Device *Back = NULL;
    ID3D11Device *Device = NULL;
    IUnknown *Face;
    UINT Index;
    HRESULT hr;

    hr = CreateOn12((IUnknown *)Device12, 0, NULL, 0, (IUnknown **)&Queue, 1, 0, &Device, &Context, NULL);
    ok(hr == S_OK, "D3D11On12CreateDevice returned %#lx\n", hr);
    if (FAILED(hr))
        return;
    for (Index = 0; Index < ARRAYSIZE(Cases); Index++)
    {
        Face = NULL;
        hr = ID3D11Device_QueryInterface(Device, Cases[Index].Iid, (void **)&Face);
        ok(hr == Cases[Index].Result, "%s: %#lx, expected %#lx\n", Cases[Index].Name, hr, Cases[Index].Result);
        if (Face)
            IUnknown_Release(Face);
    }
    Face = NULL;
    hr = ID3D11DeviceContext_QueryInterface(Context, &IID_ID3D11VideoContext, (void **)&Face);
    ok(hr == S_OK, "ID3D11VideoContext: %#lx\n", hr);
    if (Face)
        IUnknown_Release(Face);
    if (SUCCEEDED(ID3D11Device_QueryInterface(Device, &IID_ID3D11On12Device1, (void **)&On12)))
    {
        hr = ID3D11On12Device1_GetD3D12Device(On12, &IID_ID3D12Device, &Back);
        ok(hr == S_OK && Back == Device12, "GetD3D12Device returned %#lx and %p, expected %p\n", hr, Back, Device12);
        if (Back)
            ID3D12Device_Release(Back);
        ID3D11On12Device1_Release(On12);
    }
    ID3D11DeviceContext_Release(Context);
    ID3D11Device_Release(Device);
}

START_TEST(on12_rules)
{
    D3D12_COMMAND_QUEUE_DESC Desc = { D3D12_COMMAND_LIST_TYPE_DIRECT };
    PFN_D3D12_CREATE_DEVICE Create12 = (PFN_D3D12_CREATE_DEVICE)GetProcAddress(LoadLibraryW(L"d3d12.dll"), "D3D12CreateDevice");
    HRESULT hr;

    CreateOn12 = (PFN_D3D11ON12_CREATE_DEVICE)GetProcAddress(LoadLibraryW(L"d3d11.dll"), "D3D11On12CreateDevice");
    ok(Create12 && CreateOn12, "a creation entry is missing\n");
    if (!Create12 || !CreateOn12)
        return;
    hr = Create12(NULL, D3D_FEATURE_LEVEL_11_0, &IID_ID3D12Device, (void **)&Device12);
    ok(hr == S_OK, "D3D12CreateDevice returned %#lx\n", hr);
    if (FAILED(hr))
        return;
    hr = ID3D12Device_CreateCommandQueue(Device12, &Desc, &IID_ID3D12CommandQueue, (void **)&Queue);
    ok(hr == S_OK, "CreateCommandQueue returned %#lx\n", hr);
    if (SUCCEEDED(hr))
    {
        TestArguments();
        TestInterfaces();
        ID3D12CommandQueue_Release(Queue);
    }
    ID3D12Device_Release(Device12);
}
