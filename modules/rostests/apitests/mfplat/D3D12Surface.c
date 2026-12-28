/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check Media Foundation copies and locks of Direct3D 12 textures
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <apitest.h>
#include <initguid.h>
#include <dxgi1_4.h>
#include <d3d12.h>
#include <mfapi.h>
#include <mferror.h>

STDAPI RtwqStartup(void);
STDAPI RtwqShutdown(void);

typedef struct
{
    DXGI_FORMAT Format;
    PCSTR Name;
    UINT Bytes;
    BOOL Planar;
} TEST_FORMAT;

static const TEST_FORMAT Formats[] =
{
    { DXGI_FORMAT_NV12, "NV12", 1, TRUE },
    { DXGI_FORMAT_P010, "P010", 2, TRUE },
    { DXGI_FORMAT_P016, "P016", 2, TRUE },
    { DXGI_FORMAT_YUY2, "YUY2", 2, FALSE },
    { DXGI_FORMAT_AYUV, "AYUV", 4, FALSE },
    { DXGI_FORMAT_B8G8R8A8_UNORM, "BGRA", 4, FALSE }
};

static void CheckLength(IMFMediaBuffer *Media, DWORD Expected)
{
    DWORD Length = ~0u;
    HRESULT hr = IMFMediaBuffer_GetCurrentLength(Media, &Length);

    ok(hr == S_OK && Length == Expected, "GetCurrentLength returned %lx, %lu expected %lu\n", hr, Length, Expected);
}

static BOOL CheckRows(const BYTE *Scan, LONG Pitch, const BYTE *In, UINT Width, UINT Rows)
{
    UINT I;

    if (!Scan || Pitch < (LONG)Width) return FALSE;
    for (I = 0; I < Rows; ++I)
    {
        if (memcmp(Scan, In, Width)) return FALSE;
        Scan += Pitch;
        In += Width;
    }
    return TRUE;
}

