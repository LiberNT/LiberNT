/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the output sizes that the AVI decompressor offers for small and very large frames
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <apitest.h>
#include <windows.h>
#include <dshow.h>
#include <vfw.h>

#define CODEC mmioFOURCC('t', 's', 't', '3')

static const CLSID CLSID_AviDecompressor = { 0xcf49d4e0, 0x1115, 0x11ce, { 0xb0, 0x3a, 0x00, 0x20, 0xaf, 0x0b, 0xa7, 0x70 } };

static HRESULT WINAPI Pin_QueryInterface(IPin *iface, REFIID iid, void **out)
{
    if (IsEqualGUID(iid, &IID_IUnknown) || IsEqualGUID(iid, &IID_IPin))
    {
        *out = iface;
        return S_OK;
    }
    *out = NULL;
    return E_NOINTERFACE;
}

static ULONG WINAPI Pin_AddRef(IPin *iface) { return 2; }
static ULONG WINAPI Pin_Release(IPin *iface) { return 1; }
static HRESULT WINAPI Pin_Connect(IPin *iface, IPin *peer, const AM_MEDIA_TYPE *mt) { return E_NOTIMPL; }
static HRESULT WINAPI Pin_ReceiveConnection(IPin *iface, IPin *peer, const AM_MEDIA_TYPE *mt) { return E_NOTIMPL; }
static HRESULT WINAPI Pin_Disconnect(IPin *iface) { return S_OK; }
static HRESULT WINAPI Pin_ConnectedTo(IPin *iface, IPin **peer) { *peer = NULL; return VFW_E_NOT_CONNECTED; }
static HRESULT WINAPI Pin_ConnectionMediaType(IPin *iface, AM_MEDIA_TYPE *mt) { return VFW_E_NOT_CONNECTED; }
static HRESULT WINAPI Pin_QueryPinInfo(IPin *iface, PIN_INFO *info) { ZeroMemory(info, sizeof(*info)); info->dir = PINDIR_OUTPUT; return S_OK; }
static HRESULT WINAPI Pin_QueryDirection(IPin *iface, PIN_DIRECTION *dir) { *dir = PINDIR_OUTPUT; return S_OK; }
static HRESULT WINAPI Pin_QueryId(IPin *iface, WCHAR **id) { return E_NOTIMPL; }
static HRESULT WINAPI Pin_QueryAccept(IPin *iface, const AM_MEDIA_TYPE *mt) { return S_OK; }
static HRESULT WINAPI Pin_EnumMediaTypes(IPin *iface, IEnumMediaTypes **out) { return E_NOTIMPL; }
static HRESULT WINAPI Pin_QueryInternalConnections(IPin *iface, IPin **pins, ULONG *count) { return E_NOTIMPL; }
static HRESULT WINAPI Pin_EndOfStream(IPin *iface) { return S_OK; }
static HRESULT WINAPI Pin_BeginFlush(IPin *iface) { return S_OK; }
static HRESULT WINAPI Pin_EndFlush(IPin *iface) { return S_OK; }
static HRESULT WINAPI Pin_NewSegment(IPin *iface, REFERENCE_TIME start, REFERENCE_TIME stop, double rate) { return S_OK; }

static IPinVtbl PinVtbl =
{
    Pin_QueryInterface, Pin_AddRef, Pin_Release, Pin_Connect, Pin_ReceiveConnection, Pin_Disconnect, Pin_ConnectedTo,
    Pin_ConnectionMediaType, Pin_QueryPinInfo, Pin_QueryDirection, Pin_QueryId, Pin_QueryAccept, Pin_EnumMediaTypes,
    Pin_QueryInternalConnections, Pin_EndOfStream, Pin_BeginFlush, Pin_EndFlush, Pin_NewSegment
};

static IPin SourcePin = { &PinVtbl };

static LRESULT CALLBACK
CodecProc(DWORD_PTR Id, HDRVR Driver, UINT Message, LPARAM Param1, LPARAM Param2)
{
    switch (Message)
    {
        case DRV_LOAD:
        case DRV_OPEN:
        case DRV_CLOSE:
        case DRV_ENABLE:
        case DRV_DISABLE:
        case DRV_FREE:
            return 1;
        case ICM_DECOMPRESS_QUERY:
        case ICM_DECOMPRESS_BEGIN:
        case ICM_DECOMPRESS_END:
            return ICERR_OK;
    }
    return ICERR_UNSUPPORTED;
}

