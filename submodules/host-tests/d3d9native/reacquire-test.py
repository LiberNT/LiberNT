#!/usr/bin/env python3
# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Keep a reacquired shader or render target alive after its last binding drops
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


program = r'''
#include <cstdio>
using LONG = int;
using ULONG = unsigned;
#define TRUE true
#define FALSE false
LONG InterlockedIncrement(LONG *value) {return ++*value;}
LONG InterlockedDecrement(LONG *value) {return --*value;}
LONG InterlockedCompareExchange(LONG *value, LONG replacement, LONG expected) {
    __atomic_compare_exchange_n(value, &expected, replacement, false, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST);
    return expected;
}
struct D9Device {
    int refs=0;
    int section=0;
    int *LockSection() {return &section;}
    bool IsMultithreaded() const {return true;}
    void AddRef() {++refs;}
    void Release() {--refs;}
} owner;
struct D9DeviceLock {
    D9DeviceLock(int *, bool) {}
    ~D9DeviceLock() {}
};
struct TextureStub {
    ULONG AddRefTexture() {return 0;}
    ULONG ReleaseTexture() {return 0;}
    void Unbind() {}
};
static int destroyed;
struct Child {
    D9Device *Device=&owner;
    LONG RefCount=0;
    bool Orphaned=false;
    ~Child() { ++destroyed; }
    ULONG AddRefChild() ADD_CHILD
    ULONG ReleaseChild() RELEASE_CHILD
};
struct Shader : Child {
    int BindCount=2;
    ULONG AddRef() ADD_SHADER
    ULONG Release() RELEASE_SHADER
    void Drop() UNBIND_SHADER
};
struct Surface : Child {
    TextureStub *Texture=nullptr;
    bool Standalone=true;
    int PinCount=2;
    ULONG AddRef() ADD_SURFACE
    ULONG Release() RELEASE_SURFACE
    void Drop() UNPIN_SURFACE
};
template<typename T> bool check(bool reacquire) {
    destroyed=0;
    owner.refs=0;
    T *object=new T;
    if (object->AddRef()!=1 || object->Release()!=0 || destroyed || owner.refs) return false;
    object->Drop();
    if (destroyed) return false;
    if (reacquire && (object->AddRef()!=1 || object->AddRef()!=2 || owner.refs!=1)) return false;
    object->Drop();
    if (reacquire && (destroyed || object->Release()!=1 || destroyed || object->Release()!=0)) return false;
    return destroyed==1 && owner.refs==0;
}
int main() {
    bool shader=check<Shader>(false) && check<Shader>(true);
    bool surface=check<Surface>(false) && check<Surface>(true);
    printf("shader %s, surface %s\n", shader?"PASS":"FAIL", surface?"PASS":"FAIL");
    return !shader || !surface;
}
'''
for kind, file, cls, drop in [('SHADER', 'shader.cpp', 'D9Shader<Interface>', 'Unbind'),
                              ('SURFACE', 'surface.cpp', 'D9Surface', 'Unpin')]:
    program = program.replace('ADD_' + kind, body(file, cls + '::AddRef'))
    program = program.replace('RELEASE_' + kind, body(file, cls + '::Release'))
    program = program.replace(drop.upper() + '_' + kind, body(file, cls + '::' + drop))
program = program.replace('ADD_CHILD', body('surface.cpp', 'D9Child::AddRefChild'))
program = program.replace('RELEASE_CHILD', body('surface.cpp', 'D9Child::ReleaseChild'))
with tempfile.TemporaryDirectory() as tmp:
    binary = pathlib.Path(tmp) / 'test'
    subprocess.run([args.cc, '-std=c++17', '-x', 'c++', '-', '-lstdc++', '-o', binary],
                   input=program, text=True, check=True)
    raise SystemExit(subprocess.call([binary]))
