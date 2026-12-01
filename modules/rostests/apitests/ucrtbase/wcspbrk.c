/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Test first matching wide string character
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <wchar.h>

START_TEST(wcspbrk)
{
    static const wchar_t Text[] = { L'a', L'b', 0x0100, L'c', 0, L'z', 0 };
    typedef wchar_t *(__cdecl *FindFn)(const wchar_t *, const wchar_t *);
    FindFn Find = (FindFn)GetProcAddress(GetModuleHandleW(L"ucrtbase.dll"), "wcspbrk");

    ok(Find != NULL, "wcspbrk export is missing\n");
    if (!Find)
        return;

    ok_ptr(Find(Text, L"ca"), Text);
    ok_ptr(Find(Text, L"cb"), Text + 1);
    ok_ptr(Find(Text, L"c\x0100"), Text + 2);
    ok_ptr(Find(Text, L"c"), Text + 3);
    ok_ptr(Find(Text, L"z"), NULL);
    ok_ptr(Find(Text, L""), NULL);
    ok_ptr(Find(L"", L"a"), NULL);
}
