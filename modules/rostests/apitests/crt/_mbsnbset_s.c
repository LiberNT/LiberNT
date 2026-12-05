/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Test _mbsnbset_s and _mbsnbset_s_l edge cases
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */
#include <apitest.h>
#include <locale.h>

typedef int (CDECL *PFN)(unsigned char *, size_t, unsigned int, size_t);
typedef int (CDECL *PFNL)(unsigned char *, size_t, unsigned int, size_t, void *);
typedef char *(CDECL *PFNSETLOC)(int, const char *);
typedef void *(CDECL *PFNCREATE)(int, const char *);
typedef void (CDECL *PFNFREE)(void *);
static PFN pfn; static PFNL pfn_l; static PFNSETLOC pfn_setlocale; static PFNCREATE pfn_create; static PFNFREE pfn_free;

static void checkit(const char *name, const unsigned char *input, size_t size,
                    unsigned int value, size_t count, void *loc, int plain,
                    int expected_ret, int expected_err, const unsigned char *expected)
{
    unsigned char b[16]; int ret, err, expected_errno;
    memcpy(b, input, sizeof(b)); *_errno() = 7;
    ret = plain ? pfn(b, size, value, count) : pfn_l(b, size, value, count, loc);
    err = *_errno();
    expected_errno = expected_err == 0 ? 7 : expected_err;
    ok(ret == expected_ret, "%s: ret %d, expected %d\n", name, ret, expected_ret);
    ok(err == expected_errno, "%s: errno %d, expected %d\n", name, err, expected_errno);
    ok(!memcmp(b, expected, sizeof(b)), "%s: hex %02x %02x %02x %02x %02x %02x %02x %02x\n",
       name, b[0], b[1], b[2], b[3], b[4], b[5], b[6], b[7]);
}
static void bytes(unsigned char *out, const unsigned char *in, unsigned char v, size_t n)
{ memcpy(out, in, 16); memset(out, v, n); }
static void pairs(unsigned char *out, const unsigned char *in, unsigned int v, size_t n)
{ size_t i; memcpy(out, in, 16); for (i = 0; i < n; i++) { out[i*2]=(unsigned char)(v>>8); out[i*2+1]=(unsigned char)v; } }

