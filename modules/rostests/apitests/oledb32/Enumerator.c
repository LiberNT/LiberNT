/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for the OLE DB root enumerator
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "Provider.h"

static const CLSID ClsidEnumerator = {0xc8b522d0, 0x5cf3, 0x11ce, {0xad, 0xe5, 0x00, 0xaa, 0x00, 0x44, 0x77, 0x3d}};
static const GUID PropSetRowset = {0xc8b522be, 0x5cf3, 0x11ce, {0xad, 0xe5, 0x00, 0xaa, 0x00, 0x44, 0x77, 0x3d}};

typedef struct
{
    DBSTATUS Status[8];
    DBLENGTH Length[8];
    WCHAR Text[4][256];
    USHORT Type;
    VARIANT_BOOL IsParent;
    WCHAR Short[4];
    char Ansi[256];
} ROW_DATA;

static void SetBinding(DBBINDING *Binding, DBORDINAL Ordinal, ULONG Index, DBTYPE Type, DBBYTEOFFSET Offset,
                       DBLENGTH Size)
{
    ZeroMemory(Binding, sizeof(*Binding));
    Binding->iOrdinal = Ordinal;
    Binding->dwPart = DBPART_VALUE | DBPART_LENGTH | DBPART_STATUS;
    Binding->wType = Type;
    Binding->obStatus = FIELD_OFFSET(ROW_DATA, Status) + Index * sizeof(DBSTATUS);
    Binding->obLength = FIELD_OFFSET(ROW_DATA, Length) + Index * sizeof(DBLENGTH);
    Binding->obValue = Offset;
    Binding->cbMaxLen = Size;
}

static void Test_Columns(IRowset *Rowset)
{
    static const struct
    {
        const WCHAR *Name;
        DBTYPE Type;
        DBCOLUMNFLAGS Flags;
        DBLENGTH Size;
    } Expected[] =
    {
        { L"SOURCES_NAME", DBTYPE_WSTR, DBCOLUMNFLAGS_MAYBENULL, 255 },
        { L"SOURCES_PARSENAME", DBTYPE_WSTR, DBCOLUMNFLAGS_MAYBENULL, 255 },
        { L"SOURCES_DESCRIPTION", DBTYPE_WSTR, DBCOLUMNFLAGS_MAYBENULL, 255 },
        { L"SOURCES_TYPE", DBTYPE_UI2, DBCOLUMNFLAGS_MAYBENULL | DBCOLUMNFLAGS_ISFIXEDLENGTH, 2 },
        { L"SOURCES_ISPARENT", DBTYPE_BOOL, DBCOLUMNFLAGS_MAYBENULL | DBCOLUMNFLAGS_ISFIXEDLENGTH, 2 },
        { L"SOURCES_CLSID", DBTYPE_WSTR, DBCOLUMNFLAGS_MAYBENULL, 255 },
    };
    IColumnsInfo *Columns;
    DBCOLUMNINFO *Info = NULL, *Column;
    WCHAR *Strings = NULL;
    DBORDINAL Count = 0, Ordinal, i, First;
    HRESULT Status;
    DBID Id;

    Status = IRowset_QueryInterface(Rowset, &IID_IColumnsInfo, (void **)&Columns);
    ok(Status == S_OK, "got 0x%08lx\n", Status);
    if (Status != S_OK)
        return;
    Status = IColumnsInfo_GetColumnInfo(Columns, NULL, NULL, NULL);
    ok(Status == E_INVALIDARG, "got 0x%08lx\n", Status);
    Status = IColumnsInfo_GetColumnInfo(Columns, &Count, &Info, &Strings);
    ok(Status == S_OK, "got 0x%08lx\n", Status);
    First = Count && !Info[0].iOrdinal;
    ok(Count == First + ARRAYSIZE(Expected), "got %lu columns\n", (ULONG)Count);
    for (i = 0; i < ARRAYSIZE(Expected) && First + i < Count; i++)
    {
        Column = &Info[First + i];
        ok(Column->iOrdinal == i + 1, "%lu: got ordinal %lu\n", (ULONG)i, (ULONG)Column->iOrdinal);
        ok(Column->pwszName && !wcscmp(Column->pwszName, Expected[i].Name), "%lu: got %ls\n",
           (ULONG)i, Column->pwszName);
        ok(Column->wType == Expected[i].Type, "%lu: got type %u\n", (ULONG)i, Column->wType);
        ok((Column->dwFlags & ~DBCOLUMNFLAGS_WRITE) == Expected[i].Flags, "%lu: got flags 0x%lx\n",
           (ULONG)i, Column->dwFlags);
        ok(Column->ulColumnSize == Expected[i].Size, "%lu: got size %lu\n", (ULONG)i, (ULONG)Column->ulColumnSize);
        ok(Column->columnid.eKind == DBKIND_NAME, "%lu: got kind %lu\n", (ULONG)i, Column->columnid.eKind);
    }
    CoTaskMemFree(Info);
    CoTaskMemFree(Strings);

    Id.eKind = DBKIND_NAME;
    Id.uName.pwszName = L"SOURCES_TYPE";
    Ordinal = 0;
    Status = IColumnsInfo_MapColumnIDs(Columns, 1, &Id, &Ordinal);
    ok(Status == S_OK && Ordinal == 4, "got 0x%08lx, %lu\n", Status, (ULONG)Ordinal);
    IColumnsInfo_Release(Columns);
}

