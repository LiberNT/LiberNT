/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for the OLE DB root enumerator
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "Provider.h"

#ifndef DB_E_BADORDINAL
#define DB_E_BADORDINAL ((HRESULT)0x80040E55)
#endif
#ifndef DB_INVALIDCOLUMN
#define DB_INVALIDCOLUMN ((DBORDINAL)-1)
#endif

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

static const GUID SpecialColumn =
    { 0xc8b52232, 0x5cf3, 0x11ce, { 0xad, 0xe5, 0x00, 0xaa, 0x00, 0x44, 0x77, 0x3d } };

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
    First = 1;
    ok(Count == First + ARRAYSIZE(Expected), "got %lu columns\n", (ULONG)Count);
    if (Count)
    {
        ok(!Info[0].iOrdinal && !Info[0].pwszName, "got %lu, %p\n", (ULONG)Info[0].iOrdinal, Info[0].pwszName);
        ok(Info[0].wType == DBTYPE_UI4 && Info[0].ulColumnSize == 4, "got %u, %lu\n", Info[0].wType, (ULONG)Info[0].ulColumnSize);
        ok(Info[0].dwFlags == (DBCOLUMNFLAGS_ISBOOKMARK | DBCOLUMNFLAGS_ISFIXEDLENGTH), "got 0x%lx\n", Info[0].dwFlags);
        ok(Info[0].bPrecision == 10 && Info[0].bScale == 255, "got %u, %u\n", Info[0].bPrecision, Info[0].bScale);
        ok(Info[0].columnid.eKind == DBKIND_GUID_PROPID && IsEqualGUID(&Info[0].columnid.uGuid.guid, &SpecialColumn) &&
           Info[0].columnid.uName.ulPropid == 2, "wrong column ID\n");
    }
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
    Id.eKind = DBKIND_GUID_PROPID;
    Id.uGuid.guid = SpecialColumn;
    Id.uName.ulPropid = 2;
    Ordinal = 9;
    Status = IColumnsInfo_MapColumnIDs(Columns, 1, &Id, &Ordinal);
    ok(Status == S_OK && !Ordinal, "got 0x%08lx, %lu\n", Status, (ULONG)Ordinal);
    Id.uName.ulPropid = 3;
    Status = IColumnsInfo_MapColumnIDs(Columns, 1, &Id, &Ordinal);
    ok(Status == DB_E_ERRORSOCCURRED && Ordinal == DB_INVALIDCOLUMN, "got 0x%08lx, %ld\n", Status, (LONG)Ordinal);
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

static ULONG GetBookmark(IRowset *Rowset, HACCESSOR Handle, HROW Row)
{
    ULONG Bookmark = 0;
    HRESULT Status;

    Status = IRowset_GetData(Rowset, Row, Handle, &Bookmark);
    ok(Status == S_OK, "got 0x%08lx\n", Status);
    return Bookmark;
}

