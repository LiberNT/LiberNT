/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Rules of package and application names
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"
#include <appmodel.h>

typedef LONG (WINAPI *VERIFY_FUNCTION)(PCWSTR);
typedef LONG (WINAPI *FORMAT_FUNCTION)(PCWSTR, PCWSTR, UINT32 *, PWSTR);

enum
{
    FamilyName,
    FullName,
    RelativeId,
    UserModelId,
    FunctionCount
};

static const char *const FunctionNames[FunctionCount] =
{
    "VerifyPackageFamilyName",
    "VerifyPackageFullName",
    "VerifyPackageRelativeApplicationId",
    "VerifyApplicationUserModelId"
};

static VERIFY_FUNCTION Functions[FunctionCount];

static const struct
{
    int Function;
    LPCWSTR Name;
    BOOL Valid;
} Names[] =
{
    { FamilyName, L"", FALSE },
    { FamilyName, L"_", FALSE },
    { FamilyName, L"abc", FALSE },
    { FamilyName, L"abc_", FALSE },
    { FamilyName, L"_8wekyb3d8bbwe", FALSE },
    { FamilyName, L"abc_8wekyb3d8bbwe_", FALSE },
    { FamilyName, L"a_c_8wekyb3d8bbwe", FALSE },
    { FamilyName, L"con_8wekyb3d8bbwe", FALSE },
    { FamilyName, L"prn_8wekyb3d8bbwe", FALSE },
    { FamilyName, L"aux_8wekyb3d8bbwe", FALSE },
    { FamilyName, L"nul_8wekyb3d8bbwe", FALSE },
    { FamilyName, L"com0_8wekyb3d8bbwe", TRUE },
    { FamilyName, L"com1_8wekyb3d8bbwe", FALSE },
    { FamilyName, L"com9_8wekyb3d8bbwe", FALSE },
    { FamilyName, L"lpt0_8wekyb3d8bbwe", TRUE },
    { FamilyName, L"lpt1_8wekyb3d8bbwe", FALSE },
    { FamilyName, L"lpt9_8wekyb3d8bbwe", FALSE },
    { FamilyName, L"CON_8wekyb3d8bbwe", FALSE },
    { FamilyName, L"con.abc_8wekyb3d8bbwe", FALSE },
    { FamilyName, L"abc.con_8wekyb3d8bbwe", TRUE },
    { FamilyName, L"con1_8wekyb3d8bbwe", TRUE },
    { FamilyName, L"conx_8wekyb3d8bbwe", TRUE },
    { FamilyName, L"clock$_8wekyb3d8bbwe", FALSE },
    { FamilyName, L"xn--abc_8wekyb3d8bbwe", FALSE },
    { FamilyName, L"XN--abc_8wekyb3d8bbwe", FALSE },
    { FamilyName, L"abc.xn--def_8wekyb3d8bbwe", FALSE },
    { FamilyName, L"abc.XN--def_8wekyb3d8bbwe", FALSE },
    { FamilyName, L"abcxn--def_8wekyb3d8bbwe", TRUE },
    { FamilyName, L"a.b_8wekyb3d8bbwe", TRUE },
    { FamilyName, L"..._8wekyb3d8bbwe", FALSE },
    { FamilyName, L".ab_8wekyb3d8bbwe", TRUE },
    { FamilyName, L"ab._8wekyb3d8bbwe", FALSE },
    { FamilyName, L"a..b_8wekyb3d8bbwe", TRUE },
    { FamilyName, L"-ab_8wekyb3d8bbwe", TRUE },
    { FamilyName, L"ab-_8wekyb3d8bbwe", TRUE },
    { FamilyName, L"com_8wekyb3d8bbwe", TRUE },
    { FamilyName, L"nul.nul_8wekyb3d8bbwe", FALSE },
    { FamilyName, L"abc.nul.d_8wekyb3d8bbwe", TRUE },
    { FamilyName, L"com1.x_8wekyb3d8bbwe", FALSE },
    { FullName, L"", FALSE },
    { FullName, L"Abc_1.0.0.0_x64__8wekyb3d8bbwe", TRUE },
    { FullName, L"Abc_01.0.0.0_x64__8wekyb3d8bbwe", TRUE },
    { FullName, L"Abc_0.0.0.0_x64__8wekyb3d8bbwe", TRUE },
    { FullName, L"Abc_65535.65535.65535.65535_x64__8wekyb3d8bbwe", TRUE },
    { FullName, L"Abc_65536.0.0.0_x64__8wekyb3d8bbwe", FALSE },
    { FullName, L"Abc_1.0.0_x64__8wekyb3d8bbwe", FALSE },
    { FullName, L"Abc_1.0.0.0.0_x64__8wekyb3d8bbwe", FALSE },
    { FullName, L"Abc_1..0.0_x64__8wekyb3d8bbwe", TRUE },
    { FullName, L"Abc_1.0.0._x64__8wekyb3d8bbwe", TRUE },
    { FullName, L"Abc_.1.0.0_x64__8wekyb3d8bbwe", TRUE },
    { FullName, L"Abc_+1.0.0.0_x64__8wekyb3d8bbwe", FALSE },
    { FullName, L"Abc_-1.0.0.0_x64__8wekyb3d8bbwe", FALSE },
    { FullName, L"Abc_1.0.0.0a_x64__8wekyb3d8bbwe", FALSE },
    { FullName, L"Abc_000001.0.0.0_x64__8wekyb3d8bbwe", FALSE },
    { FullName, L"Abc_00000.0.0.0_x64__8wekyb3d8bbwe", TRUE },
    { FullName, L"Abc_ 1.0.0.0_x64__8wekyb3d8bbwe", FALSE },
    { FullName, L"Abc_1.0x1.0.0_x64__8wekyb3d8bbwe", FALSE },
    { FullName, L"Abc_1.0.0.0_x86__8wekyb3d8bbwe", TRUE },
    { FullName, L"Abc_1.0.0.0_X86__8wekyb3d8bbwe", TRUE },
    { FullName, L"Abc_1.0.0.0_x64__8wekyb3d8bbwe", TRUE },
    { FullName, L"Abc_1.0.0.0_arm__8wekyb3d8bbwe", TRUE },
    { FullName, L"Abc_1.0.0.0_arm64__8wekyb3d8bbwe", TRUE },
    { FullName, L"Abc_1.0.0.0_ARM64__8wekyb3d8bbwe", TRUE },
    { FullName, L"Abc_1.0.0.0_neutral__8wekyb3d8bbwe", TRUE },
    { FullName, L"Abc_1.0.0.0_Neutral__8wekyb3d8bbwe", TRUE },
    { FullName, L"Abc_1.0.0.0_x86a64__8wekyb3d8bbwe", TRUE },
    { FullName, L"Abc_1.0.0.0_x86onarm64__8wekyb3d8bbwe", FALSE },
    { FullName, L"Abc_1.0.0.0_ia64__8wekyb3d8bbwe", FALSE },
    { FullName, L"Abc_1.0.0.0_arm32__8wekyb3d8bbwe", FALSE },
    { FullName, L"Abc_1.0.0.0___8wekyb3d8bbwe", FALSE },
    { FullName, L"Abc_1.0.0.0_mips__8wekyb3d8bbwe", FALSE },
    { FullName, L"Abc_1.0.0.0_unknown__8wekyb3d8bbwe", TRUE },
    { FullName, L"Abc_1.0.0.0_amd64__8wekyb3d8bbwe", FALSE },
    { FullName, L"Abc_1.0.0.0_x86ona64__8wekyb3d8bbwe", FALSE },
    { FullName, L"con_1.0.0.0_x64__8wekyb3d8bbwe", FALSE },
    { FullName, L"Abc_1.0.0.0_x64_con_8wekyb3d8bbwe", FALSE },
    { FullName, L"prn_1.0.0.0_x64__8wekyb3d8bbwe", FALSE },
    { FullName, L"Abc_1.0.0.0_x64_prn_8wekyb3d8bbwe", FALSE },
    { FullName, L"aux_1.0.0.0_x64__8wekyb3d8bbwe", FALSE },
    { FullName, L"Abc_1.0.0.0_x64_aux_8wekyb3d8bbwe", FALSE },
    { FullName, L"nul_1.0.0.0_x64__8wekyb3d8bbwe", FALSE },
    { FullName, L"Abc_1.0.0.0_x64_nul_8wekyb3d8bbwe", FALSE },
    { FullName, L"com0_1.0.0.0_x64__8wekyb3d8bbwe", TRUE },
    { FullName, L"Abc_1.0.0.0_x64_com0_8wekyb3d8bbwe", TRUE },
    { FullName, L"com1_1.0.0.0_x64__8wekyb3d8bbwe", FALSE },
    { FullName, L"Abc_1.0.0.0_x64_com1_8wekyb3d8bbwe", FALSE },
    { FullName, L"com9_1.0.0.0_x64__8wekyb3d8bbwe", FALSE },
    { FullName, L"Abc_1.0.0.0_x64_com9_8wekyb3d8bbwe", FALSE },
    { FullName, L"lpt0_1.0.0.0_x64__8wekyb3d8bbwe", TRUE },
    { FullName, L"Abc_1.0.0.0_x64_lpt0_8wekyb3d8bbwe", TRUE },
    { FullName, L"lpt1_1.0.0.0_x64__8wekyb3d8bbwe", FALSE },
    { FullName, L"Abc_1.0.0.0_x64_lpt1_8wekyb3d8bbwe", FALSE },
    { FullName, L"lpt9_1.0.0.0_x64__8wekyb3d8bbwe", FALSE },
    { FullName, L"Abc_1.0.0.0_x64_lpt9_8wekyb3d8bbwe", FALSE },
    { FullName, L"CON_1.0.0.0_x64__8wekyb3d8bbwe", FALSE },
    { FullName, L"Abc_1.0.0.0_x64_CON_8wekyb3d8bbwe", FALSE },
    { FullName, L"con.abc_1.0.0.0_x64__8wekyb3d8bbwe", FALSE },
    { FullName, L"Abc_1.0.0.0_x64_con.abc_8wekyb3d8bbwe", FALSE },
    { FullName, L"abc.con_1.0.0.0_x64__8wekyb3d8bbwe", TRUE },
    { FullName, L"Abc_1.0.0.0_x64_abc.con_8wekyb3d8bbwe", TRUE },
    { FullName, L"con1_1.0.0.0_x64__8wekyb3d8bbwe", TRUE },
    { FullName, L"Abc_1.0.0.0_x64_con1_8wekyb3d8bbwe", TRUE },
    { FullName, L"conx_1.0.0.0_x64__8wekyb3d8bbwe", TRUE },
    { FullName, L"Abc_1.0.0.0_x64_conx_8wekyb3d8bbwe", TRUE },
    { FullName, L"clock$_1.0.0.0_x64__8wekyb3d8bbwe", FALSE },
    { FullName, L"Abc_1.0.0.0_x64_clock$_8wekyb3d8bbwe", FALSE },
    { FullName, L"xn--abc_1.0.0.0_x64__8wekyb3d8bbwe", FALSE },
    { FullName, L"Abc_1.0.0.0_x64_xn--abc_8wekyb3d8bbwe", FALSE },
    { FullName, L"XN--abc_1.0.0.0_x64__8wekyb3d8bbwe", FALSE },
    { FullName, L"Abc_1.0.0.0_x64_XN--abc_8wekyb3d8bbwe", FALSE },
    { FullName, L"abc.xn--def_1.0.0.0_x64__8wekyb3d8bbwe", FALSE },
    { FullName, L"Abc_1.0.0.0_x64_abc.xn--def_8wekyb3d8bbwe", FALSE },
    { FullName, L"abc.XN--def_1.0.0.0_x64__8wekyb3d8bbwe", FALSE },
    { FullName, L"Abc_1.0.0.0_x64_abc.XN--def_8wekyb3d8bbwe", FALSE },
    { FullName, L"abcxn--def_1.0.0.0_x64__8wekyb3d8bbwe", TRUE },
    { FullName, L"Abc_1.0.0.0_x64_abcxn--def_8wekyb3d8bbwe", TRUE },
    { FullName, L"a.b_1.0.0.0_x64__8wekyb3d8bbwe", TRUE },
    { FullName, L"Abc_1.0.0.0_x64_a.b_8wekyb3d8bbwe", TRUE },
    { FullName, L"..._1.0.0.0_x64__8wekyb3d8bbwe", FALSE },
    { FullName, L"Abc_1.0.0.0_x64_..._8wekyb3d8bbwe", FALSE },
    { FullName, L".ab_1.0.0.0_x64__8wekyb3d8bbwe", TRUE },
    { FullName, L"Abc_1.0.0.0_x64_.ab_8wekyb3d8bbwe", TRUE },
    { FullName, L"ab._1.0.0.0_x64__8wekyb3d8bbwe", FALSE },
    { FullName, L"Abc_1.0.0.0_x64_ab._8wekyb3d8bbwe", FALSE },
    { FullName, L"a..b_1.0.0.0_x64__8wekyb3d8bbwe", TRUE },
    { FullName, L"Abc_1.0.0.0_x64_a..b_8wekyb3d8bbwe", TRUE },
    { FullName, L"-ab_1.0.0.0_x64__8wekyb3d8bbwe", TRUE },
    { FullName, L"Abc_1.0.0.0_x64_-ab_8wekyb3d8bbwe", TRUE },
    { FullName, L"ab-_1.0.0.0_x64__8wekyb3d8bbwe", TRUE },
    { FullName, L"Abc_1.0.0.0_x64_ab-_8wekyb3d8bbwe", TRUE },
    { FullName, L"com_1.0.0.0_x64__8wekyb3d8bbwe", TRUE },
    { FullName, L"Abc_1.0.0.0_x64_com_8wekyb3d8bbwe", TRUE },
    { FullName, L"nul.nul_1.0.0.0_x64__8wekyb3d8bbwe", FALSE },
    { FullName, L"Abc_1.0.0.0_x64_nul.nul_8wekyb3d8bbwe", FALSE },
    { FullName, L"abc.nul.d_1.0.0.0_x64__8wekyb3d8bbwe", TRUE },
    { FullName, L"Abc_1.0.0.0_x64_abc.nul.d_8wekyb3d8bbwe", TRUE },
    { FullName, L"com1.x_1.0.0.0_x64__8wekyb3d8bbwe", FALSE },
    { FullName, L"Abc_1.0.0.0_x64_com1.x_8wekyb3d8bbwe", FALSE },
    { FullName, L"Abc_1.0.0.0_x64_8wekyb3d8bbwe", FALSE },
    { FullName, L"Abc_1.0.0.0_x64___8wekyb3d8bbwe", FALSE },
    { FullName, L"Abc_1.0.0.0_neutral_~_8wekyb3d8bbwe", TRUE },
    { FullName, L"Abc_1.0.0.0_x64__8wekyb3d8bbwe_", FALSE },
    { FullName, L" Abc_1.0.0.0_x64__8wekyb3d8bbwe", FALSE },
    { FullName, L"Abc_1.0.0.0_x64_~_8wekyb3d8bbwe", FALSE },
    { FullName, L"Abc_1.0.0.0_x64_~~_8wekyb3d8bbwe", FALSE },
    { RelativeId, L"App", TRUE },
    { RelativeId, L"a", TRUE },
    { RelativeId, L"1", TRUE },
    { RelativeId, L"1a", TRUE },
    { RelativeId, L"a1", TRUE },
    { RelativeId, L"A.B", TRUE },
    { RelativeId, L".a", TRUE },
    { RelativeId, L"a.", TRUE },
    { RelativeId, L"a..b", TRUE },
    { RelativeId, L"a.1", TRUE },
    { RelativeId, L"a.1b", TRUE },
    { RelativeId, L"con", TRUE },
    { RelativeId, L"a.con", TRUE },
    { RelativeId, L"CON.a", TRUE },
    { RelativeId, L"nul", TRUE },
    { RelativeId, L"com1", TRUE },
    { RelativeId, L"a-b", FALSE },
    { RelativeId, L"a_b", FALSE },
    { RelativeId, L"", FALSE },
    { RelativeId, L"App!x", FALSE },
    { RelativeId, L"a b", FALSE },
    { RelativeId, L"xn--a", FALSE },
    { RelativeId, L"a.xn--b", FALSE },
    { UserModelId, L"", FALSE },
    { UserModelId, L"abc_8wekyb3d8bbwe!App", TRUE },
    { UserModelId, L"abc_8wekyb3d8bbwe!", FALSE },
    { UserModelId, L"abc_8wekyb3d8bbwe", FALSE },
    { UserModelId, L"!App", FALSE },
    { UserModelId, L"abc_8wekyb3d8bbwe!App!x", FALSE }
};

