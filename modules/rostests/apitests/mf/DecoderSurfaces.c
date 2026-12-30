/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that the video decoders hand out their Direct3D 11 surfaces and leave those alone that a client holds
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <apitest.h>
#include <initguid.h>
#include <d3d11.h>
#include <d3d10.h>
#include <mfapi.h>
#include <mferror.h>
#include <mfidl.h>
#include <mftransform.h>

#include "DecoderSurfaces.h"

#define UNITS 24
#define HELD 3
#define ASKED 16
#define SIZE 256
#define FRAME_TIME 166667

static const CLSID ClsidH264Decoder = { 0x62ce7e72, 0x4c71, 0x4d20, { 0xb1, 0x5d, 0x45, 0x28, 0x31, 0xa8, 0x7d, 0x9d } };
static const CLSID ClsidVp9Decoder = { 0xe3aaf548, 0xc9a4, 0x4c6e, { 0x23, 0x4d, 0x5a, 0xda, 0x37, 0x4b, 0x00, 0x00 } };

typedef struct _GPU
{
    ID3D11Device *Device;
    ID3D11DeviceContext *Context;
    IMFDXGIDeviceManager *Manager;
    BOOL HasVideoDevice;
} GPU;

typedef struct _PICTURE
{
    IMFSample *Sample;
    ID3D11Texture2D *Texture;
    UINT Slice;
} PICTURE;

static BOOL CreateGpu(GPU *Gpu)
{
    ID3D10Multithread *Multithread;
    ID3D11VideoDevice *Video;
    UINT Token;
    HRESULT Hr;

    memset(Gpu, 0, sizeof(*Gpu));
    Hr = D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, D3D11_CREATE_DEVICE_VIDEO_SUPPORT, NULL, 0,
                           D3D11_SDK_VERSION, &Gpu->Device, NULL, &Gpu->Context);
    if (FAILED(Hr))
    {
        skip("No device with video support: %#lx\n", Hr);
        return FALSE;
    }
    if (SUCCEEDED(ID3D11Device_QueryInterface(Gpu->Device, &IID_ID3D10Multithread, (void **)&Multithread)))
    {
        ID3D10Multithread_SetMultithreadProtected(Multithread, TRUE);
        ID3D10Multithread_Release(Multithread);
    }
    Hr = ID3D11Device_QueryInterface(Gpu->Device, &IID_ID3D11VideoDevice, (void **)&Video);
    ok(Hr == S_OK || Hr == E_NOINTERFACE, "ID3D11VideoDevice: %#lx\n", Hr);
    Gpu->HasVideoDevice = SUCCEEDED(Hr);
    if (Gpu->HasVideoDevice) ID3D11VideoDevice_Release(Video);
    Hr = MFCreateDXGIDeviceManager(&Token, &Gpu->Manager);
    ok(Hr == S_OK, "MFCreateDXGIDeviceManager: %#lx\n", Hr);
    if (FAILED(Hr)) return FALSE;
    Hr = IMFDXGIDeviceManager_ResetDevice(Gpu->Manager, (IUnknown *)Gpu->Device, Token);
    ok(Hr == S_OK, "ResetDevice: %#lx\n", Hr);
    return SUCCEEDED(Hr);
}

static void ReleaseGpu(GPU *Gpu)
{
    if (Gpu->Manager) IMFDXGIDeviceManager_Release(Gpu->Manager);
    if (Gpu->Context) ID3D11DeviceContext_Release(Gpu->Context);
    if (Gpu->Device) ID3D11Device_Release(Gpu->Device);
}

static IMFMediaType *CreateType(const GUID *Format)
{
    IMFMediaType *Type;

    MFCreateMediaType(&Type);
    IMFMediaType_SetGUID(Type, &MF_MT_MAJOR_TYPE, &MFMediaType_Video);
    IMFMediaType_SetGUID(Type, &MF_MT_SUBTYPE, Format);
    IMFMediaType_SetUINT64(Type, &MF_MT_FRAME_SIZE, (UINT64)SIZE << 32 | SIZE);
    IMFMediaType_SetUINT64(Type, &MF_MT_FRAME_RATE, 60ULL << 32 | 1);
    return Type;
}

