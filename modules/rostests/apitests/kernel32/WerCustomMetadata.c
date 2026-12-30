/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test WerRegisterCustomMetadata and WerUnregisterCustomMetadata
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

typedef HRESULT (WINAPI *FN_REGISTER)(PCWSTR, PCWSTR);
typedef HRESULT (WINAPI *FN_UNREGISTER)(PCWSTR);

static FN_REGISTER pRegister;
static FN_UNREGISTER pUnregister;

static void Check(PCWSTR Key, PCWSTR Value, HRESULT Expected, int Line)
{
    HRESULT hr = pRegister(Key, Value);

    ok_(__FILE__, Line)(hr == Expected, "register %s returned %#lx, expected %#lx\n", wine_dbgstr_w(Key), hr, Expected);
}

#define CHECK_REGISTER(Key, Value, Expected) Check(Key, Value, Expected, __LINE__)

START_TEST(WerCustomMetadata)
{
    const HRESULT NotFound = HRESULT_FROM_WIN32(ERROR_NOT_FOUND);
    const HRESULT Full = HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER);
    HMODULE Kernel32 = GetModuleHandleW(L"kernel32.dll");
    WCHAR Text[129], Key[3] = L"n0";
    int i;

    pRegister = (FN_REGISTER)GetProcAddress(Kernel32, "WerRegisterCustomMetadata");
    pUnregister = (FN_UNREGISTER)GetProcAddress(Kernel32, "WerUnregisterCustomMetadata");
    ok(pRegister && pUnregister, "The functions are missing\n");
    if (!pRegister || !pUnregister)
        return;

    CHECK_REGISTER(NULL, L"v", E_INVALIDARG);
    CHECK_REGISTER(L"k", NULL, E_INVALIDARG);
    CHECK_REGISTER(L"", L"v", E_INVALIDARG);
    CHECK_REGISTER(L"1a", L"v", E_INVALIDARG);
    CHECK_REGISTER(L".a", L"v", E_INVALIDARG);
    CHECK_REGISTER(L"-a", L"v", E_INVALIDARG);
    CHECK_REGISTER(L"a b", L"v", E_INVALIDARG);
    CHECK_REGISTER(L"a<b", L"v", E_INVALIDARG);
    CHECK_REGISTER(L"a\x110", L"v", E_INVALIDARG);
    CHECK_REGISTER(L"k", L"a\nb", E_INVALIDARG);
    CHECK_REGISTER(L"k", L"\x110", E_INVALIDARG);
    ok(pUnregister(NULL) == E_INVALIDARG, "unregister NULL was accepted\n");
    ok(pUnregister(L"") == NotFound, "unregister of an empty key was accepted\n");
    ok(pUnregister(L"never") == NotFound, "unregister of an unknown key was accepted\n");

    CHECK_REGISTER(L"xml", L"v", E_INVALIDARG);
    CHECK_REGISTER(L"XmL", L"v", E_INVALIDARG);
    CHECK_REGISTER(L"XmlKey", L"v", E_INVALIDARG);
    ok(pUnregister(L"xml") == NotFound, "unregister of xml was accepted\n");
    ok(pUnregister(L"XmlKey") == NotFound, "unregister of XmlKey was accepted\n");
    CHECK_REGISTER(L"axml", L"v", S_OK);
    ok(pUnregister(L"axml") == S_OK, "unregister of axml failed\n");
    CHECK_REGISTER(L"xm", L"v", S_OK);
    ok(pUnregister(L"xm") == S_OK, "unregister of xm failed\n");
    CHECK_REGISTER(L"xmm", L"v", S_OK);
    ok(pUnregister(L"xmm") == S_OK, "unregister of xmm failed\n");
    CHECK_REGISTER(L"_xml", L"v", S_OK);
    ok(pUnregister(L"_xml") == S_OK, "unregister of _xml failed\n");

    for (i = 0; i < 128; i++)
        Text[i] = L'k';
    Text[64] = 0;
    CHECK_REGISTER(Text, L"v", E_INVALIDARG);
    Text[63] = 0;
    CHECK_REGISTER(Text, L"v", S_OK);
    ok(pUnregister(Text) == S_OK, "unregister of the longest key failed\n");
    Text[63] = L'k';
    Text[64] = L'k';
    Text[128] = 0;
    CHECK_REGISTER(L"k", Text, E_INVALIDARG);
    Text[127] = 0;
    CHECK_REGISTER(L"k", Text, S_OK);
    CHECK_REGISTER(L"k", L"", S_OK);
    CHECK_REGISTER(L"_a.b-1", L" a<b&c~", S_OK);
    ok(pUnregister(L"k") == S_OK, "unregister failed\n");
    ok(pUnregister(L"k") == NotFound, "the key was still registered\n");
    ok(pUnregister(L"_a.b-1") == S_OK, "unregister failed\n");

    for (i = 0; i < 8; i++)
    {
        Key[1] = L'0' + i;
        CHECK_REGISTER(Key, L"v", S_OK);
    }
    CHECK_REGISTER(L"n8", L"v", Full);
    CHECK_REGISTER(L"N0", L"v", Full);
    CHECK_REGISTER(L"n0", L"other", S_OK);
    CHECK_REGISTER(L"1", L"v", E_INVALIDARG);
    ok(pUnregister(L"N1") == NotFound, "keys were compared without case\n");
    for (i = 0; i < 8; i++)
    {
        Key[1] = L'0' + i;
        ok(pUnregister(Key) == S_OK, "unregister %d failed\n", i);
    }
}
