/*
 * PROJECT:     LiberNT OLE DB Core Services
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Row position object
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdarg.h>

#define COBJMACROS

#include "windef.h"
#include "winbase.h"
#include "ole2.h"
#include "olectl.h"

#include "oledb.h"
#include "oledberr.h"

#include "oledb_private.h"
#include "wine/debug.h"

WINE_DEFAULT_DEBUG_CHANNEL(oledb);

#define REASON_COUNT (DBREASON_ROWPOSITION_CLEARED - DBREASON_ROWPOSITION_CHANGED + 1)
#define ALL_PHASES   0xff

struct sink
{
    IRowPositionChange *callback;
    BYTE unwanted[REASON_COUNT];
};

struct row_position
{
    IUnknown IUnknown_inner;
    IRowPosition IRowPosition_iface;
    IConnectionPointContainer IConnectionPointContainer_iface;
    IConnectionPoint IConnectionPoint_iface;
    IUnknown *outer;
    IUnknown *marshaler;
    LONG ref;
    CRITICAL_SECTION lock;

    IRowset *rowset;
    IChapteredRowset *chaptered;
    HCHAPTER chapter;
    HROW row;
    DBPOSITIONFLAGS flags;
    BOOL cleared;

    struct sink *sinks;
    DWORD sink_count;
};

struct connection_enum
{
    union
    {
        IEnumConnections connections;
        IEnumConnectionPoints points;
    } iface;
    LONG ref;
    BOOL is_points;
    ULONG count;
    ULONG pos;
    CONNECTDATA items[1];
};

static HRESULT create_connection_enum(BOOL is_points, const CONNECTDATA *items, ULONG count, ULONG pos, void **obj);

static struct connection_enum *impl_from_enum(void *iface)
{
    return CONTAINING_RECORD(iface, struct connection_enum, iface);
}

static HRESULT enum_query_interface(void *iface, REFIID riid, void **obj)
{
    struct connection_enum *This = impl_from_enum(iface);

    if (!obj) return E_POINTER;
    *obj = NULL;
    if (!IsEqualIID(riid, &IID_IUnknown)
        && !IsEqualIID(riid, This->is_points ? &IID_IEnumConnectionPoints : &IID_IEnumConnections))
        return E_NOINTERFACE;
    InterlockedIncrement(&This->ref);
    *obj = iface;
    return S_OK;
}

static ULONG enum_addref(void *iface)
{
    return InterlockedIncrement(&impl_from_enum(iface)->ref);
}

static ULONG enum_release(void *iface)
{
    struct connection_enum *This = impl_from_enum(iface);
    ULONG i, ref = InterlockedDecrement(&This->ref);

    if (!ref)
    {
        for (i = 0; i < This->count; i++) IUnknown_Release(This->items[i].pUnk);
        free(This);
    }
    return ref;
}

static HRESULT enum_next(void *iface, ULONG count, CONNECTDATA *connections, IConnectionPoint **points, ULONG *fetched)
{
    struct connection_enum *This = impl_from_enum(iface);
    ULONG done;

    if ((!connections && !points) || (!fetched && count != 1)) return E_POINTER;
    for (done = 0; done < count && This->pos < This->count; done++, This->pos++)
    {
        IUnknown_AddRef(This->items[This->pos].pUnk);
        if (points) points[done] = (IConnectionPoint *)This->items[This->pos].pUnk;
        else connections[done] = This->items[This->pos];
    }
    if (fetched) *fetched = done;
    return done == count ? S_OK : S_FALSE;
}

static HRESULT enum_skip(void *iface, ULONG count)
{
    struct connection_enum *This = impl_from_enum(iface);
    ULONG left = This->count - This->pos;

    This->pos += min(count, left);
    return count <= left ? S_OK : S_FALSE;
}

static HRESULT enum_reset(void *iface)
{
    impl_from_enum(iface)->pos = 0;
    return S_OK;
}

static HRESULT enum_clone(void *iface, void **obj)
{
    struct connection_enum *This = impl_from_enum(iface);

    return create_connection_enum(This->is_points, This->items, This->count, This->pos, obj);
}

static HRESULT WINAPI enum_connections_QueryInterface(IEnumConnections *iface, REFIID riid, void **obj)
{
    return enum_query_interface(iface, riid, obj);
}

static ULONG WINAPI enum_connections_AddRef(IEnumConnections *iface)
{
    return enum_addref(iface);
}

static ULONG WINAPI enum_connections_Release(IEnumConnections *iface)
{
    return enum_release(iface);
}

static HRESULT WINAPI enum_connections_Next(IEnumConnections *iface, ULONG count, CONNECTDATA *data, ULONG *fetched)
{
    return enum_next(iface, count, data, NULL, fetched);
}

static HRESULT WINAPI enum_connections_Skip(IEnumConnections *iface, ULONG count)
{
    return enum_skip(iface, count);
}

static HRESULT WINAPI enum_connections_Reset(IEnumConnections *iface)
{
    return enum_reset(iface);
}

static HRESULT WINAPI enum_connections_Clone(IEnumConnections *iface, IEnumConnections **obj)
{
    return enum_clone(iface, (void **)obj);
}

static const IEnumConnectionsVtbl enum_connections_vtbl =
{
    enum_connections_QueryInterface,
    enum_connections_AddRef,
    enum_connections_Release,
    enum_connections_Next,
    enum_connections_Skip,
    enum_connections_Reset,
    enum_connections_Clone
};

static HRESULT WINAPI enum_points_QueryInterface(IEnumConnectionPoints *iface, REFIID riid, void **obj)
{
    return enum_query_interface(iface, riid, obj);
}

static ULONG WINAPI enum_points_AddRef(IEnumConnectionPoints *iface)
{
    return enum_addref(iface);
}

static ULONG WINAPI enum_points_Release(IEnumConnectionPoints *iface)
{
    return enum_release(iface);
}

static HRESULT WINAPI enum_points_Next(IEnumConnectionPoints *iface, ULONG count, IConnectionPoint **points,
                                       ULONG *fetched)
{
    return enum_next(iface, count, NULL, points, fetched);
}

static HRESULT WINAPI enum_points_Skip(IEnumConnectionPoints *iface, ULONG count)
{
    return enum_skip(iface, count);
}

static HRESULT WINAPI enum_points_Reset(IEnumConnectionPoints *iface)
{
    return enum_reset(iface);
}

static HRESULT WINAPI enum_points_Clone(IEnumConnectionPoints *iface, IEnumConnectionPoints **obj)
{
    return enum_clone(iface, (void **)obj);
}

static const IEnumConnectionPointsVtbl enum_points_vtbl =
{
    enum_points_QueryInterface,
    enum_points_AddRef,
    enum_points_Release,
    enum_points_Next,
    enum_points_Skip,
    enum_points_Reset,
    enum_points_Clone
};

static HRESULT create_connection_enum(BOOL is_points, const CONNECTDATA *items, ULONG count, ULONG pos, void **obj)
{
    struct connection_enum *This;
    ULONG i;

    if (!obj) return E_POINTER;
    *obj = NULL;
    if (!(This = malloc(FIELD_OFFSET(struct connection_enum, items[count + 1])))) return E_OUTOFMEMORY;

    if (is_points) This->iface.points.lpVtbl = &enum_points_vtbl;
    else This->iface.connections.lpVtbl = &enum_connections_vtbl;
    This->ref = 1;
    This->is_points = is_points;
    This->count = count;
    This->pos = pos;
    for (i = 0; i < count; i++)
    {
        This->items[i] = items[i];
        IUnknown_AddRef(This->items[i].pUnk);
    }

    *obj = &This->iface;
    return S_OK;
}

static struct row_position *impl_from_IUnknown(IUnknown *iface)
{
    return CONTAINING_RECORD(iface, struct row_position, IUnknown_inner);
}

static struct row_position *impl_from_IRowPosition(IRowPosition *iface)
{
    return CONTAINING_RECORD(iface, struct row_position, IRowPosition_iface);
}

static struct row_position *impl_from_IConnectionPointContainer(IConnectionPointContainer *iface)
{
    return CONTAINING_RECORD(iface, struct row_position, IConnectionPointContainer_iface);
}

static struct row_position *impl_from_IConnectionPoint(IConnectionPoint *iface)
{
    return CONTAINING_RECORD(iface, struct row_position, IConnectionPoint_iface);
}

static DWORD notify_sinks(struct row_position *This, DBREASON reason, DBEVENTPHASE phase, BOOL cant_deny, DWORD limit)
{
    UINT index = reason - DBREASON_ROWPOSITION_CHANGED;
    IRowPositionChange *callback;
    HRESULT hr;
    DWORD i;

    for (i = 0;; i++)
    {
        EnterCriticalSection(&This->lock);
        if (i >= This->sink_count || i >= limit)
        {
            LeaveCriticalSection(&This->lock);
            return 0;
        }
        callback = This->sinks[i].unwanted[index] & (1 << phase) ? NULL : This->sinks[i].callback;
        if (callback) IRowPositionChange_AddRef(callback);
        LeaveCriticalSection(&This->lock);
        if (!callback) continue;

        hr = IRowPositionChange_OnRowPositionChange(callback, reason, phase, cant_deny);
        if (hr == DB_S_UNWANTEDPHASE || hr == DB_S_UNWANTEDREASON)
        {
            EnterCriticalSection(&This->lock);
            if (This->sinks[i].callback == callback)
                This->sinks[i].unwanted[index] |= hr == DB_S_UNWANTEDREASON ? ALL_PHASES : 1 << phase;
            LeaveCriticalSection(&This->lock);
        }
        IRowPositionChange_Release(callback);
        if (hr == S_FALSE && !cant_deny) return i + 1;
    }
}

static void release_row(struct row_position *This)
{
    HROW row;

    EnterCriticalSection(&This->lock);
    row = This->row;
    This->row = DB_NULL_HROW;
    This->flags = DBPOSITION_NOROW;
    This->cleared = TRUE;
    LeaveCriticalSection(&This->lock);
    if (row != DB_NULL_HROW) IRowset_ReleaseRows(This->rowset, 1, &row, NULL, NULL, NULL);
}

static HRESULT WINAPI row_position_inner_QueryInterface(IUnknown *iface, REFIID riid, void **obj)
{
    struct row_position *This = impl_from_IUnknown(iface);

    TRACE("(%p)->(%s %p)\n", This, debugstr_guid(riid), obj);

    if (!obj) return E_POINTER;
    *obj = NULL;
    if (IsEqualIID(riid, &IID_IUnknown))
        *obj = This->outer == &This->IUnknown_inner ? (void *)&This->IRowPosition_iface : &This->IUnknown_inner;
    else if (IsEqualIID(riid, &IID_IRowPosition)) *obj = &This->IRowPosition_iface;
    else if (IsEqualIID(riid, &IID_IConnectionPointContainer)) *obj = &This->IConnectionPointContainer_iface;
    else if (IsEqualIID(riid, &IID_IMarshal)) return IUnknown_QueryInterface(This->marshaler, riid, obj);
    else return E_NOINTERFACE;

    IUnknown_AddRef((IUnknown *)*obj);
    return S_OK;
}

static ULONG WINAPI row_position_inner_AddRef(IUnknown *iface)
{
    return InterlockedIncrement(&impl_from_IUnknown(iface)->ref);
}

static ULONG WINAPI row_position_inner_Release(IUnknown *iface)
{
    struct row_position *This = impl_from_IUnknown(iface);
    ULONG ref = InterlockedDecrement(&This->ref);
    DWORD i;

    if (!ref)
    {
        This->ref = 1;
        if (This->rowset) release_row(This);
        if (This->chaptered)
        {
            if (This->chapter != DB_NULL_HCHAPTER)
                IChapteredRowset_ReleaseChapter(This->chaptered, This->chapter, NULL);
            IChapteredRowset_Release(This->chaptered);
        }
        if (This->rowset) IRowset_Release(This->rowset);
        for (i = 0; i < This->sink_count; i++)
            if (This->sinks[i].callback) IRowPositionChange_Release(This->sinks[i].callback);
        free(This->sinks);
        IUnknown_Release(This->marshaler);
        DeleteCriticalSection(&This->lock);
        free(This);
    }
    return ref;
}

static const IUnknownVtbl row_position_inner_vtbl =
{
    row_position_inner_QueryInterface,
    row_position_inner_AddRef,
    row_position_inner_Release
};

static HRESULT WINAPI row_position_QueryInterface(IRowPosition *iface, REFIID riid, void **obj)
{
    return IUnknown_QueryInterface(impl_from_IRowPosition(iface)->outer, riid, obj);
}

static ULONG WINAPI row_position_AddRef(IRowPosition *iface)
{
    return IUnknown_AddRef(impl_from_IRowPosition(iface)->outer);
}

static ULONG WINAPI row_position_Release(IRowPosition *iface)
{
    return IUnknown_Release(impl_from_IRowPosition(iface)->outer);
}

static HRESULT WINAPI row_position_ClearRowPosition(IRowPosition *iface)
{
    struct row_position *This = impl_from_IRowPosition(iface);
    DWORD notified;

    TRACE("(%p)\n", This);

    if (!This->rowset || This->cleared) return E_UNEXPECTED;

    notified = notify_sinks(This, DBREASON_ROWPOSITION_CLEARED, DBEVENTPHASE_OKTODO, FALSE, MAXDWORD);
    if (!notified && notify_sinks(This, DBREASON_ROWPOSITION_CLEARED, DBEVENTPHASE_ABOUTTODO, FALSE, MAXDWORD))
        notified = MAXDWORD;
    if (notified)
    {
        notify_sinks(This, DBREASON_ROWPOSITION_CLEARED, DBEVENTPHASE_FAILEDTODO, TRUE, notified);
        return DB_E_CANCELED;
    }

    release_row(This);
    return S_OK;
}

static HRESULT WINAPI row_position_GetRowPosition(IRowPosition *iface, HCHAPTER *chapter, HROW *row,
                                                  DBPOSITIONFLAGS *flags)
{
    struct row_position *This = impl_from_IRowPosition(iface);
    HRESULT hr = S_OK;

    TRACE("(%p)->(%p %p %p)\n", This, chapter, row, flags);

    if (chapter) *chapter = DB_NULL_HCHAPTER;
    if (flags) *flags = DBPOSITION_NOROW;
    if (!row) return E_INVALIDARG;
    *row = DB_NULL_HROW;
    if (!This->rowset) return E_UNEXPECTED;

    EnterCriticalSection(&This->lock);
    if (This->row != DB_NULL_HROW)
    {
        hr = IRowset_AddRefRows(This->rowset, 1, &This->row, NULL, NULL);
        if (FAILED(hr)) goto done;
    }
    if (chapter && This->chapter != DB_NULL_HCHAPTER)
    {
        hr = IChapteredRowset_AddRefChapter(This->chaptered, This->chapter, NULL);
        if (FAILED(hr))
        {
            if (This->row != DB_NULL_HROW) IRowset_ReleaseRows(This->rowset, 1, &This->row, NULL, NULL, NULL);
            goto done;
        }
        *chapter = This->chapter;
    }
    *row = This->row;
    if (flags) *flags = This->flags;
done:
    LeaveCriticalSection(&This->lock);
    return hr;
}

static HRESULT WINAPI row_position_GetRowset(IRowPosition *iface, REFIID riid, IUnknown **rowset)
{
    struct row_position *This = impl_from_IRowPosition(iface);

    TRACE("(%p)->(%s %p)\n", This, debugstr_guid(riid), rowset);

    if (!This->rowset) return E_UNEXPECTED;
    if (!rowset) return E_INVALIDARG;
    *rowset = NULL;
    return IRowset_QueryInterface(This->rowset, riid, (void **)rowset);
}

static HRESULT WINAPI row_position_Initialize(IRowPosition *iface, IUnknown *rowset)
{
    struct row_position *This = impl_from_IRowPosition(iface);
    IChapteredRowset *chaptered;
    IRowset *new_rowset;
    HRESULT hr;

    TRACE("(%p)->(%p)\n", This, rowset);

    if (This->rowset) return DB_E_ALREADYINITIALIZED;
    if (!rowset) return E_INVALIDARG;

    hr = IUnknown_QueryInterface(rowset, &IID_IRowset, (void **)&new_rowset);
    if (FAILED(hr)) return hr;
    if (FAILED(IUnknown_QueryInterface(rowset, &IID_IChapteredRowset, (void **)&chaptered))) chaptered = NULL;

    EnterCriticalSection(&This->lock);
    if (This->rowset) hr = DB_E_ALREADYINITIALIZED;
    else
    {
        This->chaptered = chaptered;
        This->rowset = new_rowset;
        hr = S_OK;
    }
    LeaveCriticalSection(&This->lock);
    if (FAILED(hr))
    {
        if (chaptered) IChapteredRowset_Release(chaptered);
        IRowset_Release(new_rowset);
    }
    return hr;
}

static HRESULT WINAPI row_position_SetRowPosition(IRowPosition *iface, HCHAPTER chapter, HROW row,
                                                  DBPOSITIONFLAGS flags)
{
    struct row_position *This = impl_from_IRowPosition(iface);
    DBREASON reason = DBREASON_ROWPOSITION_CHANGED;
    HCHAPTER old_chapter;
    HROW old_row;
    HRESULT hr = S_OK;

    TRACE("(%p)->(%Ix %Ix %lu)\n", This, chapter, row, flags);

    EnterCriticalSection(&This->lock);
    if (!This->rowset || !This->cleared) hr = E_UNEXPECTED;
    else This->cleared = FALSE;
    LeaveCriticalSection(&This->lock);
    if (FAILED(hr)) return hr;

    if (chapter != DB_NULL_HCHAPTER && !This->chaptered) return DB_E_BADCHAPTER;
    if (flags > DBPOSITION_EOF)
    {
        notify_sinks(This, reason, DBEVENTPHASE_FAILEDTODO, TRUE, MAXDWORD);
        return E_INVALIDARG;
    }

    if (row != DB_NULL_HROW)
    {
        hr = IRowset_AddRefRows(This->rowset, 1, &row, NULL, NULL);
        if (FAILED(hr))
        {
            notify_sinks(This, reason, DBEVENTPHASE_FAILEDTODO, TRUE, MAXDWORD);
            return hr;
        }
    }

    hr = S_OK;
    if (chapter != This->chapter)
    {
        if (chapter != DB_NULL_HCHAPTER)
        {
            hr = IChapteredRowset_AddRefChapter(This->chaptered, chapter, NULL);
            if (FAILED(hr))
            {
                if (row != DB_NULL_HROW) IRowset_ReleaseRows(This->rowset, 1, &row, NULL, NULL, NULL);
                notify_sinks(This, reason, DBEVENTPHASE_FAILEDTODO, TRUE, MAXDWORD);
                return DB_E_BADCHAPTER;
            }
        }
        EnterCriticalSection(&This->lock);
        old_chapter = This->chapter;
        This->chapter = chapter;
        LeaveCriticalSection(&This->lock);
        if (old_chapter != DB_NULL_HCHAPTER) IChapteredRowset_ReleaseChapter(This->chaptered, old_chapter, NULL);
        reason = DBREASON_ROWPOSITION_CHAPTERCHANGED;
    }

    EnterCriticalSection(&This->lock);
    old_row = This->row;
    This->row = row;
    This->flags = flags;
    LeaveCriticalSection(&This->lock);
    if (old_row != DB_NULL_HROW) IRowset_ReleaseRows(This->rowset, 1, &old_row, NULL, NULL, NULL);
    notify_sinks(This, reason, DBEVENTPHASE_SYNCHAFTER, TRUE, MAXDWORD);
    notify_sinks(This, reason, DBEVENTPHASE_DIDEVENT, TRUE, MAXDWORD);
    return hr;
}

static const IRowPositionVtbl row_position_vtbl =
{
    row_position_QueryInterface,
    row_position_AddRef,
    row_position_Release,
    row_position_ClearRowPosition,
    row_position_GetRowPosition,
    row_position_GetRowset,
    row_position_Initialize,
    row_position_SetRowPosition
};

static HRESULT WINAPI container_QueryInterface(IConnectionPointContainer *iface, REFIID riid, void **obj)
{
    return IUnknown_QueryInterface(impl_from_IConnectionPointContainer(iface)->outer, riid, obj);
}

static ULONG WINAPI container_AddRef(IConnectionPointContainer *iface)
{
    return IUnknown_AddRef(impl_from_IConnectionPointContainer(iface)->outer);
}

static ULONG WINAPI container_Release(IConnectionPointContainer *iface)
{
    return IUnknown_Release(impl_from_IConnectionPointContainer(iface)->outer);
}

static HRESULT WINAPI container_EnumConnectionPoints(IConnectionPointContainer *iface, IEnumConnectionPoints **obj)
{
    struct row_position *This = impl_from_IConnectionPointContainer(iface);
    CONNECTDATA item = { (IUnknown *)&This->IConnectionPoint_iface, 0 };

    TRACE("(%p)->(%p)\n", This, obj);

    return create_connection_enum(TRUE, &item, 1, 0, (void **)obj);
}

static HRESULT WINAPI container_FindConnectionPoint(IConnectionPointContainer *iface, REFIID riid,
                                                    IConnectionPoint **point)
{
    struct row_position *This = impl_from_IConnectionPointContainer(iface);

    TRACE("(%p)->(%s %p)\n", This, debugstr_guid(riid), point);

    if (!point) return E_POINTER;
    *point = NULL;
    if (!IsEqualIID(riid, &IID_IRowPositionChange)) return CONNECT_E_NOCONNECTION;

    *point = &This->IConnectionPoint_iface;
    IConnectionPoint_AddRef(*point);
    return S_OK;
}

static const IConnectionPointContainerVtbl container_vtbl =
{
    container_QueryInterface,
    container_AddRef,
    container_Release,
    container_EnumConnectionPoints,
    container_FindConnectionPoint
};

static HRESULT WINAPI point_QueryInterface(IConnectionPoint *iface, REFIID riid, void **obj)
{
    TRACE("(%p)->(%s %p)\n", iface, debugstr_guid(riid), obj);

    if (!obj) return E_POINTER;
    *obj = NULL;
    if (!IsEqualIID(riid, &IID_IUnknown) && !IsEqualIID(riid, &IID_IConnectionPoint)) return E_NOINTERFACE;
    IConnectionPoint_AddRef(iface);
    *obj = iface;
    return S_OK;
}

static ULONG WINAPI point_AddRef(IConnectionPoint *iface)
{
    return IUnknown_AddRef(impl_from_IConnectionPoint(iface)->outer);
}

static ULONG WINAPI point_Release(IConnectionPoint *iface)
{
    return IUnknown_Release(impl_from_IConnectionPoint(iface)->outer);
}

static HRESULT WINAPI point_GetConnectionInterface(IConnectionPoint *iface, IID *iid)
{
    TRACE("(%p)->(%p)\n", iface, iid);

    if (!iid) return E_POINTER;
    *iid = IID_IRowPositionChange;
    return S_OK;
}

static HRESULT WINAPI point_GetConnectionPointContainer(IConnectionPoint *iface, IConnectionPointContainer **container)
{
    struct row_position *This = impl_from_IConnectionPoint(iface);

    TRACE("(%p)->(%p)\n", This, container);

    if (!container) return E_POINTER;
    *container = &This->IConnectionPointContainer_iface;
    IConnectionPointContainer_AddRef(*container);
    return S_OK;
}

static HRESULT WINAPI point_Advise(IConnectionPoint *iface, IUnknown *sink, DWORD *cookie)
{
    struct row_position *This = impl_from_IConnectionPoint(iface);
    IRowPositionChange *callback;
    struct sink *sinks;
    DWORD i;

    TRACE("(%p)->(%p %p)\n", This, sink, cookie);

    if (!cookie) return E_POINTER;
    *cookie = 0;
    if (!sink) return E_POINTER;
    if (FAILED(IUnknown_QueryInterface(sink, &IID_IRowPositionChange, (void **)&callback)))
        return CONNECT_E_CANNOTCONNECT;

    EnterCriticalSection(&This->lock);
    for (i = 0; i < This->sink_count && This->sinks[i].callback; i++);
    if (i == This->sink_count)
    {
        if (!(sinks = realloc(This->sinks, (i + 1) * sizeof(*sinks))))
        {
            LeaveCriticalSection(&This->lock);
            IRowPositionChange_Release(callback);
            return E_OUTOFMEMORY;
        }
        This->sinks = sinks;
        This->sink_count++;
    }
    memset(&This->sinks[i], 0, sizeof(This->sinks[i]));
    This->sinks[i].callback = callback;
    LeaveCriticalSection(&This->lock);

    *cookie = i + 1;
    return S_OK;
}

static HRESULT WINAPI point_Unadvise(IConnectionPoint *iface, DWORD cookie)
{
    struct row_position *This = impl_from_IConnectionPoint(iface);
    IRowPositionChange *callback = NULL;

    TRACE("(%p)->(%lu)\n", This, cookie);

    EnterCriticalSection(&This->lock);
    if (cookie && cookie <= This->sink_count)
    {
        callback = This->sinks[cookie - 1].callback;
        This->sinks[cookie - 1].callback = NULL;
    }
    LeaveCriticalSection(&This->lock);

    if (!callback) return CONNECT_E_NOCONNECTION;
    IRowPositionChange_Release(callback);
    return S_OK;
}

static HRESULT WINAPI point_EnumConnections(IConnectionPoint *iface, IEnumConnections **obj)
{
    struct row_position *This = impl_from_IConnectionPoint(iface);
    CONNECTDATA *items;
    ULONG count = 0;
    HRESULT hr;
    DWORD i;

    TRACE("(%p)->(%p)\n", This, obj);

    if (!obj) return E_POINTER;
    *obj = NULL;

    EnterCriticalSection(&This->lock);
    if (!(items = malloc((This->sink_count + 1) * sizeof(*items)))) hr = E_OUTOFMEMORY;
    else
    {
        for (i = 0; i < This->sink_count; i++)
        {
            if (!This->sinks[i].callback) continue;
            items[count].pUnk = (IUnknown *)This->sinks[i].callback;
            items[count++].dwCookie = i + 1;
        }
        hr = create_connection_enum(FALSE, items, count, 0, (void **)obj);
    }
    LeaveCriticalSection(&This->lock);

    free(items);
    return hr;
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

HRESULT create_oledb_rowpos(IUnknown *outer, void **obj)
{
    struct row_position *This;
    HRESULT hr;

    TRACE("(%p, %p)\n", outer, obj);

    *obj = NULL;
    if (!(This = calloc(1, sizeof(*This)))) return E_OUTOFMEMORY;

    This->IUnknown_inner.lpVtbl = &row_position_inner_vtbl;
    This->IRowPosition_iface.lpVtbl = &row_position_vtbl;
    This->IConnectionPointContainer_iface.lpVtbl = &container_vtbl;
    This->IConnectionPoint_iface.lpVtbl = &point_vtbl;
    This->outer = outer ? outer : &This->IUnknown_inner;
    This->ref = 1;
    This->row = DB_NULL_HROW;
    This->chapter = DB_NULL_HCHAPTER;
    This->flags = DBPOSITION_NOROW;

    hr = CoCreateFreeThreadedMarshaler(This->outer, &This->marshaler);
    if (FAILED(hr))
    {
        free(This);
        return hr;
    }
    InitializeCriticalSection(&This->lock);

    *obj = &This->IUnknown_inner;
    return S_OK;
}
