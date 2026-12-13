/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Test the kernel's narrow and path secure CRT exports, results and buffer contents
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <kmt_test.h>

#define NDEBUG
#include <debug.h>

#define TEST_EINVAL 22
#define TEST_ERANGE 34

typedef int (__cdecl *PFN_STRSET_S)(char *, size_t, int);
typedef int (__cdecl *PFN_STRNSET_S)(char *, size_t, int, size_t);
typedef int (__cdecl *PFN_WCSSET_S)(wchar_t *, size_t, wchar_t);
typedef int (__cdecl *PFN_ULTOA_S)(unsigned long, char *, size_t, int);
typedef unsigned __int64 (__cdecl *PFN_STRTOUI64)(const char *, char **, int);
typedef int (__cdecl *PFN_MAKEPATH_S)(char *, size_t, const char *, const char *, const char *, const char *);
typedef int (__cdecl *PFN_WMAKEPATH_S)(wchar_t *, size_t, const wchar_t *, const wchar_t *, const wchar_t *, const wchar_t *);
typedef int (__cdecl *PFN_SPLITPATH_S)(const char *, char *, size_t, char *, size_t, char *, size_t, char *, size_t);
typedef void (__cdecl *PFN_QSORT_S)(void *, size_t, size_t, int (__cdecl *)(void *, const void *, const void *), void *);
typedef int (__cdecl *PFN_SNSCANF_S)(const char *, size_t, const char *, ...);

static char A[24];
static wchar_t W[24];
static int SortCalls;
static void *SortContext;

static
VOID
FillA(
    _In_opt_ PCSTR Text)
{
    memset(A, '#', sizeof(A));
    if (Text)
        strcpy(A, Text);
}

static
VOID
FillW(
    _In_opt_ PCWSTR Text)
{
    ULONG Index;

    for (Index = 0; Index < RTL_NUMBER_OF(W); Index++)
        W[Index] = L'#';
    if (Text)
        wcscpy(W, Text);
}

#define checkA(r, e, bytes) checkA_(__LINE__, r, e, bytes, sizeof(bytes) - 1)
static
VOID
checkA_(
    _In_ ULONG Line,
    _In_ int Result,
    _In_ int Expected,
    _In_reads_(Length) const char *Bytes,
    _In_ ULONG Length)
{
    ULONG Index;

    KmtOk(Result == Expected, __FILE__, "line %lu: result %d, expected %d\n", Line, Result, Expected);
    for (Index = 0; Index < Length; Index++)
    {
        KmtOk(A[Index] == Bytes[Index], __FILE__, "line %lu: A[%lu] = 0x%02x, expected 0x%02x\n", Line, Index,
              (UCHAR)A[Index], (UCHAR)Bytes[Index]);
    }
}

#define checkW(r, e, chars) checkW_(__LINE__, r, e, chars, RTL_NUMBER_OF(chars) - 1)
static
VOID
checkW_(
    _In_ ULONG Line,
    _In_ int Result,
    _In_ int Expected,
    _In_reads_(Length) const wchar_t *Chars,
    _In_ ULONG Length)
{
    ULONG Index;

    KmtOk(Result == Expected, __FILE__, "line %lu: result %d, expected %d\n", Line, Result, Expected);
    for (Index = 0; Index < Length; Index++)
    {
        KmtOk(W[Index] == Chars[Index], __FILE__, "line %lu: W[%lu] = 0x%04x, expected 0x%04x\n", Line, Index,
              W[Index], Chars[Index]);
    }
}

static
int
__cdecl
CompareInts(
    _In_ void *Context,
    _In_ const void *Left,
    _In_ const void *Right)
{
    SortCalls++;
    SortContext = Context;
    return *(const int *)Left - *(const int *)Right;
}

