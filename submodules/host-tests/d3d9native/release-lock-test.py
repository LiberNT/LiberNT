#!/usr/bin/env python3
# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Lock and destroy objects of a multithreaded device under the device lock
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


def body(file, name):
    text = (root / file).read_text()
    start = text.index('{', text.index(name + '('))
    return text[start:text.index('\n}', start) + 2]


kinds = {
    'Buffer': ('buffer.cpp', 'D9Buffer<Interface, Description>::Release'),
    'Texture': ('texture.cpp', 'D9TextureCore::ReleaseTexture'),
    'Surface': ('surface.cpp', 'D9Surface::Release'),
    'Shader': ('shader.cpp', 'D9Shader<Interface>::Release'),
    'Declaration': ('declaration.cpp', 'D9Declaration::Release'),
    'Query': ('query.cpp', 'D9Query::Release'),
    'StateBlock': ('block.cpp', 'D9StateBlock::Release'),
}
LOCKS = r'''
using HRESULT = int;
using UINT = unsigned;
using INT = int;
using DWORD = unsigned;
using BYTE = unsigned char;
using VOID = void;
#define S_OK 0
#define FAILED(hr) ((hr) < 0)
#define D3DERR_INVALIDCALL -1
#define D3DLOCK_READONLY 0x10
#define D3DLOCK_NO_DIRTY_UPDATE 0x8000
#define ZeroMemory(p, n) __builtin_memset(p, 0, n)
#define D9_TRACE_ONCE(...) do {} while (0)
struct RECT {int left, top, right, bottom;};
struct D3DBOX {UINT Left, Top, Right, Bottom, Front, Back;};
struct D3DLOCKED_RECT {INT Pitch; void *pBits;};
struct D3DLOCKED_BOX {INT RowPitch, SlicePitch; void *pBits;};
struct D9Resource {struct {bool Dynamic;} Flags;} resource;
struct Description {int Format; UINT Width, Height;};
bool D9IsValidRect(int, UINT, UINT, const RECT *) {return true;}
bool D9LockFlagsAllowed(DWORD) {return true;}
bool D9IsBlockFormat(int) {return false;}
int D9BytesPerPixel(int) {return 4;}
struct LockDevice : D9Device {
    HRESULT seen() {wrong += held != multithreaded; return S_OK;}
    HRESULT LockDriverBuffer(D9Resource *, UINT, UINT, bool, DWORD, UINT, bool *, void **) {return seen();}
    HRESULT UnlockDriverBuffer(D9Resource *, bool) {return seen();}
    HRESULT LockDriverSurface(D9Resource *, const RECT *, DWORD, D3DLOCKED_RECT *, bool *) {return seen();}
    HRESULT UnlockDriverSurface(D9Resource *, bool) {return seen();}
    void NoteManagedBufferWrite() {}
    bool AwaitsReset() const {return false;}
};
struct LockTexture {
    bool IsSubresourceLocked(UINT) {return false;}
    HRESULT LockSubresource(UINT, D3DBOX *, DWORD, bool, D3DLOCKED_BOX *) {return 0;}
    HRESULT UnlockSubresource(UINT, bool) {return 0;}
};
struct LockBuffer {
    LockDevice *Device; D9Resource *Resource = &resource; BYTE *Memory = nullptr;
    LONG LockCount = 0; bool LockedAsync = false; UINT DirtyStart = 0, DirtyEnd = 0, Length = 64;
    bool IsVertex() {return true;}
    bool IsManaged() {return true;}
    HRESULT Lock(UINT OffsetToLock, UINT SizeToLock, void **Data, DWORD Flags) %s
    HRESULT Unlock() %s
};
struct LockSurface {
    LockDevice *Device; D9Resource *Resource = &resource; BYTE *Memory = nullptr; LockTexture *Texture = nullptr;
    UINT Subresource = 0; bool IsLocked = false, Lockable = true, LockedAsync = false; Description Desc = {};
    HRESULT LockMemory(D3DLOCKED_RECT *, const RECT *, DWORD) {return 0;}
    HRESULT LockRect(D3DLOCKED_RECT *Locked, const RECT *Rect, DWORD Flags) %s
    HRESULT UnlockRect() %s
};
struct HWND__;
using HWND = HWND__ *;
struct RGNDATA;
struct LockChain {
    LockDevice *Device;
    HRESULT PresentWindowed(const RECT *, const RECT *, HWND, const RGNDATA *, DWORD) {return Device->seen();}
    HRESULT Present(const RECT *SourceRect, const RECT *DestRect, HWND WindowOverride, const RGNDATA *DirtyRegion,
                    DWORD Flags) %s
};
static int check_locks() {
    int failures = 0;
    for (int threaded = 0; threaded < 2; ++threaded) {
        LockDevice device;
        device.multithreaded = threaded;
        held = wrong = 0;
        LockBuffer buffer{&device};
        void *data;
        bool good = buffer.Lock(0, 0, &data, 0) == S_OK && !wrong && buffer.Unlock() == S_OK && !wrong && !held;
        printf("Buffer lock, multithreaded %%d: %%s\n", threaded, good ? "PASS" : "FAIL");
        failures += !good;
        wrong = 0;
        LockSurface surface{&device};
        D3DLOCKED_RECT rect;
        good = surface.LockRect(&rect, nullptr, 0) == S_OK && !wrong && surface.UnlockRect() == S_OK && !wrong && !held;
        printf("Surface lock, multithreaded %%d: %%s\n", threaded, good ? "PASS" : "FAIL");
        failures += !good;
        wrong = 0;
        LockChain chain{&device};
        good = chain.Present(nullptr, nullptr, nullptr, nullptr, 0) == S_OK && !wrong && !held;
        printf("Swap chain present, multithreaded %%d: %%s\n", threaded, good ? "PASS" : "FAIL");
        failures += !good;
    }
    return failures;
}
''' % (body('buffer.cpp', '::Lock'), body('buffer.cpp', '::Unlock'),
       body('surface.cpp', 'D9Surface::LockRect'), body('surface.cpp', 'D9Surface::UnlockRect'),
       body('swapchain.cpp', 'D9SwapChain::Present'))