/* Asked is the number of samples that the client wants to hold at a time, 0 leaves it to the decoder. */
static IMFTransform *CreateDecoder(GPU *Gpu, const char *Name, const CLSID *Clsid, const GUID *Format, UINT Asked)
{
    IMFTransform *Transform = NULL;
    MFT_OUTPUT_STREAM_INFO Info;
    IMFAttributes *Attributes;
    IMFMediaType *Type;
    HRESULT Hr, ManagerHr;

    Hr = CoCreateInstance(Clsid, NULL, CLSCTX_INPROC_SERVER, &IID_IMFTransform, (void **)&Transform);
    if (FAILED(Hr))
    {
        skip("%s: no decoder: %#lx\n", Name, Hr);
        return NULL;
    }
    if (Asked)
    {
        Hr = IMFTransform_GetAttributes(Transform, &Attributes);
        ok(Hr == S_OK, "%s: GetAttributes: %#lx\n", Name, Hr);
        if (SUCCEEDED(Hr))
        {
            Hr = IMFAttributes_SetUINT32(Attributes, &MF_SA_MINIMUM_OUTPUT_SAMPLE_COUNT_PROGRESSIVE, Asked);
            ok(Hr == S_OK, "%s: asking for %u samples: %#lx\n", Name, Asked, Hr);
            IMFAttributes_Release(Attributes);
        }
    }
    ManagerHr = IMFTransform_ProcessMessage(Transform, MFT_MESSAGE_SET_D3D_MANAGER, (ULONG_PTR)Gpu->Manager);
    ok(ManagerHr == (Gpu->HasVideoDevice ? S_OK : E_NOINTERFACE),
       "%s: MFT_MESSAGE_SET_D3D_MANAGER: %#lx, video device %d\n", Name, ManagerHr, Gpu->HasVideoDevice);
    Type = CreateType(Format);
    Hr = IMFTransform_SetInputType(Transform, 0, Type, 0);
    ok(Hr == S_OK, "%s: SetInputType: %#lx\n", Name, Hr);
    IMFMediaType_Release(Type);
    Type = CreateType(&MFVideoFormat_NV12);
    Hr = IMFTransform_SetOutputType(Transform, 0, Type, 0);
    ok(Hr == S_OK, "%s: SetOutputType: %#lx\n", Name, Hr);
    IMFMediaType_Release(Type);
    Hr = IMFTransform_GetOutputStreamInfo(Transform, 0, &Info);
    ok(Hr == S_OK, "%s: GetOutputStreamInfo: %#lx\n", Name, Hr);
    if (SUCCEEDED(Hr))
        ok(!!(Info.dwFlags & MFT_OUTPUT_STREAM_PROVIDES_SAMPLES) == Gpu->HasVideoDevice,
           "%s: output flags %#lx, video device %d\n", Name, Info.dwFlags, Gpu->HasVideoDevice);
    if (FAILED(ManagerHr))
    {
        if (!Gpu->HasVideoDevice && ManagerHr == E_NOINTERFACE)
            skip("%s: no ID3D11VideoDevice for the surface checks\n", Name);
        IMFTransform_Release(Transform);
        return NULL;
    }
    IMFTransform_ProcessMessage(Transform, MFT_MESSAGE_NOTIFY_BEGIN_STREAMING, 0);
    IMFTransform_ProcessMessage(Transform, MFT_MESSAGE_NOTIFY_START_OF_STREAM, 0);
    return Transform;
}

static void SendUnit(IMFTransform *Transform, const char *Name, const BYTE *Data, UINT Size, UINT Index)
{
    IMFMediaBuffer *Buffer;
    IMFSample *Sample;
    BYTE *Target;
    HRESULT Hr;

    MFCreateMemoryBuffer(Size, &Buffer);
    IMFMediaBuffer_Lock(Buffer, &Target, NULL, NULL);
    memcpy(Target, Data, Size);
    IMFMediaBuffer_Unlock(Buffer);
    IMFMediaBuffer_SetCurrentLength(Buffer, Size);
    MFCreateSample(&Sample);
    IMFSample_AddBuffer(Sample, Buffer);
    IMFSample_SetSampleTime(Sample, (LONGLONG)Index * FRAME_TIME);
    IMFSample_SetSampleDuration(Sample, FRAME_TIME);
    Hr = IMFTransform_ProcessInput(Transform, 0, Sample, 0);
    ok(Hr == S_OK, "%s: input %u: %#lx\n", Name, Index, Hr);
    IMFSample_Release(Sample);
    IMFMediaBuffer_Release(Buffer);
}