static void Test_AccessorErrors(IAccessor *Accessor)
{
    DBBINDSTATUS BindStatus;
    DBACCESSORFLAGS Flags = 0;
    HACCESSOR Handle;
    DBBINDING Binding, *Bindings = NULL;
    DBCOUNTITEM Count = 0;
    DBREFCOUNT References;
    HRESULT Status;

    SetBinding(&Binding, 1, 0, DBTYPE_WSTR, FIELD_OFFSET(ROW_DATA, Text), 100);
    Status = IAccessor_CreateAccessor(Accessor, DBACCESSOR_ROWDATA, 1, &Binding, 0, NULL, &BindStatus);
    ok(Status == E_INVALIDARG, "got 0x%08lx\n", Status);
    Status = IAccessor_CreateAccessor(Accessor, DBACCESSOR_ROWDATA, 1, NULL, 0, &Handle, NULL);
    ok(Status == E_INVALIDARG, "got 0x%08lx\n", Status);
    Status = IAccessor_CreateAccessor(Accessor, 0, 1, &Binding, 0, &Handle, &BindStatus);
    ok(Status == DB_E_BADACCESSORFLAGS, "got 0x%08lx\n", Status);
    Status = IAccessor_CreateAccessor(Accessor, DBACCESSOR_PARAMETERDATA, 1, &Binding, 0, &Handle, &BindStatus);
    ok(Status == DB_E_BADACCESSORFLAGS, "got 0x%08lx\n", Status);
    Status = IAccessor_CreateAccessor(Accessor, DBACCESSOR_ROWDATA | DBACCESSOR_PASSBYREF, 1, &Binding, 0,
                                      &Handle, &BindStatus);
    ok(Status == DB_E_BYREFACCESSORNOTSUPPORTED, "got 0x%08lx\n", Status);
    Binding.iOrdinal = 40;
    Status = IAccessor_CreateAccessor(Accessor, DBACCESSOR_ROWDATA, 1, &Binding, 0, &Handle, &BindStatus);
    ok(Status == DB_E_ERRORSOCCURRED && BindStatus == DBBINDSTATUS_BADORDINAL, "got 0x%08lx, %lu\n", Status, BindStatus);
    Binding.iOrdinal = 1;
    Binding.dwPart = 0;
    Status = IAccessor_CreateAccessor(Accessor, DBACCESSOR_ROWDATA, 1, &Binding, 0, &Handle, &BindStatus);
    ok(Status == DB_E_ERRORSOCCURRED && BindStatus == DBBINDSTATUS_BADBINDINFO, "got 0x%08lx, %lu\n", Status, BindStatus);

    Binding.dwPart = DBPART_VALUE;
    Status = IAccessor_CreateAccessor(Accessor, DBACCESSOR_ROWDATA, 1, &Binding, 0, &Handle, &BindStatus);
    ok(Status == S_OK && BindStatus == DBBINDSTATUS_OK, "got 0x%08lx, %lu\n", Status, BindStatus);
    Status = IAccessor_GetBindings(Accessor, Handle, &Flags, &Count, &Bindings);
    ok(Status == S_OK, "got 0x%08lx\n", Status);
    ok(Flags == DBACCESSOR_ROWDATA && Count == 1, "got 0x%lx, %lu\n", Flags, (ULONG)Count);
    ok(Bindings && Bindings[0].iOrdinal == 1 && Bindings[0].wType == DBTYPE_WSTR, "wrong bindings\n");
    CoTaskMemFree(Bindings);
    Status = IAccessor_AddRefAccessor(Accessor, Handle, &References);
    ok(Status == S_OK && References == 2, "got 0x%08lx, %lu\n", Status, (ULONG)References);
    Status = IAccessor_ReleaseAccessor(Accessor, Handle, &References);
    ok(Status == S_OK && References == 1, "got 0x%08lx, %lu\n", Status, (ULONG)References);
    Status = IAccessor_ReleaseAccessor(Accessor, Handle, &References);
    ok(Status == S_OK && References == 0, "got 0x%08lx, %lu\n", Status, (ULONG)References);
    Status = IAccessor_ReleaseAccessor(Accessor, DB_NULL_HACCESSOR, NULL);
    ok(Status == DB_E_BADACCESSORHANDLE, "got 0x%08lx\n", Status);
}

