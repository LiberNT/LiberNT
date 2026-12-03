/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Tests for secure tokenization functions
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <string.h>
#include <wchar.h>

typedef char *(CDECL *TOK8)(char *, const char *, char **);
typedef wchar_t *(CDECL *TOKW)(wchar_t *, const wchar_t *, wchar_t **);
static TOK8 pstrtok_s;
static TOKW pwcstok_s;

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
    HMODULE m = LoadLibraryA(TEST_DLL_NAME);
    ok(m != NULL, "load failed\n");
    if (!m) return 0;
#define G(n,p) p=(void*)GetProcAddress(m,n);ok(p!=NULL,n " missing\n")
    G("strtok_s",pstrtok_s);G("wcstok_s",pwcstok_s);
#undef G
    return pstrtok_s && pwcstok_s;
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

START_TEST(secure_token)
{
    if (!load()) { skip("secure token exports missing\n"); return; }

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
