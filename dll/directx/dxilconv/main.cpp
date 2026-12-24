/*
 * PROJECT:     LiberNT DXBC to DXIL converter
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Exports of dxilconv.dll over the DirectXShaderCompiler converter
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "llvm/Support/FileSystem.h"
#include "llvm/Support/ManagedStatic.h"

#include "dxc/Support/Global.h"
#include "dxc/Support/WinIncludes.h"

HRESULT CreateDxbcConverter(REFIID riid, LPVOID *ppv);

static const CLSID ConverterClass =
    { 0x4900391e, 0xb752, 0x4edd, { 0xa8, 0x85, 0x6f, 0xb7, 0x6e, 0x25, 0xad, 0xdb } };

extern "C"
HRESULT
WINAPI
DxcCreateInstance2(
    _In_opt_ IMalloc *Malloc,
    _In_ REFCLSID Class,
    _In_ REFIID Interface,
    _Out_ LPVOID *Object)
{
    if (!Object)
        return E_POINTER;

    *Object = NULL;
    if (!IsEqualCLSID(Class, ConverterClass))
        return REGDB_E_CLASSNOTREG;

    DxcThreadMalloc Allocator(Malloc);
    return CreateDxbcConverter(Interface, Object);
}

extern "C"
HRESULT
WINAPI
DxcCreateInstance(
    _In_ REFCLSID Class,
    _In_ REFIID Interface,
    _Out_ LPVOID *Object)
{
    return DxcCreateInstance2(NULL, Class, Interface, Object);
}

static
BOOL
ConverterStart(VOID)
{
    BOOL Started;

    if (FAILED(DxcInitThreadMalloc()))
        return FALSE;

    DxcSetThreadMallocToDefault();
    Started = !llvm::sys::fs::SetupPerThreadFileSystem();
    DxcClearThreadMalloc();
    if (!Started)
        DxcCleanupThreadMalloc();
    return Started;
}

static
VOID
ConverterStop(VOID)
{
    DxcSetThreadMallocToDefault();
    llvm::sys::fs::CleanupPerThreadFileSystem();
    llvm::llvm_shutdown();
    DxcClearThreadMalloc();
    DxcCleanupThreadMalloc();
}

extern "C"
BOOL
WINAPI
DllMain(
    _In_ HINSTANCE Instance,
    _In_ DWORD Reason,
    _In_opt_ LPVOID Reserved)
{
    if (Reason == DLL_PROCESS_ATTACH)
    {
        DisableThreadLibraryCalls(Instance);
        return ConverterStart();
    }

    /* At process exit the other threads are already gone, possibly holding the heap */
    if (Reason == DLL_PROCESS_DETACH && !Reserved)
        ConverterStop();

    return TRUE;
}
