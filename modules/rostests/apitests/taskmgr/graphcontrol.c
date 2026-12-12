/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for the graph control of Task Manager
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>

#define WIN32_NO_STATUS
#include <windef.h>
#include <winbase.h>
#include <wingdi.h>
#include <winuser.h>

#include "graphctl.h"

#define GRAPH_WIDTH 240
#define GRAPH_HEIGHT 120
#define PLOT_COLOR RGB(0, 255, 0)
#define KERNEL_PLOT_COLOR RGB(255, 0, 0)
#define CPU_COUNT 2
#define SAMPLE_COUNT 12

TM_GRAPH_CONTROL PerformancePageCpuUsageHistoryGraph;
TM_GRAPH_CONTROL PerformancePageMemUsageHistoryGraph;
HWND hPerformancePageCpuUsageHistoryGraph;
HWND hPerformancePageMemUsageHistoryGraph;

static HWND
CreateGraphWindow(VOID)
{
    return CreateWindowExW(0, L"STATIC", NULL, WS_POPUP, 0, 0, GRAPH_WIDTH, GRAPH_HEIGHT, NULL, NULL,
                           GetModuleHandleW(NULL), NULL);
}

static VOID
InitFormat(PTM_FORMAT Format)
{
    Format->clrBack = RGB(0, 0, 0);
    Format->clrGrid = RGB(0, 128, 64);
    Format->clrPlot0 = PLOT_COLOR;
    Format->clrPlot1 = KERNEL_PLOT_COLOR;
    Format->GridCellWidth = 12;
    Format->GridCellHeight = 12;
    Format->DrawSecondaryPlot = TRUE;
}

static BOOL
HoldsNothing(const TM_GRAPH_CONTROL *Graph)
{
    return !Graph->CpuBuffer && !Graph->PointBuffer && !Graph->hdcGraph && !Graph->hbmGraph && !Graph->hPenGrid &&
           !Graph->hPen0 && !Graph->hPen1 && !Graph->hBrushBack;
}

static VOID
TestDispose(VOID)
{
    TM_GRAPH_CONTROL Graph;
    TM_FORMAT Format;
    HWND Window, Parent;

    InitFormat(&Format);
    Window = CreateGraphWindow();
    Parent = CreateGraphWindow();
    ok(Window != NULL && Parent != NULL, "CreateWindowExW failed with %lu\n", GetLastError());
    if (!Window || !Parent)
        return;

    ZeroMemory(&Graph, sizeof(Graph));
    ok(GraphCtrl_Create(&Graph, Window, Parent, &Format), "the graph is not created\n");
    ok(Graph.PointBuffer != NULL && Graph.hdcGraph != NULL, "the created graph holds no plot\n");
    GraphCtrl_Dispose(&Graph);
    ok(HoldsNothing(&Graph), "a disposed graph keeps what it released\n");
    if (HoldsNothing(&Graph))
        GraphCtrl_Dispose(&Graph);

    DestroyWindow(Parent);
    ZeroMemory(&Graph, sizeof(Graph));
    ok(!GraphCtrl_Create(&Graph, Window, Parent, &Format), "a graph is created without the window it draws for\n");
    ok(HoldsNothing(&Graph), "a graph that is not created keeps what it released\n");
    if (HoldsNothing(&Graph))
        GraphCtrl_Dispose(&Graph);

    DestroyWindow(Window);
}

static INT
PlotRow(const TM_GRAPH_CONTROL *Graph, BYTE Value)
{
    return Graph->BitmapHeight - 2 - (Value * (Graph->BitmapHeight - 3)) / 100;
}

static INT
CountInRow(const TM_GRAPH_CONTROL *Graph, INT Cpu, BYTE Value, COLORREF Color)
{
    INT Left = Graph->BitmapWidth - GRAPH_WIDTH + Cpu * (GRAPH_WIDTH / CPU_COUNT);
    INT y = PlotRow(Graph, Value);
    INT x, Count = 0;

    for (x = Left; x < Left + GRAPH_WIDTH / CPU_COUNT; x++)
    {
        if (GetPixel(Graph->hdcGraph, x, y) == Color)
            Count++;
    }

    return Count;
}

