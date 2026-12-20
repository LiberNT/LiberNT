/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for geometry shaders that write several streams
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdio.h>
#include <d3d11.h>
#include <wine/test.h>
#include "../d3d12/so_streams.h"
#include "../d3d12/so_streams_model.h"

#define DROP(p) do { if (p) { (p)->Release(); (p) = NULL; } } while (0)
#define SLOTS D3D11_SO_BUFFER_SLOT_COUNT
#define BUFFER_SIZE 4096
#define WIDE_VALUES 128

static const struct
{
    const DWORD *Geometry;
    SIZE_T GeometrySize;
    const DWORD *Pixel;
    SIZE_T PixelSize;
} Shaders[STREAMS] =
{
    { StreamGeometryA, sizeof(StreamGeometryA), StreamPixelA, sizeof(StreamPixelA) },
    { StreamGeometryB, sizeof(StreamGeometryB), StreamPixelB, sizeof(StreamPixelB) },
    { StreamGeometryC, sizeof(StreamGeometryC), StreamPixelC, sizeof(StreamPixelC) },
    { StreamGeometryD, sizeof(StreamGeometryD), StreamPixelD, sizeof(StreamPixelD) },
};

static ID3D11Device *Device;
static ID3D11DeviceContext *Context;
static ID3D11Texture2D *Target, *TargetCopy;
static ID3D11RenderTargetView *TargetView;
static UINT Results[SLOTS][BUFFER_SIZE / sizeof(UINT)];
static D3D11_QUERY_DATA_SO_STATISTICS Statistics[STREAMS];
static BOOL Overflow[STREAMS];
static UINT Pixels[SLICES][POINTS][POINTS][4];

static BOOL Start(void)
{
    static const D3D_FEATURE_LEVEL Level = D3D_FEATURE_LEVEL_11_0;
    D3D11_TEXTURE2D_DESC Desc = { POINTS, POINTS, 1, SLICES, DXGI_FORMAT_R32G32B32A32_UINT, { 1, 0 }, D3D11_USAGE_DEFAULT, D3D11_BIND_RENDER_TARGET };
    const D3D11_VIEWPORT Viewport = { 0, 0, POINTS, POINTS, 0, 1 };
    ID3D11VertexShader *Vertex = NULL;
    HRESULT Hr;

    Hr = D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, 0, &Level, 1, D3D11_SDK_VERSION, &Device, NULL, &Context);
    ok(Hr == S_OK, "device: %#lx\n", Hr);
    if (FAILED(Hr))
        return FALSE;
    Hr = Device->CreateVertexShader(StreamVertex, sizeof(StreamVertex), NULL, &Vertex);
    ok(Hr == S_OK, "vertex shader: %#lx\n", Hr);
    Context->VSSetShader(Vertex, NULL, 0);
    DROP(Vertex);
    Context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_POINTLIST);
    Context->RSSetViewports(1, &Viewport);
    Hr = Device->CreateTexture2D(&Desc, NULL, &Target);
    ok(Hr == S_OK, "target: %#lx\n", Hr);
    if (FAILED(Hr))
        return FALSE;
    Hr = Device->CreateRenderTargetView(Target, NULL, &TargetView);
    ok(Hr == S_OK, "target view: %#lx\n", Hr);
    Desc.Usage = D3D11_USAGE_STAGING;
    Desc.BindFlags = 0;
    Desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    Hr = Device->CreateTexture2D(&Desc, NULL, &TargetCopy);
    ok(Hr == S_OK, "target copy: %#lx\n", Hr);
    return TargetView && TargetCopy;
}

