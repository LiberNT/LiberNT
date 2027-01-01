/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Growing the rows of an installer database table when memory runs out
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <hostcrt.h>

static void *TestMalloc(size_t Size);
static void *TestCalloc(size_t Count, size_t Size);
static void *TestRealloc(void *Old, size_t Size);

#define malloc TestMalloc
#define calloc TestCalloc
#define realloc TestRealloc
#include "dll/win32/msi/table.c"
#undef malloc
#undef calloc
#undef realloc
#include <hostwine.h>

static int FailAt;

static BOOL
Fails(void)
{
    return FailAt && !--FailAt;
}

static void *TestMalloc(size_t Size) { return Fails() ? NULL : malloc(Size); }
static void *TestCalloc(size_t Count, size_t Size) { return Fails() ? NULL : calloc(Count, Size); }
static void *TestRealloc(void *Old, size_t Size) { return Fails() ? NULL : realloc(Old, Size); }

static void TestRows(UINT Rows, int Fail)
{
    MSITABLE Table = {0};
    struct table_view View = { .table = &Table, .row_size = 4 };
    UINT Index, Number, Result;

    for (Index = 0; Index < Rows; Index++)
    {
        Number = -1;
        HOST_CHECK(table_create_new_row(&View.view, &Number, Index % 2) == ERROR_SUCCESS && Number == Index);
    }
    Number = -1;
    FailAt = Fail;
    Result = table_create_new_row(&View.view, &Number, 0);
    FailAt = 0;
    HOST_CHECK(Result == (Fail ? ERROR_NOT_ENOUGH_MEMORY : ERROR_SUCCESS));
    HOST_CHECK(Table.row_count == Rows + !Fail);
    Number = -1;
    HOST_CHECK(table_create_new_row(&View.view, &Number, 0) == ERROR_SUCCESS);
    for (Index = 0; Index < Table.row_count; Index++)
    {
        HOST_CHECK(Table.data_persistent[Index] == (Index >= Rows || !(Index % 2)));
        free(Table.data[Index]);
    }
    free(Table.data);
    free(Table.data_persistent);
}

int
main(void)
{
    int Fail;

    for (Fail = 0; Fail <= 3; Fail++)
    {
        TestRows(0, Fail);
        TestRows(5, Fail);
    }
    return HOST_CHECK_DONE();
}
