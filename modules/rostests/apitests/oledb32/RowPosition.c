/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for the OLE DB row position object
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "Provider.h"
#include <olectl.h>

#ifndef DB_S_UNWANTEDPHASE
#define DB_S_UNWANTEDPHASE ((HRESULT)0x00040ECE)
#endif
#ifndef DB_S_UNWANTEDREASON
#define DB_S_UNWANTEDREASON ((HRESULT)0x00040ECF)
#endif

static const CLSID ClsidRowPosition =
    { 0x2048eee6, 0x7fa2, 0x11d0, { 0x9e, 0x6a, 0x00, 0xa0, 0xc9, 0x13, 0x8c, 0x29 } };

typedef struct
{
    IRowset IRowset_iface;
    IChapteredRowset IChapteredRowset_iface;
    BOOL Chaptered;
    LONG References, Rows, Chapters;
    HRESULT AddRowsStatus;
} ROWSET;

typedef struct
{
    IRowPositionChange IRowPositionChange_iface;
    LONG References;
    UINT Id;
    DBEVENTPHASE Phase;
    HRESULT Status;
    IRowPosition *Read;
} SINK;

static char Log[1024];

static void Trace(const char *Format, ...)
{
    va_list Arguments;

    va_start(Arguments, Format);
    vsprintf(Log + strlen(Log), Format, Arguments);
    va_end(Arguments);
}

static void CheckLog_(int Line, const char *Expected)
{
    ok_(__FILE__, Line)(!strcmp(Log, Expected), "got \"%s\"\n", Log);
    Log[0] = 0;
}
#define CheckLog(Expected) CheckLog_(__LINE__, Expected)

static ROWSET *RowsetFromRowset(IRowset *iface)
{
    return CONTAINING_RECORD(iface, ROWSET, IRowset_iface);
}

static ROWSET *RowsetFromChaptered(IChapteredRowset *iface)
{
    return CONTAINING_RECORD(iface, ROWSET, IChapteredRowset_iface);
}

static HRESULT WINAPI Rowset_QueryInterface(IRowset *iface, REFIID Iid, void **Out)
{
    ROWSET *Rowset = RowsetFromRowset(iface);

    *Out = NULL;
    if (IsEqualIID(Iid, &IID_IUnknown) || IsEqualIID(Iid, &IID_IRowset))
        *Out = iface;
    else if (IsEqualIID(Iid, &IID_IChapteredRowset) && Rowset->Chaptered)
        *Out = &Rowset->IChapteredRowset_iface;
    else
        return E_NOINTERFACE;
    Rowset->References++;
    return S_OK;
}

static ULONG WINAPI Rowset_AddRef(IRowset *iface)
{
    return ++RowsetFromRowset(iface)->References;
}

static ULONG WINAPI Rowset_Release(IRowset *iface)
{
    return --RowsetFromRowset(iface)->References;
}

static HRESULT WINAPI Rowset_AddRefRows(IRowset *iface, DBCOUNTITEM Count, const HROW Rows[], DBREFCOUNT References[],
                                        DBROWSTATUS Status[])
{
    ROWSET *Rowset = RowsetFromRowset(iface);

    Trace("+r%lu;", (ULONG)Rows[0]);
    if (SUCCEEDED(Rowset->AddRowsStatus))
        Rowset->Rows += Count;
    return Rowset->AddRowsStatus;
}

static HRESULT WINAPI Rowset_GetData(IRowset *iface, HROW Row, HACCESSOR Accessor, void *Data)
{
    return E_NOTIMPL;
}

static HRESULT WINAPI Rowset_GetNextRows(IRowset *iface, HCHAPTER Chapter, DBROWOFFSET Offset, DBROWCOUNT Count,
                                         DBCOUNTITEM *Obtained, HROW **Rows)
{
    return E_NOTIMPL;
}

static HRESULT WINAPI Rowset_ReleaseRows(IRowset *iface, DBCOUNTITEM Count, const HROW Rows[], DBROWOPTIONS Options[],
                                         DBREFCOUNT References[], DBROWSTATUS Status[])
{
    Trace("-r%lu;", (ULONG)Rows[0]);
    RowsetFromRowset(iface)->Rows -= Count;
    return S_OK;
}