static HRESULT FetchOne(IRowset *Rowset, DBROWOFFSET Offset, DBROWCOUNT Count, HROW *Row)
{
    DBCOUNTITEM Obtained = 9;
    HROW *Rows = NULL;
    HRESULT Status;

    *Row = 0;
    Status = IRowset_GetNextRows(Rowset, DB_NULL_HCHAPTER, Offset, Count, &Obtained, &Rows);
    ok(Obtained == (Status == S_OK), "got %lu rows, 0x%08lx\n", (ULONG)Obtained, Status);
    ok(!Rows == !Obtained, "got %p\n", Rows);
    if (Obtained && Rows)
        *Row = Rows[0];
    CoTaskMemFree(Rows);
    return Status;
}

static void ReadParseName(IRowset *Rowset, HACCESSOR Handle, HROW Row, WCHAR *Text)
{
    ROW_DATA Data;
    HRESULT Status;

    Text[0] = UNICODE_NULL;
    Status = IRowset_GetData(Rowset, Row, Handle, &Data);
    ok(Status == S_OK, "got 0x%08lx\n", Status);
    if (Status == S_OK)
        wcscpy(Text, Data.Text[1]);
    Status = IRowset_ReleaseRows(Rowset, 1, &Row, NULL, NULL, NULL);
    ok(Status == S_OK, "got 0x%08lx\n", Status);
}

