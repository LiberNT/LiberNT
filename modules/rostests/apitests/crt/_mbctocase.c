#include <apitest.h>
#include <locale.h>

typedef unsigned int (CDECL *PFN_CASE)(unsigned int);
typedef unsigned int (CDECL *PFN_CASE_L)(unsigned int, void *);
typedef char *(CDECL *PFN_SETLOCALE)(int, const char *);
typedef void *(CDECL *PFN_CREATE_LOCALE)(int, const char *);

static PFN_CASE pfn_mbctolower;
static PFN_CASE pfn_mbctoupper;
static PFN_CASE_L pfn_mbctolower_l;
static PFN_CASE_L pfn_mbctoupper_l;
static PFN_SETLOCALE pfn_setlocale;
static PFN_CREATE_LOCALE pfn_create_locale;

static void test_case(BOOL upper, const char *name, unsigned int c, void *locale, BOOL plain,
        unsigned int expected)
{
    unsigned int ret;
    int error;

    *_errno() = 0;
    if (plain)
        ret = upper ? pfn_mbctoupper(c) : pfn_mbctolower(c);
    else
        ret = upper ? pfn_mbctoupper_l(c, locale) : pfn_mbctolower_l(c, locale);
    error = *_errno();
    ok(ret == expected, "%s ret=%x expected=%x\n", name, ret, expected);
    ok(error == 0, "%s errno=%d\n", name, error);
}

START_TEST(_mbctocase)
{
    HMODULE module = LoadLibraryA(TEST_DLL_NAME);
    void *japanese;
    void *clocale;

    pfn_mbctolower = (PFN_CASE)GetProcAddress(module, "_mbctolower");
    pfn_mbctolower_l = (PFN_CASE_L)GetProcAddress(module, "_mbctolower_l");
    pfn_mbctoupper = (PFN_CASE)GetProcAddress(module, "_mbctoupper");
    pfn_mbctoupper_l = (PFN_CASE_L)GetProcAddress(module, "_mbctoupper_l");
    pfn_setlocale = (PFN_SETLOCALE)GetProcAddress(module, "setlocale");
    pfn_create_locale = (PFN_CREATE_LOCALE)GetProcAddress(module, "_create_locale");
    ok(pfn_mbctolower && pfn_mbctolower_l && pfn_mbctoupper && pfn_mbctoupper_l && pfn_setlocale && pfn_create_locale,
       "exports missing\n");
    if (!pfn_mbctolower || !pfn_mbctolower_l || !pfn_mbctoupper || !pfn_mbctoupper_l || !pfn_setlocale ||
        !pfn_create_locale)
        return;

    test_case(0, "cA", 0x41, NULL, 0, 0x61);
    test_case(0, "ca", 0x61, NULL, 0, 0x61);
    test_case(1, "uA", 0x41, NULL, 0, 0x41);
    test_case(1, "ua", 0x61, NULL, 0, 0x41);
    test_case(0, "cC0", 0xc0, NULL, 0, 0xe0);
    test_case(1, "uE0", 0xe0, NULL, 0, 0xc0);

    ok(pfn_setlocale(LC_CTYPE, "Japanese_Japan.932") != NULL, "setlocale failed\n");
    japanese = pfn_create_locale(LC_CTYPE, "Japanese_Japan.932");
    clocale = pfn_create_locale(LC_CTYPE, "C");
    ok(japanese && clocale, "locale missing\n");
    if (!japanese || !clocale)
        return;

    test_case(0, "jj-upfw", 0x8260, japanese, 0, 0x8281);
    test_case(1, "ju-lowfw", 0x8281, japanese, 0, 0x8260);
    test_case(0, "jj-lowfw", 0x8281, japanese, 0, 0x8281);
    test_case(1, "ju-upfw", 0x8260, japanese, 0, 0x8260);
    test_case(0, "jj-8278", 0x8278, japanese, 0, 0x8299);
    test_case(1, "ju-8278", 0x8278, japanese, 0, 0x8278);
    test_case(0, "jj-space", 0x82a0, japanese, 0, 0x82a0);
    test_case(0, "jj-bad", 0x8220, japanese, 0, 0x8220);
    test_case(0, "jj-zero", 0x8200, japanese, 0, 0x8200);
    test_case(0, "jj-41xx", 0x4182, japanese, 0, 0x4182);
    test_case(0, "jj-big", 0x123456, japanese, 0, 0x123456);
    test_case(0, "jc-upfw", 0x8260, clocale, 0, 0x8260);
    test_case(1, "jc-lowfw", 0x8281, clocale, 0, 0x8281);
    test_case(0, "jn-upfw", 0x8260, NULL, 0, 0x8260);
    test_case(1, "jn-lowfw", 0x8281, NULL, 0, 0x8281);
    test_case(0, "jp-upfw", 0x8260, NULL, 1, 0x8260);
    test_case(1, "jp-lowfw", 0x8281, NULL, 1, 0x8281);
    test_case(0, "jj-A", 0x41, japanese, 0, 0x61);
    test_case(1, "ju-a", 0x61, japanese, 0, 0x41);
}
