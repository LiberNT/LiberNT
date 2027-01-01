/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test for the size a locked Direct3D 11 media buffer reports
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <apitest.h>
#include <initguid.h>
#include <d3d11.h>
#include <mfapi.h>
#include <mferror.h>

typedef struct _SURFACE_FORMAT
{
    DXGI_FORMAT Format;
    PCSTR Name;
    UINT PixelBytes;
    BOOL Planar;
} SURFACE_FORMAT;

static const SURFACE_FORMAT Formats[] =
{
    { DXGI_FORMAT_NV12, "NV12", 1, TRUE },
    { DXGI_FORMAT_P010, "P010", 2, TRUE },
    { DXGI_FORMAT_B8G8R8A8_UNORM, "BGRA", 4, FALSE },
};

static const SIZE Sizes[] = { { 1504, 720 }, { 1920, 1088 }, { 98, 34 } };

static BYTE PatternByte(UINT Row, UINT Column)
{
    return (BYTE)(Row * 7 + Column * 3 + 1);
}

static BOOL RowMatches(const BYTE *Data, LONG Pitch, UINT Row, UINT RowBytes)
{
    UINT Column;

    for (Column = 0; Column < RowBytes; Column++)
    {
        if (Data[(SIZE_T)Row * Pitch + Column] != PatternByte(Row, Column)) return FALSE;
    }
    return TRUE;
}

static void TestLock(IMF2DBuffer2 *Buffer, const SURFACE_FORMAT *Format, SIZE Size, MF2DBuffer_LockFlags Flags)
{
    UINT Rows = Format->Planar ? Size.cy * 3 / 2 : Size.cy, RowBytes = Size.cx * Format->PixelBytes;
    BYTE *Scanline = NULL, *Start = NULL;
    DWORD Length = 0;
    LONG Pitch = 0;
    HRESULT hr;

    hr = IMF2DBuffer2_Lock2DSize(Buffer, Flags, &Scanline, &Pitch, &Start, &Length);
    ok(hr == S_OK, "%s %ldx%ld, lock %d: the lock gave 0x%lx\n", Format->Name, Size.cx, Size.cy, Flags, hr);
    if (hr != S_OK) return;

    ok(Pitch >= (LONG)RowBytes, "%s %ldx%ld, lock %d: pitch %ld\n", Format->Name, Size.cx, Size.cy, Flags, Pitch);
    ok(Start == Scanline, "%s %ldx%ld, lock %d: the buffer does not start at its first row\n",
       Format->Name, Size.cx, Size.cy, Flags);
    ok(Length == (DWORD)Pitch * Rows, "%s %ldx%ld, lock %d: length %lu, expected %lu (pitch %ld, %u rows)\n",
       Format->Name, Size.cx, Size.cy, Flags, Length, (DWORD)Pitch * Rows, Pitch, Rows);

    if (Flags != MF2DBuffer_LockFlags_Write)
    {
        ok(RowMatches(Start, Pitch, 0, RowBytes), "%s %ldx%ld: wrong first row\n", Format->Name, Size.cx, Size.cy);
        ok(RowMatches(Start, Pitch, Size.cy - 1, RowBytes), "%s %ldx%ld: wrong last picture row\n",
           Format->Name, Size.cx, Size.cy);
        ok(RowMatches(Start, Pitch, Rows - 1, RowBytes), "%s %ldx%ld: wrong last row\n",
           Format->Name, Size.cx, Size.cy);
    }

    hr = IMF2DBuffer2_Unlock2D(Buffer);
    ok(hr == S_OK, "%s: the unlock gave 0x%lx\n", Format->Name, hr);
}

