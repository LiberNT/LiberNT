/*
 * PROJECT:     LiberNT OLE DB core components
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Root enumerator of the registered providers and enumerators
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS

#include <stddef.h>

#include "windef.h"
#include "winbase.h"
#include "winreg.h"
#include "ole2.h"
#include "msdadc.h"
#include "oledb.h"
#include "oledberr.h"

#include "oledb_private.h"

#include "wine/debug.h"

WINE_DEFAULT_DEBUG_CHANNEL(oledb);

#define SOURCE_TEXT_LENGTH 256
#define SOURCE_CLSID_LENGTH 39

typedef struct
{
    WCHAR Name[SOURCE_TEXT_LENGTH];
    WCHAR Description[SOURCE_TEXT_LENGTH];
    WCHAR Clsid[SOURCE_CLSID_LENGTH];
    USHORT Type;
    VARIANT_BOOL IsParent;
    LONG References;
} SOURCE_ROW;

typedef struct
{
    const WCHAR *Name;
    DBTYPE Type;
    size_t Offset;
} SOURCE_COLUMN;

typedef struct
{
    ULONG References;
    DBCOUNTITEM Count;
    DBBINDING *Bindings;
} ACCESSOR;

typedef struct
{
    IRowset IRowset_iface;
    IAccessor IAccessor_iface;
    IColumnsInfo IColumnsInfo_iface;
    IConvertType IConvertType_iface;
    IRowsetInfo IRowsetInfo_iface;
    ISupportErrorInfo ISupportErrorInfo_iface;
    LONG References;
    CRITICAL_SECTION Lock;
    IDataConvert *Convert;
    SOURCE_ROW *Rows;
    ULONG RowCount;
    ULONG Position;
    BOOL Moved;
    ACCESSOR *Accessors;
    ULONG AccessorCount;
} SOURCES_ROWSET;

typedef struct
{
    ISourcesRowset ISourcesRowset_iface;
    IParseDisplayName IParseDisplayName_iface;
    ISupportErrorInfo ISupportErrorInfo_iface;
    LONG References;
} ENUMERATOR;

static const SOURCE_COLUMN Columns[] =
{
    { L"SOURCES_NAME", DBTYPE_WSTR, offsetof(SOURCE_ROW, Name) },
    { L"SOURCES_PARSENAME", DBTYPE_WSTR, offsetof(SOURCE_ROW, Clsid) },
    { L"SOURCES_DESCRIPTION", DBTYPE_WSTR, offsetof(SOURCE_ROW, Description) },
    { L"SOURCES_TYPE", DBTYPE_UI2, offsetof(SOURCE_ROW, Type) },
    { L"SOURCES_ISPARENT", DBTYPE_BOOL, offsetof(SOURCE_ROW, IsParent) },
    { L"SOURCES_CLSID", DBTYPE_WSTR, offsetof(SOURCE_ROW, Clsid) },
};

static SOURCES_ROWSET *impl_from_IRowset(IRowset *iface)
{
    return CONTAINING_RECORD(iface, SOURCES_ROWSET, IRowset_iface);
}

static SOURCES_ROWSET *impl_from_IAccessor(IAccessor *iface)
{
    return CONTAINING_RECORD(iface, SOURCES_ROWSET, IAccessor_iface);
}

static SOURCES_ROWSET *impl_from_IColumnsInfo(IColumnsInfo *iface)
{
    return CONTAINING_RECORD(iface, SOURCES_ROWSET, IColumnsInfo_iface);
}

static SOURCES_ROWSET *impl_from_IConvertType(IConvertType *iface)
{
    return CONTAINING_RECORD(iface, SOURCES_ROWSET, IConvertType_iface);
}

static SOURCES_ROWSET *impl_from_IRowsetInfo(IRowsetInfo *iface)
{
    return CONTAINING_RECORD(iface, SOURCES_ROWSET, IRowsetInfo_iface);
}

static SOURCES_ROWSET *rowset_from_ISupportErrorInfo(ISupportErrorInfo *iface)
{
    return CONTAINING_RECORD(iface, SOURCES_ROWSET, ISupportErrorInfo_iface);
}

static ENUMERATOR *impl_from_ISourcesRowset(ISourcesRowset *iface)
{
    return CONTAINING_RECORD(iface, ENUMERATOR, ISourcesRowset_iface);
}

static ENUMERATOR *impl_from_IParseDisplayName(IParseDisplayName *iface)
{
    return CONTAINING_RECORD(iface, ENUMERATOR, IParseDisplayName_iface);
}

static ENUMERATOR *enumerator_from_ISupportErrorInfo(ISupportErrorInfo *iface)
{
    return CONTAINING_RECORD(iface, ENUMERATOR, ISupportErrorInfo_iface);
}

static HRESULT Rowset_QueryInterface(SOURCES_ROWSET *Rowset, REFIID Iid, void **Out)
{
    TRACE("(%p)->(%s, %p)\n", Rowset, debugstr_guid(Iid), Out);

    if (!Out)
        return E_INVALIDARG;
    if (IsEqualIID(Iid, &IID_IUnknown) || IsEqualIID(Iid, &IID_IRowset))
        *Out = &Rowset->IRowset_iface;
    else if (IsEqualIID(Iid, &IID_IAccessor))
        *Out = &Rowset->IAccessor_iface;
    else if (IsEqualIID(Iid, &IID_IColumnsInfo))
        *Out = &Rowset->IColumnsInfo_iface;
    else if (IsEqualIID(Iid, &IID_IConvertType))
        *Out = &Rowset->IConvertType_iface;
    else if (IsEqualIID(Iid, &IID_IRowsetInfo))
        *Out = &Rowset->IRowsetInfo_iface;
    else if (IsEqualIID(Iid, &IID_ISupportErrorInfo))
        *Out = &Rowset->ISupportErrorInfo_iface;
    else
    {
        *Out = NULL;
        return E_NOINTERFACE;
    }
    InterlockedIncrement(&Rowset->References);
    return S_OK;
}

static ULONG Rowset_Release(SOURCES_ROWSET *Rowset)
{
    ULONG References = InterlockedDecrement(&Rowset->References);
    ULONG i;

    if (!References)
    {
        for (i = 0; i < Rowset->AccessorCount; i++)
            free(Rowset->Accessors[i].Bindings);
        free(Rowset->Accessors);
        free(Rowset->Rows);
        IDataConvert_Release(Rowset->Convert);
        DeleteCriticalSection(&Rowset->Lock);
        free(Rowset);
    }
    return References;
}

#define DEFINE_UNKNOWN(prefix, type, cast, query, release) \
static HRESULT WINAPI prefix##_QueryInterface(type *iface, REFIID riid, void **out) \
{ \
    return query(cast(iface), riid, out); \
} \
static ULONG WINAPI prefix##_AddRef(type *iface) \
{ \
    return InterlockedIncrement(&cast(iface)->References); \
} \
static ULONG WINAPI prefix##_Release(type *iface) \
{ \
    return release(cast(iface)); \
}

DEFINE_UNKNOWN(rowset, IRowset, impl_from_IRowset, Rowset_QueryInterface, Rowset_Release)
DEFINE_UNKNOWN(accessor, IAccessor, impl_from_IAccessor, Rowset_QueryInterface, Rowset_Release)
DEFINE_UNKNOWN(columnsinfo, IColumnsInfo, impl_from_IColumnsInfo, Rowset_QueryInterface, Rowset_Release)
DEFINE_UNKNOWN(converttype, IConvertType, impl_from_IConvertType, Rowset_QueryInterface, Rowset_Release)
DEFINE_UNKNOWN(rowsetinfo, IRowsetInfo, impl_from_IRowsetInfo, Rowset_QueryInterface, Rowset_Release)
DEFINE_UNKNOWN(rowseterror, ISupportErrorInfo, rowset_from_ISupportErrorInfo, Rowset_QueryInterface, Rowset_Release)

static SOURCE_ROW *GetRow(SOURCES_ROWSET *Rowset, HROW Row)
{
    if (!Row || Row > Rowset->RowCount || !Rowset->Rows[Row - 1].References)
        return NULL;
    return &Rowset->Rows[Row - 1];
}

static ACCESSOR *GetAccessor(SOURCES_ROWSET *Rowset, HACCESSOR Accessor)
{
    if (!Accessor || Accessor > Rowset->AccessorCount || !Rowset->Accessors[Accessor - 1].References)
        return NULL;
    return &Rowset->Accessors[Accessor - 1];
}

static HRESULT WINAPI rowset_AddRefRows(IRowset *iface, DBCOUNTITEM count, const HROW rows[], DBREFCOUNT refs[],
                                        DBROWSTATUS status[])
{
    SOURCES_ROWSET *Rowset = impl_from_IRowset(iface);
    DBCOUNTITEM i, Failed = 0;

    TRACE("(%p)->(%Iu %p %p %p)\n", Rowset, count, rows, refs, status);

    if (count && !rows)
        return E_INVALIDARG;
    EnterCriticalSection(&Rowset->Lock);
    for (i = 0; i < count; i++)
    {
        SOURCE_ROW *Row = GetRow(Rowset, rows[i]);

        if (Row)
            Row->References++;
        else
            Failed++;
        if (refs)
            refs[i] = Row ? Row->References : 0;
        if (status)
            status[i] = Row ? DBROWSTATUS_S_OK : DBROWSTATUS_E_INVALID;
    }
    LeaveCriticalSection(&Rowset->Lock);
    return !Failed ? S_OK : Failed == count ? DB_E_ERRORSOCCURRED : DB_S_ERRORSOCCURRED;
}

static HRESULT ConvertColumn(SOURCES_ROWSET *Rowset, const SOURCE_ROW *Row, const DBBINDING *Binding, BYTE *Data,
                             DBSTATUS *Result)
{
    const SOURCE_COLUMN *Column = &Columns[Binding->iOrdinal - 1];
    void *Source = (BYTE *)Row + Column->Offset;
    DBLENGTH SourceLength, Length = 0;
    HRESULT Status;

    if (Column->Type == DBTYPE_WSTR)
        SourceLength = wcslen(Source) * sizeof(WCHAR);
    else
        SourceLength = sizeof(USHORT);
    *Result = DBSTATUS_S_OK;

    if (Binding->dwPart & DBPART_VALUE)
    {
        Status = IDataConvert_DataConvert(Rowset->Convert, Column->Type, Binding->wType, SourceLength, &Length, Source,
                                          Data + Binding->obValue, Binding->cbMaxLen, DBSTATUS_S_OK, Result,
                                          Binding->bPrecision, Binding->bScale, 0);
    }
    else if (Binding->wType == DBTYPE_WSTR && Column->Type == DBTYPE_WSTR)
    {
        Length = SourceLength;
        Status = S_OK;
    }
    else
    {
        Status = IDataConvert_GetConversionSize(Rowset->Convert, Column->Type, Binding->wType, &SourceLength, &Length,
                                                Source);
    }
    if (FAILED(Status) && *Result == DBSTATUS_S_OK)
        *Result = DBSTATUS_E_CANTCONVERTVALUE;
    if (Binding->dwPart & DBPART_LENGTH)
        *(DBLENGTH *)(Data + Binding->obLength) = SUCCEEDED(Status) ? Length : 0;
    if (Binding->dwPart & DBPART_STATUS)
        *(DBSTATUS *)(Data + Binding->obStatus) = *Result;
    return Status;
}

static HRESULT WINAPI rowset_GetData(IRowset *iface, HROW row, HACCESSOR accessor, void *data)
{
    SOURCES_ROWSET *Rowset = impl_from_IRowset(iface);
    DBCOUNTITEM i, Failed = 0;
    HRESULT Status = S_OK;
    ACCESSOR *Accessor;
    SOURCE_ROW *Row;
    DBSTATUS Result;

    TRACE("(%p)->(%Iu %Iu %p)\n", Rowset, row, accessor, data);

    EnterCriticalSection(&Rowset->Lock);
    Accessor = GetAccessor(Rowset, accessor);
    Row = GetRow(Rowset, row);
    if (!Accessor)
        Status = DB_E_BADACCESSORHANDLE;
    else if (!Row)
        Status = DB_E_BADROWHANDLE;
    else if (Accessor->Count && !data)
        Status = E_INVALIDARG;
    if (SUCCEEDED(Status))
    {
        for (i = 0; i < Accessor->Count; i++)
        {
            if (FAILED(ConvertColumn(Rowset, Row, &Accessor->Bindings[i], data, &Result)))
                Failed++;
        }
        if (Failed)
            Status = Failed == Accessor->Count ? DB_E_ERRORSOCCURRED : DB_S_ERRORSOCCURRED;
    }
    LeaveCriticalSection(&Rowset->Lock);
    return Status;
}

static HRESULT WINAPI rowset_GetNextRows(IRowset *iface, HCHAPTER chapter, DBROWOFFSET offset, DBROWCOUNT count,
                                         DBCOUNTITEM *obtained, HROW **rows)
{
    SOURCES_ROWSET *Rowset = impl_from_IRowset(iface);
    ULONG Start, Available, Fetch, i;
    HRESULT Status = S_OK;
    BOOL Backward = count < 0;
    ULONGLONG Wanted = Backward ? 0 - (ULONGLONG)count : (ULONGLONG)count;

    TRACE("(%p)->(%Iu %Id %Id %p %p)\n", Rowset, chapter, offset, count, obtained, rows);

    if (!obtained || !rows)
        return E_INVALIDARG;
    *obtained = 0;
    if (chapter != DB_NULL_HCHAPTER)
        return DB_E_BADCHAPTER;
    if (!count)
        return S_OK;

    EnterCriticalSection(&Rowset->Lock);
    Start = Rowset->Position;
    if (!Rowset->Moved && (offset < 0 || (!offset && Backward)))
        Start = Rowset->RowCount;
    if (offset < 0 ? 0 - (ULONGLONG)offset > Start : (ULONGLONG)offset > Rowset->RowCount - Start)
    {
        LeaveCriticalSection(&Rowset->Lock);
        return DB_E_BADSTARTPOSITION;
    }
    Start += (LONG)offset;
    Available = Backward ? Start : Rowset->RowCount - Start;
    Fetch = (ULONG)min(Wanted, Available);
    if (Fetch && !*rows)
    {
        *rows = CoTaskMemAlloc(Fetch * sizeof(**rows));
        if (!*rows)
        {
            LeaveCriticalSection(&Rowset->Lock);
            return E_OUTOFMEMORY;
        }
    }
    for (i = 0; i < Fetch; i++)
    {
        ULONG Index = Backward ? Start - 1 - i : Start + i;

        Rowset->Rows[Index].References++;
        (*rows)[i] = Index + 1;
    }
    Rowset->Position = Backward ? Start - Fetch : Start + Fetch;
    Rowset->Moved = TRUE;
    *obtained = Fetch;
    if (Fetch < Wanted)
        Status = DB_S_ENDOFROWSET;
    LeaveCriticalSection(&Rowset->Lock);
    return Status;
}

static HRESULT WINAPI rowset_ReleaseRows(IRowset *iface, DBCOUNTITEM count, const HROW rows[], DBROWOPTIONS options[],
                                         DBREFCOUNT refs[], DBROWSTATUS status[])
{
    SOURCES_ROWSET *Rowset = impl_from_IRowset(iface);
    DBCOUNTITEM i, Failed = 0;

    TRACE("(%p)->(%Iu %p %p %p %p)\n", Rowset, count, rows, options, refs, status);

    if (count && !rows)
        return E_INVALIDARG;
    EnterCriticalSection(&Rowset->Lock);
    for (i = 0; i < count; i++)
    {
        SOURCE_ROW *Row = GetRow(Rowset, rows[i]);

        if (Row)
            Row->References--;
        else
            Failed++;
        if (refs)
            refs[i] = Row ? Row->References : 0;
        if (status)
            status[i] = Row ? DBROWSTATUS_S_OK : DBROWSTATUS_E_INVALID;
    }
    LeaveCriticalSection(&Rowset->Lock);
    return !Failed ? S_OK : Failed == count ? DB_E_ERRORSOCCURRED : DB_S_ERRORSOCCURRED;
}

static HRESULT WINAPI rowset_RestartPosition(IRowset *iface, HCHAPTER chapter)
{
    SOURCES_ROWSET *Rowset = impl_from_IRowset(iface);

    TRACE("(%p)->(%Iu)\n", Rowset, chapter);

    if (chapter != DB_NULL_HCHAPTER)
        return DB_E_BADCHAPTER;
    EnterCriticalSection(&Rowset->Lock);
    Rowset->Position = 0;
    Rowset->Moved = FALSE;
    LeaveCriticalSection(&Rowset->Lock);
    return S_OK;
}

static const IRowsetVtbl rowset_vtbl =
{
    rowset_QueryInterface,
    rowset_AddRef,
    rowset_Release,
    rowset_AddRefRows,
    rowset_GetData,
    rowset_GetNextRows,
    rowset_ReleaseRows,
    rowset_RestartPosition
};

static HRESULT WINAPI accessor_AddRefAccessor(IAccessor *iface, HACCESSOR handle, DBREFCOUNT *refs)
{
    SOURCES_ROWSET *Rowset = impl_from_IAccessor(iface);
    HRESULT Status = DB_E_BADACCESSORHANDLE;
    ACCESSOR *Accessor;

    TRACE("(%p)->(%Iu %p)\n", Rowset, handle, refs);

    EnterCriticalSection(&Rowset->Lock);
    Accessor = GetAccessor(Rowset, handle);
    if (Accessor)
    {
        Accessor->References++;
        if (refs)
            *refs = Accessor->References;
        Status = S_OK;
    }
    LeaveCriticalSection(&Rowset->Lock);
    return Status;
}

static DBBINDSTATUS CheckBinding(const DBBINDING *Binding)
{
    if (!Binding->iOrdinal || Binding->iOrdinal > ARRAY_SIZE(Columns))
        return DBBINDSTATUS_BADORDINAL;
    if (!Binding->dwPart || (Binding->dwPart & ~(DBPART_VALUE | DBPART_LENGTH | DBPART_STATUS)) ||
        Binding->dwMemOwner != DBMEMOWNER_CLIENTOWNED)
    {
        return DBBINDSTATUS_BADBINDINFO;
    }
    return DBBINDSTATUS_OK;
}

static HRESULT WINAPI accessor_CreateAccessor(IAccessor *iface, DBACCESSORFLAGS flags, DBCOUNTITEM count,
                                              const DBBINDING bindings[], DBLENGTH row_size, HACCESSOR *handle,
                                              DBBINDSTATUS status[])
{
    SOURCES_ROWSET *Rowset = impl_from_IAccessor(iface);
    DBBINDING *Copy;
    BOOL Failed = FALSE;
    DBCOUNTITEM i;
    ULONG Slot;

    TRACE("(%p)->(%#lx %Iu %p %Iu %p %p)\n", Rowset, flags, count, bindings, row_size, handle, status);

    if (!handle || (count && !bindings))
        return E_INVALIDARG;
    *handle = DB_NULL_HACCESSOR;
    if (flags & DBACCESSOR_PASSBYREF)
        return DB_E_BYREFACCESSORNOTSUPPORTED;
    if ((flags & ~DBACCESSOR_OPTIMIZED) != DBACCESSOR_ROWDATA)
        return DB_E_BADACCESSORFLAGS;

    for (i = 0; i < count; i++)
    {
        DBBINDSTATUS Result = CheckBinding(&bindings[i]);

        if (status)
            status[i] = Result;
        if (Result != DBBINDSTATUS_OK)
            Failed = TRUE;
    }
    if (Failed)
        return DB_E_ERRORSOCCURRED;

    Copy = calloc(count + 1, sizeof(*Copy));
    if (!Copy)
        return E_OUTOFMEMORY;
    for (i = 0; i < count; i++)
    {
        Copy[i] = bindings[i];
        Copy[i].pTypeInfo = NULL;
        Copy[i].pObject = NULL;
        Copy[i].pBindExt = NULL;
    }

    EnterCriticalSection(&Rowset->Lock);
    for (Slot = 0; Slot < Rowset->AccessorCount; Slot++)
    {
        if (!Rowset->Accessors[Slot].References)
            break;
    }
    if (Slot == Rowset->AccessorCount)
    {
        ACCESSOR *Grown = realloc(Rowset->Accessors, (Slot + 1) * sizeof(*Grown));

        if (!Grown)
        {
            LeaveCriticalSection(&Rowset->Lock);
            free(Copy);
            return E_OUTOFMEMORY;
        }
        Rowset->Accessors = Grown;
        Rowset->AccessorCount++;
    }
    Rowset->Accessors[Slot].References = 1;
    Rowset->Accessors[Slot].Count = count;
    Rowset->Accessors[Slot].Bindings = Copy;
    LeaveCriticalSection(&Rowset->Lock);
    *handle = Slot + 1;
    return S_OK;
}

static HRESULT WINAPI accessor_GetBindings(IAccessor *iface, HACCESSOR handle, DBACCESSORFLAGS *flags,
                                           DBCOUNTITEM *count, DBBINDING **bindings)
{
    SOURCES_ROWSET *Rowset = impl_from_IAccessor(iface);
    HRESULT Status = S_OK;
    ACCESSOR *Accessor;

    TRACE("(%p)->(%Iu %p %p %p)\n", Rowset, handle, flags, count, bindings);

    if (!flags || !count || !bindings)
        return E_INVALIDARG;
    *flags = DBACCESSOR_INVALID;
    *count = 0;
    *bindings = NULL;

    EnterCriticalSection(&Rowset->Lock);
    Accessor = GetAccessor(Rowset, handle);
    if (!Accessor)
    {
        Status = DB_E_BADACCESSORHANDLE;
    }
    else if (Accessor->Count)
    {
        *bindings = CoTaskMemAlloc(Accessor->Count * sizeof(**bindings));
        if (*bindings)
            memcpy(*bindings, Accessor->Bindings, Accessor->Count * sizeof(**bindings));
        else
            Status = E_OUTOFMEMORY;
    }
    if (SUCCEEDED(Status))
    {
        *flags = DBACCESSOR_ROWDATA;
        *count = Accessor->Count;
    }
    LeaveCriticalSection(&Rowset->Lock);
    return Status;
}

static HRESULT WINAPI accessor_ReleaseAccessor(IAccessor *iface, HACCESSOR handle, DBREFCOUNT *refs)
{
    SOURCES_ROWSET *Rowset = impl_from_IAccessor(iface);
    HRESULT Status = DB_E_BADACCESSORHANDLE;
    ACCESSOR *Accessor;

    TRACE("(%p)->(%Iu %p)\n", Rowset, handle, refs);

    EnterCriticalSection(&Rowset->Lock);
    Accessor = GetAccessor(Rowset, handle);
    if (Accessor)
    {
        Accessor->References--;
        if (!Accessor->References)
        {
            free(Accessor->Bindings);
            Accessor->Bindings = NULL;
        }
        if (refs)
            *refs = Accessor->References;
        Status = S_OK;
    }
    LeaveCriticalSection(&Rowset->Lock);
    return Status;
}

static const IAccessorVtbl accessor_vtbl =
{
    accessor_QueryInterface,
    accessor_AddRef,
    accessor_Release,
    accessor_AddRefAccessor,
    accessor_CreateAccessor,
    accessor_GetBindings,
    accessor_ReleaseAccessor
};

static HRESULT WINAPI columnsinfo_GetColumnInfo(IColumnsInfo *iface, DBORDINAL *count, DBCOLUMNINFO **info,
                                                OLECHAR **strings)
{
    DBCOLUMNINFO *Info;
    size_t Length = 0;
    WCHAR *Text;
    ULONG i;

    TRACE("(%p)->(%p %p %p)\n", iface, count, info, strings);

    if (!count || !info || !strings)
        return E_INVALIDARG;
    *count = 0;
    *info = NULL;
    *strings = NULL;

    for (i = 0; i < ARRAY_SIZE(Columns); i++)
        Length += wcslen(Columns[i].Name) + 1;
    Info = CoTaskMemAlloc(sizeof(*Info) * ARRAY_SIZE(Columns));
    Text = CoTaskMemAlloc(Length * sizeof(WCHAR));
    if (!Info || !Text)
    {
        CoTaskMemFree(Info);
        CoTaskMemFree(Text);
        return E_OUTOFMEMORY;
    }
    *strings = Text;
    memset(Info, 0, sizeof(*Info) * ARRAY_SIZE(Columns));
    for (i = 0; i < ARRAY_SIZE(Columns); i++)
    {
        wcscpy(Text, Columns[i].Name);
        Info[i].pwszName = Text;
        Info[i].iOrdinal = i + 1;
        Info[i].dwFlags = DBCOLUMNFLAGS_MAYBENULL;
        Info[i].wType = Columns[i].Type;
        if (Columns[i].Type == DBTYPE_WSTR)
        {
            Info[i].ulColumnSize = SOURCE_TEXT_LENGTH - 1;
        }
        else
        {
            Info[i].dwFlags |= DBCOLUMNFLAGS_ISFIXEDLENGTH;
            Info[i].ulColumnSize = sizeof(USHORT);
        }
        Info[i].bPrecision = 0xff;
        Info[i].bScale = 0xff;
        Info[i].columnid.eKind = DBKIND_NAME;
        Info[i].columnid.uName.pwszName = Text;
        Text += wcslen(Text) + 1;
    }
    *info = Info;
    *count = ARRAY_SIZE(Columns);
    return S_OK;
}

static HRESULT WINAPI columnsinfo_MapColumnIDs(IColumnsInfo *iface, DBORDINAL count, const DBID ids[],
                                               DBORDINAL ordinals[])
{
    DBORDINAL i, Failed = 0;
    ULONG j;

    TRACE("(%p)->(%Iu %p %p)\n", iface, count, ids, ordinals);

    if (count && (!ids || !ordinals))
        return E_INVALIDARG;
    for (i = 0; i < count; i++)
    {
        ordinals[i] = DB_INVALIDCOLUMN;
        for (j = 0; j < ARRAY_SIZE(Columns); j++)
        {
            if (ids[i].eKind == DBKIND_NAME && ids[i].uName.pwszName &&
                !_wcsicmp(ids[i].uName.pwszName, Columns[j].Name))
            {
                ordinals[i] = j + 1;
                break;
            }
        }
        if (j == ARRAY_SIZE(Columns))
            Failed++;
    }
    return !Failed ? S_OK : Failed == count ? DB_E_ERRORSOCCURRED : DB_S_ERRORSOCCURRED;
}

static const IColumnsInfoVtbl columnsinfo_vtbl =
{
    columnsinfo_QueryInterface,
    columnsinfo_AddRef,
    columnsinfo_Release,
    columnsinfo_GetColumnInfo,
    columnsinfo_MapColumnIDs
};

static HRESULT WINAPI converttype_CanConvert(IConvertType *iface, DBTYPE from, DBTYPE to, DBCONVERTFLAGS flags)
{
    SOURCES_ROWSET *Rowset = impl_from_IConvertType(iface);

    TRACE("(%p)->(%u %u %#lx)\n", Rowset, from, to, flags);

    if (flags & DBCONVERTFLAGS_PARAMETER)
        return DB_E_BADCONVERTFLAG;
    return IDataConvert_CanConvert(Rowset->Convert, from, to);
}

static const IConvertTypeVtbl converttype_vtbl =
{
    converttype_QueryInterface,
    converttype_AddRef,
    converttype_Release,
    converttype_CanConvert
};

static BOOL GetRowsetProperty(DBPROPID Id, VARIANT *Value)
{
    switch (Id)
    {
        case DBPROP_IAccessor:
        case DBPROP_IColumnsInfo:
        case DBPROP_IConvertType:
        case DBPROP_IRowset:
        case DBPROP_IRowsetInfo:
        case DBPROP_ISupportErrorInfo:
        case DBPROP_CANFETCHBACKWARDS:
        case DBPROP_CANHOLDROWS:
        case DBPROP_CANSCROLLBACKWARDS:
            V_VT(Value) = VT_BOOL;
            V_BOOL(Value) = VARIANT_TRUE;
            return TRUE;
        case DBPROP_BOOKMARKS:
            V_VT(Value) = VT_BOOL;
            V_BOOL(Value) = VARIANT_FALSE;
            return TRUE;
        case DBPROP_MAXOPENROWS:
        case DBPROP_UPDATABILITY:
            V_VT(Value) = VT_I4;
            V_I4(Value) = 0;
            return TRUE;
        default:
            return FALSE;
    }
}

static const DBPROPID RowsetProperties[] =
{
    DBPROP_IAccessor, DBPROP_IColumnsInfo, DBPROP_IConvertType, DBPROP_IRowset, DBPROP_IRowsetInfo,
    DBPROP_ISupportErrorInfo, DBPROP_CANFETCHBACKWARDS, DBPROP_CANHOLDROWS, DBPROP_CANSCROLLBACKWARDS,
    DBPROP_BOOKMARKS, DBPROP_MAXOPENROWS, DBPROP_UPDATABILITY
};

static HRESULT WINAPI rowsetinfo_GetProperties(IRowsetInfo *iface, const ULONG count, const DBPROPIDSET ids[],
                                               ULONG *set_count, DBPROPSET **sets)
{
    ULONG Sets = count ? count : 1, Total = 0, Failed = 0, i, j;
    DBPROPIDSET All;

    TRACE("(%p)->(%lu %p %p %p)\n", iface, count, ids, set_count, sets);

    if (!set_count || !sets || (count && !ids))
        return E_INVALIDARG;
    *set_count = 0;
    *sets = NULL;
    for (i = 0; i < count; i++)
    {
        if (ids[i].cPropertyIDs && !ids[i].rgPropertyIDs)
            return E_INVALIDARG;
    }

    All.guidPropertySet = DBPROPSET_ROWSET;
    All.cPropertyIDs = ARRAY_SIZE(RowsetProperties);
    All.rgPropertyIDs = (DBPROPID *)RowsetProperties;

    *sets = CoTaskMemAlloc(Sets * sizeof(**sets));
    if (!*sets)
        return E_OUTOFMEMORY;
    for (i = 0; i < Sets; i++)
    {
        const DBPROPIDSET *Request = count ? &ids[i] : &All;
        BOOL Known = IsEqualGUID(&Request->guidPropertySet, &DBPROPSET_ROWSET);
        DBPROPSET *Set = &(*sets)[i];

        Set->guidPropertySet = Request->guidPropertySet;
        if (Known && !Request->cPropertyIDs)
            Request = &All;
        Set->cProperties = Request->cPropertyIDs;
        Set->rgProperties = NULL;
        if (!Set->cProperties)
            continue;
        Set->rgProperties = CoTaskMemAlloc(Set->cProperties * sizeof(DBPROP));
        if (!Set->rgProperties)
        {
            while (i--)
                CoTaskMemFree((*sets)[i].rgProperties);
            CoTaskMemFree(*sets);
            *sets = NULL;
            return E_OUTOFMEMORY;
        }
        memset(Set->rgProperties, 0, Set->cProperties * sizeof(DBPROP));
        for (j = 0; j < Set->cProperties; j++)
        {
            DBPROP *Property = &Set->rgProperties[j];

            Total++;
            Property->dwPropertyID = Request->rgPropertyIDs[j];
            Property->dwStatus = DBPROPSTATUS_OK;
            if (!Known || !GetRowsetProperty(Property->dwPropertyID, &Property->vValue))
            {
                Property->dwStatus = DBPROPSTATUS_NOTSUPPORTED;
                Failed++;
            }
        }
    }
    *set_count = Sets;
    return !Failed ? S_OK : Failed == Total ? DB_E_ERRORSOCCURRED : DB_S_ERRORSOCCURRED;
}

static HRESULT WINAPI rowsetinfo_GetReferencedRowset(IRowsetInfo *iface, DBORDINAL ordinal, REFIID riid,
                                                     IUnknown **rowset)
{
    TRACE("(%p)->(%Iu %s %p)\n", iface, ordinal, debugstr_guid(riid), rowset);

    if (!rowset)
        return E_INVALIDARG;
    *rowset = NULL;
    if (!ordinal || ordinal > ARRAY_SIZE(Columns))
        return DB_E_BADORDINAL;
    return DB_E_NOTAREFERENCECOLUMN;
}

static HRESULT WINAPI rowsetinfo_GetSpecification(IRowsetInfo *iface, REFIID riid, IUnknown **specification)
{
    TRACE("(%p)->(%s %p)\n", iface, debugstr_guid(riid), specification);

    if (!specification)
        return E_INVALIDARG;
    *specification = NULL;
    return S_FALSE;
}

static const IRowsetInfoVtbl rowsetinfo_vtbl =
{
    rowsetinfo_QueryInterface,
    rowsetinfo_AddRef,
    rowsetinfo_Release,
    rowsetinfo_GetProperties,
    rowsetinfo_GetReferencedRowset,
    rowsetinfo_GetSpecification
};

static HRESULT WINAPI supporterror_InterfaceSupportsErrorInfo(ISupportErrorInfo *iface, REFIID riid)
{
    TRACE("(%p)->(%s)\n", iface, debugstr_guid(riid));
    return S_FALSE;
}

static const ISupportErrorInfoVtbl rowseterror_vtbl =
{
    rowseterror_QueryInterface,
    rowseterror_AddRef,
    rowseterror_Release,
    supporterror_InterfaceSupportsErrorInfo
};

static BOOL ReadText(HKEY Key, const WCHAR *SubKey, WCHAR *Text)
{
    DWORD Size = SOURCE_TEXT_LENGTH * sizeof(WCHAR);
    LSTATUS Error;

    Text[0] = UNICODE_NULL;
    Error = RegGetValueW(Key, SubKey, NULL, RRF_RT_REG_SZ | RRF_ZEROONFAILURE, NULL, Text, &Size);
    return Error == ERROR_SUCCESS;
}

static BOOL HasKey(HKEY Key, const WCHAR *SubKey)
{
    HKEY Opened;

    if (RegOpenKeyExW(Key, SubKey, 0, KEY_READ, &Opened) != ERROR_SUCCESS)
        return FALSE;
    RegCloseKey(Opened);
    return TRUE;
}

static HRESULT AddSource(SOURCES_ROWSET *Rowset, ULONG *Capacity, HKEY Key, const WCHAR *Clsid, const WCHAR *SubKey,
                         USHORT Type)
{
    SOURCE_ROW *Row;

    if (!HasKey(Key, SubKey))
        return S_OK;
    if (Rowset->RowCount == *Capacity)
    {
        ULONG Grown = *Capacity + 16;
        SOURCE_ROW *Rows = realloc(Rowset->Rows, Grown * sizeof(*Rows));

        if (!Rows)
            return E_OUTOFMEMORY;
        Rowset->Rows = Rows;
        *Capacity = Grown;
    }
    Row = &Rowset->Rows[Rowset->RowCount++];
    memset(Row, 0, sizeof(*Row));
    wcscpy(Row->Clsid, Clsid);
    Row->Type = Type;
    Row->IsParent = VARIANT_FALSE;
    ReadText(Key, NULL, Row->Name);
    ReadText(Key, SubKey, Row->Description);
    return S_OK;
}

static HRESULT ReadSources(SOURCES_ROWSET *Rowset)
{
    HRESULT Status = S_OK;
    ULONG Capacity = 0;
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
        Status = AddSource(Rowset, &Capacity, Key, Clsid, L"OLE DB Provider", DBSOURCETYPE_DATASOURCE);
        if (SUCCEEDED(Status))
            Status = AddSource(Rowset, &Capacity, Key, Clsid, L"OLE DB Enumerator", DBSOURCETYPE_ENUMERATOR);
        RegCloseKey(Key);
    }
    RegCloseKey(Classes);
    return Status;
}

static HRESULT CreateSourcesRowset(SOURCES_ROWSET **Out)
{
    SOURCES_ROWSET *Rowset;
    IUnknown *Convert;
    HRESULT Status;

    Rowset = calloc(1, sizeof(*Rowset));
    if (!Rowset)
        return E_OUTOFMEMORY;
    Status = create_oledb_convert(NULL, (void **)&Convert);
    if (SUCCEEDED(Status))
    {
        Status = IUnknown_QueryInterface(Convert, &IID_IDataConvert, (void **)&Rowset->Convert);
        IUnknown_Release(Convert);
    }
    if (FAILED(Status))
    {
        free(Rowset);
        return Status;
    }
    Rowset->IRowset_iface.lpVtbl = &rowset_vtbl;
    Rowset->IAccessor_iface.lpVtbl = &accessor_vtbl;
    Rowset->IColumnsInfo_iface.lpVtbl = &columnsinfo_vtbl;
    Rowset->IConvertType_iface.lpVtbl = &converttype_vtbl;
    Rowset->IRowsetInfo_iface.lpVtbl = &rowsetinfo_vtbl;
    Rowset->ISupportErrorInfo_iface.lpVtbl = &rowseterror_vtbl;
    Rowset->References = 1;
    InitializeCriticalSection(&Rowset->Lock);

    Status = ReadSources(Rowset);
    if (FAILED(Status))
    {
        Rowset_Release(Rowset);
        return Status;
    }
    *Out = Rowset;
    return S_OK;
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

DEFINE_UNKNOWN(sources, ISourcesRowset, impl_from_ISourcesRowset, Enumerator_QueryInterface, Enumerator_Release)
DEFINE_UNKNOWN(parse, IParseDisplayName, impl_from_IParseDisplayName, Enumerator_QueryInterface, Enumerator_Release)
DEFINE_UNKNOWN(enumerror, ISupportErrorInfo, enumerator_from_ISupportErrorInfo, Enumerator_QueryInterface,
               Enumerator_Release)

static HRESULT CheckRowsetRequest(ULONG Count, DBPROPSET *Sets)
{
    BOOL Required = FALSE, Optional = FALSE;
    ULONG i, j;

    for (i = 0; i < Count; i++)
    {
        if (Sets[i].cProperties && !Sets[i].rgProperties)
            return E_INVALIDARG;
    }
    for (i = 0; i < Count; i++)
    {
        BOOL Known = IsEqualGUID(&Sets[i].guidPropertySet, &DBPROPSET_ROWSET);

        for (j = 0; j < Sets[i].cProperties; j++)
        {
            DBPROP *Property = &Sets[i].rgProperties[j];
            VARIANT Value;

            VariantInit(&Value);
            if (!Known || !GetRowsetProperty(Property->dwPropertyID, &Value))
                Property->dwStatus = DBPROPSTATUS_NOTSUPPORTED;
            else if (V_VT(&Property->vValue) != VT_EMPTY && VarCmp(&Property->vValue, &Value, 0, 0) != VARCMP_EQ)
                Property->dwStatus = DBPROPSTATUS_NOTSETTABLE;
            else
                Property->dwStatus = DBPROPSTATUS_OK;
            if (Property->dwStatus == DBPROPSTATUS_OK)
                continue;
            if (Property->dwOptions == DBPROPOPTIONS_OPTIONAL)
                Optional = TRUE;
            else
                Required = TRUE;
        }
    }
    return Required ? DB_E_ERRORSOCCURRED : Optional ? DB_S_ERRORSOCCURRED : S_OK;
}

static HRESULT WINAPI sources_GetSourcesRowset(ISourcesRowset *iface, IUnknown *outer, REFIID riid, ULONG set_count,
                                               DBPROPSET sets[], IUnknown **out)
{
    SOURCES_ROWSET *Rowset;
    HRESULT Status, Result;

    TRACE("(%p)->(%p %s %lu %p %p)\n", iface, outer, debugstr_guid(riid), set_count, sets, out);

    if (!out)
        return E_INVALIDARG;
    *out = NULL;
    if (set_count && !sets)
        return E_INVALIDARG;
    if (outer)
        return DB_E_NOAGGREGATION;

    Result = CheckRowsetRequest(set_count, sets);
    if (FAILED(Result))
        return Result;
    Status = CreateSourcesRowset(&Rowset);
    if (FAILED(Status))
        return Status;
    Status = Rowset_QueryInterface(Rowset, riid, (void **)out);
    Rowset_Release(Rowset);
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

static const ISupportErrorInfoVtbl enumerror_vtbl =
{
    enumerror_QueryInterface,
    enumerror_AddRef,
    enumerror_Release,
    supporterror_InterfaceSupportsErrorInfo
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
