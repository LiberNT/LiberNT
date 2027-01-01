/*
 * PROJECT:     LiberNT SDK
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Software licensing definitions
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#pragma once

#ifdef __cplusplus
extern "C" {
#endif

typedef GUID SLID;

typedef enum _SL_GENUINE_STATE
{
    SL_GEN_STATE_IS_GENUINE = 0,
    SL_GEN_STATE_INVALID_LICENSE,
    SL_GEN_STATE_TAMPERED,
    SL_GEN_STATE_OFFLINE,
    SL_GEN_STATE_LAST
} SL_GENUINE_STATE;

typedef struct _tagSL_NONGENUINE_UI_OPTIONS
{
    DWORD cbSize;
    const SLID *pComponentId;
    HRESULT hResultUI;
} SL_NONGENUINE_UI_OPTIONS;

HRESULT
WINAPI
SLIsGenuineLocal(
    _In_ const SLID *pAppId,
    _Out_ SL_GENUINE_STATE *pGenuineState,
    _Inout_opt_ SL_NONGENUINE_UI_OPTIONS *pUIOptions);

#ifdef __cplusplus
}
#endif