/* The characters a name accepts between two texts */
static const struct
{
    int Function;
    LPCWSTR Before;
    LPCWSTR After;
    const char *Accepted;
} Characters[] =
{
    { FamilyName, L"", L"bc_8wekyb3d8bbwe", "-.0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz" },
    { FamilyName, L"a", L"c_8wekyb3d8bbwe", "-.0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz" },
    { FamilyName, L"ab", L"_8wekyb3d8bbwe", "-0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz" },
    { FamilyName, L"abc_", L"wekyb3d8bbwe", "0123456789ABCDEFGHJKMNPQRSTVWXYZabcdefghjkmnpqrstvwxyz" },
    { FamilyName, L"abc_8wekyb3d8bbw", L"", "0123456789ABCDEFGHJKMNPQRSTVWXYZabcdefghjkmnpqrstvwxyz" },
    { FullName, L"Abc_1.0.0.0_x64_", L"_8wekyb3d8bbwe", "-0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz" },
    { FullName, L"Abc_1.0.0.0_x64_a", L"b_8wekyb3d8bbwe", "-.0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz" },
    { FullName, L"Abc_1.0.0.0_x64_a", L"_8wekyb3d8bbwe", "-0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz" },
    { RelativeId, L"", L"", ".0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz" },
    { RelativeId, L"a", L"b", ".0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz" },
    { RelativeId, L"a", L"", ".0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz" },
    { RelativeId, L"a.", L"", ".0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz" }
};

