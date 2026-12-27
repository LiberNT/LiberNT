/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     GPU node samples and the Task Manager engine graphs they drive
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "app.h"

static LONGLONG Clock;

static BOOL WINAPI SampleClock(LARGE_INTEGER *Value)
{
    Value->QuadPart = Clock;
    return TRUE;
}

#define QueryPerformanceCounter SampleClock
#include "gpu.cpp"
#undef QueryPerformanceCounter
#include "page_performance.cpp"
#include <apitest.h>
#undef S

SysSnapshot Data::g;

void App_SmpDiagGraphPaint(void)
{
}

static const DXGK_ENGINE_TYPE Types[] =
{
    DXGK_ENGINE_TYPE_3D, DXGK_ENGINE_TYPE_OTHER, DXGK_ENGINE_TYPE_VIDEO_DECODE,
    DXGK_ENGINE_TYPE_VIDEO_PROCESSING, DXGK_ENGINE_TYPE_COPY,
    DXGK_ENGINE_TYPE_COPY, DXGK_ENGINE_TYPE_VIDEO_PROCESSING
};
static LONGLONG Busy[ARRAYSIZE(Types)];
static int FailedNode = -1;
static BOOL MetadataUnavailable;

static NTSTATUS APIENTRY Metadata(const D3DKMT_QUERYADAPTERINFO *Query)
{
    D3DKMT_NODEMETADATA *Data = (D3DKMT_NODEMETADATA *)Query->pPrivateDriverData;

    if (MetadataUnavailable)
        return STATUS_NOT_SUPPORTED;
    if (Query->Type != KMTQAITYPE_NODEMETADATA || Query->PrivateDriverDataSize != sizeof(*Data) ||
        Data->NodeOrdinalAndAdapterIndex >= ARRAYSIZE(Types))
        return STATUS_INVALID_PARAMETER;
    Data->NodeData.EngineType = Types[Data->NodeOrdinalAndAdapterIndex];
    return STATUS_SUCCESS;
}

static NTSTATUS APIENTRY Statistics(const D3DKMT_QUERYSTATISTICS *Query)
{
    ULONG Node = Query->QueryNode.NodeId;

    if (Query->Type != D3DKMT_QUERYSTATISTICS_NODE || Node >= ARRAYSIZE(Busy) || (int)Node == FailedNode)
        return STATUS_INVALID_PARAMETER;
    const_cast<D3DKMT_QUERYSTATISTICS *>(Query)->QueryResult.NodeInformation.GlobalInformation.RunningTime.QuadPart = Busy[Node];
    return STATUS_SUCCESS;
}

static void Sample(GpuSnapshot &Gpu, int Count)
{
    Clock += 10000000;
    CollectEngines(&Gpu, 1, Count);
}

