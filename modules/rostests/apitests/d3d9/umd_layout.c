/*
 * PROJECT:     LiberNT Direct3D 9 API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check the Direct3D 9 callback ABI against Windows kit 10.0.28000.0
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#undef D3D_UMD_INTERFACE_VERSION
#define D3D_UMD_INTERFACE_VERSION TEST_UMD_VERSION
#include <windows.h>
#include <d3d9.h>
#include <d3dumddi.h>

C_ASSERT(D3D_UMD_INTERFACE_VERSION_WDDM3_2_1 == 0x11000);
C_ASSERT(D3D_UMD_INTERFACE_VERSION_WDDM3_2_2 == 0x11001);
C_ASSERT(D3D_UMD_INTERFACE_VERSION_WDDM3_2 == 0x11001);

#if TEST_UMD_VERSION >= 0x10000
typedef HRESULT (APIENTRY *NativeFenceCallback)(HANDLE, D3DKMT_CREATENATIVEFENCE *);
C_ASSERT(sizeof(D3DDDI_DEVICECALLBACKS) == 66 * sizeof(void *));
C_ASSERT(FIELD_OFFSET(D3DDDI_DEVICECALLBACKS, pfnCreateNativeFenceCb) == 65 * sizeof(void *));
C_ASSERT(_Generic(((D3DDDI_DEVICECALLBACKS *)0)->pfnCreateNativeFenceCb, NativeFenceCallback: 1, default: 0));
#else
C_ASSERT(sizeof(D3DDDI_DEVICECALLBACKS) == 65 * sizeof(void *));
#endif

#if TEST_UMD_VERSION >= 0x11001
typedef HRESULT (APIENTRY *QueryCallback)(HANDLE, const D3DDDICB_QUERYADAPTERINFO2 *);
C_ASSERT(sizeof(D3DDDI_ADAPTERCALLBACKS) == 4 * sizeof(void *));
C_ASSERT(FIELD_OFFSET(D3DDDI_ADAPTERCALLBACKS, pfnQueryAdapterInfoCb3) == 3 * sizeof(void *));
C_ASSERT(_Generic(((D3DDDI_ADAPTERCALLBACKS *)0)->pfnQueryAdapterInfoCb3, QueryCallback: 1, default: 0));
C_ASSERT(FIELD_OFFSET(D3DDDIARG_OPENADAPTER, hDevice) == (sizeof(void *) == 8 ? 40 : 24));
C_ASSERT(sizeof(D3DDDIARG_OPENADAPTER) == (sizeof(void *) == 8 ? 48 : 28));
#else
C_ASSERT(sizeof(D3DDDI_ADAPTERCALLBACKS) == 3 * sizeof(void *));
C_ASSERT(sizeof(D3DDDIARG_OPENADAPTER) == (sizeof(void *) == 8 ? 40 : 24));
#endif
