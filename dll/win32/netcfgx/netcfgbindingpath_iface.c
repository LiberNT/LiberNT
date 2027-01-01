#include "precomp.h"

typedef struct
{
    const INetCfgBindingPath *lpVtbl;
    LONG ref;
    INetCfg *pNCfg;
    BINDING_PATH Path;
} INetCfgBindingPathImpl;

typedef struct
{
    const IEnumNetCfgBindingPath *lpVtbl;
    LONG ref;
    INetCfg *pNCfg;
    BINDING_PATH *pHead;
    BINDING_PATH *pCurrent;
} IEnumNetCfgBindingPathImpl;

/* The name of the interface that both comma separated lists contain */
static
BOOL
FindCommonInterface(
    PCWSTR pszUpperList,
    PCWSTR pszLowerList,
    PCWSTR *ppszName,
    PULONG pulLength)
{
    PCWSTR pszUpper, pszLower;
    SIZE_T UpperLength, LowerLength;

    if (!pszUpperList || !pszLowerList)
        return FALSE;

    for (pszUpper = pszUpperList; *pszUpper; pszUpper += UpperLength)
    {
        pszUpper += wcsspn(pszUpper, L", ");
        UpperLength = wcscspn(pszUpper, L", ");
        for (pszLower = pszLowerList; UpperLength && *pszLower; pszLower += LowerLength)
        {
            pszLower += wcsspn(pszLower, L", ");
            LowerLength = wcscspn(pszLower, L", ");
            if (LowerLength == UpperLength && !wcsncmp(pszUpper, pszLower, UpperLength))
            {
                if (ppszName)
                    *ppszName = pszLower;
                if (pulLength)
                    *pulLength = (ULONG)LowerLength;
                return TRUE;
            }
        }
    }

    return FALSE;
}

BOOL
IsInterfaceInRange(
    PCWSTR pszRange,
    PCWSTR pszName)
{
    return FindCommonInterface(pszName, pszRange, NULL, NULL);
}

static
BOOL
IsAdapter(
    const NetCfgComponentItem *pItem)
{
    return IsEqualGUID(&pItem->ClassGUID, &GUID_DEVCLASS_NET);
}

/* A lightweight filter binds to the adapters of its media types and nothing binds to it */
static
BOOL
FindBinding(
    const NetCfgComponentItem *pUpper,
    const NetCfgComponentItem *pLower,
    PCWSTR *ppszName,
    PULONG pulLength)
{
    if (IsAdapter(pUpper) || pLower->pszFilterMediaTypes)
        return FALSE;

    if (!pUpper->pszFilterMediaTypes)
        return FindCommonInterface(pUpper->pszLowerRange, pLower->pszUpperRange, ppszName, pulLength);

    if (!IsAdapter(pLower) || !pLower->pszUpperRange ||
        !FindCommonInterface(pUpper->pszFilterMediaTypes, pLower->pszLowerRange, NULL, NULL))
        return FALSE;

    if (ppszName)
        *ppszName = pLower->pszUpperRange;
    if (pulLength)
        *pulLength = (ULONG)wcscspn(pLower->pszUpperRange, L", ");
    return TRUE;
}

HRESULT
GetBindingInterfaceName(
    const NetCfgComponentItem *pUpper,
    const NetCfgComponentItem *pLower,
    LPWSTR *ppszName)
{
    PCWSTR pszName;
    ULONG ulLength;

    *ppszName = NULL;
    if (!FindBinding(pUpper, pLower, &pszName, &ulLength))
        return E_UNEXPECTED;

    *ppszName = CoTaskMemAlloc((ulLength + 1) * sizeof(WCHAR));
    if (!*ppszName)
        return E_OUTOFMEMORY;

    CopyMemory(*ppszName, pszName, ulLength * sizeof(WCHAR));
    (*ppszName)[ulLength] = UNICODE_NULL;
    return S_OK;
}