static void CheckNodes(GpuSnapshot &Gpu)
{
    Sample(Gpu, ARRAYSIZE(Types));
    ok(!Gpu.hasUtilization, "First sample reported utilization\n");
    Busy[5] += 6000000;
    Busy[6] += 9000000;
    Sample(Gpu, ARRAYSIZE(Types));
    ok(Gpu.utilPct == 90, "Busiest engine %.2f%%\n", Gpu.utilPct);
    ok(Gpu.engines[4].history.Last() == 0 && Gpu.engines[3].history.Last() == 0, "Idle nodes gained work\n");
    ok(Gpu.engines[5].history.Last() == 60 && Gpu.engines[6].history.Last() == 90, "Lost the busy nodes' history\n");
    ok_int(Gpu.graphEngines[1], 5);
    ok_int(Gpu.graphEngines[3], 6);
    Sample(Gpu, ARRAYSIZE(Types));
    ok_int(Gpu.graphEngines[1], 5);
    ok_int(Gpu.graphEngines[3], 6);
    ok(Gpu.utilPct == 0 && Gpu.hasUtilization, "Idle sample not reported\n");

    FailedNode = 5;
    Busy[3] += 1000000;
    Sample(Gpu, ARRAYSIZE(Types));
    ok_int(Gpu.graphEngines[1], 4);
    ok_int(Gpu.graphEngines[3], 3);
    ok(!Gpu.engines[5].hasUtilization, "Failed query reported a value\n");
    FailedNode = -1;
    Busy[5] += 5000000;
    Sample(Gpu, ARRAYSIZE(Types));
    ok(!Gpu.engines[5].hasUtilization, "Counted across a failed query\n");
    Busy[4] += 1000000;
    Busy[5] += 2000000;
    Busy[6] = 0;
    Sample(Gpu, ARRAYSIZE(Types));
    ok(!Gpu.engines[6].hasUtilization, "Counted across a reset\n");
    ok_int(Gpu.graphEngines[1], 5);
    ok_int(Gpu.graphEngines[3], 3);
    ok(Gpu.utilPct == 20, "Copy nodes were added together, got %.2f%%\n", Gpu.utilPct);

    MetadataUnavailable = TRUE;
    Busy[5] += 1000000;
    Busy[3] += 2000000;
    Sample(Gpu, ARRAYSIZE(Types));
    ok_int(Gpu.engines[5].engineType, DXGK_ENGINE_TYPE_COPY);
    ok_int(Gpu.engines[3].engineType, DXGK_ENGINE_TYPE_VIDEO_PROCESSING);
    ok_int(Gpu.graphEngines[1], 5);
    ok_int(Gpu.graphEngines[3], 3);
    Sample(Gpu, 3);
    Sample(Gpu, ARRAYSIZE(Types));
    ok_int(Gpu.engines[5].history.count, 1);
    ok_int(Gpu.engines[3].history.count, 1);
    ok(!Gpu.engines[5].hasUtilization && !Gpu.engines[3].hasUtilization, "Reused a removed node's counter\n");
    ok_int(Gpu.engines[5].engineType, DXGK_ENGINE_TYPE_OTHER);
    MetadataUnavailable = FALSE;
    Sample(Gpu, ARRAYSIZE(Types));
    ok_int(Gpu.engines[5].engineType, DXGK_ENGINE_TYPE_COPY);
    ok_int(Gpu.engines[3].engineType, DXGK_ENGINE_TYPE_VIDEO_PROCESSING);

    Busy[5] += 3000000;
    Busy[6] += 4000000;
    Clock += 10000000;
    CollectAdapter(&Gpu, 1);
    ok_int(Gpu.engineCount, ARRAYSIZE(Types));
    ok(Gpu.engines[5].utilPct == 30 && Gpu.engines[6].utilPct == 40, "Lost working nodes on adapter query failure\n");
    Sample(Gpu, 0);
    ok_int(Gpu.engineCount, 0);
    ok_int(Gpu.engines[5].history.count, 0);
    ok_int(Gpu.engines[6].history.count, 0);
}

static void CheckGpuValues(GpuSnapshot &Gpu)
{
    PerformancePage Page;
    WCHAR Value[64];

    Data::g.gpuCount = 1;
    Page.TileValue(2, Value, ARRAYSIZE(Value));
    ok_wstr(Value, L"Not available");
    Gpu.hasUtilization = TRUE;
    Page.TileValue(2, Value, ARRAYSIZE(Value));
    ok_wstr(Value, L"0%");
    Gpu.hasTemperature = TRUE;
    Gpu.temperatureC = 42;
    Gpu.utilPct = 0.001;
    Page.TileValue(2, Value, ARRAYSIZE(Value));
    ok_wstr(Value, L"<0.1% (42 \u00B0C)");
    Gpu.hasTemperature = FALSE;
    Gpu.utilPct = 0.1;
    Page.TileValue(2, Value, ARRAYSIZE(Value));
    ok_wstr(Value, L"0.1%");
    Gpu.utilPct = 3.4;
    Page.TileValue(2, Value, ARRAYSIZE(Value));
    ok_wstr(Value, L"3.4%");
    Gpu.utilPct = 100;
    Page.TileValue(2, Value, ARRAYSIZE(Value));
    ok_wstr(Value, L"100%");
}