static void Test_BookmarkColumn(IRowset *Rowset, IAccessor *Accessor)
{
    static const struct
    {
        DBTYPE Type;
        DBBINDSTATUS Binding;
        DBSTATUS Status;
        DBLENGTH Length;
        BYTE Value[8];
    } Types[] =
    {
        { DBTYPE_EMPTY, DBBINDSTATUS_BADBINDINFO },
        { DBTYPE_NULL, DBBINDSTATUS_BADBINDINFO },
        { DBTYPE_ERROR, DBBINDSTATUS_UNSUPPORTEDCONVERSION },
        { DBTYPE_FILETIME, DBBINDSTATUS_UNSUPPORTEDCONVERSION },
        { DBTYPE_GUID, DBBINDSTATUS_UNSUPPORTEDCONVERSION },
        { DBTYPE_I2, DBBINDSTATUS_OK, DBSTATUS_S_OK, 2, { 2 } },
        { DBTYPE_UI1, DBBINDSTATUS_OK, DBSTATUS_S_OK, 1, { 2 } },
        { DBTYPE_UI4, DBBINDSTATUS_OK, DBSTATUS_S_OK, 4, { 2 } },
        { DBTYPE_I8, DBBINDSTATUS_OK, DBSTATUS_S_OK, 8, { 2 } },
        { DBTYPE_R8, DBBINDSTATUS_OK, DBSTATUS_S_OK, 8, { 0, 0, 0, 0, 0, 0, 0, 0x40 } },
        { DBTYPE_BYTES, DBBINDSTATUS_OK, DBSTATUS_S_OK, 4, { 2 } },
        { DBTYPE_STR, DBBINDSTATUS_OK, DBSTATUS_S_OK, 1, { '2' } },
        { DBTYPE_WSTR, DBBINDSTATUS_OK, DBSTATUS_S_OK, 2, { '2' } },
    };
    struct
    {
        DBSTATUS Status;
        DBLENGTH Length;
        BYTE Value[32];
    } Data;
    DBBINDSTATUS BindStatus;
    DBBINDING Binding;
    HACCESSOR Handle;
    HRESULT Status;
    HROW Row;
    ULONG i;

    IRowset_RestartPosition(Rowset, DB_NULL_HCHAPTER);
    if (FetchOne(Rowset, 1, 1, &Row) != S_OK)
        return;
    ZeroMemory(&Binding, sizeof(Binding));
    Binding.dwPart = DBPART_VALUE | DBPART_LENGTH | DBPART_STATUS;
    Binding.obStatus = FIELD_OFFSET(__typeof__(Data), Status);
    Binding.obLength = FIELD_OFFSET(__typeof__(Data), Length);
    Binding.obValue = FIELD_OFFSET(__typeof__(Data), Value);
    Binding.cbMaxLen = sizeof(Data.Value);
    for (i = 0; i < ARRAYSIZE(Types); i++)
    {
        Binding.wType = Types[i].Type;
        BindStatus = 99;
        Status = IAccessor_CreateAccessor(Accessor, DBACCESSOR_ROWDATA, 1, &Binding, 0, &Handle, &BindStatus);
        ok(Status == (Types[i].Binding == DBBINDSTATUS_OK ? S_OK : DB_E_ERRORSOCCURRED), "%lu: got 0x%08lx\n", i, Status);
        ok(BindStatus == Types[i].Binding, "%lu: got %lu\n", i, BindStatus);
        if (Status != S_OK)
            continue;
        ZeroMemory(&Data, sizeof(Data));
        Status = IRowset_GetData(Rowset, Row, Handle, &Data);
        ok(Status == S_OK && Data.Status == Types[i].Status, "%lu: got 0x%08lx, %lu\n", i, Status, Data.Status);
        ok(Data.Length == Types[i].Length, "%lu: got length %lu\n", i, (ULONG)Data.Length);
        ok(!memcmp(Data.Value, Types[i].Value, sizeof(Types[i].Value)), "%lu: wrong value\n", i);
        IAccessor_ReleaseAccessor(Accessor, Handle, NULL);
    }

    Binding.wType = DBTYPE_BYTES;
    Binding.cbMaxLen = 2;
    Status = IAccessor_CreateAccessor(Accessor, DBACCESSOR_ROWDATA, 1, &Binding, 0, &Handle, NULL);
    ok(Status == S_OK, "got 0x%08lx\n", Status);
    ZeroMemory(&Data, sizeof(Data));
    Status = IRowset_GetData(Rowset, Row, Handle, &Data);
    ok(Status == DB_E_ERRORSOCCURRED, "got 0x%08lx\n", Status);
    ok(Data.Status == DBSTATUS_E_DATAOVERFLOW && Data.Length == 4 && !Data.Value[0], "got %lu, %lu, %u\n",
       Data.Status, (ULONG)Data.Length, Data.Value[0]);
    IAccessor_ReleaseAccessor(Accessor, Handle, NULL);
    IRowset_ReleaseRows(Rowset, 1, &Row, NULL, NULL, NULL);
}