/* Draws the points and collects the stream output buffers, the counters of each stream and the pixels. */
static BOOL Run(ID3D11GeometryShader *Geometry, const DWORD *PixelCode, SIZE_T PixelSize, const UINT Sizes[SLOTS])
{
    static const UINT Filler[BUFFER_SIZE / sizeof(UINT)] = {};
    static const FLOAT Clear[4] = { (FLOAT)UNTOUCHED, (FLOAT)UNTOUCHED, (FLOAT)UNTOUCHED, (FLOAT)UNTOUCHED };
    ID3D11Buffer *Buffers[SLOTS] = {}, *Copies[SLOTS] = {}, *None[SLOTS] = {};
    ID3D11Query *Counters[STREAMS] = {}, *Overflows[STREAMS] = {};
    const UINT Offsets[SLOTS] = {};
    ID3D11PixelShader *Pixel = NULL;
    D3D11_MAPPED_SUBRESOURCE Map;
    BOOL Good = TRUE;
    HRESULT Hr;

    for (UINT Slot = 0; Slot < SLOTS; Slot++)
    {
        D3D11_BUFFER_DESC Desc = { Sizes[Slot], D3D11_USAGE_DEFAULT, D3D11_BIND_STREAM_OUTPUT };
        const D3D11_SUBRESOURCE_DATA Data = { Filler };

        memset(Results[Slot], 0, sizeof(Results[Slot]));
        if (!Sizes[Slot])
            continue;
        Hr = Device->CreateBuffer(&Desc, &Data, &Buffers[Slot]);
        ok(Hr == S_OK, "buffer %u: %#lx\n", Slot, Hr);
        Desc.Usage = D3D11_USAGE_STAGING;
        Desc.BindFlags = 0;
        Desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        Hr = Device->CreateBuffer(&Desc, NULL, &Copies[Slot]);
        ok(Hr == S_OK, "buffer copy %u: %#lx\n", Slot, Hr);
        Good = Good && Buffers[Slot] && Copies[Slot];
    }
    for (UINT Stream = 0; Stream < STREAMS; Stream++)
    {
        const D3D11_QUERY_DESC Counter = { (D3D11_QUERY)(D3D11_QUERY_SO_STATISTICS_STREAM0 + Stream * 2) };
        const D3D11_QUERY_DESC Predicate = { (D3D11_QUERY)(D3D11_QUERY_SO_OVERFLOW_PREDICATE_STREAM0 + Stream * 2) };

        Hr = Device->CreateQuery(&Counter, &Counters[Stream]);
        ok(Hr == S_OK, "counter %u: %#lx\n", Stream, Hr);
        Hr = Device->CreateQuery(&Predicate, &Overflows[Stream]);
        ok(Hr == S_OK, "overflow %u: %#lx\n", Stream, Hr);
        Good = Good && Counters[Stream] && Overflows[Stream];
    }
    if (PixelCode)
    {
        Hr = Device->CreatePixelShader(PixelCode, PixelSize, NULL, &Pixel);
        ok(Hr == S_OK, "pixel shader: %#lx\n", Hr);
        Good = Good && Pixel;
    }
    if (Good)
    {
        Context->GSSetShader(Geometry, NULL, 0);
        Context->PSSetShader(Pixel, NULL, 0);
        Context->OMSetRenderTargets(1, &TargetView, NULL);
        Context->ClearRenderTargetView(TargetView, Clear);
        Context->SOSetTargets(SLOTS, Buffers, Offsets);
        for (UINT Stream = 0; Stream < STREAMS; Stream++)
        {
            Context->Begin(Counters[Stream]);
            Context->Begin(Overflows[Stream]);
        }
        Context->Draw(POINTS, 0);
        for (UINT Stream = 0; Stream < STREAMS; Stream++)
        {
            Context->End(Counters[Stream]);
            Context->End(Overflows[Stream]);
        }
        Context->SOSetTargets(SLOTS, None, Offsets);
        for (UINT Slot = 0; Slot < SLOTS; Slot++)
            if (Buffers[Slot])
                Context->CopyResource(Copies[Slot], Buffers[Slot]);
        Context->CopyResource(TargetCopy, Target);
        for (UINT Slot = 0; Slot < SLOTS; Slot++)
        {
            if (!Buffers[Slot])
                continue;
            Hr = Context->Map(Copies[Slot], 0, D3D11_MAP_READ, 0, &Map);
            ok(Hr == S_OK, "map buffer %u: %#lx\n", Slot, Hr);
            if (FAILED(Hr))
                continue;
            memcpy(Results[Slot], Map.pData, Sizes[Slot]);
            Context->Unmap(Copies[Slot], 0);
        }
        for (UINT Slice = 0; Slice < SLICES; Slice++)
        {
            Hr = Context->Map(TargetCopy, Slice, D3D11_MAP_READ, 0, &Map);
            ok(Hr == S_OK, "map slice %u: %#lx\n", Slice, Hr);
            if (FAILED(Hr))
                continue;
            for (UINT Row = 0; Row < POINTS; Row++)
                memcpy(Pixels[Slice][Row], (const BYTE *)Map.pData + Row * Map.RowPitch, sizeof(Pixels[Slice][Row]));
            Context->Unmap(TargetCopy, Slice);
        }
        for (UINT Stream = 0; Stream < STREAMS; Stream++)
        {
            while ((Hr = Context->GetData(Counters[Stream], &Statistics[Stream], sizeof(Statistics[Stream]), 0)) == S_FALSE)
                ;
            ok(Hr == S_OK, "counter %u: %#lx\n", Stream, Hr);
            while ((Hr = Context->GetData(Overflows[Stream], &Overflow[Stream], sizeof(Overflow[Stream]), 0)) == S_FALSE)
                ;
            ok(Hr == S_OK, "overflow %u: %#lx\n", Stream, Hr);
        }
    }
    for (UINT Stream = 0; Stream < STREAMS; Stream++)
    {
        DROP(Counters[Stream]);
        DROP(Overflows[Stream]);
    }
    for (UINT Slot = 0; Slot < SLOTS; Slot++)
    {
        DROP(Copies[Slot]);
        DROP(Buffers[Slot]);
    }
    DROP(Pixel);
    return Good;
}