START_TEST(_mbsnbset_s)
{
    HMODULE dll = LoadLibraryA(TEST_DLL_NAME);
    static const unsigned char allA[16] = {'A','A','A','A','A','A','A','A','A','A','A','A','A','A','A','A'};
    static const unsigned char abc[16] = {'a','b','c',0};
    static const unsigned char ascii4[16] = {'a','b','c','d',0};
    static const unsigned char fourdb[16] = {0x82,0xa0,0x82,0xa1,0x82,0xa2,0x82,0xa3,0};
    unsigned char expected[16], invalid[16];
    void *loc; int ret, err; char *locale;

    ok(dll != NULL, "LoadLibraryA(%s) failed\n", TEST_DLL_NAME);
    if (!dll) return;
    pfn=(PFN)GetProcAddress(dll,"_mbsnbset_s"); pfn_l=(PFNL)GetProcAddress(dll,"_mbsnbset_s_l");
    pfn_setlocale=(PFNSETLOC)GetProcAddress(dll,"setlocale"); pfn_create=(PFNCREATE)GetProcAddress(dll,"_create_locale");
    pfn_free=(PFNFREE)GetProcAddress(dll,"_free_locale");
    ok(pfn != NULL, "missing _mbsnbset_s\n"); ok(pfn_l != NULL, "missing _mbsnbset_s_l\n");
    ok(pfn_setlocale != NULL && pfn_create != NULL, "missing locale helpers\n");
    if (!pfn || !pfn_l || !pfn_setlocale || !pfn_create) return;

    *_errno()=7; ret=pfn_l(NULL,0,'x',0,NULL); err=*_errno();
    ok(ret == 0 && err == 7, "null count zero ret %d errno %d\n", ret, err);
    *_errno()=7; ret=pfn_l(NULL,0,'x',1,NULL); err=*_errno();
    ok(ret == EINVAL && err == EINVAL, "null size zero ret %d errno %d\n", ret, err);
    *_errno()=7; ret=pfn_l(NULL,4,'x',1,NULL); err=*_errno();
    ok(ret == EINVAL && err == EINVAL, "null ret %d errno %d\n", ret, err);
    *_errno()=7; ret=pfn_l(NULL,4,'x',0,NULL); err=*_errno();
    ok(ret == EINVAL && err == EINVAL, "null count zero nonzero size ret %d errno %d\n", ret, err);

    memcpy(expected,allA,16); expected[0]=0;
    checkit("unterminated-count0",allA,4,'x',0,NULL,0,EINVAL,EINVAL,expected);
    checkit("abc-count0",abc,4,'x',0,NULL,0,0,0,abc);
    bytes(expected,abc,'x',1); checkit("abc-count1",abc,4,'x',1,NULL,0,0,0,expected);
    bytes(expected,abc,'x',2); checkit("abc-count2",abc,4,'x',2,NULL,0,0,0,expected);
    bytes(expected,abc,'x',3); checkit("abc-count10",abc,4,'x',10,NULL,0,0,0,expected);
    memcpy(expected,allA,16); expected[0]=0;
    checkit("unterminated-count1",allA,4,'x',1,NULL,0,EINVAL,EINVAL,expected);
    expected[1]='x'; expected[2]='x';
    checkit("unterminated-count10",allA,4,'x',10,NULL,0,EINVAL,EINVAL,expected);

    locale=pfn_setlocale(LC_CTYPE,"Japanese_Japan.932"); ok(locale != NULL, "setlocale failed\n");
    loc=pfn_create(LC_CTYPE,"Japanese_Japan.932"); ok(loc != NULL, "_create_locale failed\n");
    if (!locale || !loc) return;

    bytes(expected,fourdb,0xa4,3); checkit("lnull-bytewise-count3",fourdb,16,0x82a4,3,NULL,0,0,0,expected);
    pairs(expected,fourdb,0x82a4,1); checkit("lexplicit-count2",fourdb,16,0x82a4,2,loc,0,0,0,expected);
    checkit("lexplicit-count3",fourdb,16,0x82a4,3,loc,0,EILSEQ,EILSEQ,expected);
    pairs(expected,fourdb,0x82a4,2); checkit("lexplicit-count4",fourdb,16,0x82a4,4,loc,0,0,0,expected);
    checkit("lexplicit-count5",fourdb,16,0x82a4,5,loc,0,EILSEQ,EILSEQ,expected);
    pairs(expected,fourdb,0x82a4,3); checkit("lexplicit-count6",fourdb,16,0x82a4,6,loc,0,0,0,expected);
    checkit("lexplicit-count1",fourdb,16,0x82a4,1,loc,0,EILSEQ,EILSEQ,fourdb);

    memcpy(invalid,fourdb,16); invalid[0]=0;
    checkit("lexplicit-reversed",fourdb,16,0xa482,2,loc,0,EILSEQ,EILSEQ,invalid);
    checkit("lexplicit-low-zero",fourdb,16,0x8200,2,loc,0,EILSEQ,EILSEQ,invalid);
    checkit("lexplicit-high-not-lead",fourdb,16,0x2041,2,loc,0,EILSEQ,EILSEQ,invalid);
    checkit("lexplicit-high-zero-lead",fourdb,16,0x0082,2,loc,0,EILSEQ,EILSEQ,invalid);

    memcpy(expected,fourdb,16); expected[0]='x'; expected[1]=' ';
    checkit("lexplicit-single-overlap1",fourdb,16,'x',1,loc,0,EILSEQ,EILSEQ,expected);
    memcpy(expected,fourdb,16); expected[0]='x'; expected[1]='x';
    checkit("lexplicit-single-overlap2",fourdb,16,'x',2,loc,0,0,0,expected);
    memcpy(expected,fourdb,16); expected[0]='x'; expected[1]='x'; expected[2]='x'; expected[3]=' ';
    checkit("lexplicit-single-overlap3",fourdb,16,'x',3,loc,0,EILSEQ,EILSEQ,expected);

    pairs(expected,ascii4,0x82a4,1); checkit("lexplicit-ascii-count2",ascii4,16,0x82a4,2,loc,0,0,0,expected);
    checkit("lexplicit-ascii-count3",ascii4,16,0x82a4,3,loc,0,EILSEQ,EILSEQ,expected);
    pairs(expected,ascii4,0x82a4,2); checkit("lexplicit-ascii-count4",ascii4,16,0x82a4,4,loc,0,0,0,expected);

    checkit("plain-valid-high-invalid",fourdb,16,0x82a4,2,NULL,1,EILSEQ,EILSEQ,invalid);
    bytes(expected,fourdb,0x82,3); checkit("plain-high-zero-count3",fourdb,16,0x0082,3,NULL,1,0,0,expected);
    bytes(expected,abc,'x',2); checkit("plain-ascii",abc,4,'x',2,NULL,1,0,0,expected);

    if (pfn_free) pfn_free(loc);
    pfn_setlocale(LC_CTYPE,"C");
}