static HRESULT WINAPI Rowset_RestartPosition(IRowset *iface, HCHAPTER Chapter)
{
    return E_NOTIMPL;
}

static const IRowsetVtbl RowsetVtbl =
{
    Rowset_QueryInterface,
    Rowset_AddRef,
    Rowset_Release,
    Rowset_AddRefRows,
    Rowset_GetData,
    Rowset_GetNextRows,
    Rowset_ReleaseRows,
    Rowset_RestartPosition
};

static HRESULT WINAPI Chaptered_QueryInterface(IChapteredRowset *iface, REFIID Iid, void **Out)
{
    return IRowset_QueryInterface(&RowsetFromChaptered(iface)->IRowset_iface, Iid, Out);
}

static ULONG WINAPI Chaptered_AddRef(IChapteredRowset *iface)
{
    return ++RowsetFromChaptered(iface)->References;
}

static ULONG WINAPI Chaptered_Release(IChapteredRowset *iface)
{
    return --RowsetFromChaptered(iface)->References;
}

static HRESULT WINAPI Chaptered_AddRefChapter(IChapteredRowset *iface, HCHAPTER Chapter, DBREFCOUNT *References)
{
    Trace("+c%lu;", (ULONG)Chapter);
    RowsetFromChaptered(iface)->Chapters++;
    return S_OK;
}

static HRESULT WINAPI Chaptered_ReleaseChapter(IChapteredRowset *iface, HCHAPTER Chapter, DBREFCOUNT *References)
{
    Trace("-c%lu;", (ULONG)Chapter);
    RowsetFromChaptered(iface)->Chapters--;
    return S_OK;
}

static const IChapteredRowsetVtbl ChapteredVtbl =
{
    Chaptered_QueryInterface,
    Chaptered_AddRef,
    Chaptered_Release,
    Chaptered_AddRefChapter,
    Chaptered_ReleaseChapter
};

static void InitRowset(ROWSET *Rowset, BOOL Chaptered)
{
    memset(Rowset, 0, sizeof(*Rowset));
    Rowset->IRowset_iface.lpVtbl = (IRowsetVtbl *)&RowsetVtbl;
    Rowset->IChapteredRowset_iface.lpVtbl = (IChapteredRowsetVtbl *)&ChapteredVtbl;
    Rowset->Chaptered = Chaptered;
    Rowset->References = 1;
}

static SINK *SinkFromInterface(IRowPositionChange *iface)
{
    return CONTAINING_RECORD(iface, SINK, IRowPositionChange_iface);
}

static HRESULT WINAPI Sink_QueryInterface(IRowPositionChange *iface, REFIID Iid, void **Out)
{
    if (!IsEqualIID(Iid, &IID_IUnknown) && !IsEqualIID(Iid, &IID_IRowPositionChange))
    {
        *Out = NULL;
        return E_NOINTERFACE;
    }
    SinkFromInterface(iface)->References++;
    *Out = iface;
    return S_OK;
}

static ULONG WINAPI Sink_AddRef(IRowPositionChange *iface)
{
    return ++SinkFromInterface(iface)->References;
}

static ULONG WINAPI Sink_Release(IRowPositionChange *iface)
{
    return --SinkFromInterface(iface)->References;
}

static HRESULT WINAPI Sink_OnRowPositionChange(IRowPositionChange *iface, DBREASON Reason, DBEVENTPHASE Phase,
                                               BOOL CantDeny)
{
    SINK *Sink = SinkFromInterface(iface);
    DBPOSITIONFLAGS Flags;
    HCHAPTER Chapter;
    HRESULT Status;
    HROW Row;

    Trace("s%u:%lu,%lu,%d;", Sink->Id, Reason, Phase, CantDeny);
    if (Sink->Read && Phase == DBEVENTPHASE_SYNCHAFTER)
    {
        Status = IRowPosition_GetRowPosition(Sink->Read, &Chapter, &Row, &Flags);
        ok(Status == S_OK && Row == 100 && Flags == DBPOSITION_OK, "got 0x%08lx, %lu, %lu\n", Status, (ULONG)Row, Flags);
        Status = IRowPosition_SetRowPosition(Sink->Read, 0, 200, DBPOSITION_OK);
        ok(Status == E_UNEXPECTED, "got 0x%08lx\n", Status);
    }
    return Phase == Sink->Phase ? Sink->Status : S_OK;
}

