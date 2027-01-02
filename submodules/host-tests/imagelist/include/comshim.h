/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Minimal COM surface for the inetcpl security teardown host
 *              test: only the zone/security manager methods the cleanup
 *              path invokes, as recording vtable stubs.
 * COPYRIGHT:   Copyright 2026 LiberNT Project
 */

#ifndef IMAGELIST_HOSTTEST_COMSHIM_H
#define IMAGELIST_HOSTTEST_COMSHIM_H

#include "guishim.h"

#define S_OK 0
#define SUCCEEDED(hr) ((HRESULT)(hr) >= 0)
#define COBJMACROS 1
#define CONST_VTABLE 1

/* urlmon template constants used by the level table */
#define URLTEMPLATE_CUSTOM 0
#define URLTEMPLATE_LOW 0x10000
#define URLTEMPLATE_MEDLOW 0x10500
#define URLTEMPLATE_MEDIUM 0x11000
#define URLTEMPLATE_MEDHIGH 0x11500
#define URLTEMPLATE_HIGH 0x12000
typedef DWORD URLTEMPLATE;

typedef struct _ZONEATTRIBUTES {
    DWORD cbSize;
    WCHAR szDisplayName[260];
    WCHAR szDescription[1024];
    WCHAR szIconPath[260];
    DWORD dwTemplateMinLevel;
    DWORD dwTemplateRecommended;
    DWORD dwTemplateCurrentLevel;
    DWORD dwFlags;
} ZONEATTRIBUTES;

/* recording COM stubs: the managers are vtable-carried objects whose method
   calls the teardown path makes are logged */
typedef struct IZoneMgrVtbl {
    void *QueryInterface, *AddRef;
    ULONG (*Release)(void *mgr);
    HRESULT (*CreateZoneEnumerator)(void *mgr, DWORD *e, DWORD *n, DWORD f);
    HRESULT (*DestroyZoneEnumerator)(void *mgr, DWORD e);
} IZoneMgrVtbl;
typedef struct ISecMgrVtbl {
    void *QueryInterface, *AddRef;
    ULONG (*Release)(void *mgr);
} ISecMgrVtbl;
typedef struct IInternetZoneManager {
    const IZoneMgrVtbl *lpVtbl;
} IInternetZoneManager;
typedef struct IInternetSecurityManager {
    const ISecMgrVtbl *lpVtbl;
} IInternetSecurityManager;

#define IInternetZoneManager_DestroyZoneEnumerator(m, e) ((m)->lpVtbl->DestroyZoneEnumerator((void*)(m), (e)))
#define IInternetZoneManager_Release(m) ((m)->lpVtbl->Release((void*)(m)))
#define IInternetSecurityManager_Release(m) ((m)->lpVtbl->Release((void*)(m)))

extern unsigned GuiComZoneDestroyEnumCalls;
extern unsigned GuiComZoneReleaseCalls;
extern unsigned GuiComSecReleaseCalls;

#endif /* IMAGELIST_HOSTTEST_COMSHIM_H */