static void Test_Positions(IRowset *Rowset, HACCESSOR Handle, ULONG Total)
{
    WCHAR First[256], Second[256], Last[256], Text[256];
    DBROWSTATUS RowStatus;
    DBREFCOUNT References;
    DBCOUNTITEM Obtained;
    HROW Row, *Rows;
    ROW_DATA Data;
    HRESULT Status;

    Status = IRowset_RestartPosition(Rowset, DB_NULL_HCHAPTER);
    ok(Status == S_OK, "got 0x%08lx\n", Status);
    Status = FetchOne(Rowset, 0, 1, &Row);
    ok(Status == S_OK, "got 0x%08lx\n", Status);

    Status = IRowset_GetData(Rowset, Row, DB_NULL_HACCESSOR, &Data);
    ok(Status == DB_E_BADACCESSORHANDLE, "got 0x%08lx\n", Status);
    Status = IRowset_GetData(Rowset, DB_NULL_HROW, Handle, &Data);
    ok(Status == DB_E_BADROWHANDLE, "got 0x%08lx\n", Status);
    Status = IRowset_AddRefRows(Rowset, 1, &Row, &References, &RowStatus);
    ok(Status == S_OK && RowStatus == DBROWSTATUS_S_OK, "got 0x%08lx, %lu\n", Status, RowStatus);
    Status = IRowset_ReleaseRows(Rowset, 1, &Row, NULL, &References, &RowStatus);
    ok(Status == S_OK && RowStatus == DBROWSTATUS_S_OK, "got 0x%08lx, %lu\n", Status, RowStatus);
    ok(References == 1, "got %lu\n", (ULONG)References);

    ReadParseName(Rowset, Handle, Row, First);
    FetchOne(Rowset, 0, 1, &Row);
    ReadParseName(Rowset, Handle, Row, Second);
    ok(wcscmp(First, Second), "the same row came twice\n");
    Status = FetchOne(Rowset, -1, 1, &Row);
    ok(Status == S_OK, "got 0x%08lx\n", Status);
    ReadParseName(Rowset, Handle, Row, Text);
    ok(!wcscmp(Text, Second), "got %ls, expected %ls\n", Text, Second);
    Status = FetchOne(Rowset, 0, -1, &Row);
    ok(Status == S_OK, "got 0x%08lx\n", Status);
    ReadParseName(Rowset, Handle, Row, Text);
    ok(!wcscmp(Text, Second), "got %ls, expected %ls\n", Text, Second);

    IRowset_RestartPosition(Rowset, DB_NULL_HCHAPTER);
    Status = FetchOne(Rowset, 1, 1, &Row);
    ok(Status == S_OK, "got 0x%08lx\n", Status);
    ReadParseName(Rowset, Handle, Row, Text);
    ok(!wcscmp(Text, Second), "got %ls, expected %ls\n", Text, Second);
    Status = FetchOne(Rowset, (DBROWOFFSET)Total * 2, 1, &Row);
    ok(Status == DB_E_BADSTARTPOSITION, "got 0x%08lx\n", Status);

    IRowset_RestartPosition(Rowset, DB_NULL_HCHAPTER);
    Status = FetchOne(Rowset, Total - 1, 1, &Row);
    ok(Status == S_OK, "got 0x%08lx\n", Status);
    ReadParseName(Rowset, Handle, Row, Last);
    Status = FetchOne(Rowset, 0, 1, &Row);
    ok(Status == DB_S_ENDOFROWSET, "got 0x%08lx\n", Status);
    IRowset_RestartPosition(Rowset, DB_NULL_HCHAPTER);
    Status = FetchOne(Rowset, -1, 1, &Row);
    ok(Status == S_OK, "got 0x%08lx\n", Status);
    if (Status == S_OK)
    {
        ReadParseName(Rowset, Handle, Row, Text);
        ok(!wcscmp(Text, Last), "got %ls, expected %ls\n", Text, Last);
    }

    IRowset_RestartPosition(Rowset, DB_NULL_HCHAPTER);
    Rows = NULL;
    Obtained = 0;
    Status = IRowset_GetNextRows(Rowset, DB_NULL_HCHAPTER, 0, Total + 10, &Obtained, &Rows);
    ok(Status == DB_S_ENDOFROWSET && Obtained == Total, "got 0x%08lx, %lu\n", Status, (ULONG)Obtained);
    if (Rows)
    {
        Status = IRowset_ReleaseRows(Rowset, Obtained, Rows, NULL, NULL, NULL);
        ok(Status == S_OK, "got 0x%08lx\n", Status);
        CoTaskMemFree(Rows);
    }
    Status = IRowset_GetNextRows(Rowset, DB_NULL_HCHAPTER, 0, 0, &Obtained, &Rows);
    ok(Status == S_OK && !Obtained, "got 0x%08lx, %lu\n", Status, (ULONG)Obtained);
    Status = IRowset_GetNextRows(Rowset, DB_NULL_HCHAPTER, 0, 1, NULL, &Rows);
    ok(Status == E_INVALIDARG, "got 0x%08lx\n", Status);
}