/* The software adapter of Windows lets the clip distance of one stream clip another, and draws every stream of a shader
 * without a declaration. */
static void CheckPixels(const char *Name, const StreamVertices *Stream, BOOL Quirk)
{
    static UINT Expected[SLICES][POINTS][POINTS][4];

    ModelPixels(Stream, Expected);
    for (UINT Slice = 0; Slice < SLICES; Slice++)
        for (UINT Row = 0; Row < POINTS; Row++)
            for (UINT Column = 0; Column < POINTS; Column++)
            {
                const UINT *Got = Pixels[Slice][Row][Column];

                ok(!memcmp(Got, Expected[Slice][Row][Column], 4 * sizeof(UINT)) || (Quirk && !is_reactos()), "%s: slice %u, row %u, column %u: %u %u %u %u\n",
                   Name, Slice, Row, Column, Got[0], Got[1], Got[2], Got[3]);
            }
}

static void CheckCounters(const char *Name, UINT Stream, UINT Written, UINT Needed)
{
    ok(Statistics[Stream].NumPrimitivesWritten == Written && Statistics[Stream].PrimitivesStorageNeeded == Needed,
       "%s: stream %u wrote %I64u of %I64u, expected %u of %u\n", Name, Stream, Statistics[Stream].NumPrimitivesWritten,
       Statistics[Stream].PrimitivesStorageNeeded, Written, Needed);
    ok(Overflow[Stream] == (Written != Needed), "%s: stream %u overflow is %d\n", Name, Stream, Overflow[Stream]);
}

/* Compares whole vertices. Those past the limit have to stay zero. */
static void CheckVertices(const char *Name, UINT Slot, const StreamVertices *Stream, UINT First, UINT Count, UINT Limit)
{
    for (UINT Vertex = 0; Vertex < MAX_VERTICES; Vertex++)
        for (UINT Index = 0; Index < Count; Index++)
        {
            const UINT Got = Results[Slot][Vertex * Count + Index];
            const UINT Expected = Vertex < min(Limit, Stream->Count) ? Stream->Values[Vertex][First + Index].u : 0;

            ok(Got == Expected, "%s: slot %u, vertex %u, value %u is %#x, expected %#x\n", Name, Slot, Vertex, Index, Got, Expected);
        }
}

static UINT Declare(D3D11_SO_DECLARATION_ENTRY *Entries, UINT Stream, UINT Slot, UINT Rasterized, UINT *Stride)
{
    UINT Count = 0;

    *Stride = 0;
    for (UINT Index = 0; Index < ARRAYSIZE(StreamElements[Stream]) && StreamElements[Stream][Index].Name; Index++)
    {
        const StreamElement *Element = &StreamElements[Stream][Index];

        Entries[Count++] = { Stream, ElementName(Element, Stream, Rasterized), Element->Index, 0, (BYTE)Element->Count, (BYTE)Slot };
        *Stride += Element->Count * sizeof(UINT);
    }
    return Count;
}

