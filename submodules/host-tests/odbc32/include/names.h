/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The wide string functions of the host library expect another character size
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <stddef.h>
#include <wchar.h>

size_t TestLength(const wchar_t *Text);
size_t TestLengthLimited(const wchar_t *Text, size_t Limit);
wchar_t *TestCopy(wchar_t *Target, const wchar_t *Source);
wchar_t *TestFind(const wchar_t *Text, wchar_t Character);
int TestCompare(const wchar_t *First, const wchar_t *Second);
int TestCompareLimited(const wchar_t *First, const wchar_t *Second, size_t Count);
int TestCompareNoCase(const wchar_t *First, const wchar_t *Second);
int TestCompareNoCaseLimited(const wchar_t *First, const wchar_t *Second, size_t Count);
int _wtoi(const wchar_t *Text);

#define wcslen TestLength
#define wcsnlen TestLengthLimited
#define wcscpy TestCopy
#define wcschr TestFind
#define wcscmp TestCompare
#define wcsncmp TestCompareLimited
#define wcsicmp TestCompareNoCase
#define _wcsicmp TestCompareNoCase
#define wcsnicmp TestCompareNoCaseLimited
#define _wcsnicmp TestCompareNoCaseLimited