static const IRowPositionChangeVtbl SinkVtbl =
{
    Sink_QueryInterface,
    Sink_AddRef,
    Sink_Release,
    Sink_OnRowPositionChange
};

static void InitSink(SINK *Sink, UINT Id, DBEVENTPHASE Phase, HRESULT Status)
{
    memset(Sink, 0, sizeof(*Sink));
    Sink->IRowPositionChange_iface.lpVtbl = (IRowPositionChangeVtbl *)&SinkVtbl;
    Sink->References = 1;
    Sink->Id = Id;
    Sink->Phase = Phase;
    Sink->Status = Status;
}

static IRowPosition *CreatePosition(IConnectionPoint **Point)
{
    IConnectionPointContainer *Container;
    IRowPosition *Position = NULL;
    HRESULT Status;

    *Point = NULL;
    Status = CoCreateInstance(&ClsidRowPosition, NULL, CLSCTX_INPROC_SERVER, &IID_IRowPosition, (void **)&Position);
    ok(Status == S_OK, "got 0x%08lx\n", Status);
    if (Status != S_OK)
        return NULL;
    Status = IRowPosition_QueryInterface(Position, &IID_IConnectionPointContainer, (void **)&Container);
    ok(Status == S_OK, "got 0x%08lx\n", Status);
    if (Status == S_OK)
    {
        Status = IConnectionPointContainer_FindConnectionPoint(Container, &IID_IRowPositionChange, Point);
        ok(Status == S_OK, "got 0x%08lx\n", Status);
        IConnectionPointContainer_Release(Container);
    }
    return Position;
}

static void CheckPosition_(int Line, IRowPosition *Position, HCHAPTER Chapter, HROW Row, DBPOSITIONFLAGS Flags)
{
    DBPOSITIONFLAGS GotFlags = 0xdead;
    HCHAPTER GotChapter = 0xdead;
    HROW GotRow = 0xdead;
    HRESULT Status;

    Status = IRowPosition_GetRowPosition(Position, &GotChapter, &GotRow, &GotFlags);
    ok_(__FILE__, Line)(Status == S_OK, "got 0x%08lx\n", Status);
    ok_(__FILE__, Line)(GotChapter == Chapter && GotRow == Row && GotFlags == Flags, "got %lu, %lu, %lu\n",
                        (ULONG)GotChapter, (ULONG)GotRow, GotFlags);
}
#define CheckPosition(Position, Chapter, Row, Flags) CheckPosition_(__LINE__, Position, Chapter, Row, Flags)