/* Every stream fills a buffer of its own and any one of them can be drawn. */
static void TestAllStreams(UINT Rasterized, BOOL Draw, BOOL Short)
{
    static const UINT Full[SLOTS] = { BUFFER_SIZE, BUFFER_SIZE, BUFFER_SIZE, BUFFER_SIZE };
    UINT Sizes[SLOTS], Strides[SLOTS], Count = 0;
    D3D11_SO_DECLARATION_ENTRY Entries[STREAMS * 4];
    static StreamVertices Model[STREAMS];
    ID3D11GeometryShader *Geometry = NULL;
    char Name[64];
    HRESULT Hr;

    sprintf(Name, "stream %u%s%s", Rasterized, Draw ? "" : ", not drawn", Short ? ", short buffer" : "");
    ModelGeometry(Model);
    memcpy(Sizes, Full, sizeof(Sizes));
    for (UINT Stream = 0; Stream < STREAMS; Stream++)
        Count += Declare(&Entries[Count], Stream, SLOTS - 1 - Stream, Rasterized, &Strides[SLOTS - 1 - Stream]);
    if (Short)
        Sizes[SLOTS - 1 - 2] = Strides[SLOTS - 1 - 2] * 5 + 8;
    Hr = Device->CreateGeometryShaderWithStreamOutput(Shaders[Rasterized].Geometry, Shaders[Rasterized].GeometrySize, Entries, Count, Strides, SLOTS,
                                                      Draw ? Rasterized : D3D11_SO_NO_RASTERIZED_STREAM, NULL, &Geometry);
    ok(Hr == S_OK, "%s: geometry shader: %#lx\n", Name, Hr);
    if (FAILED(Hr))
        return;
    if (Run(Geometry, Draw ? Shaders[Rasterized].Pixel : NULL, Shaders[Rasterized].PixelSize, Sizes))
    {
        for (UINT Stream = 0; Stream < STREAMS; Stream++)
        {
            const UINT Limit = Short && Stream == 2 ? 5 : Model[Stream].Count;

            CheckVertices(Name, SLOTS - 1 - Stream, &Model[Stream], 0, Strides[SLOTS - 1 - Stream] / sizeof(UINT), Limit);
            CheckCounters(Name, Stream, Limit, Model[Stream].Count);
        }
        CheckPixels(Name, Draw ? &Model[Rasterized] : NULL, Rasterized == 3);
    }
    DROP(Geometry);
}

/* A stream can be split over slots, have gaps, or be left out. */
static void TestSplit(void)
{
    static const UINT Sizes[SLOTS] = { BUFFER_SIZE, BUFFER_SIZE, BUFFER_SIZE, 0 };
    static const UINT Strides[SLOTS] = { 4 * 4, 5 * 4, 6 * 4 };
    static const D3D11_SO_DECLARATION_ENTRY Entries[] =
    {
        { 2, "C", 0, 0, 4, 0 },
        { 2, "C", 1, 0, 4, 1 },
        { 2, "SV_ClipDistance", 0, 0, 1, 1 },
        { 3, NULL, 0, 0, 1, 2 },
        { 3, "E", 0, 1, 2, 2 },
        { 3, NULL, 0, 0, 2, 2 },
        { 3, "SV_PrimitiveID", 0, 0, 1, 2 },
    };
    static StreamVertices Model[STREAMS];
    ID3D11GeometryShader *Geometry = NULL;
    HRESULT Hr;

    ModelGeometry(Model);
    Hr = Device->CreateGeometryShaderWithStreamOutput(StreamGeometryA, sizeof(StreamGeometryA), Entries, ARRAYSIZE(Entries), Strides, 3,
                                                      0, NULL, &Geometry);
    ok(Hr == S_OK, "split: geometry shader: %#lx\n", Hr);
    if (FAILED(Hr))
        return;
    if (Run(Geometry, StreamPixelA, sizeof(StreamPixelA), Sizes))
    {
        CheckVertices("split", 0, &Model[2], 0, 4, MAX_VERTICES);
        CheckVertices("split", 1, &Model[2], 4, 5, MAX_VERTICES);
        for (UINT Vertex = 0; Vertex < POINTS; Vertex++)
        {
            const UINT *Got = &Results[2][Vertex * 6];
            const Value *Expected = Model[3].Values[Vertex];

            ok(!Got[0] && Got[1] == Expected[5].u && Got[2] == Expected[6].u && !Got[3] && !Got[4] && Got[5] == Expected[12].u,
               "split: vertex %u: %u %u %u %u %u %u\n", Vertex, Got[0], Got[1], Got[2], Got[3], Got[4], Got[5]);
        }
        CheckCounters("split", 0, Model[0].Count, Model[0].Count);
        CheckCounters("split", 2, Model[2].Count, Model[2].Count);
        CheckCounters("split", 3, Model[3].Count, Model[3].Count);
        CheckPixels("split", &Model[0], FALSE);
    }
    DROP(Geometry);
}

/* Without a declaration the first stream is drawn. */
static void TestNoDeclaration(void)
{
    static const UINT Sizes[SLOTS] = { BUFFER_SIZE };
    static StreamVertices Model[STREAMS];
    ID3D11GeometryShader *Geometry = NULL;
    HRESULT Hr;

    ModelGeometry(Model);
    Hr = Device->CreateGeometryShader(StreamGeometryA, sizeof(StreamGeometryA), NULL, &Geometry);
    ok(Hr == S_OK, "no declaration: geometry shader: %#lx\n", Hr);
    if (FAILED(Hr))
        return;
    if (Run(Geometry, StreamPixelA, sizeof(StreamPixelA), Sizes))
    {
        CheckVertices("no declaration", 0, &Model[0], 0, 4, 0);
        CheckPixels("no declaration", &Model[0], TRUE);
    }
    DROP(Geometry);
}

