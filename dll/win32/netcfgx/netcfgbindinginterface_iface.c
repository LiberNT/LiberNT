#include "precomp.h"

typedef struct
{
    const INetCfgBindingInterface *lpVtbl;
    LONG ref;
    NetCfgComponentItem *pUpper;
    NetCfgComponentItem *pLower;
    INetCfg *pNCfg;
} INetCfgBindingInterfaceImpl;

typedef struct
{
    const IEnumNetCfgBindingInterface *lpVtbl;
    LONG ref;
    INetCfgBindingPath *pPath;
    ULONG ulCurrent;
} IEnumNetCfgBindingInterfaceImpl;


/***************************************************************
 * INetCfgBindingInterface
 */

HRESULT
WINAPI
INetCfgBindingInterface_fnQueryInterface(
    INetCfgBindingInterface *iface,
    REFIID iid,
    LPVOID *ppvObj)
{
    INetCfgBindingInterfaceImpl *This = (INetCfgBindingInterfaceImpl*)iface;
    *ppvObj = NULL;

    if (IsEqualIID (iid, &IID_IUnknown) ||
        IsEqualIID (iid, &IID_INetCfgBindingInterface))
    {
        *ppvObj = This;
        INetCfgBindingInterface_AddRef(iface);
        return S_OK;
    }

    return E_NOINTERFACE;
}

ULONG
WINAPI
INetCfgBindingInterface_fnAddRef(
    INetCfgBindingInterface *iface)
{
    INetCfgBindingInterfaceImpl *This = (INetCfgBindingInterfaceImpl*)iface;
    ULONG refCount = InterlockedIncrement(&This->ref);

    return refCount;
}

ULONG
WINAPI
INetCfgBindingInterface_fnRelease(
    INetCfgBindingInterface *iface)
{
    INetCfgBindingInterfaceImpl *This = (INetCfgBindingInterfaceImpl*)iface;
    ULONG refCount = InterlockedDecrement(&This->ref);

    if (!refCount)
    {
       INetCfg_Release(This->pNCfg);
       CoTaskMemFree(This);
    }
    return refCount;
}

HRESULT
WINAPI
INetCfgBindingInterface_fnGetName(
    INetCfgBindingInterface *iface,
    LPWSTR *ppszwInterfaceName)
{
    INetCfgBindingInterfaceImpl *This = (INetCfgBindingInterfaceImpl*)iface;

    if (!ppszwInterfaceName)
        return E_POINTER;

    return GetBindingInterfaceName(This->pUpper, This->pLower, ppszwInterfaceName);
}

HRESULT
WINAPI
INetCfgBindingInterface_fnGetUpperComponent(
    INetCfgBindingInterface *iface,
    INetCfgComponent **ppnccItem)
{
    INetCfgBindingInterfaceImpl *This = (INetCfgBindingInterfaceImpl*)iface;

    return INetCfgComponent_Constructor(NULL, &IID_INetCfgComponent, (LPVOID *)ppnccItem, This->pUpper, This->pNCfg);
}

HRESULT
WINAPI
INetCfgBindingInterface_fnGetLowerComponent(
    INetCfgBindingInterface *iface,
    INetCfgComponent **ppnccItem)
{
    INetCfgBindingInterfaceImpl *This = (INetCfgBindingInterfaceImpl*)iface;

    return INetCfgComponent_Constructor(NULL, &IID_INetCfgComponent, (LPVOID *)ppnccItem, This->pLower, This->pNCfg);
}

static const INetCfgBindingInterfaceVtbl vt_NetCfgBindingInterface =
{
    INetCfgBindingInterface_fnQueryInterface,
    INetCfgBindingInterface_fnAddRef,
    INetCfgBindingInterface_fnRelease,
    INetCfgBindingInterface_fnGetName,
    INetCfgBindingInterface_fnGetUpperComponent,
    INetCfgBindingInterface_fnGetLowerComponent,
};

HRESULT
WINAPI
INetCfgBindingInterface_Constructor(
    IUnknown *pUnkOuter,
    REFIID riid,
    LPVOID *ppv,
    NetCfgComponentItem *pUpper,
    NetCfgComponentItem *pLower,
    INetCfg *pNCfg)
{
    INetCfgBindingInterfaceImpl *This;
    HRESULT hr;

    if (!ppv)
        return E_POINTER;

    This = (INetCfgBindingInterfaceImpl *)CoTaskMemAlloc(sizeof(INetCfgBindingInterfaceImpl));
    if (!This)
        return E_OUTOFMEMORY;

    This->ref = 1;
    This->lpVtbl = (const INetCfgBindingInterface*)&vt_NetCfgBindingInterface;
    This->pUpper = pUpper;
    This->pLower = pLower;
    This->pNCfg = pNCfg;
    INetCfg_AddRef(pNCfg);

    hr = INetCfgBindingInterface_QueryInterface((INetCfgBindingInterface*)This, riid, ppv);
    INetCfgBindingInterface_Release((INetCfgBindingInterface*)This);
    return hr;
}


/***************************************************************
 * IEnumNetCfgBindingInterface
 */