static void Test_Position(void)
{
    DBPOSITIONFLAGS Flags;
    IConnectionPoint *Point;
    IRowPosition *Position;
    IUnknown *Object;
    HCHAPTER Chapter;
    HRESULT Status;
    ROWSET Rowset;
    SINK Sink;
    DWORD Cookie;
    HROW Row;

    if (!(Position = CreatePosition(&Point)))
        return;
    InitRowset(&Rowset, FALSE);
    InitSink(&Sink, 1, 0, S_OK);
    Log[0] = 0;

    Status = IConnectionPoint_Advise(Point, (IUnknown *)&Sink.IRowPositionChange_iface, &Cookie);
    ok(Status == S_OK && Cookie == 1, "got 0x%08lx, %lu\n", Status, Cookie);

    Chapter = Row = Flags = 0xdead;
    Status = IRowPosition_GetRowPosition(Position, &Chapter, &Row, &Flags);
    ok(Status == E_UNEXPECTED, "got 0x%08lx\n", Status);
    ok(!Chapter && !Row && Flags == DBPOSITION_NOROW, "got %lu, %lu, %lu\n", (ULONG)Chapter, (ULONG)Row, Flags);
    Status = IRowPosition_GetRowPosition(Position, NULL, &Row, &Flags);
    ok(Status == E_UNEXPECTED, "got 0x%08lx\n", Status);
    Status = IRowPosition_GetRowPosition(Position, &Chapter, NULL, &Flags);
    ok(Status == E_INVALIDARG, "got 0x%08lx\n", Status);
    Status = IRowPosition_ClearRowPosition(Position);
    ok(Status == E_UNEXPECTED, "got 0x%08lx\n", Status);
    Status = IRowPosition_Initialize(Position, NULL);
    ok(Status == E_INVALIDARG, "got 0x%08lx\n", Status);
    Status = IRowPosition_Initialize(Position, (IUnknown *)&Sink.IRowPositionChange_iface);
    ok(Status == E_NOINTERFACE, "got 0x%08lx\n", Status);

    Status = IRowPosition_Initialize(Position, (IUnknown *)&Rowset.IRowset_iface);
    ok(Status == S_OK, "got 0x%08lx\n", Status);
    Status = IRowPosition_Initialize(Position, (IUnknown *)&Rowset.IRowset_iface);
    ok(Status == DB_E_ALREADYINITIALIZED, "got 0x%08lx\n", Status);
    Status = IRowPosition_GetRowset(Position, &IID_IRowset, &Object);
    ok(Status == S_OK && Object == (IUnknown *)&Rowset.IRowset_iface, "got 0x%08lx\n", Status);
    if (Status == S_OK)
        IUnknown_Release(Object);
    CheckPosition(Position, 0, 0, DBPOSITION_NOROW);
    Status = IRowPosition_SetRowPosition(Position, 0, 100, DBPOSITION_OK);
    ok(Status == E_UNEXPECTED, "got 0x%08lx\n", Status);
    CheckLog("");

    Status = IRowPosition_ClearRowPosition(Position);
    ok(Status == S_OK, "got 0x%08lx\n", Status);
    CheckLog("s1:17,0,0;s1:17,1,0;");
    Status = IRowPosition_ClearRowPosition(Position);
    ok(Status == E_UNEXPECTED, "got 0x%08lx\n", Status);
    CheckLog("");

    Sink.Read = Position;
    Status = IRowPosition_SetRowPosition(Position, 0, 100, DBPOSITION_OK);
    ok(Status == S_OK, "got 0x%08lx\n", Status);
    CheckLog("+r100;s1:15,2,1;+r100;s1:15,4,1;");
    Sink.Read = NULL;
    CheckPosition(Position, 0, 100, DBPOSITION_OK);
    CheckLog("+r100;");
    Rowset.Rows -= 2;

    Status = IRowPosition_ClearRowPosition(Position);
    ok(Status == S_OK, "got 0x%08lx\n", Status);
    CheckLog("s1:17,0,0;s1:17,1,0;-r100;");
    CheckPosition(Position, 0, 0, DBPOSITION_NOROW);
    ok(!Rowset.Rows, "got %ld\n", Rowset.Rows);

    Status = IRowPosition_SetRowPosition(Position, 5, 100, DBPOSITION_OK);
    ok(Status == DB_E_BADCHAPTER, "got 0x%08lx\n", Status);
    CheckLog("");
    Status = IRowPosition_SetRowPosition(Position, 0, 100, DBPOSITION_OK);
    ok(Status == E_UNEXPECTED, "got 0x%08lx\n", Status);
    IRowPosition_ClearRowPosition(Position);
    Log[0] = 0;
    Status = IRowPosition_SetRowPosition(Position, 0, 100, 99);
    ok(Status == E_INVALIDARG, "got 0x%08lx\n", Status);
    CheckLog("s1:15,3,1;");
    IRowPosition_ClearRowPosition(Position);
    Log[0] = 0;
    Rowset.AddRowsStatus = E_FAIL;
    Status = IRowPosition_SetRowPosition(Position, 0, 100, DBPOSITION_OK);
    ok(FAILED(Status), "got 0x%08lx\n", Status);
    CheckLog("+r100;s1:15,3,1;");
    CheckPosition(Position, 0, 0, DBPOSITION_NOROW);
    Rowset.AddRowsStatus = S_OK;

    IRowPosition_ClearRowPosition(Position);
    Log[0] = 0;
    Status = IRowPosition_SetRowPosition(Position, 0, DB_NULL_HROW, DBPOSITION_EOF);
    ok(Status == S_OK, "got 0x%08lx\n", Status);
    CheckLog("s1:15,2,1;s1:15,4,1;");
    CheckPosition(Position, 0, 0, DBPOSITION_EOF);
    IRowPosition_ClearRowPosition(Position);
    IRowPosition_SetRowPosition(Position, 0, 100, DBPOSITION_OK);
    Log[0] = 0;

    if (Point)
        IConnectionPoint_Release(Point);
    IRowPosition_Release(Position);
    CheckLog("-r100;");
    ok(!Rowset.Rows && Rowset.References == 1, "got %ld, %ld\n", Rowset.Rows, Rowset.References);
    ok(Sink.References == 1, "got %ld\n", Sink.References);
}

