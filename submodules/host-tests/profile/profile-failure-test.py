# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Check the section link after a failed first key allocation
# COPYRIGHT:   Copyright 2026 LiberNT

import argparse
import subprocess
import tempfile
from pathlib import Path


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--root", type=Path, required=True)
    parser.add_argument("--cc", default="cc")
    args = parser.parse_args()

    def region(path, start, end, after=""):
        source = (args.root / path).read_text()
        begin = source.index(start, source.index(after))
        return source[begin : source.index(end, begin)] + "\n"

    code = "".join(
        [
            r"""
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#define TRUE 1
#define FALSE 0

typedef const wchar_t *LPCWSTR;
typedef wchar_t WCHAR;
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

/* Stateful allocation shim: alloc_budget successful allocations, then failure.
 * Successful allocations use real memory so success scenarios can be torn down. */
static int alloc_budget;
static int alloc_count;
static void *free_log[64];
static int free_count;
static int freed_live;   /* frees of memory still linked anywhere are caught by scenario checks */

static void *test_alloc(size_t n)
{
    alloc_count++;
    if (alloc_count > alloc_budget) return NULL;
    return calloc(1, n);
}
static void test_free(void *p)
{
    if (free_count < 64) free_log[free_count] = p;
    free_count++;
    free(p);
}
#define GetProcessHeap() ((void *)0)
#define PROFILE_isspaceW(c) 0
#define lstrlenW wcslen
#define lstrcpyW wcscpy
#define wcsnicmp wcsncmp
#define HeapAlloc(h, f, n) test_alloc(n)
#define HeapFree(h, f, p) test_free(p)

static void reset_shim(int budget)
{
    alloc_budget = budget;
    alloc_count = 0;
    free_count = 0;
    freed_live = 0;
}
""",
            region(
                "dll/win32/kernel32/wine/profile.c",
                "static PROFILEKEY *PROFILE_Find(",
                "/*****",
            ),
            r"""
static int scenario_key_alloc_failure(void)
{
    /* Existing non-matching section, first key allocation fails:
     * the chain must stay intact and the new section released exactly once. */
    PROFILESECTION parent = {0}, *head = &parent;
    PROFILEKEY *k;
    void *sec;
    reset_shim(1);
    k = PROFILE_Find(&head, L"new", L"key", 1, 0);
    sec = free_count ? free_log[0] : NULL;
    printf("A key-alloc-failure: result=%p allocations=%d frees=%d tail_intact=%d\n",
           (void *)k, alloc_count, free_count, parent.next == NULL);
    return k != NULL || alloc_count != 2 || free_count != 1 || sec == NULL ||
           parent.next != NULL;
}

static int scenario_empty_list(void)
{
    /* Empty chain, key allocation fails: head must stay NULL, exactly one free. */
    PROFILESECTION *head = NULL;
    PROFILEKEY *k;
    reset_shim(1);
    k = PROFILE_Find(&head, L"sec", L"key", 1, 0);
    printf("B empty-list: result=%p allocations=%d frees=%d head=%p\n",
           (void *)k, alloc_count, free_count, (void *)head);
    return k != NULL || alloc_count != 2 || free_count != 1 || head != NULL;
}

static int scenario_existing_section(void)
{
    /* Matching section already present, allocation of a new key in it fails:
     * the section and its keys must stay walkable. */
    PROFILEKEY ekey = {0};
    PROFILESECTION parent = {0}, *head = &parent;
    PROFILEKEY *k;
    int walk;
    parent.has_header = 1;
    wcscpy(parent.name, L"sec");
    parent.key = &ekey;
    wcscpy(ekey.name, L"old");
    reset_shim(0);
    k = PROFILE_Find(&head, L"sec", L"new", 1, 0);
    walk = parent.key == &ekey && ekey.next == NULL;
    printf("C existing-section: result=%p allocations=%d frees=%d walk=%d\n",
           (void *)k, alloc_count, free_count, walk);
    return k != NULL || alloc_count != 1 || free_count != 0 || !walk;
}

static int scenario_retry_teardown(void)
{
    /* Fail once, retry successfully, then verify the chain and tear it down:
     * exactly one section with one key, every block freed once. */
    PROFILESECTION *head = NULL, *sec;
    PROFILEKEY *k;
    int sections = 0, keys = 0, frees_expected;
    reset_shim(1);
    if (PROFILE_Find(&head, L"sec", L"key", 1, 0) != NULL) return 1;
    if (head != NULL) return 1;
    reset_shim(100);
    k = PROFILE_Find(&head, L"sec", L"key", 1, 0);
    if (k == NULL || head == NULL) return 1;
    for (sec = head; sec; sec = sec->next)
    {
        PROFILEKEY *it;
        sections++;
        for (it = sec->key; it; it = it->next) keys++;
    }
    printf("D retry: sections=%d keys=%d key_found=%d\n", sections, keys, k != NULL);
    if (sections != 1 || keys != 1) return 1;
    /* teardown mirroring PROFILE_ReleaseFile order: keys first, then section */
    while (head)
    {
        PROFILESECTION *victim = head;
        while (victim->key)
        {
            PROFILEKEY *vk = victim->key;
            victim->key = vk->next;
            test_free(vk);
        }
        head = victim->next;
        test_free(victim);
    }
    frees_expected = 2; /* one key block, one section block */
    printf("D teardown: frees=%d expected=%d\n", free_count, frees_expected);
    return free_count != frees_expected;
}

int main(void)
{
    int fails = 0;
    fails += scenario_key_alloc_failure();
    fails += scenario_empty_list();
    fails += scenario_existing_section();
    fails += scenario_retry_teardown();
    printf("scenarios_failed=%d\n", fails);
    return fails;
}
""",
        ]
    )
    with tempfile.TemporaryDirectory() as directory:
        binary = Path(directory) / "test.exe"
        subprocess.run(
            [args.cc, "-x", "c", "-std=c11", "-Werror", "-D__REACTOS__", "-o", binary, "-"],
            input=code,
            text=True,
            check=True,
        )
        raise SystemExit(subprocess.run([binary], check=False).returncode)


if __name__ == "__main__":
    main()