static ID3D11Texture2D *CreatePattern(ID3D11Device *Device, const SURFACE_FORMAT *Format, SIZE Size)
{
    UINT Rows = Format->Planar ? Size.cy * 3 / 2 : Size.cy, RowBytes = Size.cx * Format->PixelBytes, Row, Column;
    D3D11_SUBRESOURCE_DATA Initial = { 0 };
    D3D11_TEXTURE2D_DESC Desc = { 0 };
    ID3D11Texture2D *Texture = NULL;
    BYTE *Data;
    HRESULT hr;

    Data = malloc((SIZE_T)RowBytes * Rows);
    if (!Data) return NULL;
    for (Row = 0; Row < Rows; Row++)
    {
        for (Column = 0; Column < RowBytes; Column++)
            Data[(SIZE_T)Row * RowBytes + Column] = PatternByte(Row, Column);
    }

    Desc.Width = Size.cx;
    Desc.Height = Size.cy;
    Desc.MipLevels = Desc.ArraySize = Desc.SampleDesc.Count = 1;
    Desc.Format = Format->Format;
    Desc.Usage = D3D11_USAGE_DEFAULT;
    Desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    Initial.pSysMem = Data;
    Initial.SysMemPitch = RowBytes;
    hr = ID3D11Device_CreateTexture2D(Device, &Desc, &Initial, &Texture);
    ok(hr == S_OK, "%s %ldx%ld: the texture gave 0x%lx\n", Format->Name, Size.cx, Size.cy, hr);
    free(Data);
    return hr == S_OK ? Texture : NULL;
}

static void TestSurface(ID3D11Device *Device, const SURFACE_FORMAT *Format, SIZE Size)
{
    ID3D11Texture2D *Texture = CreatePattern(Device, Format, Size);
    IMFMediaBuffer *Media = NULL;
    IMF2DBuffer2 *Buffer = NULL;
    HRESULT hr;

    if (!Texture) return;
    hr = MFCreateDXGISurfaceBuffer(&IID_ID3D11Texture2D, (IUnknown *)Texture, 0, FALSE, &Media);
    ok(hr == S_OK, "%s: the media buffer gave 0x%lx\n", Format->Name, hr);
    if (hr == S_OK) hr = IMFMediaBuffer_QueryInterface(Media, &IID_IMF2DBuffer2, (void **)&Buffer);
    ok(hr == S_OK, "%s: no two-dimensional buffer, 0x%lx\n", Format->Name, hr);
    if (hr == S_OK)
    {
        TestLock(Buffer, Format, Size, MF2DBuffer_LockFlags_Read);
        TestLock(Buffer, Format, Size, MF2DBuffer_LockFlags_ReadWrite);
        TestLock(Buffer, Format, Size, MF2DBuffer_LockFlags_Write);
        IMF2DBuffer2_Release(Buffer);
    }
    if (Media) IMFMediaBuffer_Release(Media);
    ID3D11Texture2D_Release(Texture);
}

START_TEST(DxgiSurfaceLength)
{
    static const D3D_DRIVER_TYPE Drivers[] = { D3D_DRIVER_TYPE_HARDWARE, D3D_DRIVER_TYPE_WARP };
    ID3D11Device *Device = NULL;
    UINT Index, SizeIndex, Support;
    HRESULT hr = E_FAIL;

    for (Index = 0; Index < _countof(Drivers) && FAILED(hr); Index++)
    {
        hr = D3D11CreateDevice(NULL, Drivers[Index], NULL, D3D11_CREATE_DEVICE_VIDEO_SUPPORT, NULL, 0,
                               D3D11_SDK_VERSION, &Device, NULL, NULL);
        if (FAILED(hr))
            hr = D3D11CreateDevice(NULL, Drivers[Index], NULL, 0, NULL, 0, D3D11_SDK_VERSION, &Device, NULL, NULL);
    }
    if (FAILED(hr))
    {
        skip("No Direct3D 11 device, 0x%lx\n", hr);
        return;
    }

    for (Index = 0; Index < _countof(Formats); Index++)
    {
        Support = 0;
        hr = ID3D11Device_CheckFormatSupport(Device, Formats[Index].Format, &Support);
        if (FAILED(hr) || !(Support & D3D11_FORMAT_SUPPORT_TEXTURE2D))
        {
            skip("%s textures are not supported\n", Formats[Index].Name);
            continue;
        }
        for (SizeIndex = 0; SizeIndex < _countof(Sizes); SizeIndex++)
            TestSurface(Device, &Formats[Index], Sizes[SizeIndex]);
    }
    ID3D11Device_Release(Device);
}
