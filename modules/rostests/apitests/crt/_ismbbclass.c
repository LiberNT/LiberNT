/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Tests for multibyte character classification
 * COPYRIGHT:   Copyright 2026 LiberNT Contributors
 */

#include <apitest.h>
#include <ctype.h>
#include <locale.h>

typedef int (CDECL *PFN_CLASS)(unsigned int);
typedef int (CDECL *PFN_CLASS_L)(unsigned int, void *);
typedef char *(CDECL *PFN_SETLOCALE)(int, const char *);
typedef void *(CDECL *PFN_CREATE_LOCALE)(int, const char *);
typedef int (CDECL *PFN_ISCTYPE_L)(int, int, void *);
typedef const unsigned short *(CDECL *PFN_PCTYPE_FUNC)(void);

typedef struct
{
    const char *name;
    PFN_CLASS pfn;
    PFN_CLASS_L pfn_l;
} CLASS_ENTRY;

typedef struct
{
    unsigned int ch;
    unsigned int cmask;
    unsigned int jnullmask;
    unsigned int jexpmask;
} CLASS_ROW;

static const CLASS_ROW rows[] =
{
    { 0x09, 0x00, 0x40, 0x40 },
    { 0x20, 0x40, 0x40, 0x40 },
    { 0x21, 0xc4, 0xc4, 0xc4 },
    { 0x30, 0x45, 0x45, 0x45 },
    { 0x41, 0x47, 0x47, 0x47 },
    { 0x5f, 0xc4, 0xc4, 0xc4 },
    { 0x81, 0x00, 0x00, 0x00 },
    { 0x9f, 0x00, 0x00, 0x00 },
    { 0xa1, 0x00, 0xc4, 0xf4 },
    { 0xdf, 0x00, 0x47, 0x5f },
    { 0xe0, 0x00, 0x00, 0x00 },
    { 0xfc, 0x00, 0x00, 0x00 },
    { 0x141, 0x47, 0x47, 0x47 },
    { 0xffffffff, 0x00, 0x00, 0x00 }
};

static CLASS_ENTRY entries[8];
static PFN_SETLOCALE pfn_setlocale;
static PFN_CREATE_LOCALE pfn_create_locale;
static PFN_ISCTYPE_L pfn_isctype_l;
static PFN_PCTYPE_FUNC pfn_pctype_func;

static unsigned int class_mask(void *locale, int plain, unsigned int ch)
{
    unsigned int mask = 0;
    int i;

    for (i = 0; i < 8; i++)
    {
        int result = plain ? entries[i].pfn(ch) : entries[i].pfn_l(ch, locale);
        if (result)
            mask |= 1u << i;
    }
    return mask;
}

static void check_rows(const char *context, void *locale, int plain, int column)
{
    size_t i;

    for (i = 0; i < sizeof(rows) / sizeof(rows[0]); i++)
    {
        unsigned int expected = column == 0 ? rows[i].cmask :
                                column == 1 ? rows[i].jnullmask : rows[i].jexpmask;
        unsigned int mask = class_mask(locale, plain, rows[i].ch);
        ok(mask == expected, "%s ch=%x mask=%x expected=%x\n",
           context, rows[i].ch, mask, expected);
    }
}

static void check_lead_ctype(void *locale)
{
    static const unsigned int leads[] = { 0x81, 0x9f, 0xe0, 0xfc };
    const unsigned short *pctype = pfn_pctype_func();
    size_t i;

    for (i = 0; i < sizeof(leads) / sizeof(leads[0]); i++)
    {
        ok(pctype[leads[i]] == _LEADBYTE, "j-pctype ch=%x type=%x\n", leads[i], pctype[leads[i]]);
        ok(pfn_isctype_l(leads[i], 0x1ff, locale) == 0, "j-expl ch=%x has a character class\n", leads[i]);
        ok(pfn_isctype_l(leads[i], _LEADBYTE, locale) != 0, "j-expl ch=%x is not a lead byte\n", leads[i]);
    }
}

START_TEST(_ismbbclass)
{
    static const char *names[] =
    {
        "_ismbbalnum", "_ismbbalpha", "_ismbbgraph", "_ismbbkalnum",
        "_ismbbkprint", "_ismbbkpunct", "_ismbbprint", "_ismbbpunct"
    };
    HMODULE module;
    void *locale;
    int i;
    int missing = 0;

    module = LoadLibraryA(TEST_DLL_NAME);
    ok(module != NULL, "LoadLibraryA failed\n");
    if (!module)
        return;
    pfn_setlocale = (PFN_SETLOCALE)GetProcAddress(module, "setlocale");
    pfn_create_locale = (PFN_CREATE_LOCALE)GetProcAddress(module, "_create_locale");
    pfn_isctype_l = (PFN_ISCTYPE_L)GetProcAddress(module, "_isctype_l");
    pfn_pctype_func = (PFN_PCTYPE_FUNC)GetProcAddress(module, "__pctype_func");
    ok(pfn_setlocale != NULL, "setlocale missing\n");
    ok(pfn_create_locale != NULL, "_create_locale missing\n");
    ok(pfn_isctype_l != NULL, "_isctype_l missing\n");
    ok(pfn_pctype_func != NULL, "__pctype_func missing\n");
    for (i = 0; i < 8; i++)
    {
        char name_l[64];

        snprintf(name_l, sizeof(name_l), "%s_l", names[i]);
        entries[i].name = names[i];
        entries[i].pfn = (PFN_CLASS)GetProcAddress(module, names[i]);
        entries[i].pfn_l = (PFN_CLASS_L)GetProcAddress(module, name_l);
        ok(entries[i].pfn != NULL, "%s missing\n", names[i]);
        ok(entries[i].pfn_l != NULL, "%s missing\n", name_l);
        if (!entries[i].pfn || !entries[i].pfn_l)
            missing = 1;
    }
    if (missing || !pfn_setlocale || !pfn_create_locale || !pfn_isctype_l || !pfn_pctype_func)
        return;

    check_rows("c-null", NULL, 0, 0);
    check_rows("c-plain", NULL, 1, 0);
    ok(pfn_setlocale(LC_CTYPE, "Japanese_Japan.932") != NULL, "setlocale failed\n");
    locale = pfn_create_locale(LC_CTYPE, "Japanese_Japan.932");
    ok(locale != NULL, "_create_locale failed\n");
    if (!locale)
        return;
    check_rows("j-null", NULL, 0, 1);
    check_rows("j-expl", locale, 0, 2);
    check_rows("j-plain", NULL, 1, 1);
    check_lead_ctype(locale);
    pfn_setlocale(LC_CTYPE, "C");
}
