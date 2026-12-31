/*
 * PROJECT:     LiberNT OLE DB core components
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Root enumerator of the registered providers and enumerators
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS

#include "windef.h"
#include "winbase.h"
#include "winreg.h"
#include "ole2.h"
#include "msdadc.h"
#include "oledb.h"
#include "oledberr.h"

#include "oledb_private.h"
#include "rowset.h"

#include "wine/debug.h"

WINE_DEFAULT_DEBUG_CHANNEL(oledb);

#define SOURCE_TEXT_LENGTH 256
#define SOURCE_CLSID_LENGTH 39

typedef struct
{
    ISourcesRowset ISourcesRowset_iface;
    IParseDisplayName IParseDisplayName_iface;
    ISupportErrorInfo ISupportErrorInfo_iface;
    LONG References;
} ENUMERATOR;

enum
{
    SOURCE_NAME,
    SOURCE_PARSENAME,
    SOURCE_DESCRIPTION,
    SOURCE_TYPE,
    SOURCE_ISPARENT,
    SOURCE_CLSID
};

#define SOURCE_TEXT_FLAGS (DBCOLUMNFLAGS_MAYBENULL | DBCOLUMNFLAGS_WRITE)
#define SOURCE_FIXED_FLAGS (SOURCE_TEXT_FLAGS | DBCOLUMNFLAGS_ISFIXEDLENGTH)

static const ROWSET_COLUMN Columns[] =
{
    { L"SOURCES_NAME", 0, DBTYPE_WSTR, SOURCE_TEXT_LENGTH - 1, 0xff, SOURCE_TEXT_FLAGS },
    { L"SOURCES_PARSENAME", 0, DBTYPE_WSTR, SOURCE_TEXT_LENGTH - 1, 0xff, SOURCE_TEXT_FLAGS },
    { L"SOURCES_DESCRIPTION", 0, DBTYPE_WSTR, SOURCE_TEXT_LENGTH - 1, 0xff, SOURCE_TEXT_FLAGS },
    { L"SOURCES_TYPE", 0, DBTYPE_UI2, sizeof(USHORT), 0xff, SOURCE_FIXED_FLAGS },
    { L"SOURCES_ISPARENT", 0, DBTYPE_BOOL, sizeof(VARIANT_BOOL), 0xff, SOURCE_FIXED_FLAGS },
    { L"SOURCES_CLSID", 0, DBTYPE_WSTR, SOURCE_TEXT_LENGTH - 1, 0xff, SOURCE_TEXT_FLAGS },
};

static ENUMERATOR *impl_from_ISourcesRowset(ISourcesRowset *iface)
{
    return CONTAINING_RECORD(iface, ENUMERATOR, ISourcesRowset_iface);
}

static ENUMERATOR *impl_from_IParseDisplayName(IParseDisplayName *iface)
{
    return CONTAINING_RECORD(iface, ENUMERATOR, IParseDisplayName_iface);
}

static ENUMERATOR *impl_from_ISupportErrorInfo(ISupportErrorInfo *iface)
{
    return CONTAINING_RECORD(iface, ENUMERATOR, ISupportErrorInfo_iface);
}

static void ReadText(HKEY Key, const WCHAR *SubKey, WCHAR *Text)
{
    DWORD Size = SOURCE_TEXT_LENGTH * sizeof(WCHAR);

    Text[0] = UNICODE_NULL;
    RegGetValueW(Key, SubKey, NULL, RRF_RT_REG_SZ | RRF_ZEROONFAILURE, NULL, Text, &Size);
}

static BOOL HasKey(HKEY Key, const WCHAR *SubKey)
{
    HKEY Opened;

    if (RegOpenKeyExW(Key, SubKey, 0, KEY_READ, &Opened) != ERROR_SUCCESS)
        return FALSE;
    RegCloseKey(Opened);
    return TRUE;
}

static HRESULT AddSource(ROWSET *Rowset, HKEY Key, const WCHAR *Clsid, const WCHAR *SubKey, USHORT Type)
{
    WCHAR Name[SOURCE_TEXT_LENGTH], Description[SOURCE_TEXT_LENGTH];
    ROWSET_CELL *Cells;

    if (!HasKey(Key, SubKey))
        return S_OK;
    ReadText(Key, NULL, Name);
    ReadText(Key, SubKey, Description);
    Cells = add_rowset_row(Rowset);
    if (!Cells || !set_rowset_text(&Cells[SOURCE_NAME], Name) ||
        !set_rowset_text(&Cells[SOURCE_PARSENAME], Clsid) ||
        !set_rowset_text(&Cells[SOURCE_DESCRIPTION], Description) ||
        !set_rowset_text(&Cells[SOURCE_CLSID], Clsid))
    {
        return E_OUTOFMEMORY;
    }
    Cells[SOURCE_TYPE].Present = TRUE;
    Cells[SOURCE_TYPE].Short = Type;
    Cells[SOURCE_ISPARENT].Present = TRUE;
    Cells[SOURCE_ISPARENT].Bool = VARIANT_FALSE;
    return S_OK;
}

static HRESULT ReadSources(ROWSET *Rowset)
{
    HRESULT Status = S_OK;
    HKEY Classes, Key;
    DWORD Index;

    if (RegOpenKeyExW(HKEY_CLASSES_ROOT, L"CLSID", 0, KEY_READ, &Classes) != ERROR_SUCCESS)
        return S_OK;
    for (Index = 0; SUCCEEDED(Status); Index++)
    {
        WCHAR Clsid[SOURCE_CLSID_LENGTH];
        DWORD Length = ARRAY_SIZE(Clsid);
        LSTATUS Error = RegEnumKeyExW(Classes, Index, Clsid, &Length, NULL, NULL, NULL, NULL);

        if (Error == ERROR_MORE_DATA)
            continue;
        if (Error != ERROR_SUCCESS)
            break;
        if (RegOpenKeyExW(Classes, Clsid, 0, KEY_READ, &Key) != ERROR_SUCCESS)
            continue;
        Status = AddSource(Rowset, Key, Clsid, L"OLE DB Provider", DBSOURCETYPE_DATASOURCE);
        if (SUCCEEDED(Status))
            Status = AddSource(Rowset, Key, Clsid, L"OLE DB Enumerator", DBSOURCETYPE_ENUMERATOR);
        RegCloseKey(Key);
    }
    RegCloseKey(Classes);
    return Status;
}

static HRESULT Enumerator_QueryInterface(ENUMERATOR *Enumerator, REFIID Iid, void **Out)
{
    TRACE("(%p)->(%s, %p)\n", Enumerator, debugstr_guid(Iid), Out);

    if (!Out)
        return E_INVALIDARG;
    if (IsEqualIID(Iid, &IID_IUnknown) || IsEqualIID(Iid, &IID_ISourcesRowset))
        *Out = &Enumerator->ISourcesRowset_iface;
    else if (IsEqualIID(Iid, &IID_IParseDisplayName))
        *Out = &Enumerator->IParseDisplayName_iface;
    else if (IsEqualIID(Iid, &IID_ISupportErrorInfo))
        *Out = &Enumerator->ISupportErrorInfo_iface;
    else
    {
        *Out = NULL;
        return E_NOINTERFACE;
    }
    InterlockedIncrement(&Enumerator->References);
    return S_OK;
}

static ULONG Enumerator_Release(ENUMERATOR *Enumerator)
{
    ULONG References = InterlockedDecrement(&Enumerator->References);

    if (!References)
        free(Enumerator);
    return References;
}

#define DEFINE_UNKNOWN(prefix, type) \
static HRESULT WINAPI prefix##_QueryInterface(type *iface, REFIID riid, void **out) \
{ \
    return Enumerator_QueryInterface(impl_from_##type(iface), riid, out); \
} \
static ULONG WINAPI prefix##_AddRef(type *iface) \
{ \
    return InterlockedIncrement(&impl_from_##type(iface)->References); \
} \
static ULONG WINAPI prefix##_Release(type *iface) \
{ \
    return Enumerator_Release(impl_from_##type(iface)); \
}

DEFINE_UNKNOWN(sources, ISourcesRowset)
DEFINE_UNKNOWN(parse, IParseDisplayName)
DEFINE_UNKNOWN(enumerror, ISupportErrorInfo)

static HRESULT WINAPI sources_GetSourcesRowset(ISourcesRowset *iface, IUnknown *outer, REFIID riid, ULONG set_count,
                                               DBPROPSET sets[], IUnknown **out)
{
    ROWSET *Rowset;
    HRESULT Status, Result;

    TRACE("(%p)->(%p %s %lu %p %p)\n", iface, outer, debugstr_guid(riid), set_count, sets, out);

    if (!out)
        return E_INVALIDARG;
    *out = NULL;
    if (set_count && !sets)
        return E_INVALIDARG;
    if (outer)
        return DB_E_NOAGGREGATION;

    Status = create_rowset(NULL, Columns, ARRAY_SIZE(Columns), &Rowset);
    if (FAILED(Status))
        return Status;
    Status = Result = set_rowset_properties(Rowset, set_count, sets);
    if (SUCCEEDED(Status))
        Status = ReadSources(Rowset);
    if (FAILED(Status))
    {
        destroy_rowset(Rowset);
        return Status;
    }
    Status = finish_rowset(Rowset, riid, out);
    return FAILED(Status) ? Status : Result;
}

static const ISourcesRowsetVtbl sources_vtbl =
{
    sources_QueryInterface,
    sources_AddRef,
    sources_Release,
    sources_GetSourcesRowset
};

static HRESULT WINAPI parse_ParseDisplayName(IParseDisplayName *iface, IBindCtx *context, LPOLESTR name, ULONG *eaten,
                                             IMoniker **moniker)
{
    IUnknown *Source;
    HRESULT Status;
    CLSID Clsid;

    TRACE("(%p)->(%p %s %p %p)\n", iface, context, debugstr_w(name), eaten, moniker);

    if (!name || !eaten || !moniker)
        return E_INVALIDARG;
    *eaten = 0;
    *moniker = NULL;

    if (*name == '{')
        Status = CLSIDFromString(name, &Clsid);
    else
        Status = *name ? CLSIDFromProgID(name, &Clsid) : MK_E_SYNTAX;
    if (FAILED(Status))
        return MK_E_SYNTAX;

    Status = CoCreateInstance(&Clsid, NULL, CLSCTX_INPROC_SERVER, &IID_IUnknown, (void **)&Source);
    if (FAILED(Status))
        return Status;
    Status = CreatePointerMoniker(Source, moniker);
    IUnknown_Release(Source);
    if (SUCCEEDED(Status))
        *eaten = wcslen(name);
    return Status;
}

static const IParseDisplayNameVtbl parse_vtbl =
{
    parse_QueryInterface,
    parse_AddRef,
    parse_Release,
    parse_ParseDisplayName
};

static HRESULT WINAPI enumerror_InterfaceSupportsErrorInfo(ISupportErrorInfo *iface, REFIID riid)
{
    TRACE("(%p)->(%s)\n", iface, debugstr_guid(riid));
    return S_FALSE;
}

static const ISupportErrorInfoVtbl enumerror_vtbl =
{
    enumerror_QueryInterface,
    enumerror_AddRef,
    enumerror_Release,
    enumerror_InterfaceSupportsErrorInfo
};

HRESULT create_enumerator(IUnknown *outer, void **obj)
{
    ENUMERATOR *Enumerator;

    TRACE("(%p, %p)\n", outer, obj);

    *obj = NULL;
    if (outer)
        return CLASS_E_NOAGGREGATION;
    Enumerator = malloc(sizeof(*Enumerator));
    if (!Enumerator)
        return E_OUTOFMEMORY;
    Enumerator->ISourcesRowset_iface.lpVtbl = &sources_vtbl;
    Enumerator->IParseDisplayName_iface.lpVtbl = &parse_vtbl;
    Enumerator->ISupportErrorInfo_iface.lpVtbl = &enumerror_vtbl;
    Enumerator->References = 1;
    *obj = &Enumerator->ISourcesRowset_iface;
    return S_OK;
}
