#!/usr/bin/env python3
# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Exercise OpenAdapter version fallback and the opaque query handle
# COPYRIGHT:   Copyright 2026 LiberNT

import argparse
import pathlib
import re
import subprocess
import tempfile

parser = argparse.ArgumentParser()
parser.add_argument('--root', type=pathlib.Path, required=True)
parser.add_argument('--cc', required=True)
args = parser.parse_args()
runtime = args.root / 'dll/directx/reactx'
versions = (args.root / 'sdk/include/psdk/d3dukmdt.h').read_text()
source = (runtime / 'd3d9/umd.cpp').read_text()
program = '\n'.join(re.findall(r'^#define D3D_UMD_INTERFACE_VERSION_.*$', versions, re.M))
program += r"""
#include <cassert>
#include <cstdint>
#include <cstring>
#define D3D_UMD_INTERFACE_VERSION D3D_UMD_INTERFACE_VERSION_WDDM3_2
#define _In_
#define _Inout_
#define _Out_
#define _countof(a) (sizeof(a) / sizeof((a)[0]))
#define ZeroMemory(p, n) memset(p, 0, n)
#define SUCCEEDED(hr) ((hr) >= 0)
#define D9Trace(...) ((void)0)
using UINT = unsigned;
using DWORD = unsigned;
using BOOLEAN = bool;
using HANDLE = void *;
using ULONG_PTR = uintptr_t;
using HRESULT = int;
constexpr HRESULT E_FAIL = -1, S_OK = 0;
constexpr UINT D9UmdInterface = 9;
struct D9Adapter { UINT FirstUmdVersion, KernelAdapter, Module; BOOLEAN Mapping; };
#define APIENTRY
#define HRESULT_FROM_WIN32(x) (-(x))
constexpr HRESULT E_NOTIMPL = -2, E_INVALIDARG = -3;
constexpr UINT D3DDDI_QUERYADAPTERTYPE_SINGLEADAPTERHYBRIDMODE = 3;
constexpr int ERROR_INSUFFICIENT_BUFFER = 122;
struct D3DDDICB_QUERYADAPTERINFO2 { UINT QueryType; void *pPrivateDriverData; UINT PrivateDriverDataSize; };
struct D3DDDI_ADAPTERCALLBACKS { HRESULT (*pfnQueryAdapterInfoCb3)(HANDLE, const D3DDDICB_QUERYADAPTERINFO2 *); };
struct D3DDDI_ADAPTERFUNCS { void (*pfnGetCaps)(), (*pfnCreateDevice)(), (*pfnCloseAdapter)(HANDLE); };
struct D3DDDIARG_OPENADAPTER
{
    HANDLE hAdapter;
    UINT Interface, Version;
    const D3DDDI_ADAPTERCALLBACKS *pAdapterCallbacks;
    D3DDDI_ADAPTERFUNCS *pAdapterFuncs;
    UINT DriverVersion;
    HANDLE hDevice;
};
using PFND3DDDI_OPENADAPTER = HRESULT (*)(D3DDDIARG_OPENADAPTER *);
static D9Adapter Adapter = {0, 7, 1};
static bool Hybrid;
static unsigned Accepted, Calls;
static bool D9HybridModeEnabled() { return Hybrid; }
static HRESULT D9QueryAdapterInfoCb2(HANDLE handle, const D3DDDICB_QUERYADAPTERINFO2 *query)
{
    assert(reinterpret_cast<ULONG_PTR>(handle) == Adapter.KernelAdapter && query->QueryType == 0);
    return S_OK;
}
"""
program += re.search(r'(?ms)^static\nHRESULT\nAPIENTRY\nD9QueryAdapterInfoCb3\(.*?^\}\n', source).group()
program += r"""
static HRESULT Open(D3DDDIARG_OPENADAPTER *args)
{
    bool extended = Hybrid && Calls == 0;
    assert(args->Version == (extended ? 0x11001u : 0x11000u));
    assert(args->hDevice == (extended ? &Adapter : nullptr));
    assert(args->pAdapterCallbacks->pfnQueryAdapterInfoCb3 == (extended ? D9QueryAdapterInfoCb3 : nullptr));
    if (extended)
    {
        auto query = args->pAdapterCallbacks->pfnQueryAdapterInfoCb3;
        DWORD output[2] = {42, 43};
        D3DDDICB_QUERYADAPTERINFO2 info = {3, output, sizeof(DWORD) - 1};
        assert(query(args->hDevice, &info) == HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER));
        assert(output[0] == 42);
        info.PrivateDriverDataSize = sizeof(output);
        assert(query(args->hDevice, &info) == S_OK);
        assert(output[0] == 0 && output[1] == 43);
        info.QueryType = 0;
        assert(query(args->hDevice, &info) == S_OK);
        info.QueryType = 3;
        info.pPrivateDriverData = nullptr;
        assert(query(args->hDevice, &info) == E_INVALIDARG);
        assert(query(args->hDevice, nullptr) == E_INVALIDARG);
        assert(query(nullptr, &info) == E_INVALIDARG);
    }
    ++Calls;
    if (args->Version != Accepted)
        return E_FAIL;
    args->pAdapterFuncs->pfnGetCaps = []{};
    args->pAdapterFuncs->pfnCreateDevice = []{};
    args->DriverVersion = Accepted;
    return S_OK;
}
static PFND3DDDI_OPENADAPTER GetProcAddress(UINT module, const char *) { return module ? Open : nullptr; }
static HRESULT D9OpenMapping(const D9Adapter *, D3DDDIARG_OPENADAPTER *args) { return Open(args); }
"""
program += (runtime / 'common/umdversions.hpp').read_text().replace('#pragma once', '')
program += re.search(r'(?ms)^HRESULT\nD9CallOpenAdapter\(.*?^\}\n', source).group()
program += r"""
static void Run(bool enabled, unsigned version, unsigned attempts)
{
    D3DDDI_ADAPTERCALLBACKS callbacks = {};
    D3DDDI_ADAPTERFUNCS functions;
    HANDLE handle;
    UINT runtime, driver;
    Hybrid = enabled;
    Accepted = version;
    Calls = 0;
    assert(D9CallOpenAdapter(&Adapter, &callbacks, &functions, &handle, &runtime, &driver) == S_OK);
    assert(Calls == attempts && runtime == version && driver == version);
}
int main()
{
    Run(true, 0x11001, 1);
    Run(true, 0x11000, 2);
    Run(false, 0x11000, 1);
    Adapter.Module = 0;
    Adapter.Mapping = true;
    Run(true, 0x11000, 2);
    Adapter.Mapping = false;
    D3DDDI_ADAPTERCALLBACKS callbacks = {};
    D3DDDI_ADAPTERFUNCS functions;
    HANDLE handle;
    UINT runtime, driver;
    assert(D9CallOpenAdapter(&Adapter, &callbacks, &functions, &handle, &runtime, &driver) == E_FAIL);
}
"""
with tempfile.TemporaryDirectory() as directory:
    binary = pathlib.Path(directory) / 'test'
    subprocess.run([args.cc, '-x', 'c++', '-std=c++17', '-o', binary, '-'], input=program, text=True, check=True)
    subprocess.run([binary], cwd=directory, check=True)
