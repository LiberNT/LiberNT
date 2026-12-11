/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Tests that the compositor attaches only once it has a Direct3D device
 * COPYRIGHT:   Copyright 2026 Terrace Hung <terrace@terrace.zone>
 */
#define COBJMACROS
#include <apitest.h>
#include <windows.h>
#include <d3d11.h>
#include <dwmapi.h>
#include "../../../../base/system/dwm/gpuattach.h"

#define MAX_STEPS 16

typedef struct _ATTACH_SCRIPT
{
    /* Per attempt: whether it starts, how many checks it stays running, whether it yields a device. */
    BOOL Starts[MAX_STEPS];
    ULONG RunningChecks[MAX_STEPS];
    BOOL Succeeds[MAX_STEPS];
    ULONG Attempt;
    ULONG Running;
    ULONG ReadyCalls;
    ULONG FailedReports[MAX_STEPS];
    ULONG FailedCount;
    DWORD Waits[MAX_STEPS];
    ULONG WaitCount;
    /* The wait with this number (1-based) asks to stop; 0 never stops. */
    ULONG StopAtWait;
} ATTACH_SCRIPT;

static ATTACH_SCRIPT g_Script;

static BOOL
ScriptPrepare(void)
{
    ULONG Attempt = g_Script.Attempt++;

    if (Attempt >= MAX_STEPS || !g_Script.Starts[Attempt])
        return FALSE;
    g_Script.Running = g_Script.RunningChecks[Attempt];
    return TRUE;
}

static BOOL
ScriptPreparing(void)
{
    if (g_Script.Running == 0)
        return FALSE;
    --g_Script.Running;
    return TRUE;
}

static BOOL
ScriptReady(void)
{
    ULONG Attempt = g_Script.Attempt - 1;

    ++g_Script.ReadyCalls;
    return Attempt < MAX_STEPS && g_Script.Succeeds[Attempt];
}

static BOOL
ScriptWait(void *Context, DWORD Milliseconds)
{
    ok(Context == &g_Script, "Wait got context %p\n", Context);
    if (g_Script.WaitCount < MAX_STEPS)
        g_Script.Waits[g_Script.WaitCount] = Milliseconds;
    ++g_Script.WaitCount;
    return g_Script.StopAtWait == 0 || g_Script.WaitCount != g_Script.StopAtWait;
}

static void
ScriptFailed(void *Context, ULONG Failures)
{
    ok(Context == &g_Script, "Failed got context %p\n", Context);
    if (g_Script.FailedCount < MAX_STEPS)
        g_Script.FailedReports[g_Script.FailedCount] = Failures;
    ++g_Script.FailedCount;
}

static const DWM_GPU_ATTACH_OPS g_Ops =
{
    ScriptPrepare, ScriptPreparing, ScriptReady, ScriptWait, ScriptFailed, &g_Script
};

static void
ResetScript(void)
{
    ZeroMemory(&g_Script, sizeof(g_Script));
}

static void
TestReadyAtOnce(void)
{
    ResetScript();
    g_Script.Starts[0] = TRUE;
    g_Script.Succeeds[0] = TRUE;
    ok_int(DwmGpuWaitForDevice(&g_Ops), TRUE);
    ok_int(g_Script.Attempt, 1);
    ok_int(g_Script.WaitCount, 0);
    ok_int(g_Script.FailedCount, 0);
}

static void
TestWaitsForRunningAttempt(void)
{
    ResetScript();
    g_Script.Starts[0] = TRUE;
    g_Script.RunningChecks[0] = 2;
    g_Script.Succeeds[0] = TRUE;
    ok_int(DwmGpuWaitForDevice(&g_Ops), TRUE);
    ok_int(g_Script.Attempt, 1);
    ok_int(g_Script.ReadyCalls, 1);
    ok_int(g_Script.WaitCount, 2);
    ok_int(g_Script.Waits[0], INFINITE);
    ok_int(g_Script.Waits[1], INFINITE);
    ok_int(g_Script.FailedCount, 0);
}

