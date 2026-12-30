/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Growing the string table and the rows of an installer database when memory runs out
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef int BOOL;
typedef unsigned int UINT;
typedef unsigned char BYTE;
typedef unsigned short WCHAR;
typedef unsigned short USHORT;

#define TRUE 1
#define ERROR_SUCCESS 0
#define ERROR_NOT_ENOUGH_MEMORY 8
#define ERROR_INVALID_PARAMETER 87
#define TRACE(...) ((void)0)
#define ERR(...) ((void)0)

static int FailAt, Failures;

static BOOL Fails(void)
{
    return FailAt && !--FailAt;
}

static void *TestMalloc(size_t Size)
{
    return Fails() ? NULL : malloc(Size);
}

static void *TestCalloc(size_t Count, size_t Size)
{
    return Fails() ? NULL : calloc(Count, Size);
}

static void *TestRealloc(void *Old, size_t Size)
{
    return Fails() ? NULL : realloc(Old, Size);
}

#define CHECK(Condition)                                                                                               \
    do                                                                                                                 \
    {                                                                                                                  \
        if (!(Condition))                                                                                              \
        {                                                                                                              \
            fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #Condition);                                            \
            Failures++;                                                                                                \
        }                                                                                                              \
    } while (0)

struct tagMSIVIEW
{
    int unused;
};

struct table
{
    BYTE **data;
    BOOL *data_persistent;
    UINT row_count;
};

struct table_view
{
    struct tagMSIVIEW view;
    struct table *table;
    UINT row_size;
};

#define malloc TestMalloc
#define calloc TestCalloc
#define realloc TestRealloc
typedef struct string_table string_table;
#include "msi_string_code.h"
#include "msi_table_code.h"
#undef malloc
#undef calloc
#undef realloc

static void TestStrings(int Fail)
{
    string_table Table = {0};
    UINT Index;
    int Entry;

    Table.maxcount = 8;
    Table.freeslot = 1;
    Table.strings = calloc(Table.maxcount, sizeof(*Table.strings));
    Table.sorted = calloc(Table.maxcount, sizeof(*Table.sorted));
    for (Index = 0; Index < Table.maxcount; Index++)
        Table.strings[Index].persistent_refcount = Index + 1;

    FailAt = Fail;
    Entry = st_find_free_entry(&Table);
    FailAt = 0;
    CHECK(Fail ? Entry == -1 : Entry == 8);
    CHECK(Fail ? Table.maxcount == 8 : Table.maxcount == 13);
    for (Index = 0; Index < 8; Index++)
    {
        CHECK(Table.strings[Index].persistent_refcount == Index + 1);
        CHECK(Table.sorted[Index] == 0);
    }
    CHECK(st_find_free_entry(&Table) == 8);
    free(Table.strings);
    free(Table.sorted);
}

static void TestRows(UINT Rows, int Fail)
{
    struct table Table = {0};
    struct table_view View = {{0}, &Table, 4};
    UINT Index, Number, Result;

    for (Index = 0; Index < Rows; Index++)
    {
        Number = -1;
        CHECK(table_create_new_row(&View.view, &Number, Index % 2) == ERROR_SUCCESS && Number == Index);
    }
    Number = -1;
    FailAt = Fail;
    Result = table_create_new_row(&View.view, &Number, 0);
    FailAt = 0;
    CHECK(Result == (Fail ? ERROR_NOT_ENOUGH_MEMORY : ERROR_SUCCESS));
    CHECK(Table.row_count == Rows + !Fail);
    Number = -1;
    CHECK(table_create_new_row(&View.view, &Number, 0) == ERROR_SUCCESS);
    for (Index = 0; Index < Table.row_count; Index++)
    {
        CHECK(Table.data_persistent[Index] == (Index >= Rows || !(Index % 2)));
        free(Table.data[Index]);
    }
    free(Table.data);
    free(Table.data_persistent);
}

int main(int argc, char **argv)
{
    int Fail;

    for (Fail = 0; Fail <= 2; Fail++)
        if (argc < 2 || !strcmp(argv[1], "strings"))
            TestStrings(Fail);
    for (Fail = 0; Fail <= 3; Fail++)
    {
        TestRows(0, Fail);
        TestRows(5, Fail);
    }
    return Failures != 0;
}