static void CheckBuffer(IMFMediaBuffer *Media, IMF2DBuffer2 *Buffer, UINT Width, UINT Rows, UINT RowPitch, UINT64 FirstPlane)
{
    BYTE In[65536], Out[65536], *Scan, *Start;
    DWORD Size = Width * Rows, Length = 0, Current = ~0u, Max = 0;
    LONG Pitch;
    UINT I;
    HRESULT hr;

    ok(Size + 2 <= sizeof(Out), "Buffer too small for %lu bytes\n", Size);
    if (Size + 2 > sizeof(Out)) return;
    for (I = 0; I < Size; ++I)
        In[I] = (BYTE)(I * 13 + I / Width * 3);
    In[Size] = 0xee;
    hr = IMFMediaBuffer_GetMaxLength(Media, &Max);
    ok(hr == S_OK && Max == FirstPlane, "GetMaxLength returned %lx, %lu expected %I64u\n", hr, Max, FirstPlane);
    CheckLength(Media, 0);
    hr = IMFMediaBuffer_SetCurrentLength(Media, 1);
    ok(hr == S_OK, "SetCurrentLength returned %lx\n", hr);
    CheckLength(Media, 0);
    hr = IMF2DBuffer2_GetContiguousLength(Buffer, &Length);
    ok(hr == S_OK && Length == Size, "GetContiguousLength returned %lx, %lu expected %lu\n", hr, Length, Size);
    hr = IMF2DBuffer2_Lock2DSize(Buffer, MF2DBuffer_LockFlags_Write, &Scan, &Pitch, &Start, &Length);
    ok(hr == S_OK, "Write lock returned %lx\n", hr);
    if (FAILED(hr)) return;
    ok(Scan && Scan == Start && Pitch == RowPitch && Length == RowPitch * Rows,
       "Write %p/%p, pitch %ld length %lu expected %u/%u\n", Scan, Start, Pitch, Length, RowPitch, RowPitch * Rows);
    if (Scan && Scan == Start && Pitch == RowPitch && Length == RowPitch * Rows)
        for (I = 0; I < Rows; ++I)
            memcpy(Scan + (SIZE_T)I * RowPitch, In + Width * I, Width);
    hr = IMF2DBuffer2_Unlock2D(Buffer);
    ok(hr == S_OK, "Write unlock returned %lx\n", hr);
    if (FAILED(hr)) return;

    CheckLength(Media, 0);
    hr = IMFMediaBuffer_Lock(Media, &Scan, &Max, &Current);
    ok(hr == S_OK, "Lock returned %lx\n", hr);
    if (SUCCEEDED(hr))
    {
        ok(Max == Size && Current == Size, "Lock lengths %lu/%lu expected %lu\n", Max, Current, Size);
        ok(Scan && Max >= Size && !memcmp(Scan, In, Size), "Lock data mismatch\n");
        hr = IMFMediaBuffer_Unlock(Media);
        ok(hr == S_OK, "Unlock returned %lx\n", hr);
    }

    memset(Out, 0xcc, sizeof(Out));
    hr = IMF2DBuffer2_ContiguousCopyTo(Buffer, Out, Size - 1);
    ok(hr == E_INVALIDARG, "Short CopyTo returned %lx\n", hr);
    for (I = 0; I < Size && Out[I] == 0xcc; ++I) {}
    ok(I == Size, "Short CopyTo wrote at offset %u\n", I);
    hr = IMF2DBuffer2_ContiguousCopyFrom(Buffer, Out, Size - 1);
    ok(hr == E_INVALIDARG, "Short CopyFrom returned %lx\n", hr);
    for (I = 0; I < 2; ++I)
    {
        hr = IMF2DBuffer2_ContiguousCopyFrom(Buffer, Out + I * (Size / 2), Size / 2);
        ok(hr == E_INVALIDARG, "CopyFrom half %u returned %lx\n", I, hr);
        hr = IMF2DBuffer2_ContiguousCopyTo(Buffer, Out + I * (Size / 2), Size / 2);
        ok(hr == E_INVALIDARG, "CopyTo half %u returned %lx\n", I, hr);
    }
    hr = IMF2DBuffer2_ContiguousCopyTo(Buffer, Out, Size);
    ok(hr == S_OK && !memcmp(Out, In, Size), "Exact CopyTo after short writes, hr %lx\n", hr);
    CheckLength(Media, 0);
    for (I = 0; I < Size; ++I) In[I] ^= 0xa5;
    hr = IMF2DBuffer2_ContiguousCopyFrom(Buffer, In, Size);
    ok(hr == S_OK, "Exact CopyFrom returned %lx\n", hr);
    CheckLength(Media, Size);
    hr = IMF2DBuffer2_Lock2DSize(Buffer, MF2DBuffer_LockFlags_Read, &Scan, &Pitch, &Start, &Length);
    ok(hr == S_OK, "Read lock returned %lx\n", hr);
    if (SUCCEEDED(hr))
    {
        ok(Scan == Start && Pitch == RowPitch && Length == RowPitch * Rows, "Read pitch %ld length %lu\n", Pitch, Length);
        ok(Length == RowPitch * Rows && Pitch == RowPitch && CheckRows(Scan, Pitch, In, Width, Rows), "Read data mismatch\n");
        hr = IMF2DBuffer2_Unlock2D(Buffer);
        ok(hr == S_OK, "Read unlock returned %lx\n", hr);
    }

    for (I = 0; I < Size; ++I) In[I] ^= 0x5a;
    hr = IMF2DBuffer2_ContiguousCopyFrom(Buffer, In, Size + 1);
    ok(hr == S_OK, "Long CopyFrom returned %lx\n", hr);
    memset(Out, 0xcc, sizeof(Out));
    hr = IMF2DBuffer2_ContiguousCopyTo(Buffer, Out + 1, Size + 1);
    ok(hr == S_OK && !memcmp(Out + 1, In, Size), "Long CopyTo data mismatch, hr %lx\n", hr);
    ok(Out[0] == 0xcc && Out[Size + 1] == 0xcc, "CopyTo changed guard bytes\n");
    CheckLength(Media, Size);
    hr = IMFMediaBuffer_SetCurrentLength(Media, 0);
    ok(hr == S_OK, "SetCurrentLength returned %lx\n", hr);
    CheckLength(Media, Size);
    hr = IMF2DBuffer2_Lock2D(Buffer, &Scan, &Pitch);
    ok(hr == S_OK, "Lock2D returned %lx\n", hr);
    if (SUCCEEDED(hr))
    {
        ok(Pitch == RowPitch && CheckRows(Scan, Pitch, In, Width, Rows), "Lock2D data mismatch, pitch %ld\n", Pitch);
        hr = IMF2DBuffer2_Unlock2D(Buffer);
        ok(hr == E_INVALIDARG, "Read/write unlock returned %lx\n", hr);
    }
}