static void Test_Chapters(void)
{
    IConnectionPoint *Point;
    IRowPosition *Position;
    HRESULT Status;
    ROWSET Rowset;
    SINK Sink;
    DWORD Cookie;

    if (!(Position = CreatePosition(&Point)))
        return;
    InitRowset(&Rowset, TRUE);
    InitSink(&Sink, 1, 0, S_OK);
    IConnectionPoint_Advise(Point, (IUnknown *)&Sink.IRowPositionChange_iface, &Cookie);
    IRowPosition_Initialize(Position, (IUnknown *)&Rowset.IRowset_iface);
    IRowPosition_ClearRowPosition(Position);
    Log[0] = 0;

    Status = IRowPosition_SetRowPosition(Position, 10, 100, DBPOSITION_OK);
    ok(Status == S_OK, "got 0x%08lx\n", Status);
    CheckLog("+r100;+c10;s1:16,2,1;s1:16,4,1;");
    CheckPosition(Position, 10, 100, DBPOSITION_OK);
    CheckLog("+r100;+c10;");
    Status = IRowPosition_ClearRowPosition(Position);
    ok(Status == S_OK, "got 0x%08lx\n", Status);
    CheckLog("s1:17,0,0;s1:17,1,0;-r100;");
    CheckPosition(Position, 10, 0, DBPOSITION_NOROW);
    CheckLog("+c10;");
    Status = IRowPosition_SetRowPosition(Position, 10, 101, DBPOSITION_OK);
    ok(Status == S_OK, "got 0x%08lx\n", Status);
    CheckLog("+r101;s1:15,2,1;s1:15,4,1;");
    IRowPosition_ClearRowPosition(Position);
    Log[0] = 0;
    Status = IRowPosition_SetRowPosition(Position, 30, 300, DBPOSITION_OK);
    ok(Status == S_OK, "got 0x%08lx\n", Status);
    CheckLog("+r300;+c30;-c10;s1:16,2,1;s1:16,4,1;");

    IConnectionPoint_Release(Point);
    IRowPosition_Release(Position);
    CheckLog("-r300;-c30;");
    ok(Rowset.Rows == 1 && Rowset.Chapters == 2, "got %ld, %ld\n", Rowset.Rows, Rowset.Chapters);
    ok(Rowset.References == 1, "got %ld\n", Rowset.References);
}

