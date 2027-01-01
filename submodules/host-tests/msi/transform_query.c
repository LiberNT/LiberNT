/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Queries that show the changes of an installer transform
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <hostcrt.h>

static void *TestMalloc(size_t Size);

#define malloc TestMalloc
#include "dll/win32/msi/table.c"
#undef malloc
#include <hostwine.h>

static int FailAt;
static WCHAR Captured[8192];
static const WCHAR *Fields[4];
static MSIRECORD QueryRecord;
static MSIQUERY Query;

static void *
TestMalloc(size_t Size)
{
    return FailAt && !--FailAt ? NULL : malloc(Size);
}

UINT
MSI_RecordGetStringW(MSIRECORD *Source, UINT Field, LPWSTR Buffer, LPDWORD Size)
{
    const WCHAR *Text = Fields[Field - 1];
    DWORD Count = (DWORD)wcslen(Text), Room = *Size;

    HOST_CHECK(Source == &QueryRecord);
    *Size = Count;
    if (!Buffer)
        return ERROR_SUCCESS;
    if (Count + 1 > Room)
        Count = Room ? Room - 1 : 0;
    memcpy(Buffer, Text, Count * sizeof(WCHAR));
    if (Room)
        Buffer[Count] = 0;
    return Count == *Size ? ERROR_SUCCESS : ERROR_MORE_DATA;
}

UINT
MSI_DatabaseOpenViewW(MSIDATABASE *Database, LPCWSTR Text, MSIQUERY **View)
{
    wcscpy(Captured, Text);
    *View = &Query;
    return ERROR_SUCCESS;
}

UINT MSI_ViewExecute(MSIQUERY *View, MSIRECORD *Parameters) { return ERROR_SUCCESS; }
int msiobj_release(MSIOBJECTHDR *Object) { return 0; }

UINT
msi_view_get_row(MSIDATABASE *Database, MSIVIEW *View, UINT Row, MSIRECORD **Result)
{
    *Result = &QueryRecord;
    return ERROR_SUCCESS;
}

static WCHAR *Text(char Letter, UINT Count)
{
    WCHAR *Result = malloc((Count + 1) * sizeof(WCHAR));
    UINT Index;

    for (Index = 0; Index < Count; Index++)
        Result[Index] = Letter;
    Result[Count] = 0;
    return Result;
}

static UINT Append(WCHAR *Buffer, UINT Position, const WCHAR *Part)
{
    UINT Count = (UINT)wcslen(Part);

    memcpy(Buffer + Position, Part, (Count + 1) * sizeof(WCHAR));
    return Position + Count;
}

static struct table_view *CreateView(const WCHAR *Name, struct column_info *Column)
{
    UINT Count = (UINT)wcslen(Name);
    struct table_view *View = calloc(1, sizeof(*View) + Count * sizeof(WCHAR));

    memcpy(View->name, Name, Count * sizeof(WCHAR));
    View->columns = Column;
    View->num_cols = 1;
    return View;
}

static void TestAddColumn(UINT NameLength, UINT ColumnLength)
{
    static WCHAR Expected[8192];
    struct table_view *View = CreateView(L"_Columns", NULL);
    WCHAR *Name = Text('n', NameLength), *Column = Text('c', ColumnLength);
    UINT Index, Position;

    Fields[0] = Name;
    Fields[1] = L"12";
    Fields[2] = Column;
    Fields[3] = L"3332";
    Position = Append(Expected, 0,
                      L"INSERT INTO `_TransformView` (`new`, `Table`, `Current`, `Column`, `Data`) VALUES (1, '");
    for (Index = 0; Index < 4; Index++)
    {
        Position = Append(Expected, Position, Fields[Index]);
        Position = Append(Expected, Position, Index < 3 ? L"','" : L"')");
    }
    Captured[0] = 0;
    HOST_CHECK(TransformView_add_column(View, &QueryRecord) == ERROR_SUCCESS);
    HOST_CHECK(!wcscmp(Captured, Expected));
    free(Name);
    free(Column);
    free(View);
}

static void TestDeleteRow(UINT KeyLength, int Fail)
{
    static WCHAR Expected[8192];
    struct column_info Column = { .type = MSITYPE_KEY };
    struct table_view *View = CreateView(L"table", &Column);
    WCHAR *Key = Text('k', KeyLength);
    UINT Position;

    Fields[0] = Key;
    Position = Append(Expected, 0, L"INSERT INTO `_TransformView` ( `new`, `Table`, `Column`, `Row`) VALUES ( 1, 'table', 'DELETE', '");
    Position = Append(Expected, Position, Key);
    Append(Expected, Position, L"')");
    Captured[0] = 0;
    FailAt = Fail;
    HOST_CHECK(TransformView_delete_row(&View->view, 0) == (Fail ? ERROR_OUTOFMEMORY : ERROR_SUCCESS));
    FailAt = 0;
    HOST_CHECK(Fail ? !Captured[0] : !wcscmp(Captured, Expected));
    HOST_CHECK(View->num_cols == 1);
    free(Key);
    free(View);
}

int
main(int argc, char **argv)
{
    static const UINT Lengths[] = {1, 40, 64, 72, 73, 74, 75, 76, 77, 78, 79, 80, 150, 255, 2000};
    UINT Index;

    if (argc != 2)
        return 2;
    for (Index = 0; Index < ARRAY_SIZE(Lengths); Index++)
    {
        if (!strcmp(argv[1], "add_column"))
        {
            TestAddColumn(Lengths[Index], Lengths[Index]);
            TestAddColumn(1, Lengths[Index]);
            TestAddColumn(Lengths[Index], 1);
        }
        else
        {
            TestDeleteRow(Lengths[Index], 0);
            TestDeleteRow(Lengths[Index], 1);
        }
    }
    if (strcmp(argv[1], "add_column"))
        TestDeleteRow(2000, 2);
    return HOST_CHECK_DONE();
}
