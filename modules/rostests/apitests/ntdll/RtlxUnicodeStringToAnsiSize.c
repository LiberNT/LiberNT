/*
 * PROJECT:     ReactOS API tests
 * LICENSE:     0BSD (https://spdx.org/licenses/0BSD)
 * PURPOSE:     Test for RtlxUnicodeStringToAnsiSize
 * COPYRIGHT:   Copyright 2021 Jérôme Gardou <jerome.gardou@reactos.org>
 */

#include "precomp.h"

static const struct
{
    ULONG AnsiCp;
    ULONG OemCp;
    PCWSTR Str;
} TestData[] =
{
    { 1252, 932, L"\u30c7\u30b9\u30af\u30c8\u30c3\u30d7" }, /* "Desktop" in Japanese */
    { 932, 1252, L"\u30c7\u30b9\u30af\u30c8\u30c3\u30d7" }, /* "Desktop" in Japanese */
};

START_TEST(RtlxUnicodeStringToAnsiSize)
{
    for (int i = 0; i < _countof(TestData); i++)
    {
        WCHAR Decoded[2] = {0};
        UNICODE_STRING Ustr;
        ULONG Bytes = 0, Expected, Length;
        NTSTATUS Status;

        SetupLocale(TestData[i].AnsiCp, TestData[i].OemCp, -1);
        RtlInitUnicodeString(&Ustr, TestData[i].Str);
        Status = RtlMultiByteToUnicodeN(Decoded, sizeof(Decoded), &Bytes, "\x83\x66", 2);
        ok_ntstatus(Status, STATUS_SUCCESS);
        Expected = Bytes == sizeof(WCHAR) && Decoded[0] == Ustr.Buffer[0] ? 13 : 7;
        Length = RtlxUnicodeStringToAnsiSize(&Ustr);
        ok(Length == Expected, "Test %u decoded 8366 as %04x, expected %lu bytes, got %lu\n",
           i, Decoded[0], Expected, Length);
    }
}