static void Test_RowsAt(IRowsetScroll *Scroll, HACCESSOR Handle, ULONG Total)
{
    static const BYTE Standard[] = { DBBMK_INVALID, DBBMK_FIRST, DBBMK_LAST, 7 };
    const ULONG Second = 2, None = 0, Beyond = Total + 1;
    const struct
    {
        DBBKMARK Size;
        const void *Bookmark;
        LONG Offset;
        LONG Count;
        HRESULT Status;
        ULONG Obtained;
        ULONG First;
        ULONG Last;
    } Tests[] =
    {
        { 1, &Standard[1], 0, 2, S_OK, 2, 1, 2 },
        { 1, &Standard[1], 1, 1, S_OK, 1, 2, 2 },
        { 1, &Standard[1], -1, 1, DB_E_BADSTARTPOSITION },
        { 1, &Standard[1], 0, -1, S_OK, 1, 1, 1 },
        { 1, &Standard[1], 1, -2, S_OK, 2, 2, 1 },
        { 1, &Standard[1], 1, -9, DB_S_ENDOFROWSET, 2, 2, 1 },
        { 1, &Standard[1], Total, 1, DB_E_BADSTARTPOSITION },
        { 1, &Standard[1], Total, -1, DB_E_BADSTARTPOSITION },
        { 1, &Standard[2], 0, 1, S_OK, 1, Total, Total },
        { 1, &Standard[2], 0, 2, DB_S_ENDOFROWSET, 1, Total, Total },
        { 1, &Standard[2], -1, 2, S_OK, 2, Total - 1, Total },
        { 1, &Standard[2], 0, -2, S_OK, 2, Total, Total - 1 },
        { 1, &Standard[2], 1, 1, DB_E_BADSTARTPOSITION },
        { 1, &Standard[0], 0, 1, DB_E_BADBOOKMARK },
        { 1, &Standard[3], 0, 1, DB_E_BADBOOKMARK },
        { 4, &Second, 0, 1, S_OK, 1, 2, 2 },
        { 4, &Second, -1, 1, S_OK, 1, 1, 1 },
        { 4, &Second, -2, 1, DB_E_BADSTARTPOSITION },
        { 4, &Second, 0, 0, S_OK, 0 },
        { 4, &Beyond, 0, 0, S_OK, 0 },
        { 4, &None, 0, 1, DB_E_BADBOOKMARK },
        { 4, &Beyond, 0, 1, DB_E_BADBOOKMARK },
        { 2, &Second, 0, 1, DB_E_BADBOOKMARK },
        { 8, &Second, 0, 1, DB_E_BADBOOKMARK },
        { 0, &Second, 0, 1, E_INVALIDARG },
        { 4, NULL, 0, 1, E_INVALIDARG },
    };
    IRowset *Rowset = (IRowset *)Scroll;
    DBCOUNTITEM Obtained;
    HROW Row, *Rows;
    HRESULT Status;
    ULONG i;

    IRowset_RestartPosition(Rowset, DB_NULL_HCHAPTER);
    for (i = 0; i < ARRAYSIZE(Tests); i++)
    {
        Rows = NULL;
        Obtained = 0;
        Status = IRowsetScroll_GetRowsAt(Scroll, 0, DB_NULL_HCHAPTER, Tests[i].Size, Tests[i].Bookmark, Tests[i].Offset,
                                         Tests[i].Count, &Obtained, &Rows);
        ok(Status == Tests[i].Status, "%lu: got 0x%08lx\n", i, Status);
        ok(Obtained == Tests[i].Obtained, "%lu: got %lu rows\n", i, (ULONG)Obtained);
        if (SUCCEEDED(Status) && Obtained && Rows)
        {
            ok(GetBookmark(Rowset, Handle, Rows[0]) == Tests[i].First, "%lu: wrong first row\n", i);
            ok(GetBookmark(Rowset, Handle, Rows[Obtained - 1]) == Tests[i].Last, "%lu: wrong last row\n", i);
            IRowset_ReleaseRows(Rowset, Obtained, Rows, NULL, NULL, NULL);
        }
        CoTaskMemFree(Rows);
    }
    Status = IRowsetScroll_GetRowsAt(Scroll, 0, DB_NULL_HCHAPTER, 1, &Standard[1], 0, 1, NULL, &Rows);
    ok(Status == E_INVALIDARG, "got 0x%08lx\n", Status);
    Status = IRowsetScroll_GetRowsAt(Scroll, 0, DB_NULL_HCHAPTER, 1, &Standard[1], 0, 1, &Obtained, NULL);
    ok(Status == E_INVALIDARG, "got 0x%08lx\n", Status);

    Status = FetchOne(Rowset, 0, 1, &Row);
    ok(Status == S_OK, "got 0x%08lx\n", Status);
    if (Status == S_OK)
    {
        ok(GetBookmark(Rowset, Handle, Row) == 1, "the fetch position moved\n");
        IRowset_ReleaseRows(Rowset, 1, &Row, NULL, NULL, NULL);
    }
}

