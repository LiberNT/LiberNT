/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Exercise independent wcstok_s contexts
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <wchar.h>

START_TEST(wcstok_s)
{
    typedef wchar_t *(__cdecl *TokenFn)(wchar_t *, const wchar_t *, wchar_t **);
    TokenFn Token = (TokenFn)GetProcAddress(GetModuleHandleW(L"ucrtbase.dll"), "wcstok_s");
    wchar_t First[] = { L';', L';', 0x03b1, L',', 0x03b2, L';', L';', 0x03b3, L':', 0x03b4, 0 };
    wchar_t Second[] = L"left|right";
    wchar_t *FirstContext = NULL;
    wchar_t *SecondContext = NULL;

    ok(Token != NULL, "wcstok_s export is missing\n");
    if (!Token)
        return;

    ok_ptr(Token(First, L";,", &FirstContext), First + 2);
    ok_int(First[3], 0);
    ok_ptr(Token(Second, L"|", &SecondContext), Second);
    ok_int(Second[4], 0);
    ok_ptr(Token(NULL, L";", &FirstContext), First + 4);
    ok_int(First[5], 0);
    ok_ptr(Token(NULL, L"|", &SecondContext), Second + 5);
    ok_ptr(Token(NULL, L";:", &FirstContext), First + 7);
    ok_int(First[8], 0);
    ok_ptr(Token(NULL, L";:", &FirstContext), First + 9);
    ok_ptr(Token(NULL, L";:", &FirstContext), NULL);
    ok_ptr(Token(NULL, L"|", &SecondContext), NULL);
}