static
VOID
TestFill(
    _In_ PFN_STRSET_S pStrset,
    _In_ PFN_STRNSET_S pStrnset,
    _In_ PFN_WCSSET_S pWcsset)
{
    FillA("abc"); checkA(pStrset(A, 8, 'x'), 0, "xxx\0####");
    FillA("abc"); checkA(pStrset(A, 4, 'x'), 0, "xxx\0####");
    FillA("abcdef"); checkA(pStrset(A, 4, 'x'), TEST_EINVAL, "\0xxdef\0#");
    FillA("abc"); checkA(pStrset(A, 0, 'x'), TEST_EINVAL, "abc\0####");
    FillA("abc"); checkA(pStrset(NULL, 8, 'x'), TEST_EINVAL, "abc\0####");
    FillA("abc"); checkA(pStrset(A, 8, 0), 0, "\0\0\0\0####");
    FillA("abc"); checkA(pStrset(A, 8, 0x141), 0, "AAA\0####");

    FillA("abcdef"); checkA(pStrnset(A, 10, 'x', 3), 0, "xxxdef\0###");
    FillA("abcdef"); checkA(pStrnset(A, 10, 'x', 9), 0, "xxxxxx\0###");
    FillA("abcdef"); checkA(pStrnset(A, 10, 'x', 0), 0, "abcdef\0###");
    FillA("abcdef"); checkA(pStrnset(A, 6, 'x', 2), TEST_EINVAL, "\0xcdef\0###");
    FillA("abcdef"); checkA(pStrnset(A, 4, 'x', 2), TEST_EINVAL, "\0xcdef\0###");
    FillA("abcdef"); checkA(pStrnset(A, 0, 'x', 2), TEST_EINVAL, "abcdef\0###");
    FillA("abcdef"); checkA(pStrnset(NULL, 10, 'x', 2), TEST_EINVAL, "abcdef\0###");
    FillA("abcdef"); checkA(pStrnset(NULL, 0, 'x', 0), 0, "abcdef\0###");
    FillA("abcdef"); checkA(pStrnset(A, 0, 'x', 0), TEST_EINVAL, "abcdef\0###");
    FillA("abc"); checkA(pStrnset(A, 4, 0, 2), 0, "\0\0c\0######");

    FillW(L"abc"); checkW(pWcsset(W, 8, L'x'), 0, L"xxx\0########");
    FillW(L"abcdef"); checkW(pWcsset(W, 4, L'x'), TEST_EINVAL, L"\0xxdef\0#####");
    FillW(L"abc"); checkW(pWcsset(W, 0, L'x'), TEST_EINVAL, L"abc\0########");
    FillW(L"abc"); checkW(pWcsset(NULL, 8, L'x'), TEST_EINVAL, L"abc\0########");
}

static
VOID
TestUltoa(
    _In_ PFN_ULTOA_S pUltoa)
{
    FillA(NULL); checkA(pUltoa(255, A, 10, 16), 0, "ff\0#########");
    FillA(NULL); checkA(pUltoa(4294967295UL, A, 11, 10), 0, "4294967295\0#");
    FillA(NULL); checkA(pUltoa(4294967295UL, A, 10, 10), TEST_ERANGE, "\0927694924##");
    FillA(NULL); checkA(pUltoa(0, A, 1, 10), TEST_ERANGE, "\0###########");
    FillA(NULL); checkA(pUltoa(35, A, 4, 36), 0, "z\0##########");
    FillA(NULL); checkA(pUltoa(5, A, 12, 1), TEST_EINVAL, "\0###########");
    FillA(NULL); checkA(pUltoa(5, A, 12, 37), TEST_EINVAL, "\0###########");
    FillA(NULL); checkA(pUltoa(5, A, 0, 10), TEST_EINVAL, "############");
    FillA(NULL); checkA(pUltoa(5, NULL, 12, 10), TEST_EINVAL, "############");
    FillA(NULL); checkA(pUltoa(123, A, 3, 10), TEST_ERANGE, "\0" "21#########");
}