static void Test_Notifications(void)
{
    static const struct { UINT Sink; DBEVENTPHASE Phase; HRESULT Return, Status; const char *First, *Second; } Cases[] =
    {
        { 0, 0, S_FALSE, DB_E_CANCELED, "s1:17,0,0;s1:17,3,1;", NULL },
        { 1, 0, S_FALSE, DB_E_CANCELED, "s1:17,0,0;s2:17,0,0;s1:17,3,1;s2:17,3,1;", NULL },
        { 0, 1, S_FALSE, DB_E_CANCELED, "s1:17,0,0;s2:17,0,0;s1:17,1,0;s1:17,3,1;s2:17,3,1;", NULL },
        { 0, 0, E_FAIL, S_OK, "s1:17,0,0;s2:17,0,0;s1:17,1,0;s2:17,1,0;-r100;",
          "s1:17,0,0;s2:17,0,0;s1:17,1,0;s2:17,1,0;-r100;" },
        { 0, 1, E_NOTIMPL, S_OK, "s1:17,0,0;s2:17,0,0;s1:17,1,0;s2:17,1,0;-r100;",
          "s1:17,0,0;s2:17,0,0;s1:17,1,0;s2:17,1,0;-r100;" },
        { 0, 0, DB_S_UNWANTEDPHASE, S_OK, "s1:17,0,0;s2:17,0,0;s1:17,1,0;s2:17,1,0;-r100;",
          "s2:17,0,0;s1:17,1,0;s2:17,1,0;-r100;" },
        { 0, 0, DB_S_UNWANTEDREASON, S_OK, "s1:17,0,0;s2:17,0,0;s2:17,1,0;-r100;", "s2:17,0,0;s2:17,1,0;-r100;" },
    };
    IConnectionPoint *Point;
    IRowPosition *Position;
    HRESULT Status;
    ROWSET Rowset;
    SINK Sinks[2];
    DWORD Cookie;
    UINT i;

    for (i = 0; i < ARRAYSIZE(Cases); i++)
    {
        winetest_push_context("notification %u", i);
        if (!(Position = CreatePosition(&Point)))
        {
            winetest_pop_context();
            return;
        }
        InitRowset(&Rowset, FALSE);
        InitSink(&Sinks[0], 1, 0, S_OK);
        InitSink(&Sinks[1], 2, 0, S_OK);
        IConnectionPoint_Advise(Point, (IUnknown *)&Sinks[0].IRowPositionChange_iface, &Cookie);
        IConnectionPoint_Advise(Point, (IUnknown *)&Sinks[1].IRowPositionChange_iface, &Cookie);
        IRowPosition_Initialize(Position, (IUnknown *)&Rowset.IRowset_iface);
        IRowPosition_ClearRowPosition(Position);
        IRowPosition_SetRowPosition(Position, 0, 100, DBPOSITION_OK);
        Sinks[Cases[i].Sink].Phase = Cases[i].Phase;
        Sinks[Cases[i].Sink].Status = Cases[i].Return;

        Log[0] = 0;
        Status = IRowPosition_ClearRowPosition(Position);
        ok(Status == Cases[i].Status, "got 0x%08lx\n", Status);
        CheckLog(Cases[i].First);
        if (Cases[i].Second)
        {
            IRowPosition_SetRowPosition(Position, 0, 100, DBPOSITION_OK);
            Log[0] = 0;
            Status = IRowPosition_ClearRowPosition(Position);
            ok(Status == S_OK, "got 0x%08lx\n", Status);
            CheckLog(Cases[i].Second);
        }
        else
        {
            CheckPosition(Position, 0, 100, DBPOSITION_OK);
        }
        IConnectionPoint_Release(Point);
        IRowPosition_Release(Position);
        winetest_pop_context();
    }
}

