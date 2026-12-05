#include <apitest.h>
#include <locale.h>

typedef size_t (CDECL *PFN_CNT)(const unsigned char *, size_t);
typedef size_t (CDECL *PFN_CNT_L)(const unsigned char *, size_t, void *);
typedef char *(CDECL *PFN_SETLOCALE)(int, const char *);
typedef void *(CDECL *PFN_CREATE_LOCALE)(int, const char *);
typedef int (CDECL *PFN_SETMBCP)(int);
typedef int (CDECL *PFN_GETMBCP)(void);

static PFN_CNT pfn_mbsnbcnt;
static PFN_CNT pfn_mbsnccnt;
static PFN_CNT_L pfn_mbsnbcnt_l;
static PFN_CNT_L pfn_mbsnccnt_l;
static PFN_SETLOCALE pfn_setlocale;
static PFN_CREATE_LOCALE pfn_create_locale;
static PFN_SETMBCP pfn_setmbcp;
static PFN_GETMBCP pfn_getmbcp;

static void test_count(BOOL chars, const char *name, const unsigned char *str, size_t count,
        void *locale, BOOL plain, size_t expected, int expected_errno)
{
    size_t ret;
    int error;

    *_errno() = 0;
    if (plain)
        ret = chars ? pfn_mbsnccnt(str, count) : pfn_mbsnbcnt(str, count);
    else
        ret = chars ? pfn_mbsnccnt_l(str, count, locale) : pfn_mbsnbcnt_l(str, count, locale);
    error = *_errno();
    ok(ret == expected, "%s r=%Iu expected=%Iu\n", name, ret, expected);
    ok(error == expected_errno, "%s errno=%d expected=%d\n", name, error, expected_errno);
}