static
VOID
TestStrtoui64(
    _In_ PFN_STRTOUI64 pStrtoui64)
{
    static const struct
    {
        const char *Text;
        int Base;
        unsigned __int64 Value;
        int End;
    } Cases[] =
    {
        { "  0x1F", 16, 0x1f, 6 },
        { "0x1F", 0, 0x1f, 4 },
        { "017", 0, 0xf, 3 },
        { "-1", 10, 0xffffffffffffffffULL, 2 },
        { "+42z", 10, 0x2a, 3 },
        { "18446744073709551615", 10, 0xffffffffffffffffULL, 20 },
        { "18446744073709551616", 10, 0xffffffffffffffffULL, 20 },
        { "99999999999999999999x", 10, 0xffffffffffffffffULL, 20 },
        { "zz", 36, 0x50f, 2 },
        { "12", 1, 0, 0 },
        { "12", 37, 0, 0 },
        { "", 10, 0, 0 },
        { "  ", 10, 0, 0 },
        { "-0x10", 16, 0xfffffffffffffff0ULL, 5 },
        { "0x", 16, 0, 0 },
    };
    unsigned __int64 Value;
    char *End;
    ULONG Index;

    for (Index = 0; Index < RTL_NUMBER_OF(Cases); Index++)
    {
        End = (char *)1;
        Value = pStrtoui64(Cases[Index].Text, &End, Cases[Index].Base);
        ok(Value == Cases[Index].Value, "[%s] base %d: 0x%I64x\n", Cases[Index].Text, Cases[Index].Base, Value);
        ok(End == Cases[Index].Text + Cases[Index].End, "[%s] base %d: end %p, text %p\n", Cases[Index].Text,
           Cases[Index].Base, End, Cases[Index].Text);
    }
    ok(pStrtoui64("77", NULL, 8) == 0x3f, "no end pointer\n");
}

static
VOID
TestMakepath(
    _In_ PFN_MAKEPATH_S pMakepath,
    _In_ PFN_WMAKEPATH_S pWmakepath)
{
    FillA(NULL); checkA(pMakepath(A, 24, "c", "\\dir", "name", "txt"), 0, "c:\\dir\\name.txt\0#");
    FillA(NULL); checkA(pMakepath(A, 24, "c:", "/dir/", "name", ".txt"), 0, "c:/dir/name.txt\0#");
    FillA(NULL); checkA(pMakepath(A, 24, NULL, NULL, NULL, NULL), 0, "\0#");
    FillA(NULL); checkA(pMakepath(A, 24, "", "", "n", ""), 0, "n\0#");
    FillA(NULL); checkA(pMakepath(A, 16, "c", "\\dir", "name", "txt"), 0, "c:\\dir\\name.txt\0#");
    FillA(NULL); checkA(pMakepath(A, 15, "c", "\\dir", "name", "txt"), TEST_ERANGE, "\0:\\dir\\name.tx##");
    FillA(NULL); checkA(pMakepath(A, 0, "c", "\\dir", "name", "txt"), TEST_EINVAL, "################");
    FillA(NULL); checkA(pMakepath(NULL, 24, "c", "\\dir", "name", "txt"), TEST_EINVAL, "################");
    FillA(NULL); checkA(pMakepath(A, 24, "cd", "dir", "n", "e"), 0, "c:dir\\n.e\0#");

    FillW(NULL); checkW(pWmakepath(W, 24, L"c", L"\\d", L"n", L"e"), 0, L"c:\\d\\n.e\0###");
    FillW(NULL); checkW(pWmakepath(W, 7, L"c", L"\\d", L"n", L"e"), TEST_ERANGE, L"\0:\\d\\n######");
    FillW(NULL); checkW(pWmakepath(NULL, 24, L"c", L"\\d", L"n", L"e"), TEST_EINVAL, L"############");
}