static void
TestSize(LONG Width, LONG Height, BOOL Fits)
{
    VIDEOINFOHEADER Format = { { 0 } }, *Offered;
    AM_MEDIA_TYPE Type = { { 0 } }, *Next;
    ULONG Count = 0, Fetched;
    IEnumMediaTypes *Types;
    IBaseFilter *Filter;
    ULONGLONG Needed;
    IPin *Sink, *Source;
    HRESULT hr;

    hr = CoCreateInstance(&CLSID_AviDecompressor, NULL, CLSCTX_INPROC_SERVER, &IID_IBaseFilter, (void **)&Filter);
    ok(hr == S_OK, "CoCreateInstance returned 0x%08lx\n", hr);
    if (FAILED(hr))
        return;
    ok(IBaseFilter_FindPin(Filter, L"In", &Sink) == S_OK, "There is no input pin\n");
    ok(IBaseFilter_FindPin(Filter, L"Out", &Source) == S_OK, "There is no output pin\n");

    Format.bmiHeader.biSize = sizeof(Format.bmiHeader);
    Format.bmiHeader.biWidth = Width;
    Format.bmiHeader.biHeight = Height;
    Format.bmiHeader.biPlanes = 1;
    Format.bmiHeader.biBitCount = 24;
    Format.bmiHeader.biCompression = CODEC;
    Type.majortype = MEDIATYPE_Video;
    Type.subtype = MEDIATYPE_Video;
    Type.subtype.Data1 = CODEC;
    Type.formattype = FORMAT_VideoInfo;
    Type.cbFormat = sizeof(Format);
    Type.pbFormat = (PBYTE)&Format;
    hr = IPin_ReceiveConnection(Sink, &SourcePin, &Type);
    trace("%ld x %ld: ReceiveConnection returned 0x%08lx\n", Width, Height, hr);
    if (Fits)
        ok(hr == S_OK, "%ld x %ld: ReceiveConnection returned 0x%08lx\n", Width, Height, hr);
    if (SUCCEEDED(hr))
    {
        hr = IPin_EnumMediaTypes(Source, &Types);
        ok(hr == S_OK, "EnumMediaTypes returned 0x%08lx\n", hr);
        while (SUCCEEDED(hr) && Count < 100 && IEnumMediaTypes_Next(Types, 1, &Next, &Fetched) == S_OK)
        {
            Offered = (VIDEOINFOHEADER *)Next->pbFormat;
            Needed = (((ULONGLONG)Width * Offered->bmiHeader.biBitCount + 31) / 32) * 4 * Height;
            ok(Offered->bmiHeader.biSizeImage >= Needed && Next->lSampleSize >= Needed, "%ld x %ld x %u: sizes %lu and %lu\n",
               Width, Height, Offered->bmiHeader.biBitCount, Offered->bmiHeader.biSizeImage, Next->lSampleSize);
            CoTaskMemFree(Next->pbFormat);
            CoTaskMemFree(Next);
            Count++;
        }
        trace("%ld x %ld: %lu types\n", Width, Height, Count);
        if (Fits)
            ok(Count != 0, "%ld x %ld: no types\n", Width, Height);
        if (SUCCEEDED(hr))
            IEnumMediaTypes_Release(Types);
        IPin_Disconnect(Sink);
    }
    IPin_Release(Sink);
    IPin_Release(Source);
    IBaseFilter_Release(Filter);
}

START_TEST(DecoderFrameSize)
{
    CoInitialize(NULL);
    ok(ICInstall(ICTYPE_VIDEO, CODEC, (LPARAM)CodecProc, NULL, ICINSTALL_FUNCTION), "ICInstall failed\n");
    TestSize(1, 1, TRUE);
    TestSize(3, 2, TRUE);
    TestSize(640, 480, TRUE);
    TestSize(0x10000, 0x10000, FALSE);
    TestSize(0x10000, 0x5556, FALSE);
    TestSize(0x10000001, 1, FALSE);
    ICRemove(ICTYPE_VIDEO, CODEC, 0);
    CoUninitialize();
}