static BOOL PixelsChanged(const DWORD *Idle, const DWORD *Pixels, int Width, const RECT &Area)
{
    for (int Y = Area.top; Y < Area.bottom; Y++)
    {
        for (int X = Area.left; X < Area.right; X++)
        {
            int Offset = Y * Width + X;
            if ((Idle[Offset] ^ Pixels[Offset]) & 0x00ffffff)
                return TRUE;
        }
    }
    return FALSE;
}

static void CheckSmallSamples(GpuSnapshot &Gpu, int Dpi)
{
    const int Width = 610, Height = 210;
    static DWORD Idle[Width * Height];
    BITMAPINFO Info = {};
    Gdiplus::GdiplusStartupInput Input;
    ULONG_PTR Token;
    PerformancePage Page;
    RECT Area = { 0, 0, Width, Height };
    HDC Dc;
    HBITMAP Bitmap;
    HGDIOBJ Old;
    void *Pixels;

    g_app.dpi = Dpi;
    const int Gap = S(10), LabelHeight = S(16);
    const int CellWidth = (Width - Gap) / 2, CellHeight = (Height - Gap) / 2;
    if (Gdiplus::GdiplusStartup(&Token, &Input, NULL) != Gdiplus::Ok)
    {
        ok(0, "GDI+ startup failed\n");
        return;
    }
    Info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    Info.bmiHeader.biWidth = Width;
    Info.bmiHeader.biHeight = -Height;
    Info.bmiHeader.biPlanes = 1;
    Info.bmiHeader.biBitCount = 32;
    Dc = CreateCompatibleDC(NULL);
    Bitmap = CreateDIBSection(Dc, &Info, DIB_RGB_COLORS, &Pixels, NULL, 0);
    Old = Dc && Bitmap ? SelectObject(Dc, Bitmap) : NULL;
    ok(Old != NULL, "Cannot create graph surface\n");
    if (Old)
    {
        g_t.fSmall = (HFONT)GetStockObject(DEFAULT_GUI_FONT);
        g_t.graph[GR_GPU] = RGB(90, 20, 180);
        ZeroMemory(&Gpu, sizeof(Gpu));
        for (int Pass = 0; Pass < 3; Pass++)
        {
            for (int i = 0; i < HIST_N; i++)
            {
                if (Pass == 1 || (Pass == 2 && i == HIST_N - 1))
                {
                    Busy[4] += 100;
                    Busy[3] += 150;
                }
                Sample(Gpu, 5);
            }
            PatBlt(Dc, 0, 0, Width, Height, WHITENESS);
            Page.PaintGpuEngines(Dc, Area, &Gpu);
            GdiFlush();
            if (!Pass)
            {
                CopyMemory(Idle, Pixels, sizeof(Idle));
                continue;
            }
            for (int Row = 0; Row < 2; Row++)
            {
                const GpuEngineSnapshot &Engine = Gpu.engines[Gpu.graphEngines[1 + 2 * Row]];
                int Top = Row * (CellHeight + Gap);
                RECT Label = { CellWidth + Gap, Top, Width, Top + LabelHeight };
                RECT Graph = { Label.left, Label.bottom, Width, Top + CellHeight };
                ok(Engine.utilPct > 0 && Engine.utilPct < 0.01, "%ls sample %.5f%%\n", Engine.name, Engine.utilPct);
                ok(PixelsChanged(Idle, (DWORD *)Pixels, Width, Label), "%ls labeled as zero at %d dpi, pass %d\n", Engine.name, Dpi, Pass);
                ok(PixelsChanged(Idle, (DWORD *)Pixels, Width, Graph), "%ls drawn as idle at %d dpi, pass %d\n", Engine.name, Dpi, Pass);
            }
        }
        SelectObject(Dc, Old);
    }
    if (Bitmap)
        DeleteObject(Bitmap);
    if (Dc)
        DeleteDC(Dc);
    Gdiplus::GdiplusShutdown(Token);
}

struct FAKE_ADAPTER
{
    BOOL Render, Display, Software;
};

static const FAKE_ADAPTER *Adapters;
static ULONG AdapterCount, OpenAdapters;

