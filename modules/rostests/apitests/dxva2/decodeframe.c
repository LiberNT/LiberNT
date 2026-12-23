/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests that a DXVA2 decoder of the display driver decodes an H.264 picture
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <windows.h>
#include <d3d9.h>
#include <initguid.h>
#include <dxva2api.h>
#include <dxva.h>
#include <wine/test.h>
#include "../include/h264_idr.h"

#define SURFACES 4

static BOOL FillBuffer(IDirectXVideoDecoder *Decoder, UINT Type, const void *Data, UINT Size, UINT Padded, DXVA2_DecodeBufferDesc *Desc)
{
    void *Buffer = NULL, *Again = NULL;
    UINT BufferSize = 0, AgainSize = 0;
    HRESULT Hr;

    Hr = IDirectXVideoDecoder_GetBuffer(Decoder, Type, &Buffer, &BufferSize);
    ok(Hr == S_OK, "GetBuffer(%u): %#lx\n", Type, Hr);
    if (Hr != S_OK)
        return FALSE;
    ok(Buffer && BufferSize >= Padded, "buffer %u: %p, %u bytes, need %u\n", Type, Buffer, BufferSize, Padded);
    if (Buffer && BufferSize >= Padded)
    {
        memset(Buffer, 0, Padded);
        memcpy(Buffer, Data, Size);
    }
    Hr = IDirectXVideoDecoder_ReleaseBuffer(Decoder, Type);
    ok(Hr == S_OK, "ReleaseBuffer(%u): %#lx\n", Type, Hr);
    if (!Buffer || BufferSize < Padded)
        return FALSE;

    Hr = IDirectXVideoDecoder_GetBuffer(Decoder, Type, &Again, &AgainSize);
    ok(Hr == S_OK, "GetBuffer(%u) again: %#lx\n", Type, Hr);
    if (Hr == S_OK)
    {
        ok(AgainSize == BufferSize, "buffer %u: %u bytes, then %u\n", Type, BufferSize, AgainSize);
        ok(!memcmp(Again, Data, Size), "buffer %u lost its data\n", Type);
        memcpy(Again, Data, Size);
        IDirectXVideoDecoder_ReleaseBuffer(Decoder, Type);
    }
    memset(Desc, 0, sizeof(*Desc));
    Desc->CompressedBufferType = Type;
    Desc->DataSize = Padded;
    return TRUE;
}

static void CheckPicture(IDirect3DSurface9 *Surface)
{
    D3DLOCKED_RECT Locked;
    D3DSURFACE_DESC Desc;
    DWORD Luma = 0, Chroma = 0;
    const BYTE *Data;
    HRESULT Hr;
    UINT y;

    Hr = IDirect3DSurface9_GetDesc(Surface, &Desc);
    ok(Hr == S_OK, "GetDesc: %#lx\n", Hr);
    Hr = IDirect3DSurface9_LockRect(Surface, &Locked, NULL, D3DLOCK_READONLY);
    ok(Hr == S_OK, "LockRect: %#lx\n", Hr);
    if (Hr != S_OK)
        return;
    Data = Locked.pBits;
    for (y = 0; y < FRAME_SIZE; ++y)
        Luma = Crc32(Data + y * Locked.Pitch, FRAME_SIZE, Luma);
    for (y = 0; y < FRAME_SIZE / 2; ++y)
        Chroma = Crc32(Data + (Desc.Height + y) * Locked.Pitch, FRAME_SIZE, Chroma);
    ok(Luma == IDR_LUMA_CRC, "luma CRC %#lx, expected %#x, first bytes %u %u %u %u\n", Luma, IDR_LUMA_CRC, Data[0], Data[1], Data[2], Data[3]);
    ok(Chroma == IDR_CHROMA_CRC, "chroma CRC %#lx, expected %#x\n", Chroma, IDR_CHROMA_CRC);
    IDirect3DSurface9_UnlockRect(Surface);
}

static void DecodePicture(IDirectXVideoDecoder *Decoder, IDirect3DSurface9 *Surface, BYTE Index)
{
    const UINT Padded = (sizeof(IdrSlice) + 127) & ~127u;
    DXVA2_DecodeExecuteParams Execute = { 0 };
    DXVA2_DecodeBufferDesc Buffers[4];
    DXVA_PicParams_H264 Params;
    DXVA_Slice_H264_Short Slice = { 0 };
    DXVA_Qmatrix_H264 Matrix;
    BOOL Filled = TRUE;
    HRESULT Hr;

    FillPictureParameters(&Params);
    Params.CurrPic.Index7Bits = Index;
    memset(&Matrix, 16, sizeof(Matrix));
    Slice.SliceBytesInBuffer = Padded;

    Hr = IDirectXVideoDecoder_BeginFrame(Decoder, Surface, NULL);
    ok(Hr == S_OK, "BeginFrame(%u): %#lx\n", Index, Hr);
    if (Hr != S_OK)
        return;
    Filled &= FillBuffer(Decoder, DXVA2_PictureParametersBufferType, &Params, sizeof(Params), sizeof(Params), &Buffers[0]);
    Filled &= FillBuffer(Decoder, DXVA2_InverseQuantizationMatrixBufferType, &Matrix, sizeof(Matrix), sizeof(Matrix), &Buffers[1]);
    Filled &= FillBuffer(Decoder, DXVA2_SliceControlBufferType, &Slice, sizeof(Slice), sizeof(Slice), &Buffers[2]);
    Filled &= FillBuffer(Decoder, DXVA2_BitStreamDateBufferType, IdrSlice, sizeof(IdrSlice), Padded, &Buffers[3]);
    if (Filled)
    {
        Buffers[2].NumMBsInBuffer = Buffers[3].NumMBsInBuffer = FRAME_MBS;
        Execute.NumCompBuffers = ARRAYSIZE(Buffers);
        Execute.pCompressedBuffers = Buffers;
        Hr = IDirectXVideoDecoder_Execute(Decoder, &Execute);
        ok(Hr == S_OK, "Execute(%u): %#lx\n", Index, Hr);
    }
    Hr = IDirectXVideoDecoder_EndFrame(Decoder, NULL);
    ok(Hr == S_OK, "EndFrame(%u): %#lx\n", Index, Hr);
    if (Filled && Hr == S_OK)
        CheckPicture(Surface);
}

