/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Tests which normalization forms exist and how the others fail
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

typedef NTSTATUS (NTAPI *FN_IS_NORMALIZED)(ULONG, PCWSTR, LONG, PBOOLEAN);
typedef NTSTATUS (NTAPI *FN_NORMALIZE)(ULONG, PCWSTR, LONG, PWSTR, PLONG);

START_TEST(NormalizationForms)
{
    static const struct
    {
        ULONG Form;
        NTSTATUS Status;
    } Forms[] =
    {
        { 0xffffffff, STATUS_OBJECT_NAME_NOT_FOUND }, { 0, STATUS_INVALID_PARAMETER },
        { 1, STATUS_SUCCESS }, { 2, STATUS_SUCCESS }, { 3, STATUS_OBJECT_NAME_NOT_FOUND },
        { 4, STATUS_OBJECT_NAME_NOT_FOUND }, { 5, STATUS_SUCCESS }, { 6, STATUS_SUCCESS },
        { 7, STATUS_OBJECT_NAME_NOT_FOUND }, { 8, STATUS_OBJECT_NAME_NOT_FOUND },
        { 11, STATUS_OBJECT_NAME_NOT_FOUND }, { 12, STATUS_OBJECT_NAME_NOT_FOUND }, { 13, STATUS_SUCCESS },
        { 14, STATUS_OBJECT_NAME_NOT_FOUND }, { 16, STATUS_OBJECT_NAME_NOT_FOUND },
        { 255, STATUS_OBJECT_NAME_NOT_FOUND }, { 256, STATUS_OBJECT_NAME_NOT_FOUND },
        { 257, STATUS_SUCCESS }, { 269, STATUS_SUCCESS },
    };
    HMODULE Ntdll = GetModuleHandleW(L"ntdll.dll");
    FN_IS_NORMALIZED IsNormalized = (FN_IS_NORMALIZED)GetProcAddress(Ntdll, "RtlIsNormalizedString");
    FN_NORMALIZE Normalize = (FN_NORMALIZE)GetProcAddress(Ntdll, "RtlNormalizeString");
    WCHAR Buffer[10];
    BOOLEAN Result;
    ULONG i;
    LONG Length;

    for (i = 0; i < ARRAYSIZE(Forms); i++)
    {
        BOOL Valid = NT_SUCCESS(Forms[i].Status);

        winetest_push_context("form %lu", Forms[i].Form);
        Result = FALSE;
        ok_ntstatus(IsNormalized(Forms[i].Form, L"abc", 3, &Result), Forms[i].Status);
        ok_int(Result, Valid);
        Length = ARRAYSIZE(Buffer);
        ok_ntstatus(Normalize(Forms[i].Form, L"abc", 3, Buffer, &Length), Forms[i].Status);

        SetLastError(0xdeadbeef);
        ok_int(IsNormalizedString(Forms[i].Form, L"abc", 3), Valid);
        ok_err(Valid ? 0xdeadbeef : ERROR_INVALID_PARAMETER);
        SetLastError(0xdeadbeef);
        ok_int(NormalizeString(Forms[i].Form, L"abc", 3, Buffer, ARRAYSIZE(Buffer)), Valid ? 3 : 0);
        ok_err(Valid ? ERROR_SUCCESS : ERROR_INVALID_PARAMETER);
        SetLastError(0xdeadbeef);
        ok_int(NormalizeString(Forms[i].Form, L"abc", 3, NULL, 0) > 0, Valid);
        ok_err(Valid ? ERROR_SUCCESS : ERROR_INVALID_PARAMETER);
        winetest_pop_context();
    }
}