/* How often a character can be repeated between two texts */
static const struct
{
    int Function;
    LPCWSTR Before;
    WCHAR Character;
    LPCWSTR After;
    UINT Least;
    UINT Most;
} Lengths[] =
{
    { FamilyName, L"", 'a', L"_8wekyb3d8bbwe", 3, 50 },
    { FamilyName, L"abc_", '8', L"", 13, 13 },
    { FullName, L"Abc_1.0.0.0_x64_", 'r', L"_8wekyb3d8bbwe", 0, 30 },
    { FullName, L"", 'a', L"_1.0.0.0_x64__8wekyb3d8bbwe", 3, 50 },
    { FullName, L"Abc_1.0.0.0_x64__", '8', L"", 13, 13 },
    { RelativeId, L"", 'a', L"", 1, 64 },
    { RelativeId, L"a.", 'a', L"", 0, 62 },
    { UserModelId, L"abc_8wekyb3d8bbwe!", 'a', L"", 1, 64 }
};

static void Check(int Function, LPCWSTR Name, BOOL Valid)
{
    const LONG Expected = Valid ? ERROR_SUCCESS : ERROR_INVALID_PARAMETER;
    LONG Result;

    SetLastError(0xbeef);
    Result = Functions[Function](Name);
    ok(Result == Expected, "%s(%s) returned %ld, expected %ld\n", FunctionNames[Function], wine_dbgstr_w(Name), Result, Expected);
    ok(GetLastError() == 0xbeef, "%s(%s) set the last error %lu\n", FunctionNames[Function], wine_dbgstr_w(Name), GetLastError());
}