static HRESULT TakeSample(IMFTransform *Transform, const char *Name, IMFSample **Sample)
{
    MFT_OUTPUT_DATA_BUFFER Output;
    IMFMediaType *Type;
    DWORD Status;
    HRESULT Hr;

    for (;;)
    {
        memset(&Output, 0, sizeof(Output));
        Hr = IMFTransform_ProcessOutput(Transform, 0, 1, &Output, &Status);
        if (Output.pEvents) IMFCollection_Release(Output.pEvents);
        *Sample = Output.pSample;
        if (Hr != MF_E_TRANSFORM_STREAM_CHANGE) return Hr;
        Hr = IMFTransform_GetOutputAvailableType(Transform, 0, 0, &Type);
        ok(Hr == S_OK, "%s: GetOutputAvailableType: %#lx\n", Name, Hr);
        if (FAILED(Hr)) return Hr;
        Hr = IMFTransform_SetOutputType(Transform, 0, Type, 0);
        ok(Hr == S_OK, "%s: new output type: %#lx\n", Name, Hr);
        IMFMediaType_Release(Type);
        if (FAILED(Hr)) return Hr;
    }
}

/* Takes over the sample. Returns FALSE if the picture is not a Direct3D 11 surface. */
static BOOL OpenPicture(IMFSample *Sample, PICTURE *Picture)
{
    IMFMediaBuffer *Buffer = NULL;
    IMFDXGIBuffer *Dxgi = NULL;
    BOOL Opened;

    memset(Picture, 0, sizeof(*Picture));
    Picture->Sample = Sample;
    Opened = SUCCEEDED(IMFSample_GetBufferByIndex(Sample, 0, &Buffer)) &&
             SUCCEEDED(IMFMediaBuffer_QueryInterface(Buffer, &IID_IMFDXGIBuffer, (void **)&Dxgi)) &&
             SUCCEEDED(IMFDXGIBuffer_GetResource(Dxgi, &IID_ID3D11Texture2D, (void **)&Picture->Texture)) &&
             SUCCEEDED(IMFDXGIBuffer_GetSubresourceIndex(Dxgi, &Picture->Slice));
    if (Dxgi) IMFDXGIBuffer_Release(Dxgi);
    if (Buffer) IMFMediaBuffer_Release(Buffer);
    return Opened;
}

static void ClosePicture(PICTURE *Picture)
{
    if (Picture->Texture) ID3D11Texture2D_Release(Picture->Texture);
    if (Picture->Sample) IMFSample_Release(Picture->Sample);
    memset(Picture, 0, sizeof(*Picture));
}

static void CheckLuma(GPU *Gpu, const char *Name, const PICTURE *Picture, UINT Index, const char *When)
{
    const UINT Wanted = 16 + 8 * Index;
    const D3D11_BOX Box = { 0, 0, 0, SIZE, SIZE, 1 };
    D3D11_MAPPED_SUBRESOURCE Mapped;
    ID3D11Texture2D *Staging;
    D3D11_TEXTURE2D_DESC Desc;
    UINT X, Y, Bad = 0, First = 0;
    HRESULT Hr;

    ID3D11Texture2D_GetDesc(Picture->Texture, &Desc);
    Desc.Width = Desc.Height = SIZE;
    Desc.ArraySize = 1;
    Desc.Usage = D3D11_USAGE_STAGING;
    Desc.BindFlags = Desc.MiscFlags = 0;
    Desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    Hr = ID3D11Device_CreateTexture2D(Gpu->Device, &Desc, NULL, &Staging);
    ok(Hr == S_OK, "%s: staging texture: %#lx\n", Name, Hr);
    if (FAILED(Hr)) return;
    ID3D11DeviceContext_CopySubresourceRegion(Gpu->Context, (ID3D11Resource *)Staging, 0, 0, 0, 0,
                                              (ID3D11Resource *)Picture->Texture, Picture->Slice, &Box);
    Hr = ID3D11DeviceContext_Map(Gpu->Context, (ID3D11Resource *)Staging, 0, D3D11_MAP_READ, 0, &Mapped);
    ok(Hr == S_OK, "%s: Map: %#lx\n", Name, Hr);
    if (SUCCEEDED(Hr))
    {
        for (Y = 0; Y < SIZE; Y++)
            for (X = 0; X < SIZE; X++)
            {
                const UINT Luma = ((const BYTE *)Mapped.pData)[Y * Mapped.RowPitch + X];
                if ((Luma > Wanted + 2 || Luma + 2 < Wanted) && !Bad++) First = Luma;
            }
        ok(!Bad, "%s: picture %u %s: %u wrong pixels, first %u, expected %u\n", Name, Index, When, Bad, First, Wanted);
        ID3D11DeviceContext_Unmap(Gpu->Context, (ID3D11Resource *)Staging, 0);
    }
    ID3D11Texture2D_Release(Staging);
}

