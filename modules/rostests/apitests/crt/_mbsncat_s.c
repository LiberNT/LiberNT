/*
 * Test _mbsncat_s and _mbsncat_s_l behavior.
 */
#include <apitest.h>
#include <locale.h>

typedef int (CDECL *PFN_MBSNCAT_S)(unsigned char *, size_t, const unsigned char *, size_t);
typedef int (CDECL *PFN_MBSNCAT_S_L)(unsigned char *, size_t, const unsigned char *, size_t, void *);
typedef char *(CDECL *PFN_SETLOCALE)(int, const char *);
typedef void *(CDECL *PFN_CREATE_LOCALE)(int, const char *);
typedef int (CDECL *PFN_SETMBCP)(int);
typedef int (CDECL *PFN_GETMBCP)(void);

static PFN_MBSNCAT_S pfn_mbsncat_s;
static PFN_MBSNCAT_S_L pfn_mbsncat_s_l;
static PFN_SETLOCALE pfn_setlocale;
static PFN_CREATE_LOCALE pfn_create_locale;
static PFN_SETMBCP pfn_setmbcp;
static PFN_GETMBCP pfn_getmbcp;

static void init_dst(unsigned char *dst, const void *bytes, size_t len)
{
    memset(dst, 0x55, 16);
    memcpy(dst, bytes, len);
}

static void check_result(const char *name, int ret, int expected_ret,
        int error, int expected_error, const unsigned char *dst,
        const unsigned char *expected, size_t expected_len)
{
    char message[160];

    snprintf(message, sizeof(message), "%s returned %d, expected %d", name, ret, expected_ret);
    ok(ret == expected_ret, "%s\n", message);
    snprintf(message, sizeof(message), "%s errno %d, expected %d", name, error, expected_error);
    ok(error == expected_error, "%s\n", message);
    if (expected)
    {
        snprintf(message, sizeof(message), "%s bytes differ", name);
        ok(!memcmp(dst, expected, expected_len), "%s\n", message);
    }
}

static void run_case(const char *name, unsigned char *dst, size_t size,
        const unsigned char *src, size_t count, void *locale, BOOL plain,
        int expected_ret, int expected_errno,
        const unsigned char *expected, size_t expected_len)
{
    int ret;
    int error;

    *_errno() = 7;
    if (plain)
        ret = pfn_mbsncat_s(dst, size, src, count);
    else
        ret = pfn_mbsncat_s_l(dst, size, src, count, locale);
    error = *_errno();
    check_result(name, ret, expected_ret, error, expected_errno == 0 ? 7 : expected_errno, dst, expected, expected_len);
}

