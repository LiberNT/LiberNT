/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test for the code page functions
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define KEPT 0xdead

static void
CheckInvalid(UINT CodePage)
{
    CPINFOEXW Info;
    CPINFO Short;

    SetLastError(KEPT);
    ok(!IsValidCodePage(CodePage), "%u is valid\n", CodePage);
    ok(GetLastError() == KEPT, "%u: IsValidCodePage set error %lu\n", CodePage, GetLastError());
    SetLastError(KEPT);
    ok(!GetCPInfo(CodePage, &Short), "%u: GetCPInfo worked\n", CodePage);
    ok(GetLastError() == ERROR_INVALID_PARAMETER, "%u: GetCPInfo set error %lu\n", CodePage, GetLastError());
    SetLastError(KEPT);
    ok(!GetCPInfoExW(CodePage, 0, &Info), "%u: GetCPInfoExW worked\n", CodePage);
    ok(GetLastError() == ERROR_INVALID_PARAMETER, "%u: GetCPInfoExW set error %lu\n", CodePage, GetLastError());
    SetLastError(KEPT);
    ok(!IsDBCSLeadByteEx(CodePage, 0x81), "%u: a lead byte\n", CodePage);
    ok(GetLastError() == ERROR_INVALID_PARAMETER, "%u: IsDBCSLeadByteEx set error %lu\n", CodePage, GetLastError());
}

static void
CheckValid(UINT CodePage, UINT Size, BYTE Default, WCHAR UnicodeDefault, PCSTR Name, BOOL Lead)
{
    CPINFOEXW Wide;
    CPINFOEXA Ansi;
    CPINFO Short;
    CHAR NameA[MAX_PATH];

    SetLastError(KEPT);
    ok(IsValidCodePage(CodePage), "%u is not valid\n", CodePage);
    ok(GetLastError() == KEPT, "%u: IsValidCodePage set error %lu\n", CodePage, GetLastError());
    ok(GetCPInfo(CodePage, &Short), "%u: error %lu\n", CodePage, GetLastError());
    ok(GetLastError() == KEPT, "%u: GetCPInfo set error %lu\n", CodePage, GetLastError());
    ok(Short.MaxCharSize == Size, "%u: size %u\n", CodePage, Short.MaxCharSize);
    ok(Short.DefaultChar[0] == Default && !Short.DefaultChar[1], "%u: default %02x %02x\n", CodePage, Short.DefaultChar[0], Short.DefaultChar[1]);
    ok(GetCPInfoExW(CodePage, 0, &Wide), "%u: error %lu\n", CodePage, GetLastError());
    ok(!memcmp(&Wide, &Short, FIELD_OFFSET(CPINFO, LeadByte) + sizeof(Short.LeadByte)), "%u: the start differs\n", CodePage);
    ok(Wide.CodePage == CodePage, "%u: code page %u\n", CodePage, Wide.CodePage);
    ok(Wide.UnicodeDefaultChar == UnicodeDefault, "%u: Unicode default %04x\n", CodePage, Wide.UnicodeDefaultChar);
    WideCharToMultiByte(CP_ACP, 0, Wide.CodePageName, -1, NameA, sizeof(NameA), NULL, NULL);
    ok(!strcmp(NameA, Name), "%u: name %s\n", CodePage, NameA);
    ok(GetCPInfoExA(CodePage, 0, &Ansi), "%u: error %lu\n", CodePage, GetLastError());
    ok(!memcmp(&Wide, &Ansi, FIELD_OFFSET(CPINFOEXA, CodePageName)), "%u: the start differs\n", CodePage);
    ok(!strcmp(Ansi.CodePageName, Name), "%u: ANSI name %s\n", CodePage, Ansi.CodePageName);
    ok(!IsDBCSLeadByteEx(CodePage, 0x41), "%u: 41 is a lead byte\n", CodePage);
    ok(!IsDBCSLeadByteEx(CodePage, 0x85) == !Lead, "%u: 85 as lead byte\n", CodePage);
}

START_TEST(CodePageInfo)
{
    static const UINT Special[] = { CP_ACP, CP_OEMCP, CP_MACCP, CP_THREAD_ACP };
    CPINFOEXW Info;
    CPINFO Short;
    ULONG i;

    CheckInvalid(4);
    CheckInvalid(42);
    CheckInvalid(951);
    CheckInvalid(1200);
    CheckInvalid(65002);
    CheckInvalid(0x10000 + 1252);
    CheckInvalid(~0u);

    CheckValid(37, 1, 0x6F, '?', "37    (IBM EBCDIC - U.S./Canada)", FALSE);
    CheckValid(437, 1, '?', '?', "437   (OEM - United States)", FALSE);
    CheckValid(932, 2, '?', 0x30FB, "932   (ANSI/OEM - Japanese Shift-JIS)", TRUE);
    CheckValid(1252, 1, '?', '?', "1252  (ANSI - Latin I)", FALSE);
    CheckValid(CP_UTF7, 5, '?', 0xFFFD, "65000 (UTF-7)", FALSE);
    CheckValid(CP_UTF8, 4, '?', 0xFFFD, "65001 (UTF-8)", FALSE);

    /* The places that stand for a code page are none themselves */
    for (i = 0; i < RTL_NUMBER_OF(Special); i++)
    {
        SetLastError(KEPT);
        ok(!IsValidCodePage(Special[i]), "%u is valid\n", Special[i]);
        ok_long(GetLastError(), KEPT);
        ok(GetCPInfoExW(Special[i], 0, &Info), "%u: error %lu\n", Special[i], GetLastError());
        ok(IsValidCodePage(Info.CodePage), "%u stands for %u\n", Special[i], Info.CodePage);
    }
    GetCPInfoExW(CP_ACP, 0, &Info);
    ok_int(Info.CodePage, GetACP());
    GetCPInfoExW(CP_OEMCP, 0, &Info);
    ok_int(Info.CodePage, GetOEMCP());

    SetLastError(KEPT);
    ok(!GetCPInfoExW(1252, 1, &Info), "flag 1 worked\n");
    ok_long(GetLastError(), ERROR_INVALID_FLAGS);
    SetLastError(KEPT);
    ok(!GetCPInfo(1252, NULL), "no buffer worked\n");
    ok_long(GetLastError(), ERROR_INVALID_PARAMETER);
    SetLastError(KEPT);
    ok(!GetCPInfoExW(1252, 0, NULL), "no buffer worked\n");
    ok_long(GetLastError(), ERROR_INVALID_PARAMETER);
    SetLastError(KEPT);
    ok(GetCPInfo(1252, &Short), "error %lu\n", GetLastError());
    ok_long(GetLastError(), KEPT);
}
