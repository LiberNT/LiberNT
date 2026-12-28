/*
 * PROJECT:     LiberNT Simplified Chinese Pinyin TIP
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     Internal COM and TSF declarations for LiberPy TIP
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include "liberpy.h"
#include <ole2.h>
#include <msctf.h>
#include <textstor.h>
#include "liberpy_guids.h"

extern HINSTANCE g_hInst;
extern LONG g_cDllRefs;

static inline void LiberPyDllAddRef(void)
{
    InterlockedIncrement(&g_cDllRefs);
}

static inline void LiberPyDllRelease(void)
{
    InterlockedDecrement(&g_cDllRefs);
}

struct LIBERPY_REG_CONFIG
{
    CLSID clsid;
    GUID guidProfile;
    LANGID langid;
    LPCWSTR pszClsidDesc;
    LPCWSTR pszProfileDesc;
    LPCWSTR pszModulePath;
    BOOL bRegisterDisplayAttr;
};

HRESULT LiberPyRegisterTip(_In_ const LIBERPY_REG_CONFIG *pConfig);
HRESULT LiberPyRegisterTipWithServices(
    _In_ const LIBERPY_REG_CONFIG *pConfig,
    _In_opt_ ITfInputProcessorProfiles *pProfilesOverride,
    _In_opt_ ITfCategoryMgr *pCatMgrOverride);
HRESULT LiberPyUnregisterTip(_In_ const LIBERPY_REG_CONFIG *pConfig);
HRESULT LiberPyUnregisterTipWithServices(
    _In_ const LIBERPY_REG_CONFIG *pConfig,
    _In_opt_ ITfInputProcessorProfiles *pProfilesOverride,
    _In_opt_ ITfCategoryMgr *pCatMgrOverride);
HRESULT LiberPyRegisterDefault(_In_ HINSTANCE hInst);
HRESULT LiberPyUnregisterDefault(void);