static
VOID
TestSplitpath(
    _In_ PFN_SPLITPATH_S pSplitpath)
{
    static const struct
    {
        const char *Path;
        size_t DriveSize, DirSize, FnameSize, ExtSize;
        int Result;
        const char *Drive, *Dir, *Fname, *Ext;
    } Cases[] =
    {
        { "c:\\a\\b\\name.ext", 8, 24, 16, 8, 0, "c:", "\\a\\b\\", "name", ".ext" },
        { "a/b.c/d", 8, 24, 16, 8, 0, "", "a/b.c/", "d", "" },
        { "x.y.z", 8, 24, 16, 8, 0, "", "", "x.y", ".z" },
        { "c:\\a\\n.e", 2, 24, 16, 8, TEST_ERANGE, "", "", "", "" },
        { "c:\\abc\\n.e", 8, 4, 16, 8, TEST_ERANGE, "", "", "", "" },
        { "n.ext", 8, 24, 16, 2, TEST_ERANGE, "", "", "", "" },
        { NULL, 8, 24, 16, 8, TEST_EINVAL, "", "", "", "" },
        { "c:\\a\\n.e", 0, 24, 16, 8, 0, NULL, "\\a\\", "n", ".e" },
        { "c:\\a\\n.e", 0, 0, 0, 0, 0, NULL, NULL, NULL, NULL },
    };
    char Drive[8], Dir[24], Fname[16], Ext[8];
    ULONG Index;
    int Result;

    for (Index = 0; Index < RTL_NUMBER_OF(Cases); Index++)
    {
        memset(Drive, '#', sizeof(Drive));
        memset(Dir, '#', sizeof(Dir));
        memset(Fname, '#', sizeof(Fname));
        memset(Ext, '#', sizeof(Ext));
        Result = pSplitpath(Cases[Index].Path, Cases[Index].DriveSize ? Drive : NULL, Cases[Index].DriveSize,
                            Cases[Index].DirSize ? Dir : NULL, Cases[Index].DirSize,
                            Cases[Index].FnameSize ? Fname : NULL, Cases[Index].FnameSize,
                            Cases[Index].ExtSize ? Ext : NULL, Cases[Index].ExtSize);
        ok(Result == Cases[Index].Result, "case %lu: %d\n", Index, Result);
        if (Cases[Index].Drive)
            ok(!strcmp(Drive, Cases[Index].Drive), "case %lu: drive [%.8s]\n", Index, Drive);
        else
            ok(Drive[0] == '#', "case %lu: the drive was written\n", Index);
        if (Cases[Index].Dir)
            ok(!strcmp(Dir, Cases[Index].Dir), "case %lu: dir [%.24s]\n", Index, Dir);
        else
            ok(Dir[0] == '#', "case %lu: the directory was written\n", Index);
        if (Cases[Index].Fname)
            ok(!strcmp(Fname, Cases[Index].Fname), "case %lu: fname [%.16s]\n", Index, Fname);
        else
            ok(Fname[0] == '#', "case %lu: the file name was written\n", Index);
        if (Cases[Index].Ext)
            ok(!strcmp(Ext, Cases[Index].Ext), "case %lu: ext [%.8s]\n", Index, Ext);
        else
            ok(Ext[0] == '#', "case %lu: the extension was written\n", Index);
    }
    ok_eq_int(pSplitpath("c:\\a", NULL, 8, Dir, 24, Fname, 16, Ext, 8), TEST_EINVAL);
}

