/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Queries that show the changes of an installer transform
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef unsigned int UINT;
typedef unsigned int DWORD;
typedef unsigned short WCHAR;

#define ERROR_SUCCESS 0
#define ERROR_OUTOFMEMORY 14
#define ERROR_MORE_DATA 234
#define ERROR_INSTALL_TRANSFORM_FAILURE 1624
#define MSITYPE_KEY 0x2000
#define ARRAY_SIZE(Array) (sizeof(Array) / sizeof((Array)[0]))
#define ERR(...) ((void)0)
#define TRACE(...) ((void)0)

#define CHECK(Condition)                                                                                               \
    do                                                                                                                 \
    {                                                                                                                  \
        if (!(Condition))                                                                                              \
        {                                                                                                              \
            fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #Condition);                                            \
            Failures++;                                                                                                \
        }                                                                                                              \
    } while (0)

typedef struct
{
    int refs;
} MSIOBJECTHDR;

typedef struct
{
    MSIOBJECTHDR hdr;
    const WCHAR *fields[4];
} MSIRECORD;

typedef struct
{
    MSIOBJECTHDR hdr;
} MSIQUERY;

typedef struct
{
    int unused;
} MSIDATABASE, MSIVIEW;

struct column_info
{
    UINT type;
};

struct table_view
{
    MSIVIEW view;
    MSIDATABASE *db;
    struct column_info *columns;
    UINT num_cols;
    WCHAR name[1];
};

static int FailAt, Failures;
static WCHAR Captured[8192];
static MSIRECORD Record;
static MSIQUERY Query;

static UINT Length(const WCHAR *Text)
{
    UINT Count = 0;

    while (Text[Count])
        Count++;
    return Count;
}

static int Compare(const WCHAR *Left, const WCHAR *Right)
{
    while (*Left && *Left == *Right)
        Left++, Right++;
    return *Left - *Right;
}

static void *TestMalloc(size_t Size)
{
    return FailAt && !--FailAt ? NULL : malloc(Size);
}

static UINT MSI_RecordGetStringW(MSIRECORD *Source, UINT Field, WCHAR *Buffer, DWORD *Size)
{
    const WCHAR *Text = Source->fields[Field - 1];
    UINT Count = Length(Text), Room = *Size;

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

static UINT MSI_DatabaseOpenViewW(MSIDATABASE *Database, const WCHAR *Text, MSIQUERY **View)
{
    (void)Database;
    memcpy(Captured, Text, (Length(Text) + 1) * sizeof(WCHAR));
    *View = &Query;
    return ERROR_SUCCESS;
}

static UINT MSI_ViewExecute(MSIQUERY *View, MSIRECORD *Parameters)
{
    (void)View;
    (void)Parameters;
    return ERROR_SUCCESS;
}

static void msiobj_release(MSIOBJECTHDR *Object)
{
    (void)Object;
}

static UINT msi_view_get_row(MSIDATABASE *Database, MSIVIEW *View, UINT Row, MSIRECORD **Result)
{
    (void)Database;
    (void)View;
    (void)Row;
    *Result = &Record;
    return ERROR_SUCCESS;
}

static UINT TransformView_drop_table(struct table_view *View, UINT Row)
{
    (void)View;
    (void)Row;
    return ERROR_SUCCESS;
}

#define malloc TestMalloc
#define wcslen Length
#define wcscmp Compare
#include "msi_transform_code.h"
#undef malloc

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
    UINT Count = Length(Part);

    memcpy(Buffer + Position, Part, (Count + 1) * sizeof(WCHAR));
    return Position + Count;
}

static struct table_view *CreateView(const WCHAR *Name, struct column_info *Column)
{
    UINT Count = Length(Name);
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

    Record.fields[0] = Name;
    Record.fields[1] = L"12";
    Record.fields[2] = Column;
    Record.fields[3] = L"3332";
    Position = Append(Expected, 0,
                      L"INSERT INTO `_TransformView` (`new`, `Table`, `Current`, `Column`, `Data`) VALUES (1, '");
    for (Index = 0; Index < 4; Index++)
    {
        Position = Append(Expected, Position, Record.fields[Index]);
        Position = Append(Expected, Position, Index < 3 ? L"','" : L"')");
    }
    Captured[0] = 0;
    CHECK(TransformView_add_column(View, &Record) == ERROR_SUCCESS);
    CHECK(!Compare(Captured, Expected));
    free(Name);
    free(Column);
    free(View);
}

static void TestDeleteRow(UINT KeyLength, int Fail)
{
    static WCHAR Expected[8192];
    struct column_info Column = {MSITYPE_KEY};
    struct table_view *View = CreateView(L"table", &Column);
    WCHAR *Key = Text('k', KeyLength);
    UINT Position;

    Record.fields[0] = Key;
    Position = Append(Expected, 0, L"INSERT INTO `_TransformView` ( `new`, `Table`, `Column`, `Row`) VALUES ( 1, 'table', 'DELETE', '");
    Position = Append(Expected, Position, Key);
    Append(Expected, Position, L"')");
    Captured[0] = 0;
    FailAt = Fail;
    CHECK(TransformView_delete_row(&View->view, 0) == (Fail ? ERROR_OUTOFMEMORY : ERROR_SUCCESS));
    FailAt = 0;
    CHECK(Fail ? !Captured[0] : !Compare(Captured, Expected));
    CHECK(View->num_cols == 1);
    free(Key);
    free(View);
}

int main(int argc, char **argv)
{
    static const UINT Lengths[] = {1, 40, 64, 72, 73, 74, 75, 76, 77, 78, 79, 80, 150, 255, 2000};
    UINT Index;

    if (argc != 2)
        return 2;
    for (Index = 0; Index < ARRAY_SIZE(Lengths); Index++)
    {
        if (!strcmp(argv[1], "add"))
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
    if (strcmp(argv[1], "add"))
        TestDeleteRow(2000, 2);
    return Failures != 0;
}
