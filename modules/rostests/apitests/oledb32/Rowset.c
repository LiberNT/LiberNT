/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for the views, searches and events of the OLE DB enumerator rowset
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "Provider.h"
#include <olectl.h>

#define PREFIX L"LiberNT rows "

#ifndef DBCOLUMNFLAGS_ISROWID
#define DBCOLUMNFLAGS_ISROWID 0x100
#endif
#ifndef DB_E_BADORDINAL
#define DB_E_BADORDINAL ((HRESULT)0x80040E55)
#endif
#ifndef DB_S_UNWANTEDPHASE
#define DB_S_UNWANTEDPHASE ((HRESULT)0x00040ECE)
#endif
#ifndef DB_S_UNWANTEDREASON
#define DB_S_UNWANTEDREASON ((HRESULT)0x00040ECF)
#endif
#ifndef FILTER_E_BADCOMPAREOP
#define FILTER_E_BADCOMPAREOP ((HRESULT)0x80040E5F)
#endif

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

static const CLSID ClsidEnumerator = { 0xc8b522d0, 0x5cf3, 0x11ce, { 0xad, 0xe5, 0x00, 0xaa, 0x00, 0x44, 0x77, 0x3d } };
static const GUID SetRowset = { 0xc8b522be, 0x5cf3, 0x11ce, { 0xad, 0xe5, 0x00, 0xaa, 0x00, 0x44, 0x77, 0x3d } };
static const GUID ColumnSet = DBCIDGUID;
static const IID IidParentRowset =
    { 0x0c733aaa, 0x2a1c, 0x11ce, { 0xad, 0xe5, 0x00, 0xaa, 0x00, 0x44, 0x77, 0x3d } };
static const IID IidRowsetRefresh =
    { 0x0c733aa9, 0x2a1c, 0x11ce, { 0xad, 0xe5, 0x00, 0xaa, 0x00, 0x44, 0x77, 0x3d } };
static const IID IidViewSort =
    { 0x0c733a9a, 0x2a1c, 0x11ce, { 0xad, 0xe5, 0x00, 0xaa, 0x00, 0x44, 0x77, 0x3d } };

static const struct
{
    const WCHAR *Clsid;
    const WCHAR *Name;
    const WCHAR *Key;
    const WCHAR *Description;
} Sources[] =
{
    { L"{7C1F3A60-90BE-4D0A-9D41-2E6B15C870F3}", PREFIX L"b", L"OLE DB Provider", PREFIX L"same" },
    { L"{7C1F3A61-90BE-4D0A-9D41-2E6B15C870F3}", PREFIX L"A", L"OLE DB Provider", PREFIX L"same" },
    { L"{7C1F3A62-90BE-4D0A-9D41-2E6B15C870F3}", PREFIX L"D", L"OLE DB Provider", PREFIX L"first" },
    { L"{7C1F3A63-90BE-4D0A-9D41-2E6B15C870F3}", PREFIX L"c", L"OLE DB Enumerator", PREFIX L"SAME" },
};

typedef struct
{
    DBSTATUS Status;
    DBLENGTH Length;
    union
    {
        WCHAR Text[64];
        USHORT Type;
    } u;
} CRITERION;

typedef struct
{
    IRowsetNotify Notify;
    LONG References;
    HRESULT Result;
    DBEVENTPHASE Refused;
} SINK;

static char Log[512];

static BOOL Register(void)
{
    WCHAR Path[256];
    BOOL Done = TRUE;
    ULONG i;

    for (i = 0; i < ARRAYSIZE(Sources); i++)
    {
        const WCHAR *Values[][2] =
            { { NULL, Sources[i].Name }, { Sources[i].Key, Sources[i].Description }, { L"InprocServer32", L"none.dll" } };
        ULONG j;

        for (j = 0; j < ARRAYSIZE(Values); j++)
        {
            _snwprintf(Path, ARRAYSIZE(Path), L"Software\\Classes\\CLSID\\%s%s%s", Sources[i].Clsid,
                       Values[j][0] ? L"\\" : L"", Values[j][0] ? Values[j][0] : L"");
            Done = Done && !RegSetKeyValueW(HKEY_CURRENT_USER, Path, NULL, REG_SZ, Values[j][1],
                                            (DWORD)(wcslen(Values[j][1]) + 1) * sizeof(WCHAR));
        }
    }
    return Done;
}

static void Unregister(void)
{
    WCHAR Path[256];
    ULONG i;

    for (i = 0; i < ARRAYSIZE(Sources); i++)
    {
        _snwprintf(Path, ARRAYSIZE(Path), L"Software\\Classes\\CLSID\\%s", Sources[i].Clsid);
        RegDeleteTreeW(HKEY_CURRENT_USER, Path);
    }
}

static HACCESSOR CreateAccessor(IUnknown *Object, DBORDINAL Ordinal, DBTYPE Type, DBPART Parts)
{
    DBBINDING Binding;
    IAccessor *Accessor;
    HACCESSOR Handle = 0;
    HRESULT Status;

    ZeroMemory(&Binding, sizeof(Binding));
    Binding.iOrdinal = Ordinal;
    Binding.dwPart = Parts;
    Binding.wType = Type;
    Binding.obStatus = FIELD_OFFSET(CRITERION, Status);
    Binding.obLength = FIELD_OFFSET(CRITERION, Length);
    Binding.obValue = FIELD_OFFSET(CRITERION, u);
    Binding.cbMaxLen = sizeof(((CRITERION *)0)->u);
    Status = IUnknown_QueryInterface(Object, &IID_IAccessor, (void **)&Accessor);
    ok(Status == S_OK, "got 0x%08lx\n", Status);
    if (Status != S_OK)
        return 0;
    Status = IAccessor_CreateAccessor(Accessor, DBACCESSOR_ROWDATA, 1, &Binding, sizeof(CRITERION), &Handle, NULL);
    ok(Status == S_OK, "got 0x%08lx\n", Status);
    IAccessor_Release(Accessor);
    return Handle;
}

static void ReleaseAccessor(IRowset *Rowset, HACCESSOR Handle)
{
    IAccessor *Accessor;

    if (Handle && SUCCEEDED(IRowset_QueryInterface(Rowset, &IID_IAccessor, (void **)&Accessor)))
    {
        IAccessor_ReleaseAccessor(Accessor, Handle, NULL);
        IAccessor_Release(Accessor);
    }
}

static void SetText(CRITERION *Criterion, const WCHAR *Text)
{
    Criterion->Status = DBSTATUS_S_OK;
    Criterion->Length = wcslen(Text) * sizeof(WCHAR);
    wcscpy(Criterion->u.Text, Text);
}