static void Test_BookmarkLists(IRowsetScroll *Scroll, HACCESSOR Handle)
{
    static const ULONG Values[] = { 2, 1, 0xffffffff };
    static const BYTE First = DBBMK_FIRST, Last = DBBMK_LAST;
    static const DBBKMARK Sizes[] = { 4, 4, 1, 4 };
    const BYTE *Bookmarks[] = { (const BYTE *)&Values[0], (const BYTE *)&Values[1], &First, (const BYTE *)&Values[2] };
    static const struct
    {
        ULONG First, Second;
        DBCOMPARE Result;
    } Pairs[] =
    {
        { 0, 0, DBCOMPARE_EQ }, { 1, 0, DBCOMPARE_LT }, { 0, 1, DBCOMPARE_GT }, { 0, 2, DBCOMPARE_NE },
        { 2, 2, DBCOMPARE_EQ }, { 3, 2, DBCOMPARE_NE },
    };
    IRowset *Rowset = (IRowset *)Scroll;
    DBROWSTATUS RowStatus[4];
    DBHASHVALUE Hashes[4];
    DBCOMPARE Result;
    HRESULT Status;
    HROW Rows[4];
    ULONG i;

    for (i = 0; i < ARRAYSIZE(Pairs); i++)
    {
        Result = 99;
        Status = IRowsetScroll_Compare(Scroll, DB_NULL_HCHAPTER, Sizes[Pairs[i].First], Bookmarks[Pairs[i].First],
                                       Sizes[Pairs[i].Second], Bookmarks[Pairs[i].Second], &Result);
        ok(Status == S_OK && Result == Pairs[i].Result, "%lu: got 0x%08lx, %lu\n", i, Status, Result);
    }
    Status = IRowsetScroll_Compare(Scroll, DB_NULL_HCHAPTER, 1, &First, 1, &Last, &Result);
    ok(Status == S_OK && Result == DBCOMPARE_NE, "got 0x%08lx, %lu\n", Status, Result);
    Status = IRowsetScroll_Compare(Scroll, DB_NULL_HCHAPTER, 4, Bookmarks[0], 4, Bookmarks[3], &Result);
    ok(Status == DB_E_BADBOOKMARK, "got 0x%08lx\n", Status);
    Status = IRowsetScroll_Compare(Scroll, DB_NULL_HCHAPTER, 4, Bookmarks[0], 0, Bookmarks[1], &Result);
    ok(Status == E_INVALIDARG, "got 0x%08lx\n", Status);
    Status = IRowsetScroll_Compare(Scroll, DB_NULL_HCHAPTER, 4, Bookmarks[0], 4, Bookmarks[1], NULL);
    ok(Status == E_INVALIDARG, "got 0x%08lx\n", Status);

    ZeroMemory(Rows, sizeof(Rows));
    Status = IRowsetScroll_GetRowsByBookmark(Scroll, DB_NULL_HCHAPTER, 4, Sizes, Bookmarks, Rows, RowStatus);
    ok(Status == DB_S_ERRORSOCCURRED, "got 0x%08lx\n", Status);
    ok(RowStatus[0] == DBROWSTATUS_S_OK && RowStatus[1] == DBROWSTATUS_S_OK && RowStatus[2] == DBROWSTATUS_E_INVALID &&
       RowStatus[3] == DBROWSTATUS_E_INVALID, "got %lu, %lu, %lu, %lu\n", RowStatus[0], RowStatus[1], RowStatus[2], RowStatus[3]);
    ok(GetBookmark(Rowset, Handle, Rows[0]) == 2 && GetBookmark(Rowset, Handle, Rows[1]) == 1, "wrong rows\n");
    ok(!Rows[2] && !Rows[3], "got %p, %p\n", (void *)Rows[2], (void *)Rows[3]);
    IRowset_ReleaseRows(Rowset, 2, Rows, NULL, NULL, NULL);
    Status = IRowsetScroll_GetRowsByBookmark(Scroll, DB_NULL_HCHAPTER, 1, &Sizes[2], &Bookmarks[2], Rows, NULL);
    ok(Status == DB_E_ERRORSOCCURRED, "got 0x%08lx\n", Status);
    Status = IRowsetScroll_GetRowsByBookmark(Scroll, DB_NULL_HCHAPTER, 0, Sizes, Bookmarks, Rows, NULL);
    ok(Status == S_OK, "got 0x%08lx\n", Status);
    Status = IRowsetScroll_GetRowsByBookmark(Scroll, DB_NULL_HCHAPTER, 1, Sizes, Bookmarks, NULL, NULL);
    ok(Status == E_INVALIDARG, "got 0x%08lx\n", Status);

    Hashes[2] = 77;
    Status = IRowsetScroll_Hash(Scroll, DB_NULL_HCHAPTER, 4, Sizes, Bookmarks, Hashes, RowStatus);
    ok(Status == DB_S_ERRORSOCCURRED, "got 0x%08lx\n", Status);
    ok(Hashes[0] == 2 && Hashes[1] == 1 && Hashes[2] == 77 && Hashes[3] == (DBHASHVALUE)-1, "wrong hashes\n");
    ok(RowStatus[2] == DBROWSTATUS_E_INVALID && RowStatus[3] == DBROWSTATUS_S_OK, "got %lu, %lu\n", RowStatus[2], RowStatus[3]);
    Status = IRowsetScroll_Hash(Scroll, DB_NULL_HCHAPTER, 1, Sizes, Bookmarks, NULL, RowStatus);
    ok(Status == E_INVALIDARG, "got 0x%08lx\n", Status);
}

