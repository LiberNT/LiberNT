/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Shared inputs for wide case-insensitive comparison tests
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

static const wchar_t WccEmpty[] = L"";
static const wchar_t WccAbcLower[] = L"abc";
static const wchar_t WccAbcMixed[] = L"aBc";
static const wchar_t WccAbdLower[] = L"abd";
static const wchar_t WccAbcdLower[] = L"abcd";
static const wchar_t WccALower[] = L"a";
static const wchar_t WccZUpper[] = L"Z";
static const wchar_t WccZLower[] = L"z";
static const wchar_t WccAUpper[] = L"A";
static const wchar_t WccAccentUpper[] = {0x00c4, 0x0062, 0x0063, 0};
static const wchar_t WccAccentLower[] = {0x00e4, 0x0062, 0x0063, 0};
static const wchar_t WccAccentPlain[] = {0x0061, 0x0062, 0x0063, 0};
static const wchar_t WccCyrillicUpper[] = {0x0414, 0x0430, 0};
static const wchar_t WccCyrillicLower[] = {0x0434, 0x0430, 0};
static const wchar_t WccSigmaUpper[] = {0x03a3, 0};
static const wchar_t WccSigmaLower[] = {0x03c3, 0};
static const wchar_t WccSigmaFinal[] = {0x03c2, 0};
static const wchar_t WccIUpper[] = {0x0049, 0};
static const wchar_t WccILower[] = {0x0069, 0};
static const wchar_t WccDotlessLower[] = {0x0131, 0};
static const wchar_t WccDottedUpper[] = {0x0130, 0};

static const wchar_t *const WccInputs[] =
{
    WccEmpty, WccAbcLower, WccAbcMixed, WccAbdLower, WccAbcdLower,
    WccALower, WccZUpper, WccZLower, WccAUpper, WccAccentUpper,
    WccAccentLower, WccAccentPlain, WccCyrillicUpper, WccCyrillicLower,
    WccSigmaUpper, WccSigmaLower, WccSigmaFinal, WccIUpper, WccILower,
    WccDotlessLower, WccDottedUpper
};
