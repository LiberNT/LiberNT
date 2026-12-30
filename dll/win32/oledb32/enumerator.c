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
#define BOOKMARK_PROPID 2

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
    IRowsetScroll IRowsetScroll_iface;
    IAccessor IAccessor_iface;
    IColumnsInfo IColumnsInfo_iface;
    IConvertType IConvertType_iface;
    IRowsetIdentity IRowsetIdentity_iface;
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

static const GUID SpecialColumn =
    { 0xc8b52232, 0x5cf3, 0x11ce, { 0xad, 0xe5, 0x00, 0xaa, 0x00, 0x44, 0x77, 0x3d } };

static const SOURCE_COLUMN Columns[] =
{
    { L"SOURCES_NAME", DBTYPE_WSTR, offsetof(SOURCE_ROW, Name) },
    { L"SOURCES_PARSENAME", DBTYPE_WSTR, offsetof(SOURCE_ROW, Clsid) },
    { L"SOURCES_DESCRIPTION", DBTYPE_WSTR, offsetof(SOURCE_ROW, Description) },
    { L"SOURCES_TYPE", DBTYPE_UI2, offsetof(SOURCE_ROW, Type) },
    { L"SOURCES_ISPARENT", DBTYPE_BOOL, offsetof(SOURCE_ROW, IsParent) },
    { L"SOURCES_CLSID", DBTYPE_WSTR, offsetof(SOURCE_ROW, Clsid) },
};