static void Test_ApproximatePositions(IRowsetScroll *Scroll, HACCESSOR Handle, ULONG Total)
{
    static const BYTE First = DBBMK_FIRST, Last = DBBMK_LAST;
    static const struct
    {
        ULONG Numerator, Denominator;
        LONG Count;
        HRESULT Status;
        ULONG Obtained;
    } Ratios[] =
    {
        { 0, 1, 1, S_OK, 1 }, { 0, 1, -1, DB_S_ENDOFROWSET, 0 }, { 1, 1, 1, DB_S_ENDOFROWSET, 0 },
        { 1, 1, -1, S_OK, 1 }, { 1, 2, 1, S_OK, 1 }, { 1, 2, -1, S_OK, 1 }, { 1, 3, 1, S_OK, 1 }, { 2, 3, -1, S_OK, 1 },
        { 1, 4, 1, S_OK, 1 }, { 1, 100, 1, S_OK, 1 }, { 99, 100, 1, S_OK, 1 }, { 1, 2, 0, S_OK, 0 },
        { 2, 1, 1, DB_E_BADRATIO, 0 }, { 0, 0, 1, DB_E_BADRATIO, 0 },
    };
    const ULONG Second = 2, Beyond = Total + 1;
    IRowset *Rowset = (IRowset *)Scroll;
    DBCOUNTITEM Position, Count;
    HRESULT Status;
    HROW *Rows;
    ULONG i;

    Status = IRowsetScroll_GetApproximatePosition(Scroll, DB_NULL_HCHAPTER, 4, (const BYTE *)&Second, &Position, &Count);
    ok(Status == S_OK && Position == 2 && Count == Total, "got 0x%08lx, %lu, %lu\n", Status, (ULONG)Position, (ULONG)Count);
    Status = IRowsetScroll_GetApproximatePosition(Scroll, DB_NULL_HCHAPTER, 1, &First, &Position, NULL);
    ok(Status == S_OK && Position == 1, "got 0x%08lx, %lu\n", Status, (ULONG)Position);
    Status = IRowsetScroll_GetApproximatePosition(Scroll, DB_NULL_HCHAPTER, 1, &Last, &Position, NULL);
    ok(Status == S_OK && Position == Total, "got 0x%08lx, %lu\n", Status, (ULONG)Position);
    Position = 77;
    Status = IRowsetScroll_GetApproximatePosition(Scroll, DB_NULL_HCHAPTER, 0, NULL, &Position, &Count);
    ok(Status == S_OK && Position == 77 && Count == Total, "got 0x%08lx, %lu, %lu\n", Status, (ULONG)Position, (ULONG)Count);
    Status = IRowsetScroll_GetApproximatePosition(Scroll, DB_NULL_HCHAPTER, 4, (const BYTE *)&Beyond, &Position, &Count);
    ok(Status == DB_E_BADBOOKMARK, "got 0x%08lx\n", Status);
    Status = IRowsetScroll_GetApproximatePosition(Scroll, DB_NULL_HCHAPTER, 4, NULL, &Position, &Count);
    ok(Status == E_INVALIDARG, "got 0x%08lx\n", Status);

    for (i = 0; i < ARRAYSIZE(Ratios); i++)
    {
        Rows = NULL;
        Count = 77;
        Status = IRowsetScroll_GetRowsAtRatio(Scroll, 0, DB_NULL_HCHAPTER, Ratios[i].Numerator, Ratios[i].Denominator,
                                              Ratios[i].Count, &Count, &Rows);
        ok(Status == Ratios[i].Status && Count == Ratios[i].Obtained, "%lu: got 0x%08lx, %lu\n", i, Status, (ULONG)Count);
        if (SUCCEEDED(Status) && Count == 1 && Rows)
        {
            ULONG Expected = (2 * Total * Ratios[i].Numerator + Ratios[i].Denominator) / (2 * Ratios[i].Denominator) + 1;
            ULONG Bookmark = GetBookmark(Rowset, Handle, Rows[0]);

            ok(Bookmark == min(Expected, Total), "%lu: got row %lu of %lu\n", i, Bookmark, Total);
            IRowset_ReleaseRows(Rowset, 1, Rows, NULL, NULL, NULL);
        }
        CoTaskMemFree(Rows);
    }
}

