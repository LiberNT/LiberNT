/*
 * PROJECT:     LiberNT
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     COM+ catalog DLL (clbcatq) placeholder exporting the Windows 11 surface
 * COPYRIGHT:   Copyright 2026 Bruno Pio
 */

#include "precomp.h"

WINE_DEFAULT_DEBUG_CHANNEL(clbcatq);

HRESULT WINAPI
DllCanUnloadNow(void)
{
    /* Windows 11 keeps the catalog server loaded; the DLL is a KnownDll on both sides. */
    return S_FALSE;
}

HRESULT WINAPI
DllGetClassObject(REFCLSID rclsid,
                  REFIID riid,
                  LPVOID *ppv)
{
    (void)rclsid;
    (void)riid;

    if (!ppv)
        return E_POINTER;

    *ppv = NULL;

    FIXME("The COM+ catalog classes are not implemented\n");
    return CLASS_E_CLASSNOTAVAILABLE;
}

HRESULT WINAPI
DllRegisterServer(void)
{
    FIXME("DllRegisterServer is not implemented\n");
    return SELFREG_E_CLASS;
}

HRESULT WINAPI
DllUnregisterServer(void)
{
    FIXME("DllUnregisterServer is not implemented\n");
    return SELFREG_E_CLASS;
}
