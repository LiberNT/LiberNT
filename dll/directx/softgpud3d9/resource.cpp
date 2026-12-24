/*
 * PROJECT:     LiberNT software Direct3D 9 user-mode driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Resources: storage, locks, fills and copies
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "sgd9.hpp"

#include <math.h>

static constexpr UINT SgRowAlignment = 64;

BOOLEAN
SgFormatLayout(
    _In_ D3DDDIFORMAT Format,
    _Out_ UINT* BlockWidth,
    _Out_ UINT* BlockHeight,
    _Out_ UINT* BlockBytes)
{
    *BlockWidth = 1;
    *BlockHeight = 1;
    switch (Format)
    {
    case D3DDDIFMT_DXT1:
        *BlockWidth = 4;
        *BlockHeight = 4;
        *BlockBytes = 8;
        return TRUE;
    case D3DDDIFMT_DXT2:
    case D3DDDIFMT_DXT3:
    case D3DDDIFMT_DXT4:
    case D3DDDIFMT_DXT5:
        *BlockWidth = 4;
        *BlockHeight = 4;
        *BlockBytes = 16;
        return TRUE;
    case D3DDDIFMT_A16B16G16R16F:
    case D3DDDIFMT_A16B16G16R16:
    case D3DDDIFMT_G32R32F:
        *BlockBytes = 8;
        return TRUE;
    case D3DDDIFMT_A32B32G32R32F:
        *BlockBytes = 16;
        return TRUE;
    case D3DDDIFMT_A8R8G8B8:
    case D3DDDIFMT_X8R8G8B8:
    case D3DDDIFMT_A8B8G8R8:
    case D3DDDIFMT_X8B8G8R8:
    case D3DDDIFMT_A2R10G10B10:
    case D3DDDIFMT_A2B10G10R10:
    case D3DDDIFMT_G16R16:
    case D3DDDIFMT_G16R16F:
    case D3DDDIFMT_R32F:
    case D3DDDIFMT_D32:
    case D3DDDIFMT_D24S8:
    case D3DDDIFMT_D24X8:
    case D3DDDIFMT_D24X4S4:
    case D3DDDIFMT_D32F_LOCKABLE:
    case D3DDDIFMT_D24FS8:
    case D3DDDIFMT_INDEX32:
    case D3DDDIFMT_X8L8V8U8:
    case D3DDDIFMT_Q8W8V8U8:
    case D3DDDIFMT_V16U16:
        *BlockBytes = 4;
        return TRUE;
    case D3DDDIFMT_R8G8B8:
        *BlockBytes = 3;
        return TRUE;
    case D3DDDIFMT_R5G6B5:
    case D3DDDIFMT_X1R5G5B5:
    case D3DDDIFMT_A1R5G5B5:
    case D3DDDIFMT_A4R4G4B4:
    case D3DDDIFMT_X4R4G4B4:
    case D3DDDIFMT_A8R3G3B2:
    case D3DDDIFMT_A8P8:
    case D3DDDIFMT_A8L8:
    case D3DDDIFMT_L16:
    case D3DDDIFMT_R16F:
    case D3DDDIFMT_V8U8:
    case D3DDDIFMT_L6V5U5:
    case D3DDDIFMT_D16:
    case D3DDDIFMT_D16_LOCKABLE:
    case D3DDDIFMT_D15S1:
    case D3DDDIFMT_INDEX16:
    case D3DDDIFMT_UYVY:
    case D3DDDIFMT_YUY2:
        *BlockBytes = 2;
        return TRUE;
    case D3DDDIFMT_R3G3B2:
    case D3DDDIFMT_A8:
    case D3DDDIFMT_P8:
    case D3DDDIFMT_L8:
    case D3DDDIFMT_A4L4:
        *BlockBytes = 1;
        return TRUE;
    case D3DDDIFMT_VERTEXDATA:
    case D3DDDIFMT_UNKNOWN:
        *BlockBytes = 1;
        return TRUE;
    default:
        *BlockBytes = 0;
        return FALSE;
    }
}

static
BOOLEAN
SgSameLayout(
    _In_ D3DDDIFORMAT First,
    _In_ D3DDDIFORMAT Second)
{
    static const D3DDDIFORMAT Pairs[][2] = {
        { D3DDDIFMT_A8R8G8B8, D3DDDIFMT_X8R8G8B8 },
        { D3DDDIFMT_A8B8G8R8, D3DDDIFMT_X8B8G8R8 },
        { D3DDDIFMT_A1R5G5B5, D3DDDIFMT_X1R5G5B5 },
        { D3DDDIFMT_A4R4G4B4, D3DDDIFMT_X4R4G4B4 },
    };

    if (First == Second)
        return TRUE;
    for (const auto& Pair : Pairs)
    {
        if ((Pair[0] == First && Pair[1] == Second) || (Pair[0] == Second && Pair[1] == First))
            return TRUE;
    }
    return FALSE;
}

BOOLEAN
SgIsDepthFormat(
    _In_ D3DDDIFORMAT Format)
{
    switch (Format)
    {
    case D3DDDIFMT_D16:
    case D3DDDIFMT_D16_LOCKABLE:
    case D3DDDIFMT_D15S1:
    case D3DDDIFMT_D24S8:
    case D3DDDIFMT_D24X8:
    case D3DDDIFMT_D24X4S4:
    case D3DDDIFMT_D32:
    case D3DDDIFMT_D32F_LOCKABLE:
    case D3DDDIFMT_D24FS8:
        return TRUE;
    default:
        return FALSE;
    }
}

static
UINT
SgScale(
    _In_ UINT Value,
    _In_ UINT Bits)
{
    return (Value * ((1U << Bits) - 1) + 127) / 255;
}

BOOLEAN
SgPackColor(
    _In_ D3DDDIFORMAT Format,
    _In_ D3DCOLOR Color,
    _Out_writes_bytes_(16) BYTE* Pixel)
{
    UINT A = (Color >> 24) & 0xFF;
    UINT R = (Color >> 16) & 0xFF;
    UINT G = (Color >> 8) & 0xFF;
    UINT B = Color & 0xFF;
    UINT Value;

    switch (Format)
    {
    case D3DDDIFMT_A8R8G8B8:
    case D3DDDIFMT_X8R8G8B8:
        Value = Color;
        CopyMemory(Pixel, &Value, 4);
        return TRUE;
    case D3DDDIFMT_A8B8G8R8:
    case D3DDDIFMT_X8B8G8R8:
        Value = (A << 24) | (B << 16) | (G << 8) | R;
        CopyMemory(Pixel, &Value, 4);
        return TRUE;
    case D3DDDIFMT_R8G8B8:
        Pixel[0] = static_cast<BYTE>(B);
        Pixel[1] = static_cast<BYTE>(G);
        Pixel[2] = static_cast<BYTE>(R);
        return TRUE;
    case D3DDDIFMT_R5G6B5:
        Value = (SgScale(R, 5) << 11) | (SgScale(G, 6) << 5) | SgScale(B, 5);
        CopyMemory(Pixel, &Value, 2);
        return TRUE;
    case D3DDDIFMT_X1R5G5B5:
    case D3DDDIFMT_A1R5G5B5:
        Value = ((A >= 128 ? 1U : 0U) << 15) | (SgScale(R, 5) << 10) | (SgScale(G, 5) << 5) | SgScale(B, 5);
        CopyMemory(Pixel, &Value, 2);
        return TRUE;
    case D3DDDIFMT_A4R4G4B4:
    case D3DDDIFMT_X4R4G4B4:
        Value = (SgScale(A, 4) << 12) | (SgScale(R, 4) << 8) | (SgScale(G, 4) << 4) | SgScale(B, 4);
        CopyMemory(Pixel, &Value, 2);
        return TRUE;
    case D3DDDIFMT_A2R10G10B10:
        Value = (SgScale(A, 2) << 30) | (SgScale(R, 10) << 20) | (SgScale(G, 10) << 10) | SgScale(B, 10);
        CopyMemory(Pixel, &Value, 4);
        return TRUE;
    case D3DDDIFMT_A2B10G10R10:
        Value = (SgScale(A, 2) << 30) | (SgScale(B, 10) << 20) | (SgScale(G, 10) << 10) | SgScale(R, 10);
        CopyMemory(Pixel, &Value, 4);
        return TRUE;
    case D3DDDIFMT_R3G3B2:
        Pixel[0] = static_cast<BYTE>((SgScale(R, 3) << 5) | (SgScale(G, 3) << 2) | SgScale(B, 2));
        return TRUE;
    case D3DDDIFMT_A8:
        Pixel[0] = static_cast<BYTE>(A);
        return TRUE;
    case D3DDDIFMT_L8:
        Pixel[0] = static_cast<BYTE>(R);
        return TRUE;
    case D3DDDIFMT_A8L8:
        Pixel[0] = static_cast<BYTE>(R);
        Pixel[1] = static_cast<BYTE>(A);
        return TRUE;
    default:
        return FALSE;
    }
}

UINT
SgDepthToInteger(
    _In_ FLOAT Depth,
    _In_ UINT Max)
{
    UINT Bits;
    UINT Shift;
    ULONGLONG Product;

    if (!(Depth > 0.0f))
        return 0;
    if (Depth >= 1.0f)
        return Max;
    CopyMemory(&Bits, &Depth, sizeof(Bits));
    Shift = 150 - (Bits >> 23);
    if (Shift > 57)
        return 0;
    Product = static_cast<ULONGLONG>((Bits & 0x7FFFFF) | 0x800000) * Max;
    return static_cast<UINT>((Product + (1ULL << (Shift - 1))) >> Shift);
}

BOOLEAN
SgPackDepth(
    _In_ D3DDDIFORMAT Format,
    _In_ BOOLEAN WriteDepth,
    _In_ FLOAT Depth,
    _In_ BOOLEAN WriteStencil,
    _In_ UINT Stencil,
    _Inout_updates_bytes_(4) BYTE* Pixel)
{
    UINT Value;
    USHORT Short;

    switch (Format)
    {
    case D3DDDIFMT_D16:
    case D3DDDIFMT_D16_LOCKABLE:
        if (WriteDepth)
        {
            Short = static_cast<USHORT>(SgDepthToInteger(Depth, 0xFFFF));
            CopyMemory(Pixel, &Short, 2);
        }
        return TRUE;
    case D3DDDIFMT_D15S1:
        CopyMemory(&Short, Pixel, 2);
        if (WriteDepth)
            Short = static_cast<USHORT>((Short & 1) | (static_cast<USHORT>(SgDepthToInteger(Depth, 0x7FFF)) << 1));
        if (WriteStencil)
            Short = static_cast<USHORT>((Short & ~1) | (Stencil & 1));
        CopyMemory(Pixel, &Short, 2);
        return TRUE;
    case D3DDDIFMT_D24S8:
    case D3DDDIFMT_D24X8:
    case D3DDDIFMT_D24X4S4:
        CopyMemory(&Value, Pixel, 4);
        if (WriteDepth)
            Value = (Value & 0xFF) | (SgDepthToInteger(Depth, 0xFFFFFF) << 8);
        if (WriteStencil && Format != D3DDDIFMT_D24X8)
            Value = (Value & ~0xFFU) | (Stencil & (Format == D3DDDIFMT_D24X4S4 ? 0xF : 0xFF));
        CopyMemory(Pixel, &Value, 4);
        return TRUE;
    case D3DDDIFMT_D32:
        if (WriteDepth)
        {
            Value = SgDepthToInteger(Depth, 0xFFFFFFFF);
            CopyMemory(Pixel, &Value, 4);
        }
        return TRUE;
    case D3DDDIFMT_D32F_LOCKABLE:
        if (WriteDepth)
        {
            FLOAT Float = Depth < 0.0f ? 0.0f : (Depth > 1.0f ? 1.0f : Depth);

            CopyMemory(Pixel, &Float, 4);
        }
        return TRUE;
    default:
        return FALSE;
    }
}

static
SgResource*
SgResourceOf(
    _In_ HANDLE Handle)
{
    return static_cast<SgResource*>(Handle);
}

BYTE*
SgPixel(
    _In_ const SgResource* Resource,
    _In_ UINT Subresource,
    _In_ UINT X,
    _In_ UINT Y)
{
    const SgSubresource* Sub;
    UINT BlockWidth;
    UINT BlockHeight;
    UINT BlockBytes;

    if (Resource == nullptr || Subresource >= Resource->Count)
        return nullptr;
    Sub = &Resource->Subresources[Subresource];
    if (X >= Sub->Width || Y >= Sub->Height || Sub->Data == nullptr)
        return nullptr;
    SgFormatLayout(Resource->Format, &BlockWidth, &BlockHeight, &BlockBytes);
    return Sub->Data + static_cast<SIZE_T>(Y / BlockHeight) * Sub->Pitch + (X / BlockWidth) * BlockBytes;
}

static
BOOLEAN
SgSubresourceGeometry(
    _In_ D3DDDIFORMAT Format,
    _In_ BOOLEAN Buffer,
    _In_ const D3DDDI_SURFACEINFO* Surface,
    _Out_ UINT* RowBytes,
    _Out_ UINT* Rows)
{
    UINT BlockWidth;
    UINT BlockHeight;
    UINT BlockBytes;
    UINT64 Bytes;

    if (Buffer)
    {
        *RowBytes = Surface->Width;
        *Rows = 1;
        return Surface->Width != 0;
    }
    if (!SgFormatLayout(Format, &BlockWidth, &BlockHeight, &BlockBytes))
        return FALSE;
    Bytes = static_cast<UINT64>((Surface->Width + BlockWidth - 1) / BlockWidth) * BlockBytes;
    if (Bytes == 0 || Bytes > 0x40000000)
        return FALSE;
    *RowBytes = static_cast<UINT>(Bytes);
    *Rows = (Surface->Height + BlockHeight - 1) / BlockHeight;
    return *Rows != 0;
}

static
VOID
SgFreeResource(
    _In_ SgDevice* Device,
    _In_ SgResource* Resource)
{
    if (Resource->KernelBacked && !Resource->Opened && Device->Callbacks.pfnDeallocateCb != nullptr)
    {
        D3DDDICB_DEALLOCATE Deallocate = {};

        Deallocate.hResource = Resource->Runtime;
        Device->Callbacks.pfnDeallocateCb(Device->Runtime, &Deallocate);
    }
    delete[] Resource->HeapMemory;
    delete[] Resource->Subresources;
    delete Resource;
}

static
HRESULT
SgMapAllocation(
    _In_ SgDevice* Device,
    _In_ D3DKMT_HANDLE Allocation,
    _Out_ BYTE** Data)
{
    D3DDDICB_LOCK Lock = {};
    HRESULT hr;

    Lock.hAllocation = Allocation;
    Lock.Flags.IgnoreSync = 1;
    hr = Device->Callbacks.pfnLockCb(Device->Runtime, &Lock);
    if (FAILED(hr))
        return hr;
    if (Lock.pData == nullptr)
        return E_FAIL;
    *Data = static_cast<BYTE*>(Lock.pData);
    return S_OK;
}

static
HRESULT
SgAllocateKernel(
    _In_ SgDevice* Device,
    _Inout_ SgResource* Resource,
    _In_ const D3DDDIARG_CREATERESOURCE* Args)
{
    D3DDDI_ALLOCATIONINFO* Infos;
    SOFTGPU_SWD3D_ALLOCATION_DATA* Software;
    SOFTGPU_ALLOCATION_PRIVATE_DATA Primary = {};
    D3DDDICB_ALLOCATE Allocate = {};
    UINT BlockWidth;
    UINT BlockHeight;
    UINT BlockBytes;
    HRESULT hr;

    Infos = new (std::nothrow) D3DDDI_ALLOCATIONINFO[Resource->Count]();
    Software = new (std::nothrow) SOFTGPU_SWD3D_ALLOCATION_DATA[Resource->Count]();
    if (Infos == nullptr || Software == nullptr)
    {
        delete[] Infos;
        delete[] Software;
        return E_OUTOFMEMORY;
    }
    SgFormatLayout(Resource->Format, &BlockWidth, &BlockHeight, &BlockBytes);

    for (UINT Index = 0; Index < Resource->Count; Index++)
    {
        const SgSubresource* Sub = &Resource->Subresources[Index];

        if (Args->Flags.Primary)
        {
            Primary.Width = Sub->Width;
            Primary.Height = Sub->Height;
            Primary.BitsPerPixel = 32;
            Primary.Magic = SOFTGPU_ALLOCATION_PRIVATE_MAGIC;
            Primary.Version = SOFTGPU_ALLOCATION_PRIVATE_VERSION;
            Primary.Pitch = Sub->Pitch;
            Primary.Format = Resource->Format;
            Primary.StorageHeight = Sub->Height;
            Primary.PlaneCount = 1;
            Primary.PlanePitches[0] = Sub->Pitch;
            Infos[Index].pPrivateDriverData = &Primary;
            Infos[Index].PrivateDriverDataSize = sizeof(Primary);
            Infos[Index].VidPnSourceId = Args->VidPnSourceId;
            Infos[Index].Flags.Primary = 1;
        }
        else
        {
            Software[Index].Width = Sub->Width;
            Software[Index].Height = Sub->Height;
            Software[Index].BitsPerPixel = BlockBytes * 8 / (BlockWidth * BlockHeight);
            Software[Index].Magic = SOFTGPU_SWD3D_ALLOCATION_MAGIC;
            Software[Index].Version = SOFTGPU_SWD3D_ALLOCATION_VERSION;
            Software[Index].ByteSize = Sub->SlicePitch * Sub->Depth;
            Software[Index].Stride = Sub->Pitch;
            Software[Index].Format = Resource->Format;
            Software[Index].SampleCount = 1;
            Software[Index].MipLevels = 1;
            Software[Index].ArraySize = 1;
            Software[Index].Depth = Sub->Depth;
            Infos[Index].pPrivateDriverData = &Software[Index];
            Infos[Index].PrivateDriverDataSize = sizeof(Software[Index]);
            Infos[Index].VidPnSourceId = D3DDDI_ID_UNINITIALIZED;
        }
    }

    Allocate.hResource = Resource->Runtime;
    Allocate.NumAllocations = Resource->Count;
    Allocate.pAllocationInfo = Infos;
    hr = Device->Callbacks.pfnAllocateCb(Device->Runtime, &Allocate);
    for (UINT Index = 0; SUCCEEDED(hr) && Index < Resource->Count; Index++)
    {
        Resource->Subresources[Index].Allocation = Infos[Index].hAllocation;
        hr = SgMapAllocation(Device, Infos[Index].hAllocation, &Resource->Subresources[Index].Data);
    }
    if (SUCCEEDED(hr))
        Resource->KernelBacked = TRUE;
    else if (Allocate.NumAllocations != 0 && Infos[0].hAllocation != 0 && Device->Callbacks.pfnDeallocateCb != nullptr)
    {
        D3DDDICB_DEALLOCATE Deallocate = {};

        Deallocate.hResource = Resource->Runtime;
        Device->Callbacks.pfnDeallocateCb(Device->Runtime, &Deallocate);
    }
    delete[] Infos;
    delete[] Software;
    return hr;
}

HRESULT APIENTRY
SgCreateResource(
    HANDLE DeviceHandle,
    D3DDDIARG_CREATERESOURCE* Args)
{
    SgDevice* Device = static_cast<SgDevice*>(DeviceHandle);
    BOOLEAN Buffer;
    BOOLEAN UserMemory;
    SgResource* Resource;
    SIZE_T Total = 0;
    HRESULT hr;

    if (Device == nullptr || Args == nullptr || Args->pSurfList == nullptr || Args->SurfCount == 0)
        return E_INVALIDARG;
    if (Args->MultisampleType != D3DDDIMULTISAMPLE_NONE)
        return E_INVALIDARG;

    Buffer = Args->Flags.VertexBuffer || Args->Flags.IndexBuffer || Args->Format == D3DDDIFMT_VERTEXDATA ||
             Args->Format == D3DDDIFMT_INDEX16 || Args->Format == D3DDDIFMT_INDEX32;
    UserMemory = Args->Pool == D3DDDIPOOL_SYSTEMMEM && Args->pSurfList[0].pSysMem != nullptr;

    Resource = new (std::nothrow) SgResource{};
    if (Resource == nullptr)
        return E_OUTOFMEMORY;
    Resource->Subresources = new (std::nothrow) SgSubresource[Args->SurfCount]();
    if (Resource->Subresources == nullptr)
    {
        delete Resource;
        return E_OUTOFMEMORY;
    }
    Resource->Runtime = Args->hResource;
    Resource->Format = Args->Format;
    Resource->Pool = Args->Pool;
    Resource->Flags = Args->Flags;
    Resource->MipLevels = Args->MipLevels;
    Resource->Count = Args->SurfCount;

    for (UINT Index = 0; Index < Args->SurfCount; Index++)
    {
        const D3DDDI_SURFACEINFO* Surface = &Args->pSurfList[Index];
        SgSubresource* Sub = &Resource->Subresources[Index];
        UINT RowBytes;
        UINT Rows;

        if (!SgSubresourceGeometry(Args->Format, Buffer, Surface, &RowBytes, &Rows))
        {
            SgFreeResource(Device, Resource);
            return E_INVALIDARG;
        }
        Sub->Width = Surface->Width;
        Sub->Height = Buffer ? 1 : Surface->Height;
        Sub->Depth = Surface->Depth != 0 ? Surface->Depth : 1;
        if (UserMemory)
        {
            Sub->Data = static_cast<BYTE*>(const_cast<VOID*>(Surface->pSysMem));
            Sub->Pitch = Buffer ? RowBytes : Surface->SysMemPitch;
            Sub->SlicePitch = Surface->SysMemSlicePitch != 0 ? Surface->SysMemSlicePitch : Sub->Pitch * Rows;
        }
        else
        {
            Sub->Pitch = Buffer ? RowBytes : (RowBytes + SgRowAlignment - 1) & ~(SgRowAlignment - 1);
            Sub->SlicePitch = Sub->Pitch * Rows;
            Total += static_cast<SIZE_T>(Sub->SlicePitch) * Sub->Depth;
        }
    }

    if (!UserMemory && Args->Pool != D3DDDIPOOL_SYSTEMMEM)
    {
        hr = SgAllocateKernel(Device, Resource, Args);
        if (FAILED(hr))
        {
            SgFreeResource(Device, Resource);
            return hr;
        }
    }
    else if (!UserMemory)
    {
        SIZE_T Offset = 0;

        Resource->HeapMemory = new (std::nothrow) BYTE[Total]();
        if (Resource->HeapMemory == nullptr)
        {
            SgFreeResource(Device, Resource);
            return E_OUTOFMEMORY;
        }
        for (UINT Index = 0; Index < Resource->Count; Index++)
        {
            Resource->Subresources[Index].Data = Resource->HeapMemory + Offset;
            Offset += static_cast<SIZE_T>(Resource->Subresources[Index].SlicePitch) *
                      Resource->Subresources[Index].Depth;
        }
    }

    Args->hResource = Resource;
    return S_OK;
}

HRESULT APIENTRY
SgDestroyResource(
    HANDLE DeviceHandle,
    HANDLE ResourceHandle)
{
    SgDevice* Device = static_cast<SgDevice*>(DeviceHandle);
    SgResource* Resource = SgResourceOf(ResourceHandle);

    if (Device == nullptr || Resource == nullptr)
        return E_INVALIDARG;
    EnterCriticalSection(&Device->Lock);
    for (UINT Index = 0; Index < SgMaxRenderTargets; Index++)
    {
        if (Device->RenderTargets[Index] == Resource)
            Device->RenderTargets[Index] = nullptr;
    }
    if (Device->DepthStencil == Resource)
        Device->DepthStencil = nullptr;
    LeaveCriticalSection(&Device->Lock);
    SgFreeResource(Device, Resource);
    return S_OK;
}

HRESULT APIENTRY
SgOpenResource(
    HANDLE DeviceHandle,
    D3DDDIARG_OPENRESOURCE* Args)
{
    SgDevice* Device = static_cast<SgDevice*>(DeviceHandle);
    SgResource* Resource;

    if (Device == nullptr || Args == nullptr || Args->NumAllocations == 0 || Args->pOpenAllocationInfo == nullptr)
        return E_INVALIDARG;

    Resource = new (std::nothrow) SgResource{};
    if (Resource == nullptr)
        return E_OUTOFMEMORY;
    Resource->Subresources = new (std::nothrow) SgSubresource[Args->NumAllocations]();
    if (Resource->Subresources == nullptr)
    {
        delete Resource;
        return E_OUTOFMEMORY;
    }
    Resource->Runtime = Args->hResource;
    Resource->Count = Args->NumAllocations;
    Resource->Pool = D3DDDIPOOL_VIDEOMEMORY;
    Resource->KernelBacked = TRUE;
    Resource->Opened = TRUE;
    Resource->MipLevels = 1;

    for (UINT Index = 0; Index < Args->NumAllocations; Index++)
    {
        const D3DDDI_OPENALLOCATIONINFO* Info = &Args->pOpenAllocationInfo[Index];
        SgSubresource* Sub = &Resource->Subresources[Index];
        HRESULT hr;

        if (Info->PrivateDriverDataSize == sizeof(SOFTGPU_SWD3D_ALLOCATION_DATA))
        {
            const SOFTGPU_SWD3D_ALLOCATION_DATA* Data =
                static_cast<const SOFTGPU_SWD3D_ALLOCATION_DATA*>(Info->pPrivateDriverData);

            Sub->Width = Data->Width;
            Sub->Height = Data->Height;
            Sub->Depth = Data->Depth != 0 ? Data->Depth : 1;
            Sub->Pitch = Data->Stride;
            Resource->Format = static_cast<D3DDDIFORMAT>(Data->Format);
        }
        else if (Info->PrivateDriverDataSize >= SOFTGPU_ALLOCATION_PRIVATE_VERSION_1_SIZE)
        {
            const SOFTGPU_ALLOCATION_PRIVATE_DATA* Data =
                static_cast<const SOFTGPU_ALLOCATION_PRIVATE_DATA*>(Info->pPrivateDriverData);

            Sub->Width = Data->Width;
            Sub->Height = Data->Height;
            Sub->Depth = 1;
            Sub->Pitch = Data->Pitch;
            Resource->Format = Data->Format;
        }
        else
        {
            SgFreeResource(Device, Resource);
            return E_INVALIDARG;
        }
        Sub->SlicePitch = Sub->Pitch * Sub->Height;
        Sub->Allocation = Info->hAllocation;
        hr = SgMapAllocation(Device, Info->hAllocation, &Sub->Data);
        if (FAILED(hr))
        {
            SgFreeResource(Device, Resource);
            return hr;
        }
    }
    Args->hResource = Resource;
    return S_OK;
}

HRESULT APIENTRY
SgLock(
    HANDLE DeviceHandle,
    D3DDDIARG_LOCK* Args)
{
    SgResource* Resource;
    const SgSubresource* Sub;
    UINT BlockWidth;
    UINT BlockHeight;
    UINT BlockBytes;
    BYTE* Data;

    if (Args == nullptr)
        return E_INVALIDARG;
    Resource = SgResourceOf(Args->hResource);
    if (Resource == nullptr || Args->SubResourceIndex >= Resource->Count)
        return E_INVALIDARG;
    if (!Args->Flags.NoOverwrite && DeviceHandle != nullptr)
        SgFlushPending(static_cast<SgDevice*>(DeviceHandle));
    Resource->NoOverwriteLocked = Args->Flags.NoOverwrite;
    Sub = &Resource->Subresources[Args->SubResourceIndex];
    SgFormatLayout(Resource->Format, &BlockWidth, &BlockHeight, &BlockBytes);

    Data = Sub->Data;
    if (Args->Flags.RangeValid)
        Data += Args->Range.Offset;
    else if (Args->Flags.AreaValid)
        Data += static_cast<SIZE_T>(Args->Area.top / BlockHeight) * Sub->Pitch + (Args->Area.left / BlockWidth) * BlockBytes;
    else if (Args->Flags.BoxValid)
        Data += static_cast<SIZE_T>(Args->Box.Front) * Sub->SlicePitch +
                static_cast<SIZE_T>(Args->Box.Top / BlockHeight) * Sub->Pitch + (Args->Box.Left / BlockWidth) * BlockBytes;

    Args->pSurfData = Data;
    Args->Pitch = Sub->Pitch;
    Args->SlicePitch = Sub->SlicePitch;
    return S_OK;
}

HRESULT APIENTRY
SgUnlock(
    HANDLE DeviceHandle,
    const D3DDDIARG_UNLOCK* Args)
{
    SgResource* Resource;

    if (Args == nullptr)
        return E_INVALIDARG;
    Resource = SgResourceOf(Args->hResource);
    if ((Resource == nullptr || !Resource->NoOverwriteLocked) && DeviceHandle != nullptr)
        SgFlushPending(static_cast<SgDevice*>(DeviceHandle));
    if (Resource != nullptr)
        Resource->NoOverwriteLocked = FALSE;
    return S_OK;
}

static
VOID
SgCopyRect(
    _In_ const SgResource* Source,
    _In_ UINT SourceIndex,
    _In_ const RECT* SourceRect,
    _In_ const SgResource* Dest,
    _In_ UINT DestIndex,
    _In_ LONG DestX,
    _In_ LONG DestY)
{
    UINT BlockWidth;
    UINT BlockHeight;
    UINT BlockBytes;
    UINT RowBytes;
    UINT Rows;
    const SgSubresource* From = &Source->Subresources[SourceIndex];
    const SgSubresource* To = &Dest->Subresources[DestIndex];

    SgFormatLayout(Source->Format, &BlockWidth, &BlockHeight, &BlockBytes);
    RowBytes = ((SourceRect->right - SourceRect->left + BlockWidth - 1) / BlockWidth) * BlockBytes;
    Rows = (SourceRect->bottom - SourceRect->top + BlockHeight - 1) / BlockHeight;
    for (UINT Row = 0; Row < Rows; Row++)
    {
        CopyMemory(To->Data + static_cast<SIZE_T>(DestY / BlockHeight + Row) * To->Pitch + (DestX / BlockWidth) * BlockBytes,
                   From->Data + static_cast<SIZE_T>(SourceRect->top / BlockHeight + Row) * From->Pitch +
                       (SourceRect->left / BlockWidth) * BlockBytes,
                   RowBytes);
    }
}

static
BOOLEAN
SgRectInside(
    _In_ const RECT* Rect,
    _In_ const SgSubresource* Sub)
{
    return Rect->left >= 0 && Rect->top >= 0 && Rect->left < Rect->right && Rect->top < Rect->bottom &&
           static_cast<UINT>(Rect->right) <= Sub->Width && static_cast<UINT>(Rect->bottom) <= Sub->Height;
}

static
BOOLEAN
SgUnpackColor(
    _In_ D3DDDIFORMAT Format,
    _In_ const BYTE* Pixel,
    _Out_ D3DCOLOR* Color)
{
    UINT Value = 0;

    switch (Format)
    {
    case D3DDDIFMT_A8R8G8B8:
        CopyMemory(&Value, Pixel, 4);
        *Color = Value;
        return TRUE;
    case D3DDDIFMT_X8R8G8B8:
        CopyMemory(&Value, Pixel, 4);
        *Color = Value | 0xFF000000;
        return TRUE;
    case D3DDDIFMT_R5G6B5:
        CopyMemory(&Value, Pixel, 2);
        *Color = 0xFF000000 | ((((Value >> 11) & 31) * 255 / 31) << 16) | ((((Value >> 5) & 63) * 255 / 63) << 8) |
                 ((Value & 31) * 255 / 31);
        return TRUE;
    case D3DDDIFMT_X1R5G5B5:
    case D3DDDIFMT_A1R5G5B5:
        CopyMemory(&Value, Pixel, 2);
        *Color = ((Format == D3DDDIFMT_X1R5G5B5 || (Value & 0x8000) != 0) ? 0xFF000000 : 0) |
                 ((((Value >> 10) & 31) * 255 / 31) << 16) | ((((Value >> 5) & 31) * 255 / 31) << 8) |
                 ((Value & 31) * 255 / 31);
        return TRUE;
    case D3DDDIFMT_A4R4G4B4:
    case D3DDDIFMT_X4R4G4B4:
        CopyMemory(&Value, Pixel, 2);
        *Color = ((Format == D3DDDIFMT_X4R4G4B4 ? 15 : (Value >> 12) & 15) * 17 << 24) | (((Value >> 8) & 15) * 17 << 16) |
                 (((Value >> 4) & 15) * 17 << 8) | ((Value & 15) * 17);
        return TRUE;
    default:
        return FALSE;
    }
}

/* BT.601 studio-range 4:2:2, per Microsoft's Recommended 8-Bit YUV Formats for Video Rendering. */
static
D3DCOLOR
SgYuvColor(
    _In_ D3DDDIFORMAT Format,
    _In_ const BYTE* Pixel,
    _In_ UINT X)
{
    const BYTE* Pair = Pixel - (X & 1) * 2;
    UINT Luma = Format == D3DDDIFMT_UYVY ? 1 : 0;
    INT Y = 298 * (Pixel[Luma] - 16);
    INT U = Pair[1 - Luma] - 128;
    INT V = Pair[3 - Luma] - 128;
    auto Channel = [](INT Value) -> UINT {
        Value = (Value + 128) >> 8;
        return Value < 0 ? 0 : (Value > 255 ? 255 : static_cast<UINT>(Value));
    };

    return 0xFF000000 | (Channel(Y + 409 * V) << 16) |
           (Channel(Y - 100 * U - 208 * V) << 8) | Channel(Y + 516 * U);
}

