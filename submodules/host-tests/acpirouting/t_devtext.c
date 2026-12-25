/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Device text bounds, insertions and indirect string forms
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <stddef.h>

typedef wchar_t WCHAR, *PWSTR;
typedef const WCHAR *PCWSTR;
typedef uint32_t ULONG;
typedef size_t SIZE_T;
typedef unsigned char BOOLEAN;
#define TRUE 1
#define FALSE 0
#define MAXULONG UINT32_MAX
#define MAXUSHORT UINT16_MAX

#include <libernt/devtext.h>

static unsigned Checks, Failures;
#define CHECK(Expr) do { ++Checks; if (!(Expr)) { ++Failures; fprintf(stderr, "line %d failed %s\n", __LINE__, #Expr); } } while (0)
#define LENGTH(S) (sizeof(S) / sizeof(WCHAR) - 1)
#define PARSE(S) LntParseText(S, LENGTH(S), &Ref)

static void
CheckFormat(PCWSTR Raw, ULONG Count, PCWSTR Expected, ULONG Size, BOOLEAN User)
{
    LNT_DEVICE_TEXT Ref;
    WCHAR Buffer[128];
    ULONG Bytes;

    CHECK(LntParseText(Raw, Count, &Ref));
    Bytes = LntFormatText(&Ref, User, NULL, 0);
    CHECK(Bytes == Size);
    memset(Buffer, 0x55, sizeof(Buffer));
    CHECK(!LntFormatText(&Ref, User, Buffer, Size - 1));
    CHECK(Buffer[Size / 2 - 1] == 0x5555);
    CHECK(LntFormatText(&Ref, User, Buffer, Size) == Size);
    CHECK(!memcmp(Buffer, Expected, Size));
    CHECK(Buffer[Size / 2] == 0x5555);
}

#define FORMAT(S, Expected, User) CheckFormat(S, LENGTH(S), Expected, sizeof(Expected), User)

int main(void)
{
    LNT_DEVICE_TEXT Ref;
    ULONG Number;
    const WCHAR Short[] = {L'@', L'f', L',', L'#', L'5'};

    CHECK(sizeof(WCHAR) == 2);
    CHECK(!PARSE(L""));
    CHECK(!PARSE(L"plain;text"));
    CHECK(!PARSE(L"@f;x"));
    CHECK(!PARSE(L"@f,#;x"));
    CHECK(!PARSE(L"@f,%name;x"));
    CHECK(!PARSE(L"@f,%name%x;y"));
    CHECK(PARSE(L"@f,%%;x"));
    CHECK(PARSE(L"@f,%name%;x"));
    CHECK(PARSE(L"@f,-5;x"));
    CHECK(PARSE(L"@,#5;x"));
    CHECK(PARSE(L"@f,#abc;x"));
    CHECK(PARSE(L"@f,#5x;y"));
    CHECK(LntParseText(Short, 5, &Ref) && !Ref.Fallback && Ref.TokenLength == 2);
    CHECK(!LntParseText(Short, 4, &Ref));
    CHECK(!LntParseText(Short, 2, &Ref));
    CHECK(LntTextBytes(32766, MAXUSHORT) == 65534);
    CHECK(!LntTextBytes(32767, MAXUSHORT));
    CHECK(LntTextBytes(0x7ffffffe, MAXULONG) == 0xfffffffe);
    CHECK(!LntTextBytes(0x7fffffff, MAXULONG));
    CHECK(!LntTextBytes(SIZE_MAX, MAXULONG));
    CHECK(!LntTextBytes(0, 1));
    CHECK(LntTextNumber(L"4294967295", 10, &Number) == 10 && Number == MAXULONG);
    CHECK(!LntTextNumber(L"4294967296", 10, &Number));
    CHECK(LntTextNumber(L"512x", 4, &Number) == 3 && Number == 512);
    CHECK(LntTextNumber(L"0x200", 5, &Number) == 1 && Number == 0);
    CHECK(!LntTextNumber(L"", 0, &Number));
    FORMAT(L"@f,#5;abc", L"abc", FALSE);
    FORMAT(L"@f,#5;", L"", FALSE);
    FORMAT(L"@f,#5;a;z %1;(foo)", L"a;z foo", FALSE);
    FORMAT(L"@f,#5;%1;(a;b)", L"a;b", FALSE);
    FORMAT(L"@f,#5;%1,%2,%3;(one)", L"one,(null),(null)", FALSE);
    FORMAT(L"@f,#5;%1 %2;(7,8,9)", L"7 8", TRUE);
    FORMAT(L"@f,#5;%1,%2,%3;(a,b,)", L"a,b,", FALSE);
    FORMAT(L"@f,#5;%1,%2,%3;(a,,)", L"a,(null),(null)", TRUE);
    FORMAT(L"@f,#5;%1,%2,%3;(,a,)", L"%1,%2,%3", TRUE);
    FORMAT(L"@f,#5;%%/%1;(foo)", L"%/foo", TRUE);
    FORMAT(L"@f,#5;a%0b;(foo)", L"a", TRUE);
    FORMAT(L"@f,#5;%% %0 %1", L"%% %0 %1", TRUE);
    FORMAT(L"@f,#5;aa %10 %2;(one,two)", L"aa (null) two", TRUE);
    FORMAT(L"@f,#5;aa %1!s!;(one)", L"aa one", TRUE);
    FORMAT(L"@f,#5;%1%1%1;(longer)", L"longerlongerlonger", TRUE);
    FORMAT(L"@f,#5;bad %1;(foo", L"bad %1;(foo", TRUE);
    FORMAT(L"@f,#5;aa %1;(one)tail", L"aa %1;(one)tail", TRUE);
    FORMAT(L"@f,#5;aa %1;(one);(two)", L"aa one);(two", TRUE);
    FORMAT(L"@f,#5;aa %1;()", L"aa %1", TRUE);
    FORMAT(L"@f,#5;xx%z%1;(one)", L"xxzone", TRUE);
    printf("%u checks, %u failures\n", Checks, Failures);
    return Failures != 0;
}
