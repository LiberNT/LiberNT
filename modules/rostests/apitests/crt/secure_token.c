/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Tests for secure tokenization functions
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <locale.h>
#include <string.h>
#include <wchar.h>

typedef char *(CDECL *TOK8)(char *, const char *, char **);
typedef wchar_t *(CDECL *TOKW)(wchar_t *, const wchar_t *, wchar_t **);
typedef unsigned char *(CDECL *MBTOK)(unsigned char *, const unsigned char *, unsigned char **);
typedef unsigned char *(CDECL *MBTOKL)(unsigned char *, const unsigned char *, unsigned char **, _locale_t);
typedef _locale_t (CDECL *CREATELOCALE)(int, const char *);
static TOK8 pstrtok_s;
static TOKW pwcstok_s;
static MBTOK pmbstok_s;
static MBTOKL pmbstok_s_l;
static CREATELOCALE pcreate_locale;

static void memres8(const char *tag, const char *got, const char *expect, size_t len)
{
    size_t i;
    if (!memcmp(got, expect, len)) { ok(1, "%s memory matches\n", tag); return; }
    ok(0, "%s memory differs: ", tag);
    for (i = 0; i < len; i++) printf("%02x", (unsigned char)got[i]);
    printf(" expected ");
    for (i = 0; i < len; i++) printf("%02x", (unsigned char)expect[i]);
    printf("\n");
}
static void memresw(const char *tag, const wchar_t *got, const wchar_t *expect, size_t len)
{
    size_t i;
    if (!memcmp(got, expect, len * sizeof(*got))) { ok(1, "%s memory matches\n", tag); return; }
    ok(0, "%s memory differs: ", tag);
    for (i = 0; i < len; i++) printf("%04x", (unsigned int)got[i]);
    printf(" expected ");
    for (i = 0; i < len; i++) printf("%04x", (unsigned int)expect[i]);
    printf("\n");
}
static int load(void)
{
    HMODULE m = GetModuleHandleA(TEST_DLL_NAME);
    ok(m != NULL, "load failed\n");
    if (!m) return 0;
    pstrtok_s = (void *)GetProcAddress(m, "strtok_s");
    ok(pstrtok_s != NULL, "strtok_s missing\n");
    pwcstok_s = (void *)GetProcAddress(m, "wcstok_s");
    ok(pwcstok_s != NULL, "wcstok_s missing\n");
    pmbstok_s = (void *)GetProcAddress(m, "_mbstok_s");
    ok(pmbstok_s != NULL, "_mbstok_s missing\n");
    pmbstok_s_l = (void *)GetProcAddress(m, "_mbstok_s_l");
    ok(pmbstok_s_l != NULL, "_mbstok_s_l missing\n");
    pcreate_locale = (void *)GetProcAddress(m, "_create_locale");
    ok(pcreate_locale != NULL, "_create_locale missing\n");
    return 1;
}
static void checkret8(const char *tag, char *got, const char *expect)
{
    if (!expect) ok(got == NULL, "%s ret=%p expected NULL\n", tag, got);
    else ok(got != NULL && !strcmp(got, expect), "%s ret=%s expected=%s\n", tag, got ? got : "(null)", expect);
}
static void checkretw(const char *tag, wchar_t *got, const wchar_t *expect)
{
    if (!expect) ok(got == NULL, "%s ret=%p expected NULL\n", tag, got);
    else ok(got != NULL && !wcscmp(got, expect), "%s wide token differs\n", tag);
}


static int moff(const unsigned char *p, const unsigned char *base)
{
    return p ? (int)(p - base) : -99;
}

