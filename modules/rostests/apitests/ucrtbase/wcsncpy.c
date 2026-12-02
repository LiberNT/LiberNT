/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Cover bounded wcsncpy copies
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <wchar.h>

START_TEST(wcsncpy)
{
    typedef wchar_t *(__cdecl *CopyFn)(wchar_t *, const wchar_t *, size_t);
    CopyFn Copy = (CopyFn)GetProcAddress(GetModuleHandleW(L"ucrtbase.dll"), "wcsncpy");
    static const wchar_t Initial[] = { L'?', L'?', L'?', L'?', L'?' };
    static const wchar_t Source[] = { 0x8000, L'X', 0 };
    static const wchar_t Truncated[] = { L'?', 0x8000, L'?', L'?', L'?' };
    static const wchar_t Exact[] = { L'?', 0x8000, L'X', L'?', L'?' };
    static const wchar_t Padded[] = { L'?', 0x8000, L'X', 0, 0 };
    static const wchar_t Empty[] = { L'?', 0, 0, L'?', L'?' };
    wchar_t Buffer[ARRAYSIZE(Initial)];

    ok(Copy != NULL, "wcsncpy export is missing\n");
    if (!Copy)
        return;

    memcpy(Buffer, Initial, sizeof(Buffer));
    ok_ptr(Copy(Buffer + 1, Source, 0), Buffer + 1);
    ok(!memcmp(Buffer, Initial, sizeof(Buffer)), "Zero count wrote to the destination\n");

    ok_ptr(Copy(Buffer + 1, Source, 1), Buffer + 1);
    ok(!memcmp(Buffer, Truncated, sizeof(Buffer)), "Truncation changed bytes outside the requested range\n");

    memcpy(Buffer, Initial, sizeof(Buffer));
    ok_ptr(Copy(Buffer + 1, Source, 2), Buffer + 1);
    ok(!memcmp(Buffer, Exact, sizeof(Buffer)), "An exact count did not leave the next unit untouched\n");

    memcpy(Buffer, Initial, sizeof(Buffer));
    ok_ptr(Copy(Buffer + 1, Source, 4), Buffer + 1);
    ok(!memcmp(Buffer, Padded, sizeof(Buffer)), "A short source did not pad the remaining units with nulls\n");

    memcpy(Buffer, Initial, sizeof(Buffer));
    ok_ptr(Copy(Buffer + 1, L"", 2), Buffer + 1);
    ok(!memcmp(Buffer, Empty, sizeof(Buffer)), "An empty source did not clear exactly two units\n");
}
