#!/usr/bin/env python3
# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
# PURPOSE:     AcquireTearingSurface must not re-arm SetEventOnCompletion for unchanged pending fence values
# COPYRIGHT:   Copyright 2026 EARZU CHAN <contact@earzuchan.me>
import argparse
import pathlib
import re
import subprocess
import sys
import tempfile

parser = argparse.ArgumentParser()
parser.add_argument('--root', required=True)
parser.add_argument('--cc', required=True)
args = parser.parse_args()

source = (pathlib.Path(args.root) / 'dll/directx/wine/d3d12/native12_swapchain.cpp').read_text()


def extract(sig_pattern):
    m = re.search(r'(?ms)^(?:bool|HRESULT)\s+' + sig_pattern + r'\(.*?^\}\n', source)
    return m.group(0) + '\n' if m else ''


try_take = extract(r'Native12SwapChain::TryTakeTearingSurface')
acquire = extract(r'Native12SwapChain::AcquireTearingSurface')
if not acquire:
    print('FAIL AcquireTearingSurface not found')
    sys.exit(1)

has_armed = 'tearing_armed' in source
armed_field = '    UINT64 tearing_armed[NATIVE12_SWAPCHAIN_TEARING] = {};\n' if has_armed else ''
try_take_decl = '    bool TryTakeTearingSurface(UINT slot, UINT *surface);\n' if try_take else ''

