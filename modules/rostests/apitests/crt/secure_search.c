/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Tests for secure search and sort functions
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <string.h>

typedef int (CDECL *CMPFN)(void *, const void *, const void *);
typedef void *(CDECL *BSEARCHFN)(const void *, const void *, size_t, size_t, CMPFN, void *);
typedef void (CDECL *QSORTFN)(void *, size_t, size_t, CMPFN, void *);
typedef void *(CDECL *LFINDFN)(const void *, const void *, unsigned int *, size_t, CMPFN, void *);
typedef void *(CDECL *LSEARCHFN)(const void *, void *, unsigned int *, size_t, CMPFN, void *);

static BSEARCHFN pbsearch_s;
static QSORTFN pqsort_s;
static LFINDFN p_lfind_s;
static LSEARCHFN p_lsearch_s;

struct cmpstate
{
    int calls;
    int nullargs;
};

static int CDECL cmpint(void *context, const void *left, const void *right)
{
    struct cmpstate *state = context;

    if (state)
    {
        state->calls++;
        if (!left || !right)
            state->nullargs++;
    }
    if (!left || !right)
        return left == right ? 0 : (left ? 1 : -1);
    return *(const int *)left - *(const int *)right;
}

static int load(void)
{
    HMODULE m = LoadLibraryA(TEST_DLL_NAME);

    ok(m != NULL, "load failed\n");
    if (!m) return 0;
#define G(x) p##x = (void *)GetProcAddress(m, #x); ok(p##x != NULL, #x " missing\n")
    G(bsearch_s);
    G(qsort_s);
    G(_lfind_s);
#undef G
    p_lsearch_s = (LSEARCHFN)GetProcAddress(m, "_lsearch_s");
    return pbsearch_s && pqsort_s && p_lfind_s;
}

static void invalid_bsearch(const char *name, const void *key, const void *base,
                            size_t count, size_t width, CMPFN cmp)
{
    struct cmpstate state = {0, 0};
    void *ret;
    int err;

    errno = 0;
    ret = pbsearch_s(key, base, count, width, cmp, &state);
    err = errno;
    ok(ret == NULL, "%s ret=%p\n", name, ret);
    ok(err == EINVAL, "%s errno=%d\n", name, err);
    ok(state.calls == 0, "%s compare calls=%d\n", name, state.calls);
}

static void test_bsearch(void)
{
    static const int sorted[8] = {1, 3, 5, 7, 9, 11, 13, 17};
    struct cmpstate state = {0, 0};
    int key;
    void *ret;
    int err;

    key = 7;
    errno = 7;
    ret = pbsearch_s(&key, sorted, 8, sizeof(sorted[0]), cmpint, &state);
    err = errno;
    ok(ret == sorted + 3, "bsearch-find ret=%p expected=%p\n", ret, sorted + 3);
    ok(err == 7, "bsearch-find errno=%d\n", err);
    ok(state.calls > 0, "bsearch-find compare calls=%d\n", state.calls);
    ok(state.nullargs == 0, "bsearch-find null compare args=%d\n", state.nullargs);

    key = 8;
    memset(&state, 0, sizeof(state));
    errno = 7;
    ret = pbsearch_s(&key, sorted, 8, sizeof(sorted[0]), cmpint, &state);
    err = errno;
    ok(ret == NULL, "bsearch-miss ret=%p\n", ret);
    ok(err == 7, "bsearch-miss errno=%d\n", err);
    ok(state.calls > 0, "bsearch-miss compare calls=%d\n", state.calls);

    memset(&state, 0, sizeof(state));
    errno = 7;
    ret = pbsearch_s(&key, NULL, 0, sizeof(sorted[0]), cmpint, &state);
    err = errno;
    ok(ret == NULL, "bsearch-empty-nullbase ret=%p\n", ret);
    ok(err == 7, "bsearch-empty-nullbase errno=%d\n", err);
    ok(state.calls == 0, "bsearch-empty-nullbase compare calls=%d\n", state.calls);

    key = 5;
    errno = 0;
    ret = pbsearch_s(&key, sorted, 8, sizeof(sorted[0]), cmpint, NULL);
    err = errno;
    ok(ret == sorted + 2, "bsearch-nullcontext ret=%p expected=%p\n", ret, sorted + 2);
    ok(err == 0, "bsearch-nullcontext errno=%d\n", err);

    key = 1;
    memset(&state, 0, sizeof(state));
    errno = 7;
    ret = pbsearch_s(NULL, sorted, 1, sizeof(sorted[0]), cmpint, &state);
    err = errno;
    ok(ret == NULL, "bsearch-nullkey ret=%p\n", ret);
    ok(err == 7, "bsearch-nullkey errno=%d\n", err);
    ok(state.calls == 1, "bsearch-nullkey compare calls=%d\n", state.calls);
    ok(state.nullargs == 1, "bsearch-nullkey null compare args=%d\n", state.nullargs);
    invalid_bsearch("bsearch-nullbase", &key, NULL, 1, sizeof(sorted[0]), cmpint);
    invalid_bsearch("bsearch-zerowidth", &key, sorted, 1, 0, cmpint);
    invalid_bsearch("bsearch-nullcompare", &key, sorted, 1, sizeof(sorted[0]), NULL);
    invalid_bsearch("bsearch-empty-zerowidth", &key, NULL, 0, 0, cmpint);
    invalid_bsearch("bsearch-empty-nullcompare", &key, NULL, 0, sizeof(sorted[0]), NULL);
    invalid_bsearch("bsearch-empty-bothinvalid", &key, NULL, 0, 0, NULL);
}