program = r'''
#include <cstdio>
using LONG = int;
using ULONG = unsigned;
using BOOLEAN = bool;
#define TRUE true
#define FALSE false
static int held, wrong, destroyed;
struct CRITICAL_SECTION {};
struct D9Query;
struct D9Device {
    CRITICAL_SECTION section;
    bool multithreaded = true;
    int released = 0;
    CRITICAL_SECTION *LockSection() {return &section;}
    bool IsMultithreaded() const {return multithreaded;}
    void DestroyDriverQuery(D9Query *) {wrong += held != multithreaded;}
    void Release() {wrong += held != 0; ++released;}
};
struct D9DeviceLock {
    bool needed;
    D9DeviceLock(CRITICAL_SECTION *, bool take) : needed(take) {held += needed;}
    ~D9DeviceLock() {held -= needed;}
};
static D9Device owner;
LONG InterlockedDecrement(LONG *value) {wrong += held != owner.multithreaded; return --*value;}
struct TextureStub {ULONG ReleaseTexture() {return 0;}};
struct Child {
    D9Device *Device = &owner;
    LONG RefCount = 2;
    int BindCount = 0, PinCount = 0;
    bool Orphaned = false, Standalone = true;
    TextureStub *Texture = nullptr;
    ULONG ReleaseChild() {return 0;}
    ~Child() {wrong += held != owner.multithreaded; ++destroyed;}
};
'''
for kind, (file, name) in kinds.items():
    program += 'struct D9%s : Child { ULONG Release() %s };\n' % (kind, body(file, name))
program += LOCKS
program += r'''
template<typename T> int check(const char *name) {
    int failures = 0;
    for (int threaded = 0; threaded < 2; ++threaded)
        for (int bound = 0; bound < (sizeof(T) && T::Binds ? 2 : 1); ++bound) {
            owner = {};
            owner.multithreaded = threaded;
            held = wrong = destroyed = 0;
            T *object = new T;
            object->BindCount = object->PinCount = bound;
            bool good = object->Release() == 1 && !destroyed && !owner.released && object->Release() == 0;
            good = good && destroyed == !bound && owner.released == 1 && !held && !wrong;
            if (bound) good = good && object->Orphaned;
            printf("%s, multithreaded %d, bound %d: %s\n", name, threaded, bound, good ? "PASS" : "FAIL");
            failures += !good;
        }
    return failures;
}
template<typename T, bool B> struct Case : T {static constexpr bool Binds = B;};
int main() {
    int failures = 0;
'''
for kind in kinds:
    binds = 'false' if kind in ('Query', 'StateBlock') else 'true'
    program += '    failures += check<Case<D9%s, %s>>("%s");\n' % (kind, binds, kind)
program += '    return failures + check_locks() != 0;\n}\n'
with tempfile.TemporaryDirectory() as temporary:
    work = pathlib.Path(temporary)
    (work / 'test.cpp').write_text(program.replace('~Child()', 'virtual ~Child()'))
    subprocess.run([args.cc, '-std=c++17', '-g', '-fsanitize=address,undefined', str(work / 'test.cpp'),
                    '-lstdc++', '-o', str(work / 'test')], check=True)
    raise SystemExit(subprocess.run([str(work / 'test')], env={'ASAN_OPTIONS': 'detect_leaks=0'}).returncode)