static void TestInstances(void)
{
    static const UINT Sizes[SLOTS] = { BUFFER_SIZE, BUFFER_SIZE };
    static const D3D11_SO_DECLARATION_ENTRY Entries[] =
    {
        { 0, "SV_Position", 0, 0, 4, 0 },
        { 0, "A", 0, 0, 2, 0 },
        { 1, "D", 0, 0, 4, 1 },
        { 1, "E", 0, 0, 4, 1 },
        { 1, "P", 0, 0, 4, 1 },
        { 1, "SV_PrimitiveID", 0, 0, 1, 1 },
    };
    static const UINT Strides[] = { 6 * 4, 13 * 4 };
    static StreamVertices Model[STREAMS];
    ID3D11GeometryShader *Geometry = NULL;
    HRESULT Hr;

    ModelInstances(Model);
    Hr = Device->CreateGeometryShaderWithStreamOutput(StreamInstances, sizeof(StreamInstances), Entries, ARRAYSIZE(Entries), Strides, 2, 0, NULL, &Geometry);
    ok(Hr == S_OK, "instances: geometry shader: %#lx\n", Hr);
    if (FAILED(Hr))
        return;
    if (Run(Geometry, StreamPixelA, sizeof(StreamPixelA), Sizes))
    {
        CheckVertices("instances", 0, &Model[0], 0, 6, MAX_VERTICES);
        CheckVertices("instances", 1, &Model[1], 0, 13, MAX_VERTICES);
        CheckCounters("instances", 0, Model[0].Count, Model[0].Count);
        CheckCounters("instances", 1, Model[1].Count, Model[1].Count);
        CheckPixels("instances", &Model[0], FALSE);
    }
    DROP(Geometry);
}

/* Two streams of 32 registers each, declared one component at a time and each register backwards. */
static void TestWide(void)
{
    static const UINT Sizes[SLOTS] = { BUFFER_SIZE, BUFFER_SIZE };
    static const UINT Strides[] = { WIDE_VALUES * 4, WIDE_VALUES * 4 };
    static D3D11_SO_DECLARATION_ENTRY Entries[2 * WIDE_VALUES];
    ID3D11GeometryShader *Geometry = NULL;
    HRESULT Hr;

    for (UINT Index = 0; Index < ARRAYSIZE(Entries); Index++)
        Entries[Index] = { Index / WIDE_VALUES, "W", Index % WIDE_VALUES / 4, (BYTE)(3 - Index % 4), 1, (BYTE)(Index / WIDE_VALUES) };
    Hr = Device->CreateGeometryShaderWithStreamOutput(StreamWide, sizeof(StreamWide), Entries, ARRAYSIZE(Entries), Strides, 2,
                                                      D3D11_SO_NO_RASTERIZED_STREAM, NULL, &Geometry);
    ok(Hr == S_OK, "wide: geometry shader: %#lx\n", Hr);
    if (FAILED(Hr))
        return;
    if (Run(Geometry, NULL, 0, Sizes))
    {
        for (UINT Stream = 0; Stream < 2; Stream++)
        {
            for (UINT Index = 0; Index < BUFFER_SIZE / sizeof(UINT); Index++)
            {
                const UINT Expected = Index / WIDE_VALUES * 1000 + Stream * 500 + (Index % WIDE_VALUES ^ 3);

                ok(Results[Stream][Index] == Expected, "wide: stream %u, vertex %u, value %u is %u\n", Stream, Index / WIDE_VALUES, Index % WIDE_VALUES, Results[Stream][Index]);
            }
            CheckCounters("wide", Stream, POINTS, POINTS);
        }
    }
    DROP(Geometry);
}

START_TEST(so_streams)
{
    if (Start())
    {
        for (UINT Stream = 0; Stream < STREAMS; Stream++)
            TestAllStreams(Stream, TRUE, FALSE);
        TestAllStreams(0, FALSE, FALSE);
        TestAllStreams(1, TRUE, TRUE);
        TestSplit();
        TestNoDeclaration();
        TestInstances();
        TestWide();
    }
    DROP(TargetView);
    DROP(TargetCopy);
    DROP(Target);
    DROP(Context);
    DROP(Device);
}