fixture = r'''
#include <stdio.h>
#include <stdint.h>
#include <string.h>

typedef uint32_t UINT;
typedef uint64_t UINT64;
typedef uint32_t DWORD;
typedef int32_t HRESULT;
typedef void *HANDLE;

#define S_OK ((HRESULT)0)
#define E_FAIL ((HRESULT)0x80004005L)
#define DXGI_ERROR_INVALID_CALL ((HRESULT)0x887A0001L)
#define SUCCEEDED(hr) ((HRESULT)(hr) >= 0)
#define FALSE 0
#define TRUE 1
#define WAIT_OBJECT_0 ((DWORD)0)
#define WAIT_TIMEOUT ((DWORD)258)

#define NATIVE12_SWAPCHAIN_BUFFERS 4
#define NATIVE12_SWAPCHAIN_TEARING 3
#define NATIVE12_SWAPCHAIN_SURFACES (NATIVE12_SWAPCHAIN_BUFFERS + NATIVE12_SWAPCHAIN_TEARING)
#define NATIVE12_SWAPCHAIN_WAIT 2000

struct ID3D12Fence
{
    UINT64 completed = 0;
    UINT set_event_calls = 0;
    UINT64 last_armed_value = 0;
    HRESULT set_event_hr = S_OK;

    UINT64 GetCompletedValue() { return completed; }
    HRESULT SetEventOnCompletion(UINT64 value, HANDLE event)
    {
        (void)event;
        ++set_event_calls;
        last_armed_value = value;
        return set_event_hr;
    }
};

struct FakeQueue
{
    UINT wait_calls = 0;
    ID3D12Fence *last_fence = NULL;
    UINT64 last_value = 0;

    HRESULT Wait(ID3D12Fence *fence, UINT64 value)
    {
        ++wait_calls;
        last_fence = fence;
        last_value = value;
        return S_OK;
    }
};

static DWORD g_tick = 100;
static int g_event_token = 1;
static int g_reset_calls = 0;
static DWORD (*g_wait_hook)(HANDLE, DWORD) = NULL;
static void (*g_reset_hook)(HANDLE) = NULL;

static DWORD GetTickCount(void) { return g_tick; }
static HANDLE CreateEventW(void *sa, int manual, int initial, const void *name)
{
    (void)sa; (void)manual; (void)initial; (void)name;
    return &g_event_token;
}
static int ResetEvent(HANDLE h)
{
    ++g_reset_calls;
    if (g_reset_hook) g_reset_hook(h);
    return 1;
}
static DWORD WaitForSingleObject(HANDLE h, DWORD ms)
{
    (void)ms;
    return g_wait_hook ? g_wait_hook(h, ms) : WAIT_TIMEOUT;
}

class Native12SwapChain
{
public:
    int *buffers[NATIVE12_SWAPCHAIN_SURFACES] = {};
    ID3D12Fence *release_fences[NATIVE12_SWAPCHAIN_SURFACES] = {};
    UINT64 release_values[NATIVE12_SWAPCHAIN_SURFACES] = {};
    HANDLE tearing_release = NULL;
''' + armed_field + r'''    UINT tearing_next = 0;
    FakeQueue queue_obj;
    FakeQueue *queue = &queue_obj;

''' + try_take_decl + r'''    HRESULT AcquireTearingSurface(UINT *surface);
};

''' + try_take + acquire + r'''
static int Failures = 0;
#define CHECK(cond, msg) do { if (!(cond)) { printf("FAIL %s\n", msg); ++Failures; } } while (0)

static ID3D12Fence g_fences[NATIVE12_SWAPCHAIN_TEARING];
static int g_buf_tokens[NATIVE12_SWAPCHAIN_TEARING];
static int g_wait_step = 0;

static void SetupBusyChain(Native12SwapChain &sc)
{
    g_tick = 100;
    g_reset_calls = 0;
    g_wait_hook = NULL;
    g_reset_hook = NULL;
    g_wait_step = 0;
    for (UINT i = 0; i < NATIVE12_SWAPCHAIN_TEARING; ++i)
    {
        g_fences[i] = ID3D12Fence();
        sc.buffers[NATIVE12_SWAPCHAIN_BUFFERS + i] = &g_buf_tokens[i];
        sc.release_fences[NATIVE12_SWAPCHAIN_BUFFERS + i] = &g_fences[i];
        sc.release_values[NATIVE12_SWAPCHAIN_BUFFERS + i] = 10 + i;
    }
}

static DWORD WaitHookCall1(HANDLE h, DWORD ms)
{
    (void)h; (void)ms;
    g_fences[0].completed = 10;
    return WAIT_OBJECT_0;
}

static DWORD WaitHookSpuriousThenComplete1(HANDLE h, DWORD ms)
{
    (void)h; (void)ms;
    ++g_wait_step;
    if (g_wait_step == 2)
        g_fences[1].completed = 11;
    return WAIT_OBJECT_0;
}

static void ResetHookComplete2(HANDLE h)
{
    (void)h;
    g_fences[2].completed = 12;
}

int main(void)
{
    /* 1. Unchanged pending tearing slots are not re-armed across AcquireTearingSurface calls or wake loops. */
    {
        Native12SwapChain sc;
        UINT surface = 0;
        SetupBusyChain(sc);
        g_wait_hook = WaitHookCall1;
        CHECK(sc.AcquireTearingSurface(&surface) == S_OK, "first acquire succeeds");
        CHECK(surface == NATIVE12_SWAPCHAIN_BUFFERS + 0, "first acquire returns slot 0");
        CHECK(g_fences[0].set_event_calls == 1 && g_fences[1].set_event_calls == 1 && g_fences[2].set_event_calls == 1,
              "first busy acquire arms each pending tearing fence once");

        /* Re-present slot 0 with a new fence value; slots 1 and 2 remain pending at 11 and 12. */
        sc.release_values[NATIVE12_SWAPCHAIN_BUFFERS + 0] = 13;
        g_wait_hook = WaitHookSpuriousThenComplete1;
        CHECK(sc.AcquireTearingSurface(&surface) == S_OK, "second acquire succeeds");
        CHECK(surface == NATIVE12_SWAPCHAIN_BUFFERS + 1, "second acquire returns completed slot 1");
        CHECK(g_fences[0].set_event_calls == 2, "slot 0 armed once for its new target value");
        CHECK(g_fences[1].set_event_calls == 1, "slot 1 not re-armed across calls or loop iterations");
        CHECK(g_fences[2].set_event_calls == 1, "slot 2 not re-armed across calls or loop iterations");
    }

    /* 2. A completion arriving between the initial scan and ResetEvent is caught without waiting. */
    {
        Native12SwapChain sc;
        UINT surface = 0;
        SetupBusyChain(sc);
        g_reset_hook = ResetHookComplete2;
        CHECK(sc.AcquireTearingSurface(&surface) == S_OK, "post-reset completion check returns S_OK");
        CHECK(surface == NATIVE12_SWAPCHAIN_BUFFERS + 2, "post-reset completion check picks slot 2");
        CHECK(sc.queue_obj.wait_calls == 0, "post-reset completion avoids queue->Wait timeout fallback");
    }

    /* 3. Timeout falls back to queue->Wait on the next surface in rotation. */
    {
        Native12SwapChain sc;
        UINT surface = 0;
        SetupBusyChain(sc);
        CHECK(sc.AcquireTearingSurface(&surface) == S_OK, "timeout fallback returns queue->Wait status");
        CHECK(surface == NATIVE12_SWAPCHAIN_BUFFERS + 0, "timeout fallback selects tearing_next");
        CHECK(sc.queue_obj.wait_calls == 1, "timeout fallback waits on the GPU queue");
        CHECK(sc.tearing_next == 1, "timeout fallback advances tearing_next");
    }

    if (Failures == 0)
        puts("d3d12 tearing wait: PASS");
    return Failures != 0;
}
'''

with tempfile.TemporaryDirectory() as tmp:
    d = pathlib.Path(tmp)
    cpp = d / 'tearing_wait.cpp'
    exe = d / 'tearing_wait'
    cpp.write_text(fixture)
    build = subprocess.run([args.cc, '-x', 'c++', '-std=c++14', '-fsanitize=address,undefined',
                            '-Wall', '-Wextra', str(cpp), '-o', str(exe)],
                           capture_output=True, text=True)
    if build.returncode != 0:
        print(build.stdout + build.stderr)
        print('FAIL fixture build failed')
        sys.exit(1)
    run = subprocess.run([str(exe)], capture_output=True, text=True)
    sys.stdout.write(run.stdout)
    sys.stderr.write(run.stderr)
    sys.exit(run.returncode)