HRESULT
GetBindingPathInterface(
    INetCfgBindingPath *iface,
    ULONG ulIndex,
    INetCfgBindingInterface **ppInterface)
{
    INetCfgBindingPathImpl *This = (INetCfgBindingPathImpl*)iface;

    if (ulIndex + 1 >= This->Path.ulDepth)
        return S_FALSE;

    return INetCfgBindingInterface_Constructor(NULL, &IID_INetCfgBindingInterface, (LPVOID *)ppInterface,
                                               This->Path.pItems[ulIndex], This->Path.pItems[ulIndex + 1], This->pNCfg);
}

static
VOID
FreeBindingPaths(
    IEnumNetCfgBindingPathImpl *This)
{
    BINDING_PATH *pPath;

    while ((pPath = This->pHead) != NULL)
    {
        This->pHead = pPath->pNext;
        CoTaskMemFree(pPath);
    }
}

static
BOOL
PathContains(
    const BINDING_PATH *pPath,
    const NetCfgComponentItem *pItem)
{
    ULONG i;

    for (i = 0; i < pPath->ulDepth; i++)
    {
        if (pPath->pItems[i] == pItem)
            return TRUE;
    }
    return FALSE;
}

/* Extends the path down to every adapter it reaches and keeps those that contain the component */
static
HRESULT
AddBindingPaths(
    IEnumNetCfgBindingPathImpl *This,
    const NetCfgComponentItem *pComponent,
    BINDING_PATH *pPath)
{
    INetCfgImpl *pNetCfg = (INetCfgImpl *)This->pNCfg;
    NetCfgComponentItem *Lists[] = { pNetCfg->pNet, pNetCfg->pProtocol, pNetCfg->pClient, pNetCfg->pService };
    NetCfgComponentItem *pItem;
    BINDING_PATH *pNew;
    HRESULT hr = S_OK;
    ULONG i;

    assert(pPath->ulDepth > 0 && pPath->ulDepth <= MAX_BINDING_DEPTH);

    if (IsAdapter(pPath->pItems[pPath->ulDepth - 1]))
    {
        if (pPath->ulDepth < 2 || !PathContains(pPath, pComponent))
            return S_OK;

        pNew = CoTaskMemAlloc(sizeof(BINDING_PATH));
        if (!pNew)
            return E_OUTOFMEMORY;

        *pNew = *pPath;
        pNew->pNext = NULL;
        if (This->pCurrent)
            This->pCurrent->pNext = pNew;
        else
            This->pHead = pNew;
        This->pCurrent = pNew;
        return S_OK;
    }

    if (pPath->ulDepth == MAX_BINDING_DEPTH)
        return S_OK;

    for (i = 0; i < ARRAYSIZE(Lists); i++)
    {
        for (pItem = Lists[i]; pItem && SUCCEEDED(hr); pItem = pItem->pNext)
        {
            if (PathContains(pPath, pItem) || !FindBinding(pPath->pItems[pPath->ulDepth - 1], pItem, NULL, NULL))
                continue;

            pPath->pItems[pPath->ulDepth++] = pItem;
            hr = AddBindingPaths(This, pComponent, pPath);
            pPath->ulDepth--;
        }
    }

    return hr;
}


/***************************************************************
 * INetCfgBindingPath
 */

HRESULT
WINAPI
INetCfgBindingPath_fnQueryInterface(
    INetCfgBindingPath *iface,
    REFIID iid,
    LPVOID *ppvObj)
{
    INetCfgBindingPathImpl *This = (INetCfgBindingPathImpl*)iface;
    *ppvObj = NULL;

    if (IsEqualIID (iid, &IID_IUnknown) ||
        IsEqualIID (iid, &IID_INetCfgBindingPath))
    {
        *ppvObj = This;
        INetCfgBindingPath_AddRef(iface);
        return S_OK;
    }

    return E_NOINTERFACE;
}

ULONG
WINAPI
INetCfgBindingPath_fnAddRef(
    INetCfgBindingPath * iface)
{
    INetCfgBindingPathImpl * This = (INetCfgBindingPathImpl*)iface;
    ULONG refCount = InterlockedIncrement(&This->ref);

    return refCount;
}