static void TestNames(void)
{
    WCHAR Name[256];
    UINT i, j, Wrong;

    for (i = 0; i < FunctionCount; i++)
        Check(i, NULL, FALSE);
    for (i = 0; i < _countof(Names); i++)
        Check(Names[i].Function, Names[i].Name, Names[i].Valid);

    for (i = 0; i < _countof(Characters); i++)
    {
        Wrong = 0;
        for (j = 1; j < 0x10000; j++)
        {
            const BOOL Valid = j < 0x80 && strchr(Characters[i].Accepted, (char)j);

            _snwprintf(Name, _countof(Name), L"%s%c%s", Characters[i].Before, (WCHAR)j, Characters[i].After);
            if ((Functions[Characters[i].Function](Name) == ERROR_SUCCESS) != !!Valid)
            {
                if (!Wrong++)
                    ok(FALSE, "%s accepts %s wrongly\n", FunctionNames[Characters[i].Function], wine_dbgstr_w(Name));
            }
        }
        ok(!Wrong, "%s is wrong about %u characters in set %u\n", FunctionNames[Characters[i].Function], Wrong, i);
    }

    for (i = 0; i < _countof(Lengths); i++)
    {
        for (j = 0; j <= Lengths[i].Most + 70; j++)
        {
            LPWSTR End = Name + lstrlenW(lstrcpyW(Name, Lengths[i].Before));
            UINT k;

            for (k = 0; k < j; k++)
                *End++ = Lengths[i].Character;
            lstrcpyW(End, Lengths[i].After);
            ok((Functions[Lengths[i].Function](Name) == ERROR_SUCCESS) == (j >= Lengths[i].Least && j <= Lengths[i].Most),
               "%s with %u characters in set %u\n", FunctionNames[Lengths[i].Function], j, i);
        }
    }
}