START_TEST(_mbsncat_s)
{
    HMODULE module;
    unsigned char dst[16];
    void *locale;
    int codepage;
    static const unsigned char db_dst[] = {0x82, 0xa0, 0};
    static const unsigned char db_src[] = {0x82, 0xa1, 0x82, 0xa2, 0};
    static const unsigned char orphan_src[] = {0x82, 0};
    static const unsigned char ab_nullsrc[] = {0x00, 0x62, 0x00, 0x55, 0x55, 0x55, 0x55, 0x55};
    static const unsigned char ab_c0[] = {0x61, 0x62, 0x00, 0x55, 0x55, 0x55, 0x55, 0x55};
    static const unsigned char ab_c1[] = {0x61, 0x62, 0x78, 0x00, 0x55, 0x55, 0x55, 0x55};
    static const unsigned char ab_c9[] = {0x61, 0x62, 0x78, 0x79, 0x00, 0x55, 0x55, 0x55};
    static const unsigned char ab_small[] = {0x00, 0x62, 0x78, 0x79, 0x55, 0x55, 0x55, 0x55};
    static const unsigned char ab_unterm[] = {0x00, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41};
    static const unsigned char db_null_c1[] = {0x82, 0xa0, 0x82, 0x00, 0x00, 0x00, 0x00, 0x00};
    static const unsigned char db_exp_c1[] = {0x82, 0xa0, 0x82, 0xa1, 0x00, 0x00, 0x00, 0x00};
    static const unsigned char db_exp_c2[] = {0x82, 0xa0, 0x82, 0xa1, 0x82, 0xa2, 0x00, 0x00};
    static const unsigned char db_srclead[] = {0x82, 0xa0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00};
    static const unsigned char db_dstlead[] = {0x82, 0xa1, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00};

    module = LoadLibraryA(TEST_DLL_NAME);
    ok(module != NULL, "failed to load %s\n", TEST_DLL_NAME);
    if (!module)
        return;

    pfn_mbsncat_s = (PFN_MBSNCAT_S)GetProcAddress(module, "_mbsncat_s");
    pfn_mbsncat_s_l = (PFN_MBSNCAT_S_L)GetProcAddress(module, "_mbsncat_s_l");
    pfn_setlocale = (PFN_SETLOCALE)GetProcAddress(module, "setlocale");
    pfn_create_locale = (PFN_CREATE_LOCALE)GetProcAddress(module, "_create_locale");
    pfn_setmbcp = (PFN_SETMBCP)GetProcAddress(module, "_setmbcp");
    pfn_getmbcp = (PFN_GETMBCP)GetProcAddress(module, "_getmbcp");
    ok(pfn_mbsncat_s != NULL, "_mbsncat_s export missing\n");
    ok(pfn_mbsncat_s_l != NULL, "_mbsncat_s_l export missing\n");
    if (!pfn_mbsncat_s || !pfn_mbsncat_s_l || !pfn_setlocale || !pfn_create_locale ||
        !pfn_setmbcp || !pfn_getmbcp)
        return;

    run_case("null-c0", NULL, 0, (const unsigned char *)"x", 0, NULL, FALSE,
        0, 0, NULL, 0);
    run_case("null-c1", NULL, 0, (const unsigned char *)"x", 1, NULL, FALSE,
        EINVAL, EINVAL, NULL, 0);
    run_case("null-dstsize4", NULL, 4, (const unsigned char *)"x", 1, NULL, FALSE,
        EINVAL, EINVAL, NULL, 0);

    init_dst(dst, "ab", 3);
    run_case("dst-nullsrc", dst, 8, NULL, 1, NULL, FALSE,
        EINVAL, EINVAL, ab_nullsrc, sizeof(ab_nullsrc));
    init_dst(dst, "ab", 3);
    run_case("ascii-c0", dst, 8, (const unsigned char *)"xy", 0, NULL, FALSE,
        0, 0, ab_c0, sizeof(ab_c0));
    init_dst(dst, "ab", 3);
    run_case("ascii-c1", dst, 8, (const unsigned char *)"xy", 1, NULL, FALSE,
        0, 0, ab_c1, sizeof(ab_c1));
    init_dst(dst, "ab", 3);
    run_case("ascii-c9", dst, 8, (const unsigned char *)"xy", 9, NULL, FALSE,
        0, 0, ab_c9, sizeof(ab_c9));
    init_dst(dst, "ab", 3);
    run_case("ascii-small", dst, 4, (const unsigned char *)"xy", 2, NULL, FALSE,
        ERANGE, ERANGE, ab_small, sizeof(ab_small));
    memset(dst, 'A', sizeof(dst));
    run_case("unterminated", dst, 4, (const unsigned char *)"x", 1, NULL, FALSE,
        EINVAL, EINVAL, ab_unterm, sizeof(ab_unterm));

    ok(pfn_setlocale(LC_CTYPE, "Japanese_Japan.932") != NULL,
        "Japanese CP932 locale unavailable\n");
    locale = pfn_create_locale(LC_CTYPE, "Japanese_Japan.932");
    ok(locale != NULL, "failed to create CP932 locale\n");
    if (!locale)
        return;

    init_dst(dst, db_dst, sizeof(db_dst)); memset(dst + 3, 0, 13);
    run_case("null-db-c1", dst, 16, db_src, 1, NULL, FALSE,
        0, 0, db_null_c1, sizeof(db_null_c1));
    init_dst(dst, db_dst, sizeof(db_dst)); memset(dst + 3, 0, 13);
    run_case("explicit-db-c1", dst, 16, db_src, 1, locale, FALSE,
        0, 0, db_exp_c1, sizeof(db_exp_c1));
    init_dst(dst, db_dst, sizeof(db_dst)); memset(dst + 3, 0, 13);
    run_case("explicit-db-c2", dst, 16, db_src, 2, locale, FALSE,
        0, 0, db_exp_c2, sizeof(db_exp_c2));
    init_dst(dst, db_dst, sizeof(db_dst)); memset(dst + 3, 0, 13);
    run_case("plain-db-c1", dst, 16, db_src, 1, NULL, TRUE,
        0, 0, db_null_c1, sizeof(db_null_c1));
    init_dst(dst, db_dst, sizeof(db_dst)); memset(dst + 3, 0, 13);
    run_case("explicit-srclead", dst, 16, orphan_src, 2, locale, FALSE,
        EILSEQ, EILSEQ, db_srclead, sizeof(db_srclead));
    memset(dst, 0, sizeof(dst)); dst[0] = 0x82;
    run_case("explicit-dstlead", dst, 16, db_src, 1, locale, FALSE,
        EILSEQ, EILSEQ, db_dstlead, sizeof(db_dstlead));

    pfn_setlocale(LC_CTYPE, "C");

    codepage = pfn_getmbcp();
    ok(pfn_setmbcp(932) == 0, "_setmbcp(932) failed\n");
    init_dst(dst, db_dst, sizeof(db_dst)); memset(dst + 3, 0, 13);
    run_case("mbcp-null-db-c1", dst, 16, db_src, 1, NULL, FALSE,
        0, 0, db_exp_c1, sizeof(db_exp_c1));
    init_dst(dst, db_dst, sizeof(db_dst)); memset(dst + 3, 0, 13);
    run_case("mbcp-plain-db-c1", dst, 16, db_src, 1, NULL, TRUE,
        0, 0, db_exp_c1, sizeof(db_exp_c1));
    init_dst(dst, db_dst, sizeof(db_dst)); memset(dst + 3, 0, 13);
    run_case("mbcp-null-srclead", dst, 16, orphan_src, 2, NULL, FALSE,
        EILSEQ, EILSEQ, db_srclead, sizeof(db_srclead));
    pfn_setmbcp(codepage);
}
