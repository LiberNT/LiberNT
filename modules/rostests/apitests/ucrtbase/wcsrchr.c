/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Cover wcsrchr last matches and the terminator
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <wchar.h>

START_TEST(wcsrchr)
{
    static const wchar_t Text[] = { L'a', L'b', 0x0161, L'a', L'b', 0, L'z', 0 };
    static const wchar_t Empty[] = L"";
    typedef wchar_t *(__cdecl *FindFn)(const wchar_t *, wchar_t);
    FindFn Find = (FindFn)GetProcAddress(GetModuleHandleW(L"ucrtbase.dll"), "wcsrchr");

    ok(Find != NULL, "wcsrchr export is missing\n");
    if (!Find)
        return;

    ok_ptr(Find(Text, L'a'), Text + 3);
    ok_ptr(Find(Text, L'b'), Text + 4);
    ok_ptr(Find(Text, 0x0161), Text + 2);
    ok_ptr(Find(Text, L'\0'), Text + 5);
    ok_ptr(Find(Text, L'z'), NULL);
    ok_ptr(Find(Empty, L'\0'), Empty);
    ok_ptr(Find(Empty, L'a'), NULL);
}