static void GetNames(IRowset *Rowset, HACCESSOR Name, DBCOUNTITEM Count, HROW *Rows, char *Names)
{
    CRITERION Data = { 0 };
    HRESULT Status;
    ULONG i;

    for (i = 0; i < Count; i++)
    {
        Status = IRowset_GetData(Rowset, Rows[i], Name, &Data);
        ok(Status == S_OK, "got 0x%08lx\n", Status);
        *Names++ = Data.Length == (ARRAYSIZE(PREFIX)) * sizeof(WCHAR) ? (char)Data.u.Text[ARRAYSIZE(PREFIX) - 1] : '?';
    }
    *Names = ANSI_NULL;
    if (Count)
        IRowset_ReleaseRows(Rowset, Count, Rows, NULL, NULL, NULL);
}

static void CheckRows(IRowset *Rowset, HACCESSOR Name, HCHAPTER Chapter, DBROWOFFSET Offset, DBROWCOUNT Wanted,
                      HRESULT Expected, const char *Names, int Line)
{
    DBCOUNTITEM Count = 0;
    HROW *Rows = NULL;
    HRESULT Status;
    char Found[16];

    Status = IRowset_GetNextRows(Rowset, Chapter, Offset, Wanted, &Count, &Rows);
    ok_(__FILE__, Line)(Status == Expected, "got 0x%08lx\n", Status);
    ok_(__FILE__, Line)(Count == strlen(Names), "got %lu rows\n", (ULONG)Count);
    if (Count >= ARRAYSIZE(Found))
    {
        IRowset_ReleaseRows(Rowset, Count, Rows, NULL, NULL, NULL);
        CoTaskMemFree(Rows);
        return;
    }
    GetNames(Rowset, Name, Count, Rows, Found);
    ok_(__FILE__, Line)(!strcmp(Found, Names), "got %s, expected %s\n", Found, Names);
    CoTaskMemFree(Rows);
}

#define CHECK_ROWS(Chapter, Offset, Wanted, Expected, Names) \
    CheckRows(Rowset, Name, Chapter, Offset, Wanted, Expected, Names, __LINE__)

static IUnknown *CreateView(IRowset *Rowset)
{
    IRowsetView *Views;
    IUnknown *View = NULL;
    HRESULT Status;
    HCHAPTER Source;

    Status = IRowset_QueryInterface(Rowset, &IID_IRowsetView, (void **)&Views);
    ok(Status == S_OK, "got 0x%08lx\n", Status);
    if (Status != S_OK)
        return NULL;
    Status = IRowsetView_CreateView(Views, (IUnknown *)Rowset, &IID_IUnknown, &View);
    ok(Status == DB_E_NOAGGREGATION, "got 0x%08lx\n", Status);
    Status = IRowsetView_GetView(Views, DB_NULL_HCHAPTER, &IID_IUnknown, &Source, &View);
    ok(Status == E_NOTIMPL, "got 0x%08lx\n", Status);
    View = NULL;
    Status = IRowsetView_CreateView(Views, NULL, &IID_IUnknown, &View);
    ok(Status == S_OK && View, "got 0x%08lx, %p\n", Status, View);
    IRowsetView_Release(Views);
    return View;
}

static HRESULT Sort(IUnknown *View, DBORDINAL Count, const DBORDINAL *Columns, const DBSORT *Orders)
{
    struct IViewSort *Order;
    HRESULT Status;

    Status = IUnknown_QueryInterface(View, &IidViewSort, (void **)&Order);
    ok(Status == S_OK, "got 0x%08lx\n", Status);
    if (Status != S_OK)
        return Status;
    Status = Order->lpVtbl->SetSortOrder((void *)Order, Count, Columns, Orders);
    Order->lpVtbl->Release((void *)Order);
    return Status;
}

static HCHAPTER OpenChapter(IUnknown *View, HCHAPTER Source, HRESULT Expected)
{
    HCHAPTER Chapter = 0;
    IViewChapter *Chapters;
    HRESULT Status;

    Status = IUnknown_QueryInterface(View, &IID_IViewChapter, (void **)&Chapters);
    ok(Status == S_OK, "got 0x%08lx\n", Status);
    if (Status != S_OK)
        return 0;
    Status = IViewChapter_OpenViewChapter(Chapters, Source, &Chapter);
    ok(Status == Expected, "got 0x%08lx\n", Status);
    IViewChapter_Release(Chapters);
    return SUCCEEDED(Status) ? Chapter : 0;
}

static void Test_Filter(IRowset *Rowset, IUnknown *View, HACCESSOR Name)
{
    HACCESSOR FilterName, FilterType;
    DBCOMPAREOP Operators[2];
    IViewFilter *Filter;
    CRITERION Criteria[2];
    HCHAPTER Chapter;
    HRESULT Status;

    Status = IUnknown_QueryInterface(View, &IID_IViewFilter, (void **)&Filter);
    ok(Status == S_OK, "got 0x%08lx\n", Status);
    if (Status != S_OK)
        return;
    FilterName = CreateAccessor((IUnknown *)Rowset, 1, DBTYPE_WSTR, DBPART_VALUE | DBPART_STATUS | DBPART_LENGTH);
    FilterType = CreateAccessor((IUnknown *)Rowset, 4, DBTYPE_UI2, DBPART_VALUE);
    SetText(&Criteria[0], PREFIX L"a");
    SetText(&Criteria[1], PREFIX L"d");
    Operators[0] = Operators[1] = DBCOMPAREOPS_EQ;
    Status = IViewFilter_SetFilter(Filter, FilterName, 2, Operators, Criteria);
    ok(Status == S_OK, "got 0x%08lx\n", Status);
    Chapter = OpenChapter(View, DB_NULL_HCHAPTER, S_OK);
    CHECK_ROWS(Chapter, 0, 9, DB_S_ENDOFROWSET, "AD");
    Status = IViewFilter_SetFilter(Filter, FilterName, 0, Operators, Criteria);
    ok(Status == S_OK, "got 0x%08lx\n", Status);
    Chapter = OpenChapter(View, DB_NULL_HCHAPTER, S_OK);
    CHECK_ROWS(Chapter, 0, 9, DB_S_ENDOFROWSET, "AD");

    Operators[0] = DBCOMPAREOPS_BEGINSWITH | DBCOMPAREOPS_CASESENSITIVE;
    Status = IViewFilter_SetFilter(Filter, FilterName, 1, Operators, Criteria);
    ok(Status == DB_E_BADCOMPAREOP, "got 0x%08lx\n", Status);
    Operators[0] = 99;
    Status = IViewFilter_SetFilter(Filter, FilterName, 1, Operators, Criteria);
    ok(Status == DB_E_BADCOMPAREOP, "got 0x%08lx\n", Status);
    Criteria[0].u.Type = DBSOURCETYPE_ENUMERATOR;
    Operators[0] = DBCOMPAREOPS_CONTAINS;
    Status = IViewFilter_SetFilter(Filter, FilterType, 1, Operators, Criteria);
    ok(Status == FILTER_E_BADCOMPAREOP, "got 0x%08lx\n", Status);
    Status = IViewFilter_GetFilter(Filter, FilterName, NULL, NULL, NULL);
    ok(Status == E_NOTIMPL, "got 0x%08lx\n", Status);
    Status = IViewFilter_GetFilterBindings(Filter, NULL, NULL);
    ok(Status == E_NOTIMPL, "got 0x%08lx\n", Status);

    SetText(&Criteria[0], PREFIX);
    Operators[0] = DBCOMPAREOPS_BEGINSWITH;
    Status = IViewFilter_SetFilter(Filter, FilterName, 1, Operators, Criteria);
    ok(Status == S_OK, "got 0x%08lx\n", Status);
    ReleaseAccessor(Rowset, FilterType);
    ReleaseAccessor(Rowset, FilterName);
    IViewFilter_Release(Filter);
}