static
VOID
TestQsort(
    _In_ PFN_QSORT_S pQsort)
{
    int Values[6] = { 5, 1, 4, 2, 3, 0 };
    int Large[100];
    ULONG Index;

    SortCalls = 0;
    SortContext = NULL;
    pQsort(Values, 6, sizeof(int), CompareInts, (void *)0x55);
    for (Index = 0; Index < 6; Index++)
        ok_eq_int(Values[Index], (int)Index);
    ok_eq_int(SortCalls, 15);
    ok(SortContext == (void *)0x55, "context %p\n", SortContext);

    SortCalls = 0;
    pQsort(Values, 1, sizeof(int), CompareInts, NULL);
    pQsort(NULL, 0, sizeof(int), CompareInts, NULL);
    pQsort(NULL, 3, sizeof(int), CompareInts, NULL);
    pQsort(Values, 3, 0, CompareInts, NULL);
    pQsort(Values, 3, sizeof(int), NULL, NULL);
    ok_eq_int(SortCalls, 0);

    for (Index = 0; Index < RTL_NUMBER_OF(Large); Index++)
        Large[Index] = (int)((Index * 37) % 101);
    pQsort(Large, RTL_NUMBER_OF(Large), sizeof(int), CompareInts, NULL);
    for (Index = 1; Index < RTL_NUMBER_OF(Large); Index++)
        ok(Large[Index - 1] <= Large[Index], "element %lu is out of order\n", Index);
}

static
VOID
TestSnscanf(
    _In_ PFN_SNSCANF_S pSnscanf)
{
    char Word[8];
    int First = -1, Second = -1;

    memset(Word, '#', sizeof(Word));
    ok_eq_int(pSnscanf("12 abc 9", 8, "%d %3s %d", &First, Word, (unsigned)sizeof(Word), &Second), 3);
    ok_eq_int(First, 12);
    ok(!strcmp(Word, "abc"), "word [%.8s]\n", Word);
    ok_eq_int(Second, 9);
    First = -1;
    ok_eq_int(pSnscanf("123456", 3, "%d", &First), 1);
    ok_eq_int(First, 123);
    memset(Word, '#', sizeof(Word));
    ok_eq_int(pSnscanf("abcdefgh", 8, "%s", Word, 4u), 0);
    ok_eq_int(Word[0], 0);
    ok_eq_int(pSnscanf("", 0, "%d", &First), -1);
    ok_eq_int(pSnscanf(NULL, 4, "%d", &First), -1);
}

START_TEST(CrtSecureKMNarrow)
{
    UNICODE_STRING Name;
    PFN_STRSET_S pStrset;
    PFN_STRNSET_S pStrnset;
    PFN_WCSSET_S pWcsset;
    PFN_ULTOA_S pUltoa;
    PFN_STRTOUI64 pStrtoui64;
    PFN_MAKEPATH_S pMakepath;
    PFN_WMAKEPATH_S pWmakepath;
    PFN_SPLITPATH_S pSplitpath;
    PFN_QSORT_S pQsort;
    PFN_SNSCANF_S pSnscanf;

#define RESOLVE(p, s) RtlInitUnicodeString(&Name, s); p = MmGetSystemRoutineAddress(&Name); ok(p != NULL, "%ls is not exported\n", s)
    RESOLVE(pStrset, L"_strset_s");
    RESOLVE(pStrnset, L"_strnset_s");
    RESOLVE(pWcsset, L"_wcsset_s");
    RESOLVE(pUltoa, L"_ultoa_s");
    RESOLVE(pStrtoui64, L"_strtoui64");
    RESOLVE(pMakepath, L"_makepath_s");
    RESOLVE(pWmakepath, L"_wmakepath_s");
    RESOLVE(pSplitpath, L"_splitpath_s");
    RESOLVE(pQsort, L"qsort_s");
    RESOLVE(pSnscanf, L"_snscanf_s");
#undef RESOLVE

    if (pStrset && pStrnset && pWcsset)
        TestFill(pStrset, pStrnset, pWcsset);
    if (pUltoa)
        TestUltoa(pUltoa);
    if (pStrtoui64)
        TestStrtoui64(pStrtoui64);
    if (pMakepath && pWmakepath)
        TestMakepath(pMakepath, pWmakepath);
    if (pSplitpath)
        TestSplitpath(pSplitpath);
    if (pQsort)
        TestQsort(pQsort);
    if (pSnscanf)
        TestSnscanf(pSnscanf);
}
