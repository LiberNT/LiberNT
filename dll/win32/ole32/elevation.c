/*
 * PROJECT:     LiberNT OLE32
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Elevation moniker, activates a class with administrator rights
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <assert.h>
#include <stdarg.h>

#define COBJMACROS
#include "windef.h"
#include "winbase.h"
#include "winuser.h"
#include "winreg.h"
#include "objbase.h"
#include "wine/debug.h"
#include "moniker.h"

WINE_DEFAULT_DEBUG_CHANNEL(ole);

static const CLSID CLSID_ElevationMoniker = {0x00000348, 0x0000, 0x0000, {0xc0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x46}};

typedef enum
{
    ElevationAdministrator,
    ElevationHighest,
    ElevationLevels
} ELEVATION_LEVEL;

static const PCWSTR LevelNames[ElevationLevels] = {L"Administrator", L"Highest"};

typedef struct
{
    IMoniker IMoniker_iface;
    IClassActivator IClassActivator_iface;
    LONG References;
    ELEVATION_LEVEL Level;
} ELEVATION_MONIKER;

static ELEVATION_MONIKER *
FromMoniker(IMoniker *Interface)
{
    return CONTAINING_RECORD(Interface, ELEVATION_MONIKER, IMoniker_iface);
}

static ELEVATION_MONIKER *
FromActivator(IClassActivator *Interface)
{
    return CONTAINING_RECORD(Interface, ELEVATION_MONIKER, IClassActivator_iface);
}

/* Only a member of Administrators who runs with a filtered token has something higher than the own token */
static HRESULT
CheckLevel(ELEVATION_LEVEL Level)
{
    TOKEN_ELEVATION Elevation = {0};
    TOKEN_ELEVATION_TYPE Type = TokenElevationTypeDefault;
    HANDLE Token;
    DWORD Size;
    BOOL Success;

    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &Token))
        return HRESULT_FROM_WIN32(GetLastError());
    Success = GetTokenInformation(Token, TokenElevation, &Elevation, sizeof(Elevation), &Size) &&
              GetTokenInformation(Token, TokenElevationType, &Type, sizeof(Type), &Size);
    CloseHandle(Token);
    if (!Success)
        return E_ACCESSDENIED;
    if (Elevation.TokenIsElevated || (Level == ElevationHighest && Type == TokenElevationTypeDefault))
        return S_OK;
    /* TODO: ask the user and start the server with the administrator token, until then the request is refused */
    FIXME("no consent prompt for a caller without administrator rights\n");
    return E_ACCESSDENIED;
}

/* A server that is not registered for use inside a process is none that is missing there */
static BOOL
MustLoadServer(REFCLSID Class)
{
    WCHAR Key[ARRAYSIZE(L"CLSID\\{00000000-0000-0000-0000-000000000000}\\InprocServer32")] = L"CLSID\\";
    WCHAR Path[MAX_PATH];
    DWORD Size = sizeof(Path);

    StringFromGUID2(Class, Key + wcslen(Key), 39);
    wcscat(Key, L"\\InprocServer32");
    return !RegGetValueW(HKEY_CLASSES_ROOT, Key, NULL, RRF_RT_REG_SZ, NULL, Path, &Size) && !GetModuleHandleW(Path);
}

static HRESULT WINAPI
Activator_QueryInterface(IClassActivator *Interface, REFIID Id, void **Object)
{
    if (!Object)
        return E_POINTER;
    *Object = NULL;
    if (!IsEqualIID(Id, &IID_IUnknown) && !IsEqualIID(Id, &IID_IClassActivator))
        return E_NOINTERFACE;
    IClassActivator_AddRef(Interface);
    *Object = Interface;
    return S_OK;
}

static ULONG WINAPI
Activator_AddRef(IClassActivator *Interface)
{
    return IMoniker_AddRef(&FromActivator(Interface)->IMoniker_iface);
}

static ULONG WINAPI
Activator_Release(IClassActivator *Interface)
{
    return IMoniker_Release(&FromActivator(Interface)->IMoniker_iface);
}

static HRESULT WINAPI
Activator_GetClassObject(IClassActivator *Interface, REFCLSID Class, DWORD Context, LCID Locale, REFIID Id, void **Object)
{
    HRESULT hr;

    TRACE("%p, %s, %#lx, %lu, %s, %p\n", Interface, debugstr_guid(Class), Context, Locale, debugstr_guid(Id), Object);

    if (!Object)
        return E_POINTER;
    *Object = NULL;
    hr = CheckLevel(FromActivator(Interface)->Level);
    if (FAILED(hr))
        return hr;
    /* No server is loaded into the calling process to get administrator rights, one that is there already is used */
    if ((Context & CLSCTX_INPROC_SERVER) && MustLoadServer(Class))
        return CO_E_ELEVATION_DISABLED;
    return CoGetClassObject(Class, Context, NULL, Id, Object);
}

static const IClassActivatorVtbl ActivatorVtbl =
{
    Activator_QueryInterface,
    Activator_AddRef,
    Activator_Release,
    Activator_GetClassObject
};