/* The client keeps the first pictures while the decoder goes on. */
static void TestDecoder(GPU *Gpu, const char *Name, const CLSID *Clsid, const GUID *Format, const BYTE *Stream,
                        const UINT *Units, UINT Asked)
{
    IMFTransform *Transform = CreateDecoder(Gpu, Name, Clsid, Format, Asked);
    const UINT Keep = Asked ? Asked : HELD;
    PICTURE Kept[UNITS], Picture;
    UINT Index, Other, Done = 0, Sent = 0;
    D3D11_TEXTURE2D_DESC Desc;
    BOOL Drained = FALSE;
    IMFSample *Sample;
    HRESULT Hr;

    if (!Transform) return;
    memset(Kept, 0, sizeof(Kept));
    for (;;)
    {
        Hr = TakeSample(Transform, Name, &Sample);
        if (Hr == MF_E_TRANSFORM_NEED_MORE_INPUT)
        {
            if (Sent < UNITS)
            {
                SendUnit(Transform, Name, Stream + Units[Sent], Units[Sent + 1] - Units[Sent], Sent);
                Sent++;
                continue;
            }
            if (Drained) break;
            Drained = TRUE;
            IMFTransform_ProcessMessage(Transform, MFT_MESSAGE_NOTIFY_END_OF_STREAM, 0);
            IMFTransform_ProcessMessage(Transform, MFT_MESSAGE_COMMAND_DRAIN, 0);
            continue;
        }
        ok(Hr == S_OK, "%s, %u kept: picture %u: %#lx\n", Name, Keep, Done, Hr);
        if (Hr != S_OK || !Sample) break;
        if (!OpenPicture(Sample, &Picture))
        {
            skip("%s: decoded without the device\n", Name);
            ClosePicture(&Picture);
            break;
        }
        ID3D11Texture2D_GetDesc(Picture.Texture, &Desc);
        if (!Done)
        {
            trace("%s: %ux%u, %u slices, format %u, bind flags %#x, misc flags %#x\n", Name, Desc.Width, Desc.Height,
                  Desc.ArraySize, Desc.Format, Desc.BindFlags, Desc.MiscFlags);
            ok(Desc.BindFlags & D3D11_BIND_DECODER, "%s: bind flags %#x\n", Name, Desc.BindFlags);
            ok(Desc.ArraySize > 1, "%s: %u slices, not the decoder's texture array\n", Name, Desc.ArraySize);
        }
        for (Index = 0; Index < Keep && Index < Done; Index++)
            ok(Kept[Index].Texture != Picture.Texture || Kept[Index].Slice != Picture.Slice,
               "%s: picture %u reuses the surface of picture %u, which is still held\n", Name, Done, Index);
        CheckLuma(Gpu, Name, &Picture, Done, "when it came out");
        if (Done < Keep) Kept[Done] = Picture;
        else ClosePicture(&Picture);
        Done++;
    }
    ok(Done == UNITS, "%s, %u kept: %u of %u pictures\n", Name, Keep, Done, UNITS);
    for (Other = 0; Other < Keep && Other < Done; Other++)
        CheckLuma(Gpu, Name, &Kept[Other], Other, "after the others");
    IMFTransform_Release(Transform);
    for (Other = 0; Other < Keep && Other < Done; Other++)
    {
        CheckLuma(Gpu, Name, &Kept[Other], Other, "after the decoder");
        ClosePicture(&Kept[Other]);
    }
}

START_TEST(DecoderSurfaces)
{
    HRESULT Hr;
    GPU Gpu;

    CoInitializeEx(NULL, COINIT_MULTITHREADED);
    Hr = MFStartup(MF_VERSION, MFSTARTUP_FULL);
    if (FAILED(Hr)) trace("MFStartup: %#lx\n", Hr);
    if (CreateGpu(&Gpu))
    {
        TestDecoder(&Gpu, "H.264", &ClsidH264Decoder, &MFVideoFormat_H264, H264Stream, H264Units, 0);
        TestDecoder(&Gpu, "VP9", &ClsidVp9Decoder, &MFVideoFormat_VP90, Vp9Stream, Vp9Units, 0);
        TestDecoder(&Gpu, "H.264", &ClsidH264Decoder, &MFVideoFormat_H264, H264Stream, H264Units, ASKED);
        TestDecoder(&Gpu, "VP9", &ClsidVp9Decoder, &MFVideoFormat_VP90, Vp9Stream, Vp9Units, ASKED);
    }
    ReleaseGpu(&Gpu);
    if (SUCCEEDED(Hr)) MFShutdown();
    CoUninitialize();
}