static void test_mbstok(void)
{
    static const unsigned char shaped[21] = {':',':','a','l','p','h','a',0,'b','e','t','a',0,':','g','a','m','m','a',0,0};
    static const unsigned char dbdelim[] = {0x82,0xa1,0};
    static const unsigned char dbinput[] = {'a',0x82,0xa1,'b',0};
    static const unsigned char dbshaped[] = {'a',0,0,'b',0};
    static const unsigned char dbleading[] = {0x82,0xa1,'a',0};
    static const unsigned char dbtrailinput[] = {0x82,0x78,'z',0};
    static const unsigned char dbtraininput[] = {0x82,0x82,'z',0};
    static const unsigned char leadtailinput[] = {'a',0x82,0};
    static const unsigned char leadonly[] = {0x82,0};
    static const unsigned char baddelim[] = {0x82,0};
    unsigned char d[32], *ctx, *r;
    _locale_t japanese;
    int e;

    strcpy((char *)d, "::alpha:beta::gamma:");
    ctx = NULL; errno = 0; r = pmbstok_s(d, (const unsigned char *)":", &ctx); e = errno;
    checkret8("m-first", (char *)r, "alpha");
    ok(e == 0, "m-first errno=%d\n", e);
    ok(moff(ctx, d) == 8, "m-first ctx=%d expected=8\n", moff(ctx, d));
    r = pmbstok_s(NULL, (const unsigned char *)":", &ctx);
    checkret8("m-second", (char *)r, "beta");
    ok(moff(ctx, d) == 13, "m-second ctx=%d expected=13\n", moff(ctx, d));
    r = pmbstok_s(NULL, (const unsigned char *)":", &ctx);
    checkret8("m-third", (char *)r, "gamma");
    ok(moff(ctx, d) == 20, "m-third ctx=%d expected=20\n", moff(ctx, d));
    errno = 0; r = pmbstok_s(NULL, (const unsigned char *)":", &ctx); e = errno;
    checkret8("m-end", (char *)r, NULL);
    ok(e == 0, "m-end errno=%d\n", e);
    ok(moff(ctx, d) == 20, "m-end ctx=%d expected=20\n", moff(ctx, d));
    memres8("m-shaped", (const char *)d, (const char *)shaped, sizeof(shaped));

    strcpy((char *)d, "abc");
    ctx = NULL; r = pmbstok_s(d, (const unsigned char *)":", &ctx);
    checkret8("m-nodelim", (char *)r, "abc");
    ok(moff(ctx, d) == 3, "m-nodelim ctx=%d expected=3\n", moff(ctx, d));
    r = pmbstok_s(NULL, (const unsigned char *)":", &ctx);
    checkret8("m-nodelim-end", (char *)r, NULL);
    strcpy((char *)d, "abc");
    ctx = NULL; r = pmbstok_s(d, (const unsigned char *)"", &ctx);
    checkret8("m-emptydelim", (char *)r, "abc");
    ok(moff(ctx, d) == 3, "m-emptydelim ctx=%d expected=3\n", moff(ctx, d));
    d[0] = 0; ctx = NULL; errno = 0; r = pmbstok_s(d, (const unsigned char *)":", &ctx); e = errno;
    checkret8("m-empty", (char *)r, NULL);
    ok(e == 0, "m-empty errno=%d\n", e);
    ok(moff(ctx, d) == 0, "m-empty ctx=%d expected=0\n", moff(ctx, d));

    strcpy((char *)d, "ab"); ctx = d; errno = 0; r = pmbstok_s(d, NULL, &ctx); e = errno;
    ok(r == NULL, "m-nulldelim ret=%p\n", r); ok(e == EINVAL, "m-nulldelim errno=%d\n", e); ok(ctx == d, "m-nulldelim ctx changed\n");
    errno = 0; r = pmbstok_s(d, (const unsigned char *)":", NULL); e = errno;
    ok(r == NULL, "m-nullctx ret=%p\n", r); ok(e == EINVAL, "m-nullctx errno=%d\n", e);
    ctx = NULL; errno = 0; r = pmbstok_s(NULL, (const unsigned char *)":", &ctx); e = errno;
    ok(r == NULL, "m-nullboth ret=%p\n", r); ok(e == EINVAL, "m-nullboth errno=%d\n", e); ok(ctx == NULL, "m-nullboth ctx changed\n");

    japanese = pcreate_locale(LC_CTYPE, "Japanese_Japan.932");
    ok(japanese != NULL, "Japanese locale missing\n");
    if (!japanese)
        return;

    memcpy(d, dbinput, sizeof(dbinput));
    ctx = NULL; errno = 0; r = pmbstok_s_l(d, dbdelim, &ctx, japanese); e = errno;
    checkret8("mj-first", (char *)r, "a");
    ok(e == 0, "mj-first errno=%d\n", e);
    ok(moff(ctx, d) == 3, "mj-first ctx=%d expected=3\n", moff(ctx, d));
    memres8("mj-shaped", (const char *)d, (const char *)dbshaped, sizeof(dbshaped));
    r = pmbstok_s_l(NULL, dbdelim, &ctx, japanese);
    checkret8("mj-second", (char *)r, "b");
    ok(moff(ctx, d) == 4, "mj-second ctx=%d expected=4\n", moff(ctx, d));
    errno = 0; r = pmbstok_s_l(NULL, dbdelim, &ctx, japanese); e = errno;
    checkret8("mj-end", (char *)r, NULL);
    ok(e == 0, "mj-end errno=%d\n", e);
    ok(moff(ctx, d) == 4, "mj-end ctx=%d expected=4\n", moff(ctx, d));

    memcpy(d, dbleading, sizeof(dbleading));
    ctx = NULL; errno = 0; r = pmbstok_s_l(d, dbdelim, &ctx, japanese); e = errno;
    ok(r == d + 2, "mj-lead ret=%d expected=2\n", (int)(r ? r - d : -99));
    checkret8("mj-lead-token", (char *)r, "a");
    ok(e == 0, "mj-lead errno=%d\n", e);
    ok(moff(ctx, d) == 3, "mj-lead ctx=%d expected=3\n", moff(ctx, d));
    ok(d[0] == 0x82 && d[1] == 0xa1, "mj-lead preserves=%02x,%02x\n", d[0], d[1]);

    memcpy(d, dbtrailinput, sizeof(dbtrailinput));
    ctx = NULL; errno = 0; r = pmbstok_s_l(d, (const unsigned char *)"x", &ctx, japanese); e = errno;
    ok(r == d, "mj-trail ret=%d expected=0\n", (int)(r ? r - d : -99));
    ok(!memcmp(d, dbtrailinput, sizeof(dbtrailinput)), "mj-trail memory differs\n");
    ok(e == 0, "mj-trail errno=%d\n", e);
    ok(moff(ctx, d) == 3, "mj-trail ctx=%d expected=3\n", moff(ctx, d));


    memcpy(d, dbtraininput, sizeof(dbtraininput));
    ctx = NULL; errno = 0; r = pmbstok_s_l(d, dbdelim, &ctx, japanese); e = errno;
    ok(r == d, "mj-dbleadtrail ret=%d expected=0\n", (int)(r ? r - d : -99));
    ok(!memcmp(d, dbtraininput, sizeof(dbtraininput)), "mj-dbleadtrail memory differs\n");
    ok(e == 0, "mj-dbleadtrail errno=%d\n", e);
    ok(moff(ctx, d) == 3, "mj-dbleadtrail ctx=%d expected=3\n", moff(ctx, d));

    memcpy(d, leadtailinput, sizeof(leadtailinput));
    ctx = NULL; errno = 0; r = pmbstok_s_l(d, (const unsigned char *)":", &ctx, japanese); e = errno;
    checkret8("mj-leadtail", (char *)r, "a");
    ok(e == 0, "mj-leadtail errno=%d\n", e);
    ok(moff(ctx, d) == 1, "mj-leadtail ctx=%d expected=1\n", moff(ctx, d));
    ok(d[1] == 0, "mj-leadtail out1=%02x\n", d[1]);

    strcpy((char *)d, "ab");
    ctx = NULL; errno = 0; r = pmbstok_s_l(d, baddelim, &ctx, japanese); e = errno;
    checkret8("mj-baddelim", (char *)r, "ab");
    ok(e == EILSEQ, "mj-baddelim errno=%d\n", e);
    ok(moff(ctx, d) == 2, "mj-baddelim ctx=%d expected=2\n", moff(ctx, d));
    ok(d[0] == 'a' && d[1] == 'b' && d[2] == 0, "mj-baddelim memory=%02x,%02x,%02x\n", d[0], d[1], d[2]);

    memcpy(d, leadonly, sizeof(leadonly));
    ctx = NULL; errno = 0; r = pmbstok_s_l(d, (const unsigned char *)":", &ctx, japanese); e = errno;
    ok(r == NULL, "mj-lonelead ret=%p\n", r);
    ok(e == 0, "mj-lonelead errno=%d\n", e);
    ok(moff(ctx, d) == 0, "mj-lonelead ctx=%d expected=0\n", moff(ctx, d));
    ok(d[0] == 0, "mj-lonelead out0=%02x\n", d[0]);
    _free_locale(japanese);
}