static void invalid_qsort(const char *name, void *base, size_t count, size_t width,
                          CMPFN cmp, const int *before, size_t before_count)
{
    struct cmpstate state = {0, 0};
    int err;

    errno = 0;
    pqsort_s(base, count, width, cmp, &state);
    err = errno;
    ok(err == EINVAL, "%s errno=%d\n", name, err);
    ok(state.calls == 0, "%s compare calls=%d\n", name, state.calls);
    if (before)
        ok(!memcmp(base, before, before_count * sizeof(before[0])), "%s modified input\n", name);
}

static void test_qsort(void)
{
    static const int expected[9] = {1, 2, 3, 4, 5, 6, 7, 8, 9};
    static const int unsorted[9] = {9, 1, 8, 2, 7, 3, 6, 4, 5};
    static const int small_expected[4] = {1, 2, 3, 4};
    int small[4] = {4, 2, 3, 1};
    int values[9];
    int one = 4;
    struct cmpstate state = {0, 0};
    int err;

    memcpy(values, unsorted, sizeof(values));
    errno = 7;
    pqsort_s(values, 9, sizeof(values[0]), cmpint, &state);
    err = errno;
    ok(!memcmp(values, expected, sizeof(values)), "qsort-sort order incorrect\n");
    ok(err == 7, "qsort-sort errno=%d\n", err);
    ok(state.calls > 0, "qsort-sort compare calls=%d\n", state.calls);
    ok(state.nullargs == 0, "qsort-sort null compare args=%d\n", state.nullargs);

    memset(&state, 0, sizeof(state));
    errno = 7;
    pqsort_s(small, 4, sizeof(small[0]), cmpint, &state);
    err = errno;
    ok(!memcmp(small, small_expected, sizeof(small)), "qsort-small order incorrect\n");
    ok(err == 7, "qsort-small errno=%d\n", err);
    ok(state.calls == 6, "qsort-small compare calls=%d\n", state.calls);
    ok(state.nullargs == 0, "qsort-small null compare args=%d\n", state.nullargs);

    memset(&state, 0, sizeof(state));
    errno = 7;
    pqsort_s(NULL, 0, sizeof(values[0]), cmpint, &state);
    err = errno;
    ok(err == 7, "qsort-empty-nullbase errno=%d\n", err);
    ok(state.calls == 0, "qsort-empty-nullbase compare calls=%d\n", state.calls);

    memset(&state, 0, sizeof(state));
    errno = 7;
    pqsort_s(&one, 1, sizeof(one), cmpint, &state);
    err = errno;
    ok(err == 7, "qsort-one errno=%d\n", err);
    ok(one == 4, "qsort-one value=%d\n", one);
    ok(state.calls == 0, "qsort-one compare calls=%d\n", state.calls);

    memcpy(values, unsorted, sizeof(values));
    invalid_qsort("qsort-nullbase", NULL, 1, sizeof(values[0]), cmpint, NULL, 0);
    invalid_qsort("qsort-zerowidth", values, 1, 0, cmpint, unsorted, 9);
    invalid_qsort("qsort-nullcompare", values, 1, sizeof(values[0]), NULL, unsorted, 9);
    invalid_qsort("qsort-empty-zerowidth", NULL, 0, 0, cmpint, NULL, 0);
    invalid_qsort("qsort-empty-nullcompare", NULL, 0, sizeof(values[0]), NULL, NULL, 0);
    invalid_qsort("qsort-empty-bothinvalid", NULL, 0, 0, NULL, NULL, 0);
}

