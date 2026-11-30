/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Tests for _strnset
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */

#include <apitest.h>

#include <string.h>

typedef char *(__cdecl *PFN_strnset)(char *str, int value, size_t len);
static PFN_strnset p_strnset;

static BOOL Init(void)
{
    HMODULE hdll = LoadLibraryA(TEST_DLL_NAME);
    p_strnset = (PFN_strnset)GetProcAddress(hdll, "_strnset");
    ok(p_strnset != NULL, "Failed to load _strnset from %s\n", TEST_DLL_NAME);
    return (p_strnset != NULL);
}

START_TEST(_strnset)
{
    char buf[8];
    char *ret;

#ifdef TEST_STATIC_CRT
    p_strnset = _strnset;
#else
    if (!Init())
    {
        skip("Skipping tests, because _strnset is not available\n");
        return;
    }
#endif

    memcpy(buf, "abc\0!!!!", sizeof(buf));
    ret = p_strnset(buf, 'x', 0);
    ok(ret == buf, "ret = %p, expected %p\n", ret, buf);
    ok(!memcmp(buf, "abc\0!!!!", sizeof(buf)), "buf = %.8s\n", buf);

    memcpy(buf, "abc\0!!!!", sizeof(buf));
    ret = p_strnset(buf, 'x', 2);
    ok(ret == buf, "ret = %p, expected %p\n", ret, buf);
    ok(!memcmp(buf, "xxc\0!!!!", sizeof(buf)), "buf = %.8s\n", buf);

    memcpy(buf, "abc\0!!!!", sizeof(buf));
    ret = p_strnset(buf, 'x', 3);
    ok(ret == buf, "ret = %p, expected %p\n", ret, buf);
    ok(!memcmp(buf, "xxx\0!!!!", sizeof(buf)), "buf = %.8s\n", buf);

    memcpy(buf, "abc\0!!!!", sizeof(buf));
    ret = p_strnset(buf, 'x', sizeof(buf));
    ok(ret == buf, "ret = %p, expected %p\n", ret, buf);
    ok(!memcmp(buf, "xxx\0!!!!", sizeof(buf)), "buf = %.8s\n", buf);

    memcpy(buf, "\0!!!!!!", sizeof(buf));
    ret = p_strnset(buf, 'x', 3);
    ok(ret == buf, "ret = %p, expected %p\n", ret, buf);
    ok(!memcmp(buf, "\0!!!!!!", sizeof(buf)), "buf = %.8s\n", buf);
}