static void Test_Sort(IRowset *Rowset, IUnknown *View, HACCESSOR Name)
{
    static const DBORDINAL Columns[] = { 3, 1 }, None = 0, Unknown = 7;
    static const DBSORT Ascending[] = { DBSORT_ASCENDING, DBSORT_ASCENDING };
    static const DBSORT Mixed[] = { DBSORT_ASCENDING, DBSORT_DESCENDING };
    struct IViewSort *Order;
    DBORDINAL Count = 0, *Sorted = NULL;
    DBSORT *Orders = NULL;
    HCHAPTER Chapter;
    HRESULT Status;

    Status = Sort(View, 1, &None, Ascending);
    ok(Status == E_FAIL, "got 0x%08lx\n", Status);
    Status = Sort(View, 1, &Unknown, Ascending);
    ok(Status == E_FAIL, "got 0x%08lx\n", Status);
    Status = Sort(View, 1, NULL, NULL);
    ok(Status == E_INVALIDARG, "got 0x%08lx\n", Status);
    Status = Sort(View, 2, Columns, Mixed);
    ok(Status == S_OK, "got 0x%08lx\n", Status);
    Chapter = OpenChapter(View, DB_NULL_HCHAPTER, S_OK);
    CHECK_ROWS(Chapter, 0, 9, DB_S_ENDOFROWSET, "DcbA");

    Status = IUnknown_QueryInterface(View, &IidViewSort, (void **)&Order);
    ok(Status == S_OK, "got 0x%08lx\n", Status);
    if (Status == S_OK)
    {
        Status = Order->lpVtbl->GetSortOrder((void *)Order, &Count, &Sorted, &Orders);
        ok(Status == S_OK && Count == 2 && Sorted && Orders, "got 0x%08lx, %lu\n", Status, (ULONG)Count);
        if (Status == S_OK && Count == 2)
        {
            ok(Sorted[0] == 3 && Sorted[1] == 1, "got %lu, %lu\n", (ULONG)Sorted[0], (ULONG)Sorted[1]);
            ok(Orders[0] == DBSORT_ASCENDING && Orders[1] == DBSORT_DESCENDING, "got %lu, %lu\n", Orders[0], Orders[1]);
        }
        CoTaskMemFree(Sorted);
        CoTaskMemFree(Orders);
        Order->lpVtbl->Release((void *)Order);
    }
    Status = Sort(View, 1, &Columns[1], Ascending);
    ok(Status == S_OK, "got 0x%08lx\n", Status);
    CHECK_ROWS(Chapter, 0, 9, DB_S_ENDOFROWSET, "");
    IRowset_RestartPosition(Rowset, Chapter);
    CHECK_ROWS(Chapter, 0, 9, DB_S_ENDOFROWSET, "DcbA");
}

static void Test_Chapter(IRowset *Rowset, HACCESSOR Name, HCHAPTER Chapter)
{
    IChapteredRowset *Chapters;
    DBCOUNTITEM Position = 0, Total = 0;
    IRowsetScroll *Scroll;
    DBREFCOUNT References;
    HRESULT Status;
    BYTE First = DBBMK_FIRST;

    CHECK_ROWS(Chapter, 0, 2, S_OK, "Ab");
    CHECK_ROWS(Chapter, 0, 1, S_OK, "c");
    CHECK_ROWS(Chapter, 0, -2, S_OK, "cb");
    CHECK_ROWS(Chapter, 1, 1, S_OK, "c");
    Status = IRowset_RestartPosition(Rowset, Chapter);
    ok(Status == S_OK, "got 0x%08lx\n", Status);
    CHECK_ROWS(Chapter, 0, -1, S_OK, "D");
    CHECK_ROWS(Chapter, 0, 9, DB_S_ENDOFROWSET, "D");

    Status = IRowset_QueryInterface(Rowset, &IID_IRowsetScroll, (void **)&Scroll);
    ok(Status == S_OK, "got 0x%08lx\n", Status);
    if (Status == S_OK)
    {
        Status = IRowsetScroll_GetApproximatePosition(Scroll, Chapter, 1, &First, &Position, &Total);
        ok(Status == S_OK && Position == 1 && Total == 4, "got 0x%08lx, %lu, %lu\n", Status, (ULONG)Position, (ULONG)Total);
        IRowsetScroll_Release(Scroll);
    }

    Status = IRowset_QueryInterface(Rowset, &IID_IChapteredRowset, (void **)&Chapters);
    ok(Status == S_OK, "got 0x%08lx\n", Status);
    if (Status != S_OK)
        return;
    Status = IChapteredRowset_AddRefChapter(Chapters, Chapter, &References);
    ok(Status == S_OK && References == 2, "got 0x%08lx, %lu\n", Status, (ULONG)References);
    Status = IChapteredRowset_ReleaseChapter(Chapters, Chapter, &References);
    ok(Status == S_OK && References == 1, "got 0x%08lx, %lu\n", Status, (ULONG)References);
    IRowset_RestartPosition(Rowset, Chapter);
    CHECK_ROWS(Chapter, 0, 1, S_OK, "A");
    IChapteredRowset_Release(Chapters);
}

