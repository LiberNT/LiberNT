/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     PROFILE_Find leaves the section chain intact and frees the new section once when the first key allocation fails
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <hostcheck.h>

#include <stdlib.h>

#define TRUE 1
#define FALSE 0

typedef wchar_t WCHAR;
typedef const WCHAR *LPCWSTR;
typedef int BOOL;
typedef struct key
{
    struct key *next;
    int name_len;
    WCHAR *value, name[8];
} PROFILEKEY;
typedef struct sec
{
    struct sec *next;
    int has_header;
    PROFILEKEY *key;
    WCHAR name[8];
} PROFILESECTION;

/* The allocation shim lets a set number of allocations through, then fails; a failed call is not counted as a free */
static int AllocBudget, AllocCount;
static void *FreeLog[64];
static int FreeCount;

static void *TestAlloc(size_t Size)
{
    if (++AllocCount > AllocBudget)
        return NULL;
    return calloc(1, Size);
}

static void TestFree(void *Block)
{
    if (FreeCount < 64)
        FreeLog[FreeCount] = Block;
    ++FreeCount;
    free(Block);
}

static void ResetAllocation(int Budget)
{
    AllocBudget = Budget;
    AllocCount = FreeCount = 0;
}

/* The string services of the file, on the 16-bit characters Windows has */
static int TextLength(const WCHAR *Text)
{
    int Length = 0;
    while (Text[Length])
        ++Length;
    return Length;
}

static void TextCopy(WCHAR *To, const WCHAR *From)
{
    while ((*To++ = *From++))
        ;
}

static int TextCompare(const WCHAR *Left, const WCHAR *Right, int Length)
{
    for (; Length; Length--, Left++, Right++)
    {
        if (*Left != *Right)
            return *Left - *Right;
        if (!*Left)
            return 0;
    }
    return 0;
}

#define GetProcessHeap() ((void *)0)
#define PROFILE_isspaceW(c) 0
#define lstrlenW TextLength
#define lstrcpyW TextCopy
#define wcsnicmp TextCompare
#define HeapAlloc(heap, flags, size) TestAlloc(size)
#define HeapFree(heap, flags, block) TestFree(block)

#include "profile_find_code.h"

/* Existing section without a match, and the first key allocation fails: the chain keeps its end and the new section is freed once */
static void KeyAllocationFailure(void)
{
    PROFILESECTION Parent = { 0 }, *Head = &Parent;
    HOST_CHECK(PROFILE_Find(&Head, L"new", L"key", TRUE, FALSE) == NULL);
    HOST_CHECK(AllocCount == 2 && FreeCount == 1 && FreeLog[0] != NULL);
    HOST_CHECK(Parent.next == NULL);
}

/* Empty chain, and the first key allocation fails: the chain stays empty */
static void EmptyList(void)
{
    PROFILESECTION *Head = NULL;
    HOST_CHECK(PROFILE_Find(&Head, L"sec", L"key", TRUE, FALSE) == NULL);
    HOST_CHECK(AllocCount == 2 && FreeCount == 1);
    HOST_CHECK(Head == NULL);
}

/* The section exists already, and the allocation of the new key in it fails: the section and its keys stay as they were */
static void ExistingSection(void)
{
    PROFILEKEY OldKey = { 0 };
    PROFILESECTION Parent = { 0 }, *Head = &Parent;
    Parent.has_header = TRUE;
    TextCopy(Parent.name, L"sec");
    Parent.key = &OldKey;
    TextCopy(OldKey.name, L"old");
    HOST_CHECK(PROFILE_Find(&Head, L"sec", L"new", TRUE, FALSE) == NULL);
    HOST_CHECK(AllocCount == 1 && FreeCount == 0);
    HOST_CHECK(Parent.key == &OldKey && OldKey.next == NULL);
}

/* A failed attempt, then one that succeeds: one section with one key, and every block is freed once */
static void RetryThenTeardown(void)
{
    PROFILESECTION *Head = NULL, *Section;
    PROFILEKEY *Key;
    int Sections = 0, Keys = 0;

    HOST_CHECK(PROFILE_Find(&Head, L"sec", L"key", TRUE, FALSE) == NULL);
    HOST_CHECK(Head == NULL);

    ResetAllocation(100);
    Key = PROFILE_Find(&Head, L"sec", L"key", TRUE, FALSE);
    HOST_CHECK(Key != NULL && Head != NULL && Head->key == Key && Key->next == NULL);
    for (Section = Head; Section; Section = Section->next)
    {
        PROFILEKEY *Entry;
        ++Sections;
        for (Entry = Section->key; Entry; Entry = Entry->next)
            ++Keys;
    }
    HOST_CHECK(Sections == 1 && Keys == 1);
    /* The keys go first, then the section, as PROFILE_ReleaseFile does */
    while (Head)
    {
        while (Head->key)
        {
            PROFILEKEY *Victim = Head->key;
            Head->key = Victim->next;
            TestFree(Victim);
        }
        Section = Head->next;
        TestFree(Head);
        Head = Section;
    }
    HOST_CHECK(FreeCount == 2 && FreeLog[0] == Key && FreeLog[1] != NULL);
}

int main(void)
{
    ResetAllocation(1);
    KeyAllocationFailure();
    ResetAllocation(1);
    EmptyList();
    ResetAllocation(0);
    ExistingSection();
    ResetAllocation(1);
    RetryThenTeardown();
    return HOST_CHECK_DONE();
}