static const struct
{
    LPCWSTR Family;
    LPCWSTR Application;
    BOOL Valid;
} Formats[] =
{
    { L"abc_8wekyb3d8bbwe", L"App", TRUE },
    { L"abc_8wekyb3d8bbwe", L"a", TRUE },
    { L"abc_8wekyb3d8bbwe", L"1", TRUE },
    { L"abc_8wekyb3d8bbwe", L"1a", TRUE },
    { L"abc_8wekyb3d8bbwe", L"a1", TRUE },
    { L"abc_8wekyb3d8bbwe", L"A.B", TRUE },
    { L"abc_8wekyb3d8bbwe", L".a", TRUE },
    { L"abc_8wekyb3d8bbwe", L"a.", TRUE },
    { L"abc_8wekyb3d8bbwe", L"a..b", TRUE },
    { L"abc_8wekyb3d8bbwe", L"a.1", TRUE },
    { L"abc_8wekyb3d8bbwe", L"a.1b", TRUE },
    { L"abc_8wekyb3d8bbwe", L"con", TRUE },
    { L"abc_8wekyb3d8bbwe", L"a.con", TRUE },
    { L"abc_8wekyb3d8bbwe", L"CON.a", TRUE },
    { L"abc_8wekyb3d8bbwe", L"nul", TRUE },
    { L"abc_8wekyb3d8bbwe", L"com1", TRUE },
    { L"abc_8wekyb3d8bbwe", L"a-b", FALSE },
    { L"abc_8wekyb3d8bbwe", L"a_b", FALSE },
    { L"abc_8wekyb3d8bbwe", L"", FALSE },
    { L"abc_8wekyb3d8bbwe", L"App!x", FALSE },
    { L"abc_8wekyb3d8bbwe", L"a b", FALSE },
    { L"abc_8wekyb3d8bbwe", L"xn--a", FALSE },
    { L"abc_8wekyb3d8bbwe", L"a.xn--b", FALSE },
    { L"con_8wekyb3d8bbwe", L"App", FALSE },
    { L"prn_8wekyb3d8bbwe", L"App", FALSE },
    { L"aux_8wekyb3d8bbwe", L"App", FALSE },
    { L"nul_8wekyb3d8bbwe", L"App", FALSE },
    { L"com0_8wekyb3d8bbwe", L"App", TRUE },
    { L"com1_8wekyb3d8bbwe", L"App", FALSE },
    { L"com9_8wekyb3d8bbwe", L"App", FALSE },
    { L"lpt0_8wekyb3d8bbwe", L"App", TRUE },
    { L"lpt1_8wekyb3d8bbwe", L"App", FALSE },
    { L"lpt9_8wekyb3d8bbwe", L"App", FALSE },
    { L"CON_8wekyb3d8bbwe", L"App", FALSE },
    { L"con.abc_8wekyb3d8bbwe", L"App", FALSE },
    { L"abc.con_8wekyb3d8bbwe", L"App", TRUE },
    { L"con1_8wekyb3d8bbwe", L"App", TRUE },
    { L"conx_8wekyb3d8bbwe", L"App", TRUE },
    { L"clock$_8wekyb3d8bbwe", L"App", FALSE },
    { L"xn--abc_8wekyb3d8bbwe", L"App", FALSE },
    { L"XN--abc_8wekyb3d8bbwe", L"App", FALSE },
    { L"abc.xn--def_8wekyb3d8bbwe", L"App", FALSE },
    { L"abc.XN--def_8wekyb3d8bbwe", L"App", FALSE },
    { L"abcxn--def_8wekyb3d8bbwe", L"App", TRUE },
    { L"a.b_8wekyb3d8bbwe", L"App", TRUE },
    { L"..._8wekyb3d8bbwe", L"App", FALSE },
    { L".ab_8wekyb3d8bbwe", L"App", TRUE },
    { L"ab._8wekyb3d8bbwe", L"App", FALSE },
    { L"a..b_8wekyb3d8bbwe", L"App", TRUE },
    { L"-ab_8wekyb3d8bbwe", L"App", TRUE },
    { L"ab-_8wekyb3d8bbwe", L"App", TRUE },
    { L"com_8wekyb3d8bbwe", L"App", TRUE },
    { L"nul.nul_8wekyb3d8bbwe", L"App", FALSE },
    { L"abc.nul.d_8wekyb3d8bbwe", L"App", TRUE },
    { L"com1.x_8wekyb3d8bbwe", L"App", FALSE },
    { L"bad", L"App", FALSE }
};