static SOURCES_ROWSET *impl_from_IRowsetScroll(IRowsetScroll *iface)
{
    return CONTAINING_RECORD(iface, SOURCES_ROWSET, IRowsetScroll_iface);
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

static SOURCES_ROWSET *impl_from_IRowsetIdentity(IRowsetIdentity *iface)
{
    return CONTAINING_RECORD(iface, SOURCES_ROWSET, IRowsetIdentity_iface);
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
    if (IsEqualIID(Iid, &IID_IUnknown) || IsEqualIID(Iid, &IID_IRowset) || IsEqualIID(Iid, &IID_IRowsetLocate) ||
        IsEqualIID(Iid, &IID_IRowsetScroll))
    {
        *Out = &Rowset->IRowsetScroll_iface;
    }
    else if (IsEqualIID(Iid, &IID_IAccessor))
        *Out = &Rowset->IAccessor_iface;
    else if (IsEqualIID(Iid, &IID_IColumnsInfo))
        *Out = &Rowset->IColumnsInfo_iface;
    else if (IsEqualIID(Iid, &IID_IConvertType))
        *Out = &Rowset->IConvertType_iface;
    else if (IsEqualIID(Iid, &IID_IRowsetIdentity))
        *Out = &Rowset->IRowsetIdentity_iface;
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

DEFINE_UNKNOWN(rowset, IRowsetScroll, impl_from_IRowsetScroll, Rowset_QueryInterface, Rowset_Release)
DEFINE_UNKNOWN(accessor, IAccessor, impl_from_IAccessor, Rowset_QueryInterface, Rowset_Release)
DEFINE_UNKNOWN(columnsinfo, IColumnsInfo, impl_from_IColumnsInfo, Rowset_QueryInterface, Rowset_Release)
DEFINE_UNKNOWN(converttype, IConvertType, impl_from_IConvertType, Rowset_QueryInterface, Rowset_Release)
DEFINE_UNKNOWN(rowsetidentity, IRowsetIdentity, impl_from_IRowsetIdentity, Rowset_QueryInterface, Rowset_Release)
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

static HRESULT WINAPI rowset_AddRefRows(IRowsetScroll *iface, DBCOUNTITEM count, const HROW rows[], DBREFCOUNT refs[],
                                        DBROWSTATUS status[])
{
    SOURCES_ROWSET *Rowset = impl_from_IRowsetScroll(iface);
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
    ULONG Bookmark = (ULONG)(Row - Rowset->Rows) + 1;
    DBLENGTH SourceLength, Length = 0;
    HRESULT Status;
    void *Source;
    DBTYPE Type;

    if (Binding->iOrdinal)
    {
        Type = Columns[Binding->iOrdinal - 1].Type;
        Source = (BYTE *)Row + Columns[Binding->iOrdinal - 1].Offset;
        SourceLength = Type == DBTYPE_WSTR ? wcslen(Source) * sizeof(WCHAR) : sizeof(USHORT);
    }
    else
    {
        Type = (Binding->wType & ~DBTYPE_BYREF) == DBTYPE_BYTES ? DBTYPE_BYTES : DBTYPE_UI4;
        Source = &Bookmark;
        SourceLength = sizeof(Bookmark);
    }
    *Result = DBSTATUS_S_OK;

    if (Type == DBTYPE_BYTES && Binding->wType == DBTYPE_BYTES)
    {
        BOOL Fits = !(Binding->dwPart & DBPART_VALUE) || Binding->cbMaxLen >= sizeof(Bookmark);

        if (Fits && (Binding->dwPart & DBPART_VALUE))
            memcpy(Data + Binding->obValue, &Bookmark, sizeof(Bookmark));
        *Result = Fits ? DBSTATUS_S_OK : DBSTATUS_E_DATAOVERFLOW;
        if (Binding->dwPart & DBPART_LENGTH)
            *(DBLENGTH *)(Data + Binding->obLength) = sizeof(Bookmark);
        if (Binding->dwPart & DBPART_STATUS)
            *(DBSTATUS *)(Data + Binding->obStatus) = *Result;
        return Fits ? S_OK : DB_E_ERRORSOCCURRED;
    }

    if (Binding->dwPart & DBPART_VALUE)
    {
        Status = IDataConvert_DataConvert(Rowset->Convert, Type, Binding->wType, SourceLength, &Length, Source,
                                          Data + Binding->obValue, Binding->cbMaxLen, DBSTATUS_S_OK, Result,
                                          Binding->bPrecision, Binding->bScale, 0);
    }
    else if (Binding->wType == DBTYPE_WSTR && Type == DBTYPE_WSTR)
    {
        Length = SourceLength;
        Status = S_OK;
    }
    else
    {
        Status = IDataConvert_GetConversionSize(Rowset->Convert, Type, Binding->wType, &SourceLength, &Length, Source);
    }
    if (FAILED(Status) && *Result == DBSTATUS_S_OK)
        *Result = DBSTATUS_E_CANTCONVERTVALUE;
    if (Binding->dwPart & DBPART_LENGTH)
        *(DBLENGTH *)(Data + Binding->obLength) = SUCCEEDED(Status) ? Length : 0;
    if (Binding->dwPart & DBPART_STATUS)
        *(DBSTATUS *)(Data + Binding->obStatus) = *Result;
    return Status;
}

static HRESULT WINAPI rowset_GetData(IRowsetScroll *iface, HROW row, HACCESSOR accessor, void *data)
{
    SOURCES_ROWSET *Rowset = impl_from_IRowsetScroll(iface);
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

static BOOL HoldRows(SOURCES_ROWSET *Rowset, ULONG First, BOOL Backward, ULONG Count, HROW **Rows)
{
    ULONG i;

    if (Count && !*Rows)
    {
        *Rows = CoTaskMemAlloc(Count * sizeof(**Rows));
        if (!*Rows)
            return FALSE;
    }
    for (i = 0; i < Count; i++)
    {
        ULONG Index = Backward ? First - i : First + i;

        Rowset->Rows[Index].References++;
        (*Rows)[i] = Index + 1;
    }
    return TRUE;
}

static HRESULT WINAPI rowset_GetNextRows(IRowsetScroll *iface, HCHAPTER chapter, DBROWOFFSET offset, DBROWCOUNT count,
                                         DBCOUNTITEM *obtained, HROW **rows)
{
    SOURCES_ROWSET *Rowset = impl_from_IRowsetScroll(iface);
    ULONG Start, Available, Fetch;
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
    if (!HoldRows(Rowset, Backward ? Start - 1 : Start, Backward, Fetch, rows))
    {
        LeaveCriticalSection(&Rowset->Lock);
        return E_OUTOFMEMORY;
    }
    Rowset->Position = Backward ? Start - Fetch : Start + Fetch;
    Rowset->Moved = TRUE;
    *obtained = Fetch;
    if (Fetch < Wanted)
        Status = DB_S_ENDOFROWSET;
    LeaveCriticalSection(&Rowset->Lock);
    return Status;
}

static HRESULT WINAPI rowset_ReleaseRows(IRowsetScroll *iface, DBCOUNTITEM count, const HROW rows[], DBROWOPTIONS options[],
                                         DBREFCOUNT refs[], DBROWSTATUS status[])
{
    SOURCES_ROWSET *Rowset = impl_from_IRowsetScroll(iface);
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

static HRESULT WINAPI rowset_RestartPosition(IRowsetScroll *iface, HCHAPTER chapter)
{
    SOURCES_ROWSET *Rowset = impl_from_IRowsetScroll(iface);

    TRACE("(%p)->(%Iu)\n", Rowset, chapter);

    if (chapter != DB_NULL_HCHAPTER)
        return DB_E_BADCHAPTER;
    EnterCriticalSection(&Rowset->Lock);
    Rowset->Position = 0;
    Rowset->Moved = FALSE;
    LeaveCriticalSection(&Rowset->Lock);
    return S_OK;
}

static HRESULT FindBookmark(SOURCES_ROWSET *Rowset, DBBKMARK Size, const BYTE *Bookmark, BOOL Standard, ULONG *Index)
{
    ULONG Value;

    if (Standard && Size == 1 && Rowset->RowCount && (*Bookmark == DBBMK_FIRST || *Bookmark == DBBMK_LAST))
    {
        *Index = *Bookmark == DBBMK_FIRST ? 0 : Rowset->RowCount - 1;
        return S_OK;
    }
    if (Size != sizeof(Value))
        return DB_E_BADBOOKMARK;
    memcpy(&Value, Bookmark, sizeof(Value));
    if (!Value || Value > Rowset->RowCount)
        return DB_E_BADBOOKMARK;
    *Index = Value - 1;
    return S_OK;
}

static HRESULT FetchAt(SOURCES_ROWSET *Rowset, ULONG Index, DBROWCOUNT Count, DBCOUNTITEM *Obtained, HROW **Rows)
{
    BOOL Backward = Count < 0;
    ULONGLONG Wanted = Backward ? 0 - (ULONGLONG)Count : (ULONGLONG)Count;
    ULONG Available = Backward ? Index + 1 : Rowset->RowCount - Index;
    ULONG Fetch = (ULONG)min(Wanted, Available);

    if (!HoldRows(Rowset, Index, Backward, Fetch, Rows))
        return E_OUTOFMEMORY;
    *Obtained = Fetch;
    return Fetch < Wanted ? DB_S_ENDOFROWSET : S_OK;
}

static HRESULT WINAPI rowset_Compare(IRowsetScroll *iface, HCHAPTER chapter, DBBKMARK size1, const BYTE *bookmark1,
                                     DBBKMARK size2, const BYTE *bookmark2, DBCOMPARE *comparison)
{
    SOURCES_ROWSET *Rowset = impl_from_IRowsetScroll(iface);
    ULONG First, Second;

    TRACE("(%p)->(%Iu %Iu %p %Iu %p %p)\n", Rowset, chapter, size1, bookmark1, size2, bookmark2, comparison);

    if (!size1 || !size2 || !bookmark1 || !bookmark2 || !comparison)
        return E_INVALIDARG;
    if (size1 == 1 || size2 == 1)
    {
        *comparison = size1 == size2 && *bookmark1 == *bookmark2 ? DBCOMPARE_EQ : DBCOMPARE_NE;
        return S_OK;
    }
    if (FAILED(FindBookmark(Rowset, size1, bookmark1, FALSE, &First)) ||
        FAILED(FindBookmark(Rowset, size2, bookmark2, FALSE, &Second)))
    {
        return DB_E_BADBOOKMARK;
    }
    *comparison = First < Second ? DBCOMPARE_LT : First > Second ? DBCOMPARE_GT : DBCOMPARE_EQ;
    return S_OK;
}

static HRESULT WINAPI rowset_GetRowsAt(IRowsetScroll *iface, HWATCHREGION region, HCHAPTER chapter, DBBKMARK size,
                                       const BYTE *bookmark, DBROWOFFSET offset, DBROWCOUNT count,
                                       DBCOUNTITEM *obtained, HROW **rows)
{
    SOURCES_ROWSET *Rowset = impl_from_IRowsetScroll(iface);
    HRESULT Status;
    ULONG Index;

    TRACE("(%p)->(%Iu %Iu %Iu %p %Id %Id %p %p)\n", Rowset, region, chapter, size, bookmark, offset, count, obtained,
          rows);

    if (!size || !bookmark || !obtained || !rows)
        return E_INVALIDARG;
    *obtained = 0;
    if (!count)
        return S_OK;
    Status = FindBookmark(Rowset, size, bookmark, TRUE, &Index);
    if (FAILED(Status))
        return Status;
    if (offset < 0 ? 0 - (ULONGLONG)offset > Index : (ULONGLONG)offset >= Rowset->RowCount - Index)
        return DB_E_BADSTARTPOSITION;

    EnterCriticalSection(&Rowset->Lock);
    Status = FetchAt(Rowset, Index + (LONG)offset, count, obtained, rows);
    LeaveCriticalSection(&Rowset->Lock);
    return Status;
}

static HRESULT WINAPI rowset_GetRowsByBookmark(IRowsetScroll *iface, HCHAPTER chapter, DBCOUNTITEM count,
                                               const DBBKMARK sizes[], const BYTE *bookmarks[], HROW rows[],
                                               DBROWSTATUS status[])
{
    SOURCES_ROWSET *Rowset = impl_from_IRowsetScroll(iface);
    DBCOUNTITEM i, Failed = 0;
    ULONG Index;

    TRACE("(%p)->(%Iu %Iu %p %p %p %p)\n", Rowset, chapter, count, sizes, bookmarks, rows, status);

    if (!sizes || !bookmarks || !rows)
        return E_INVALIDARG;
    EnterCriticalSection(&Rowset->Lock);
    for (i = 0; i < count; i++)
    {
        BOOL Found = bookmarks[i] && SUCCEEDED(FindBookmark(Rowset, sizes[i], bookmarks[i], FALSE, &Index));

        rows[i] = Found ? Index + 1 : DB_NULL_HROW;
        if (Found)
            Rowset->Rows[Index].References++;
        else
            Failed++;
        if (status)
            status[i] = Found ? DBROWSTATUS_S_OK : DBROWSTATUS_E_INVALID;
    }
    LeaveCriticalSection(&Rowset->Lock);
    return !Failed ? S_OK : Failed == count ? DB_E_ERRORSOCCURRED : DB_S_ERRORSOCCURRED;
}

static HRESULT WINAPI rowset_Hash(IRowsetScroll *iface, HCHAPTER chapter, DBBKMARK count, const DBBKMARK sizes[],
                                  const BYTE *bookmarks[], DBHASHVALUE values[], DBROWSTATUS status[])
{
    DBBKMARK i, Failed = 0;

    TRACE("(%p)->(%Iu %Iu %p %p %p %p)\n", iface, chapter, count, sizes, bookmarks, values, status);

    if (count && (!sizes || !bookmarks || !values))
        return E_INVALIDARG;
    for (i = 0; i < count; i++)
    {
        BOOL Valid = bookmarks[i] && sizes[i] == sizeof(ULONG);
        ULONG Value;

        if (Valid)
        {
            memcpy(&Value, bookmarks[i], sizeof(Value));
            values[i] = (LONG)Value;
        }
        else
        {
            Failed++;
        }
        if (status)
            status[i] = Valid ? DBROWSTATUS_S_OK : DBROWSTATUS_E_INVALID;
    }
    return !Failed ? S_OK : Failed == count ? DB_E_ERRORSOCCURRED : DB_S_ERRORSOCCURRED;
}

static HRESULT WINAPI rowset_GetApproximatePosition(IRowsetScroll *iface, HCHAPTER chapter, DBBKMARK size,
                                                    const BYTE *bookmark, DBCOUNTITEM *position, DBCOUNTITEM *rows)
{
    SOURCES_ROWSET *Rowset = impl_from_IRowsetScroll(iface);
    HRESULT Status;
    ULONG Index;

    TRACE("(%p)->(%Iu %Iu %p %p %p)\n", Rowset, chapter, size, bookmark, position, rows);

    if (size)
    {
        if (!bookmark)
            return E_INVALIDARG;
        Status = FindBookmark(Rowset, size, bookmark, TRUE, &Index);
        if (FAILED(Status))
            return Status;
        if (position)
            *position = Index + 1;
    }
    if (rows)
        *rows = Rowset->RowCount;
    return S_OK;
}

static HRESULT WINAPI rowset_GetRowsAtRatio(IRowsetScroll *iface, HWATCHREGION region, HCHAPTER chapter,
                                            DBCOUNTITEM numerator, DBCOUNTITEM denominator, DBROWCOUNT count,
                                            DBCOUNTITEM *obtained, HROW **rows)
{
    SOURCES_ROWSET *Rowset = impl_from_IRowsetScroll(iface);
    HRESULT Status;
    ULONG Index;

    TRACE("(%p)->(%Iu %Iu %Iu %Iu %Id %p %p)\n", Rowset, region, chapter, numerator, denominator, count, obtained,
          rows);

    if (!obtained || !rows)
        return E_INVALIDARG;
    *obtained = 0;
    if (!denominator || numerator > denominator)
        return DB_E_BADRATIO;
    if (!count)
        return S_OK;
    if (!Rowset->RowCount || (!numerator && count < 0) || (numerator == denominator && count > 0))
        return DB_S_ENDOFROWSET;
    Index = min((ULONG)((double)numerator / denominator * Rowset->RowCount + 0.5), Rowset->RowCount - 1);

    EnterCriticalSection(&Rowset->Lock);
    Status = FetchAt(Rowset, Index, count, obtained, rows);
    LeaveCriticalSection(&Rowset->Lock);
    return Status;
}

static const IRowsetScrollVtbl rowset_vtbl =
{
    rowset_QueryInterface,
    rowset_AddRef,
    rowset_Release,
    rowset_AddRefRows,
    rowset_GetData,
    rowset_GetNextRows,
    rowset_ReleaseRows,
    rowset_RestartPosition,
    rowset_Compare,
    rowset_GetRowsAt,
    rowset_GetRowsByBookmark,
    rowset_Hash,
    rowset_GetApproximatePosition,
    rowset_GetRowsAtRatio
};

static HRESULT WINAPI rowsetidentity_IsSameRow(IRowsetIdentity *iface, HROW row1, HROW row2)
{
    TRACE("(%p)->(%Iu %Iu)\n", iface, row1, row2);
    return row1 == row2 ? S_OK : S_FALSE;
}

static const IRowsetIdentityVtbl rowsetidentity_vtbl =
{
    rowsetidentity_QueryInterface,
    rowsetidentity_AddRef,
    rowsetidentity_Release,
    rowsetidentity_IsSameRow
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

static DBBINDSTATUS CheckBinding(SOURCES_ROWSET *Rowset, const DBBINDING *Binding)
{
    if (Binding->iOrdinal > ARRAY_SIZE(Columns))
        return DBBINDSTATUS_BADORDINAL;
    if (!Binding->dwPart || (Binding->dwPart & ~(DBPART_VALUE | DBPART_LENGTH | DBPART_STATUS)) ||
        Binding->dwMemOwner != DBMEMOWNER_CLIENTOWNED)
    {
        return DBBINDSTATUS_BADBINDINFO;
    }
    if (!Binding->iOrdinal)
    {
        if (Binding->wType == DBTYPE_EMPTY || Binding->wType == DBTYPE_NULL)
            return DBBINDSTATUS_BADBINDINFO;
        if (IDataConvert_CanConvert(Rowset->Convert, DBTYPE_UI4, Binding->wType & ~DBTYPE_BYREF) != S_OK &&
            (Binding->wType & ~DBTYPE_BYREF) != DBTYPE_BYTES)
        {
            return DBBINDSTATUS_UNSUPPORTEDCONVERSION;
        }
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
        DBBINDSTATUS Result = CheckBinding(Rowset, &bindings[i]);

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
    Info = CoTaskMemAlloc(sizeof(*Info) * (ARRAY_SIZE(Columns) + 1));
    Text = CoTaskMemAlloc(Length * sizeof(WCHAR));
    if (!Info || !Text)
    {
        CoTaskMemFree(Info);
        CoTaskMemFree(Text);
        return E_OUTOFMEMORY;
    }
    *strings = Text;
    memset(Info, 0, sizeof(*Info) * (ARRAY_SIZE(Columns) + 1));
    Info[0].dwFlags = DBCOLUMNFLAGS_ISBOOKMARK | DBCOLUMNFLAGS_ISFIXEDLENGTH;
    Info[0].ulColumnSize = sizeof(ULONG);
    Info[0].wType = DBTYPE_UI4;
    Info[0].bPrecision = 10;
    Info[0].bScale = 0xff;
    Info[0].columnid.eKind = DBKIND_GUID_PROPID;
    Info[0].columnid.uGuid.guid = SpecialColumn;
    Info[0].columnid.uName.ulPropid = BOOKMARK_PROPID;
    for (i = 1; i <= ARRAY_SIZE(Columns); i++)
    {
        const SOURCE_COLUMN *Column = &Columns[i - 1];

        wcscpy(Text, Column->Name);
        Info[i].pwszName = Text;
        Info[i].iOrdinal = i;
        Info[i].dwFlags = DBCOLUMNFLAGS_MAYBENULL;
        Info[i].wType = Column->Type;
        if (Column->Type == DBTYPE_WSTR)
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
    *count = ARRAY_SIZE(Columns) + 1;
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
        if (ids[i].eKind == DBKIND_GUID_PROPID && IsEqualGUID(&ids[i].uGuid.guid, &SpecialColumn) &&
            ids[i].uName.ulPropid == BOOKMARK_PROPID)
        {
            ordinals[i] = 0;
            continue;
        }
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
        case DBPROP_IRowsetIdentity:
        case DBPROP_IRowsetInfo:
        case DBPROP_IRowsetLocate:
        case DBPROP_IRowsetScroll:
        case DBPROP_ISupportErrorInfo:
        case DBPROP_BOOKMARKS:
        case DBPROP_BOOKMARKSKIPPED:
        case DBPROP_CANFETCHBACKWARDS:
        case DBPROP_CANHOLDROWS:
        case DBPROP_CANSCROLLBACKWARDS:
        case DBPROP_LITERALBOOKMARKS:
        case DBPROP_LITERALIDENTITY:
        case DBPROP_ORDEREDBOOKMARKS:
        case DBPROP_STRONGIDENTITY:
            V_VT(Value) = VT_BOOL;
            V_BOOL(Value) = VARIANT_TRUE;
            return TRUE;
        case DBPROP_BOOKMARKTYPE:
            V_VT(Value) = VT_I4;
            V_I4(Value) = DBPROPVAL_BMK_NUMERIC;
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
    DBPROP_IAccessor, DBPROP_IColumnsInfo, DBPROP_IConvertType, DBPROP_IRowset, DBPROP_IRowsetIdentity,
    DBPROP_IRowsetInfo, DBPROP_IRowsetLocate, DBPROP_IRowsetScroll, DBPROP_ISupportErrorInfo, DBPROP_BOOKMARKS,
    DBPROP_BOOKMARKSKIPPED, DBPROP_BOOKMARKTYPE, DBPROP_CANFETCHBACKWARDS, DBPROP_CANHOLDROWS,
    DBPROP_CANSCROLLBACKWARDS, DBPROP_LITERALBOOKMARKS, DBPROP_LITERALIDENTITY, DBPROP_MAXOPENROWS,
    DBPROP_ORDEREDBOOKMARKS, DBPROP_STRONGIDENTITY, DBPROP_UPDATABILITY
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
    if (!ordinal)
        return Rowset_QueryInterface(impl_from_IRowsetInfo(iface), riid, (void **)rowset);
    if (ordinal > ARRAY_SIZE(Columns))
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
    Status = create_rowset_convert((void **)&Convert);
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
    Rowset->IRowsetScroll_iface.lpVtbl = &rowset_vtbl;
    Rowset->IAccessor_iface.lpVtbl = &accessor_vtbl;
    Rowset->IColumnsInfo_iface.lpVtbl = &columnsinfo_vtbl;
    Rowset->IConvertType_iface.lpVtbl = &converttype_vtbl;
    Rowset->IRowsetIdentity_iface.lpVtbl = &rowsetidentity_vtbl;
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
