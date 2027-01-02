/*
 * PROJECT:     LiberNT OLE DB core components
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Read-only rowset kept in memory
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS

#include <limits.h>
#include <stddef.h>

#include "windef.h"
#include "winbase.h"
#include "winnls.h"
#include "ole2.h"
#include "olectl.h"
#include "msdadc.h"
#include "oledb.h"
#include "oledberr.h"

#include "oledb_private.h"
#include "rowset.h"

#include "wine/debug.h"

WINE_DEFAULT_DEBUG_CHANNEL(oledb);

#define BOOKMARK_PROPID 2
#define COLUMN_IS_ROWID 0x100
#define LAST_OPERATOR DBCOMPAREOPS_NOTCONTAINS
#define FILTER_E_BADCOMPAREOP ((HRESULT)0x80040E5F)
#define PROP_IRowsetExactScroll 0x9A

struct IParentRowset
{
    const struct IParentRowsetVtbl *lpVtbl;
};

struct IRowsetRefresh
{
    const struct IRowsetRefreshVtbl *lpVtbl;
};

struct IViewSort
{
    const struct IViewSortVtbl *lpVtbl;
};

typedef struct
{
    ULONG References;
    DBCOUNTITEM Count;
    DBLENGTH RowSize;
    DBBINDING *Bindings;
} ACCESSOR;

typedef struct
{
    LONG References;
    ULONG *Order;
    ULONG Count;
    ULONG Position;
    BOOL Moved;
} CURSOR;

typedef struct
{
    DWORD Cookie;
    DWORD Global;
    BYTE Unwanted[DBREASON_ROW_ACTIVATE + 1];
} SINK;

typedef struct
{
    IConnectionPoint IConnectionPoint_iface;
    ROWSET *Rowset;
    const IID *Iid;
    SINK *Sinks;
    ULONG SinkCount;
    DWORD LastCookie;
} CONNECTION_POINT;

enum
{
    POINT_NOTIFY,
    POINT_ASYNCH,
    POINT_COUNT
};

typedef enum
{
    READONLY_VALUE,
    WRITABLE,
    IGNORED,
    LIMITED
} PROPERTY_ACCESS;

typedef struct
{
    DBPROPID Id;
    VARTYPE Type;
    LONG Value;
    PROPERTY_ACCESS Access;
} ROWSET_PROPERTY;

static const ROWSET_PROPERTY RowsetProperties[] =
{
    { DBPROP_IAccessor, VT_BOOL, VARIANT_TRUE, READONLY_VALUE },
    { DBPROP_IChapteredRowset, VT_BOOL, VARIANT_TRUE, WRITABLE },
    { DBPROP_IColumnsInfo, VT_BOOL, VARIANT_TRUE, READONLY_VALUE },
    { DBPROP_IColumnsRowset, VT_BOOL, VARIANT_TRUE, READONLY_VALUE },
    { DBPROP_IConnectionPointContainer, VT_BOOL, VARIANT_TRUE, READONLY_VALUE },
    { DBPROP_IConvertType, VT_BOOL, VARIANT_TRUE, READONLY_VALUE },
    { DBPROP_ILockBytes, VT_BOOL, VARIANT_FALSE, READONLY_VALUE },
    { DBPROP_IRowset, VT_BOOL, VARIANT_TRUE, READONLY_VALUE },
    { DBPROP_IDBAsynchStatus, VT_BOOL, VARIANT_FALSE, WRITABLE },
    { DBPROP_IParentRowset, VT_BOOL, VARIANT_TRUE, READONLY_VALUE },
    { DBPROP_IRowsetChange, VT_BOOL, VARIANT_FALSE, IGNORED },
    { PROP_IRowsetExactScroll, VT_BOOL, VARIANT_TRUE, READONLY_VALUE },
    { DBPROP_IRowsetFind, VT_BOOL, VARIANT_TRUE, WRITABLE },
    { DBPROP_IRowsetIdentity, VT_BOOL, VARIANT_TRUE, READONLY_VALUE },
    { DBPROP_IRowsetInfo, VT_BOOL, VARIANT_TRUE, READONLY_VALUE },
    { DBPROP_IRowsetLocate, VT_BOOL, VARIANT_TRUE, READONLY_VALUE },
    { DBPROP_IRowsetRefresh, VT_BOOL, VARIANT_TRUE, WRITABLE },
    { DBPROP_IRowsetResynch, VT_BOOL, VARIANT_FALSE, READONLY_VALUE },
    { DBPROP_IRowsetScroll, VT_BOOL, VARIANT_TRUE, READONLY_VALUE },
    { DBPROP_IRowsetUpdate, VT_BOOL, VARIANT_FALSE, IGNORED },
    { DBPROP_IRowsetView, VT_BOOL, VARIANT_TRUE, WRITABLE },
    { DBPROP_IRowsetIndex, VT_BOOL, VARIANT_FALSE, READONLY_VALUE },
    { DBPROP_ISequentialStream, VT_BOOL, VARIANT_TRUE, READONLY_VALUE },
    { DBPROP_IStorage, VT_BOOL, VARIANT_FALSE, READONLY_VALUE },
    { DBPROP_IStream, VT_BOOL, VARIANT_FALSE, READONLY_VALUE },
    { DBPROP_ISupportErrorInfo, VT_BOOL, VARIANT_TRUE, READONLY_VALUE },
    { DBPROP_ABORTPRESERVE, VT_BOOL, VARIANT_TRUE, READONLY_VALUE },
    { DBPROP_ACCESSORDER, VT_I4, DBPROPVAL_AO_RANDOM, READONLY_VALUE },
    { DBPROP_APPENDONLY, VT_BOOL, VARIANT_FALSE, WRITABLE },
    { DBPROP_BLOCKINGSTORAGEOBJECTS, VT_BOOL, VARIANT_FALSE, WRITABLE },
    { DBPROP_BOOKMARKS, VT_BOOL, VARIANT_TRUE, READONLY_VALUE },
    { DBPROP_BOOKMARKSKIPPED, VT_BOOL, VARIANT_TRUE, READONLY_VALUE },
    { DBPROP_BOOKMARKTYPE, VT_I4, DBPROPVAL_BMK_NUMERIC, READONLY_VALUE },
    { DBPROP_CACHEDEFERRED, VT_BOOL, VARIANT_FALSE, READONLY_VALUE },
    { DBPROP_CANFETCHBACKWARDS, VT_BOOL, VARIANT_TRUE, READONLY_VALUE },
    { DBPROP_CANHOLDROWS, VT_BOOL, VARIANT_TRUE, WRITABLE },
    { DBPROP_CANSCROLLBACKWARDS, VT_BOOL, VARIANT_TRUE, READONLY_VALUE },
    { DBPROP_CHANGEINSERTEDROWS, VT_BOOL, VARIANT_TRUE, READONLY_VALUE },
    { DBPROP_COLUMNRESTRICT, VT_BOOL, VARIANT_FALSE, READONLY_VALUE },
    { DBPROP_COMMANDTIMEOUT, VT_I4, 0, WRITABLE },
    { DBPROP_COMMITPRESERVE, VT_BOOL, VARIANT_TRUE, READONLY_VALUE },
    { DBPROP_DEFERRED, VT_BOOL, VARIANT_FALSE, READONLY_VALUE },
    { DBPROP_DELAYSTORAGEOBJECTS, VT_BOOL, VARIANT_TRUE, READONLY_VALUE },
    { DBPROP_FILTERCOMPAREOPS, VT_I4, 0x1B, READONLY_VALUE },
    { DBPROP_FINDCOMPAREOPS, VT_I4, 0x1B, READONLY_VALUE },
    { DBPROP_HIDDENCOLUMNS, VT_I4, 0, READONLY_VALUE },
    { DBPROP_IMMOBILEROWS, VT_BOOL, VARIANT_TRUE, READONLY_VALUE },
    { DBPROP_LITERALBOOKMARKS, VT_BOOL, VARIANT_TRUE, READONLY_VALUE },
    { DBPROP_LITERALIDENTITY, VT_BOOL, VARIANT_TRUE, READONLY_VALUE },
    { DBPROP_MAXOPENROWS, VT_I4, 0, READONLY_VALUE },
    { DBPROP_MAXPENDINGROWS, VT_I4, 0, READONLY_VALUE },
    { DBPROP_MAXROWS, VT_I4, 0, WRITABLE },
    { DBPROP_MAYWRITECOLUMN, VT_BOOL, VARIANT_FALSE, READONLY_VALUE },
    { DBPROP_MEMORYUSAGE, VT_I4, 0, READONLY_VALUE },
    { DBPROP_NOTIFICATIONGRANULARITY, VT_I4, 1, READONLY_VALUE },
    { DBPROP_NOTIFICATIONPHASES, VT_I4, 0x1F, READONLY_VALUE },
    { DBPROP_NOTIFYCOLUMNSET, VT_I4, 3, READONLY_VALUE },
    { DBPROP_NOTIFYROWDELETE, VT_I4, 3, READONLY_VALUE },
    { DBPROP_NOTIFYROWFIRSTCHANGE, VT_I4, 3, READONLY_VALUE },
    { DBPROP_NOTIFYROWINSERT, VT_I4, 3, READONLY_VALUE },
    { DBPROP_NOTIFYROWRESYNCH, VT_I4, 3, READONLY_VALUE },
    { DBPROP_NOTIFYROWSETRELEASE, VT_I4, 3, READONLY_VALUE },
    { DBPROP_NOTIFYROWSETFETCHPOSITIONCHANGE, VT_I4, 3, READONLY_VALUE },
    { DBPROP_NOTIFYROWUNDOCHANGE, VT_I4, 3, READONLY_VALUE },
    { DBPROP_NOTIFYROWUNDODELETE, VT_I4, 3, READONLY_VALUE },
    { DBPROP_NOTIFYROWUNDOINSERT, VT_I4, 3, READONLY_VALUE },
    { DBPROP_NOTIFYROWUPDATE, VT_I4, 3, READONLY_VALUE },
    { DBPROP_ORDEREDBOOKMARKS, VT_BOOL, VARIANT_TRUE, READONLY_VALUE },
    { DBPROP_OTHERINSERT, VT_BOOL, VARIANT_FALSE, READONLY_VALUE },
    { DBPROP_OTHERUPDATEDELETE, VT_BOOL, VARIANT_FALSE, READONLY_VALUE },
    { DBPROP_OWNINSERT, VT_BOOL, VARIANT_TRUE, READONLY_VALUE },
    { DBPROP_OWNUPDATEDELETE, VT_BOOL, VARIANT_TRUE, READONLY_VALUE },
    { DBPROP_QUICKRESTART, VT_BOOL, VARIANT_TRUE, READONLY_VALUE },
    { DBPROP_REENTRANTEVENTS, VT_BOOL, VARIANT_TRUE, READONLY_VALUE },
    { DBPROP_REMOVEDELETED, VT_BOOL, VARIANT_TRUE, READONLY_VALUE },
    { DBPROP_REPORTMULTIPLECHANGES, VT_BOOL, VARIANT_FALSE, READONLY_VALUE },
    { DBPROP_RETURNPENDINGINSERTS, VT_BOOL, VARIANT_TRUE, READONLY_VALUE },
    { DBPROP_ROWRESTRICT, VT_BOOL, VARIANT_FALSE, READONLY_VALUE },
    { DBPROP_ROWSET_ASYNCH, VT_I4, 0x10, LIMITED },
    { DBPROP_ROWTHREADMODEL, VT_I4, DBPROPVAL_RT_FREETHREAD, READONLY_VALUE },
    { DBPROP_SERVERCURSOR, VT_BOOL, VARIANT_FALSE, READONLY_VALUE },
    { DBPROP_STRONGIDENTITY, VT_BOOL, VARIANT_TRUE, READONLY_VALUE },
    { DBPROP_TRANSACTEDOBJECT, VT_BOOL, VARIANT_FALSE, READONLY_VALUE },
    { DBPROP_UNIQUEROWS, VT_BOOL, VARIANT_FALSE, READONLY_VALUE },
    { DBPROP_UPDATABILITY, VT_I4, 7, WRITABLE },
};

struct ROWSET
{
    IUnknown IUnknown_inner;
    IRowsetExactScroll IRowsetExactScroll_iface;
    IAccessor IAccessor_iface;
    IChapteredRowset IChapteredRowset_iface;
    IColumnsInfo IColumnsInfo_iface;
    IColumnsRowset IColumnsRowset_iface;
    IConnectionPointContainer IConnectionPointContainer_iface;
    IConvertType IConvertType_iface;
    IParentRowset IParentRowset_iface;
    IRowsetFind IRowsetFind_iface;
    IRowsetIdentity IRowsetIdentity_iface;
    IRowsetInfo IRowsetInfo_iface;
    IRowsetRefresh IRowsetRefresh_iface;
    IRowsetView IRowsetView_iface;
    ISupportErrorInfo ISupportErrorInfo_iface;
    CONNECTION_POINT Points[POINT_COUNT];
    IUnknown *Outer;
    IUnknown *Marshaler;
    IGlobalInterfaceTable *Globals;
    LONG References;
    CRITICAL_SECTION Lock;
    IDataConvert *Convert;
    ROWSET_COLUMN *Columns;
    ULONG ColumnCount;
    ROWSET_CELL *Cells;
    LONG *RowReferences;
    ULONG RowCount;
    ULONG Capacity;
    CURSOR Natural;
    CURSOR **Chapters;
    ULONG ChapterCount;
    ACCESSOR *Accessors;
    ULONG AccessorCount;
    LONG Values[ARRAY_SIZE(RowsetProperties)];
};

typedef struct
{
    IViewChapter IViewChapter_iface;
    IViewFilter IViewFilter_iface;
    IViewSort IViewSort_iface;
    LONG References;
    ROWSET *Rowset;
    ULONG SortCount;
    DBORDINAL *SortColumns;
    DBSORT *SortOrders;
    BOOL *Kept;
} VIEW;

typedef struct
{
    const ROWSET_COLUMN *Column;
    ULONG Index;
    BOOL Truncated;
    ROWSET_CELL Cell;
} CRITERION;

static const IID IID_IParentRowset =
    { 0x0c733aaa, 0x2a1c, 0x11ce, { 0xad, 0xe5, 0x00, 0xaa, 0x00, 0x44, 0x77, 0x3d } };
static const IID IID_IRowsetRefresh =
    { 0x0c733aa9, 0x2a1c, 0x11ce, { 0xad, 0xe5, 0x00, 0xaa, 0x00, 0x44, 0x77, 0x3d } };
static const IID IID_IViewSort =
    { 0x0c733a9a, 0x2a1c, 0x11ce, { 0xad, 0xe5, 0x00, 0xaa, 0x00, 0x44, 0x77, 0x3d } };
static const GUID SpecialColumn =
    { 0xc8b52232, 0x5cf3, 0x11ce, { 0xad, 0xe5, 0x00, 0xaa, 0x00, 0x44, 0x77, 0x3d } };
static const GUID ColumnIds = DBCIDGUID;

#define DEFINE_IMPL(type) \
static inline ROWSET *impl_from_##type(type *iface) \
{ \
    return CONTAINING_RECORD(iface, ROWSET, type##_iface); \
}

DEFINE_IMPL(IRowsetExactScroll)
DEFINE_IMPL(IAccessor)
DEFINE_IMPL(IChapteredRowset)
DEFINE_IMPL(IColumnsInfo)
DEFINE_IMPL(IColumnsRowset)
DEFINE_IMPL(IConnectionPointContainer)
DEFINE_IMPL(IConvertType)
DEFINE_IMPL(IParentRowset)
DEFINE_IMPL(IRowsetFind)
DEFINE_IMPL(IRowsetIdentity)
DEFINE_IMPL(IRowsetInfo)
DEFINE_IMPL(IRowsetRefresh)
DEFINE_IMPL(IRowsetView)
DEFINE_IMPL(ISupportErrorInfo)

static inline ROWSET *impl_from_IUnknown(IUnknown *iface)
{
    return CONTAINING_RECORD(iface, ROWSET, IUnknown_inner);
}

static inline CONNECTION_POINT *impl_from_IConnectionPoint(IConnectionPoint *iface)
{
    return CONTAINING_RECORD(iface, CONNECTION_POINT, IConnectionPoint_iface);
}

#define DEFINE_UNKNOWN(prefix, type) \
static HRESULT WINAPI prefix##_QueryInterface(type *iface, REFIID riid, void **out) \
{ \
    return IUnknown_QueryInterface(impl_from_##type(iface)->Outer, riid, out); \
} \
static ULONG WINAPI prefix##_AddRef(type *iface) \
{ \
    return IUnknown_AddRef(impl_from_##type(iface)->Outer); \
} \
static ULONG WINAPI prefix##_Release(type *iface) \
{ \
    return IUnknown_Release(impl_from_##type(iface)->Outer); \
}

DEFINE_UNKNOWN(rowset, IRowsetExactScroll)
DEFINE_UNKNOWN(accessor, IAccessor)
DEFINE_UNKNOWN(chapters, IChapteredRowset)
DEFINE_UNKNOWN(columnsinfo, IColumnsInfo)
DEFINE_UNKNOWN(columnsrowset, IColumnsRowset)
DEFINE_UNKNOWN(container, IConnectionPointContainer)
DEFINE_UNKNOWN(converttype, IConvertType)
DEFINE_UNKNOWN(parent, IParentRowset)
DEFINE_UNKNOWN(find, IRowsetFind)
DEFINE_UNKNOWN(identity, IRowsetIdentity)
DEFINE_UNKNOWN(rowsetinfo, IRowsetInfo)
DEFINE_UNKNOWN(refresh, IRowsetRefresh)
DEFINE_UNKNOWN(rowsetview, IRowsetView)
DEFINE_UNKNOWN(supporterror, ISupportErrorInfo)

static inline ROWSET_CELL *GetCell(ROWSET *Rowset, ULONG Row, ULONG Column)
{
    return &Rowset->Cells[Row * Rowset->ColumnCount + Column];
}

static BOOL TakeNextSink(CONNECTION_POINT *Point, DWORD Previous, DBREASON Reason, DBEVENTPHASE Phase, DWORD *Cookie,
                         DWORD *Global)
{
    BOOL Found = FALSE;
    ULONG i;

    EnterCriticalSection(&Point->Rowset->Lock);
    for (i = 0; i < Point->SinkCount && !Found; i++)
    {
        if (Point->Sinks[i].Cookie <= Previous || (Point->Sinks[i].Unwanted[Reason] & (1 << Phase)))
            continue;
        *Cookie = Point->Sinks[i].Cookie;
        *Global = Point->Sinks[i].Global;
        Found = TRUE;
    }
    LeaveCriticalSection(&Point->Rowset->Lock);
    return Found;
}

static void RefuseEvents(CONNECTION_POINT *Point, DWORD Cookie, DBREASON Reason, BYTE Phases)
{
    ULONG i;

    EnterCriticalSection(&Point->Rowset->Lock);
    for (i = 0; i < Point->SinkCount; i++)
    {
        if (Point->Sinks[i].Cookie == Cookie)
            Point->Sinks[i].Unwanted[Reason] |= Phases;
    }
    LeaveCriticalSection(&Point->Rowset->Lock);
}

static DWORD Notify(ROWSET *Rowset, DBREASON Reason, DBEVENTPHASE Phase, DWORD Last, DBCOUNTITEM Count,
                    const HROW *Rows)
{
    BOOL CantDeny = Phase != DBEVENTPHASE_OKTODO && Phase != DBEVENTPHASE_ABOUTTODO;
    CONNECTION_POINT *Point = &Rowset->Points[POINT_NOTIFY];
    DWORD Cookie = 0, Global;
    IRowsetNotify *Sink;
    HRESULT Status;

    while (TakeNextSink(Point, Cookie, Reason, Phase, &Cookie, &Global) && Cookie <= Last)
    {
        if (FAILED(IGlobalInterfaceTable_GetInterfaceFromGlobal(Rowset->Globals, Global, &IID_IRowsetNotify,
                                                                (void **)&Sink)))
        {
            continue;
        }
        if (Rows)
        {
            Status = IRowsetNotify_OnRowChange(Sink, (IRowset *)&Rowset->IRowsetExactScroll_iface, Count, Rows,
                                               Reason, Phase, CantDeny);
        }
        else
        {
            Status = IRowsetNotify_OnRowsetChange(Sink, (IRowset *)&Rowset->IRowsetExactScroll_iface, Reason, Phase,
                                                  CantDeny);
        }
        IRowsetNotify_Release(Sink);
        if (Status == DB_S_UNWANTEDPHASE)
            RefuseEvents(Point, Cookie, Reason, 1 << Phase);
        else if (Status == DB_S_UNWANTEDREASON)
            RefuseEvents(Point, Cookie, Reason, 0xFF);
        else if (Status == S_FALSE && !CantDeny)
            return Cookie;
    }
    return 0;
}

static HRESULT BeginMove(ROWSET *Rowset)
{
    DWORD Denied = Notify(Rowset, DBREASON_ROWSET_FETCHPOSITIONCHANGE, DBEVENTPHASE_OKTODO, MAXDWORD, 0, NULL);
    DWORD Last = Denied;

    if (!Denied)
    {
        Denied = Notify(Rowset, DBREASON_ROWSET_FETCHPOSITIONCHANGE, DBEVENTPHASE_ABOUTTODO, MAXDWORD, 0, NULL);
        Last = MAXDWORD;
    }
    if (!Denied)
        return S_OK;
    Notify(Rowset, DBREASON_ROWSET_FETCHPOSITIONCHANGE, DBEVENTPHASE_FAILEDTODO, Last, 0, NULL);
    return DB_E_CANCELED;
}

static void EndMove(ROWSET *Rowset, BOOL Moved)
{
    if (!Moved)
    {
        Notify(Rowset, DBREASON_ROWSET_FETCHPOSITIONCHANGE, DBEVENTPHASE_FAILEDTODO, MAXDWORD, 0, NULL);
        return;
    }
    Notify(Rowset, DBREASON_ROWSET_FETCHPOSITIONCHANGE, DBEVENTPHASE_SYNCHAFTER, MAXDWORD, 0, NULL);
    Notify(Rowset, DBREASON_ROWSET_FETCHPOSITIONCHANGE, DBEVENTPHASE_DIDEVENT, MAXDWORD, 0, NULL);
}

static void RowsActivated(ROWSET *Rowset, DBCOUNTITEM Count, const HROW *Rows)
{
    if (!Count)
        return;
    IUnknown_AddRef(Rowset->Outer);
    Notify(Rowset, DBREASON_ROW_ACTIVATE, DBEVENTPHASE_DIDEVENT, MAXDWORD, Count, Rows);
    IUnknown_Release(Rowset->Outer);
}

static void DestroyRowsetCursor(CURSOR *Cursor)
{
    if (Cursor)
        free(Cursor->Order);
    free(Cursor);
}

void destroy_rowset(ROWSET *Rowset)
{
    ULONG i, j;

    for (i = 0; i < POINT_COUNT; i++)
    {
        for (j = 0; j < Rowset->Points[i].SinkCount; j++)
            IGlobalInterfaceTable_RevokeInterfaceFromGlobal(Rowset->Globals, Rowset->Points[i].Sinks[j].Global);
        free(Rowset->Points[i].Sinks);
    }
    for (i = 0; i < Rowset->ChapterCount; i++)
        DestroyRowsetCursor(Rowset->Chapters[i]);
    free(Rowset->Chapters);
    for (i = 0; i < Rowset->AccessorCount; i++)
        free(Rowset->Accessors[i].Bindings);
    free(Rowset->Accessors);
    for (i = 0; i < Rowset->RowCount; i++)
    {
        for (j = 0; j < Rowset->ColumnCount; j++)
        {
            if (Rowset->Columns[j].Type == DBTYPE_WSTR)
                free(GetCell(Rowset, i, j)->Text);
        }
    }
    free(Rowset->Cells);
    free(Rowset->RowReferences);
    free(Rowset->Columns);
    if (Rowset->Marshaler)
        IUnknown_Release(Rowset->Marshaler);
    if (Rowset->Globals)
        IGlobalInterfaceTable_Release(Rowset->Globals);
    if (Rowset->Convert)
        IDataConvert_Release(Rowset->Convert);
    DeleteCriticalSection(&Rowset->Lock);
    free(Rowset);
}

static HRESULT WINAPI inner_QueryInterface(IUnknown *iface, REFIID riid, void **out)
{
    ROWSET *Rowset = impl_from_IUnknown(iface);

    TRACE("(%p)->(%s, %p)\n", Rowset, debugstr_guid(riid), out);

    if (!out)
        return E_INVALIDARG;
    *out = NULL;
    if (IsEqualIID(riid, &IID_IUnknown))
        *out = &Rowset->IUnknown_inner;
    else if (IsEqualIID(riid, &IID_IRowset) || IsEqualIID(riid, &IID_IRowsetLocate) ||
             IsEqualIID(riid, &IID_IRowsetScroll) || IsEqualIID(riid, &IID_IRowsetExactScroll))
    {
        *out = &Rowset->IRowsetExactScroll_iface;
    }
    else if (IsEqualIID(riid, &IID_IAccessor))
        *out = &Rowset->IAccessor_iface;
    else if (IsEqualIID(riid, &IID_IChapteredRowset))
        *out = &Rowset->IChapteredRowset_iface;
    else if (IsEqualIID(riid, &IID_IColumnsInfo))
        *out = &Rowset->IColumnsInfo_iface;
    else if (IsEqualIID(riid, &IID_IColumnsRowset))
        *out = &Rowset->IColumnsRowset_iface;
    else if (IsEqualIID(riid, &IID_IConnectionPointContainer))
        *out = &Rowset->IConnectionPointContainer_iface;
    else if (IsEqualIID(riid, &IID_IConvertType))
        *out = &Rowset->IConvertType_iface;
    else if (IsEqualIID(riid, &IID_IParentRowset))
        *out = &Rowset->IParentRowset_iface;
    else if (IsEqualIID(riid, &IID_IRowsetFind))
        *out = &Rowset->IRowsetFind_iface;
    else if (IsEqualIID(riid, &IID_IRowsetIdentity))
        *out = &Rowset->IRowsetIdentity_iface;
    else if (IsEqualIID(riid, &IID_IRowsetInfo))
        *out = &Rowset->IRowsetInfo_iface;
    else if (IsEqualIID(riid, &IID_IRowsetRefresh))
        *out = &Rowset->IRowsetRefresh_iface;
    else if (IsEqualIID(riid, &IID_IRowsetView))
        *out = &Rowset->IRowsetView_iface;
    else if (IsEqualIID(riid, &IID_ISupportErrorInfo))
        *out = &Rowset->ISupportErrorInfo_iface;
    else if (IsEqualIID(riid, &IID_IMarshal))
        return IUnknown_QueryInterface(Rowset->Marshaler, riid, out);
    else
        return E_NOINTERFACE;
    IUnknown_AddRef((IUnknown *)*out);
    return S_OK;
}

static ULONG WINAPI inner_AddRef(IUnknown *iface)
{
    return InterlockedIncrement(&impl_from_IUnknown(iface)->References);
}

static ULONG WINAPI inner_Release(IUnknown *iface)
{
    ROWSET *Rowset = impl_from_IUnknown(iface);
    ULONG References = InterlockedDecrement(&Rowset->References);

    if (!References)
    {
        Rowset->References = 1;
        Notify(Rowset, DBREASON_ROWSET_RELEASE, DBEVENTPHASE_DIDEVENT, MAXDWORD, 0, NULL);
        destroy_rowset(Rowset);
    }
    return References;
}

static const IUnknownVtbl inner_vtbl =
{
    inner_QueryInterface,
    inner_AddRef,
    inner_Release
};

static BOOL IsHeld(ROWSET *Rowset, HROW Row)
{
    return Row && Row <= Rowset->RowCount && Rowset->RowReferences[Row - 1];
}

static ACCESSOR *GetAccessor(ROWSET *Rowset, HACCESSOR Accessor)
{
    if (!Accessor || Accessor > Rowset->AccessorCount || !Rowset->Accessors[Accessor - 1].References)
        return NULL;
    return &Rowset->Accessors[Accessor - 1];
}

static CURSOR *GetRowsetCursor(ROWSET *Rowset, HCHAPTER Chapter)
{
    if (Chapter == DB_NULL_HCHAPTER)
        return &Rowset->Natural;
    return Chapter <= Rowset->ChapterCount ? Rowset->Chapters[Chapter - 1] : NULL;
}

static ULONG GetCursorRow(const CURSOR *Cursor, ULONG Index)
{
    return Cursor->Order ? Cursor->Order[Index] : Index;
}

static HRESULT GetErrorsStatus(DBCOUNTITEM Failed, DBCOUNTITEM Total)
{
    if (!Failed)
        return S_OK;
    return Failed == Total ? DB_E_ERRORSOCCURRED : DB_S_ERRORSOCCURRED;
}

static HRESULT WINAPI rowset_AddRefRows(IRowsetExactScroll *iface, DBCOUNTITEM count, const HROW rows[],
                                        DBREFCOUNT refs[], DBROWSTATUS status[])
{
    ROWSET *Rowset = impl_from_IRowsetExactScroll(iface);
    DBCOUNTITEM i, Failed = 0;

    TRACE("(%p)->(%Iu %p %p %p)\n", Rowset, count, rows, refs, status);

    if (count && !rows)
        return E_INVALIDARG;
    EnterCriticalSection(&Rowset->Lock);
    for (i = 0; i < count; i++)
    {
        BOOL Held = IsHeld(Rowset, rows[i]);

        if (Held)
            Rowset->RowReferences[rows[i] - 1]++;
        else
            Failed++;
        if (refs)
            refs[i] = Held ? Rowset->RowReferences[rows[i] - 1] : 0;
        if (status)
            status[i] = Held ? DBROWSTATUS_S_OK : DBROWSTATUS_E_INVALID;
    }
    LeaveCriticalSection(&Rowset->Lock);
    return GetErrorsStatus(Failed, count);
}

static DBLENGTH GetCellSource(DBTYPE Type, const ROWSET_CELL *Cell, void **Source)
{
    static const WCHAR Empty[] = L"";

    *Source = (void *)&Cell->Guid;
    if (!Cell->Present)
    {
        *Source = (void *)Empty;
        return 0;
    }
    switch (Type)
    {
        case DBTYPE_WSTR:
            *Source = Cell->Text;
            return wcslen(Cell->Text) * sizeof(WCHAR);
        case DBTYPE_GUID:
            return sizeof(GUID);
        case DBTYPE_UI8:
            return sizeof(ULONGLONG);
        case DBTYPE_UI4:
            return sizeof(ULONG);
        default:
            return sizeof(USHORT);
    }
}

static HRESULT ConvertColumn(ROWSET *Rowset, ULONG Row, const DBBINDING *Binding, BYTE *Data, DBSTATUS *Result)
{
    DBLENGTH SourceLength, Length = 0;
    const ROWSET_CELL *Cell = NULL;
    ULONG Bookmark = Row + 1;
    HRESULT Status = S_OK;
    void *Source;
    DBTYPE Type;

    if (Binding->iOrdinal)
    {
        Type = Rowset->Columns[Binding->iOrdinal - 1].Type;
        Cell = GetCell(Rowset, Row, Binding->iOrdinal - 1);
        SourceLength = GetCellSource(Type, Cell, &Source);
    }
    else
    {
        Type = (Binding->wType & ~DBTYPE_BYREF) == DBTYPE_BYTES ? DBTYPE_BYTES : DBTYPE_UI4;
        Source = &Bookmark;
        SourceLength = sizeof(Bookmark);
    }
    *Result = DBSTATUS_S_OK;

    if (Cell && !Cell->Present)
    {
        if ((Binding->dwPart & DBPART_VALUE) && Binding->wType == DBTYPE_VARIANT)
        {
            memset(Data + Binding->obValue, 0, sizeof(VARIANT));
            V_VT((VARIANT *)(Data + Binding->obValue)) = VT_NULL;
        }
        *Result = DBSTATUS_S_ISNULL;
        goto Done;
    }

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
    }
    else
    {
        Status = IDataConvert_GetConversionSize(Rowset->Convert, Type, Binding->wType, &SourceLength, &Length, Source);
    }
    if (FAILED(Status) && *Result == DBSTATUS_S_OK)
        *Result = DBSTATUS_E_CANTCONVERTVALUE;

Done:
    if (Binding->dwPart & DBPART_LENGTH)
        *(DBLENGTH *)(Data + Binding->obLength) = SUCCEEDED(Status) ? Length : 0;
    if (Binding->dwPart & DBPART_STATUS)
        *(DBSTATUS *)(Data + Binding->obStatus) = *Result;
    return Status;
}

static HRESULT WINAPI rowset_GetData(IRowsetExactScroll *iface, HROW row, HACCESSOR accessor, void *data)
{
    ROWSET *Rowset = impl_from_IRowsetExactScroll(iface);
    DBCOUNTITEM i, Failed = 0;
    HRESULT Status = S_OK;
    ACCESSOR *Accessor;
    DBSTATUS Result;

    TRACE("(%p)->(%Iu %Iu %p)\n", Rowset, row, accessor, data);

    EnterCriticalSection(&Rowset->Lock);
    Accessor = GetAccessor(Rowset, accessor);
    if (!Accessor)
        Status = DB_E_BADACCESSORHANDLE;
    else if (!IsHeld(Rowset, row))
        Status = DB_E_BADROWHANDLE;
    else if (Accessor->Count && !data)
        Status = E_INVALIDARG;
    if (SUCCEEDED(Status))
    {
        for (i = 0; i < Accessor->Count; i++)
        {
            if (FAILED(ConvertColumn(Rowset, row - 1, &Accessor->Bindings[i], data, &Result)))
                Failed++;
        }
        Status = GetErrorsStatus(Failed, Accessor->Count);
    }
    LeaveCriticalSection(&Rowset->Lock);
    return Status;
}

static HRESULT HoldRows(ROWSET *Rowset, const CURSOR *Cursor, ULONG First, DBROWCOUNT Count, DBCOUNTITEM *Obtained,
                        HROW **Rows)
{
    BOOL Backward = Count < 0;
    ULONGLONG Wanted = Backward ? 0 - (ULONGLONG)Count : (ULONGLONG)Count;
    ULONG Available = Backward ? First + 1 : Cursor->Count - First;
    ULONG Fetch = (ULONG)min(Wanted, Available), i;

    if (Fetch && !*Rows)
    {
        *Rows = CoTaskMemAlloc(Fetch * sizeof(**Rows));
        if (!*Rows)
            return E_OUTOFMEMORY;
    }
    for (i = 0; i < Fetch; i++)
    {
        ULONG Row = GetCursorRow(Cursor, Backward ? First - i : First + i);

        Rowset->RowReferences[Row]++;
        (*Rows)[i] = Row + 1;
    }
    *Obtained = Fetch;
    return Fetch < Wanted ? DB_S_ENDOFROWSET : S_OK;
}

static BOOL GetStart(const CURSOR *Cursor, DBROWOFFSET Offset, BOOL Backward, ULONG *Start)
{
    ULONG Position = Cursor->Position;

    if (!Cursor->Moved && (Offset < 0 || (!Offset && Backward)))
        Position = Cursor->Count;
    if (Offset < 0 ? 0 - (ULONGLONG)Offset > Position : (ULONGLONG)Offset > Cursor->Count - Position)
        return FALSE;
    *Start = Position + (LONG)Offset;
    return TRUE;
}

static HRESULT WINAPI rowset_GetNextRows(IRowsetExactScroll *iface, HCHAPTER chapter, DBROWOFFSET offset,
                                         DBROWCOUNT count, DBCOUNTITEM *obtained, HROW **rows)
{
    ROWSET *Rowset = impl_from_IRowsetExactScroll(iface);
    BOOL Backward = count < 0;
    CURSOR *Cursor;
    HRESULT Status;
    ULONG Start;

    TRACE("(%p)->(%Iu %Id %Id %p %p)\n", Rowset, chapter, offset, count, obtained, rows);

    if (!obtained || !rows)
        return E_INVALIDARG;
    *obtained = 0;
    EnterCriticalSection(&Rowset->Lock);
    Cursor = GetRowsetCursor(Rowset, chapter);
    LeaveCriticalSection(&Rowset->Lock);
    if (!Cursor)
        return DB_E_BADCHAPTER;
    if (!count)
        return S_OK;
    IUnknown_AddRef(Rowset->Outer);
    Status = BeginMove(Rowset);
    if (FAILED(Status))
    {
        IUnknown_Release(Rowset->Outer);
        return Status;
    }

    EnterCriticalSection(&Rowset->Lock);
    Cursor = GetRowsetCursor(Rowset, chapter);
    if (!Cursor)
        Status = DB_E_BADCHAPTER;
    else if (!GetStart(Cursor, offset, Backward, &Start))
        Status = DB_E_BADSTARTPOSITION;
    else if (Start == (Backward ? 0 : Cursor->Count))
        Status = DB_S_ENDOFROWSET;
    else
        Status = HoldRows(Rowset, Cursor, Backward ? Start - 1 : Start, count, obtained, rows);
    if (SUCCEEDED(Status))
    {
        Cursor->Position = Backward ? Start - (ULONG)*obtained : Start + (ULONG)*obtained;
        Cursor->Moved = TRUE;
    }
    LeaveCriticalSection(&Rowset->Lock);
    EndMove(Rowset, *obtained != 0);
    RowsActivated(Rowset, *obtained, *rows);
    IUnknown_Release(Rowset->Outer);
    return Status;
}

static HRESULT WINAPI rowset_ReleaseRows(IRowsetExactScroll *iface, DBCOUNTITEM count, const HROW rows[],
                                         DBROWOPTIONS options[], DBREFCOUNT refs[], DBROWSTATUS status[])
{
    ROWSET *Rowset = impl_from_IRowsetExactScroll(iface);
    DBCOUNTITEM i, Failed = 0;

    TRACE("(%p)->(%Iu %p %p %p %p)\n", Rowset, count, rows, options, refs, status);

    if (count && !rows)
        return E_INVALIDARG;
    EnterCriticalSection(&Rowset->Lock);
    for (i = 0; i < count; i++)
    {
        BOOL Held = IsHeld(Rowset, rows[i]);

        if (Held)
            Rowset->RowReferences[rows[i] - 1]--;
        else
            Failed++;
        if (refs)
            refs[i] = Held ? Rowset->RowReferences[rows[i] - 1] : 0;
        if (status)
            status[i] = Held ? DBROWSTATUS_S_OK : DBROWSTATUS_E_INVALID;
    }
    LeaveCriticalSection(&Rowset->Lock);
    return GetErrorsStatus(Failed, count);
}

static HRESULT WINAPI rowset_RestartPosition(IRowsetExactScroll *iface, HCHAPTER chapter)
{
    ROWSET *Rowset = impl_from_IRowsetExactScroll(iface);
    CURSOR *Cursor;
    HRESULT Status;

    TRACE("(%p)->(%Iu)\n", Rowset, chapter);

    EnterCriticalSection(&Rowset->Lock);
    Cursor = GetRowsetCursor(Rowset, chapter);
    LeaveCriticalSection(&Rowset->Lock);
    if (!Cursor)
        return DB_E_BADCHAPTER;
    IUnknown_AddRef(Rowset->Outer);
    Status = BeginMove(Rowset);
    if (FAILED(Status))
    {
        IUnknown_Release(Rowset->Outer);
        return Status;
    }

    EnterCriticalSection(&Rowset->Lock);
    Cursor = GetRowsetCursor(Rowset, chapter);
    if (Cursor)
    {
        Cursor->Position = 0;
        Cursor->Moved = FALSE;
    }
    LeaveCriticalSection(&Rowset->Lock);
    EndMove(Rowset, Cursor != NULL);
    IUnknown_Release(Rowset->Outer);
    return Cursor ? S_OK : DB_E_BADCHAPTER;
}

static HRESULT FindBookmark(ROWSET *Rowset, const CURSOR *Cursor, DBBKMARK Size, const BYTE *Bookmark, BOOL Standard,
                            ULONG *Index)
{
    ULONG Value, i;

    if (Standard && Size == 1 && Cursor->Count && (*Bookmark == DBBMK_FIRST || *Bookmark == DBBMK_LAST))
    {
        *Index = *Bookmark == DBBMK_FIRST ? 0 : Cursor->Count - 1;
        return S_OK;
    }
    if (Size != sizeof(Value))
        return DB_E_BADBOOKMARK;
    memcpy(&Value, Bookmark, sizeof(Value));
    if (!Value || Value > Rowset->RowCount)
        return DB_E_BADBOOKMARK;
    if (!Cursor->Order)
    {
        *Index = Value - 1;
        return S_OK;
    }
    for (i = 0; i < Cursor->Count; i++)
    {
        if (Cursor->Order[i] == Value - 1)
        {
            *Index = i;
            return S_OK;
        }
    }
    return DB_E_BADBOOKMARK;
}

static HRESULT WINAPI rowset_Compare(IRowsetExactScroll *iface, HCHAPTER chapter, DBBKMARK size1,
                                     const BYTE *bookmark1, DBBKMARK size2, const BYTE *bookmark2,
                                     DBCOMPARE *comparison)
{
    ROWSET *Rowset = impl_from_IRowsetExactScroll(iface);
    HRESULT Status = S_OK;
    ULONG First, Second;
    CURSOR *Cursor;

    TRACE("(%p)->(%Iu %Iu %p %Iu %p %p)\n", Rowset, chapter, size1, bookmark1, size2, bookmark2, comparison);

    if (!size1 || !size2 || !bookmark1 || !bookmark2 || !comparison)
        return E_INVALIDARG;
    EnterCriticalSection(&Rowset->Lock);
    Cursor = GetRowsetCursor(Rowset, chapter);
    if (!Cursor)
    {
        Status = DB_E_BADCHAPTER;
    }
    else if (size1 == 1 || size2 == 1)
    {
        *comparison = size1 == size2 && *bookmark1 == *bookmark2 ? DBCOMPARE_EQ : DBCOMPARE_NE;
    }
    else if (FAILED(FindBookmark(Rowset, Cursor, size1, bookmark1, FALSE, &First)) ||
             FAILED(FindBookmark(Rowset, Cursor, size2, bookmark2, FALSE, &Second)))
    {
        Status = DB_E_BADBOOKMARK;
    }
    else
    {
        *comparison = First < Second ? DBCOMPARE_LT : First > Second ? DBCOMPARE_GT : DBCOMPARE_EQ;
    }
    LeaveCriticalSection(&Rowset->Lock);
    return Status;
}

static HRESULT WINAPI rowset_GetRowsAt(IRowsetExactScroll *iface, HWATCHREGION region, HCHAPTER chapter,
                                       DBBKMARK size, const BYTE *bookmark, DBROWOFFSET offset, DBROWCOUNT count,
                                       DBCOUNTITEM *obtained, HROW **rows)
{
    ROWSET *Rowset = impl_from_IRowsetExactScroll(iface);
    CURSOR *Cursor;
    HRESULT Status;
    ULONG Index;

    TRACE("(%p)->(%Iu %Iu %Iu %p %Id %Id %p %p)\n", Rowset, region, chapter, size, bookmark, offset, count, obtained,
          rows);

    if (!size || !bookmark || !obtained || !rows)
        return E_INVALIDARG;
    *obtained = 0;
    EnterCriticalSection(&Rowset->Lock);
    Cursor = GetRowsetCursor(Rowset, chapter);
    Status = !Cursor ? DB_E_BADCHAPTER : !count ? S_OK : FindBookmark(Rowset, Cursor, size, bookmark, TRUE, &Index);
    if (SUCCEEDED(Status) && count)
    {
        if (offset < 0 ? 0 - (ULONGLONG)offset > Index : (ULONGLONG)offset >= Cursor->Count - Index)
            Status = DB_E_BADSTARTPOSITION;
        else
            Status = HoldRows(Rowset, Cursor, Index + (LONG)offset, count, obtained, rows);
    }
    LeaveCriticalSection(&Rowset->Lock);
    RowsActivated(Rowset, *obtained, *rows);
    return Status;
}

static HRESULT WINAPI rowset_GetRowsByBookmark(IRowsetExactScroll *iface, HCHAPTER chapter, DBCOUNTITEM count,
                                               const DBBKMARK sizes[], const BYTE *bookmarks[], HROW rows[],
                                               DBROWSTATUS status[])
{
    ROWSET *Rowset = impl_from_IRowsetExactScroll(iface);
    DBCOUNTITEM i, Failed = 0;
    CURSOR *Cursor;
    ULONG Index;

    TRACE("(%p)->(%Iu %Iu %p %p %p %p)\n", Rowset, chapter, count, sizes, bookmarks, rows, status);

    if (!sizes || !bookmarks || !rows)
        return E_INVALIDARG;
    EnterCriticalSection(&Rowset->Lock);
    Cursor = GetRowsetCursor(Rowset, chapter);
    if (!Cursor)
    {
        LeaveCriticalSection(&Rowset->Lock);
        return E_FAIL;
    }
    for (i = 0; i < count; i++)
    {
        BOOL Found = bookmarks[i] && SUCCEEDED(FindBookmark(Rowset, Cursor, sizes[i], bookmarks[i], FALSE, &Index));

        rows[i] = DB_NULL_HROW;
        if (Found)
        {
            Index = GetCursorRow(Cursor, Index);
            Rowset->RowReferences[Index]++;
            rows[i] = Index + 1;
        }
        else
        {
            Failed++;
        }
        if (status)
            status[i] = Found ? DBROWSTATUS_S_OK : DBROWSTATUS_E_INVALID;
    }
    LeaveCriticalSection(&Rowset->Lock);
    IUnknown_AddRef(Rowset->Outer);
    if (!Failed)
        RowsActivated(Rowset, count, rows);
    for (i = 0; Failed && i < count; i++)
    {
        if (rows[i] != DB_NULL_HROW)
            RowsActivated(Rowset, 1, &rows[i]);
    }
    IUnknown_Release(Rowset->Outer);
    return GetErrorsStatus(Failed, count);
}

static HRESULT WINAPI rowset_Hash(IRowsetExactScroll *iface, HCHAPTER chapter, DBBKMARK count, const DBBKMARK sizes[],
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
    return GetErrorsStatus(Failed, count);
}

static HRESULT WINAPI rowset_GetApproximatePosition(IRowsetExactScroll *iface, HCHAPTER chapter, DBBKMARK size,
                                                    const BYTE *bookmark, DBCOUNTITEM *position, DBCOUNTITEM *rows)
{
    ROWSET *Rowset = impl_from_IRowsetExactScroll(iface);
    HRESULT Status = S_OK;
    CURSOR *Cursor;
    ULONG Index;

    TRACE("(%p)->(%Iu %Iu %p %p %p)\n", Rowset, chapter, size, bookmark, position, rows);

    if (size && !bookmark)
        return E_INVALIDARG;
    EnterCriticalSection(&Rowset->Lock);
    Cursor = GetRowsetCursor(Rowset, chapter);
    if (!Cursor)
        Status = DB_E_BADCHAPTER;
    else if (size)
        Status = FindBookmark(Rowset, Cursor, size, bookmark, TRUE, &Index);
    if (SUCCEEDED(Status))
    {
        if (size && position)
            *position = Index + 1;
        if (rows)
            *rows = Cursor->Count;
    }
    LeaveCriticalSection(&Rowset->Lock);
    return Status;
}

static HRESULT WINAPI rowset_GetRowsAtRatio(IRowsetExactScroll *iface, HWATCHREGION region, HCHAPTER chapter,
                                            DBCOUNTITEM numerator, DBCOUNTITEM denominator, DBROWCOUNT count,
                                            DBCOUNTITEM *obtained, HROW **rows)
{
    ROWSET *Rowset = impl_from_IRowsetExactScroll(iface);
    HRESULT Status = S_OK;
    CURSOR *Cursor;
    ULONG Index;

    TRACE("(%p)->(%Iu %Iu %Iu %Iu %Id %p %p)\n", Rowset, region, chapter, numerator, denominator, count, obtained,
          rows);

    if (!obtained || !rows)
        return E_INVALIDARG;
    *obtained = 0;
    if (!denominator || numerator > denominator)
        return DB_E_BADRATIO;
    EnterCriticalSection(&Rowset->Lock);
    Cursor = GetRowsetCursor(Rowset, chapter);
    if (!Cursor)
    {
        Status = DB_E_BADCHAPTER;
    }
    else if (count && (!Cursor->Count || (!numerator && count < 0) || (numerator == denominator && count > 0)))
    {
        Status = DB_S_ENDOFROWSET;
    }
    else if (count)
    {
        Index = min((ULONG)((double)numerator / denominator * Cursor->Count + 0.5), Cursor->Count - 1);
        Status = HoldRows(Rowset, Cursor, Index, count, obtained, rows);
    }
    LeaveCriticalSection(&Rowset->Lock);
    RowsActivated(Rowset, *obtained, *rows);
    return Status;
}

static HRESULT WINAPI rowset_GetExactPosition(IRowsetExactScroll *iface, HCHAPTER chapter, DBBKMARK size,
                                              const BYTE *bookmark, DBCOUNTITEM *position, DBCOUNTITEM *rows)
{
    return rowset_GetApproximatePosition(iface, chapter, size, bookmark, position, rows);
}

static const IRowsetExactScrollVtbl rowset_vtbl =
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
    rowset_GetRowsAtRatio,
    rowset_GetExactPosition
};

static HRESULT WINAPI identity_IsSameRow(IRowsetIdentity *iface, HROW row1, HROW row2)
{
    TRACE("(%p)->(%Iu %Iu)\n", iface, row1, row2);
    return row1 == row2 ? S_OK : S_FALSE;
}

static const IRowsetIdentityVtbl identity_vtbl =
{
    identity_QueryInterface,
    identity_AddRef,
    identity_Release,
    identity_IsSameRow
};

static HRESULT WINAPI accessor_AddRefAccessor(IAccessor *iface, HACCESSOR handle, DBREFCOUNT *refs)
{
    ROWSET *Rowset = impl_from_IAccessor(iface);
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

static DBBINDSTATUS CheckBinding(ROWSET *Rowset, const DBBINDING *Binding)
{
    if (Binding->iOrdinal > Rowset->ColumnCount)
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
    ROWSET *Rowset = impl_from_IAccessor(iface);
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
    Rowset->Accessors[Slot].RowSize = row_size;
    Rowset->Accessors[Slot].Bindings = Copy;
    LeaveCriticalSection(&Rowset->Lock);
    *handle = Slot + 1;
    return S_OK;
}

static HRESULT WINAPI accessor_GetBindings(IAccessor *iface, HACCESSOR handle, DBACCESSORFLAGS *flags,
                                           DBCOUNTITEM *count, DBBINDING **bindings)
{
    ROWSET *Rowset = impl_from_IAccessor(iface);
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
    ROWSET *Rowset = impl_from_IAccessor(iface);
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
    ROWSET *Rowset = impl_from_IColumnsInfo(iface);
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

    for (i = 0; i < Rowset->ColumnCount; i++)
        Length += wcslen(Rowset->Columns[i].Name) + 1;
    Info = CoTaskMemAlloc(sizeof(*Info) * (Rowset->ColumnCount + 1));
    Text = CoTaskMemAlloc(Length * sizeof(WCHAR));
    if (!Info || !Text)
    {
        CoTaskMemFree(Info);
        CoTaskMemFree(Text);
        return E_OUTOFMEMORY;
    }
    *strings = Text;
    memset(Info, 0, sizeof(*Info) * (Rowset->ColumnCount + 1));
    Info[0].dwFlags = DBCOLUMNFLAGS_ISBOOKMARK | DBCOLUMNFLAGS_ISFIXEDLENGTH;
    Info[0].ulColumnSize = sizeof(ULONG);
    Info[0].wType = DBTYPE_UI4;
    Info[0].bPrecision = 10;
    Info[0].bScale = 0xff;
    Info[0].columnid.eKind = DBKIND_GUID_PROPID;
    Info[0].columnid.uGuid.guid = SpecialColumn;
    Info[0].columnid.uName.ulPropid = BOOKMARK_PROPID;
    for (i = 1; i <= Rowset->ColumnCount; i++)
    {
        const ROWSET_COLUMN *Column = &Rowset->Columns[i - 1];

        wcscpy(Text, Column->Name);
        Info[i].pwszName = Text;
        Info[i].iOrdinal = i;
        Info[i].dwFlags = Column->Flags;
        Info[i].wType = Column->Type;
        Info[i].ulColumnSize = Column->Size;
        Info[i].bPrecision = Column->Precision;
        Info[i].bScale = 0xff;
        if (Column->Propid)
        {
            Info[i].columnid.eKind = DBKIND_GUID_PROPID;
            Info[i].columnid.uGuid.guid = ColumnIds;
            Info[i].columnid.uName.ulPropid = Column->Propid;
        }
        else
        {
            Info[i].columnid.eKind = DBKIND_NAME;
            Info[i].columnid.uName.pwszName = Text;
        }
        Text += wcslen(Text) + 1;
    }
    *info = Info;
    *count = Rowset->ColumnCount + 1;
    return S_OK;
}

static HRESULT WINAPI columnsinfo_MapColumnIDs(IColumnsInfo *iface, DBORDINAL count, const DBID ids[],
                                               DBORDINAL ordinals[])
{
    ROWSET *Rowset = impl_from_IColumnsInfo(iface);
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
        for (j = 0; j < Rowset->ColumnCount; j++)
        {
            const ROWSET_COLUMN *Column = &Rowset->Columns[j];

            if (Column->Propid ? ids[i].eKind == DBKIND_GUID_PROPID && IsEqualGUID(&ids[i].uGuid.guid, &ColumnIds) &&
                                 ids[i].uName.ulPropid == Column->Propid
                               : ids[i].eKind == DBKIND_NAME && ids[i].uName.pwszName &&
                                 !_wcsicmp(ids[i].uName.pwszName, Column->Name))
            {
                ordinals[i] = j + 1;
                break;
            }
        }
        if (j == Rowset->ColumnCount)
            Failed++;
    }
    return GetErrorsStatus(Failed, count);
}

static const IColumnsInfoVtbl columnsinfo_vtbl =
{
    columnsinfo_QueryInterface,
    columnsinfo_AddRef,
    columnsinfo_Release,
    columnsinfo_GetColumnInfo,
    columnsinfo_MapColumnIDs
};

enum
{
    COLUMN_IDNAME,
    COLUMN_GUID,
    COLUMN_PROPID,
    COLUMN_NAME,
    COLUMN_NUMBER,
    COLUMN_TYPE,
    COLUMN_TYPEINFO,
    COLUMN_COLUMNSIZE,
    COLUMN_PRECISION,
    COLUMN_SCALE,
    COLUMN_FLAGS,
    COLUMN_REQUIRED_COUNT
};

#define TEXT_COLUMN DBCOLUMNFLAGS_ISNULLABLE
#define FIXED_COLUMN (DBCOLUMNFLAGS_ISNULLABLE | DBCOLUMNFLAGS_ISFIXEDLENGTH)
#ifdef _WIN64
#define DBTYPE_DBLENGTH DBTYPE_UI8
#else
#define DBTYPE_DBLENGTH DBTYPE_UI4
#endif

static const ROWSET_COLUMN DescriptionColumns[] =
{
    { L"DBCOLUMN_IDNAME", 2, DBTYPE_WSTR, 127, 0xff, TEXT_COLUMN },
    { L"DBCOLUMN_GUID", 29, DBTYPE_GUID, sizeof(GUID), 0xff, FIXED_COLUMN },
    { L"DBCOLUMN_PROPID", 30, DBTYPE_UI4, sizeof(ULONG), 10, FIXED_COLUMN },
    { L"DBCOLUMN_NAME", 3, DBTYPE_WSTR, 127, 0xff, TEXT_COLUMN },
    { L"DBCOLUMN_NUMBER", 4, DBTYPE_DBLENGTH, sizeof(DBORDINAL), 10, FIXED_COLUMN },
    { L"DBCOLUMN_TYPE", 5, DBTYPE_UI2, sizeof(USHORT), 5, FIXED_COLUMN },
    { L"DBCOLUMN_TYPEINFO", 31, DBTYPE_IUNKNOWN, 4, 0xff, FIXED_COLUMN },
    { L"DBCOLUMN_COLUMNSIZE", 37, DBTYPE_DBLENGTH, sizeof(DBLENGTH), 10, FIXED_COLUMN },
    { L"DBCOLUMN_PRECISION", 7, DBTYPE_UI2, sizeof(USHORT), 5, FIXED_COLUMN },
    { L"DBCOLUMN_SCALE", 8, DBTYPE_I2, sizeof(SHORT), 5, FIXED_COLUMN },
    { L"DBCOLUMN_FLAGS", 9, DBTYPE_UI4, sizeof(ULONG), 10, FIXED_COLUMN },
    { L"DBCOLUMN_BASECOLUMNNAME", 10, DBTYPE_WSTR, 127, 0xff, TEXT_COLUMN },
    { L"DBCOLUMN_BASETABLENAME", 11, DBTYPE_WSTR, 127, 0xff, TEXT_COLUMN },
    { L"DBCOLUMN_BASECATALOGNAME", 23, DBTYPE_WSTR, 127, 0xff, TEXT_COLUMN },
    { L"DBCOLUMN_BASESCHEMANAME", 24, DBTYPE_WSTR, 127, 0xff, TEXT_COLUMN },
    { L"DBCOLUMN_KEYCOLUMN", 41, DBTYPE_BOOL, sizeof(VARIANT_BOOL), 0xff, FIXED_COLUMN },
    { L"DBCOLUMN_ISAUTOINCREMENT", 17, DBTYPE_BOOL, sizeof(VARIANT_BOOL), 0xff, FIXED_COLUMN },
    { L"DBCOLUMN_RELATIONCONDITIONS", 0x2710, DBTYPE_BYTES, 256, 0xff, TEXT_COLUMN },
    { L"DBCOLUMN_CALCULATIONINFO", 0x2711, DBTYPE_BYTES, 256, 0xff, TEXT_COLUMN },
};

static HRESULT WINAPI columnsrowset_GetAvailableColumns(IColumnsRowset *iface, DBORDINAL *count, DBID **columns)
{
    ULONG Available = ARRAY_SIZE(DescriptionColumns) - COLUMN_REQUIRED_COUNT, i;

    TRACE("(%p)->(%p %p)\n", iface, count, columns);

    if (!count || !columns)
        return E_INVALIDARG;
    *count = 0;
    *columns = CoTaskMemAlloc(Available * sizeof(**columns));
    if (!*columns)
        return E_OUTOFMEMORY;
    memset(*columns, 0, Available * sizeof(**columns));
    for (i = 0; i < Available; i++)
    {
        (*columns)[i].eKind = DBKIND_GUID_PROPID;
        (*columns)[i].uGuid.guid = ColumnIds;
        (*columns)[i].uName.ulPropid = DescriptionColumns[COLUMN_REQUIRED_COUNT + i].Propid;
    }
    *count = Available;
    return S_OK;
}

static HRESULT DescribeColumn(ROWSET *Description, const ROWSET_COLUMN *Column, ULONG Ordinal)
{
    ROWSET_CELL *Cells = add_rowset_row(Description);
    ULONG i;

    if (!Cells)
        return E_OUTOFMEMORY;
    if (Ordinal && !Column->Propid && !set_rowset_text(&Cells[COLUMN_IDNAME], Column->Name))
        return E_OUTOFMEMORY;
    if (!Ordinal || Column->Propid)
    {
        Cells[COLUMN_GUID].Present = TRUE;
        Cells[COLUMN_GUID].Guid = Ordinal ? ColumnIds : SpecialColumn;
        Cells[COLUMN_PROPID].Present = TRUE;
        Cells[COLUMN_PROPID].Long = Column->Propid;
    }
    if (Ordinal && !set_rowset_text(&Cells[COLUMN_NAME], Column->Name))
        return E_OUTOFMEMORY;
    Cells[COLUMN_NUMBER].Present = TRUE;
    Cells[COLUMN_NUMBER].Size = Ordinal;
    Cells[COLUMN_TYPE].Present = TRUE;
    Cells[COLUMN_TYPE].Short = Column->Type;
    Cells[COLUMN_COLUMNSIZE].Present = TRUE;
    Cells[COLUMN_COLUMNSIZE].Size = Column->Size;
    Cells[COLUMN_PRECISION].Present = Column->Precision != 0xff;
    Cells[COLUMN_PRECISION].Short = Column->Precision;
    Cells[COLUMN_FLAGS].Present = TRUE;
    Cells[COLUMN_FLAGS].Long = Column->Flags;
    for (i = COLUMN_REQUIRED_COUNT; i < Description->ColumnCount; i++)
    {
        if (Description->Columns[i].Type != DBTYPE_BOOL)
            continue;
        Cells[i].Present = TRUE;
        Cells[i].Bool = VARIANT_FALSE;
    }
    return S_OK;
}

static HRESULT WINAPI columnsrowset_GetColumnsRowset(IColumnsRowset *iface, IUnknown *outer, DBORDINAL count,
                                                     const DBID columns[], REFIID riid, ULONG property_count,
                                                     DBPROPSET property_sets[], IUnknown **out)
{
    static const ROWSET_COLUMN Bookmark = { L"", BOOKMARK_PROPID, DBTYPE_UI4, sizeof(ULONG), 10,
                                            DBCOLUMNFLAGS_ISBOOKMARK | DBCOLUMNFLAGS_ISFIXEDLENGTH | COLUMN_IS_ROWID };
    ROWSET *Rowset = impl_from_IColumnsRowset(iface), *Description;
    ULONG Selected = COLUMN_REQUIRED_COUNT, i, j;
    ROWSET_COLUMN *Columns;
    HRESULT Status;

    TRACE("(%p)->(%p %Iu %p %s %lu %p %p)\n", Rowset, outer, count, columns, debugstr_guid(riid), property_count,
          property_sets, out);

    if (!out)
        return E_INVALIDARG;
    *out = NULL;
    if ((count && !columns) || (property_count && !property_sets))
        return E_INVALIDARG;
    if (outer && !IsEqualIID(riid, &IID_IUnknown))
        return DB_E_NOAGGREGATION;
    if (count > USHRT_MAX)
        return E_OUTOFMEMORY;

    Columns = malloc((ARRAY_SIZE(DescriptionColumns) + (ULONG)count) * sizeof(*Columns));
    if (!Columns)
        return E_OUTOFMEMORY;
    memcpy(Columns, DescriptionColumns, sizeof(DescriptionColumns));
    if (!count)
        Selected = ARRAY_SIZE(DescriptionColumns);
    for (i = 0; i < count; i++)
    {
        if (columns[i].eKind != DBKIND_GUID_PROPID || !IsEqualGUID(&columns[i].uGuid.guid, &ColumnIds))
            continue;
        for (j = COLUMN_REQUIRED_COUNT; j < ARRAY_SIZE(DescriptionColumns); j++)
        {
            if (columns[i].uName.ulPropid == DescriptionColumns[j].Propid)
                Columns[Selected++] = DescriptionColumns[j];
        }
    }
    Status = create_rowset(outer, Columns, Selected, &Description);
    free(Columns);
    if (FAILED(Status))
        return Status;
    Status = set_rowset_properties(Description, property_count, property_sets);
    if (SUCCEEDED(Status))
        Status = DescribeColumn(Description, &Bookmark, 0);
    for (i = 0; i < Rowset->ColumnCount && SUCCEEDED(Status); i++)
        Status = DescribeColumn(Description, &Rowset->Columns[i], i + 1);
    if (FAILED(Status))
    {
        destroy_rowset(Description);
        return Status;
    }
    return finish_rowset(Description, riid, out);
}

static const IColumnsRowsetVtbl columnsrowset_vtbl =
{
    columnsrowset_QueryInterface,
    columnsrowset_AddRef,
    columnsrowset_Release,
    columnsrowset_GetAvailableColumns,
    columnsrowset_GetColumnsRowset
};

static HRESULT WINAPI converttype_CanConvert(IConvertType *iface, DBTYPE from, DBTYPE to, DBCONVERTFLAGS flags)
{
    ROWSET *Rowset = impl_from_IConvertType(iface);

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

static LONG FindRowsetProperty(DBPROPID Id)
{
    ULONG i;

    for (i = 0; i < ARRAY_SIZE(RowsetProperties); i++)
    {
        if (RowsetProperties[i].Id == Id)
            return i;
    }
    return -1;
}

static void GetRowsetValue(ROWSET *Rowset, LONG Index, VARIANT *Value)
{
    V_VT(Value) = RowsetProperties[Index].Type;
    if (V_VT(Value) == VT_BOOL)
        V_BOOL(Value) = (VARIANT_BOOL)Rowset->Values[Index];
    else
        V_I4(Value) = Rowset->Values[Index];
}

static DBPROPSTATUS SetRowsetProperty(ROWSET *Rowset, DBPROPID Id, const VARIANT *Value)
{
    LONG Index = FindRowsetProperty(Id), New;
    const ROWSET_PROPERTY *Property;

    if (Index < 0)
        return DBPROPSTATUS_NOTSUPPORTED;
    if (V_VT(Value) == VT_EMPTY)
        return DBPROPSTATUS_OK;
    Property = &RowsetProperties[Index];
    if (V_VT(Value) != Property->Type)
        return Property->Access == READONLY_VALUE ? DBPROPSTATUS_NOTSETTABLE : DBPROPSTATUS_BADVALUE;
    New = Property->Type == VT_BOOL ? V_BOOL(Value) : V_I4(Value);
    if (Property->Access == WRITABLE)
        Rowset->Values[Index] = New;
    else if (Property->Access != IGNORED && New != Property->Value)
        return Property->Access == READONLY_VALUE ? DBPROPSTATUS_NOTSETTABLE : DBPROPSTATUS_BADVALUE;
    return DBPROPSTATUS_OK;
}

HRESULT set_rowset_properties(ROWSET *Rowset, ULONG Count, DBPROPSET *Sets)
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

            Property->dwStatus = Known ? SetRowsetProperty(Rowset, Property->dwPropertyID, &Property->vValue)
                                       : DBPROPSTATUS_NOTSUPPORTED;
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

static HRESULT WINAPI rowsetinfo_GetProperties(IRowsetInfo *iface, const ULONG count, const DBPROPIDSET ids[],
                                               ULONG *set_count, DBPROPSET **sets)
{
    ULONG Sets = count ? count : 1, Total = 0, Failed = 0, i, j;
    ROWSET *Rowset = impl_from_IRowsetInfo(iface);

    TRACE("(%p)->(%lu %p %p %p)\n", iface, count, ids, set_count, sets);

    if (!set_count || !sets || (count && !ids))
        return E_INVALIDARG;
    *set_count = 0;
    *sets = NULL;
    for (i = 0; i < count; i++)
    {
        if (ids[i].cPropertyIDs && !ids[i].rgPropertyIDs)
            return E_INVALIDARG;
        if (count > USHRT_MAX || ids[i].cPropertyIDs > USHRT_MAX)
            return E_OUTOFMEMORY;
    }

    *sets = CoTaskMemAlloc(Sets * sizeof(**sets));
    if (!*sets)
        return E_OUTOFMEMORY;
    for (i = 0; i < Sets; i++)
    {
        BOOL Known = !count || IsEqualGUID(&ids[i].guidPropertySet, &DBPROPSET_ROWSET);
        BOOL All = Known && (!count || !ids[i].cPropertyIDs);
        DBPROPSET *Set = &(*sets)[i];

        Set->guidPropertySet = count ? ids[i].guidPropertySet : DBPROPSET_ROWSET;
        Set->cProperties = All ? ARRAY_SIZE(RowsetProperties) : ids[i].cPropertyIDs;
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
            LONG Index;

            Total++;
            Property->dwPropertyID = All ? RowsetProperties[j].Id : ids[i].rgPropertyIDs[j];
            Property->dwStatus = DBPROPSTATUS_OK;
            Index = Known ? FindRowsetProperty(Property->dwPropertyID) : -1;
            if (Index >= 0)
            {
                GetRowsetValue(Rowset, Index, &Property->vValue);
            }
            else
            {
                Property->dwStatus = DBPROPSTATUS_NOTSUPPORTED;
                Failed++;
            }
        }
    }
    *set_count = Sets;
    return GetErrorsStatus(Failed, Total);
}

static HRESULT WINAPI rowsetinfo_GetReferencedRowset(IRowsetInfo *iface, DBORDINAL ordinal, REFIID riid,
                                                     IUnknown **rowset)
{
    ROWSET *Rowset = impl_from_IRowsetInfo(iface);

    TRACE("(%p)->(%Iu %s %p)\n", iface, ordinal, debugstr_guid(riid), rowset);

    if (!rowset)
        return E_INVALIDARG;
    *rowset = NULL;
    if (!ordinal)
        return IUnknown_QueryInterface(Rowset->Outer, riid, (void **)rowset);
    if (ordinal > Rowset->ColumnCount)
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

static const ISupportErrorInfoVtbl supporterror_vtbl =
{
    supporterror_QueryInterface,
    supporterror_AddRef,
    supporterror_Release,
    supporterror_InterfaceSupportsErrorInfo
};

static HRESULT WINAPI chapters_AddRefChapter(IChapteredRowset *iface, HCHAPTER chapter, DBREFCOUNT *refs)
{
    ROWSET *Rowset = impl_from_IChapteredRowset(iface);
    HRESULT Status = S_OK;
    CURSOR *Cursor;

    TRACE("(%p)->(%Iu %p)\n", Rowset, chapter, refs);

    if (chapter == DB_NULL_HCHAPTER)
        return S_OK;
    EnterCriticalSection(&Rowset->Lock);
    Cursor = GetRowsetCursor(Rowset, chapter);
    if (!Cursor)
    {
        Status = DB_E_BADCHAPTER;
    }
    else
    {
        Cursor->References++;
        if (refs)
            *refs = Cursor->References;
    }
    LeaveCriticalSection(&Rowset->Lock);
    return Status;
}

static HRESULT WINAPI chapters_ReleaseChapter(IChapteredRowset *iface, HCHAPTER chapter, DBREFCOUNT *refs)
{
    ROWSET *Rowset = impl_from_IChapteredRowset(iface);
    HRESULT Status = S_OK;
    CURSOR *Cursor;

    TRACE("(%p)->(%Iu %p)\n", Rowset, chapter, refs);

    if (chapter == DB_NULL_HCHAPTER)
        return S_OK;
    EnterCriticalSection(&Rowset->Lock);
    Cursor = GetRowsetCursor(Rowset, chapter);
    if (!Cursor)
    {
        Status = DB_E_BADCHAPTER;
    }
    else
    {
        Cursor->References--;
        if (refs)
            *refs = Cursor->References;
        if (!Cursor->References)
        {
            Rowset->Chapters[chapter - 1] = NULL;
            DestroyRowsetCursor(Cursor);
        }
    }
    LeaveCriticalSection(&Rowset->Lock);
    return Status;
}

static const IChapteredRowsetVtbl chapters_vtbl =
{
    chapters_QueryInterface,
    chapters_AddRef,
    chapters_Release,
    chapters_AddRefChapter,
    chapters_ReleaseChapter
};

static HRESULT WINAPI parent_GetChildRowset(IParentRowset *iface, IUnknown *outer, DBORDINAL ordinal, REFIID riid,
                                            IUnknown **rowset)
{
    TRACE("(%p)->(%p %Iu %s %p)\n", iface, outer, ordinal, debugstr_guid(riid), rowset);

    if (!rowset)
        return E_INVALIDARG;
    *rowset = NULL;
    return outer ? DB_E_NOAGGREGATION : DB_E_BADORDINAL;
}

static const struct IParentRowsetVtbl parent_vtbl =
{
    parent_QueryInterface,
    parent_AddRef,
    parent_Release,
    parent_GetChildRowset
};

static HRESULT WINAPI refresh_RefreshVisibleData(IRowsetRefresh *iface, HCHAPTER chapter, DBCOUNTITEM count,
                                                 const HROW rows[], BOOL overwrite, DBCOUNTITEM *refreshed_count,
                                                 HROW **refreshed, DBROWSTATUS **status)
{
    TRACE("(%p)->(%Iu %Iu %p %d %p %p %p)\n", iface, chapter, count, rows, overwrite, refreshed_count, refreshed,
          status);

    if ((count && !rows) || (refreshed_count && !refreshed))
        return E_INVALIDARG;
    if (refreshed_count)
        *refreshed_count = 0;
    if (refreshed)
        *refreshed = NULL;
    if (status)
        *status = NULL;
    return E_FAIL;
}

static HRESULT WINAPI refresh_GetLastVisibleData(IRowsetRefresh *iface, HROW row, HACCESSOR accessor, void *data)
{
    TRACE("(%p)->(%Iu %Iu %p)\n", iface, row, accessor, data);
    return E_FAIL;
}

static const struct IRowsetRefreshVtbl refresh_vtbl =
{
    refresh_QueryInterface,
    refresh_AddRef,
    refresh_Release,
    refresh_RefreshVisibleData,
    refresh_GetLastVisibleData
};

static int CompareText(const WCHAR *First, int FirstLength, const WCHAR *Second, int SecondLength)
{
    return CompareStringW(LOCALE_USER_DEFAULT, NORM_IGNORECASE, First, FirstLength, Second, SecondLength) - CSTR_EQUAL;
}

static int CompareCells(DBTYPE Type, const ROWSET_CELL *First, const ROWSET_CELL *Second)
{
    if (!First->Present || !Second->Present)
        return First->Present - Second->Present;
    switch (Type)
    {
        case DBTYPE_WSTR:
            return CompareText(First->Text, -1, Second->Text, -1);
        case DBTYPE_GUID:
            return memcmp(&First->Guid, &Second->Guid, sizeof(GUID));
        case DBTYPE_DBLENGTH:
            return First->Size < Second->Size ? -1 : First->Size > Second->Size;
#ifdef _WIN64
        case DBTYPE_UI4:
            return First->Long < Second->Long ? -1 : First->Long > Second->Long;
#endif
        case DBTYPE_UI2:
            return First->Short - Second->Short;
        default:
            return First->Bool - Second->Bool;
    }
}

static BOOL ContainsText(const WCHAR *Text, const WCHAR *Searched, BOOL Anywhere)
{
    int Length = wcslen(Text), Size = wcslen(Searched), i;

    if (!Size)
        return TRUE;
    for (i = 0; i <= (Anywhere ? Length - Size : min(Length - Size, 0)); i++)
    {
        if (!CompareText(Text + i, Size, Searched, Size))
            return TRUE;
    }
    return FALSE;
}

static BOOL IsTextOperator(DBCOMPAREOP Operator)
{
    return Operator == DBCOMPAREOPS_BEGINSWITH || Operator == DBCOMPAREOPS_CONTAINS ||
           Operator == DBCOMPAREOPS_NOTBEGINSWITH || Operator == DBCOMPAREOPS_NOTCONTAINS;
}

static BOOL MatchesCriterion(ROWSET *Rowset, ULONG Row, const CRITERION *Criterion, DBCOMPAREOP Operator)
{
    const ROWSET_CELL *Cell = GetCell(Rowset, Row, Criterion->Index);
    int Order;

    if (Operator == DBCOMPAREOPS_IGNORE)
        return TRUE;
    if (!Cell->Present || !Criterion->Cell.Present)
    {
        if (Operator == DBCOMPAREOPS_EQ)
            return Cell->Present == Criterion->Cell.Present;
        if (Operator == DBCOMPAREOPS_NE)
            return Cell->Present != Criterion->Cell.Present;
        return Operator == DBCOMPAREOPS_NOTBEGINSWITH || Operator == DBCOMPAREOPS_NOTCONTAINS;
    }
    switch (Operator)
    {
        case DBCOMPAREOPS_BEGINSWITH:
        case DBCOMPAREOPS_CONTAINS:
            return ContainsText(Cell->Text, Criterion->Cell.Text, Operator == DBCOMPAREOPS_CONTAINS);
        case DBCOMPAREOPS_NOTBEGINSWITH:
        case DBCOMPAREOPS_NOTCONTAINS:
            return !ContainsText(Cell->Text, Criterion->Cell.Text, Operator == DBCOMPAREOPS_NOTCONTAINS);
    }
    Order = CompareCells(Criterion->Column->Type, Cell, &Criterion->Cell);
    switch (Operator)
    {
        case DBCOMPAREOPS_LT:
            return Order < 0;
        case DBCOMPAREOPS_LE:
            return Order <= 0;
        case DBCOMPAREOPS_EQ:
            return !Order;
        case DBCOMPAREOPS_GE:
            return Order >= 0;
        case DBCOMPAREOPS_GT:
            return Order > 0;
        default:
            return Order != 0;
    }
}

static HRESULT CheckOperator(const CRITERION *Criterion, DBCOMPAREOP *Operator, HRESULT NotText)
{
    *Operator &= ~DBCOMPAREOPS_CASEINSENSITIVE;
    if (*Operator > LAST_OPERATOR)
        return DB_E_BADCOMPAREOP;
    if (IsTextOperator(*Operator) && Criterion->Column->Type != DBTYPE_WSTR)
        return NotText;
    if (!Criterion->Cell.Present && *Operator != DBCOMPAREOPS_EQ && *Operator != DBCOMPAREOPS_NE &&
        *Operator != DBCOMPAREOPS_IGNORE)
    {
        return DB_E_BADCOMPAREOP;
    }
    if (IsTextOperator(*Operator) && Criterion->Truncated)
        return DB_E_ERRORSOCCURRED;
    return S_OK;
}

static HRESULT GetCriterionBinding(ROWSET *Rowset, HACCESSOR Accessor, DBBINDING *Binding, DBLENGTH *RowSize)
{
    HRESULT Status = S_OK;
    ACCESSOR *Found;

    EnterCriticalSection(&Rowset->Lock);
    Found = GetAccessor(Rowset, Accessor);
    if (!Found)
        Status = DB_E_BADACCESSORHANDLE;
    else if (Found->Count != 1 || !(Found->Bindings[0].dwPart & DBPART_VALUE))
        Status = DB_E_BADBINDINFO;
    else if (!Found->Bindings[0].iOrdinal)
        Status = DB_E_BADCOMPAREOP;
    if (SUCCEEDED(Status))
    {
        *Binding = Found->Bindings[0];
        *RowSize = Found->RowSize;
    }
    LeaveCriticalSection(&Rowset->Lock);
    return Status;
}

static void FreeCriterion(CRITERION *Criterion)
{
    if (Criterion->Column->Type == DBTYPE_WSTR)
        CoTaskMemFree(Criterion->Cell.Text);
}

static HRESULT ReadCriterion(ROWSET *Rowset, const DBBINDING *Binding, BYTE *Data, CRITERION *Criterion)
{
    DBLENGTH SourceLength = Binding->cbMaxLen, Length = 0;
    void *Source = Data + Binding->obValue;
    void *Destination = &Criterion->Cell.Guid;
    DBSTATUS Result = DBSTATUS_S_OK;
    HRESULT Status;
    DBTYPE Type;

    memset(Criterion, 0, sizeof(*Criterion));
    Criterion->Index = (ULONG)Binding->iOrdinal - 1;
    Criterion->Column = &Rowset->Columns[Criterion->Index];
    if ((Binding->dwPart & DBPART_STATUS) && *(DBSTATUS *)(Data + Binding->obStatus) == DBSTATUS_S_ISNULL)
        return S_OK;

    if (Binding->dwPart & DBPART_LENGTH)
    {
        SourceLength = *(DBLENGTH *)(Data + Binding->obLength);
        if (Binding->wType == DBTYPE_WSTR)
        {
            DBLENGTH Actual = wcsnlen(Source, (size_t)(Binding->cbMaxLen / sizeof(WCHAR))) * sizeof(WCHAR);

            Criterion->Truncated = SourceLength < Actual;
            SourceLength = min(SourceLength, Actual);
        }
    }
    else if (Binding->wType == DBTYPE_WSTR)
        SourceLength = wcslen(Source) * sizeof(WCHAR);
    else if (Binding->wType == DBTYPE_STR)
        SourceLength = strlen(Source);
    else if (Binding->wType == (DBTYPE_WSTR | DBTYPE_BYREF))
        SourceLength = *(WCHAR **)Source ? wcslen(*(WCHAR **)Source) * sizeof(WCHAR) : 0;
    else if (Binding->wType == (DBTYPE_STR | DBTYPE_BYREF))
        SourceLength = *(char **)Source ? strlen(*(char **)Source) : 0;

    Type = Criterion->Column->Type;
    if (Type == DBTYPE_IUNKNOWN || Type == DBTYPE_BYTES)
        return DB_E_BADCOMPAREOP;
    if (Type == DBTYPE_WSTR)
        Type |= DBTYPE_BYREF;
    Status = IDataConvert_DataConvert(Rowset->Convert, Binding->wType, Type, SourceLength, &Length, Source,
                                      Destination, sizeof(GUID), DBSTATUS_S_OK, &Result, 0, 0, 0);
    if (FAILED(Status))
        return Status;
    if (Result != DBSTATUS_S_OK || (Type == (DBTYPE_WSTR | DBTYPE_BYREF) && !Criterion->Cell.Text))
        return DB_E_ERRORSOCCURRED;
    if (Type == DBTYPE_BOOL && Binding->wType == DBTYPE_BOOL)
        Criterion->Cell.Bool = *(VARIANT_BOOL *)Source;
    Criterion->Cell.Present = TRUE;
    return S_OK;
}

static HRESULT WINAPI find_FindNextRow(IRowsetFind *iface, HCHAPTER chapter, HACCESSOR accessor, void *value,
                                       DBCOMPAREOP operator, DBBKMARK size, const BYTE *bookmark, DBROWOFFSET offset,
                                       DBROWCOUNT count, DBCOUNTITEM *obtained, HROW **rows)
{
    ROWSET *Rowset = impl_from_IRowsetFind(iface);
    BOOL Backward = count < 0, Found = FALSE;
    LONGLONG Index = 0;
    DBLENGTH RowSize;
    CRITERION Criterion;
    DBBINDING Binding;
    CURSOR *Cursor;
    HRESULT Status;
    ULONG Start;

    TRACE("(%p)->(%Iu %Iu %p %#lx %Iu %p %Id %Id %p %p)\n", Rowset, chapter, accessor, value, operator, size,
          bookmark, offset, count, obtained, rows);

    if (obtained)
        *obtained = 0;
    if (!obtained || !rows || !accessor || !value || !size != !bookmark)
        return E_INVALIDARG;
    Status = GetCriterionBinding(Rowset, accessor, &Binding, &RowSize);
    if (FAILED(Status))
        return Status;
    Status = ReadCriterion(Rowset, &Binding, value, &Criterion);
    if (SUCCEEDED(Status))
        Status = CheckOperator(&Criterion, &operator, DB_E_BADCOMPAREOP);
    if (FAILED(Status))
    {
        FreeCriterion(&Criterion);
        return Status;
    }

    EnterCriticalSection(&Rowset->Lock);
    Cursor = GetRowsetCursor(Rowset, chapter);
    if (!Cursor)
    {
        Status = DB_E_BADCHAPTER;
    }
    else if (size)
    {
        Status = FindBookmark(Rowset, Cursor, size, bookmark, TRUE, &Start);
        if (SUCCEEDED(Status) && (offset < 0 ? 0 - (ULONGLONG)offset > Start
                                             : (ULONGLONG)offset >= Cursor->Count - Start))
        {
            Status = DB_S_ENDOFROWSET;
        }
        Index = SUCCEEDED(Status) ? (LONGLONG)Start + offset : 0;
    }
    else if (!GetStart(Cursor, offset, Backward, &Start))
    {
        Status = DB_S_ENDOFROWSET;
    }
    else
    {
        Index = Backward ? (LONGLONG)Start - 1 : Start;
    }
    if (Status == S_OK)
    {
        for (; Index >= 0 && Index < Cursor->Count; Index += Backward ? -1 : 1)
        {
            Found = MatchesCriterion(Rowset, GetCursorRow(Cursor, (ULONG)Index), &Criterion, operator);
            if (Found)
                break;
        }
        Status = Found ? HoldRows(Rowset, Cursor, (ULONG)Index, count, obtained, rows) : DB_S_ENDOFROWSET;
        if (SUCCEEDED(Status) && !size)
        {
            if (!Found)
                Cursor->Position = Backward ? 0 : Cursor->Count;
            else if (Backward)
                Cursor->Position = (ULONG)Index + 1 - (ULONG)*obtained;
            else
                Cursor->Position = (ULONG)Index + max((ULONG)*obtained, 1);
            Cursor->Moved = TRUE;
        }
    }
    LeaveCriticalSection(&Rowset->Lock);
    FreeCriterion(&Criterion);
    return Status;
}

static const IRowsetFindVtbl find_vtbl =
{
    find_QueryInterface,
    find_AddRef,
    find_Release,
    find_FindNextRow
};

static inline VIEW *impl_from_IViewChapter(IViewChapter *iface)
{
    return CONTAINING_RECORD(iface, VIEW, IViewChapter_iface);
}

static inline VIEW *impl_from_IViewFilter(IViewFilter *iface)
{
    return CONTAINING_RECORD(iface, VIEW, IViewFilter_iface);
}

static inline VIEW *impl_from_IViewSort(IViewSort *iface)
{
    return CONTAINING_RECORD(iface, VIEW, IViewSort_iface);
}

static HRESULT View_QueryInterface(VIEW *View, REFIID Iid, void **Out)
{
    TRACE("(%p)->(%s, %p)\n", View, debugstr_guid(Iid), Out);

    if (!Out)
        return E_INVALIDARG;
    *Out = NULL;
    if (IsEqualIID(Iid, &IID_IUnknown) || IsEqualIID(Iid, &IID_IViewChapter))
        *Out = &View->IViewChapter_iface;
    else if (IsEqualIID(Iid, &IID_IViewFilter))
        *Out = &View->IViewFilter_iface;
    else if (IsEqualIID(Iid, &IID_IViewSort))
        *Out = &View->IViewSort_iface;
    else
        return E_NOINTERFACE;
    InterlockedIncrement(&View->References);
    return S_OK;
}

static ULONG View_Release(VIEW *View)
{
    ULONG References = InterlockedDecrement(&View->References);

    if (!References)
    {
        IRowsetExactScroll_Release(&View->Rowset->IRowsetExactScroll_iface);
        free(View->SortColumns);
        free(View->SortOrders);
        free(View->Kept);
        free(View);
    }
    return References;
}

#define DEFINE_VIEW_UNKNOWN(prefix, type) \
static HRESULT WINAPI prefix##_QueryInterface(type *iface, REFIID riid, void **out) \
{ \
    return View_QueryInterface(impl_from_##type(iface), riid, out); \
} \
static ULONG WINAPI prefix##_AddRef(type *iface) \
{ \
    return InterlockedIncrement(&impl_from_##type(iface)->References); \
} \
static ULONG WINAPI prefix##_Release(type *iface) \
{ \
    return View_Release(impl_from_##type(iface)); \
}

DEFINE_VIEW_UNKNOWN(viewchapter, IViewChapter)
DEFINE_VIEW_UNKNOWN(viewfilter, IViewFilter)
DEFINE_VIEW_UNKNOWN(viewsort, IViewSort)

static int CompareRows(const VIEW *View, ULONG First, ULONG Second)
{
    ULONG i;

    for (i = 0; i < View->SortCount; i++)
    {
        ULONG Column = (ULONG)View->SortColumns[i] - 1;
        int Order = CompareCells(View->Rowset->Columns[Column].Type, GetCell(View->Rowset, First, Column),
                                 GetCell(View->Rowset, Second, Column));

        if (Order)
            return View->SortOrders[i] == DBSORT_DESCENDING ? -Order : Order;
    }
    return 0;
}

static void SortRows(const VIEW *View, ULONG *Order, ULONG Count)
{
    ULONG i, j;

    for (i = 1; i < Count; i++)
    {
        ULONG Row = Order[i];

        for (j = i; j && CompareRows(View, Order[j - 1], Row) > 0; j--)
            Order[j] = Order[j - 1];
        Order[j] = Row;
    }
}

static HRESULT AddChapter(ROWSET *Rowset, CURSOR *Cursor, HCHAPTER *Chapter)
{
    CURSOR **Chapters;
    ULONG i;

    for (i = 0; i < Rowset->ChapterCount && Rowset->Chapters[i]; i++)
        ;
    if (i == Rowset->ChapterCount)
    {
        Chapters = realloc(Rowset->Chapters, (i + 1) * sizeof(*Chapters));
        if (!Chapters)
            return E_OUTOFMEMORY;
        Rowset->Chapters = Chapters;
        Rowset->ChapterCount++;
    }
    Rowset->Chapters[i] = Cursor;
    *Chapter = i + 1;
    return S_OK;
}

static HRESULT WINAPI viewchapter_GetSpecification(IViewChapter *iface, REFIID riid, IUnknown **rowset)
{
    VIEW *View = impl_from_IViewChapter(iface);

    TRACE("(%p)->(%s %p)\n", View, debugstr_guid(riid), rowset);

    if (!rowset)
        return E_INVALIDARG;
    *rowset = NULL;
    return IUnknown_QueryInterface(View->Rowset->Outer, riid, (void **)rowset);
}

static HRESULT WINAPI viewchapter_OpenViewChapter(IViewChapter *iface, HCHAPTER source, HCHAPTER *chapter)
{
    VIEW *View = impl_from_IViewChapter(iface);
    ROWSET *Rowset = View->Rowset;
    CURSOR *Source, *Cursor;
    HRESULT Status;
    ULONG i, Row;

    TRACE("(%p)->(%Iu %p)\n", View, source, chapter);

    if (!chapter)
        return E_INVALIDARG;
    *chapter = DB_NULL_HCHAPTER;
    Cursor = calloc(1, sizeof(*Cursor));
    if (!Cursor)
        return E_OUTOFMEMORY;
    Cursor->References = 1;

    EnterCriticalSection(&Rowset->Lock);
    Source = GetRowsetCursor(Rowset, source);
    if (!Source)
    {
        Status = DB_E_BADCHAPTER;
    }
    else if (!(Cursor->Order = malloc((Source->Count + 1) * sizeof(*Cursor->Order))))
    {
        Status = E_OUTOFMEMORY;
    }
    else
    {
        for (i = 0; i < Source->Count; i++)
        {
            Row = GetCursorRow(Source, i);
            if (!View->Kept || View->Kept[Row])
                Cursor->Order[Cursor->Count++] = Row;
        }
        SortRows(View, Cursor->Order, Cursor->Count);
        Status = AddChapter(Rowset, Cursor, chapter);
    }
    LeaveCriticalSection(&Rowset->Lock);
    if (FAILED(Status))
        DestroyRowsetCursor(Cursor);
    return Status;
}

static const IViewChapterVtbl viewchapter_vtbl =
{
    viewchapter_QueryInterface,
    viewchapter_AddRef,
    viewchapter_Release,
    viewchapter_GetSpecification,
    viewchapter_OpenViewChapter
};

static HRESULT WINAPI viewfilter_GetFilter(IViewFilter *iface, HACCESSOR accessor, DBCOUNTITEM *rows,
                                           DBCOMPAREOP *operators[], void *criteria)
{
    TRACE("(%p)->(%Iu %p %p %p)\n", iface, accessor, rows, operators, criteria);
    return E_NOTIMPL;
}

static HRESULT WINAPI viewfilter_GetFilterBindings(IViewFilter *iface, DBCOUNTITEM *count, DBBINDING **bindings)
{
    TRACE("(%p)->(%p %p)\n", iface, count, bindings);
    return E_NOTIMPL;
}

static HRESULT WINAPI viewfilter_SetFilter(IViewFilter *iface, HACCESSOR accessor, DBCOUNTITEM rows,
                                           DBCOMPAREOP operators[], void *criteria)
{
    VIEW *View = impl_from_IViewFilter(iface);
    ROWSET *Rowset = View->Rowset;
    DBLENGTH RowSize;
    CRITERION Criterion;
    DBBINDING Binding;
    HRESULT Status;
    DBCOUNTITEM i;
    BOOL *Kept;
    ULONG Row;

    TRACE("(%p)->(%Iu %Iu %p %p)\n", View, accessor, rows, operators, criteria);

    if (!rows)
        return S_OK;
    if (!accessor || !operators || !criteria)
        return E_INVALIDARG;
    Status = GetCriterionBinding(Rowset, accessor, &Binding, &RowSize);
    if (FAILED(Status))
        return Status;
    Kept = calloc(Rowset->RowCount + 1, sizeof(*Kept));
    if (!Kept)
        return E_OUTOFMEMORY;

    for (i = 0; i < rows && SUCCEEDED(Status); i++)
    {
        DBCOMPAREOP Operator = operators[i];

        Status = ReadCriterion(Rowset, &Binding, (BYTE *)criteria + i * RowSize, &Criterion);
        if (SUCCEEDED(Status))
            Status = CheckOperator(&Criterion, &Operator, FILTER_E_BADCOMPAREOP);
        for (Row = 0; Row < Rowset->RowCount && SUCCEEDED(Status); Row++)
            Kept[Row] |= MatchesCriterion(Rowset, Row, &Criterion, Operator);
        FreeCriterion(&Criterion);
    }
    if (FAILED(Status))
    {
        free(Kept);
        return Status;
    }
    EnterCriticalSection(&Rowset->Lock);
    free(View->Kept);
    View->Kept = Kept;
    LeaveCriticalSection(&Rowset->Lock);
    return S_OK;
}

static const IViewFilterVtbl viewfilter_vtbl =
{
    viewfilter_QueryInterface,
    viewfilter_AddRef,
    viewfilter_Release,
    viewfilter_GetFilter,
    viewfilter_GetFilterBindings,
    viewfilter_SetFilter
};

static HRESULT WINAPI viewsort_GetSortOrder(IViewSort *iface, DBORDINAL *count, DBORDINAL *columns[],
                                            DBSORT *orders[])
{
    VIEW *View = impl_from_IViewSort(iface);
    HRESULT Status = S_OK;

    TRACE("(%p)->(%p %p %p)\n", View, count, columns, orders);

    if (!count || !columns || !orders)
        return E_INVALIDARG;
    *count = 0;
    *columns = NULL;
    *orders = NULL;
    EnterCriticalSection(&View->Rowset->Lock);
    if (View->SortCount)
    {
        *columns = CoTaskMemAlloc(View->SortCount * sizeof(**columns));
        *orders = CoTaskMemAlloc(View->SortCount * sizeof(**orders));
        if (*columns && *orders)
        {
            memcpy(*columns, View->SortColumns, View->SortCount * sizeof(**columns));
            memcpy(*orders, View->SortOrders, View->SortCount * sizeof(**orders));
            *count = View->SortCount;
        }
        else
        {
            CoTaskMemFree(*columns);
            CoTaskMemFree(*orders);
            *columns = NULL;
            *orders = NULL;
            Status = E_OUTOFMEMORY;
        }
    }
    LeaveCriticalSection(&View->Rowset->Lock);
    return Status;
}

static HRESULT WINAPI viewsort_SetSortOrder(IViewSort *iface, DBORDINAL count, const DBORDINAL columns[],
                                            const DBSORT orders[])
{
    VIEW *View = impl_from_IViewSort(iface);
    DBORDINAL *Columns;
    DBSORT *Orders;
    DBORDINAL i;

    TRACE("(%p)->(%Iu %p %p)\n", View, count, columns, orders);

    if (count && (!columns || !orders))
        return E_INVALIDARG;
    if (count > USHRT_MAX)
        return E_OUTOFMEMORY;
    for (i = 0; i < count; i++)
    {
        if (!columns[i] || columns[i] > View->Rowset->ColumnCount)
            return E_FAIL;
    }
    Columns = malloc(((size_t)count + 1) * sizeof(*Columns));
    Orders = malloc(((size_t)count + 1) * sizeof(*Orders));
    if (!Columns || !Orders)
    {
        free(Columns);
        free(Orders);
        return E_OUTOFMEMORY;
    }
    if (count)
    {
        memcpy(Columns, columns, (size_t)count * sizeof(*Columns));
        memcpy(Orders, orders, (size_t)count * sizeof(*Orders));
    }
    EnterCriticalSection(&View->Rowset->Lock);
    free(View->SortColumns);
    free(View->SortOrders);
    View->SortColumns = Columns;
    View->SortOrders = Orders;
    View->SortCount = (ULONG)count;
    LeaveCriticalSection(&View->Rowset->Lock);
    return S_OK;
}

static const struct IViewSortVtbl viewsort_vtbl =
{
    viewsort_QueryInterface,
    viewsort_AddRef,
    viewsort_Release,
    viewsort_GetSortOrder,
    viewsort_SetSortOrder
};

static HRESULT WINAPI rowsetview_CreateView(IRowsetView *iface, IUnknown *outer, REFIID riid, IUnknown **out)
{
    ROWSET *Rowset = impl_from_IRowsetView(iface);
    HRESULT Status;
    VIEW *View;

    TRACE("(%p)->(%p %s %p)\n", Rowset, outer, debugstr_guid(riid), out);

    if (!out)
        return E_INVALIDARG;
    *out = NULL;
    if (outer)
        return DB_E_NOAGGREGATION;
    View = calloc(1, sizeof(*View));
    if (!View)
        return E_OUTOFMEMORY;
    View->IViewChapter_iface.lpVtbl = &viewchapter_vtbl;
    View->IViewFilter_iface.lpVtbl = &viewfilter_vtbl;
    View->IViewSort_iface.lpVtbl = &viewsort_vtbl;
    View->References = 1;
    View->Rowset = Rowset;
    IRowsetView_AddRef(iface);
    Status = View_QueryInterface(View, riid, (void **)out);
    View_Release(View);
    return Status;
}

static HRESULT WINAPI rowsetview_GetView(IRowsetView *iface, HCHAPTER chapter, REFIID riid, HCHAPTER *source,
                                         IUnknown **view)
{
    TRACE("(%p)->(%Iu %s %p %p)\n", iface, chapter, debugstr_guid(riid), source, view);
    return E_NOTIMPL;
}

static const IRowsetViewVtbl rowsetview_vtbl =
{
    rowsetview_QueryInterface,
    rowsetview_AddRef,
    rowsetview_Release,
    rowsetview_CreateView,
    rowsetview_GetView
};

static HRESULT WINAPI container_EnumConnectionPoints(IConnectionPointContainer *iface, IEnumConnectionPoints **out)
{
    ROWSET *Rowset = impl_from_IConnectionPointContainer(iface);
    CONNECTDATA Points[POINT_COUNT] = { { 0 } };
    ULONG i;

    TRACE("(%p)->(%p)\n", Rowset, out);

    for (i = 0; i < POINT_COUNT; i++)
        Points[i].pUnk = (IUnknown *)&Rowset->Points[i].IConnectionPoint_iface;
    return create_connection_enum(TRUE, Points, POINT_COUNT, 0, (void **)out);
}

static HRESULT WINAPI container_FindConnectionPoint(IConnectionPointContainer *iface, REFIID riid,
                                                    IConnectionPoint **out)
{
    ROWSET *Rowset = impl_from_IConnectionPointContainer(iface);
    ULONG i;

    TRACE("(%p)->(%s %p)\n", Rowset, debugstr_guid(riid), out);

    if (!out)
        return E_POINTER;
    *out = NULL;
    for (i = 0; i < POINT_COUNT; i++)
    {
        if (!IsEqualIID(riid, Rowset->Points[i].Iid))
            continue;
        *out = &Rowset->Points[i].IConnectionPoint_iface;
        IConnectionPoint_AddRef(*out);
        return S_OK;
    }
    return CONNECT_E_NOCONNECTION;
}

static const IConnectionPointContainerVtbl container_vtbl =
{
    container_QueryInterface,
    container_AddRef,
    container_Release,
    container_EnumConnectionPoints,
    container_FindConnectionPoint
};

static HRESULT WINAPI point_QueryInterface(IConnectionPoint *iface, REFIID riid, void **out)
{
    if (!out)
        return E_POINTER;
    *out = NULL;
    if (!IsEqualIID(riid, &IID_IUnknown) && !IsEqualIID(riid, &IID_IConnectionPoint))
        return E_NOINTERFACE;
    *out = iface;
    IConnectionPoint_AddRef(iface);
    return S_OK;
}

static ULONG WINAPI point_AddRef(IConnectionPoint *iface)
{
    return IUnknown_AddRef(impl_from_IConnectionPoint(iface)->Rowset->Outer);
}

static ULONG WINAPI point_Release(IConnectionPoint *iface)
{
    return IUnknown_Release(impl_from_IConnectionPoint(iface)->Rowset->Outer);
}

static HRESULT WINAPI point_GetConnectionInterface(IConnectionPoint *iface, IID *iid)
{
    if (!iid)
        return E_POINTER;
    *iid = *impl_from_IConnectionPoint(iface)->Iid;
    return S_OK;
}

static HRESULT WINAPI point_GetConnectionPointContainer(IConnectionPoint *iface, IConnectionPointContainer **out)
{
    if (!out)
        return E_POINTER;
    *out = &impl_from_IConnectionPoint(iface)->Rowset->IConnectionPointContainer_iface;
    IConnectionPointContainer_AddRef(*out);
    return S_OK;
}

static HRESULT GetGlobals(ROWSET *Rowset)
{
    IGlobalInterfaceTable *Globals;
    HRESULT Status;

    if (Rowset->Globals)
        return S_OK;
    Status = CoCreateInstance(&CLSID_StdGlobalInterfaceTable, NULL, CLSCTX_INPROC_SERVER, &IID_IGlobalInterfaceTable,
                              (void **)&Globals);
    if (SUCCEEDED(Status) && InterlockedCompareExchangePointer((void **)&Rowset->Globals, Globals, NULL))
        IGlobalInterfaceTable_Release(Globals);
    return Status;
}

static HRESULT WINAPI point_Advise(IConnectionPoint *iface, IUnknown *sink, DWORD *cookie)
{
    CONNECTION_POINT *Point = impl_from_IConnectionPoint(iface);
    ROWSET *Rowset = Point->Rowset;
    IUnknown *Typed;
    HRESULT Status;
    DWORD Global;
    SINK *Sinks;

    TRACE("(%p)->(%p %p)\n", Point, sink, cookie);

    if (!sink || !cookie)
        return E_POINTER;
    *cookie = 0;
    if (FAILED(IUnknown_QueryInterface(sink, Point->Iid, (void **)&Typed)))
        return CONNECT_E_CANNOTCONNECT;
    Status = GetGlobals(Rowset);
    if (SUCCEEDED(Status))
        Status = IGlobalInterfaceTable_RegisterInterfaceInGlobal(Rowset->Globals, Typed, Point->Iid, &Global);
    IUnknown_Release(Typed);
    if (FAILED(Status))
        return Status;

    EnterCriticalSection(&Rowset->Lock);
    Sinks = realloc(Point->Sinks, (Point->SinkCount + 1) * sizeof(*Sinks));
    if (Sinks)
    {
        Point->Sinks = Sinks;
        Sinks += Point->SinkCount++;
        memset(Sinks, 0, sizeof(*Sinks));
        Sinks->Cookie = *cookie = ++Point->LastCookie;
        Sinks->Global = Global;
    }
    LeaveCriticalSection(&Rowset->Lock);
    if (!Sinks)
    {
        IGlobalInterfaceTable_RevokeInterfaceFromGlobal(Rowset->Globals, Global);
        return E_OUTOFMEMORY;
    }
    return S_OK;
}

static HRESULT WINAPI point_Unadvise(IConnectionPoint *iface, DWORD cookie)
{
    CONNECTION_POINT *Point = impl_from_IConnectionPoint(iface);
    BOOL Found = FALSE;
    DWORD Global = 0;
    ULONG i;

    TRACE("(%p)->(%lu)\n", Point, cookie);

    EnterCriticalSection(&Point->Rowset->Lock);
    for (i = 0; i < Point->SinkCount; i++)
    {
        if (Point->Sinks[i].Cookie != cookie)
            continue;
        Global = Point->Sinks[i].Global;
        Point->SinkCount--;
        memmove(&Point->Sinks[i], &Point->Sinks[i + 1], (Point->SinkCount - i) * sizeof(*Point->Sinks));
        Found = TRUE;
        break;
    }
    LeaveCriticalSection(&Point->Rowset->Lock);
    if (!Found)
        return CONNECT_E_NOCONNECTION;
    IGlobalInterfaceTable_RevokeInterfaceFromGlobal(Point->Rowset->Globals, Global);
    return S_OK;
}

static HRESULT WINAPI point_EnumConnections(IConnectionPoint *iface, IEnumConnections **out)
{
    CONNECTION_POINT *Point = impl_from_IConnectionPoint(iface);
    ULONG Total, Count = 0, i;
    CONNECTDATA *Connections;
    HRESULT Status;
    DWORD *Globals;

    TRACE("(%p)->(%p)\n", Point, out);

    if (!out)
        return E_POINTER;
    *out = NULL;
    EnterCriticalSection(&Point->Rowset->Lock);
    Total = Point->SinkCount;
    Connections = calloc(Total + 1, sizeof(*Connections));
    Globals = calloc(Total + 1, sizeof(*Globals));
    for (i = 0; i < Total && Connections && Globals; i++)
    {
        Connections[i].dwCookie = Point->Sinks[i].Cookie;
        Globals[i] = Point->Sinks[i].Global;
    }
    LeaveCriticalSection(&Point->Rowset->Lock);
    if (!Connections || !Globals)
    {
        free(Connections);
        free(Globals);
        return E_OUTOFMEMORY;
    }
    for (i = 0; i < Total; i++)
    {
        Connections[Count].dwCookie = Connections[i].dwCookie;
        if (SUCCEEDED(IGlobalInterfaceTable_GetInterfaceFromGlobal(Point->Rowset->Globals, Globals[i], Point->Iid,
                                                                   (void **)&Connections[Count].pUnk)))
        {
            Count++;
        }
    }
    Status = create_connection_enum(FALSE, Connections, Count, 0, (void **)out);
    for (i = 0; i < Count; i++)
        IUnknown_Release(Connections[i].pUnk);
    free(Connections);
    free(Globals);
    return Status;
}

static const IConnectionPointVtbl point_vtbl =
{
    point_QueryInterface,
    point_AddRef,
    point_Release,
    point_GetConnectionInterface,
    point_GetConnectionPointContainer,
    point_Advise,
    point_Unadvise,
    point_EnumConnections
};

ROWSET_CELL *add_rowset_row(ROWSET *Rowset)
{
    ULONG Capacity = Rowset->Capacity + 16;
    ROWSET_CELL *Cells;
    LONG *References;

    if (Rowset->RowCount == Rowset->Capacity)
    {
        Cells = realloc(Rowset->Cells, Capacity * Rowset->ColumnCount * sizeof(*Cells));
        if (!Cells)
            return NULL;
        Rowset->Cells = Cells;
        References = realloc(Rowset->RowReferences, Capacity * sizeof(*References));
        if (!References)
            return NULL;
        Rowset->RowReferences = References;
        Rowset->Capacity = Capacity;
    }
    Rowset->RowReferences[Rowset->RowCount] = 0;
    Cells = GetCell(Rowset, Rowset->RowCount++, 0);
    memset(Cells, 0, Rowset->ColumnCount * sizeof(*Cells));
    return Cells;
}

BOOL set_rowset_text(ROWSET_CELL *Cell, const WCHAR *Text)
{
    Cell->Text = _wcsdup(Text);
    Cell->Present = Cell->Text != NULL;
    return Cell->Present;
}

HRESULT create_rowset(IUnknown *Outer, const ROWSET_COLUMN *Columns, ULONG Count, ROWSET **Out)
{
    ROWSET *Rowset = calloc(1, sizeof(*Rowset));
    IUnknown *Convert;
    HRESULT Status;
    ULONG i;

    if (!Rowset)
        return E_OUTOFMEMORY;
    Rowset->IUnknown_inner.lpVtbl = &inner_vtbl;
    Rowset->IRowsetExactScroll_iface.lpVtbl = &rowset_vtbl;
    Rowset->IAccessor_iface.lpVtbl = &accessor_vtbl;
    Rowset->IChapteredRowset_iface.lpVtbl = &chapters_vtbl;
    Rowset->IColumnsInfo_iface.lpVtbl = &columnsinfo_vtbl;
    Rowset->IColumnsRowset_iface.lpVtbl = &columnsrowset_vtbl;
    Rowset->IConnectionPointContainer_iface.lpVtbl = &container_vtbl;
    Rowset->IConvertType_iface.lpVtbl = &converttype_vtbl;
    Rowset->IParentRowset_iface.lpVtbl = &parent_vtbl;
    Rowset->IRowsetFind_iface.lpVtbl = &find_vtbl;
    Rowset->IRowsetIdentity_iface.lpVtbl = &identity_vtbl;
    Rowset->IRowsetInfo_iface.lpVtbl = &rowsetinfo_vtbl;
    Rowset->IRowsetRefresh_iface.lpVtbl = &refresh_vtbl;
    Rowset->IRowsetView_iface.lpVtbl = &rowsetview_vtbl;
    Rowset->ISupportErrorInfo_iface.lpVtbl = &supporterror_vtbl;
    for (i = 0; i < POINT_COUNT; i++)
    {
        Rowset->Points[i].IConnectionPoint_iface.lpVtbl = &point_vtbl;
        Rowset->Points[i].Rowset = Rowset;
    }
    Rowset->Points[POINT_NOTIFY].Iid = &IID_IRowsetNotify;
    Rowset->Points[POINT_ASYNCH].Iid = &IID_IDBAsynchNotify;
    Rowset->Outer = Outer ? Outer : &Rowset->IUnknown_inner;
    Rowset->References = 1;
    for (i = 0; i < ARRAY_SIZE(RowsetProperties); i++)
        Rowset->Values[i] = RowsetProperties[i].Value;
    InitializeCriticalSection(&Rowset->Lock);

    Status = create_rowset_convert((void **)&Convert);
    if (SUCCEEDED(Status))
    {
        Status = IUnknown_QueryInterface(Convert, &IID_IDataConvert, (void **)&Rowset->Convert);
        IUnknown_Release(Convert);
    }
    if (SUCCEEDED(Status))
        Status = CoCreateFreeThreadedMarshaler(Rowset->Outer, &Rowset->Marshaler);
    if (SUCCEEDED(Status) && !(Rowset->Columns = malloc(Count * sizeof(*Columns))))
        Status = E_OUTOFMEMORY;
    if (FAILED(Status))
    {
        destroy_rowset(Rowset);
        return Status;
    }
    memcpy(Rowset->Columns, Columns, Count * sizeof(*Columns));
    Rowset->ColumnCount = Count;
    *Out = Rowset;
    return S_OK;
}

HRESULT finish_rowset(ROWSET *Rowset, REFIID Iid, IUnknown **Out)
{
    HRESULT Status;

    Rowset->Natural.Count = Rowset->RowCount;
    Status = IUnknown_QueryInterface(&Rowset->IUnknown_inner, Iid, (void **)Out);
    IUnknown_Release(&Rowset->IUnknown_inner);
    return Status;
}