HRESULT APIENTRY
SgBlt(
    HANDLE DeviceHandle,
    const D3DDDIARG_BLT* Args)
{
    const SgResource* Source;
    const SgResource* Dest;
    LONG SourceWidth;
    LONG SourceHeight;
    LONG DestWidth;
    LONG DestHeight;

    UNREFERENCED_PARAMETER(DeviceHandle);
    if (Args == nullptr)
        return E_INVALIDARG;
    Source = SgResourceOf(Args->hSrcResource);
    Dest = SgResourceOf(Args->hDstResource);
    if (Source == nullptr || Dest == nullptr || Args->SrcSubResourceIndex >= Source->Count ||
        Args->DstSubResourceIndex >= Dest->Count ||
        !SgRectInside(&Args->SrcRect, &Source->Subresources[Args->SrcSubResourceIndex]) ||
        !SgRectInside(&Args->DstRect, &Dest->Subresources[Args->DstSubResourceIndex]))
    {
        return E_INVALIDARG;
    }

    SourceWidth = Args->SrcRect.right - Args->SrcRect.left;
    SourceHeight = Args->SrcRect.bottom - Args->SrcRect.top;
    DestWidth = Args->DstRect.right - Args->DstRect.left;
    DestHeight = Args->DstRect.bottom - Args->DstRect.top;
    if (Source->Format == Dest->Format && SourceWidth == DestWidth && SourceHeight == DestHeight)
    {
        SgCopyRect(Source, Args->SrcSubResourceIndex, &Args->SrcRect, Dest, Args->DstSubResourceIndex,
                   Args->DstRect.left, Args->DstRect.top);
        return S_OK;
    }

    BOOLEAN PackedYuv = Source->Format == D3DDDIFMT_YUY2 || Source->Format == D3DDDIFMT_UYVY;
    if (PackedYuv)
    {
        const auto& Sub = Source->Subresources[Args->SrcSubResourceIndex];
        if ((Sub.Width & 1) || Sub.Width > Sub.Pitch / 2)
            return E_INVALIDARG;
    }
    for (LONG Y = 0; Y < DestHeight; Y++)
    {
        for (LONG X = 0; X < DestWidth; X++)
        {
            LONG SourceX = Args->SrcRect.left + static_cast<LONG>(((2 * X + 1) * SourceWidth) / (2 * DestWidth));
            LONG SourceY = Args->SrcRect.top + static_cast<LONG>(((2 * Y + 1) * SourceHeight) / (2 * DestHeight));
            const BYTE* From = SgPixel(Source, Args->SrcSubResourceIndex, SourceX, SourceY);
            BYTE* To = SgPixel(Dest, Args->DstSubResourceIndex, Args->DstRect.left + X, Args->DstRect.top + Y);
            D3DCOLOR Color;
            BYTE Packed[16];
            UINT BlockWidth;
            UINT BlockHeight;
            UINT BlockBytes;

            if (From == nullptr || To == nullptr)
                return E_INVALIDARG;
            if (Source->Format == Dest->Format)
            {
                SgFormatLayout(Source->Format, &BlockWidth, &BlockHeight, &BlockBytes);
                CopyMemory(To, From, BlockBytes);
                continue;
            }
            if (PackedYuv)
            {
                Color = SgYuvColor(Source->Format, From, SourceX);
                if (!SgPackColor(Dest->Format, Color, Packed))
                {
                    FLOAT Channels[4];
                    if (!SgUnpackTarget(D3DDDIFMT_A8R8G8B8, reinterpret_cast<const BYTE*>(&Color), Channels) ||
                        !SgPackTarget(Dest->Format, Channels, Packed))
                        return E_NOTIMPL;
                }
            }
            else if (!SgUnpackColor(Source->Format, From, &Color) || !SgPackColor(Dest->Format, Color, Packed))
            {
                FLOAT Channels[4];

                if (!SgUnpackTarget(Source->Format, From, Channels) || !SgPackTarget(Dest->Format, Channels, Packed))
                    return E_NOTIMPL;
            }
            SgFormatLayout(Dest->Format, &BlockWidth, &BlockHeight, &BlockBytes);
            CopyMemory(To, Packed, BlockBytes);
        }
    }
    return S_OK;
}