static void CheckFind(IRowset *Rowset, HACCESSOR Name, HCHAPTER Chapter, HACCESSOR Accessor, const WCHAR *Text,
                      DBCOMPAREOP Operator, DBROWCOUNT Wanted, HRESULT Expected, const char *Names, int Line)
{
    DBCOUNTITEM Count = 99;
    IRowsetFind *Find;
    CRITERION Value = { 0 };
    HROW *Rows = NULL;
    HRESULT Status;
    char Found[16];

    Status = IRowset_QueryInterface(Rowset, &IID_IRowsetFind, (void **)&Find);
    ok_(__FILE__, Line)(Status == S_OK, "got 0x%08lx\n", Status);
    if (Status != S_OK)
        return;
    if (Text)
        SetText(&Value, Text);
    else
        Value.Status = DBSTATUS_S_ISNULL;
    Status = IRowsetFind_FindNextRow(Find, Chapter, Accessor, &Value, Operator, 0, NULL, 0, Wanted, &Count, &Rows);
    ok_(__FILE__, Line)(Status == Expected, "got 0x%08lx\n", Status);
    ok_(__FILE__, Line)(Count == strlen(Names), "got %lu rows\n", (ULONG)Count);
    if (SUCCEEDED(Status) && Count < ARRAYSIZE(Found))
    {
        GetNames(Rowset, Name, Count, Rows, Found);
        ok_(__FILE__, Line)(!strcmp(Found, Names), "got %s, expected %s\n", Found, Names);
    }
    CoTaskMemFree(Rows);
    IRowsetFind_Release(Find);
}

#define CHECK_FIND(Text, Operator, Wanted, Expected, Names) \
    CheckFind(Rowset, Name, Chapter, Accessor, Text, Operator, Wanted, Expected, Names, __LINE__)

static void Test_Find(IRowset *Rowset, HACCESSOR Name, HCHAPTER Chapter)
{
    static const BYTE First = DBBMK_FIRST;
    HACCESSOR Accessor, Type;
    IRowsetFind *Find;
    DBCOUNTITEM Count;
    CRITERION Value;
    HROW *Rows = NULL;
    HRESULT Status;
    char Found[16];

    Accessor = CreateAccessor((IUnknown *)Rowset, 1, DBTYPE_WSTR, DBPART_VALUE | DBPART_STATUS | DBPART_LENGTH);
    IRowset_RestartPosition(Rowset, Chapter);
    CHECK_FIND(PREFIX L"B", DBCOMPAREOPS_EQ, 2, S_OK, "bc");
    CHECK_ROWS(Chapter, 0, 1, S_OK, "D");
    IRowset_RestartPosition(Rowset, Chapter);
    CHECK_FIND(PREFIX L"b", DBCOMPAREOPS_GT, 1, S_OK, "c");
    CHECK_FIND(PREFIX L"d", DBCOMPAREOPS_GE, 2, DB_S_ENDOFROWSET, "D");
    IRowset_RestartPosition(Rowset, Chapter);
    CHECK_FIND(L"rows C", DBCOMPAREOPS_CONTAINS, 1, S_OK, "c");
    IRowset_RestartPosition(Rowset, Chapter);
    CHECK_FIND(PREFIX L"a", DBCOMPAREOPS_NOTBEGINSWITH, 1, S_OK, "b");
    IRowset_RestartPosition(Rowset, Chapter);
    CHECK_FIND(PREFIX L"a", DBCOMPAREOPS_NE, 1, S_OK, "b");
    CHECK_FIND(L"", DBCOMPAREOPS_IGNORE, 1, S_OK, "c");
    IRowset_RestartPosition(Rowset, Chapter);
    CHECK_FIND(PREFIX L"c", DBCOMPAREOPS_LT, -1, S_OK, "b");
    CHECK_FIND(PREFIX L"z", DBCOMPAREOPS_EQ, 1, DB_S_ENDOFROWSET, "");
    CHECK_ROWS(Chapter, 0, 1, DB_S_ENDOFROWSET, "");
    IRowset_RestartPosition(Rowset, Chapter);
    CHECK_FIND(NULL, DBCOMPAREOPS_EQ, 1, DB_S_ENDOFROWSET, "");
    IRowset_RestartPosition(Rowset, Chapter);
    CHECK_FIND(NULL, DBCOMPAREOPS_NE, 1, S_OK, "A");
    CHECK_FIND(NULL, DBCOMPAREOPS_LT, 1, DB_E_BADCOMPAREOP, "");
    CHECK_FIND(PREFIX, DBCOMPAREOPS_EQ | DBCOMPAREOPS_CASESENSITIVE, 1, DB_E_BADCOMPAREOP, "");
    CHECK_FIND(PREFIX, DBCOMPAREOPS_NOTCONTAINS + 1, 1, DB_E_BADCOMPAREOP, "");

    Status = IRowset_QueryInterface(Rowset, &IID_IRowsetFind, (void **)&Find);
    ok(Status == S_OK, "got 0x%08lx\n", Status);
    if (Status == S_OK)
    {
        Type = CreateAccessor((IUnknown *)Rowset, 4, DBTYPE_UI2, DBPART_VALUE);
        Value.u.Type = DBSOURCETYPE_ENUMERATOR;
        Count = 0;
        Status = IRowsetFind_FindNextRow(Find, Chapter, Type, &Value, DBCOMPAREOPS_EQ, 1, &First, 0, 1, &Count, &Rows);
        ok(Status == S_OK && Count == 1, "got 0x%08lx, %lu\n", Status, (ULONG)Count);
        if (Status == S_OK && Count == 1)
        {
            GetNames(Rowset, Name, 1, Rows, Found);
            ok(!strcmp(Found, "c"), "got %s\n", Found);
        }
        CoTaskMemFree(Rows);
        Rows = NULL;
        Status = IRowsetFind_FindNextRow(Find, Chapter, Type, &Value, DBCOMPAREOPS_CONTAINS, 0, NULL, 0, 1, &Count, &Rows);
        ok(Status == DB_E_BADCOMPAREOP, "got 0x%08lx\n", Status);
        Status = IRowsetFind_FindNextRow(Find, Chapter, Type, &Value, DBCOMPAREOPS_EQ, 1, NULL, 0, 1, &Count, &Rows);
        ok(Status == E_INVALIDARG, "got 0x%08lx\n", Status);
        Status = IRowsetFind_FindNextRow(Find, Chapter, 0, &Value, DBCOMPAREOPS_EQ, 0, NULL, 0, 1, &Count, &Rows);
        ok(Status == E_INVALIDARG, "got 0x%08lx\n", Status);
        IRowsetFind_Release(Find);
        ReleaseAccessor(Rowset, Type);
    }
    ReleaseAccessor(Rowset, Accessor);
}

static HRESULT WINAPI Sink_QueryInterface(IRowsetNotify *iface, REFIID Iid, void **Out)
{
    BOOL Known = IsEqualIID(Iid, &IID_IUnknown) || IsEqualIID(Iid, &IID_IRowsetNotify);

    *Out = Known ? iface : NULL;
    if (!Known)
        return E_NOINTERFACE;
    IRowsetNotify_AddRef(iface);
    return S_OK;
}

static ULONG WINAPI Sink_AddRef(IRowsetNotify *iface)
{
    return InterlockedIncrement(&CONTAINING_RECORD(iface, SINK, Notify)->References);
}