static HRESULT WINAPI
Moniker_QueryInterface(IMoniker *Interface, REFIID Id, void **Object)
{
    if (!Object)
        return E_POINTER;
    *Object = NULL;
    if (!IsEqualIID(Id, &IID_IUnknown) && !IsEqualIID(Id, &IID_IPersist) &&
        !IsEqualIID(Id, &IID_IPersistStream) && !IsEqualIID(Id, &IID_IMoniker))
        return E_NOINTERFACE;
    IMoniker_AddRef(Interface);
    *Object = Interface;
    return S_OK;
}

static ULONG WINAPI
Moniker_AddRef(IMoniker *Interface)
{
    LONG References = InterlockedIncrement(&FromMoniker(Interface)->References);

    assert(References > 1);
    return References;
}

static ULONG WINAPI
Moniker_Release(IMoniker *Interface)
{
    ELEVATION_MONIKER *Moniker = FromMoniker(Interface);
    LONG References = InterlockedDecrement(&Moniker->References);

    assert(References >= 0);
    if (!References)
        free(Moniker);
    return References;
}

static HRESULT WINAPI
Moniker_GetClassID(IMoniker *Interface, CLSID *Class)
{
    if (!Class)
        return E_POINTER;
    *Class = CLSID_ElevationMoniker;
    return S_OK;
}

static HRESULT WINAPI
Moniker_IsDirty(IMoniker *Interface)
{
    return S_FALSE;
}

/* TODO: an elevation moniker cannot be saved to a stream */
static HRESULT WINAPI
Moniker_Load(IMoniker *Interface, IStream *Stream)
{
    FIXME("%p, %p\n", Interface, Stream);
    return E_NOTIMPL;
}

static HRESULT WINAPI
Moniker_Save(IMoniker *Interface, IStream *Stream, BOOL ClearDirty)
{
    FIXME("%p, %p, %d\n", Interface, Stream, ClearDirty);
    return E_NOTIMPL;
}

static HRESULT WINAPI
Moniker_GetSizeMax(IMoniker *Interface, ULARGE_INTEGER *Size)
{
    FIXME("%p, %p\n", Interface, Size);
    return E_NOTIMPL;
}

static HRESULT WINAPI
Moniker_BindToObject(IMoniker *Interface, IBindCtx *Context, IMoniker *Left, REFIID Id, void **Object)
{
    TRACE("%p, %p, %p, %s, %p\n", Interface, Context, Left, debugstr_guid(Id), Object);

    if (!Object)
        return E_POINTER;
    *Object = NULL;
    if (!IsEqualIID(Id, &IID_IClassActivator))
        return E_NOINTERFACE;
    IMoniker_AddRef(Interface);
    *Object = &FromMoniker(Interface)->IClassActivator_iface;
    return S_OK;
}

static HRESULT WINAPI
Moniker_BindToStorage(IMoniker *Interface, IBindCtx *Context, IMoniker *Left, REFIID Id, void **Object)
{
    if (!Object)
        return E_POINTER;
    *Object = NULL;
    return MK_E_NOSTORAGE;
}

static HRESULT WINAPI
Moniker_Reduce(IMoniker *Interface, IBindCtx *Context, DWORD HowFar, IMoniker **Left, IMoniker **Reduced)
{
    if (!Reduced)
        return E_POINTER;
    IMoniker_AddRef(Interface);
    *Reduced = Interface;
    return MK_S_REDUCED_TO_SELF;
}

static HRESULT WINAPI
Moniker_ComposeWith(IMoniker *Interface, IMoniker *Right, BOOL OnlyIfNotGeneric, IMoniker **Composite)
{
    if (!Composite || !Right)
        return E_POINTER;
    *Composite = NULL;
    return OnlyIfNotGeneric ? MK_E_NEEDGENERIC : CreateGenericComposite(Interface, Right, Composite);
}

static HRESULT WINAPI
Moniker_Enum(IMoniker *Interface, BOOL Forward, IEnumMoniker **Enum)
{
    if (!Enum)
        return E_POINTER;
    *Enum = NULL;
    return S_OK;
}

static HRESULT WINAPI
Moniker_IsEqual(IMoniker *Interface, IMoniker *Other)
{
    if (!Other)
        return E_INVALIDARG;
    if (Other->lpVtbl != Interface->lpVtbl)
        return S_FALSE;
    return FromMoniker(Interface)->Level == FromMoniker(Other)->Level ? S_OK : S_FALSE;
}

static HRESULT WINAPI
Moniker_Hash(IMoniker *Interface, DWORD *Hash)
{
    if (!Hash)
        return E_POINTER;
    *Hash = CLSID_ElevationMoniker.Data1 + FromMoniker(Interface)->Level;
    return S_OK;
}

static HRESULT WINAPI
Moniker_IsRunning(IMoniker *Interface, IBindCtx *Context, IMoniker *Left, IMoniker *Running)
{
    return S_FALSE;
}

static HRESULT WINAPI
Moniker_GetTimeOfLastChange(IMoniker *Interface, IBindCtx *Context, IMoniker *Left, FILETIME *Time)
{
    return MK_E_UNAVAILABLE;
}

