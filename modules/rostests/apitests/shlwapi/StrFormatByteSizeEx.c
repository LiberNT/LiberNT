/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check StrFormatByteSizeEx behavior
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <shlwapi.h>

START_TEST(StrFormatByteSizeEx)
{
    const SFBS_FLAGS roundFlag = SFBS_FLAGS_ROUND_TO_NEAREST_DISPLAYED_DIGIT;
    const SFBS_FLAGS truncateFlag = SFBS_FLAGS_TRUNCATE_UNDISPLAYED_DECIMAL_DIGITS;
    WCHAR rounded[32] = {0}, truncated[32] = {0}, output[32] = {0};

    HRESULT roundResult = StrFormatByteSizeEx(1535, roundFlag, rounded, ARRAYSIZE(rounded));
    HRESULT truncateResult = StrFormatByteSizeEx(1535, truncateFlag, truncated, ARRAYSIZE(truncated));
    ok_hex(roundResult, S_OK);
    ok_hex(truncateResult, S_OK);
    if (FAILED(roundResult) || FAILED(truncateResult))
        return;

    ok(lstrcmpW(rounded, truncated) != 0, "rounding and truncation gave the same result\n");
    UINT size = lstrlenW(rounded) + 1;
    ok(size > 1 && size < ARRAYSIZE(output), "unexpected length %u\n", size);
    if (size <= 1 || size >= ARRAYSIZE(output))
        return;

    output[size] = L'!';
    HRESULT result = StrFormatByteSizeEx(1535, roundFlag, output, size);
    ok_hex(result, S_OK);
    ok(!memcmp(output, rounded, size * sizeof(output[0])), "exact-size output differs\n");
    ok(output[size] == L'!', "exact-size output touched the guard\n");
}