static void Test_Bookmarks(IRowset *Rowset)
{
    IRowsetIdentity *Identity;
    IRowsetScroll *Scroll;
    IRowsetLocate *Locate;
    IAccessor *Accessor;
    HACCESSOR Handle = 0;
    DBBINDING Binding;
    DBCOUNTITEM Total = 0;
    HROW *Rows = NULL;
    HRESULT Status;

    Status = IRowset_QueryInterface(Rowset, &IID_IRowsetLocate, (void **)&Locate);
    ok(Status == S_OK, "got 0x%08lx\n", Status);
    if (Status == S_OK)
        IRowsetLocate_Release(Locate);
    Status = IRowset_QueryInterface(Rowset, &IID_IRowsetScroll, (void **)&Scroll);
    ok(Status == S_OK, "got 0x%08lx\n", Status);
    if (Status != S_OK)
        return;
    IRowset_QueryInterface(Rowset, &IID_IAccessor, (void **)&Accessor);
    ZeroMemory(&Binding, sizeof(Binding));
    Binding.dwPart = DBPART_VALUE;
    Binding.wType = DBTYPE_UI4;
    Binding.cbMaxLen = sizeof(ULONG);
    Status = IAccessor_CreateAccessor(Accessor, DBACCESSOR_ROWDATA, 1, &Binding, 0, &Handle, NULL);
    ok(Status == S_OK, "got 0x%08lx\n", Status);

    IRowset_RestartPosition(Rowset, DB_NULL_HCHAPTER);
    IRowset_GetNextRows(Rowset, DB_NULL_HCHAPTER, 0, 10000, &Total, &Rows);
    if (Status == S_OK && Total >= 3)
    {
        ok(GetBookmark(Rowset, Handle, Rows[0]) == 1, "wrong first bookmark\n");
        ok(GetBookmark(Rowset, Handle, Rows[Total - 1]) == Total, "wrong last bookmark\n");
        Status = IRowset_QueryInterface(Rowset, &IID_IRowsetIdentity, (void **)&Identity);
        ok(Status == S_OK, "got 0x%08lx\n", Status);
        if (Status == S_OK)
        {
            Status = IRowsetIdentity_IsSameRow(Identity, Rows[0], Rows[0]);
            ok(Status == S_OK, "got 0x%08lx\n", Status);
            Status = IRowsetIdentity_IsSameRow(Identity, Rows[0], Rows[1]);
            ok(Status == S_FALSE, "got 0x%08lx\n", Status);
            IRowsetIdentity_Release(Identity);
        }
        IRowset_ReleaseRows(Rowset, Total, Rows, NULL, NULL, NULL);
        Test_BookmarkColumn(Rowset, Accessor);
        Test_RowsAt(Scroll, Handle, (ULONG)Total);
        Test_BookmarkLists(Scroll, Handle);
        Test_ApproximatePositions(Scroll, Handle, (ULONG)Total);
    }
    else
    {
        skip("Not enough sources for the bookmark tests\n");
    }
    CoTaskMemFree(Rows);
    IAccessor_ReleaseAccessor(Accessor, Handle, NULL);
    IAccessor_Release(Accessor);
    IRowsetScroll_Release(Scroll);
}

