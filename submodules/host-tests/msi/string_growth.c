/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Growing the string table of an installer database when memory runs out
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdlib.h>
#include <string.h>

static void *TestMalloc(size_t Size);
static void *TestCalloc(size_t Count, size_t Size);
static void *TestRealloc(void *Old, size_t Size);

#define malloc TestMalloc
#define calloc TestCalloc
#define realloc TestRealloc
#include "dll/win32/msi/string.c"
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
    HOST_CHECK(Fail ? Entry == -1 : Entry == 8);
    HOST_CHECK(Fail ? Table.maxcount == 8 : Table.maxcount == 13);
    for (Index = 0; Index < 8; Index++)
    {
        HOST_CHECK(Table.strings[Index].persistent_refcount == Index + 1);
        HOST_CHECK(Table.sorted[Index] == 0);
    }
    HOST_CHECK(st_find_free_entry(&Table) == 8);
    free(Table.strings);
    free(Table.sorted);
}

int
main(void)
{
    int Fail;

    for (Fail = 0; Fail <= 2; Fail++)
        TestStrings(Fail);
    return HOST_CHECK_DONE();
}
