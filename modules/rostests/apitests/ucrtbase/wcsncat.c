/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Cover bounded wcsncat appends
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <wchar.h>

START_TEST(wcsncat)
{
    typedef wchar_t *(__cdecl *ConcatFn)(wchar_t *, const wchar_t *, size_t);
    ConcatFn Concat = (ConcatFn)GetProcAddress(GetModuleHandleW(L"ucrtbase.dll"), "wcsncat");
    static const wchar_t Initial[] = { L'a', L'b', 0, L'?', L'?', L'?', L'?', L'?' };
    static const wchar_t Source[] = { 0x8000, L'X', L'Y', 0 };
    static const wchar_t Truncated[] = { L'a', L'b', 0x8000, 0, L'?', L'?', L'?', L'?' };
    static const wchar_t Exact[] = { L'a', L'b', 0x8000, L'X', L'Y', 0, L'?', L'?' };
    static const wchar_t Short[] = { L'a', L'b', L'Z', 0, L'?', L'?', L'?', L'?' };
    wchar_t Buffer[ARRAYSIZE(Initial)];

    ok(Concat != NULL, "wcsncat export is missing\n");
    if (!Concat)
        return;

    memcpy(Buffer, Initial, sizeof(Buffer));
    ok_ptr(Concat(Buffer, Source, 0), Buffer);
    ok(!memcmp(Buffer, Initial, sizeof(Buffer)), "Zero count changed the destination\n");

    ok_ptr(Concat(Buffer, Source, 1), Buffer);
    ok(!memcmp(Buffer, Truncated, sizeof(Buffer)), "A truncated append did not write exactly one unit and a terminator\n");

    memcpy(Buffer, Initial, sizeof(Buffer));
    ok_ptr(Concat(Buffer, Source, 3), Buffer);
    ok(!memcmp(Buffer, Exact, sizeof(Buffer)), "The exact append did not preserve the units beyond the terminator\n");

    memcpy(Buffer, Initial, sizeof(Buffer));
    ok_ptr(Concat(Buffer, L"Z", 4), Buffer);
    ok(!memcmp(Buffer, Short, sizeof(Buffer)), "A shorter source changed the units beyond the terminator\n");

    memcpy(Buffer, Initial, sizeof(Buffer));
    ok_ptr(Concat(Buffer, L"", 3), Buffer);
    ok(!memcmp(Buffer, Initial, sizeof(Buffer)), "An empty source changed the destination\n");
}