static NTSTATUS APIENTRY EnumFakeAdapters(D3DKMT_ENUMADAPTERS2 *Result)
{
    if (Result->NumAdapters < AdapterCount)
        return STATUS_BUFFER_TOO_SMALL;
    for (ULONG i = 0; i < AdapterCount; i++)
    {
        Result->pAdapters[i].hAdapter = i + 1;
        Result->pAdapters[i].AdapterLuid.LowPart = 100 + i;
    }
    Result->NumAdapters = AdapterCount;
    OpenAdapters += AdapterCount;
    return STATUS_SUCCESS;
}

static NTSTATUS APIENTRY CloseFakeAdapter(const D3DKMT_CLOSEADAPTER *Close)
{
    ok(Close->hAdapter && Close->hAdapter <= AdapterCount, "Closed adapter %u\n", Close->hAdapter);
    OpenAdapters--;
    return STATUS_SUCCESS;
}

static NTSTATUS APIENTRY FakeAdapterType(const D3DKMT_QUERYADAPTERINFO *Query)
{
    D3DKMT_ADAPTERTYPE *Type = (D3DKMT_ADAPTERTYPE *)Query->pPrivateDriverData;
    const FAKE_ADAPTER *Adapter;

    if (Query->Type != KMTQAITYPE_ADAPTERTYPE || Query->PrivateDriverDataSize != sizeof(*Type) ||
        !Query->hAdapter || Query->hAdapter > AdapterCount)
        return STATUS_INVALID_PARAMETER;
    Adapter = &Adapters[Query->hAdapter - 1];
    Type->Value = 0;
    Type->RenderSupported = Adapter->Render;
    Type->DisplaySupported = Adapter->Display;
    Type->SoftwareDevice = Adapter->Software;
    return STATUS_SUCCESS;
}

static void CheckList(const char *Name, const FAKE_ADAPTER *List, ULONG Count, int Expected, ULONG FirstLuid)
{
    Adapters = List;
    AdapterCount = Count;
    OpenAdapters = 0;
    Data::GpuTick();
    ok(Data::g.gpuCount == Expected, "%s: %d GPUs, expected %d\n", Name, Data::g.gpuCount, Expected);
    if (Expected && Data::g.gpuCount)
        ok(Data::g.gpus[0].luid.LowPart == FirstLuid, "%s: GPU 0 is adapter %lu, expected %lu\n",
           Name, Data::g.gpus[0].luid.LowPart, FirstLuid);
    ok(!OpenAdapters, "%s: %lu adapters left open\n", Name, OpenAdapters);
}

static void CheckListedAdapters(void)
{
    static const FAKE_ADAPTER Basic[] = { { FALSE, TRUE, FALSE }, { TRUE, FALSE, TRUE } };
    static const FAKE_ADAPTER BasicAndGpu[] = { { FALSE, TRUE, FALSE }, { TRUE, FALSE, TRUE }, { TRUE, TRUE, FALSE } };
    static const FAKE_ADAPTER RenderOnly[] = { { TRUE, FALSE, TRUE }, { TRUE, FALSE, FALSE } };

    pEnumAdapters2 = EnumFakeAdapters;
    pCloseAdapter = CloseFakeAdapter;
    pQueryAdapterInfo = FakeAdapterType;
    s_available = TRUE;
    CheckList("BasicDisplay and BasicRender", Basic, ARRAYSIZE(Basic), 0, 0);
    CheckList("BasicDisplay, BasicRender and a GPU", BasicAndGpu, ARRAYSIZE(BasicAndGpu), 1, 102);
    CheckList("BasicRender and a GPU without outputs", RenderOnly, ARRAYSIZE(RenderOnly), 1, 101);
}

START_TEST(gpu_graph)
{
    pQueryAdapterInfo = Metadata;
    pQueryStatistics = Statistics;
    s_qpcFrequency = 10000000;
    ZeroMemory(&Data::g.gpus[0], sizeof(Data::g.gpus[0]));
    ZeroMemory(Busy, sizeof(Busy));
    Clock = 0;
    CheckNodes(Data::g.gpus[0]);
    CheckGpuValues(Data::g.gpus[0]);
    CheckSmallSamples(Data::g.gpus[0], 96);
    CheckSmallSamples(Data::g.gpus[0], 192);
    CheckListedAdapters();
}