static void Test_Rows(IRowset *Rowset)
{
    DBBINDSTATUS BindStatus[8];
    BOOL Found = FALSE;
    DBBINDING Bindings[8];
    IAccessor *Accessor;
    HACCESSOR Handle = 0;
    ULONG Total = 0, i;
    ROW_DATA Data;
    HRESULT Status;
    CLSID Clsid;
    HROW Row;

    Status = IRowset_QueryInterface(Rowset, &IID_IAccessor, (void **)&Accessor);
    ok(Status == S_OK, "got 0x%08lx\n", Status);
    if (Status != S_OK)
        return;
    Test_AccessorErrors(Accessor);

    SetBinding(&Bindings[0], 1, 0, DBTYPE_WSTR, FIELD_OFFSET(ROW_DATA, Text[0]), sizeof(Data.Text[0]));
    SetBinding(&Bindings[1], 2, 1, DBTYPE_WSTR, FIELD_OFFSET(ROW_DATA, Text[1]), sizeof(Data.Text[1]));
    SetBinding(&Bindings[2], 3, 2, DBTYPE_WSTR, FIELD_OFFSET(ROW_DATA, Text[2]), sizeof(Data.Text[2]));
    SetBinding(&Bindings[3], 4, 3, DBTYPE_UI2, FIELD_OFFSET(ROW_DATA, Type), 0);
    SetBinding(&Bindings[4], 5, 4, DBTYPE_BOOL, FIELD_OFFSET(ROW_DATA, IsParent), 0);
    SetBinding(&Bindings[5], 6, 5, DBTYPE_WSTR, FIELD_OFFSET(ROW_DATA, Text[3]), sizeof(Data.Text[3]));
    SetBinding(&Bindings[6], 1, 6, DBTYPE_WSTR, FIELD_OFFSET(ROW_DATA, Short), sizeof(Data.Short));
    SetBinding(&Bindings[7], 3, 7, DBTYPE_STR, FIELD_OFFSET(ROW_DATA, Ansi), sizeof(Data.Ansi));
    Status = IAccessor_CreateAccessor(Accessor, DBACCESSOR_ROWDATA, 8, Bindings, sizeof(Data), &Handle, BindStatus);
    ok(Status == S_OK, "got 0x%08lx\n", Status);

    while (Status == S_OK && FetchOne(Rowset, 0, 1, &Row) == S_OK)
    {
        Total++;
        ZeroMemory(&Data, sizeof(Data));
        Status = IRowset_GetData(Rowset, Row, Handle, &Data);
        ok(Status == S_OK, "got 0x%08lx\n", Status);
        for (i = 0; i < 6; i++)
            ok(Data.Status[i] == DBSTATUS_S_OK, "%lu: got status %lu\n", i, Data.Status[i]);
        ok(CLSIDFromString(Data.Text[1], &Clsid) == S_OK, "%ls is not a class\n", Data.Text[1]);
        ok(!wcscmp(Data.Text[1], Data.Text[3]), "got %ls and %ls\n", Data.Text[1], Data.Text[3]);
        ok(Data.Type == DBSOURCETYPE_DATASOURCE || Data.Type == DBSOURCETYPE_ENUMERATOR, "got type %u\n", Data.Type);
        if (IsEqualCLSID(&Clsid, &CLSID_TestProvider))
        {
            ok(!Found, "the test provider is listed twice\n");
            Found = TRUE;
            ok(!wcscmp(Data.Text[0], PROVIDER_CLASS), "got %ls\n", Data.Text[0]);
            ok(!wcscmp(Data.Text[2], PROVIDER_NAME), "got %ls\n", Data.Text[2]);
            ok(!strcmp(Data.Ansi, "LiberNT OLE DB test provider"), "got %s\n", Data.Ansi);
            ok(Data.Type == DBSOURCETYPE_DATASOURCE, "got type %u\n", Data.Type);
            ok(Data.IsParent == VARIANT_FALSE, "got %x\n", Data.IsParent);
            ok(Data.Length[0] == wcslen(PROVIDER_CLASS) * sizeof(WCHAR), "got length %lu\n", (ULONG)Data.Length[0]);
            ok(Data.Length[3] == sizeof(USHORT), "got length %lu\n", (ULONG)Data.Length[3]);
            ok(Data.Status[6] == DBSTATUS_S_TRUNCATED, "got status %lu\n", Data.Status[6]);
            ok(Data.Length[6] == Data.Length[0], "got length %lu\n", (ULONG)Data.Length[6]);
            ok(!wcscmp(Data.Short, L"Lib"), "got %.4ls\n", Data.Short);
        }
        IRowset_ReleaseRows(Rowset, 1, &Row, NULL, NULL, NULL);
    }
    ok(Found, "the test provider is not listed among %lu sources\n", Total);

    if (Total >= 2)
        Test_Positions(Rowset, Handle, Total);
    else
        skip("Not enough sources for the position tests\n");
    IAccessor_ReleaseAccessor(Accessor, Handle, NULL);
    IAccessor_Release(Accessor);
}

