/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the core modules and version entry points of Direct3D 10
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <windows.h>

#define D3D10_RUNTIME_VERSION 0x000a000100041770ull

typedef UINT64 (WINAPI *PFN_VERSION)(void);
typedef HRESULT (WINAPI *PFN_NO_ARGS)(void);
typedef HRESULT (WINAPI *PFN_VERSIONS)(void *, void *);
typedef HRESULT (WINAPI *PFN_CREATE)(void *, void *, UINT, UINT, void **);
typedef LONG (WINAPI *PFN_KMT)(void *);

static FARPROC
Get(HMODULE Module, const char *Dll, const char *Name)
{
    FARPROC Func = GetProcAddress(Module, Name);

    ok(Func != NULL, "%s does not export %s\n", Dll, Name);
    return Func;
}

static void
TestVersion(HMODULE Module, const char *Dll, const char *VersionName, const char *LayersName)
{
    PFN_VERSION Version = (PFN_VERSION)Get(Module, Dll, VersionName);
    PFN_NO_ARGS Layers = (PFN_NO_ARGS)Get(Module, Dll, LayersName);
    UINT64 Value;
    HRESULT hr;

    if (Version)
    {
        Value = Version();
        ok(Value == D3D10_RUNTIME_VERSION, "%s.%s returned %I64x\n", Dll, VersionName, Value);
    }
    if (Layers)
    {
        hr = Layers();
        ok(hr == E_NOTIMPL, "%s.%s returned %#lx\n", Dll, LayersName, hr);
    }
}

static void
TestCore(const char *Dll, const char *CreateName)
{
    static const char *Kmt[] = {"D3DKMTCloseAdapter", "D3DKMTPresent", "D3DKMTWaitForVerticalBlankEvent"};
    HMODULE Module = LoadLibraryA(Dll);
    PFN_VERSIONS Versions;
    PFN_CREATE Create;
    void *Device = (void *)0xdeadbeef;
    ULONG i;
    HRESULT hr;

    ok(Module != NULL, "%s did not load, error %lu\n", Dll, GetLastError());
    if (!Module)
        return;
    TestVersion(Module, Dll, "D3D10CoreGetVersion", "D3D10CoreRegisterLayers");
    Versions = (PFN_VERSIONS)Get(Module, Dll, "D3D10CoreGetSupportedVersions");
    if (Versions)
    {
        hr = Versions(NULL, NULL);
        ok(hr == E_NOTIMPL, "%s.D3D10CoreGetSupportedVersions returned %#lx\n", Dll, hr);
    }
    Create = (PFN_CREATE)Get(Module, Dll, CreateName);
    if (Create)
    {
        hr = Create(NULL, NULL, 0, 0, NULL);
        ok(hr == E_NOTIMPL, "%s.%s(NULL) returned %#lx\n", Dll, CreateName, hr);
        hr = Create(NULL, NULL, 0, 0xa000, &Device);
        ok(hr == E_NOTIMPL, "%s.%s returned %#lx\n", Dll, CreateName, hr);
        ok(Device == (void *)0xdeadbeef, "%s.%s wrote the device\n", Dll, CreateName);
    }
    for (i = 0; i < ARRAYSIZE(Kmt); i++)
    {
        PFN_KMT Func = (PFN_KMT)Get(Module, Dll, Kmt[i]);

        if (Func)
            ok(Func(NULL) == 0, "%s.%s failed\n", Dll, Kmt[i]);
    }
    FreeLibrary(Module);
}

START_TEST(d3d10_core)
{
    static const char *Dlls[] = {"d3d10.dll", "d3d10_1.dll"};
    ULONG i;

    TestCore("d3d10core.dll", "D3D10CoreCreateDevice");
    TestCore("d3d10_1core.dll", "D3D10CoreCreateDevice1");
    for (i = 0; i < ARRAYSIZE(Dlls); i++)
    {
        HMODULE Module = LoadLibraryA(Dlls[i]);

        ok(Module != NULL, "%s did not load, error %lu\n", Dlls[i], GetLastError());
        if (!Module)
            continue;
        TestVersion(Module, Dlls[i], "D3D10GetVersion", "D3D10RegisterLayers");
        FreeLibrary(Module);
    }
}
