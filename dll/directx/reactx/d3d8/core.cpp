/*
 * PROJECT:     LiberNT ReactX Direct3D 8
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The way into the Direct3D 9 core this runtime is built on
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "device.hpp"

extern "C"
VOID*
D8CreateCoreObject(VOID)
{
    IDirect3D9Ex* Object = nullptr;

    if (FAILED(D9CreateObject(D9SdkVersion, FALSE, &Object, nullptr, 0)))
        return nullptr;
    return static_cast<IDirect3D9*>(Object);
}

extern "C"
HRESULT
D8CoreCopy(
    _In_ VOID* Device,
    _In_ VOID* Source,
    _In_ const RECT* Area,
    _In_ VOID* Dest,
    _In_ const POINT* Where)
{
    return static_cast<D9Device*>(static_cast<IDirect3DDevice9*>(Device))->CopyBetweenPools(
        static_cast<IDirect3DSurface9*>(Source), Area, static_cast<IDirect3DSurface9*>(Dest), Where);
}

extern "C"
VOID
D8CoreAttach(
    _In_ HMODULE Module)
{
    D9RuntimeAttach(Module);
    D9State.PreferMapping = TRUE;
    D9State.WorksUntilReset = TRUE;
}

extern "C"
VOID
D8CoreDetach(VOID)
{
    D9RuntimeDetach();
}