ULONG
WINAPI
INetCfgBindingPath_fnRelease(
    INetCfgBindingPath *iface)
{
    INetCfgBindingPathImpl *This = (INetCfgBindingPathImpl*)iface;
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
INetCfgBindingPath_fnIsSamePathAs(
    INetCfgBindingPath *iface,
    INetCfgBindingPath *pPath)
{
    LPWSTR pszToken = NULL, pszOther = NULL;
    HRESULT hr;

    if (!pPath)
        return E_POINTER;

    hr = INetCfgBindingPath_GetPathToken(iface, &pszToken);
    if (SUCCEEDED(hr))
        hr = INetCfgBindingPath_GetPathToken(pPath, &pszOther);
    if (SUCCEEDED(hr))
        hr = _wcsicmp(pszToken, pszOther) ? S_FALSE : S_OK;

    CoTaskMemFree(pszToken);
    CoTaskMemFree(pszOther);
    return hr;
}

HRESULT
WINAPI
INetCfgBindingPath_fnIsSubPathOf(
    INetCfgBindingPath *iface,
    INetCfgBindingPath *pPath)
{
    return E_NOTIMPL;
}

HRESULT
WINAPI
INetCfgBindingPath_fnIsEnabled(
    INetCfgBindingPath *iface)
{
    /* TODO: disabled binding paths, every path is enabled */
    return S_OK;
}

HRESULT
WINAPI
INetCfgBindingPath_fnEnable(
    INetCfgBindingPath *iface,
    BOOL fEnable)
{
    return E_NOTIMPL;
}

HRESULT
WINAPI
INetCfgBindingPath_fnGetPathToken(
    INetCfgBindingPath *iface,
    LPWSTR *ppszwPathToken)
{
    INetCfgBindingPathImpl *This = (INetCfgBindingPathImpl*)iface;
    PCWSTR pszNames[MAX_BINDING_DEPTH];
    SIZE_T Length = 1;
    ULONG i;

    if (!ppszwPathToken)
        return E_POINTER;

    for (i = 0; i < This->Path.ulDepth; i++)
    {
        pszNames[i] = IsAdapter(This->Path.pItems[i]) ? This->Path.pItems[i]->szNodeId : This->Path.pItems[i]->szId;
        if (!pszNames[i])
            pszNames[i] = L"";
        Length += wcslen(pszNames[i]) + 2;
    }

    *ppszwPathToken = CoTaskMemAlloc(Length * sizeof(WCHAR));
    if (!*ppszwPathToken)
        return E_OUTOFMEMORY;

    (*ppszwPathToken)[0] = UNICODE_NULL;
    for (i = 0; i < This->Path.ulDepth; i++)
    {
        if (i)
            wcscat(*ppszwPathToken, L"->");
        wcscat(*ppszwPathToken, pszNames[i]);
    }
    return S_OK;
}

HRESULT
WINAPI
INetCfgBindingPath_fnGetOwner(
    INetCfgBindingPath *iface,
    INetCfgComponent **ppComponent)
{
    INetCfgBindingPathImpl *This = (INetCfgBindingPathImpl*)iface;

    return INetCfgComponent_Constructor(NULL, &IID_INetCfgComponent, (LPVOID *)ppComponent, This->Path.pItems[0], This->pNCfg);
}

HRESULT
WINAPI
INetCfgBindingPath_fnGetDepth(
    INetCfgBindingPath *iface,
    ULONG *pcInterfaces)
{
    INetCfgBindingPathImpl *This = (INetCfgBindingPathImpl*)iface;

    if (!pcInterfaces)
        return E_POINTER;

    *pcInterfaces = This->Path.ulDepth;
    return S_OK;
}

HRESULT
WINAPI
INetCfgBindingPath_fnEnumBindingInterfaces(
    INetCfgBindingPath *iface,
    IEnumNetCfgBindingInterface **ppenumInterface)
{
    return IEnumNetCfgBindingInterface_Constructor(NULL, &IID_IEnumNetCfgBindingInterface, (LPVOID *)ppenumInterface, iface);
}

static const INetCfgBindingPathVtbl vt_NetCfgBindingPath =
{
    INetCfgBindingPath_fnQueryInterface,
    INetCfgBindingPath_fnAddRef,
    INetCfgBindingPath_fnRelease,
    INetCfgBindingPath_fnIsSamePathAs,
    INetCfgBindingPath_fnIsSubPathOf,
    INetCfgBindingPath_fnIsEnabled,
    INetCfgBindingPath_fnEnable,
    INetCfgBindingPath_fnGetPathToken,
    INetCfgBindingPath_fnGetOwner,
    INetCfgBindingPath_fnGetDepth,
    INetCfgBindingPath_fnEnumBindingInterfaces,
};

HRESULT
WINAPI
INetCfgBindingPath_Constructor(
    IUnknown *pUnkOuter,
    REFIID riid,
    LPVOID *ppv,
    const BINDING_PATH *pPath,
    INetCfg *pNCfg)
{
    INetCfgBindingPathImpl *This;
    HRESULT hr;

    if (!ppv)
        return E_POINTER;

    This = (INetCfgBindingPathImpl *)CoTaskMemAlloc(sizeof(INetCfgBindingPathImpl));
    if (!This)
        return E_OUTOFMEMORY;

    This->ref = 1;
    This->lpVtbl = (const INetCfgBindingPath*)&vt_NetCfgBindingPath;

    This->Path = *pPath;
    This->pNCfg = pNCfg;
    INetCfg_AddRef(pNCfg);

    hr = INetCfgBindingPath_QueryInterface((INetCfgBindingPath*)This, riid, ppv);
    INetCfgBindingPath_Release((INetCfgBindingPath*)This);
    return hr;
}


/***************************************************************
 * IEnumNetCfgBindingPath
 */

HRESULT
WINAPI
IEnumNetCfgBindingPath_fnQueryInterface(
    IEnumNetCfgBindingPath *iface,
    REFIID iid,
    LPVOID *ppvObj)
{
    IEnumNetCfgBindingPathImpl *This = (IEnumNetCfgBindingPathImpl*)iface;
    *ppvObj = NULL;

    if (IsEqualIID (iid, &IID_IUnknown) ||
        IsEqualIID (iid, &IID_IEnumNetCfgBindingPath))
    {
        *ppvObj = This;
        IEnumNetCfgBindingPath_AddRef(iface);
        return S_OK;
    }

    return E_NOINTERFACE;
}


ULONG
WINAPI
IEnumNetCfgBindingPath_fnAddRef(
    IEnumNetCfgBindingPath *iface)
{
    IEnumNetCfgBindingPathImpl *This = (IEnumNetCfgBindingPathImpl*)iface;
    ULONG refCount = InterlockedIncrement(&This->ref);

    return refCount;
}

ULONG
WINAPI
IEnumNetCfgBindingPath_fnRelease(
    IEnumNetCfgBindingPath *iface)
{
    IEnumNetCfgBindingPathImpl *This = (IEnumNetCfgBindingPathImpl*)iface;
    ULONG refCount = InterlockedDecrement(&This->ref);

    if (!refCount)
    {
        FreeBindingPaths(This);
        INetCfg_Release(This->pNCfg);
        CoTaskMemFree(This);
    }
    return refCount;
}

HRESULT
WINAPI
IEnumNetCfgBindingPath_fnNext(
    IEnumNetCfgBindingPath *iface,
    ULONG celt,
    INetCfgBindingPath **rgelt,
    ULONG *pceltFetched)
{
    IEnumNetCfgBindingPathImpl *This = (IEnumNetCfgBindingPathImpl*)iface;
    BINDING_PATH *pStart = This->pCurrent;
    ULONG ulFetched;
    HRESULT hr = S_OK;

    if (!rgelt)
        return E_POINTER;

    ZeroMemory(rgelt, celt * sizeof(*rgelt));
    for (ulFetched = 0; ulFetched < celt; ulFetched++)
    {
        hr = This->pCurrent ? INetCfgBindingPath_Constructor(NULL, &IID_INetCfgBindingPath, (LPVOID *)&rgelt[ulFetched],
                                                             This->pCurrent, This->pNCfg) : S_FALSE;
        if (hr != S_OK)
            break;
        This->pCurrent = This->pCurrent->pNext;
    }

    if (FAILED(hr))
    {
        This->pCurrent = pStart;
        while (ulFetched > 0)
        {
            ulFetched--;
            INetCfgBindingPath_Release(rgelt[ulFetched]);
            rgelt[ulFetched] = NULL;
        }
    }
    if (pceltFetched)
        *pceltFetched = ulFetched;
    return hr;
}

HRESULT
WINAPI
IEnumNetCfgBindingPath_fnSkip(
    IEnumNetCfgBindingPath *iface,
    ULONG celt)
{
    IEnumNetCfgBindingPathImpl *This = (IEnumNetCfgBindingPathImpl*)iface;

    for (; celt > 0 && This->pCurrent; celt--)
        This->pCurrent = This->pCurrent->pNext;

    return celt ? S_FALSE : S_OK;
}

HRESULT
WINAPI
IEnumNetCfgBindingPath_fnReset(
    IEnumNetCfgBindingPath *iface)
{
    IEnumNetCfgBindingPathImpl *This = (IEnumNetCfgBindingPathImpl*)iface;

    This->pCurrent = This->pHead;
    return S_OK;
}

HRESULT
WINAPI
IEnumNetCfgBindingPath_fnClone(
    IEnumNetCfgBindingPath *iface,
    IEnumNetCfgBindingPath **ppenum)
{
    return E_NOTIMPL;
}

static const IEnumNetCfgBindingPathVtbl vt_EnumNetCfgBindingPath =
{
    IEnumNetCfgBindingPath_fnQueryInterface,
    IEnumNetCfgBindingPath_fnAddRef,
    IEnumNetCfgBindingPath_fnRelease,
    IEnumNetCfgBindingPath_fnNext,
    IEnumNetCfgBindingPath_fnSkip,
    IEnumNetCfgBindingPath_fnReset,
    IEnumNetCfgBindingPath_fnClone
};

HRESULT
WINAPI
IEnumNetCfgBindingPath_Constructor(
    IUnknown *pUnkOuter,
    REFIID riid,
    LPVOID *ppv,
    DWORD dwFlags,
    NetCfgComponentItem *pItem,
    INetCfg *pNCfg)
{
    INetCfgImpl *pNetCfg = (INetCfgImpl *)pNCfg;
    NetCfgComponentItem *Lists[] = { pNetCfg->pClient, pNetCfg->pService, pNetCfg->pProtocol };
    IEnumNetCfgBindingPathImpl *This;
    NetCfgComponentItem *pOwner;
    BINDING_PATH Path;
    HRESULT hr = S_OK;
    ULONG i;

    if (!ppv)
        return E_POINTER;

    if (dwFlags != EBP_ABOVE && dwFlags != EBP_BELOW)
        return E_INVALIDARG;
    *ppv = NULL;

    This = (IEnumNetCfgBindingPathImpl *)CoTaskMemAlloc(sizeof(IEnumNetCfgBindingPathImpl));
    if (!This)
        return E_OUTOFMEMORY;

    This->ref = 1;
    This->lpVtbl = (const IEnumNetCfgBindingPath*)&vt_EnumNetCfgBindingPath;
    This->pHead = NULL;
    This->pCurrent = NULL;
    This->pNCfg = pNCfg;
    INetCfg_AddRef(pNCfg);

    Path.ulDepth = 1;
    if (dwFlags == EBP_BELOW)
    {
        Path.pItems[0] = pItem;
        hr = AddBindingPaths(This, pItem, &Path);
    }
    else
    {
        for (i = 0; i < ARRAYSIZE(Lists); i++)
        {
            for (pOwner = Lists[i]; pOwner && SUCCEEDED(hr); pOwner = pOwner->pNext)
            {
                Path.pItems[0] = pOwner;
                hr = AddBindingPaths(This, pItem, &Path);
            }
        }
    }
    assert(Path.ulDepth == 1);
    This->pCurrent = This->pHead;

    if (SUCCEEDED(hr))
        hr = IEnumNetCfgBindingPath_QueryInterface((IEnumNetCfgBindingPath*)This, riid, ppv);
    IEnumNetCfgBindingPath_Release((IEnumNetCfgBindingPath*)This);
    return hr;
}