static void invalid_lfind(const char *name, const void *key, const void *base,
                          unsigned int *count, size_t width, CMPFN cmp)
{
    struct cmpstate state = {0, 0};
    void *ret;
    int err;

    errno = 0;
    ret = p_lfind_s(key, base, count, width, cmp, &state);
    err = errno;
    ok(ret == NULL, "%s ret=%p\n", name, ret);
    ok(err == EINVAL, "%s errno=%d\n", name, err);
    ok(state.calls == 0, "%s compare calls=%d\n", name, state.calls);
}

static void test_lfind(void)
{
    int values[4] = {5, 7, 7, 9};
    unsigned int count;
    struct cmpstate state = {0, 0};
    int key;
    void *ret;
    int err;

    count = 4;
    key = 7;
    errno = 7;
    ret = p_lfind_s(&key, values, &count, sizeof(values[0]), cmpint, &state);
    err = errno;
    ok(ret == values + 1, "lfind-find ret=%p expected=%p\n", ret, values + 1);
    ok(err == 7, "lfind-find errno=%d\n", err);
    ok(count == 4, "lfind-find count=%u\n", count);
    ok(state.calls == 2, "lfind-find compare calls=%d\n", state.calls);
    ok(state.nullargs == 0, "lfind-find null compare args=%d\n", state.nullargs);

    count = 4;
    key = 8;
    memset(&state, 0, sizeof(state));
    errno = 7;
    ret = p_lfind_s(&key, values, &count, sizeof(values[0]), cmpint, &state);
    err = errno;
    ok(ret == NULL, "lfind-miss ret=%p\n", ret);
    ok(err == 7, "lfind-miss errno=%d\n", err);
    ok(count == 4, "lfind-miss count=%u\n", count);
    ok(state.calls == 4, "lfind-miss compare calls=%d\n", state.calls);

    count = 0;
    memset(&state, 0, sizeof(state));
    errno = 7;
    ret = p_lfind_s(&key, NULL, &count, sizeof(values[0]), cmpint, &state);
    err = errno;
    ok(ret == NULL, "lfind-empty-nullbase ret=%p\n", ret);
    ok(err == 7, "lfind-empty-nullbase errno=%d\n", err);
    ok(state.calls == 0, "lfind-empty-nullbase compare calls=%d\n", state.calls);

    count = 4;
    key = 5;
    errno = 0;
    ret = p_lfind_s(&key, values, &count, sizeof(values[0]), cmpint, NULL);
    err = errno;
    ok(ret == values, "lfind-nullcontext ret=%p expected=%p\n", ret, values);
    ok(err == 0, "lfind-nullcontext errno=%d\n", err);

    count = 4;
    key = 5;
    invalid_lfind("lfind-nullkey", NULL, values, &count, sizeof(values[0]), cmpint);
    invalid_lfind("lfind-nullbase", &key, NULL, &count, sizeof(values[0]), cmpint);
    invalid_lfind("lfind-nullcount", &key, values, NULL, sizeof(values[0]), cmpint);
    invalid_lfind("lfind-zerowidth", &key, values, &count, 0, cmpint);
    invalid_lfind("lfind-nullcompare", &key, values, &count, sizeof(values[0]), NULL);
    count = 0;
    invalid_lfind("lfind-empty-zerowidth", &key, NULL, &count, 0, cmpint);
    invalid_lfind("lfind-empty-nullcompare", &key, NULL, &count, sizeof(values[0]), NULL);
    invalid_lfind("lfind-empty-bothinvalid", &key, NULL, &count, 0, NULL);
}