/* No device: the compositor keeps retrying, at the paced delays, and never reports a device. */
static void
TestRetriesWithoutDevice(void)
{
    ULONG Index;

    ResetScript();
    for (Index = 0; Index < MAX_STEPS; ++Index)
        g_Script.Starts[Index] = TRUE;
    g_Script.StopAtWait = 9;
    ok_int(DwmGpuWaitForDevice(&g_Ops), FALSE);
    ok_int(g_Script.Attempt, 9);
    ok_int(g_Script.ReadyCalls, 9);
    ok_int(g_Script.WaitCount, 9);
    ok_int(g_Script.Waits[0], 200);
    ok_int(g_Script.Waits[1], 400);
    ok_int(g_Script.Waits[5], 6400);
    ok_int(g_Script.Waits[6], 12800);
    ok_int(g_Script.Waits[8], 12800);
    ok_int(g_Script.FailedCount, 9);
    ok_int(g_Script.FailedReports[0], 1);
    ok_int(g_Script.FailedReports[8], 9);
}

static void
TestDeviceAfterFailures(void)
{
    ResetScript();
    g_Script.Starts[0] = FALSE;
    g_Script.Starts[1] = TRUE;
    g_Script.Starts[2] = TRUE;
    g_Script.RunningChecks[2] = 1;
    g_Script.Succeeds[2] = TRUE;
    ok_int(DwmGpuWaitForDevice(&g_Ops), TRUE);
    ok_int(g_Script.Attempt, 3);
    /* An attempt that could not start has nothing to collect. */
    ok_int(g_Script.ReadyCalls, 2);
    ok_int(g_Script.WaitCount, 3);
    ok_int(g_Script.Waits[0], 200);
    ok_int(g_Script.Waits[1], 400);
    ok_int(g_Script.Waits[2], INFINITE);
    ok_int(g_Script.FailedCount, 2);
}

static void
TestStopWhilePreparing(void)
{
    ResetScript();
    g_Script.Starts[0] = TRUE;
    g_Script.RunningChecks[0] = 5;
    g_Script.Succeeds[0] = TRUE;
    g_Script.StopAtWait = 1;
    ok_int(DwmGpuWaitForDevice(&g_Ops), FALSE);
    ok_int(g_Script.ReadyCalls, 0);
    ok_int(g_Script.WaitCount, 1);
    ok_int(g_Script.FailedCount, 0);
}

static BOOL
CanCreateD3d11Device(void)
{
    static const D3D_DRIVER_TYPE Types[] = {D3D_DRIVER_TYPE_HARDWARE, D3D_DRIVER_TYPE_WARP};
    ULONG Index;

    for (Index = 0; Index < ARRAYSIZE(Types); ++Index)
    {
        ID3D11Device *Device = NULL;
        HRESULT hr = D3D11CreateDevice(NULL, Types[Index], NULL, D3D11_CREATE_DEVICE_BGRA_SUPPORT, NULL, 0,
                                       D3D11_SDK_VERSION, &Device, NULL, NULL);

        if (SUCCEEDED(hr) && Device != NULL)
        {
            ID3D11Device_Release(Device);
            return TRUE;
        }
        trace("D3D11CreateDevice(type %d) failed: 0x%08lx\n", Types[Index], hr);
    }
    return FALSE;
}

/* With no Direct3D device the compositor cannot put a window on screen, so it must not take the desktop over. */
static void
TestNoCompositionWithoutDevice(void)
{
    BOOL Enabled = TRUE;
    HRESULT hr;

    if (CanCreateD3d11Device())
    {
        skip("A Direct3D 11 device can be created; the compositor has one\n");
        return;
    }
    hr = DwmIsCompositionEnabled(&Enabled);
    ok(hr == S_OK, "DwmIsCompositionEnabled returned 0x%08lx\n", hr);
    ok(!Enabled, "Composition is on although no Direct3D device can be created; no window reaches the screen\n");
}

START_TEST(gpu_attach)
{
    TestReadyAtOnce();
    TestWaitsForRunningAttempt();
    TestRetriesWithoutDevice();
    TestDeviceAfterFailures();
    TestStopWhilePreparing();
    TestNoCompositionWithoutDevice();
}
