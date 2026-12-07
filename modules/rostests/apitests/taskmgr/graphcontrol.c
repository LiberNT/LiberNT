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

START_TEST(graphcontrol)
{
    TestDispose();
}