static ULONG WINAPI Sink_Release(IRowsetNotify *iface)
{
    return InterlockedDecrement(&CONTAINING_RECORD(iface, SINK, Notify)->References);
}

static HRESULT Record(IRowsetNotify *iface, char Kind, DBREASON Reason, DBEVENTPHASE Phase, DBCOUNTITEM Count)
{
    SINK *Sink = CONTAINING_RECORD(iface, SINK, Notify);

    sprintf(Log + strlen(Log), "%c%lu.%lu", Kind, Reason, Phase);
    if (Count)
        sprintf(Log + strlen(Log), "x%lu", (ULONG)Count);
    strcat(Log, " ");
    return Phase == Sink->Refused ? Sink->Result : S_OK;
}

static HRESULT WINAPI Sink_OnFieldChange(IRowsetNotify *iface, IRowset *Rowset, HROW Row, DBORDINAL Count,
                                         DBORDINAL Columns[], DBREASON Reason, DBEVENTPHASE Phase, BOOL CannotDeny)
{
    return Record(iface, 'F', Reason, Phase, Count);
}

static HRESULT WINAPI Sink_OnRowChange(IRowsetNotify *iface, IRowset *Rowset, DBCOUNTITEM Count, const HROW Rows[],
                                       DBREASON Reason, DBEVENTPHASE Phase, BOOL CannotDeny)
{
    return Record(iface, 'R', Reason, Phase, Count);
}

static HRESULT WINAPI Sink_OnRowsetChange(IRowsetNotify *iface, IRowset *Rowset, DBREASON Reason, DBEVENTPHASE Phase,
                                          BOOL CannotDeny)
{
    return Record(iface, 'S', Reason, Phase, 0);
}

static const IRowsetNotifyVtbl SinkVtbl =
{
    Sink_QueryInterface,
    Sink_AddRef,
    Sink_Release,
    Sink_OnFieldChange,
    Sink_OnRowChange,
    Sink_OnRowsetChange
};

static void CheckLog(const char *Expected, int Line)
{
    ok_(__FILE__, Line)(!strcmp(Log, Expected), "got %s, expected %s\n", Log, Expected);
    *Log = ANSI_NULL;
}

#define CHECK_LOG(Expected) CheckLog(Expected, __LINE__)

static void Test_Events(IRowset *Rowset, HACCESSOR Name, HCHAPTER Chapter, SINK *Sink)
{
    IConnectionPointContainer *Container;
    IConnectionPoint *Point = NULL;
    HACCESSOR Accessor;
    DWORD Cookie = 0;
    HRESULT Status;

    Status = IRowset_QueryInterface(Rowset, &IID_IConnectionPointContainer, (void **)&Container);
    ok(Status == S_OK, "got 0x%08lx\n", Status);
    if (Status != S_OK)
        return;
    Status = IConnectionPointContainer_FindConnectionPoint(Container, &IID_IStream, &Point);
    ok(Status == CONNECT_E_NOCONNECTION, "got 0x%08lx\n", Status);
    Status = IConnectionPointContainer_FindConnectionPoint(Container, &IID_IDBAsynchNotify, &Point);
    ok(Status == S_OK, "got 0x%08lx\n", Status);
    if (Status == S_OK)
        IConnectionPoint_Release(Point);
    Point = NULL;
    Status = IConnectionPointContainer_FindConnectionPoint(Container, &IID_IRowsetNotify, &Point);
    ok(Status == S_OK, "got 0x%08lx\n", Status);
    IConnectionPointContainer_Release(Container);
    if (Status != S_OK)
        return;
    Status = IConnectionPoint_Advise(Point, NULL, &Cookie);
    ok(Status == E_POINTER, "got 0x%08lx\n", Status);
    Status = IConnectionPoint_Advise(Point, (IUnknown *)Rowset, &Cookie);
    ok(Status == CONNECT_E_CANNOTCONNECT, "got 0x%08lx\n", Status);
    Status = IConnectionPoint_Advise(Point, (IUnknown *)&Sink->Notify, &Cookie);
    ok(Status == S_OK && Cookie, "got 0x%08lx, %lu\n", Status, Cookie);
    Status = IConnectionPoint_Unadvise(Point, Cookie + 1);
    ok(Status == CONNECT_E_NOCONNECTION, "got 0x%08lx\n", Status);

    IRowset_RestartPosition(Rowset, Chapter);
    CHECK_LOG("S0.0 S0.1 S0.2 S0.4 ");
    CHECK_ROWS(Chapter, 0, 2, S_OK, "Ab");
    CHECK_LOG("S0.0 S0.1 S0.2 S0.4 R4.4x2 ");
    CHECK_ROWS(Chapter, 5, 1, DB_E_BADSTARTPOSITION, "");
    *Log = ANSI_NULL;
    IRowset_RestartPosition(Rowset, Chapter);
    *Log = ANSI_NULL;
    Accessor = CreateAccessor((IUnknown *)Rowset, 1, DBTYPE_WSTR, DBPART_VALUE | DBPART_STATUS | DBPART_LENGTH);
    CHECK_FIND(PREFIX L"c", DBCOMPAREOPS_EQ, 1, S_OK, "c");
    CHECK_LOG("");
    ReleaseAccessor(Rowset, Accessor);
    Sink->Result = S_FALSE;
    Sink->Refused = DBEVENTPHASE_OKTODO;
    Status = IRowset_RestartPosition(Rowset, Chapter);
    ok(Status == DB_E_CANCELED, "got 0x%08lx\n", Status);
    CHECK_LOG("S0.0 S0.3 ");
    Sink->Result = DB_S_UNWANTEDPHASE;
    IRowset_RestartPosition(Rowset, Chapter);
    CHECK_LOG("S0.0 S0.1 S0.2 S0.4 ");
    IRowset_RestartPosition(Rowset, Chapter);
    CHECK_LOG("S0.1 S0.2 S0.4 ");
    Sink->Result = DB_S_UNWANTEDREASON;
    Sink->Refused = DBEVENTPHASE_DIDEVENT;
    IRowset_RestartPosition(Rowset, Chapter);
    CHECK_LOG("S0.1 S0.2 S0.4 ");
    IRowset_RestartPosition(Rowset, Chapter);
    CHECK_LOG("");

    Status = IConnectionPoint_Unadvise(Point, Cookie);
    ok(Status == S_OK, "got 0x%08lx\n", Status);
    Status = IConnectionPoint_Unadvise(Point, Cookie);
    ok(Status == CONNECT_E_NOCONNECTION, "got 0x%08lx\n", Status);
    IRowset_RestartPosition(Rowset, Chapter);
    CHECK_LOG("");
    ok(!Sink->References, "got %ld references\n", Sink->References);
    Sink->Result = S_OK;
    IConnectionPoint_Advise(Point, (IUnknown *)&Sink->Notify, &Cookie);
    IConnectionPoint_Release(Point);
}