static
BOOLEAN
SgPackFill(
    _In_ D3DDDIFORMAT Format,
    _In_ D3DCOLOR Color,
    _Out_writes_bytes_(16) BYTE* Packed)
{
    UINT A = (Color >> 24) & 0xFF;
    USHORT Color565 = static_cast<USHORT>((SgScale((Color >> 16) & 0xFF, 5) << 11) |
                                          (SgScale((Color >> 8) & 0xFF, 6) << 5) | SgScale(Color & 0xFF, 5));
    BYTE* Block = Packed;

    ZeroMemory(Packed, 16);
    switch (Format)
    {
    case D3DDDIFMT_YUY2:
    case D3DDDIFMT_UYVY:
    {
        UINT Luma = Format == D3DDDIFMT_UYVY ? 1 : 0;
        Packed[Luma] = Packed[Luma + 2] = static_cast<BYTE>(Color >> 16);
        Packed[1 - Luma] = static_cast<BYTE>(Color >> 8);
        Packed[3 - Luma] = static_cast<BYTE>(Color);
        return TRUE;
    }
    case D3DDDIFMT_P8:
        Packed[0] = static_cast<BYTE>(Color & 0xFF);
        return TRUE;
    case D3DDDIFMT_DXT1:
        break;
    case D3DDDIFMT_DXT2:
    case D3DDDIFMT_DXT3:
        FillMemory(Packed, 8, static_cast<BYTE>((A >> 4) * 0x11));
        Block = Packed + 8;
        break;
    case D3DDDIFMT_DXT4:
    case D3DDDIFMT_DXT5:
        Packed[0] = static_cast<BYTE>(A);
        Packed[1] = static_cast<BYTE>(A);
        Block = Packed + 8;
        break;
    default:
        if (SgPackColor(Format, Color, Packed))
            return TRUE;
        {
            FLOAT Channels[4] = { ((Color >> 16) & 0xFF) / 255.0f, ((Color >> 8) & 0xFF) / 255.0f,
                                  (Color & 0xFF) / 255.0f, A / 255.0f };

            return SgPackTarget(Format, Channels, Packed);
        }
    }
    CopyMemory(Block, &Color565, sizeof(Color565));
    CopyMemory(Block + 2, &Color565, sizeof(Color565));
    return TRUE;
}

