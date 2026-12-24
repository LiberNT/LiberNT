/*
 * PROJECT:     LiberNT Direct3D 9 on 12
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Sign a DXBC container
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <windows.h>
#include <DxbcSigner.hpp>
#include <dxbchash.h>

HRESULT WINAPI SignDxbc(BYTE* pData, UINT32 byteCount)
{
    return DxbcHash::Sign(pData, byteCount) ? S_OK : E_INVALIDARG;
}