static void CheckDescription(IRowset *Description, const DBCOLUMNINFO *Expected, DBORDINAL Total)
{
    static const DBPROPID Ids[] = { 4, 5, 9, 37 };
    DBORDINAL Ordinals[ARRAYSIZE(Ids)];
    HACCESSOR Handles[ARRAYSIZE(Ids)];
    DBCOUNTITEM Count = 0;
    IColumnsInfo *Columns;
    HROW *Rows = NULL;
    HRESULT Status;
    ULONG i, j;

    Status = IRowset_QueryInterface(Description, &IID_IColumnsInfo, (void **)&Columns);
    ok(Status == S_OK, "got 0x%08lx\n", Status);
    if (Status != S_OK)
        return;
    for (i = 0; i < ARRAYSIZE(Ids); i++)
    {
        DBID Id;

        ZeroMemory(&Id, sizeof(Id));
        Id.uGuid.guid = ColumnSet;
        Id.eKind = DBKIND_GUID_PROPID;
        Id.uName.ulPropid = Ids[i];
        Status = IColumnsInfo_MapColumnIDs(Columns, 1, &Id, &Ordinals[i]);
        ok(Status == S_OK, "%lu: got 0x%08lx\n", i, Status);
        Handles[i] = Status == S_OK ? CreateAccessor((IUnknown *)Description, Ordinals[i], DBTYPE_I4, DBPART_VALUE) : 0;
    }
    IColumnsInfo_Release(Columns);
    Status = IRowset_GetNextRows(Description, DB_NULL_HCHAPTER, 0, 100, &Count, &Rows);
    ok(Status == DB_S_ENDOFROWSET && Count == Total, "got 0x%08lx, %lu\n", Status, (ULONG)Count);
    for (i = 0; i < Count && i < Total; i++)
    {
        const LONG Values[] =
            { (LONG)Expected[i].iOrdinal, Expected[i].wType, (LONG)Expected[i].dwFlags | (i ? 0 : DBCOLUMNFLAGS_ISROWID),
              (LONG)Expected[i].ulColumnSize };

        for (j = 0; j < ARRAYSIZE(Values); j++)
        {
            LONG Buffer[8] = { 0 };
            CRITERION *Data = (CRITERION *)Buffer;

            Status = Handles[j] ? IRowset_GetData(Description, Rows[i], Handles[j], Data) : E_FAIL;
            ok(Status == S_OK && *(LONG *)&Data->u == Values[j], "%lu.%lu: got 0x%08lx, %ld, expected %ld\n", i, j, Status,
               *(LONG *)&Data->u, Values[j]);
        }
    }
    if (Count)
        IRowset_ReleaseRows(Description, Count, Rows, NULL, NULL, NULL);
    CoTaskMemFree(Rows);
}

static void Test_ColumnsRowset(IRowset *Rowset)
{
    IRowset *Description = NULL;
    DBCOLUMNINFO *Info = NULL, *Described = NULL;
    IColumnsRowset *Columns;
    DBORDINAL Count = 0, Total = 0;
    IColumnsInfo *Source;
    OLECHAR *Names = NULL;
    DBID *Options = NULL;
    IUnknown *Object;
    HRESULT Status;

    Status = IRowset_QueryInterface(Rowset, &IID_IColumnsRowset, (void **)&Columns);
    ok(Status == S_OK, "got 0x%08lx\n", Status);
    if (Status != S_OK)
        return;
    Status = IColumnsRowset_GetAvailableColumns(Columns, &Count, &Options);
    ok(Status == S_OK && Count == 8 && Options, "got 0x%08lx, %lu\n", Status, (ULONG)Count);
    Status = IColumnsRowset_GetColumnsRowset(Columns, NULL, 1, NULL, &IID_IRowset, 0, NULL, &Object);
    ok(Status == E_INVALIDARG, "got 0x%08lx\n", Status);
    Status = IColumnsRowset_GetColumnsRowset(Columns, (IUnknown *)Rowset, 0, NULL, &IID_IRowset, 0, NULL, &Object);
    ok(Status == DB_E_NOAGGREGATION, "got 0x%08lx\n", Status);
    Status = IColumnsRowset_GetColumnsRowset(Columns, NULL, 0, NULL, &IID_IStream, 0, NULL, &Object);
    ok(Status == E_NOINTERFACE, "got 0x%08lx\n", Status);

    IRowset_QueryInterface(Rowset, &IID_IColumnsInfo, (void **)&Source);
    Status = IColumnsInfo_GetColumnInfo(Source, &Total, &Info, &Names);
    ok(Status == S_OK && Total == 7, "got 0x%08lx, %lu\n", Status, (ULONG)Total);
    IColumnsInfo_Release(Source);

    Status = IColumnsRowset_GetColumnsRowset(Columns, NULL, 0, NULL, &IID_IRowset, 0, NULL, (IUnknown **)&Description);
    ok(Status == S_OK && Description, "got 0x%08lx, %p\n", Status, Description);
    if (Description)
    {
        CheckDescription(Description, Info, Total);
        IRowset_Release(Description);
    }
    CoTaskMemFree(Info);
    CoTaskMemFree(Names);

    Description = NULL;
    if (Options)
    {
        Status = IColumnsRowset_GetColumnsRowset(Columns, NULL, 2, Options, &IID_IRowset, 0, NULL, (IUnknown **)&Description);
        ok(Status == S_OK && Description, "got 0x%08lx, %p\n", Status, Description);
    }
    if (Description)
    {
        Names = NULL;
        IRowset_QueryInterface(Description, &IID_IColumnsInfo, (void **)&Source);
        Status = IColumnsInfo_GetColumnInfo(Source, &Count, &Described, &Names);
        ok(Status == S_OK && Count == 14, "got 0x%08lx, %lu\n", Status, (ULONG)Count);
        CoTaskMemFree(Described);
        CoTaskMemFree(Names);
        IColumnsInfo_Release(Source);
        IRowset_Release(Description);
    }
    CoTaskMemFree(Options);
    IColumnsRowset_Release(Columns);
}

