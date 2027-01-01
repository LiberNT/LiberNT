/*
 * PROJECT:     LiberNT slwga.dll
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Local genuine state query
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#include <windows.h>
#include <slpublic.h>
#include <slerror.h>

static const SLID WindowsAppId = { 0x55c92734, 0xd682, 0x4d71, { 0x98, 0x3e, 0xd6, 0xec, 0x3f, 0x16, 0x05, 0x9f } };

BOOL
WINAPI
DllMain(HINSTANCE Instance, DWORD Reason, LPVOID Reserved)
{
    if (Reason == DLL_PROCESS_ATTACH)
        DisableThreadLibraryCalls(Instance);
    return TRUE;
}

HRESULT
WINAPI
SLIsGenuineLocal(
    _In_ const SLID *pAppId,
    _Out_ SL_GENUINE_STATE *pGenuineState,
    _Inout_opt_ SL_NONGENUINE_UI_OPTIONS *pUIOptions)
{
    if (!pAppId || !pGenuineState)
        return E_INVALIDARG;
    if (pUIOptions && (pUIOptions->cbSize != sizeof(*pUIOptions) || !pUIOptions->pComponentId))
        return E_INVALIDARG;
    if (!IsEqualGUID(pAppId, &WindowsAppId))
        return SL_E_PRODUCT_SKU_NOT_INSTALLED;

    *pGenuineState = SL_GEN_STATE_OFFLINE;
    return S_OK;
}