static void Test_RowsetInformation(IRowset *Rowset)
{
    DBPROPID Ids[] = { DBPROP_IRowset, DBPROP_CANHOLDROWS };
    DBPROPSET *Sets = NULL;
    IConvertType *Convert;
    IRowsetInfo *Info;
    DBPROPIDSET Request;
    IUnknown *Unknown;
    HRESULT Status;
    ULONG Count = 0, i;

    Status = IRowset_QueryInterface(Rowset, &IID_IConvertType, (void **)&Convert);
    ok(Status == S_OK, "got 0x%08lx\n", Status);
    if (Status == S_OK)
    {
        Status = IConvertType_CanConvert(Convert, DBTYPE_WSTR, DBTYPE_STR, DBCONVERTFLAGS_COLUMN);
        ok(Status == S_OK, "got 0x%08lx\n", Status);
        Status = IConvertType_CanConvert(Convert, DBTYPE_WSTR, DBTYPE_IUNKNOWN, DBCONVERTFLAGS_COLUMN);
        ok(Status == S_FALSE, "got 0x%08lx\n", Status);
        Status = IConvertType_CanConvert(Convert, DBTYPE_WSTR, DBTYPE_STR, DBCONVERTFLAGS_PARAMETER);
        ok(Status == DB_E_BADCONVERTFLAG, "got 0x%08lx\n", Status);
        IConvertType_Release(Convert);
    }

    Status = IRowset_QueryInterface(Rowset, &IID_IRowsetInfo, (void **)&Info);
    ok(Status == S_OK, "got 0x%08lx\n", Status);
    if (Status != S_OK)
        return;
    Request.guidPropertySet = PropSetRowset;
    Request.cPropertyIDs = ARRAYSIZE(Ids);
    Request.rgPropertyIDs = Ids;
    Status = IRowsetInfo_GetProperties(Info, 1, &Request, &Count, &Sets);
    ok(Status == S_OK && Count == 1, "got 0x%08lx, %lu\n", Status, Count);
    if (Status == S_OK)
    {
        ok(Sets[0].cProperties == ARRAYSIZE(Ids), "got %lu\n", Sets[0].cProperties);
        for (i = 0; i < Sets[0].cProperties; i++)
        {
            VARIANT *Value = &Sets[0].rgProperties[i].vValue;

            ok(V_VT(Value) == VT_BOOL && V_BOOL(Value) == VARIANT_TRUE, "%lu: got %u, %x\n", i, V_VT(Value), V_BOOL(Value));
        }
        CoTaskMemFree(Sets[0].rgProperties);
        CoTaskMemFree(Sets);
    }
    Unknown = (IUnknown *)1;
    Status = IRowsetInfo_GetSpecification(Info, &IID_IUnknown, &Unknown);
    ok(Status == S_FALSE && !Unknown, "got 0x%08lx, %p\n", Status, Unknown);
    Unknown = (IUnknown *)1;
    Status = IRowsetInfo_GetReferencedRowset(Info, 1, &IID_IUnknown, &Unknown);
    ok(Status == DB_E_NOTAREFERENCECOLUMN && !Unknown, "got 0x%08lx, %p\n", Status, Unknown);
    IRowsetInfo_Release(Info);
}

