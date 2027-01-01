/*
 * PROJECT:     LiberNT network configuration
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Headers and functions that all files share
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <stdio.h>

#define WIN32_NO_STATUS
#define _INC_WINDOWS
#define COM_NO_WINDOWS_H
#define COBJMACROS
#define NONAMELESSUNION
#define NONAMELESSSTRUCT

#include <windef.h>
#include <winbase.h>
#include <winreg.h>
#include <winsvc.h>
#include <windowsx.h>
#include <objbase.h>
#include <netcfgx.h>
#include <setupapi.h>
#include <netcfgn.h>
#include <devguid.h>
#include <commctrl.h>
#include <cfgmgr32.h>
#include <netcfgx_undoc.h>
#include <netcfgn_undoc.h>
#include <wine/debug.h>

#include "resource.h"
#include "configuration.h"

WINE_DEFAULT_DEBUG_CHANNEL(netcfgx);

typedef HRESULT (CALLBACK *LPFNCREATEINSTANCE)(IUnknown *Outer, REFIID InterfaceId, LPVOID *Object);

typedef struct
{
    REFIID riid;
    LPFNCREATEINSTANCE lpfnCI;
} INTERFACE_TABLE;

extern HINSTANCE netcfgx_hInstance;
extern const GUID CLSID_TcpipConfigNotifyObject;

/* classfactory.c */
IClassFactory *IClassFactory_fnConstructor(LPFNCREATEINSTANCE CreateObject, PLONG References, REFIID InterfaceId);

/* configuration.c */
HRESULT WINAPI INetCfg_Constructor(IUnknown *Outer, REFIID InterfaceId, LPVOID *Object);

/* componentclass.c */
HRESULT WINAPI INetCfgClass_Constructor(IUnknown *Outer, REFIID InterfaceId, LPVOID *Object, const GUID *ClassGuid,
                                        INetCfg *Configuration);

/* netinstall.c */
BOOL InstallNetworkComponent(_In_ PCWSTR ComponentId);
BOOL RemoveNetworkComponent(_In_ const COMPONENT *Component);

/* tcpipconf_notify.c */
HRESULT WINAPI TcpipConfigNotify_Constructor(IUnknown *Outer, REFIID InterfaceId, LPVOID *Object);