START_TEST(_mbsntcnt)
{
    HMODULE module = LoadLibraryA(TEST_DLL_NAME);
    void *japanese;
    void *clocale;
    int codepage;
    static const unsigned char ascii[] = "abc";
    static const unsigned char pairs[] = {0x82, 0xa0, 0x82, 0xa1, 0};
    static const unsigned char orphan[] = {0x82, 0};
    static const unsigned char badtrail[] = {0x82, 0x20, 0x41, 0};
    static const unsigned char lead_end[] = {0x41, 0x82, 0};

    pfn_mbsnbcnt = (PFN_CNT)GetProcAddress(module, "_mbsnbcnt");
    pfn_mbsnbcnt_l = (PFN_CNT_L)GetProcAddress(module, "_mbsnbcnt_l");
    pfn_mbsnccnt = (PFN_CNT)GetProcAddress(module, "_mbsnccnt");
    pfn_mbsnccnt_l = (PFN_CNT_L)GetProcAddress(module, "_mbsnccnt_l");
    pfn_setlocale = (PFN_SETLOCALE)GetProcAddress(module, "setlocale");
    pfn_create_locale = (PFN_CREATE_LOCALE)GetProcAddress(module, "_create_locale");
    pfn_setmbcp = (PFN_SETMBCP)GetProcAddress(module, "_setmbcp");
    pfn_getmbcp = (PFN_GETMBCP)GetProcAddress(module, "_getmbcp");
    ok(pfn_mbsnbcnt && pfn_mbsnbcnt_l && pfn_mbsnccnt && pfn_mbsnccnt_l && pfn_setlocale && pfn_create_locale,
       "exports missing\n");
    if (!pfn_mbsnbcnt || !pfn_mbsnbcnt_l || !pfn_mbsnccnt || !pfn_mbsnccnt_l || !pfn_setlocale ||
        !pfn_create_locale || !pfn_setmbcp || !pfn_getmbcp)
        return;

    test_count(0, "null-nb0", NULL, 0, NULL, 0, 0, 0);
    test_count(0, "null-nb1", NULL, 1, NULL, 0, 0, EINVAL);
    test_count(1, "null-nc0", NULL, 0, NULL, 0, 0, 0);
    test_count(1, "null-nc1", NULL, 1, NULL, 0, 0, EINVAL);
    test_count(0, "a-nb0", ascii, 0, NULL, 0, 0, 0);
    test_count(0, "a-nb1", ascii, 1, NULL, 0, 1, 0);
    test_count(0, "a-nb3", ascii, 3, NULL, 0, 3, 0);
    test_count(0, "a-nb9", ascii, 9, NULL, 0, 3, 0);
    test_count(1, "a-nc0", ascii, 0, NULL, 0, 0, 0);
    test_count(1, "a-nc1", ascii, 1, NULL, 0, 1, 0);
    test_count(1, "a-nc3", ascii, 3, NULL, 0, 3, 0);
    test_count(1, "a-nc9", ascii, 9, NULL, 0, 3, 0);

    ok(pfn_setlocale(LC_CTYPE, "Japanese_Japan.932") != NULL, "setlocale failed\n");
    japanese = pfn_create_locale(LC_CTYPE, "Japanese_Japan.932");
    clocale = pfn_create_locale(LC_CTYPE, "C");
    ok(japanese && clocale, "locale missing\n");
    if (!japanese || !clocale)
        return;

    test_count(0, "jj-nb1", pairs, 1, japanese, 0, 2, 0);
    test_count(0, "jj-nb2", pairs, 2, japanese, 0, 4, 0);
    test_count(0, "jj-nb3", pairs, 3, japanese, 0, 4, 0);
    test_count(1, "jj-nc1", pairs, 1, japanese, 0, 0, 0);
    test_count(1, "jj-nc2", pairs, 2, japanese, 0, 1, 0);
    test_count(1, "jj-nc3", pairs, 3, japanese, 0, 1, 0);
    test_count(1, "jj-nc4", pairs, 4, japanese, 0, 2, 0);
    test_count(1, "jj-nc9", pairs, 9, japanese, 0, 2, 0);
    test_count(0, "jc-nb1", pairs, 1, clocale, 0, 1, 0);
    test_count(1, "jc-nc1", pairs, 1, clocale, 0, 1, 0);
    test_count(0, "jn-nb1", pairs, 1, NULL, 0, 1, 0);
    test_count(1, "jn-nc1", pairs, 1, NULL, 0, 1, 0);
    test_count(0, "jp-nb1", pairs, 1, NULL, 1, 1, 0);
    test_count(1, "jp-nc1", pairs, 1, NULL, 1, 1, 0);
    test_count(0, "jj-orph-nb1", orphan, 1, japanese, 0, 0, 0);
    test_count(1, "jj-orph-nc1", orphan, 1, japanese, 0, 0, 0);
    test_count(1, "jj-orph-nc2", orphan, 2, japanese, 0, 0, 0);
    test_count(0, "jj-bt-nb1", badtrail, 1, japanese, 0, 2, 0);
    test_count(1, "jj-bt-nc2", badtrail, 2, japanese, 0, 1, 0);
    test_count(1, "jj-bt-nc3", badtrail, 3, japanese, 0, 2, 0);
    test_count(0, "jj-le-nb2", lead_end, 2, japanese, 0, 1, 0);
    test_count(1, "jj-le-nc2", lead_end, 2, japanese, 0, 1, 0);
    test_count(1, "jj-le-nc3", lead_end, 3, japanese, 0, 1, 0);

    codepage = pfn_getmbcp();
    ok(pfn_setmbcp(932) == 0, "_setmbcp(932) failed\n");
    test_count(0, "mbcp-null-nb1", pairs, 1, NULL, 0, 2, 0);
    test_count(1, "mbcp-null-nc2", pairs, 2, NULL, 0, 1, 0);
    test_count(1, "mbcp-null-nc4", pairs, 4, NULL, 0, 2, 0);
    test_count(0, "mbcp-plain-nb2", pairs, 2, NULL, 1, 4, 0);
    test_count(1, "mbcp-plain-nc4", pairs, 4, NULL, 1, 2, 0);
    test_count(1, "mbcp-null-orph-nc1", orphan, 1, NULL, 0, 0, 0);
    pfn_setmbcp(codepage);
}
