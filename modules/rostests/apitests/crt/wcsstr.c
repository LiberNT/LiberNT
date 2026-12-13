/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Tests for wcsstr
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */

#include <apitest.h>

#include <wchar.h>

typedef wchar_t *(__cdecl *PFN_wcsstr)(const wchar_t *str, const wchar_t *sub);
static PFN_wcsstr p_wcsstr;

static BOOL Init(void)
{
    HMODULE hdll = LoadLibraryA(TEST_DLL_NAME);
    p_wcsstr = (PFN_wcsstr)GetProcAddress(hdll, "wcsstr");
    ok(p_wcsstr != NULL, "Failed to load wcsstr from %s\n", TEST_DLL_NAME);
    return (p_wcsstr != NULL);
}

START_TEST(wcsstr)
{
    static const wchar_t empty[] = L"";
    static const wchar_t abcabc[] = L"abcabc";
    wchar_t *ret;

#ifdef TEST_STATIC_CRT
    p_wcsstr = wcsstr;
#else
    if (!Init())
    {
        skip("Skipping tests, because wcsstr is not available\n");
        return;
    }
#endif

    ret = p_wcsstr(abcabc, empty);
    ok(ret == (wchar_t *)abcabc, "ret = %p, expected %p\n", ret, abcabc);

    ret = p_wcsstr(empty, empty);
    ok(ret == (wchar_t *)empty, "ret = %p, expected %p\n", ret, empty);

    ret = p_wcsstr(empty, L"a");
    ok(ret == NULL, "ret = %p, expected NULL\n", ret);

    ret = p_wcsstr(abcabc, L"abc");
    ok(ret == (wchar_t *)abcabc, "ret = %p, expected %p\n", ret, abcabc);

    ret = p_wcsstr(abcabc, L"bc");
    ok(ret == (wchar_t *)(abcabc + 1), "ret = %p, expected %p\n", ret, abcabc + 1);

    ret = p_wcsstr(abcabc, L"cabc");
    ok(ret == (wchar_t *)(abcabc + 2), "ret = %p, expected %p\n", ret, abcabc + 2);

    ret = p_wcsstr(abcabc, L"abcabc");
    ok(ret == (wchar_t *)abcabc, "ret = %p, expected %p\n", ret, abcabc);

    ret = p_wcsstr(abcabc, L"abd");
    ok(ret == NULL, "ret = %p, expected NULL\n", ret);

    ret = p_wcsstr(abcabc, L"abcabcd");
    ok(ret == NULL, "ret = %p, expected NULL\n", ret);
}
