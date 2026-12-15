#!/usr/bin/env python3
# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     The driver never sees QueryBegin or QueryEnd for the predicate it predicates on
# COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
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
source = (pathlib.Path(args.root) / 'dll/directx/wine/d3d11/native.cpp').read_text()


def method(name):
    match = re.search(r'(?ms)^void STDMETHODCALLTYPE NativeContext::' + name + r'\(.*?^\}\n', source)
    if not match:
        raise RuntimeError(name + ' not found')
    return match.group(0)


fixture = r'''
#include <stdio.h>
#include <string.h>
#define STDMETHODCALLTYPE
typedef int BOOL;
typedef unsigned char UINT8;
enum { FALSE, TRUE };
enum D3D11_QUERY { D3D11_QUERY_EVENT, D3D11_QUERY_OCCLUSION, D3D11_QUERY_TIMESTAMP, D3D11_QUERY_OCCLUSION_PREDICATE = 5 };
struct D3D10DDI_HQUERY { void *pDrvPrivate; };
struct ID3D11Asynchronous { int async; };
struct ID3D11Query : ID3D11Asynchronous { int query; };
typedef ID3D11Query ID3D11Predicate;

struct NativeDevice
{
    int driver_device;
    int locks;
    struct
    {
        void (*pfnSetPredication)(int, D3D10DDI_HQUERY, BOOL);
        void (*pfnQueryBegin)(int, D3D10DDI_HQUERY);
        void (*pfnQueryEnd)(int, D3D10DDI_HQUERY);
    } functions;
};

struct NativeLock
{
    NativeDevice *device;
    explicit NativeLock(NativeDevice *d) : device(d) { ++device->locks; }
    ~NativeLock() { --device->locks; }
};

struct NativeQuery : ID3D11Query
{
    NativeDevice *device = nullptr;
    struct { D3D11_QUERY Query; } desc = {};
    D3D10DDI_HQUERY handle = {};
    bool ended = false, active = false, is_predicate = false;
    UINT8 pending_polls = 0;
    static NativeQuery *FromPredicate(ID3D11Predicate *predicate) { return static_cast<NativeQuery *>(predicate); }
};

template<class T> struct NativeCommandRef
{
    T *object;
    explicit NativeCommandRef(T *value) : object(value) {}
    T *Get() const { return object; }
};

struct NativeContext
{
    NativeDevice *device;
    bool deferred = false;
    ID3D11Predicate *predicate = nullptr;
    BOOL predicate_value = FALSE;
    template<class F> void Record(F command) { command(this); }
    void STDMETHODCALLTYPE Begin(ID3D11Asynchronous *);
    void STDMETHODCALLTYPE End(ID3D11Asynchronous *);
};
'''

tests = r'''
static int Failures;
static char Calls[64];
static void *Bound;
static void Call(char Name) { size_t Length = strlen(Calls); Calls[Length] = Name; Calls[Length + 1] = 0; }
static void SetPredication(int, D3D10DDI_HQUERY Query, BOOL Value)
{
    Bound = Query.pDrvPrivate;
    Call(Bound ? 'P' : 'n');
    if (Value != TRUE) { Failures++; printf("FAIL: the predicate value was lost\n"); }
}
static void Check(const char *Name, D3D10DDI_HQUERY Query)
{
    if (Bound == Query.pDrvPrivate) { Failures++; printf("FAIL: %s on the bound predicate\n", Name); }
}
static void QueryBegin(int, D3D10DDI_HQUERY Query) { Check("QueryBegin", Query); Call('B'); }
static void QueryEnd(int, D3D10DDI_HQUERY Query) { Check("QueryEnd", Query); Call('E'); }

static void Run(const char *Name, D3D11_QUERY Type, int Binding, const char *Steps, const char *Expected)
{
    NativeDevice Device = { 0, 0, { SetPredication, QueryBegin, QueryEnd } };
    NativeContext Context;
    NativeQuery Query, Other;
    int Mine, Others;

    Context.device = Query.device = Other.device = &Device;
    Query.desc.Query = Type;
    Other.desc.Query = D3D11_QUERY_OCCLUSION_PREDICATE;
    Query.is_predicate = Type == D3D11_QUERY_OCCLUSION_PREDICATE;
    Other.is_predicate = true;
    Query.handle.pDrvPrivate = &Mine;
    Other.handle.pDrvPrivate = &Others;
    if (Binding) Context.predicate = Binding == 1 ? &Query : &Other;
    Context.predicate_value = TRUE;
    Bound = Binding ? NativeQuery::FromPredicate(Context.predicate)->handle.pDrvPrivate : nullptr;
    void *Before = Bound;
    Calls[0] = 0;
    for (; *Steps; Steps++)
    {
        if (*Steps == 'B') Context.Begin(&Query);
        else Context.End(&Query);
    }
    if (strcmp(Calls, Expected) || Bound != Before || Query.active || !Query.ended || Device.locks)
    {
        Failures++;
        printf("FAIL %s: calls %s, expected %s, active %d, ended %d\n", Name, Calls, Expected, Query.active, Query.ended);
    }
}

int main()
{
    const D3D11_QUERY Predicate = D3D11_QUERY_OCCLUSION_PREDICATE;

    Run("End of a new bound predicate", Predicate, 1, "E", "nBEP");
    Run("second End of a bound predicate", Predicate, 1, "EE", "nBEP");
    Run("Begin and End of a bound predicate", Predicate, 1, "BE", "nBEP");
    Run("Begin and End after an End without Begin", Predicate, 1, "EBE", "nBEPnBEP");
    Run("End of a new free predicate", Predicate, 0, "E", "BE");
    Run("End while another predicate is bound", Predicate, 2, "E", "BE");
    Run("End of a new occlusion query", D3D11_QUERY_OCCLUSION, 2, "E", "BE");
    Run("End of an event", D3D11_QUERY_EVENT, 2, "E", "E");
    printf("d3d11-predicate-order: %d failures\n", Failures);
    return Failures != 0;
}
'''

with tempfile.TemporaryDirectory() as directory:
    path = pathlib.Path(directory)
    (path / 'test.cpp').write_text(fixture + method('Begin') + method('End') + tests)
    subprocess.run([args.cc, '-x', 'c++', '-std=c++17', '-fno-exceptions', '-fno-rtti', '-Wall', '-Wextra', '-Werror',
                    str(path / 'test.cpp'), '-o', str(path / 'test')], check=True)
    sys.exit(subprocess.run([str(path / 'test')]).returncode)