static INT
CountInGraph(const TM_GRAPH_CONTROL *Graph, COLORREF Color)
{
    INT x, y, Count = 0;

    for (x = Graph->BitmapWidth - GRAPH_WIDTH; x < Graph->BitmapWidth; x++)
    {
        for (y = 0; y < Graph->BitmapHeight; y++)
        {
            if (GetPixel(Graph->hdcGraph, x, y) == Color)
                Count++;
        }
    }

    return Count;
}

static VOID
AddSamples(PTM_GRAPH_CONTROL Graph, const BYTE *Usage, const BYTE *Kernel, BOOL PerCpu)
{
    UINT i;

    for (i = 0; i < SAMPLE_COUNT; i++)
        GraphCtrl_AddPointsPerCpu(Graph, 70, 30, Usage, Kernel, CPU_COUNT, PerCpu);
}

static VOID
TestKernelTimesPerCpu(VOID)
{
    static const BYTE Usage[CPU_COUNT] = { 80, 60 };
    static const BYTE Kernel[CPU_COUNT] = { 20, 40 };
    static const BYTE LaterKernel[CPU_COUNT] = { 50, 10 };
    TM_GRAPH_CONTROL Graph;
    TM_FORMAT Format;
    HWND Window;
    INT Cpu;

    InitFormat(&Format);
    Window = CreateGraphWindow();
    ok(Window != NULL, "CreateWindowExW failed with %lu\n", GetLastError());
    if (!Window)
        return;

    ZeroMemory(&Graph, sizeof(Graph));
    if (!GraphCtrl_Create(&Graph, Window, Window, &Format))
    {
        skip("the graph is not created\n");
        DestroyWindow(Window);
        return;
    }
    ok(Graph.BitmapHeight == GRAPH_HEIGHT, "the graph is %d pixels high\n", Graph.BitmapHeight);

    AddSamples(&Graph, Usage, Kernel, TRUE);
    for (Cpu = 0; Cpu < CPU_COUNT; Cpu++)
    {
        ok(CountInRow(&Graph, Cpu, Usage[Cpu], PLOT_COLOR) != 0, "CPU %d: the usage is not drawn\n", Cpu);
        ok(CountInRow(&Graph, Cpu, Kernel[Cpu], KERNEL_PLOT_COLOR) != 0, "CPU %d: the kernel time is not drawn\n", Cpu);
        ok(CountInRow(&Graph, Cpu, Kernel[!Cpu], KERNEL_PLOT_COLOR) == 0,
           "CPU %d: the kernel time of the other CPU is drawn\n", Cpu);
    }

    Graph.DrawSecondaryPlot = FALSE;
    GraphCtrl_RedrawBitmap(&Graph, Graph.BitmapHeight);
    ok(CountInGraph(&Graph, KERNEL_PLOT_COLOR) == 0, "kernel times hidden: they are drawn\n");
    AddSamples(&Graph, Usage, LaterKernel, TRUE);
    ok(CountInGraph(&Graph, KERNEL_PLOT_COLOR) == 0, "kernel times hidden: the new ones are drawn\n");
    for (Cpu = 0; Cpu < CPU_COUNT; Cpu++)
        ok(CountInRow(&Graph, Cpu, Usage[Cpu], PLOT_COLOR) != 0, "kernel times hidden, CPU %d: the usage is not drawn\n", Cpu);

    Graph.DrawSecondaryPlot = TRUE;
    GraphCtrl_RedrawBitmap(&Graph, Graph.BitmapHeight);
    for (Cpu = 0; Cpu < CPU_COUNT; Cpu++)
    {
        ok(CountInRow(&Graph, Cpu, LaterKernel[Cpu], KERNEL_PLOT_COLOR) != 0,
           "kernel times shown again, CPU %d: the ones recorded while hidden are not drawn\n", Cpu);
        ok(CountInRow(&Graph, Cpu, Kernel[Cpu], KERNEL_PLOT_COLOR) != 0,
           "kernel times shown again, CPU %d: the earlier ones are not drawn\n", Cpu);
    }

    AddSamples(&Graph, Usage, Kernel, FALSE);
    ok(CountInGraph(&Graph, KERNEL_PLOT_COLOR) != 0, "one graph for all CPUs: the kernel time is not drawn\n");
    ok(CountInGraph(&Graph, GetSysColor(COLOR_3DFACE)) == 0, "one graph for all CPUs: the graphs are still separated\n");

    GraphCtrl_Dispose(&Graph);
    DestroyWindow(Window);
}

START_TEST(graphcontrol)
{
    TestDispose();
    TestKernelTimesPerCpu();
}