static void Test_RowsetInformation(IRowset *Rowset)
{
    DBPROPID Ids[] =
    {
        DBPROP_IRowset, DBPROP_CANHOLDROWS, DBPROP_IRowsetLocate, DBPROP_IRowsetScroll, DBPROP_IRowsetIdentity,
        DBPROP_BOOKMARKS, DBPROP_BOOKMARKSKIPPED, DBPROP_LITERALBOOKMARKS, DBPROP_LITERALIDENTITY,
        DBPROP_ORDEREDBOOKMARKS, DBPROP_STRONGIDENTITY
    };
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
        Status = IConvertType_CanConvert(Convert, DBTYPE_UI4, DBTYPE_I8, DBCONVERTFLAGS_COLUMN);
        ok(Status == S_OK, "got 0x%08lx\n", Status);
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
    Status = IRowsetInfo_GetReferencedRowset(Info, 0, &IID_IUnknown, &Unknown);
    ok(Status == S_OK && Unknown, "got 0x%08lx, %p\n", Status, Unknown);
    if (Unknown)
    {
        IUnknown *Self;

        IRowset_QueryInterface(Rowset, &IID_IUnknown, (void **)&Self);
        ok(Unknown == Self, "got another object\n");
        IUnknown_Release(Self);
        IUnknown_Release(Unknown);
    }
    Unknown = (IUnknown *)1;
    Status = IRowsetInfo_GetReferencedRowset(Info, 7, &IID_IUnknown, &Unknown);
    ok(Status == DB_E_BADORDINAL && !Unknown, "got 0x%08lx, %p\n", Status, Unknown);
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
            Test_Bookmarks(Rowset);
            Test_RowsetInformation(Rowset);
            ok(!IRowset_Release(Rowset), "the rowset is still referenced\n");
        }
    }
    IUnknown_Release(Enumerator);

Done:
    Provider_Unregister();
    CoUninitialize();
}