HRESULT
WINAPI
IEnumNetCfgBindingInterface_fnQueryInterface(
    IEnumNetCfgBindingInterface *iface,
    REFIID iid,
    LPVOID *ppvObj)
{
    IEnumNetCfgBindingInterfaceImpl *This = (IEnumNetCfgBindingInterfaceImpl*)iface;
    *ppvObj = NULL;

    if (IsEqualIID (iid, &IID_IUnknown) ||
        IsEqualIID (iid, &IID_IEnumNetCfgBindingInterface))
    {
        *ppvObj = This;
        IEnumNetCfgBindingInterface_AddRef(iface);
        return S_OK;
    }

    return E_NOINTERFACE;
}


ULONG
WINAPI
IEnumNetCfgBindingInterface_fnAddRef(
    IEnumNetCfgBindingInterface *iface)
{
    IEnumNetCfgBindingInterfaceImpl *This = (IEnumNetCfgBindingInterfaceImpl*)iface;
    ULONG refCount = InterlockedIncrement(&This->ref);

    return refCount;
}

ULONG
WINAPI
IEnumNetCfgBindingInterface_fnRelease(
    IEnumNetCfgBindingInterface *iface)
{
    IEnumNetCfgBindingInterfaceImpl *This = (IEnumNetCfgBindingInterfaceImpl*)iface;
    ULONG refCount = InterlockedDecrement(&This->ref);

    if (!refCount)
    {
        INetCfgBindingPath_Release(This->pPath);
        CoTaskMemFree(This);
    }
    return refCount;
}

HRESULT
WINAPI
IEnumNetCfgBindingInterface_fnNext(
    IEnumNetCfgBindingInterface *iface,
    ULONG celt,
    INetCfgBindingInterface **rgelt,
    ULONG *pceltFetched)
{
    IEnumNetCfgBindingInterfaceImpl *This = (IEnumNetCfgBindingInterfaceImpl*)iface;
    ULONG ulFetched;
    HRESULT hr = S_OK;

    if (!rgelt)
        return E_POINTER;

    ZeroMemory(rgelt, celt * sizeof(*rgelt));
    for (ulFetched = 0; ulFetched < celt; ulFetched++)
    {
        hr = GetBindingPathInterface(This->pPath, This->ulCurrent, &rgelt[ulFetched]);
        if (hr != S_OK)
            break;
        This->ulCurrent++;
    }

    if (FAILED(hr))
    {
        This->ulCurrent -= ulFetched;
        while (ulFetched > 0)
        {
            ulFetched--;
            INetCfgBindingInterface_Release(rgelt[ulFetched]);
            rgelt[ulFetched] = NULL;
        }
    }
    if (pceltFetched)
        *pceltFetched = ulFetched;
    return hr;
}

HRESULT
WINAPI
IEnumNetCfgBindingInterface_fnSkip(
    IEnumNetCfgBindingInterface *iface,
    ULONG celt)
{
    IEnumNetCfgBindingInterfaceImpl *This = (IEnumNetCfgBindingInterfaceImpl*)iface;
    ULONG ulDepth;
    HRESULT hr;

    hr = INetCfgBindingPath_GetDepth(This->pPath, &ulDepth);
    if (FAILED(hr))
        return hr;

    if (celt > ulDepth - 1 - This->ulCurrent)
    {
        This->ulCurrent = ulDepth - 1;
        return S_FALSE;
    }
    This->ulCurrent += celt;
    return S_OK;
}

HRESULT
WINAPI
IEnumNetCfgBindingInterface_fnReset(
    IEnumNetCfgBindingInterface *iface)
{
    IEnumNetCfgBindingInterfaceImpl *This = (IEnumNetCfgBindingInterfaceImpl*)iface;

    This->ulCurrent = 0;
    return S_OK;
}

HRESULT
WINAPI
IEnumNetCfgBindingInterface_fnClone(
    IEnumNetCfgBindingInterface *iface,
    IEnumNetCfgBindingInterface **ppenum)
{
    return E_NOTIMPL;
}

static const IEnumNetCfgBindingInterfaceVtbl vt_EnumNetCfgBindingInterface =
{
    IEnumNetCfgBindingInterface_fnQueryInterface,
    IEnumNetCfgBindingInterface_fnAddRef,
    IEnumNetCfgBindingInterface_fnRelease,
    IEnumNetCfgBindingInterface_fnNext,
    IEnumNetCfgBindingInterface_fnSkip,
    IEnumNetCfgBindingInterface_fnReset,
    IEnumNetCfgBindingInterface_fnClone
};

HRESULT
WINAPI
IEnumNetCfgBindingInterface_Constructor(IUnknown *pUnkOuter, REFIID riid, LPVOID *ppv, INetCfgBindingPath *pPath)
{
    IEnumNetCfgBindingInterfaceImpl *This;
    HRESULT hr;

    if (!ppv)
        return E_POINTER;

    This = (IEnumNetCfgBindingInterfaceImpl *)CoTaskMemAlloc(sizeof(IEnumNetCfgBindingInterfaceImpl));
    if (!This)
        return E_OUTOFMEMORY;

    This->ref = 1;
    This->lpVtbl = (const IEnumNetCfgBindingInterface*)&vt_EnumNetCfgBindingInterface;
    This->pPath = pPath;
    This->ulCurrent = 0;
    INetCfgBindingPath_AddRef(pPath);

    hr = IEnumNetCfgBindingInterface_QueryInterface((IEnumNetCfgBindingInterface*)This, riid, ppv);
    IEnumNetCfgBindingInterface_Release((IEnumNetCfgBindingInterface*)This);
    return hr;
}