static void TestTexture(ID3D12Device *Device, const TEST_FORMAT *Format, UINT Width, UINT Height, UINT Slice)
{
    D3D12_HEAP_PROPERTIES Heap = { D3D12_HEAP_TYPE_DEFAULT };
    D3D12_RESOURCE_DESC Desc = {0};
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT Layout;
    D3D12_FEATURE_DATA_FORMAT_SUPPORT Support = {Format->Format};
    ID3D12Resource *Texture = NULL;
    IMFMediaBuffer *Media = NULL;
    IMF2DBuffer2 *Buffer = NULL;
    BOOL Invalid, Supported;
    UINT64 FirstPlane;
    HRESULT hr;

    Desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    Desc.Width = Width;
    Desc.Height = Height;
    Desc.MipLevels = Desc.SampleDesc.Count = 1;
    Desc.DepthOrArraySize = Slice + 1;
    Desc.Format = Format->Format;
    Invalid = (Format->Planar && ((Width | Height) & 1)) || (Format->Format == DXGI_FORMAT_YUY2 && (Width & 1));
    hr = ID3D12Device_CheckFeatureSupport(Device, D3D12_FEATURE_FORMAT_SUPPORT, &Support, sizeof(Support));
    Supported = SUCCEEDED(hr) && (Support.Support1 & D3D12_FORMAT_SUPPORT1_TEXTURE2D);
    hr = ID3D12Device_CreateCommittedResource(Device, &Heap, D3D12_HEAP_FLAG_NONE, &Desc, D3D12_RESOURCE_STATE_COMMON, NULL, &IID_ID3D12Resource, (void **)&Texture);
    if (Invalid)
    {
        ok(hr == E_INVALIDARG, "%s %ux%u returned %lx\n", Format->Name, Width, Height, hr);
        if (Texture) ID3D12Resource_Release(Texture);
        return;
    }
    if (!Supported && hr == E_INVALIDARG)
    {
        skip("%s %ux%u textures are not supported\n", Format->Name, Width, Height);
        return;
    }
    ok(hr == S_OK, "Create %s %ux%u returned %lx\n", Format->Name, Width, Height, hr);
    if (FAILED(hr)) return;
    ID3D12Device_GetCopyableFootprints(Device, &Desc, Slice, 1, 0, &Layout, NULL, NULL, &FirstPlane);
    hr = MFCreateDXGISurfaceBuffer(&IID_ID3D12Resource, (IUnknown *)Texture, Slice, FALSE, &Media);
    ok(hr == S_OK, "MFCreateDXGISurfaceBuffer %s %ux%u returned %lx\n", Format->Name, Width, Height, hr);
    if (SUCCEEDED(hr))
    {
        hr = IMFMediaBuffer_QueryInterface(Media, &IID_IMF2DBuffer2, (void **)&Buffer);
        ok(hr == S_OK, "QueryInterface returned %lx\n", hr);
        if (SUCCEEDED(hr))
        {
            CheckBuffer(Media, Buffer, Width * Format->Bytes, Height + (Format->Planar ? Height / 2 : 0), Layout.Footprint.RowPitch, FirstPlane);
            IMF2DBuffer2_Release(Buffer);
        }
        IMFMediaBuffer_Release(Media);
    }
    ID3D12Resource_Release(Texture);
}

START_TEST(D3D12Surface)
{
    HMODULE Module = LoadLibraryW(L"d3d12.dll");
    PFN_D3D12_CREATE_DEVICE CreateDevice;
    IDXGIFactory4 *Factory;
    IDXGIAdapter *Adapter;
    ID3D12Device *Device = NULL;
    UINT I;
    HRESULT hr;

    if (!Module || !(CreateDevice = (PFN_D3D12_CREATE_DEVICE)GetProcAddress(Module, "D3D12CreateDevice")))
    {
        skip("Direct3D 12 is unavailable, error %lu\n", GetLastError());
        if (Module) FreeLibrary(Module);
        return;
    }
    hr = RtwqStartup();
    ok(hr == S_OK, "RtwqStartup returned %lx\n", hr);
    if (FAILED(hr))
    {
        FreeLibrary(Module);
        return;
    }
    hr = CreateDevice(NULL, D3D_FEATURE_LEVEL_11_0, &IID_ID3D12Device, (void **)&Device);
    if (FAILED(hr) && SUCCEEDED(CreateDXGIFactory1(&IID_IDXGIFactory4, (void **)&Factory)))
    {
        hr = IDXGIFactory4_EnumWarpAdapter(Factory, &IID_IDXGIAdapter, (void **)&Adapter);
        if (SUCCEEDED(hr))
        {
            hr = CreateDevice((IUnknown *)Adapter, D3D_FEATURE_LEVEL_11_0, &IID_ID3D12Device, (void **)&Device);
            IDXGIAdapter_Release(Adapter);
        }
        IDXGIFactory4_Release(Factory);
    }
    if (FAILED(hr))
        skip("No Direct3D 12 device, hr %lx\n", hr);
    else
    {
        for (I = 0; I < _countof(Formats); ++I)
        {
            TestTexture(Device, &Formats[I], 98, 34, 0);
            TestTexture(Device, &Formats[I], 97, 34, 0);
            TestTexture(Device, &Formats[I], 97, 33, 0);
            TestTexture(Device, &Formats[I], 98, 33, 0);
        }
        TestTexture(Device, &Formats[0], 100, 34, 1);
        TestTexture(Device, &Formats[0], 514, 6, 0);
        ID3D12Device_Release(Device);
    }
    RtwqShutdown();
    FreeLibrary(Module);
}
