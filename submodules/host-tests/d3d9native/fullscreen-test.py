#!/usr/bin/env python3
# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Single-head Direct3D fullscreen creation and display transitions
# COPYRIGHT:   Copyright 2026 LiberNT
import argparse
import pathlib
import subprocess
import tempfile

parser = argparse.ArgumentParser()
parser.add_argument('--root', required=True, type=pathlib.Path)
parser.add_argument('--cc', required=True)
args = parser.parse_args()
root = args.root / 'dll/directx/reactx/d3d9'


def method(file, name):
    source = (root / file).read_text()
    start = source.index(name + '(')
    return source[start:source.index('\n}', start) + 2]


fixture = r'''
#include <cstdio>
#include <cstring>
#include <new>
#define _In_
#define TRUE true
#define FALSE false
#define _In_opt_
#define _Inout_
#define _COM_Outptr_
#define FAILED(x) ((x)<0)
#define D9_TRACE_ONCE(...)
using UINT = unsigned;
using DWORD = unsigned;
using HWND = void*;
using BOOL = int;
#define HWND_TOPMOST ((HWND)-1)
using D9Surface = void;
using HRESULT = int;
using BOOLEAN = bool;
using D3DDEVTYPE = int;
struct D3DDISPLAYMODEEX {};
struct D3DPRESENT_PARAMETERS {
    bool Windowed;
    UINT BackBufferWidth, BackBufferHeight, BackBufferFormat, FullScreen_RefreshRateInHz;
    HWND hDeviceWindow;
};
constexpr int D3DDEVTYPE_NULLREF=4, D3DCREATE_ADAPTERGROUP_DEVICE=1,
    D3DCREATE_DISABLE_DRIVER_MANAGEMENT_EX=2, D3DCREATE_DISABLE_DRIVER_MANAGEMENT=4,
    D3DCREATE_NOWINDOWCHANGES=8, D3DERR_INVALIDCALL=-1, D3DERR_NOTAVAILABLE=-2, D3DERR_DEVICELOST=-6, D3DERR_DEVICENOTRESET=-7, D3D_OK=0,
    E_OUTOFMEMORY=-3, S_OK=0, D3DFMT_R5G6B5=23, D3DFMT_X1R5G5B5=24, D3DFMT_A1R5G5B5=25;
struct DEVMODEA {
    UINT dmSize, dmFields, dmPelsWidth, dmPelsHeight, dmBitsPerPel, dmDisplayFrequency;
    struct {int x,y;} dmPosition;
};
constexpr int DM_PELSWIDTH=1, DM_PELSHEIGHT=2, DM_BITSPERPEL=4, DM_DISPLAYFREQUENCY=8,
    CDS_FULLSCREEN=4, CDS_TEST=2, DISP_CHANGE_SUCCESSFUL=0, ENUM_CURRENT_SETTINGS=-1,
    SWP_NOMOVE=8, SWP_SHOWWINDOW=1, SWP_NOACTIVATE=2, SWP_NOZORDER=4;
static int changes, restores, moves, failure, only32, unlisted;
using INT = int;
struct D3DDISPLAYMODE { UINT Width=1920, Height=1080, RefreshRate=60; };
struct Display {
    int Ordinal=0;
    Display* Owner() { return this; }
    Display* AdapterInfo() { return this; }
    void GetAdapterDisplayMode(int,D3DDISPLAYMODE*) {}
};
struct CursorState {
    int x=0, y=0;
    bool windowed=true;
    void Start(Display*, int a, int b, bool w) { x=a; y=b; windowed=w; }
};
void StartCursor(Display *Device, CursorState &Cursor, const D3DPRESENT_PARAMETERS &Parameters) {
CURSOR_START
}
static DEVMODEA last;
using CHAR = char;
constexpr int CCHDEVICENAME=32;
#define ARRAYSIZE(x) (sizeof(x)/sizeof(*(x)))
void lstrcpynA(char *to, const char *from, size_t size) { snprintf(to, size, "%s", from); }
static HWND target = (void*)1;
#define max(a,b) ((a)>(b)?(a):(b))
static UINT shownwidth=800, shownheight=600, coverwidth, coverheight;
static int covered, uncovered;
static const char name[] = "secondary";
bool EnumDisplaySettingsA(const char *n, int index, DEVMODEA *mode) {
    if (strcmp(n, name) || index != ENUM_CURRENT_SETTINGS) return false;
    mode->dmPosition.x=-800;
    mode->dmPelsWidth=shownwidth;
    mode->dmPelsHeight=shownheight;
    return true;
}
int ChangeDisplaySettingsExA(const char *n, DEVMODEA *mode, HWND, DWORD flags, void*) {
    if (mode && flags == (CDS_TEST|CDS_FULLSCREEN)) return only32 && mode->dmBitsPerPel != 32 ? -2 : failure;
    if (strcmp(n, name) || flags != (mode ? CDS_FULLSCREEN : 0)) return -1;
    if (mode && !failure && (shownwidth != mode->dmPelsWidth || shownheight != mode->dmPelsHeight)) {
        if (coverwidth >= max(shownwidth,mode->dmPelsWidth) && coverheight >= max(shownheight,mode->dmPelsHeight)) ++covered; else ++uncovered;
        shownwidth=mode->dmPelsWidth;
        shownheight=mode->dmPelsHeight;
    }
    if (mode && only32 && mode->dmBitsPerPel != 32) return -2;
    if (mode && unlisted && (mode->dmFields & DM_DISPLAYFREQUENCY)) return -2;
    if (mode) { ++changes; last=*mode; } else ++restores;
    return failure;
}
bool IsWindow(HWND w) { return w != nullptr; }
static bool visible, topmost;
struct RECT { int left, top, right, bottom; };
static RECT bounds;
BOOL GetWindowRect(HWND w,RECT* rect) { *rect=bounds; return w==target; }
static HWND foreground;
HWND GetForegroundWindow() { return foreground; }
BOOL SetForegroundWindow(HWND w) { foreground=w; return TRUE; }
BOOL IsWindowVisible(HWND) { return visible; }
bool SetWindowPos(HWND w, HWND after, int x, int y, int width, int height, UINT flags) {
    if (w != target && w != (void*)2) return false;
    if (!(flags & SWP_NOZORDER)) topmost=after==HWND_TOPMOST;
    if (flags & SWP_SHOWWINDOW) visible=true;
    if (flags & SWP_NOMOVE) return true;
    if (x!=-800 || y || width<800 || height<600) return false;
    bounds={x,y,x+width,y+height};
    coverwidth=width;
    coverheight=height;
    if (width==800 && height==600) ++moves;
    return true;
}
#define SUCCEEDED(x) ((x)>=0)
#define D9Trace(...)
constexpr int D3DERR_DEVICEREMOVED=-5, D9DrawVertexInput=1, D9DrawTransformedInput=2;
struct D9Adapter {const char* DeviceName=name; int Functions=0, DriverAdapter=0, Ordinal=0; bool MappingImplied=false;};
D9Adapter* D9CopyAdapter(D9Adapter*) { return nullptr; }
void D9RereadDriverCaps(...) {}
void D9FreeDriverAnswers(...) {}
int D9QueryDisplayUniqueness() { return changes+restores; }
struct D9ManagedResource { D9ManagedResource* NextManaged; void Evict() {} };
struct Buffers {
    bool held=false;
    bool IsHeld() { return held; }
    bool BuffersHeld() { return held; }
    void Abandon() {}
    void ReleaseBuffers() {}
    UINT rate=0;
    int Reset(D3DPRESENT_PARAMETERS*) { rate=0; return 0; }
    void KeepRate(UINT Rate) { rate=Rate; }
};
struct Validator {
    int ValidateReset(...) { return 0; }
    int GetAdapterDisplayMode(int,D3DDISPLAYMODE*) { return 0; }
};
struct D9Enum;
#define CALLBACK
using LONG=int;
using VOID=void;
using LRESULT=long;
using UINT_PTR=unsigned long;
using DWORD_PTR=unsigned long;
using WPARAM=unsigned long;
using LPARAM=long;
constexpr UINT WM_NCDESTROY=130, WM_ACTIVATEAPP=28, SWP_NOSIZE=16, SW_MINIMIZE=6, SW_SHOWNOACTIVATE=4, SWP_FRAMECHANGED=32,
    WM_STYLECHANGING=0x7c, WM_STYLECHANGED=0x7d, WM_WINDOWPOSCHANGING=0x46, WM_WINDOWPOSCHANGED=0x47, WM_NCCALCSIZE=0x83,
    WM_SIZE=5, WM_MOVE=3;
constexpr int GWL_STYLE=-16, GWL_EXSTYLE=-20;
constexpr LONG WS_POPUP=(LONG)0x80000000, WS_OVERLAPPEDWINDOW=0xcf0000, WS_EX_OVERLAPPEDWINDOW=0x300;
static LONG style=0x04cf0000, exstyle=0x310;
static int quiet, loud;
LONG GetWindowLongW(HWND,int index) { return index==GWL_STYLE ? style : exstyle; }
LONG SetWindowLongW(HWND w,int index,LONG value) {
    if (w==target && !quiet && !(value&(index==GWL_STYLE ? WS_OVERLAPPEDWINDOW : WS_EX_OVERLAPPEDWINDOW))) ++loud;
    LONG &slot=index==GWL_STYLE ? style : exstyle;
    LONG old=slot;
    slot=value;
    return old;
}
bool IsWindowUnicode(HWND) { return true; }
LRESULT DefWindowProcW(HWND,UINT,WPARAM,LPARAM) { return 7; }
LRESULT DefWindowProcA(HWND,UINT,WPARAM,LPARAM) { return 8; }
#define UNREFERENCED_PARAMETER(x) ((void)(x))
struct D9WindowFrame {
    HWND Window=nullptr;
    LONG Style=0, ExStyle=0;
    VOID Remove(HWND Target);
    VOID Restore() const;
};
struct D9FocusWatch;
static int minimized;
static DWORD thread=1;
static UINT_PTR subclass;
static DWORD_PTR data;
using Proc=LRESULT(*)(HWND,UINT,WPARAM,LPARAM,UINT_PTR,DWORD_PTR);
static Proc callback;
DWORD GetCurrentThreadId() { return thread; }
static HWND stranger=(void*)9;
DWORD GetCurrentProcessId() { return 1; }
DWORD GetWindowThreadProcessId(HWND w,DWORD *process) { if (process && w) *process=w==stranger ? 2 : 1; return 1; }
static UINT posted;
UINT RegisterWindowMessageW(const wchar_t*) { return 0xc123; }
bool PostMessageW(HWND w,UINT message,WPARAM,LPARAM) { if (w!=target || posted) return false; posted=message; return true; }
static HWND device=(void*)2;
static bool iconic;
bool IsIconic(HWND w) { return w==device && iconic; }
void ShowWindow(HWND w,UINT how) { if(w==target && how==SW_MINIMIZE) ++minimized; if(w==device) iconic=how==SW_MINIMIZE; }
LONG InterlockedExchangeAdd(LONG *p,LONG n) {
    LONG old=*p;
    *p+=n;
    if (*p<0) __builtin_trap();
    return old;
}
LONG InterlockedExchange(LONG *p,LONG n) { LONG v=*p; *p=n; return v; }
LONG InterlockedCompareExchange(LONG *p,LONG n,LONG v) {
    LONG old=*p;
    if (old==v) *p=n;
    return old;
}
bool SetWindowSubclass(HWND w,Proc proc,UINT_PTR id,DWORD_PTR value) {
    if (!id) { ++quiet; return w==target; }
    if (callback || w!=target) return false;
    callback=proc; subclass=id; data=value;
    return true;
}
bool RemoveWindowSubclass(HWND w,Proc proc,UINT_PTR id) {
    if (!id) { --quiet; return true; }
    if (w!=target || proc!=callback || id!=subclass) return false;
    callback=nullptr; subclass=data=0;
    return true;
}
LRESULT DefSubclassProc(HWND,UINT,WPARAM,LPARAM) { return 42; }
LRESULT notify(UINT msg,WPARAM active) { return callback(target,msg,active,0,subclass,data); }
struct D9Device {
    D9Adapter *Adapter;
    HWND FocusWindow;
    DWORD BehaviorFlags;
    bool Fullscreen=false, ChangingMode=false, IsEx=false, Lost=false, NotReset=false, NeedsReset=false;
    struct {bool WorksUntilReset=false;} D9State;
    int DefaultResources=0, ExtraChainCount=0, AdapterFunctions=0, DriverAdapter=0, DeviceType=0;
    int ApiFvf=0, LastFvf=0, DrawDirty=0, DisplayUniqueness=0, TargetsDirty=0, DepthDirty=0, ViewportPending=0;
    Validator validator, *Enum=&validator;
    Buffers buffers, *ImplicitChain=&buffers, *AutoDepthStencil=nullptr;
    void *RenderTargets[1]={}, *DepthStencil=nullptr;
    D9ManagedResource *ManagedResources=nullptr;
    HRESULT ResetCommon(D3DPRESENT_PARAMETERS*,const D3DDISPLAYMODEEX*);
    int QueryDeviceState(HWND) { return 0; }
    int CreateAutoDepthStencil(...) { return 0; }
    int CreateStagingBuffers() { return 0; }
    void DropReleasedChains() {} void DrainBatch() {} void ForgetDriverDeclarations() {}
    bool streams=false, textures=false, targets=false, InScene=false;
    void EndScene() { InScene=false; }
    void UnbindStreams() { if (streams) { --DefaultResources; streams=false; } }
    void UnbindTextures() { if (textures) { --DefaultResources; textures=false; } }
    void UnpinTargets() { if (targets) { --DefaultResources; targets=false; } }
    void PauseBatch() {} void ReleaseFvfDeclarations() {}
    void ReleaseVertexShaders() {} void ReleasePixelShaders() {} void DestroyStagingBuffers() {}
    void ReleaseVidPnOwnership() {} void BindRenderTargets() {} void SendResetViewport() {}
    void ClearConstants() {} void StartShaderSwitch() {} void SetDefaultState(...) {}
    void SendInitialState() {} void SendInitialKernel() {} void StartPixelConverter() {}
    void StartVertexConverter() {}
    D9Device(D9Enum*, D9Adapter *a, int, HWND w, DWORD f, bool, bool)
        : Adapter(a), FocusWindow(w), BehaviorFlags(f) {}
    void Release() { delete this; }
    D9FocusWatch *FocusWatch=nullptr;
    D9WindowFrame Frame;
    void WatchFocus(HWND);
    void WatchFocus(HWND,const DEVMODEA&);
    void StopWatchingFocus();
    HRESULT FocusStatus() const;
    ~D9Device() { StopWatchingFocus(); }
    HRESULT SetDisplayMode(const D3DPRESENT_PARAMETERS*);
    HRESULT Initialize(D3DPRESENT_PARAMETERS *p) { return SetDisplayMode(p); }
};
using IDirect3DDevice9Ex=D9Device;
struct D9Enum {
    bool IsEx=false;
    D9Adapter Adapters[1];
    int ValidateCreation(...) { return 0; }
    int ValidateWindows(...) { return 0; }
    int HeadCount(...) { return 2; }
    bool UpgradesSwapEffect(...) { return false; }
    HRESULT CreateDeviceCommon(UINT,int,HWND,DWORD,D3DPRESENT_PARAMETERS*,const D3DDISPLAYMODEEX*,D9Device**);
};
#define CHECK(x) if (!(x)) {printf("FAIL %s\n", #x); return 1;}
'''
main = r'''
int main() {
    D9Enum e;
    D9Device *d=nullptr;
    D3DPRESENT_PARAMETERS p={false,800,600,22,0,nullptr};
    Display display;
    CursorState cursor;
    StartCursor(&display,cursor,p);
    CHECK(cursor.x==400 && cursor.y==300 && !cursor.windowed);
    CHECK(e.CreateDeviceCommon(0,1,target,0,&p,nullptr,&d)==0 && d);
    CHECK(foreground==target);
    CHECK(changes==1 && moves==1 && visible && topmost && last.dmFields==7 && last.dmBitsPerPel==32);
    CHECK(last.dmPelsWidth==800 && last.dmPelsHeight==600 && last.dmSize==sizeof(last));
    CHECK(style==0x04000000 && exstyle==0x10 && !loud && !quiet);
    d->buffers.held=true;
    CHECK(d->ResetCommon(&p,nullptr)==D3DERR_INVALIDCALL && changes==1 && d->NotReset && d->NeedsReset);
    d->D9State.WorksUntilReset=true;
    CHECK(d->ResetCommon(&p,nullptr)==D3DERR_INVALIDCALL && !d->NotReset && d->NeedsReset);
    d->D9State.WorksUntilReset=false;
    d->buffers.held=false;
    d->ChangingMode=true;
    CHECK(d->ResetCommon(&p,nullptr)==D3DERR_INVALIDCALL && changes==1);
    d->ChangingMode=false;
    p.FullScreen_RefreshRateInHz=75;
    p.BackBufferFormat=D3DFMT_R5G6B5;
    d->BehaviorFlags=D3DCREATE_NOWINDOWCHANGES;
    CHECK(d->ResetCommon(&p,nullptr)==0 && moves==1 && last.dmBitsPerPel==32 && !d->buffers.rate && !d->NotReset);
    CHECK(callback && notify(WM_ACTIVATEAPP,0)==42);
    CHECK(d->FocusStatus()==D3DERR_DEVICELOST && minimized==0);
    CHECK(restores==1 && notify(WM_ACTIVATEAPP,0)==42 && restores==1);
    CHECK(d->ResetCommon(&p,nullptr)==D3DERR_DEVICELOST && !d->NotReset);
    CHECK(notify(WM_ACTIVATEAPP,1)==42 && d->FocusStatus()==D3DERR_DEVICENOTRESET && changes==2);
    CHECK(last.dmFields==15 && last.dmDisplayFrequency==75);
    unlisted=1;
    CHECK(d->ResetCommon(&p,nullptr)==0 && changes==3 && !(last.dmFields & DM_DISPLAYFREQUENCY) && !last.dmDisplayFrequency);
    p.FullScreen_RefreshRateInHz=0;
    CHECK(d->ResetCommon(&p,nullptr)==0 && changes==4 && d->buffers.rate==60);
    p.FullScreen_RefreshRateInHz=75;
    unlisted=0;
    changes=2;
    failure=-1;
    CHECK(d->ResetCommon(&p,nullptr)==D3DERR_INVALIDCALL && d->Fullscreen && d->NotReset && !d->Lost);
    p.Windowed=true;
    CHECK(d->ResetCommon(&p,nullptr)<0 && d->Fullscreen);
    failure=0;
    CHECK(d->ResetCommon(&p,nullptr)==0 && !d->Fullscreen && restores==3 && !d->Lost && d->DisplayUniqueness==7);
    CHECK(style==0x04cf0000 && exstyle==0x310);
    CHECK(!callback && d->FocusStatus()==D3D_OK);
    CHECK(d->ResetCommon(&p,nullptr)==0 && restores==3);
    p.Windowed=false;
    d->DefaultResources=4;
    d->streams=d->textures=d->targets=true;
    CHECK(d->ResetCommon(&p,nullptr)==D3DERR_INVALIDCALL && d->DefaultResources==1);
    --d->DefaultResources;
    d->InScene=true;
    CHECK(d->ResetCommon(&p,nullptr)==0 && !d->InScene && !d->NotReset);
    p.BackBufferWidth=0;
    CHECK(d->ResetCommon(&p,nullptr)<0 && changes==5);
    d->BehaviorFlags=0;
    p.BackBufferWidth=800;
    CHECK(d->ResetCommon(&p,nullptr)==0 && moves==2 && visible && topmost);
    CHECK(style==0x04000000 && exstyle==0x10);
    style=0x04cf0000;
    CHECK(d->ResetCommon(&p,nullptr)==0 && style==0x04000000);
    CHECK(callback && notify(WM_ACTIVATEAPP,0)==42 && minimized==1);
    CHECK(style==0x04cf0000);
    CHECK(notify(WM_ACTIVATEAPP,1)==42 && d->FocusStatus()==D3DERR_DEVICENOTRESET);
    CHECK(d->ResetCommon(&p,nullptr)==0 && d->FocusStatus()==D3D_OK);
    d->IsEx=true;
    visible=topmost=false;
    bounds={0,0,400,300};
    foreground=stranger;
    CHECK(d->SetDisplayMode(&p)==0 && !visible && !topmost && bounds.left==-800 && bounds.right==0);
    CHECK(notify(WM_ACTIVATEAPP,0)==42 && minimized==1 && !topmost);
    CHECK(d->SetDisplayMode(&p)==0 && visible && topmost);
    topmost=false; bounds={0,0,400,300};
    CHECK(d->SetDisplayMode(&p)==0 && visible && topmost);
    CHECK(notify(WM_ACTIVATEAPP,0)==42 && minimized==2);
    CHECK(notify(WM_ACTIVATEAPP,0)==42 && d->FocusStatus()==D3D_OK);
    CHECK(notify(WM_NCDESTROY,0)==42 && !callback);
    d->StopWatchingFocus();
    d->IsEx=false;
    visible=topmost=false;
    foreground=device;
    CHECK(d->SetDisplayMode(&p)==0 && !visible && !topmost && foreground==target);
    foreground=stranger;
    CHECK(d->SetDisplayMode(&p)==0 && visible && topmost);
    CHECK(notify(WM_SIZE,0)==42 && !posted);
    bounds={0,0,400,300};
    CHECK(notify(WM_SIZE,0)==42 && posted && bounds.right==400);
    CHECK(notify(posted,0)==0 && bounds.left==-800 && bounds.right==0);
    posted=0;
    bounds={0,0,400,300};
    CHECK(notify(WM_SIZE,0)==42 && !posted);
    d->IsEx=true;
    p.hDeviceWindow=device;
    style=0x04cf0000;
    CHECK(d->SetDisplayMode(&p)==0 && style==0x04000000);
    CHECK(notify(WM_ACTIVATEAPP,0)==42 && iconic && style==0x04cf0000);
    CHECK(notify(WM_ACTIVATEAPP,1)==42 && !iconic && style==0x04000000 && topmost);
    style=0x05000000 | WS_POPUP;
    CHECK(d->SetDisplayMode(nullptr)==0 && style==(0x05000000 | WS_POPUP));
    p.hDeviceWindow=nullptr;
    only32=1;
    p.BackBufferFormat=D3DFMT_R5G6B5;
    CHECK(d->SetDisplayMode(&p)==0 && last.dmBitsPerPel==32 && last.dmPelsWidth==800);
    restores=changes=0;
    CHECK(notify(WM_ACTIVATEAPP,0)==42 && restores==1 && changes==0);
    CHECK(notify(WM_ACTIVATEAPP,1)==42 && restores==1 && changes==1 && last.dmPelsWidth==800);
    p.hDeviceWindow=nullptr;
    d->BehaviorFlags=0;
    shownwidth=1920; shownheight=1080; coverwidth=coverheight=0;
    CHECK(d->SetDisplayMode(&p)==0 && covered==1 && !uncovered && coverwidth==800 && coverheight==600);
    shownwidth=640; shownheight=1200; coverwidth=coverheight=0;
    CHECK(d->SetDisplayMode(&p)==0 && covered==2 && !uncovered && coverwidth==800 && coverheight==600);
    shownwidth=1920;
    d->BehaviorFlags=D3DCREATE_NOWINDOWCHANGES;
    coverwidth=coverheight=0;
    CHECK(d->SetDisplayMode(&p)==0 && uncovered==1 && !coverwidth);
    CHECK(d->SetDisplayMode(nullptr)==0);
    style=0x04cf0000;
    shownwidth=1920; shownheight=1080;
    d->BehaviorFlags=0;
    failure=-1;
    CHECK(d->SetDisplayMode(&p)==D3DERR_INVALIDCALL && style==0x04cf0000 && !d->Fullscreen);
    failure=0;
    CHECK(d->SetDisplayMode(&p)==0);
    thread=2;
    d->Release();
    thread=1;
    CHECK(callback && notify(WM_ACTIVATEAPP,1)==42 && !callback);
    puts("PASS fullscreen");
}
'''
reset = method('swapchain.cpp', 'D9SwapChain::Reset')
cursor = reset[reset.index('Cursor.Start('):].split('return S_OK;', 1)[0]
fixture = fixture.replace('CURSOR_START', cursor)
device = (root / 'device.cpp').read_text()
frame = 'static constexpr LONG D9FrameStyles'
transition = device[device.index(frame if frame in device else 'struct D9FocusWatch'):device.index('HRESULT\nD9Device::SetDisplayMode(')]
transition += 'HRESULT ' + method('device.cpp', 'D9Device::SetDisplayMode')
transition += '\nHRESULT ' + method('device.cpp', 'D9Device::ResetCommon')
with tempfile.TemporaryDirectory() as tmp:
    binary = pathlib.Path(tmp) / 'test'
    source = fixture + transition + '\nHRESULT ' + method('enum.cpp', 'D9Enum::CreateDeviceCommon') + main
    subprocess.run([args.cc, '-std=c++17', '-x', 'c++', '-', '-lstdc++', '-o', binary],
                   input=source, text=True, check=True)
    raise SystemExit(subprocess.call([binary]))