static void Test_ParseDisplayName(IUnknown *Enumerator)
{
    static const struct
    {
        WCHAR *Name;
        HRESULT Status;
    } Names[] =
    {
        { PROVIDER_PROGID, S_OK },
        { PROVIDER_CLSID, S_OK },
        { PROVIDER_NAME, MK_E_SYNTAX },
        { L"Nothing.Here", MK_E_SYNTAX },
        { L"", MK_E_SYNTAX },
    };
    IParseDisplayName *Parse;
    IDBInitialize *Source;
    IMoniker *Moniker;
    IBindCtx *Context;
    HRESULT Status;
    ULONG Eaten, i;

    Status = IUnknown_QueryInterface(Enumerator, &IID_IParseDisplayName, (void **)&Parse);
    ok(Status == S_OK, "got 0x%08lx\n", Status);
    if (Status != S_OK)
        return;
    for (i = 0; i < ARRAYSIZE(Names); i++)
    {
        Moniker = NULL;
        CreateBindCtx(0, &Context);
        Status = IParseDisplayName_ParseDisplayName(Parse, Context, Names[i].Name, &Eaten, &Moniker);
        ok(Status == Names[i].Status, "%ls: got 0x%08lx\n", Names[i].Name, Status);
        ok(!Moniker == FAILED(Names[i].Status), "%ls: got %p\n", Names[i].Name, Moniker);
        if (Moniker)
        {
            Source = NULL;
            Status = IMoniker_BindToObject(Moniker, Context, NULL, &IID_IDBInitialize, (void **)&Source);
            ok(Status == S_OK, "%ls: got 0x%08lx\n", Names[i].Name, Status);
            if (Source)
                IDBInitialize_Release(Source);
            IMoniker_Release(Moniker);
        }
        IBindCtx_Release(Context);
    }
    IParseDisplayName_Release(Parse);
}

START_TEST(Enumerator)
{
    IUnknown *Enumerator = NULL, *Object;
    ISourcesRowset *Sources;
    IRowset *Rowset;
    HRESULT Status;

    CoInitialize(NULL);
    if (!Provider_Register())
    {
        skip("The test provider cannot be registered\n");
        goto Done;
    }
    Status = CoCreateInstance(&ClsidEnumerator, NULL, CLSCTX_INPROC_SERVER, &IID_IUnknown, (void **)&Enumerator);
    ok(Status == S_OK, "got 0x%08lx\n", Status);
    if (Status != S_OK)
        goto Done;
    Test_ParseDisplayName(Enumerator);

    Status = IUnknown_QueryInterface(Enumerator, &IID_ISourcesRowset, (void **)&Sources);
    ok(Status == S_OK, "got 0x%08lx\n", Status);
    if (Status == S_OK)
    {
        Object = (IUnknown *)1;
        Status = ISourcesRowset_GetSourcesRowset(Sources, NULL, &IID_IStream, 0, NULL, &Object);
        ok(Status == E_NOINTERFACE && !Object, "got 0x%08lx, %p\n", Status, Object);
        Status = ISourcesRowset_GetSourcesRowset(Sources, NULL, &IID_IRowset, 0, NULL, NULL);
        ok(Status == E_INVALIDARG, "got 0x%08lx\n", Status);
        Status = ISourcesRowset_GetSourcesRowset(Sources, NULL, &IID_IRowset, 1, NULL, &Object);
        ok(Status == E_INVALIDARG, "got 0x%08lx\n", Status);
        Status = ISourcesRowset_GetSourcesRowset(Sources, (IUnknown *)Sources, &IID_IRowset, 0, NULL, &Object);
        ok(Status == DB_E_NOAGGREGATION, "got 0x%08lx\n", Status);

        Rowset = NULL;
        Status = ISourcesRowset_GetSourcesRowset(Sources, NULL, &IID_IRowset, 0, NULL, (IUnknown **)&Rowset);
        ok(Status == S_OK, "got 0x%08lx\n", Status);
        ISourcesRowset_Release(Sources);
        if (Rowset)
        {
            Test_Columns(Rowset);
            Test_Rows(Rowset);
            Test_RowsetInformation(Rowset);
            ok(!IRowset_Release(Rowset), "the rowset is still referenced\n");
        }
    }
    IUnknown_Release(Enumerator);

Done:
    Provider_Unregister();
    CoUninitialize();
}
