# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Pin fullscreen entry failure cleanup in native DXGI
# COPYRIGHT:   Copyright 2026 LiberNT contributors

import argparse
from pathlib import Path
import re
import subprocess
import tempfile

parser = argparse.ArgumentParser()
parser.add_argument('--root', type=Path, required=True)
parser.add_argument('--cc', required=True)
args = parser.parse_args()
directory = args.root / 'dll/directx/wine'
common = r"""
#include <stdio.h>
typedef int BOOL, HRESULT, HWND;
typedef struct { int left, top, right, bottom; } RECT;
enum { TRUE=1, FALSE=0, S_OK=0, SW_SHOW=5 };
#define FAILED(x) ((x)<0)
#define MoveWindow(...) ((void)0)
#define ShowWindow(...) ((void)0)
#define CHECK(x) do { if (!(x)) { printf("FAIL line %d %s at failure %d\n",__LINE__,#x,failure); ++errors; } } while (0)
static int failure, errors, switched, restored;
"""
native = r"""
enum { DXGI_SWAP_CHAIN_FLAG_ALLOW_MODE_SWITCH=1 };
struct DXGI_OUTPUT_DESC { RECT DesktopCoordinates; };
struct DXGI_MODE_DESC { int Width,Height,RefreshRate,Format; };
struct IDXGIOutput {
    HRESULT GetDesc(DXGI_OUTPUT_DESC *d) { *d={}; return failure==2 ? -2 : 0; }
};
struct Chain {
    struct { int Flags,Width,Height,Format; } desc;
    struct { BOOL Windowed; int RefreshRate; } fullscreen_desc;
    bool fullscreen_mode,fullscreen_focused;
    HWND window;
    RECT windowed_rect;
    HRESULT ChangeMode(IDXGIOutput *,DXGI_MODE_DESC) {
        if (failure==1) return -1;
        fullscreen_mode=true;
        ++switched;
        return 0;
    }
    void RestoreMode() { if (fullscreen_mode) ++restored; fullscreen_mode=false; }
    HRESULT SetupFullscreenWindow(int,int,int,int) { return failure==3 ? -3 : 0; }
    HWND GetForegroundWindow() { return window; }
    void RestoreWindow(RECT *) {}
    void EnterExclusive(IDXGIOutput *) {}
    void LeaveExclusive() {}
"""
native_cases = r"""
};
int main() {
    IDXGIOutput output;
    for (int allow=0;allow<=1;++allow) for (failure=0;failure<=3;++failure) {
        if (!allow && failure==1) continue;
        Chain c={};
        switched=restored=0;
        c.desc.Flags=allow;
        c.fullscreen_desc.Windowed=1;
        CHECK(c.ApplyFullscreen(TRUE,&output)==-failure);
        CHECK(c.fullscreen_desc.Windowed==!!failure);
        CHECK(restored==(failure && switched) && c.fullscreen_mode==(!failure && allow));
        if (!failure) {
            CHECK(c.ApplyFullscreen(FALSE,nullptr)==0 && !c.fullscreen_mode && restored==allow);
        }
    }
    return errors!=0;
}
"""
tests = []
worker = r"""
#include <stdlib.h>
#include <stdbool.h>
#include <stdint.h>
typedef int HANDLE, LONG, DWORD, UINT;
enum { SWP_FRAMECHANGED=1, SWP_NOACTIVATE=2, SWP_NOZORDER=4, SWP_SHOWWINDOW=8,
       SWP_NOMOVE=16, SWP_NOSIZE=32, HWND_TOPMOST=1, GWL_STYLE=1, GWL_EXSTYLE=2,
       E_OUTOFMEMORY=-1, DXGI_ERROR_NOT_CURRENTLY_AVAILABLE=-2 };
#define GetWindowThreadProcessId(w,p) 1
#define GetCurrentThreadId() (failure==0 ? 1 : 2)
#define GetWindowLongW(w,f) (f)
#define IsWindow(w) 1
#define SetThreadDescription(...)
#define SetTimer(...)
#define KillTimer(...)
#define TRACE(...)
#define ERR(...)
#define WARN(...)
#define GetLastError() 8
#define HRESULT_FROM_WIN32(x) (-(x))
static int live, applied, closed;
static void *allocate(size_t n) { ++live; return calloc(1,n); }
static void dispose(void *p) { --live; free(p); }
#define CreateThread(a,b,callback,s,d,e) (failure==2 ? 0 : (callback(s),1))
#define CloseHandle(h) (++closed)
"""
native_worker = r"""
#define NativeFullscreenStyle(x) (x)
#define NativeFullscreenExStyle(x) (x)
struct NativeWindowState {
    HWND window,after;
    int style,exstyle,x,y,width,height,flags;
    bool set_style,foreground;
    static void *operator new(size_t n) noexcept { return allocate(n); }
    static void operator delete(void *p) { dispose(p); }
};
static void NativeApplyWindowState(NativeWindowState *s) { ++applied; delete s; }
struct NativeSwapChain {
    HWND window;
    LONG windowed_style,windowed_exstyle;
    bool fullscreen_layout;
    HRESULT SetupFullscreenWindow(int,int,int,int);
};
"""
native_worker_cases = r"""
int main() {
    for (failure=0;failure<3;++failure) {
        NativeSwapChain s={};
        live=closed=applied=0;
        HRESULT hr=s.SetupFullscreenWindow(0,0,640,480);
        CHECK(FAILED(hr)==(failure==2));
        CHECK(!live && applied==(failure!=2) && closed==(failure==1));
        CHECK(s.fullscreen_layout==(failure!=2));
    }
    return errors!=0;
}
"""
def extract(text, signature):
    return re.search(r'(?ms)^' + signature + r'[^;{]*\{.*?^};?', text)[0] + '\n'


for path in ('d3d11/native.cpp', 'd3d12/native12_swapchain.cpp'):
    src = (directory / path).read_text()
    body = re.search(r'(?ms)^( *)HRESULT (?:NativeSwapChain::)?ApplyFullscreen\([^;{}]*?\)\s*\{.*?^\1}', src)[0]
    tests.append((path, 'c++', native + body.replace('NativeSwapChain::', '') + native_cases))
    prefix = 'Native12' if 'd3d12' in path else 'Native'
    tests.append((path + ' worker', 'c++', worker + native_worker.replace('Native', prefix)
                  + extract(src, 'static (?:void|HRESULT) ' + prefix + r'SetWindowState\(')
                  + extract(src, 'HRESULT ' + prefix + r'SwapChain::SetupFullscreenWindow\(')
                  + native_worker_cases.replace('Native', prefix)))
failed = False
with tempfile.TemporaryDirectory() as tmp:
    binary = Path(tmp) / 'fullscreen'
    for name, lang, source in tests:
        flags = ['-fno-exceptions'] if lang == 'c++' else []
        subprocess.run([args.cc, *flags, '-x', lang, '-', '-o', binary],
                       input=common + source, text=True, check=True)
        if subprocess.run([binary]).returncode:
            print(name, 'fullscreen cleanup failed')
            failed = True
raise SystemExit(failed)