static void Test_ConnectionPoint(void)
{
    IConnectionPointContainer *Container, *Same;
    IConnectionPoint *Point, *Other;
    IEnumConnectionPoints *Points;
    IEnumConnections *Connections;
    IRowPosition *Position;
    CONNECTDATA Data;
    IUnknown *Object;
    HRESULT Status;
    ROWSET Rowset;
    SINK Sink;
    DWORD Cookie;
    ULONG Count;
    IID Iid;

    if (!(Position = CreatePosition(&Point)))
        return;
    InitRowset(&Rowset, FALSE);
    InitSink(&Sink, 1, 0, S_OK);

    Status = IRowPosition_QueryInterface(Position, &IID_IMarshal, (void **)&Object);
    ok(Status == S_OK, "got 0x%08lx\n", Status);
    if (Status == S_OK)
        IUnknown_Release(Object);

    Status = IConnectionPoint_QueryInterface(Point, &IID_IConnectionPoint, (void **)&Object);
    ok(Status == S_OK && Object == (IUnknown *)Point, "got 0x%08lx\n", Status);
    if (Status == S_OK)
        IUnknown_Release(Object);
    Object = (IUnknown *)1;
    Status = IConnectionPoint_QueryInterface(Point, &IID_IRowPosition, (void **)&Object);
    ok(Status == E_NOINTERFACE && !Object, "got 0x%08lx, %p\n", Status, Object);
    if (Status == S_OK)
        IUnknown_Release(Object);
    Status = IConnectionPoint_GetConnectionInterface(Point, &Iid);
    ok(Status == S_OK && IsEqualIID(&Iid, &IID_IRowPositionChange), "got 0x%08lx\n", Status);

    Status = IRowPosition_QueryInterface(Position, &IID_IConnectionPointContainer, (void **)&Container);
    ok(Status == S_OK, "got 0x%08lx\n", Status);
    Status = IConnectionPoint_GetConnectionPointContainer(Point, &Same);
    ok(Status == S_OK && Same == Container, "got 0x%08lx\n", Status);
    IConnectionPointContainer_Release(Same);
    Other = (IConnectionPoint *)1;
    Status = IConnectionPointContainer_FindConnectionPoint(Container, &IID_IStream, &Other);
    ok(Status == CONNECT_E_NOCONNECTION && !Other, "got 0x%08lx, %p\n", Status, Other);
    Status = IConnectionPointContainer_FindConnectionPoint(Container, &IID_IRowPositionChange, NULL);
    ok(Status == E_POINTER, "got 0x%08lx\n", Status);

    Points = NULL;
    Status = IConnectionPointContainer_EnumConnectionPoints(Container, &Points);
    ok(Status == S_OK, "got 0x%08lx\n", Status);
    if (Status == S_OK)
    {
        Status = IEnumConnectionPoints_Next(Points, 1, &Other, &Count);
        ok(Status == S_OK && Count == 1 && Other == Point, "got 0x%08lx, %lu\n", Status, Count);
        if (Status == S_OK)
            IConnectionPoint_Release(Other);
        Status = IEnumConnectionPoints_Next(Points, 1, &Other, &Count);
        ok(Status == S_FALSE && !Count, "got 0x%08lx, %lu\n", Status, Count);
        IEnumConnectionPoints_Release(Points);
    }
    IConnectionPointContainer_Release(Container);

    Cookie = 0xdead;
    Status = IConnectionPoint_Advise(Point, NULL, &Cookie);
    ok(Status == E_POINTER && !Cookie, "got 0x%08lx, %lu\n", Status, Cookie);
    Cookie = 0xdead;
    Status = IConnectionPoint_Advise(Point, (IUnknown *)&Rowset.IRowset_iface, &Cookie);
    ok(Status == CONNECT_E_CANNOTCONNECT && !Cookie, "got 0x%08lx, %lu\n", Status, Cookie);
    Status = IConnectionPoint_Advise(Point, (IUnknown *)&Sink.IRowPositionChange_iface, &Cookie);
    ok(Status == S_OK && Cookie, "got 0x%08lx, %lu\n", Status, Cookie);

    Connections = NULL;
    Status = IConnectionPoint_EnumConnections(Point, &Connections);
    ok(Status == S_OK, "got 0x%08lx\n", Status);
    if (Status == S_OK)
    {
        Status = IEnumConnections_Next(Connections, 1, &Data, &Count);
        ok(Status == S_OK && Count == 1, "got 0x%08lx, %lu\n", Status, Count);
        if (Status == S_OK)
        {
            ok(Data.dwCookie == Cookie, "got %lu\n", Data.dwCookie);
            ok(Data.pUnk == (IUnknown *)&Sink.IRowPositionChange_iface, "got %p\n", Data.pUnk);
            IUnknown_Release(Data.pUnk);
        }
        IEnumConnections_Release(Connections);
    }

    Status = IConnectionPoint_Unadvise(Point, Cookie);
    ok(Status == S_OK && Sink.References == 1, "got 0x%08lx, %ld\n", Status, Sink.References);
    Status = IConnectionPoint_Unadvise(Point, Cookie);
    ok(Status == CONNECT_E_NOCONNECTION, "got 0x%08lx\n", Status);

    IConnectionPoint_Release(Point);
    Count = IRowPosition_Release(Position);
    ok(!Count, "got %lu\n", Count);
}

START_TEST(RowPosition)
{
    CoInitialize(NULL);
    Test_Position();
    Test_Chapters();
    Test_Notifications();
    Test_ConnectionPoint();
    CoUninitialize();
}
