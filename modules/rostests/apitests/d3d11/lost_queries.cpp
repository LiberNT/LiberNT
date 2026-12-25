/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests what the queries of a Direct3D 11 device answer once the device is lost
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <windows.h>
#include <d3d11.h>
#include <d3dkmthk.h>

static FARPROC Resolve(const char *Name)
{
    static const char *const Prefixes[] = { "NtGdiDdDDI", "NtDxgk" };
    FARPROC Proc = GetProcAddress(GetModuleHandleA("gdi32.dll"), Name);
    const HMODULE Services = LoadLibraryA("win32u.dll");
    char Service[96];

    /* Windows PE forwards the gdi32 entry points to an API set it does not ship */
    for (UINT Index = 0; Index < ARRAYSIZE(Prefixes) && !Proc && Services; ++Index)
    {
        lstrcpyA(Service, Prefixes[Index]);
        lstrcatA(Service, Name + 6);
        Proc = GetProcAddress(Services, Service);
    }
    return Proc;
}

template <typename T> static T Entry(const char *Name)
{
    const T Proc = reinterpret_cast<T>(Resolve(Name));

    ok(Proc != NULL, "%s is missing\n", Name);
    return Proc;
}

static const UINT HandleRange = 0x2000;
static BYTE Devices[2 * HandleRange];
static const D3D11_QUERY Kinds[] = { D3D11_QUERY_EVENT, D3D11_QUERY_OCCLUSION, D3D11_QUERY_TIMESTAMP };

/* Everything the test holds, released in one place however far the setup came */
struct LostDevice
{
    PFND3DKMT_ENUMADAPTERS2 EnumAdapters;
    PFND3DKMT_CLOSEADAPTER CloseAdapter;
    PFND3DKMT_CREATEDEVICE CreateDevice;
    PFND3DKMT_DESTROYDEVICE DestroyDevice;
    PFND3DKMT_GETDEVICESTATE GetState;
    PFND3DKMT_MARKDEVICEASERROR Mark;
    D3DKMT_ADAPTERINFO Adapters[16];
    UINT AdapterCount;
    D3DKMT_HANDLE Own, Runtime;
    ID3D11Device *Device;
    ID3D11DeviceContext *Context;
    ID3D11Query *Queries[ARRAYSIZE(Kinds)];

    bool IsDevice(D3DKMT_HANDLE Handle) const
    {
        D3DKMT_GETDEVICESTATE State = {};

        State.hDevice = Handle;
        State.StateType = D3DKMT_DEVICESTATE_EXECUTION;
        return GetState(&State) == 0;
    }

    /* A kernel device of our own tells where the handles of this process lie */
    bool CreateOwnDevice()
    {
        D3DKMT_ENUMADAPTERS2 List = {};
        D3DKMT_CREATEDEVICE Create = {};
        NTSTATUS Status;

        EnumAdapters = Entry<PFND3DKMT_ENUMADAPTERS2>("D3DKMTEnumAdapters2");
        CloseAdapter = Entry<PFND3DKMT_CLOSEADAPTER>("D3DKMTCloseAdapter");
        CreateDevice = Entry<PFND3DKMT_CREATEDEVICE>("D3DKMTCreateDevice");
        DestroyDevice = Entry<PFND3DKMT_DESTROYDEVICE>("D3DKMTDestroyDevice");
        GetState = Entry<PFND3DKMT_GETDEVICESTATE>("D3DKMTGetDeviceState");
        Mark = Entry<PFND3DKMT_MARKDEVICEASERROR>("D3DKMTMarkDeviceAsError");
        if (!EnumAdapters || !CloseAdapter || !CreateDevice || !DestroyDevice || !GetState || !Mark)
            return false;

        List.NumAdapters = ARRAYSIZE(Adapters);
        List.pAdapters = Adapters;
        Status = EnumAdapters(&List);
        ok(Status == 0 && List.NumAdapters, "D3DKMTEnumAdapters2: %#lx, %lu adapters\n", Status, List.NumAdapters);
        if (Status != 0 || !List.NumAdapters)
            return false;
        AdapterCount = List.NumAdapters;

        Create.hAdapter = Adapters[0].hAdapter;
        Status = CreateDevice(&Create);
        ok(Status == 0, "D3DKMTCreateDevice: %#lx\n", Status);
        if (Status != 0)
            return false;
        Own = Create.hDevice;
        return true;
    }