HRESULT APIENTRY
SgColorFill(
    HANDLE DeviceHandle,
    const D3DDDIARG_COLORFILL* Args)
{
    const SgResource* Resource;
    BYTE Packed[16];
    UINT BlockWidth;
    UINT BlockHeight;
    UINT BlockBytes;

    UNREFERENCED_PARAMETER(DeviceHandle);
    if (Args == nullptr)
        return E_INVALIDARG;
    Resource = SgResourceOf(Args->hResource);
    if (Resource == nullptr || Args->SubResourceIndex >= Resource->Count ||
        !SgRectInside(&Args->DstRect, &Resource->Subresources[Args->SubResourceIndex]))
    {
        return E_INVALIDARG;
    }
    if (!SgPackFill(Resource->Format, Args->Color, Packed))
        return E_NOTIMPL;
    SgFormatLayout(Resource->Format, &BlockWidth, &BlockHeight, &BlockBytes);
    BOOLEAN PackedYuv = Resource->Format == D3DDDIFMT_YUY2 || Resource->Format == D3DDDIFMT_UYVY;
    for (LONG Y = Args->DstRect.top; Y < Args->DstRect.bottom; Y += BlockHeight)
    {
        for (LONG X = Args->DstRect.left; X < Args->DstRect.right; X += BlockWidth)
        {
            const BYTE* Value = PackedYuv && (X & 1) ? Packed + 2 : Packed;
            CopyMemory(SgPixel(Resource, Args->SubResourceIndex, X, Y), Value, BlockBytes);
        }
    }
    return S_OK;
}

