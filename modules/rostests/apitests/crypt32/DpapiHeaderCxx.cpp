/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that C++ programs get the data protection functions from dpapi.h
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define WIN32_LEAN_AND_MEAN
#include <apitest.h>
#include <dpapi.h>

START_TEST(DpapiHeaderCxx)
{
    BYTE Secret[] = "LiberNT";
    DATA_BLOB Plain = { sizeof(Secret), Secret }, Protected = { 0 }, Output = { 0 };
    BOOL Success;

    Success = CryptProtectData(&Plain, L"dpapi.h", NULL, NULL, NULL, CRYPTPROTECT_UI_FORBIDDEN, &Protected);
    ok(Success, "CryptProtectData failed: %lu\n", GetLastError());
    if (!Success)
        return;
    Success = CryptUnprotectData(&Protected, NULL, NULL, NULL, NULL, CRYPTPROTECT_UI_FORBIDDEN, &Output);
    ok(Success, "CryptUnprotectData failed: %lu\n", GetLastError());
    if (Success)
    {
        ok(Output.cbData == sizeof(Secret) && !memcmp(Output.pbData, Secret, sizeof(Secret)), "the data has changed\n");
        LocalFree(Output.pbData);
    }
    LocalFree(Protected.pbData);
}