    bool CreateRuntimeDevice()
    {
        HRESULT Hr;

        for (UINT Index = 0; Index < ARRAYSIZE(Devices); ++Index)
            Devices[Index] = IsDevice(Own - HandleRange + Index);
        Hr = D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, 0, NULL, 0, D3D11_SDK_VERSION, &Device, NULL, &Context);
        if (FAILED(Hr))
            Hr = D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_WARP, NULL, 0, NULL, 0, D3D11_SDK_VERSION, &Device, NULL, &Context);
        ok(Hr == S_OK, "D3D11CreateDevice: %#lx\n", Hr);
        if (FAILED(Hr))
            return false;
        for (UINT Index = 0; Index < ARRAYSIZE(Devices) && !Runtime; ++Index)
            if (!Devices[Index] && IsDevice(Own - HandleRange + Index))
                Runtime = Own - HandleRange + Index;
        ok(Runtime != 0, "the kernel device of the Direct3D device was not found\n");
        return Runtime != 0;
    }

    bool IssueQueries()
    {
        D3D11_QUERY_DESC Desc = {};
        HRESULT Hr;

        for (UINT Index = 0; Index < ARRAYSIZE(Queries); ++Index)
        {
            Desc.Query = Kinds[Index];
            Hr = Device->CreateQuery(&Desc, &Queries[Index]);
            ok(Hr == S_OK, "query %u: %#lx\n", Index, Hr);
            if (FAILED(Hr))
                return false;
            if (Kinds[Index] == D3D11_QUERY_OCCLUSION)
                Context->Begin(Queries[Index]);
            Context->End(Queries[Index]);
        }
        return true;
    }

    bool Lose()
    {
        D3DKMT_MARKDEVICEASERROR Error = {};
        NTSTATUS Status;

        ok(Device->GetDeviceRemovedReason() == S_OK, "the device is lost before the test\n");
        Error.hDevice = Runtime;
        Error.Reason = D3DKMT_DEVICE_ERROR_REASON_GENERIC;
        Status = Mark(&Error);
        ok(Status == 0, "D3DKMTMarkDeviceAsError: %#lx\n", Status);
        return Status == 0;
    }

    void Check()
    {
        D3D11_QUERY_DESC Desc = {};
        ID3D11Query *Late = NULL;
        UINT64 Data = 0;
        HRESULT Hr;

        for (UINT Round = 0; Round < 3; ++Round)
            for (UINT Index = 0; Index < ARRAYSIZE(Queries); ++Index)
            {
                Hr = Context->GetData(Queries[Index], &Data, Queries[Index]->GetDataSize(), 0);
                ok(Hr == DXGI_ERROR_DEVICE_REMOVED, "round %u, query %u: %#lx\n", Round, Index, Hr);
            }
        Hr = Device->GetDeviceRemovedReason();
        ok(Hr == DXGI_ERROR_DEVICE_RESET, "removed reason %#lx\n", Hr);
        Hr = Context->GetData(Queries[0], NULL, 0, D3D11_ASYNC_GETDATA_DONOTFLUSH);
        ok(Hr == DXGI_ERROR_DEVICE_REMOVED, "a poll without a flush: %#lx\n", Hr);
        Desc.Query = D3D11_QUERY_EVENT;
        Hr = Device->CreateQuery(&Desc, &Late);
        ok(Hr == DXGI_ERROR_DEVICE_REMOVED && !Late, "a query of the lost device: %#lx, %p\n", Hr, Late);
        if (Late)
            Late->Release();
    }

    void Release()
    {
        D3DKMT_DESTROYDEVICE Destroy = {};
        D3DKMT_CLOSEADAPTER Close = {};
        NTSTATUS Status;
        ULONG Left;

        for (UINT Index = 0; Index < ARRAYSIZE(Queries); ++Index)
            if (Queries[Index])
                Queries[Index]->Release();
        if (Context)
            Context->Release();
        if (Device)
        {
            Left = Device->Release();
            ok(Left == 0, "%lu references are left\n", Left);
        }
        if (Own)
        {
            Destroy.hDevice = Own;
            Status = DestroyDevice(&Destroy);
            ok(Status == 0, "D3DKMTDestroyDevice: %#lx\n", Status);
        }
        for (UINT Index = 0; Index < AdapterCount; ++Index)
        {
            Close.hAdapter = Adapters[Index].hAdapter;
            Status = CloseAdapter(&Close);
            ok(Status == 0, "closing adapter %u: %#lx\n", Index, Status);
        }
    }
};

START_TEST(lost_queries)
{
    static LostDevice Test;

    if (Test.CreateOwnDevice() && Test.CreateRuntimeDevice() && Test.IssueQueries() && Test.Lose())
        Test.Check();
    Test.Release();
}