HRESULT APIENTRY
SgDepthFill(
    HANDLE DeviceHandle,
    const D3DDDIARG_DEPTHFILL* Args)
{
    const SgResource* Resource;
    UINT BlockWidth;
    UINT BlockHeight;
    UINT BlockBytes;

    UNREFERENCED_PARAMETER(DeviceHandle);
    if (Args == nullptr)
        return E_INVALIDARG;
    Resource = SgResourceOf(Args->hResource);
    if (Resource == nullptr || Args->SubResourceIndex >= Resource->Count || !SgIsDepthFormat(Resource->Format) ||
        !SgRectInside(&Args->DstRect, &Resource->Subresources[Args->SubResourceIndex]))
    {
        return E_INVALIDARG;
    }
    SgFormatLayout(Resource->Format, &BlockWidth, &BlockHeight, &BlockBytes);
    for (LONG Y = Args->DstRect.top; Y < Args->DstRect.bottom; Y++)
    {
        for (LONG X = Args->DstRect.left; X < Args->DstRect.right; X++)
            CopyMemory(SgPixel(Resource, Args->SubResourceIndex, X, Y), &Args->Depth, BlockBytes);
    }
    return S_OK;
}

HRESULT APIENTRY
SgTexBlt(
    HANDLE DeviceHandle,
    const D3DDDIARG_TEXBLT* Args)
{
    const SgResource* Source;
    const SgResource* Dest;
    UINT Faces;
    UINT SourceLevels;
    UINT DestLevels;

    UNREFERENCED_PARAMETER(DeviceHandle);
    if (Args == nullptr)
        return E_INVALIDARG;
    Source = SgResourceOf(Args->hSrcResource);
    Dest = SgResourceOf(Args->hDstResource);
    if (Source == nullptr || Dest == nullptr || !SgSameLayout(Source->Format, Dest->Format))
        return E_INVALIDARG;

    Faces = Source->Flags.CubeMap ? 6 : 1;
    SourceLevels = Source->Count / Faces;
    DestLevels = Dest->Count / Faces;
    for (UINT Face = 0; Face < Faces; Face++)
    {
        UINT Level = 0;

        if (Faces == 6 && Face != Args->CubeMapFace)
            continue;
        for (UINT DestLevel = 0; DestLevel < DestLevels; DestLevel++)
        {
            const SgSubresource* To = &Dest->Subresources[Face * DestLevels + DestLevel];
            RECT Area;

            while (Level < SourceLevels && Source->Subresources[Face * SourceLevels + Level].Width > To->Width)
                Level += 1;
            if (Level >= SourceLevels || Source->Subresources[Face * SourceLevels + Level].Width != To->Width)
                break;
            if (DestLevel == 0)
                Area = Args->SrcRect;
            else
                SetRect(&Area, 0, 0, To->Width, To->Height);
            if (Area.right > static_cast<LONG>(To->Width))
                Area.right = To->Width;
            if (Area.bottom > static_cast<LONG>(To->Height))
                Area.bottom = To->Height;
            if (Area.left < Area.right && Area.top < Area.bottom)
            {
                SgCopyRect(Source, Face * SourceLevels + Level, &Area, Dest, Face * DestLevels + DestLevel,
                           DestLevel == 0 ? Args->DstPoint.x : 0, DestLevel == 0 ? Args->DstPoint.y : 0);
            }
            Level += 1;
        }
    }
    return S_OK;
}