START_TEST(secure_token)
{
    if (!load()) { skip("secure token exports missing\n"); return; }

    if (pmbstok_s && pmbstok_s_l && pcreate_locale)
        test_mbstok();

    if (pstrtok_s)
    {
        static const char shaped[21] = {':',':','a','l','p','h','a',0,'b','e','t','a',0,':','g','a','m','m','a',0,0};
        char d[32], *ctx, *r; int e;
        strcpy(d, "::alpha:beta::gamma:");
        ctx = NULL; errno = 0; r = pstrtok_s(d, ":", &ctx); e = errno;
        checkret8("8-first", r, "alpha");
        ok(e == 0, "8-first errno=%d\n", e);
        ok(ctx - d == 8, "8-first ctx=%d expected=8\n", (int)(ctx - d));
        strcpy(d, "::alpha:beta::gamma:");
        ctx = NULL; r = pstrtok_s(d, ":", &ctx);
        r = pstrtok_s(NULL, ":", &ctx);
        checkret8("8-second", r, "beta");
        ok(ctx - d == 13, "8-second ctx=%d expected=13\n", (int)(ctx - d));
        r = pstrtok_s(NULL, ":", &ctx);
        checkret8("8-third", r, "gamma");
        ok(ctx - d == 20, "8-third ctx=%d expected=20\n", (int)(ctx - d));
        errno = 0; r = pstrtok_s(NULL, ":", &ctx); e = errno;
        checkret8("8-end", r, NULL);
        ok(e == 0, "8-end errno=%d\n", e);
        ok(ctx - d == 20, "8-end ctx=%d expected=20\n", (int)(ctx - d));
        memres8("8-shaped", d, shaped, sizeof(shaped));

        strcpy(d, "abc");
        ctx = NULL; r = pstrtok_s(d, ":", &ctx);
        checkret8("8-nodelim", r, "abc");
        ok(ctx - d == 3, "8-nodelim ctx=%d expected=3\n", (int)(ctx - d));
        r = pstrtok_s(NULL, ":", &ctx);
        checkret8("8-nodelim-end", r, NULL);
        strcpy(d, "abc");
        ctx = NULL; r = pstrtok_s(d, "", &ctx);
        checkret8("8-emptydelim", r, "abc");
        ok(ctx - d == 3, "8-emptydelim ctx=%d expected=3\n", (int)(ctx - d));
        d[0] = 0; ctx = NULL; errno = 0; r = pstrtok_s(d, ":", &ctx); e = errno;
        checkret8("8-empty", r, NULL);
        ok(e == 0, "8-empty errno=%d\n", e);
        ok(ctx - d == 0, "8-empty ctx=%d expected=0\n", (int)(ctx - d));

        strcpy(d, "ab"); ctx = d; errno = 0; r = pstrtok_s(d, NULL, &ctx); e = errno;
        ok(r == NULL, "8-nulldelim ret=%p\n", r); ok(e == EINVAL, "8-nulldelim errno=%d\n", e); ok(ctx == d, "8-nulldelim ctx changed\n");
        errno = 0; r = pstrtok_s(d, ":", NULL); e = errno;
        ok(r == NULL, "8-nullctx ret=%p\n", r); ok(e == EINVAL, "8-nullctx errno=%d\n", e);
        ctx = NULL; errno = 0; r = pstrtok_s(NULL, ":", &ctx); e = errno;
        ok(r == NULL, "8-nullboth ret=%p\n", r); ok(e == EINVAL, "8-nullboth errno=%d\n", e); ok(ctx == NULL, "8-nullboth ctx changed\n");
    }
    else skip("strtok_s missing\n");

    if (pwcstok_s)
    {
        static const wchar_t shaped[21] = {L':',L':',L'a',L'l',L'p',L'h',L'a',0,L'b',L'e',L't',L'a',0,L':',L'g',L'a',L'm',L'm',L'a',0,0};
        wchar_t d[32], *ctx, *r; int e;
        wcscpy(d, L"::alpha:beta::gamma:");
        ctx = NULL; errno = 0; r = pwcstok_s(d, L":", &ctx); e = errno;
        checkretw("w-first", r, L"alpha");
        ok(e == 0, "w-first errno=%d\n", e);
        ok(ctx - d == 8, "w-first ctx=%d expected=8\n", (int)(ctx - d));
        wcscpy(d, L"::alpha:beta::gamma:");
        ctx = NULL; r = pwcstok_s(d, L":", &ctx);
        r = pwcstok_s(NULL, L":", &ctx);
        checkretw("w-second", r, L"beta");
        ok(ctx - d == 13, "w-second ctx=%d expected=13\n", (int)(ctx - d));
        r = pwcstok_s(NULL, L":", &ctx);
        checkretw("w-third", r, L"gamma");
        ok(ctx - d == 20, "w-third ctx=%d expected=20\n", (int)(ctx - d));
        errno = 0; r = pwcstok_s(NULL, L":", &ctx); e = errno;
        checkretw("w-end", r, NULL);
        ok(e == 0, "w-end errno=%d\n", e);
        ok(ctx - d == 20, "w-end ctx=%d expected=20\n", (int)(ctx - d));
        memresw("w-shaped", d, shaped, sizeof(shaped) / sizeof(shaped[0]));

        wcscpy(d, L"abc");
        ctx = NULL; r = pwcstok_s(d, L":", &ctx);
        checkretw("w-nodelim", r, L"abc");
        ok(ctx - d == 3, "w-nodelim ctx=%d expected=3\n", (int)(ctx - d));
        r = pwcstok_s(NULL, L":", &ctx);
        checkretw("w-nodelim-end", r, NULL);
        wcscpy(d, L"abc");
        ctx = NULL; r = pwcstok_s(d, L"", &ctx);
        checkretw("w-emptydelim", r, L"abc");
        ok(ctx - d == 3, "w-emptydelim ctx=%d expected=3\n", (int)(ctx - d));
        d[0] = 0; ctx = NULL; errno = 0; r = pwcstok_s(d, L":", &ctx); e = errno;
        checkretw("w-empty", r, NULL);
        ok(e == 0, "w-empty errno=%d\n", e);
        ok(ctx - d == 0, "w-empty ctx=%d expected=0\n", (int)(ctx - d));

        wcscpy(d, L"ab"); ctx = d; errno = 0; r = pwcstok_s(d, NULL, &ctx); e = errno;
        ok(r == NULL, "w-nulldelim ret=%p\n", r); ok(e == EINVAL, "w-nulldelim errno=%d\n", e); ok(ctx == d, "w-nulldelim ctx changed\n");
        errno = 0; r = pwcstok_s(d, L":", NULL); e = errno;
        ok(r == NULL, "w-nullctx ret=%p\n", r); ok(e == EINVAL, "w-nullctx errno=%d\n", e);
        ctx = NULL; errno = 0; r = pwcstok_s(NULL, L":", &ctx); e = errno;
        ok(r == NULL, "w-nullboth ret=%p\n", r); ok(e == EINVAL, "w-nullboth errno=%d\n", e); ok(ctx == NULL, "w-nullboth ctx changed\n");
    }
    else skip("wcstok_s missing\n");
}
