/*
 * PROJECT:     LiberNT headers
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Private interface that confines what a D3D11 device draws into a texture
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#pragma once

#include <d3d11.h>

/* While a texture has a guard rectangle, clears and draws through its render target views change nothing outside of it */
#undef INTERFACE
#define INTERFACE ILiberNTGuardedDevice
DECLARE_INTERFACE_(ILiberNTGuardedDevice, IUnknown)
{
    STDMETHOD(QueryInterface)(THIS_ REFIID iid, void **out) PURE;
    STDMETHOD_(ULONG, AddRef)(THIS) PURE;
    STDMETHOD_(ULONG, Release)(THIS) PURE;
    /* A NULL rectangle removes the guard, an empty one holds everything back */
    STDMETHOD(SetGuardRect)(THIS_ ID3D11Texture2D *texture, const RECT *rect) PURE;
    /* S_FALSE for a texture without a guard */
    STDMETHOD(GetGuardRect)(THIS_ ID3D11Texture2D *texture, RECT *rect) PURE;
};
#undef INTERFACE

static const GUID IID_ILiberNTGuardedDevice =
{
    0x0d6f51c2, 0x7a0b, 0x4c3e, {0xb1, 0x5a, 0x64, 0x2e, 0x90, 0xd7, 0x3f, 0x18}
};
