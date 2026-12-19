/*
 * PROJECT:     LiberNT headers
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Private interface of DirectComposition surfaces
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#pragma once

#include <unknwn.h>

#undef INTERFACE
#define INTERFACE ILiberNTCompositionSurface
DECLARE_INTERFACE_(ILiberNTCompositionSurface, IUnknown)
{
    STDMETHOD(QueryInterface)(THIS_ REFIID iid, void **out) PURE;
    STDMETHOD_(ULONG, AddRef)(THIS) PURE;
    STDMETHOD_(ULONG, Release)(THIS) PURE;
    /* Drops the content, also for the same size. The surface is transparent from the next commit on. */
    STDMETHOD(Resize)(THIS_ UINT width, UINT height) PURE;
};
#undef INTERFACE

static const GUID IID_ILiberNTCompositionSurface =
{
    0x5f0a7c9e, 0x21d4, 0x4b68, {0x8e, 0x37, 0xc1, 0x09, 0x5b, 0xd2, 0x6a, 0xf4}
};