static void invalid_lsearch(const char *name, const void *key, void *base,
                            unsigned int *count, size_t width, CMPFN cmp)
{
    struct cmpstate state = {0, 0};
    void *ret;
    int err;

    errno = 0;
    ret = p_lsearch_s(key, base, count, width, cmp, &state);
    err = errno;
    ok(ret == NULL, "%s ret=%p\n", name, ret);
    ok(err == EINVAL, "%s errno=%d\n", name, err);
    ok(state.calls == 0, "%s compare calls=%d\n", name, state.calls);
}

static void test_lsearch(void)
{
    int values[8] = {10, 20, 30};
    unsigned int count;
    struct cmpstate state = {0, 0};
    int key;
    void *ret;
    int err;

    count = 3;
    key = 20;
    errno = 7;
    ret = p_lsearch_s(&key, values, &count, sizeof(values[0]), cmpint, &state);
    err = errno;
    ok(ret == values + 1, "lsearch-find ret=%p expected=%p\n", ret, values + 1);
    ok(err == 7, "lsearch-find errno=%d\n", err);
    ok(count == 3, "lsearch-find count=%u\n", count);
    ok(values[3] == 0, "lsearch-find appended=%d\n", values[3]);
    ok(state.calls == 2, "lsearch-find compare calls=%d\n", state.calls);

    count = 3;
    key = 40;
    memset(&state, 0, sizeof(state));
    errno = 7;
    ret = p_lsearch_s(&key, values, &count, sizeof(values[0]), cmpint, &state);
    err = errno;
    ok(ret == values + 3, "lsearch-append ret=%p expected=%p\n", ret, values + 3);
    ok(err == 7, "lsearch-append errno=%d\n", err);
    ok(count == 4, "lsearch-append count=%u\n", count);
    ok(values[3] == 40, "lsearch-append value=%d\n", values[3]);
    ok(state.calls == 3, "lsearch-append compare calls=%d\n", state.calls);

    memset(values, 0, sizeof(values));
    count = 0;
    key = 77;
    memset(&state, 0, sizeof(state));
    errno = 7;
    ret = p_lsearch_s(&key, values, &count, sizeof(values[0]), cmpint, &state);
    err = errno;
    ok(ret == values, "lsearch-empty ret=%p expected=%p\n", ret, values);
    ok(err == 7, "lsearch-empty errno=%d\n", err);
    ok(count == 1, "lsearch-empty count=%u\n", count);
    ok(values[0] == 77, "lsearch-empty value=%d\n", values[0]);
    ok(state.calls == 0, "lsearch-empty compare calls=%d\n", state.calls);

    count = 1;
    key = 77;
    errno = 0;
    ret = p_lsearch_s(&key, values, &count, sizeof(values[0]), cmpint, NULL);
    err = errno;
    ok(ret == values, "lsearch-nullcontext ret=%p expected=%p\n", ret, values);
    ok(err == 0, "lsearch-nullcontext errno=%d\n", err);

    count = 1;
    invalid_lsearch("lsearch-nullkey", NULL, values, &count, sizeof(values[0]), cmpint);
    invalid_lsearch("lsearch-nullbase", &key, NULL, &count, sizeof(values[0]), cmpint);
    invalid_lsearch("lsearch-nullcount", &key, values, NULL, sizeof(values[0]), cmpint);
    invalid_lsearch("lsearch-zerowidth", &key, values, &count, 0, cmpint);
    invalid_lsearch("lsearch-nullcompare", &key, values, &count, sizeof(values[0]), NULL);
    count = 0;
    invalid_lsearch("lsearch-empty-nullbase", &key, NULL, &count, sizeof(values[0]), cmpint);
    invalid_lsearch("lsearch-zero-zerowidth", &key, values, &count, 0, cmpint);
    invalid_lsearch("lsearch-zero-nullcompare", &key, values, &count, sizeof(values[0]), NULL);
    invalid_lsearch("lsearch-zero-bothinvalid", &key, values, &count, 0, NULL);
}

START_TEST(secure_search)
{
    if (!load())
    {
        skip("secure search exports missing\n");
        return;
    }

    test_bsearch();
    test_qsort();
    test_lfind();
    if (p_lsearch_s)
        test_lsearch();
    else
        skip("_lsearch_s missing\n");
}