static void TestFormat(FORMAT_FUNCTION Format)
{
    static const WCHAR Family[] = L"abc_8wekyb3d8bbwe";
    WCHAR Buffer[300], Expected[300];
    UINT32 Length, i;
    LONG Result;

    for (i = 0; i < _countof(Formats); i++)
    {
        lstrcpyW(Buffer, L"unchanged");
        Length = _countof(Buffer);
        Result = Format(Formats[i].Family, Formats[i].Application, &Length, Buffer);
        _snwprintf(Expected, _countof(Expected), L"%s!%s", Formats[i].Family, Formats[i].Application);
        if (!Formats[i].Valid)
            lstrcpyW(Expected, L"unchanged");
        ok(Result == (Formats[i].Valid ? ERROR_SUCCESS : ERROR_INVALID_PARAMETER), "%S, %S: %ld\n", Formats[i].Family,
           Formats[i].Application, Result);
        ok(Length == (Formats[i].Valid ? lstrlenW(Expected) + 1 : _countof(Buffer)), "%S, %S: length %u\n",
           Formats[i].Family, Formats[i].Application, Length);
        ok(!lstrcmpW(Buffer, Expected), "%S, %S: %S\n", Formats[i].Family, Formats[i].Application, Buffer);
    }

    for (i = 0; i < 24; i++)
    {
        lstrcpyW(Buffer, L"unchanged");
        Length = i;
        Result = Format(Family, L"App", &Length, i ? Buffer : NULL);
        ok(Result == (i < 22 ? ERROR_INSUFFICIENT_BUFFER : ERROR_SUCCESS), "room for %u: %ld\n", i, Result);
        ok(Length == 22, "room for %u: length %u\n", i, Length);
        ok(!lstrcmpW(Buffer, i < 22 ? L"unchanged" : L"abc_8wekyb3d8bbwe!App"), "room for %u: %S\n", i, Buffer);
    }

    Length = _countof(Buffer);
    ok_long(Format(NULL, L"App", &Length, Buffer), ERROR_INVALID_PARAMETER);
    ok_long(Format(Family, NULL, &Length, Buffer), ERROR_INVALID_PARAMETER);
    ok_long(Format(Family, L"App", &Length, NULL), ERROR_INVALID_PARAMETER);
    ok_long(Format(Family, L"App", NULL, Buffer), ERROR_INVALID_PARAMETER);
    ok_long(Format(L"bad", L"App", &Length, Buffer), ERROR_INVALID_PARAMETER);
    ok(Length == _countof(Buffer), "length %u\n", Length);
}

START_TEST(VerifyPackageNames)
{
    HMODULE Module = GetModuleHandleW(L"kernelbase.dll");
    FORMAT_FUNCTION Format = (FORMAT_FUNCTION)GetProcAddress(Module, "FormatApplicationUserModelId");
    BOOL Missing = FALSE;
    int i;

    for (i = 0; i < FunctionCount; i++)
    {
        Functions[i] = (VERIFY_FUNCTION)GetProcAddress(Module, FunctionNames[i]);
        ok(Functions[i] != NULL, "%s is missing\n", FunctionNames[i]);
        Missing = Missing || !Functions[i];
    }
    ok(Format != NULL, "FormatApplicationUserModelId is missing\n");
    if (!Missing)
        TestNames();
    if (Format)
        TestFormat(Format);
}