static void TestDecoder(IDirectXVideoDecoderService *Service)
{
    DXVA2_ConfigPictureDecode *Configs = NULL;
    IDirect3DSurface9 *Surfaces[SURFACES] = { NULL };
    IDirectXVideoDecoder *Decoder = NULL;
    DXVA2_VideoDesc Desc = { 0 };
    UINT Count = 0, i;
    HRESULT Hr;

    Desc.SampleWidth = Desc.SampleHeight = FRAME_SIZE;
    Desc.Format = (D3DFORMAT)MAKEFOURCC('N', 'V', '1', '2');
    Desc.InputSampleFreq.Numerator = Desc.OutputFrameFreq.Numerator = 30;
    Desc.InputSampleFreq.Denominator = Desc.OutputFrameFreq.Denominator = 1;
    Hr = IDirectXVideoDecoderService_GetDecoderConfigurations(Service, &DXVA2_ModeH264_E, &Desc, NULL, &Count, &Configs);
    if (Hr != S_OK)
    {
        skip("no H.264 decoder: %#lx\n", Hr);
        return;
    }
    for (i = 0; i < Count && Configs[i].ConfigBitstreamRaw != 2; ++i);
    ok(i < Count, "no short slice configuration\n");
    if (i < Count)
    {
        Hr = IDirectXVideoDecoderService_CreateSurface(Service, FRAME_SIZE, FRAME_SIZE, SURFACES - 1, Desc.Format, D3DPOOL_DEFAULT, 0, DXVA2_VideoDecoderRenderTarget, Surfaces, NULL);
        ok(Hr == S_OK, "CreateSurface: %#lx\n", Hr);
        if (Hr == S_OK)
        {
            Hr = IDirectXVideoDecoderService_CreateVideoDecoder(Service, &DXVA2_ModeH264_E, &Desc, &Configs[i], Surfaces, SURFACES, &Decoder);
            ok(Hr == S_OK, "CreateVideoDecoder: %#lx\n", Hr);
        }
    }
    for (i = 0; Decoder && i < SURFACES; ++i)
        DecodePicture(Decoder, Surfaces[i], i);
    if (Decoder)
        IDirectXVideoDecoder_Release(Decoder);
    for (i = 0; i < SURFACES; ++i)
    {
        if (Surfaces[i])
            IDirect3DSurface9_Release(Surfaces[i]);
    }
    CoTaskMemFree(Configs);
}

START_TEST(decodeframe)
{
    IDirectXVideoDecoderService *Service = NULL;
    D3DPRESENT_PARAMETERS Params = { 0 };
    IDirect3DDevice9 *Device = NULL;
    IDirect3D9 *D3D = Direct3DCreate9(D3D_SDK_VERSION);
    HWND Window;
    HRESULT Hr;

    if (!D3D)
    {
        skip("no Direct3D 9\n");
        return;
    }
    Window = CreateWindowExW(0, L"static", L"dxva2", WS_OVERLAPPEDWINDOW, 0, 0, 640, 480, NULL, NULL, NULL, NULL);
    Params.Windowed = TRUE;
    Params.hDeviceWindow = Window;
    Params.SwapEffect = D3DSWAPEFFECT_DISCARD;
    Hr = IDirect3D9_CreateDevice(D3D, D3DADAPTER_DEFAULT, D3DDEVTYPE_HAL, Window, D3DCREATE_HARDWARE_VERTEXPROCESSING | D3DCREATE_MULTITHREADED, &Params, &Device);
    if (Hr == D3D_OK)
    {
        Hr = DXVA2CreateVideoService(Device, &IID_IDirectXVideoDecoderService, (void **)&Service);
        ok(Hr == S_OK, "DXVA2CreateVideoService: %#lx\n", Hr);
        if (Service)
        {
            TestDecoder(Service);
            IDirectXVideoDecoderService_Release(Service);
        }
        IDirect3DDevice9_Release(Device);
    }
    else
        skip("no hardware Direct3D 9 device: %#lx\n", Hr);
    DestroyWindow(Window);
    IDirect3D9_Release(D3D);
}