static HRESULT WINAPI
Moniker_Inverse(IMoniker *Interface, IMoniker **Inverse)
{
    if (!Inverse)
        return E_POINTER;
    return CreateAntiMoniker(Inverse);
}

static HRESULT WINAPI
Moniker_CommonPrefixWith(IMoniker *Interface, IMoniker *Other, IMoniker **Prefix)
{
    if (!Prefix || !Other)
        return E_POINTER;
    *Prefix = NULL;
    if (IMoniker_IsEqual(Interface, Other) != S_OK)
        return MK_E_NOPREFIX;
    IMoniker_AddRef(Interface);
    *Prefix = Interface;
    return MK_S_US;
}

static HRESULT WINAPI
Moniker_RelativePathTo(IMoniker *Interface, IMoniker *Other, IMoniker **Path)
{
    if (!Path || !Other)
        return E_POINTER;
    *Path = Other;
    IMoniker_AddRef(Other);
    return MK_S_HIM;
}

static HRESULT WINAPI
Moniker_GetDisplayName(IMoniker *Interface, IBindCtx *Context, IMoniker *Left, LPOLESTR *Name)
{
    PCWSTR Level = LevelNames[FromMoniker(Interface)->Level];
    SIZE_T Size = sizeof(ELEVATION_PREFIX) + (wcslen(Level) + 1) * sizeof(WCHAR);

    if (!Name)
        return E_POINTER;
    *Name = CoTaskMemAlloc(Size);
    if (!*Name)
        return E_OUTOFMEMORY;
    wcscpy(*Name, ELEVATION_PREFIX);
    wcscat(*Name, Level);
    wcscat(*Name, L"!");
    assert((wcslen(*Name) + 1) * sizeof(WCHAR) == Size);
    return S_OK;
}

static HRESULT WINAPI
Moniker_ParseDisplayName(IMoniker *Interface, IBindCtx *Context, IMoniker *Left, LPOLESTR Name, ULONG *Eaten, IMoniker **Parsed)
{
    return MkParseDisplayName(Context, Name, Eaten, Parsed);
}

static HRESULT WINAPI
Moniker_IsSystemMoniker(IMoniker *Interface, DWORD *Type)
{
    if (!Type)
        return E_POINTER;
    *Type = MKSYS_LUAMONIKER;
    return S_OK;
}

static const IMonikerVtbl MonikerVtbl =
{
    Moniker_QueryInterface,
    Moniker_AddRef,
    Moniker_Release,
    Moniker_GetClassID,
    Moniker_IsDirty,
    Moniker_Load,
    Moniker_Save,
    Moniker_GetSizeMax,
    Moniker_BindToObject,
    Moniker_BindToStorage,
    Moniker_Reduce,
    Moniker_ComposeWith,
    Moniker_Enum,
    Moniker_IsEqual,
    Moniker_Hash,
    Moniker_IsRunning,
    Moniker_GetTimeOfLastChange,
    Moniker_Inverse,
    Moniker_CommonPrefixWith,
    Moniker_RelativePathTo,
    Moniker_GetDisplayName,
    Moniker_ParseDisplayName,
    Moniker_IsSystemMoniker
};

/* When the text after the level is wrong, the caller still gets the moniker of the level and its length */
HRESULT
ElevationMoniker_Parse(IBindCtx *Context, PCWSTR Name, ULONG *Eaten, IMoniker **Parsed)
{
    PCWSTR At = Name + ELEVATION_PREFIX_LENGTH;
    ELEVATION_MONIKER *Moniker;
    IMoniker *Right = NULL;
    ULONG Level, Rest = 0;
    SIZE_T Length = 0;
    HRESULT hr;

    assert(!wcsnicmp(Name, ELEVATION_PREFIX, ELEVATION_PREFIX_LENGTH));

    *Eaten = 0;
    *Parsed = NULL;
    for (Level = 0; Level < ElevationLevels; ++Level)
    {
        Length = wcslen(LevelNames[Level]);
        if (!wcsnicmp(At, LevelNames[Level], Length) && (!At[Length] || At[Length] == '!'))
            break;
    }
    if (Level == ElevationLevels)
        return MK_E_SYNTAX;
    At += Length;
    if (*At)
        ++At;

    Moniker = malloc(sizeof(*Moniker));
    if (!Moniker)
        return E_OUTOFMEMORY;
    Moniker->IMoniker_iface.lpVtbl = &MonikerVtbl;
    Moniker->IClassActivator_iface.lpVtbl = &ActivatorVtbl;
    Moniker->References = 1;
    Moniker->Level = Level;

    *Eaten = At - Name;
    *Parsed = &Moniker->IMoniker_iface;
    if (!*At)
        return S_OK;

    hr = MkParseDisplayName(Context, At, &Rest, &Right);
    if (SUCCEEDED(hr))
        hr = CreateGenericComposite(&Moniker->IMoniker_iface, Right, Parsed);
    if (Right)
        IMoniker_Release(Right);
    if (FAILED(hr))
    {
        *Parsed = &Moniker->IMoniker_iface;
        return hr;
    }
    IMoniker_Release(&Moniker->IMoniker_iface);
    *Eaten += Rest;
    return hr;
}
