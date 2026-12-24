/*
 * PROJECT:     LiberNT DirectDraw
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The way into the native display driver core Direct3D 7 is built on
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "d3d9.hpp"
#include "device.hpp"

extern const WCHAR RxTraceModule[] = L"ddraw";

extern "C"
VOID*
D7CreateCoreObject(VOID)
{
    IDirect3D9Ex* Object = nullptr;

    if (FAILED(D9CreateObject(D9SdkVersion, TRUE, &Object, nullptr, 0)))
        return nullptr;
    return Object;
}

/* Direct3D 9 on 12 shows whole windows, over whatever else is drawn in them */
extern "C"
BOOLEAN
D7CoreSharesWindows(
    _In_ VOID* Device)
{
    return !static_cast<D9Device*>(static_cast<IDirect3DDevice9Ex*>(Device))->AdapterInfo()->Mapping;
}

extern "C"
VOID
D7CoreAttach(
    _In_ HMODULE Module)
{
    D9RuntimeAttach(Module);
    D9State.PreferMapping = TRUE;
}

extern "C"
VOID
D7CoreDetach(VOID)
{
    D9RuntimeDetach();
}