static void Test_ChildAndRefresh(IRowset *Rowset)
{
    struct IParentRowset *Parent;
    struct IRowsetRefresh *Refresh;
    IUnknown *Child;
    HRESULT Status;

    Status = IRowset_QueryInterface(Rowset, &IidParentRowset, (void **)&Parent);
    ok(Status == S_OK, "got 0x%08lx\n", Status);
    if (Status == S_OK)
    {
        Child = (IUnknown *)1;
        Status = Parent->lpVtbl->GetChildRowset((void *)Parent, NULL, 1, &IID_IUnknown, &Child);
        ok(Status == DB_E_BADORDINAL && !Child, "got 0x%08lx, %p\n", Status, Child);
        Status = Parent->lpVtbl->GetChildRowset((void *)Parent, NULL, 1, &IID_IUnknown, NULL);
        ok(Status == E_INVALIDARG, "got 0x%08lx\n", Status);
        Parent->lpVtbl->Release((void *)Parent);
    }
    Status = IRowset_QueryInterface(Rowset, &IidRowsetRefresh, (void **)&Refresh);
    ok(Status == S_OK, "got 0x%08lx\n", Status);
    if (Status == S_OK)
    {
        DBCOUNTITEM Count = 0;
        HROW *Rows = NULL;
        DBROWSTATUS *States = NULL;

        Status = Refresh->lpVtbl->RefreshVisibleData((void *)Refresh, DB_NULL_HCHAPTER, 0, NULL, FALSE, &Count, &Rows, &States);
        ok(Status == E_FAIL, "got 0x%08lx\n", Status);
        Refresh->lpVtbl->Release((void *)Refresh);
    }
}

static void Test_Properties(ISourcesRowset *SourcesRowset)
{
    static const struct
    {
        DBPROPID Id;
        VARTYPE Type;
        LONG Value;
        DBPROPOPTIONS Options;
        HRESULT Status;
        DBPROPSTATUS Property;
    } Tests[] =
    {
        { DBPROP_BOOKMARKS, VT_BOOL, VARIANT_TRUE, DBPROPOPTIONS_REQUIRED, S_OK, DBPROPSTATUS_OK },
        { DBPROP_BOOKMARKS, VT_BOOL, VARIANT_FALSE, DBPROPOPTIONS_REQUIRED, DB_E_ERRORSOCCURRED, DBPROPSTATUS_NOTSETTABLE },
        { DBPROP_IRowsetFind, VT_BOOL, VARIANT_TRUE, DBPROPOPTIONS_REQUIRED, S_OK, DBPROPSTATUS_OK },
        { DBPROP_IRowsetFind, VT_I4, 1, DBPROPOPTIONS_REQUIRED, DB_E_ERRORSOCCURRED, DBPROPSTATUS_BADVALUE },
        { 0x9999, VT_BOOL, VARIANT_TRUE, DBPROPOPTIONS_REQUIRED, DB_E_ERRORSOCCURRED, DBPROPSTATUS_NOTSUPPORTED },
        { 0x9999, VT_BOOL, VARIANT_TRUE, DBPROPOPTIONS_OPTIONAL, DB_S_ERRORSOCCURRED, DBPROPSTATUS_NOTSUPPORTED },
    };
    IUnknown *Rowset;
    DBPROPSET Set;
    DBPROP Property;
    HRESULT Status;
    ULONG i;

    for (i = 0; i < ARRAYSIZE(Tests); i++)
    {
        ZeroMemory(&Property, sizeof(Property));
        Property.dwPropertyID = Tests[i].Id;
        Property.dwOptions = Tests[i].Options;
        Property.dwStatus = 99;
        V_VT(&Property.vValue) = Tests[i].Type;
        if (Tests[i].Type == VT_BOOL)
            V_BOOL(&Property.vValue) = (VARIANT_BOOL)Tests[i].Value;
        else
            V_I4(&Property.vValue) = Tests[i].Value;
        Set.guidPropertySet = SetRowset;
        Set.cProperties = 1;
        Set.rgProperties = &Property;
        Rowset = NULL;
        Status = ISourcesRowset_GetSourcesRowset(SourcesRowset, NULL, &IID_IUnknown, 1, &Set, &Rowset);
        ok(Status == Tests[i].Status, "%lu: got 0x%08lx\n", i, Status);
        ok(Property.dwStatus == Tests[i].Property, "%lu: got status %lu\n", i, Property.dwStatus);
        ok(!Rowset == FAILED(Tests[i].Status), "%lu: got %p\n", i, Rowset);
        if (Rowset)
            IUnknown_Release(Rowset);
    }
}

static void Test_TwoSinks(ISourcesRowset *SourcesRowset)
{
    SINK Sinks[2] = { { { &SinkVtbl }, 0, S_FALSE, 99 }, { { &SinkVtbl }, 0, S_FALSE, DBEVENTPHASE_OKTODO } };
    IConnectionPointContainer *Container;
    IEnumConnectionPoints *Points = NULL;
    IEnumConnections *Connections = NULL;
    IConnectionPoint *Point = NULL, *Listed[4];
    CONNECTDATA Data[4];
    IRowset *Rowset = NULL;
    ULONG Count = 0, i;
    DWORD Cookie;
    HROW *Rows = NULL;
    DBCOUNTITEM Obtained;
    HRESULT Status;

    Status = ISourcesRowset_GetSourcesRowset(SourcesRowset, NULL, &IID_IRowset, 0, NULL, (IUnknown **)&Rowset);
    ok(Status == S_OK, "got 0x%08lx\n", Status);
    if (Status != S_OK)
        return;
    IRowset_QueryInterface(Rowset, &IID_IConnectionPointContainer, (void **)&Container);
    Status = IConnectionPointContainer_EnumConnectionPoints(Container, &Points);
    ok(Status == S_OK, "got 0x%08lx\n", Status);
    if (Status == S_OK)
    {
        Status = IEnumConnectionPoints_Next(Points, ARRAYSIZE(Listed), Listed, &Count);
        ok(Status == S_FALSE && Count == 2, "got 0x%08lx, %lu\n", Status, Count);
        for (i = 0; i < Count; i++)
            IConnectionPoint_Release(Listed[i]);
        IEnumConnectionPoints_Release(Points);
    }
    Status = IConnectionPointContainer_FindConnectionPoint(Container, &IID_IRowsetNotify, &Point);
    ok(Status == S_OK, "got 0x%08lx\n", Status);
    IConnectionPointContainer_Release(Container);
    for (i = 0; i < ARRAYSIZE(Sinks); i++)
        IConnectionPoint_Advise(Point, (IUnknown *)&Sinks[i].Notify, &Cookie);
    Status = IConnectionPoint_EnumConnections(Point, &Connections);
    ok(Status == S_OK, "got 0x%08lx\n", Status);
    if (Status == S_OK)
    {
        Status = IEnumConnections_Next(Connections, ARRAYSIZE(Data), Data, &Count);
        ok(Status == S_FALSE && Count == 2, "got 0x%08lx, %lu\n", Status, Count);
        for (i = 0; i < Count; i++)
            IUnknown_Release(Data[i].pUnk);
        IEnumConnections_Release(Connections);
    }
    IConnectionPoint_Release(Point);

    *Log = ANSI_NULL;
    Status = IRowset_RestartPosition(Rowset, DB_NULL_HCHAPTER);
    ok(Status == DB_E_CANCELED, "got 0x%08lx\n", Status);
    CHECK_LOG("S0.0 S0.0 S0.3 S0.3 ");
    Sinks[1].Refused = 99;
    Sinks[0].Refused = DBEVENTPHASE_OKTODO;
    Status = IRowset_RestartPosition(Rowset, DB_NULL_HCHAPTER);
    ok(Status == DB_E_CANCELED, "got 0x%08lx\n", Status);
    CHECK_LOG("S0.0 S0.3 ");
    Sinks[0].Refused = DBEVENTPHASE_ABOUTTODO;
    Status = IRowset_RestartPosition(Rowset, DB_NULL_HCHAPTER);
    ok(Status == DB_E_CANCELED, "got 0x%08lx\n", Status);
    CHECK_LOG("S0.0 S0.0 S0.1 S0.3 S0.3 ");

    Sinks[0].Refused = 99;
    Status = IRowset_GetNextRows(Rowset, DB_NULL_HCHAPTER, 0, 1, &Obtained, &Rows);
    ok(Status == S_OK && Obtained == 1, "got 0x%08lx, %lu\n", Status, (ULONG)Obtained);
    CHECK_LOG("S0.0 S0.0 S0.1 S0.1 S0.2 S0.2 S0.4 S0.4 R4.4x1 R4.4x1 ");
    CoTaskMemFree(Rows);
    ok(!IRowset_Release(Rowset), "the rowset is still referenced\n");
    CHECK_LOG("S1.4 S1.4 ");
    for (i = 0; i < ARRAYSIZE(Sinks); i++)
        ok(!Sinks[i].References, "%lu: got %ld references\n", i, Sinks[i].References);
}

