#ifndef _PRECOMP_H__
#define _PRECOMP_H__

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
#include <assert.h>

#include "resource.h"

WINE_DEFAULT_DEBUG_CHANNEL(netcfgx);

typedef HRESULT (CALLBACK *LPFNCREATEINSTANCE)(IUnknown* pUnkOuter, REFIID riid, LPVOID* ppvObject);
typedef struct {
    REFIID riid;
    LPFNCREATEINSTANCE lpfnCI;
} INTERFACE_TABLE;

typedef struct tagNetCfgComponentItem
{
    LPWSTR szDisplayName;       //Y
    LPWSTR szHelpText;          //Y
    LPWSTR szId;                //Y
    LPWSTR szBindName;          //Y
    LPWSTR szNodeId;            //Y
    CLSID InstanceId;           //Y
    CLSID ClassGUID;            //Y
    DWORD dwCharacteristics;    //Y
    ULONG Status;               //Y
    BOOL bChanged;              //Y
    LPWSTR pszUpperRange;
    LPWSTR pszLowerRange;
    LPWSTR pszFilterMediaTypes;
    LPWSTR pszBinding;
    DWORD dwSupportedNotifications;
    INetCfgComponentControl *pControl;
    INetCfgComponentPropertyUi *pPropertyUi;
    INetCfgComponentSetup *pSetup;
    INetCfgComponentNotifyBinding *pNotifyBinding;
    INetCfgComponentNotifyGlobal *pNotifyGlobal;
    INetCfgComponentUpperEdge *pUpperEdge;
    struct tagNetCfgComponentItem *pNext;
} NetCfgComponentItem;

typedef struct
{
    const INetCfg * lpVtbl;
    const INetCfgLock * lpVtblLock;
    const INetCfgPnpReconfigCallback *lpVtblPnpReconfigCallback;
    LONG                       ref;
    BOOL bInitialized;
    HANDLE hMutex;
    NetCfgComponentItem *pNet;
    NetCfgComponentItem * pService;
    NetCfgComponentItem * pClient;
    NetCfgComponentItem * pProtocol;
    NetCfgComponentItem *pRemoved;
} INetCfgImpl;

typedef struct
{
    const INetCfgComponent *lpVtbl;
    const INetCfgComponentBindings *lpVtblBindings;
    const INetCfgComponentPrivate  *lpVtblPrivate;
    LONG  ref;
    NetCfgComponentItem * pItem;
    INetCfg * pNCfg;
} INetCfgComponentImpl;

/* Bounds the recursion over the components, Windows 11 uses at most 4 for its own ones */
#define MAX_BINDING_DEPTH 16

/* From the owner down to the adapter */
typedef struct _BINDING_PATH
{
    struct _BINDING_PATH *pNext;
    ULONG ulDepth;
    NetCfgComponentItem *pItems[MAX_BINDING_DEPTH];
} BINDING_PATH;

/* netcfg_iface.c */
HRESULT WINAPI INetCfg_Constructor (IUnknown * pUnkOuter, REFIID riid, LPVOID * ppv);

HRESULT AddInstalledComponent(INetCfg *iface, REFGUID ClassGuid, REFGUID InstanceId, INetCfgComponent **ppComponent);
BOOL UnlinkComponentItem(INetCfg *iface, NetCfgComponentItem *pItem);

/* classfactory.c */
IClassFactory * IClassFactory_fnConstructor(LPFNCREATEINSTANCE lpfnCI, PLONG pcRefDll, REFIID riidInst);

/* globals */
extern HINSTANCE netcfgx_hInstance;

/* inetcfgcomp_iface.c */
HRESULT WINAPI INetCfgComponent_Constructor (IUnknown * pUnkOuter, REFIID riid, LPVOID * ppv, NetCfgComponentItem * pItem,INetCfg * iface);
HRESULT WINAPI IEnumNetCfgComponent_Constructor (IUnknown * pUnkOuter, REFIID riid, LPVOID * ppv, NetCfgComponentItem * pItem, INetCfg * iface);

/* netcfgbindinginterface_iface.c */
HRESULT WINAPI INetCfgBindingInterface_Constructor(IUnknown *pUnkOuter, REFIID riid, LPVOID *ppv, NetCfgComponentItem *pUpper, NetCfgComponentItem *pLower, INetCfg *pNCfg);
HRESULT WINAPI IEnumNetCfgBindingInterface_Constructor(IUnknown *pUnkOuter, REFIID riid, LPVOID *ppv, INetCfgBindingPath *pPath);

/* netcfgbindingpath_iface.c */
HRESULT WINAPI INetCfgBindingPath_Constructor(IUnknown *pUnkOuter, REFIID riid, LPVOID *ppv, const BINDING_PATH *pPath, INetCfg *pNCfg);
HRESULT WINAPI IEnumNetCfgBindingPath_Constructor(IUnknown *pUnkOuter, REFIID riid, LPVOID *ppv, DWORD dwFlags, NetCfgComponentItem *pItem, INetCfg *pNCfg);
BOOL IsInterfaceInRange(PCWSTR pszRange, PCWSTR pszName);
HRESULT GetBindingInterfaceName(const NetCfgComponentItem *pUpper, const NetCfgComponentItem *pLower, LPWSTR *ppszName);
HRESULT GetBindingPathInterface(INetCfgBindingPath *iface, ULONG ulIndex, INetCfgBindingInterface **ppInterface);

/* netcfgclass_iface.c */
HRESULT WINAPI INetCfgClass_Constructor(IUnknown *pUnkOuter, REFIID riid, LPVOID *ppv, const GUID *pguidClass, INetCfg *pNetCfg);

/* netinstall.c */
HRESULT InstallNetworkComponent(_In_ PCWSTR pszComponentId, _Out_ GUID *pClassGuid, _Out_ GUID *pInstanceId);
HRESULT RemoveNetworkComponent(_In_ REFGUID ClassGuid, _In_ REFGUID InstanceId);

/* tcpipconf_notify.c */
HRESULT WINAPI TcpipConfigNotify_Constructor (IUnknown * pUnkOuter, REFIID riid, LPVOID * ppv);

extern const GUID CLSID_TcpipConfigNotifyObject;

#endif /* _PRECOMP_H__ */