HRESULT APIENTRY
SgBufBlt(
    HANDLE DeviceHandle,
    const D3DDDIARG_BUFFERBLT* Args)
{
    const SgResource* Source;
    const SgResource* Dest;

    UNREFERENCED_PARAMETER(DeviceHandle);
    if (Args == nullptr)
        return E_INVALIDARG;
    Source = SgResourceOf(Args->hSrcResource);
    Dest = SgResourceOf(Args->hDstResource);
    if (Source == nullptr || Dest == nullptr ||
        static_cast<UINT64>(Args->SrcRange.Offset) + Args->SrcRange.Size > Source->Subresources[0].Width ||
        static_cast<UINT64>(Args->Offset) + Args->SrcRange.Size > Dest->Subresources[0].Width)
    {
        return E_INVALIDARG;
    }
    MoveMemory(Dest->Subresources[0].Data + Args->Offset, Source->Subresources[0].Data + Args->SrcRange.Offset,
               Args->SrcRange.Size);
    return S_OK;
}

HRESULT APIENTRY
SgVolBlt(
    HANDLE DeviceHandle,
    const D3DDDIARG_VOLUMEBLT* Args)
{
    const SgResource* Source;
    const SgResource* Dest;
    UINT BlockWidth;
    UINT BlockHeight;
    UINT BlockBytes;

    UNREFERENCED_PARAMETER(DeviceHandle);
    if (Args == nullptr)
        return E_INVALIDARG;
    Source = SgResourceOf(Args->hSrcResource);
    Dest = SgResourceOf(Args->hDstResource);
    if (Source == nullptr || Dest == nullptr || !SgSameLayout(Source->Format, Dest->Format))
        return E_INVALIDARG;
    SgFormatLayout(Source->Format, &BlockWidth, &BlockHeight, &BlockBytes);
    UINT Level = 0;
    for (UINT DestLevel = 0; DestLevel < Dest->Count; DestLevel++)
    {
        const SgSubresource* To = &Dest->Subresources[DestLevel];
        D3DDDIBOX Box;
        UINT DstX = 0;
        UINT DstY = 0;
        UINT DstZ = 0;

        while (Level < Source->Count && Source->Subresources[Level].Width > To->Width)
            Level += 1;
        if (Level >= Source->Count || Source->Subresources[Level].Width != To->Width)
            break;
        const SgSubresource* From = &Source->Subresources[Level];
        if (DestLevel == 0)
        {
            Box = Args->SrcBox;
            DstX = Args->DstX;
            DstY = Args->DstY;
            DstZ = Args->DstZ;
        }
        else
        {
            Box.Left = Box.Top = Box.Front = 0;
            Box.Right = To->Width;
            Box.Bottom = To->Height;
            Box.Back = To->Depth;
        }
        Box.Right = Box.Right < From->Width ? Box.Right : From->Width;
        Box.Bottom = Box.Bottom < From->Height ? Box.Bottom : From->Height;
        Box.Back = Box.Back < From->Depth ? Box.Back : From->Depth;
        if (Box.Right > Box.Left && DstX + (Box.Right - Box.Left) > To->Width)
            Box.Right = Box.Left + (To->Width - DstX);
        if (Box.Bottom > Box.Top && DstY + (Box.Bottom - Box.Top) > To->Height)
            Box.Bottom = Box.Top + (To->Height - DstY);
        if (Box.Back > Box.Front && DstZ + (Box.Back - Box.Front) > To->Depth)
            Box.Back = Box.Front + (To->Depth - DstZ);
        for (UINT Slice = Box.Front; Slice < Box.Back; Slice++)
        {
            for (UINT Row = Box.Top; Row < Box.Bottom; Row++)
            {
                CopyMemory(To->Data + static_cast<SIZE_T>(DstZ + Slice - Box.Front) * To->SlicePitch +
                               static_cast<SIZE_T>(DstY + Row - Box.Top) * To->Pitch + DstX * BlockBytes,
                           From->Data + static_cast<SIZE_T>(Slice) * From->SlicePitch +
                               static_cast<SIZE_T>(Row) * From->Pitch + Box.Left * BlockBytes,
                           (Box.Right - Box.Left) * BlockBytes);
            }
        }
        Level += 1;
    }
    return S_OK;
}