static void Test_MaximumRows(ISourcesRowset *SourcesRowset)
{
    IRowset *Rowset = NULL;
    DBCOUNTITEM Count = 0;
    HROW *Rows = NULL;
    DBPROPSET Set;
    DBPROP Property;
    HRESULT Status;

    ZeroMemory(&Property, sizeof(Property));
    Property.dwPropertyID = DBPROP_MAXROWS;
    V_VT(&Property.vValue) = VT_I4;
    V_I4(&Property.vValue) = 1;
    Set.guidPropertySet = SetRowset;
    Set.cProperties = 1;
    Set.rgProperties = &Property;
    Status = ISourcesRowset_GetSourcesRowset(SourcesRowset, NULL, &IID_IRowset, 1, &Set, (IUnknown **)&Rowset);
    ok(Status == S_OK && Property.dwStatus == DBPROPSTATUS_OK, "got 0x%08lx, %lu\n", Status, Property.dwStatus);
    if (Status != S_OK)
        return;
    Status = IRowset_GetNextRows(Rowset, DB_NULL_HCHAPTER, 0, 3, &Count, &Rows);
    ok(Status == S_OK && Count == 3, "got 0x%08lx, %lu\n", Status, (ULONG)Count);
    CoTaskMemFree(Rows);
    IRowset_Release(Rowset);
}

static void Test_Rowset(IRowset *Rowset)
{
    static const DBORDINAL Column = 1;
    static const DBSORT Order = DBSORT_ASCENDING;
    IChapteredRowset *Chapters;
    SINK Sink = { { &SinkVtbl }, 0, S_OK, 99 };
    IUnknown *View;
    HCHAPTER Chapter = 0, Other;
    HACCESSOR Name;
    HRESULT Status;

    Name = CreateAccessor((IUnknown *)Rowset, 1, DBTYPE_WSTR, DBPART_VALUE | DBPART_LENGTH);
    Test_ColumnsRowset(Rowset);
    Test_ChildAndRefresh(Rowset);
    View = CreateView(Rowset);
    if (View)
    {
        Test_Filter(Rowset, View, Name);
        Test_Sort(Rowset, View, Name);
        Status = Sort(View, 1, &Column, &Order);
        ok(Status == S_OK, "got 0x%08lx\n", Status);
        Chapter = OpenChapter(View, DB_NULL_HCHAPTER, S_OK);
        IUnknown_Release(View);
    }
    if (Chapter)
    {
        Test_Chapter(Rowset, Name, Chapter);
        Test_Find(Rowset, Name, Chapter);
        Test_Events(Rowset, Name, Chapter, &Sink);

        View = CreateView(Rowset);
        if (View)
        {
            static const DBSORT Descending = DBSORT_DESCENDING;

            Sort(View, 1, &Column, &Descending);
            Other = OpenChapter(View, Chapter, S_OK);
            CHECK_ROWS(Other, 0, 9, DB_S_ENDOFROWSET, "DcbA");
            IUnknown_Release(View);
        }
        Status = IRowset_QueryInterface(Rowset, &IID_IChapteredRowset, (void **)&Chapters);
        ok(Status == S_OK, "got 0x%08lx\n", Status);
        if (Status == S_OK)
        {
            DBREFCOUNT References = 99;

            Status = IChapteredRowset_ReleaseChapter(Chapters, Chapter, &References);
            ok(Status == S_OK && !References, "got 0x%08lx, %lu\n", Status, (ULONG)References);
            IChapteredRowset_Release(Chapters);
        }
    }
    ReleaseAccessor(Rowset, Name);
    *Log = ANSI_NULL;
    ok(!IRowset_Release(Rowset), "the rowset is still referenced\n");
    if (Chapter)
        CHECK_LOG("S1.4 ");
    ok(!Sink.References, "got %ld references\n", Sink.References);
}

START_TEST(Rowset)
{
    ISourcesRowset *SourcesRowset = NULL;
    IRowset *Rowset = NULL;
    HRESULT Status;

    CoInitialize(NULL);
    if (Register())
    {
        Status = CoCreateInstance(&ClsidEnumerator, NULL, CLSCTX_INPROC_SERVER, &IID_ISourcesRowset,
                                  (void **)&SourcesRowset);
        ok(Status == S_OK, "got 0x%08lx\n", Status);
        if (Status == S_OK)
        {
            Test_Properties(SourcesRowset);
            Test_TwoSinks(SourcesRowset);
            Test_MaximumRows(SourcesRowset);
            Status = ISourcesRowset_GetSourcesRowset(SourcesRowset, NULL, &IID_IRowset, 0, NULL, (IUnknown **)&Rowset);
            ok(Status == S_OK, "got 0x%08lx\n", Status);
            if (Rowset)
                Test_Rowset(Rowset);
            ISourcesRowset_Release(SourcesRowset);
        }
    }
    else
    {
        skip("The test sources cannot be registered\n");
    }
    Unregister();
    CoUninitialize();
}
