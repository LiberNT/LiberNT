/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for secure restartable multibyte string conversion
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

typedef int (CDECL *MBSRTOWCSFN)(size_t *, wchar_t *, size_t, const char **, size_t, mbstate_t *);
typedef int (CDECL *MBSTOWCSFN)(size_t *, wchar_t *, size_t, const char *, size_t);
typedef int (CDECL *WCSTOMBSFN)(size_t *, char *, size_t, const wchar_t *, size_t);

static MBSRTOWCSFN pmbsrtowcs_s;
static MBSTOWCSFN pmbstowcs_s;
static WCSTOMBSFN pwcstombs_s;
static unsigned InvalidParameters;

static void __cdecl CountInvalidParameter(const wchar_t *Expression,
                                          const wchar_t *Function,
                                          const wchar_t *File,
                                          unsigned Line,
                                          uintptr_t Reserved)
{
    ++InvalidParameters;
}

static int load(void)
{
    HMODULE m = LoadLibraryA(TEST_DLL_NAME);

    ok(m != NULL, "load failed\n");
    if (!m) return 0;
    pmbsrtowcs_s = (MBSRTOWCSFN)GetProcAddress(m, "mbsrtowcs_s");
    pmbstowcs_s = (MBSTOWCSFN)GetProcAddress(m, "mbstowcs_s");
    pwcstombs_s = (WCSTOMBSFN)GetProcAddress(m, "wcstombs_s");
    ok(pmbsrtowcs_s != NULL, "mbsrtowcs_s missing\n");
    ok(pmbstowcs_s != NULL, "mbstowcs_s missing\n");
    ok(pwcstombs_s != NULL, "wcstombs_s missing\n");
    return pmbsrtowcs_s && pmbstowcs_s && pwcstombs_s;
}

static int wide_is_ascii(const wchar_t *wide, const char *ascii)
{
    size_t i;

    for (i = 0; ascii[i]; i++)
        if (wide[i] != (unsigned char)ascii[i])
            return 0;
    return wide[i] == 0;
}

static int narrow_is_ascii(const char *narrow, const char *ascii)
{
    size_t i;

    for (i = 0; ascii[i]; i++)
        if (narrow[i] != ascii[i])
            return 0;
    return narrow[i] == 0;
}


static int wide8(const wchar_t *out, const wchar_t *expect)
{
    return !memcmp(out, expect, 8 * sizeof(*out));
}

static int narrow8(const char *out, const char *expect)
{
    return !memcmp(out, expect, 8);
}

static void check_mbs_boundary(const char *name, const char *input, size_t size, size_t count,
                               int expect_ret, int expect_errno, size_t expect_conv,
                               const wchar_t *expect)
{
    wchar_t out[10];
    size_t conv = 777;
    int ret, err;

    memset(out, 0x55, sizeof(out));
    errno = 7;
    ret = pmbstowcs_s(&conv, out, size, input, count);
    err = errno;
    ok(ret == expect_ret, "%s ret=%d expected=%d\n", name, ret, expect_ret);
    ok(err == expect_errno, "%s errno=%d expected=%d\n", name, err, expect_errno);
    ok(conv == expect_conv, "%s conv=%u expected=%u\n", name, (unsigned)conv, (unsigned)expect_conv);
    ok(wide8(out, expect), "%s words=%x %x %x %x %x %x %x %x\n", name,
       (unsigned int)out[0], (unsigned int)out[1], (unsigned int)out[2], (unsigned int)out[3],
       (unsigned int)out[4], (unsigned int)out[5], (unsigned int)out[6], (unsigned int)out[7]);
}

static void check_wcs_boundary(const char *name, const wchar_t *input, size_t size, size_t count,
                               int expect_ret, int expect_errno, size_t expect_conv,
                               const char *expect)
{
    char out[12];
    size_t conv = 777;
    int ret, err;

    memset(out, 0x55, sizeof(out));
    errno = 7;
    ret = pwcstombs_s(&conv, out, size, input, count);
    err = errno;
    ok(ret == expect_ret, "%s ret=%d expected=%d\n", name, ret, expect_ret);
    ok(err == expect_errno, "%s errno=%d expected=%d\n", name, err, expect_errno);
    ok(conv == expect_conv, "%s conv=%u expected=%u\n", name, (unsigned)conv, (unsigned)expect_conv);
    ok(narrow8(out, expect), "%s bytes=%02x %02x %02x %02x %02x %02x %02x %02x\n", name,
       (unsigned char)out[0], (unsigned char)out[1], (unsigned char)out[2], (unsigned char)out[3],
       (unsigned char)out[4], (unsigned char)out[5], (unsigned char)out[6], (unsigned char)out[7]);
}

static void fill_state(mbstate_t *state)
{
    memset(state, 0x5a, sizeof(*state));
}

static int state_is_filled(const mbstate_t *state)
{
    const unsigned char *bytes = (const unsigned char *)state;
    size_t i;

    for (i = 0; i < sizeof(*state); i++)
        if (bytes[i] != 0x5a)
            return 0;
    return 1;
}

static void check_mbsr_boundary(const char *name, const char *input, size_t len, size_t count,
                                int expect_ret, int expect_errno, size_t expect_conv,
                                int expect_pos, const wchar_t *expect)
{
    wchar_t out[10];
    mbstate_t state;
    const char *p = input;
    size_t conv = 777;
    int ret, err;

    memset(out, 0x55, sizeof(out));
    fill_state(&state);
    errno = 7;
    ret = pmbsrtowcs_s(&conv, out, len, &p, count, &state);
    err = errno;
    ok(ret == expect_ret, "%s ret=%d expected=%d\n", name, ret, expect_ret);
    ok(err == expect_errno, "%s errno=%d expected=%d\n", name, err, expect_errno);
    ok(conv == expect_conv, "%s conv=%u expected=%u\n", name, (unsigned)conv, (unsigned)expect_conv);
    if (expect_pos == -1)
        ok(p == NULL, "%s pos not null\n", name);
    else
        ok(p == input + expect_pos, "%s pos=%d expected=%d\n", name, (int)(p ? p - input : -99), expect_pos);
    ok(state_is_filled(&state), "%s state changed\n", name);
    ok(wide8(out, expect), "%s words=%x %x %x %x %x %x %x %x\n", name,
       (unsigned int)out[0], (unsigned int)out[1], (unsigned int)out[2], (unsigned int)out[3],
       (unsigned int)out[4], (unsigned int)out[5], (unsigned int)out[6], (unsigned int)out[7]);
}

static void test_boundary_residue(void)
{
    static const wchar_t mbs_success[]={L'a',L'b',L'c',0,0x5555,0x5555,0x5555,0x5555};
    static const wchar_t mbs_trunc[]={L'h',L'a',L'l',L'l',0,0x5555,0x5555,0x5555};
    static const wchar_t mbs_exacterr[]={0,L'a',L'l',L'l',0x5555,0x5555,0x5555,0x5555};
    static const wchar_t mbs_short[]={0,L'a',L'l',0x5555,0x5555,0x5555,0x5555,0x5555};
    static const wchar_t mbs_firstzero[]={0,0x5555,0x5555,0x5555,0x5555,0x5555,0x5555,0x5555};
    static const wchar_t unchangedw[]={0x5555,0x5555,0x5555,0x5555,0x5555,0x5555,0x5555,0x5555};
    static const wchar_t mbsr_count2[]={L'a',L'b',0,0x5555,0x5555,0x5555,0x5555,0x5555};
    static const wchar_t mbsr_count0[]={0,0x5555,0x5555,0x5555,0x5555,0x5555,0x5555,0x5555};
    static const wchar_t mbsr_short[]={0,L'a',L'l',0x5555,0x5555,0x5555,0x5555,0x5555};
    static const wchar_t mbsr_trunc[]={0,L'a',L'l',L'l',L'o',0x5555,0x5555,0x5555};
    static const char wcs_success[]={'a','b','c',0,0x55,0x55,0x55,0x55};
    static const char wcs_trunc[]={'h','a','l','l',0,0x55,0x55,0x55};
    static const char wcs_exacterr[]={0,'a','l','l',0x55,0x55,0x55,0x55};
    static const char wcs_short[]={0,'a','l',0x55,0x55,0x55,0x55,0x55};
    static const char firstzero8[]={0,0x55,0x55,0x55,0x55,0x55,0x55,0x55};
    static const char unchanged8[]={0x55,0x55,0x55,0x55,0x55,0x55,0x55,0x55};
    wchar_t out[10];
    mbstate_t state;
    const char *p;
    const char *input;
    size_t conv;
    int ret, err;

    check_mbs_boundary("mbs-success-residue","abc",6,6,0,7,4,mbs_success);
    check_mbs_boundary("mbs-trunc-residue","hallo",5,(size_t)-1,STRUNCATE,7,5,mbs_trunc);
    check_mbs_boundary("mbs-exacterr-residue","hallo",4,4,ERANGE,ERANGE,0,mbs_exacterr);
    check_mbs_boundary("mbs-short-residue","hallo",3,5,ERANGE,ERANGE,0,mbs_short);
    check_mbs_boundary("mbs-nullsrc-residue",NULL,6,6,EINVAL,EINVAL,0,mbs_firstzero);
    check_mbs_boundary("mbs-size0-residue","abc",0,6,EINVAL,EINVAL,777,unchangedw);

    check_wcs_boundary("wcs-success-residue",L"abc",16,16,0,7,4,wcs_success);
    check_wcs_boundary("wcs-trunc-residue",L"hallo",5,(size_t)-1,STRUNCATE,7,5,wcs_trunc);
    check_wcs_boundary("wcs-exacterr-residue",L"hallo",4,4,ERANGE,ERANGE,0,wcs_exacterr);
    check_wcs_boundary("wcs-short-residue",L"hallo",3,5,ERANGE,ERANGE,0,wcs_short);
    check_wcs_boundary("wcs-nullsrc-residue",NULL,16,16,EINVAL,EINVAL,0,firstzero8);
    check_wcs_boundary("wcs-size0-residue",L"abc",0,6,EINVAL,EINVAL,777,unchanged8);
    check_wcs_boundary("wcs-eilseq-residue",L"a\x100x",8,8,EILSEQ,EILSEQ,0,firstzero8);

    check_mbsr_boundary("mbsr-success-residue","abc",6,6,0,7,4,-1,mbs_success);
    check_mbsr_boundary("mbsr-count2-residue","abc",10,2,0,7,3,2,mbsr_count2);
    check_mbsr_boundary("mbsr-count0-residue","abc",10,0,0,7,1,0,mbsr_count0);
    check_mbsr_boundary("mbsr-short-residue","hallo",3,5,0,7,4,3,mbsr_short);
    check_mbsr_boundary("mbsr-trunc-residue","hallo",5,(size_t)-1,0,7,6,5,mbsr_trunc);
    check_mbsr_boundary("mbsr-nullsize-residue","abc",0,7,EINVAL,EINVAL,(size_t)-1,0,unchangedw);

    memset(out, 0x55, sizeof(out));
    conv = 777;
    fill_state(&state);
    input = "abc";
    p = input;
    errno = 7;
    ret = pmbsrtowcs_s(&conv, NULL, 5, &p, 7, &state);
    err = errno;
    ok(ret == EINVAL, "mbsr-nullout-residue ret=%d\n", ret);
    ok(err == EINVAL, "mbsr-nullout-residue errno=%d\n", err);
    ok(conv == (size_t)-1, "mbsr-nullout-residue conv=%u\n", (unsigned)conv);
    ok(p == input, "mbsr-nullout-residue pos=%d expected=0\n", (int)(p ? p - input : -99));
    ok(state_is_filled(&state), "mbsr-nullout-residue state changed\n");
    ok(wide8(out, unchangedw), "mbsr-nullout-residue words=%x %x %x %x\n",
       (unsigned int)out[0], (unsigned int)out[1], (unsigned int)out[2], (unsigned int)out[3]);
}

static void probe_mbsrtowcs(const char *name, const char *input, size_t len, size_t count,
                            int expect_ret, int expect_errno, size_t expect_conv,
                            int expect_pos, const char *expect_out)
{
    wchar_t out[8];
    mbstate_t state = {0};
    const char *p = input;
    size_t conv = 777;
    int ret, err;

    memset(out, 0x55, sizeof(out));
    errno = 0;
    ret = pmbsrtowcs_s(&conv, out, len, &p, count, &state);
    err = errno;
    ok(ret == expect_ret, "%s ret=%d expected=%d\n", name, ret, expect_ret);
    ok(err == expect_errno, "%s errno=%d expected=%d\n", name, err, expect_errno);
    ok(conv == expect_conv, "%s conv=%u expected=%u\n", name, (unsigned)conv, (unsigned)expect_conv);
    if (expect_pos == -2)
        ok(p == NULL, "%s pos not null\n", name);
    else if (expect_pos >= 0)
        ok(p == input + expect_pos, "%s pos=%d expected=%d\n", name, (int)(p ? p - input : -99), expect_pos);
    if (expect_out)
        ok(wide_is_ascii(out, expect_out), "%s out0=%x out1=%x out2=%x out3=%x out4=%x\n",
           name, out[0], out[1], out[2], out[3], out[4]);
}

static void test_mbsrtowcs(void)
{
    wchar_t out[8];
    mbstate_t state;
    const char *p;
    size_t conv;
    int ret, err;

    fill_state(&state);

    probe_mbsrtowcs("mbsr-full", "abc", 6, 6, 0, 0, 4, -2, "abc");
    probe_mbsrtowcs("mbsr-count2", "abc", 10, 2, 0, 0, 3, 2, "ab");
    probe_mbsrtowcs("mbsr-count0", "abc", 10, 0, 0, 0, 1, 0, "");
    probe_mbsrtowcs("mbsr-short", "hallo", 3, 5, 0, 0, 4, -1, "");
    probe_mbsrtowcs("mbsr-truncate", "hallo", 5, (size_t)-1, 0, 0, 6, 5, "");

    p = "abc";
    conv = 777;
    errno = 0;
    ret = pmbsrtowcs_s(&conv, NULL, 0, &p, 7, &state);
    err = errno;
    ok(ret == 0, "mbsr-query ret=%d\n", ret);
    ok(err == 0, "mbsr-query errno=%d\n", err);
    ok(conv == 4, "mbsr-query conv=%u\n", (unsigned)conv);
    ok(p != NULL && !strcmp(p, "abc"), "mbsr-query pos changed\n");

    p = "abc";
    conv = 777;
    errno = 0;
    ret = pmbsrtowcs_s(&conv, NULL, 5, &p, 7, &state);
    err = errno;
    ok(ret == EINVAL, "mbsr-nullsize ret=%d\n", ret);
    ok(err == EINVAL, "mbsr-nullsize errno=%d\n", err);
    ok(conv == (size_t)-1, "mbsr-nullsize conv=%u\n", (unsigned)conv);

    memset(out, 0x55, sizeof(out));
    conv = 777;
    errno = 0;
    ret = pmbsrtowcs_s(&conv, out, 6, NULL, 6, &state);
    err = errno;
    ok(ret == EINVAL, "mbsr-nullmbstr ret=%d\n", ret);
    ok(err == EINVAL, "mbsr-nullmbstr errno=%d\n", err);
    ok(conv == (size_t)-1, "mbsr-nullmbstr conv=%u\n", (unsigned)conv);
    ok(out[0] == 0, "mbsr-nullmbstr out0=%x\n", out[0]);

    p = NULL;
    memset(out, 0x55, sizeof(out));
    conv = 777;
    errno = 0;
    ret = pmbsrtowcs_s(&conv, out, 6, &p, 6, &state);
    err = errno;
    ok(ret == 0, "mbsr-nullindirect ret=%d\n", ret);
    ok(err == 0, "mbsr-nullindirect errno=%d\n", err);
    ok(conv == 1, "mbsr-nullindirect conv=%u\n", (unsigned)conv);
    ok(out[0] == 0, "mbsr-nullindirect out0=%x\n", out[0]);

    p = "abc";
    memset(out, 0x55, sizeof(out));
    errno = 0;
    ret = pmbsrtowcs_s(NULL, out, 6, &p, 6, NULL);
    err = errno;
    ok(ret == 0, "mbsr-nullretstate ret=%d\n", ret);
    ok(err == 0, "mbsr-nullretstate errno=%d\n", err);
    ok(p == NULL, "mbsr-nullretstate pos\n");
    ok(wide_is_ascii(out, "abc"), "mbsr-nullretstate out\n");
}


static void probe_mbstowcs(const char *name,const char *input,size_t size,size_t count,
                           int expect_ret,int expect_errno,size_t expect_conv,const char *expect_out)
{
    wchar_t out[10];size_t conv=777;int ret,err;
    memset(out,0x55,sizeof(out));errno=0;
    ret=pmbstowcs_s(&conv,out,size,input,count);err=errno;
    ok(ret==expect_ret,"%s ret=%d expected=%d\n",name,ret,expect_ret);
    ok(err==expect_errno,"%s errno=%d expected=%d\n",name,err,expect_errno);
    ok(conv==expect_conv,"%s conv=%u expected=%u\n",name,(unsigned)conv,(unsigned)expect_conv);
    if(expect_out)ok(wide_is_ascii(out,expect_out),"%s out0=%x out1=%x out2=%x out3=%x out4=%x\n",name,out[0],out[1],out[2],out[3],out[4]);
}
static void probe_wcstombs(const char *name,const wchar_t *input,size_t size,size_t count,
                           int expect_ret,int expect_errno,size_t expect_conv,const char *expect_out)
{
    char out[16];size_t conv=777;int ret,err;
    memset(out,0x55,sizeof(out));errno=0;
    ret=pwcstombs_s(&conv,out,size,input,count);err=errno;
    ok(ret==expect_ret,"%s ret=%d expected=%d\n",name,ret,expect_ret);
    ok(err==expect_errno,"%s errno=%d expected=%d\n",name,err,expect_errno);
    ok(conv==expect_conv,"%s conv=%u expected=%u\n",name,(unsigned)conv,(unsigned)expect_conv);
    if(expect_out)ok(narrow_is_ascii(out,expect_out),"%s out=%02x,%02x,%02x,%02x,%02x\n",name,(unsigned char)out[0],(unsigned char)out[1],(unsigned char)out[2],(unsigned char)out[3],(unsigned char)out[4]);
}
static void test_bulk_secure_conversion(void)
{
    wchar_t wide[8];char narrow[16];size_t conv;int ret,err;
    probe_mbstowcs("mbs-full","abc",6,6,0,0,4,"abc");
    probe_mbstowcs("mbs-count2","abc",10,2,0,0,3,"ab");
    probe_mbstowcs("mbs-count0","abc",10,0,0,0,1,"");
    probe_mbstowcs("mbs-exact","abc",4,3,0,0,4,"abc");
    probe_mbstowcs("mbs-nullsrc",NULL,6,6,EINVAL,EINVAL,0,"");
    probe_mbstowcs("mbs-size0","abc",0,6,EINVAL,EINVAL,777,NULL);
    probe_mbstowcs("mbs-short","hallo",3,5,ERANGE,ERANGE,0,"");
    probe_mbstowcs("mbs-exacterr","hallo",4,4,ERANGE,ERANGE,0,"");
    probe_mbstowcs("mbs-trunc","hallo",5,(size_t)-1,STRUNCATE,0,5,"hall");
    probe_mbstowcs("mbs-truncfit","hallo",6,(size_t)-1,0,0,6,"hallo");
    memset(wide, 0x55, sizeof(wide));conv=777;errno=0;ret=pmbstowcs_s(&conv,wide,8,"\x81",8);err=errno;
    ok(ret==0,"mbs-byte81 ret=%d\n",ret);ok(err==0,"mbs-byte81 errno=%d\n",err);ok(conv==2,"mbs-byte81 conv=%u\n",(unsigned)conv);
    ok(wide[0]==0x81,"mbs-byte81 out0=%x\n",wide[0]);ok(wide[1]==0,"mbs-byte81 out1=%x\n",wide[1]);

    conv=777;errno=0;ret=pmbstowcs_s(&conv,NULL,0,"abc",7);err=errno;
    ok(ret==0,"mbs-query ret=%d\n",ret);ok(err==0,"mbs-query errno=%d\n",err);ok(conv==4,"mbs-query conv=%u\n",(unsigned)conv);
    conv = 777;
    errno = 0;
    ret = pmbstowcs_s(&conv, NULL, 0, NULL, 7);
    err = errno;
    ok(ret == EINVAL && err == EINVAL, "null source query returned %d, errno %d\n", ret, err);
    ok(conv == 0, "null source query length %Iu\n", conv);
    conv=777;errno=0;ret=pmbstowcs_s(&conv,NULL,5,"abc",7);err=errno;
    ok(ret==EINVAL,"mbs-nullout ret=%d\n",ret);ok(err==EINVAL,"mbs-nullout errno=%d\n",err);ok(conv==777,"mbs-nullout conv=%u\n",(unsigned)conv);
    conv=777;errno=0;ret=pmbstowcs_s(NULL,wide,6,"abc",6);err=errno;
    ok(ret==0,"mbs-nullret ret=%d\n",ret);ok(err==0,"mbs-nullret errno=%d\n",err);ok(wide_is_ascii(wide,"abc"),"mbs-nullret out\n");

    probe_wcstombs("wcs-full",L"abc",16,16,0,0,4,"abc");
    probe_wcstombs("wcs-count2",L"abc",16,2,0,0,3,"ab");
    probe_wcstombs("wcs-count0",L"abc",16,0,0,0,1,"");
    probe_wcstombs("wcs-exact",L"abc",4,3,0,0,4,"abc");
    probe_wcstombs("wcs-nullsrc",NULL,16,16,EINVAL,EINVAL,0,"");
    probe_wcstombs("wcs-size0",L"abc",0,6,EINVAL,EINVAL,777,NULL);
    probe_wcstombs("wcs-short",L"hallo",3,5,ERANGE,ERANGE,0,"");
    probe_wcstombs("wcs-exacterr",L"hallo",4,4,ERANGE,ERANGE,0,"");
    probe_wcstombs("wcs-trunc",L"hallo",5,(size_t)-1,STRUNCATE,0,5,"hall");
    probe_wcstombs("wcs-truncfit",L"hallo",6,(size_t)-1,0,0,6,"hallo");
    probe_wcstombs("wcs-eilseq",L"a\x100""x",8,8,EILSEQ,EILSEQ,0,"");

    conv=777;errno=0;ret=pwcstombs_s(&conv,NULL,0,L"abc",7);err=errno;
    ok(ret==0,"wcs-query ret=%d\n",ret);ok(err==0,"wcs-query errno=%d\n",err);ok(conv==4,"wcs-query conv=%u\n",(unsigned)conv);
    conv=777;errno=0;ret=pwcstombs_s(&conv,NULL,5,L"abc",7);err=errno;
    ok(ret==EINVAL,"wcs-nullout ret=%d\n",ret);ok(err==EINVAL,"wcs-nullout errno=%d\n",err);ok(conv==777,"wcs-nullout conv=%u\n",(unsigned)conv);
    conv=777;errno=0;ret=pwcstombs_s(NULL,narrow,16,L"abc",16);err=errno;
    ok(ret==0,"wcs-nullret ret=%d\n",ret);ok(err==0,"wcs-nullret errno=%d\n",err);ok(narrow_is_ascii(narrow,"abc"),"wcs-nullret out\n");
}


static void check_handler_edges(void)
{
    wchar_t wide[8];
    char narrow[16];
    size_t conv;
    int ret, err;

    memset(wide, 0x55, sizeof(wide));
    InvalidParameters = 0;
    errno = 7;
    conv = 777;
    ret = pmbstowcs_s(&conv, wide, 0, "abc", 6);
    err = errno;
    ok(ret == EINVAL, "handler-mbs-size0 ret=%d\n", ret);
    ok(err == EINVAL, "handler-mbs-size0 errno=%d\n", err);
    ok(conv == 777, "handler-mbs-size0 conv=%u\n", (unsigned)conv);
    ok(InvalidParameters == 1, "handler-mbs-size0 handlers=%u\n", InvalidParameters);

    memset(wide, 0x55, sizeof(wide));
    InvalidParameters = 0;
    errno = 7;
    conv = 777;
    ret = pmbstowcs_s(&conv, wide, 3, "hallo", 5);
    err = errno;
    ok(ret == ERANGE, "handler-mbs-short ret=%d\n", ret);
    ok(err == ERANGE, "handler-mbs-short errno=%d\n", err);
    ok(conv == 0, "handler-mbs-short conv=%u\n", (unsigned)conv);
    ok(InvalidParameters == 1, "handler-mbs-short handlers=%u\n", InvalidParameters);

    memset(narrow, 0x55, sizeof(narrow));
    InvalidParameters = 0;
    errno = 7;
    conv = 777;
    ret = pwcstombs_s(&conv, narrow, 8, L"a\x100x", 8);
    err = errno;
    ok(ret == EILSEQ, "handler-wcs-eilseq ret=%d\n", ret);
    ok(err == EILSEQ, "handler-wcs-eilseq errno=%d\n", err);
    ok(conv == 0, "handler-wcs-eilseq conv=%u\n", (unsigned)conv);
    ok(InvalidParameters == 0, "handler-wcs-eilseq handlers=%u\n", InvalidParameters);

    InvalidParameters = 0;
    errno = 7;
    conv = 777;
    {
        const char *input = "abc";
        const char *pos = input;
        mbstate_t state = {0};
        ret = pmbsrtowcs_s(&conv, NULL, 5, &pos, 7, &state);
    }
    err = errno;
    ok(ret == EINVAL, "handler-mbsr-nullsize ret=%d\n", ret);
    ok(err == EINVAL, "handler-mbsr-nullsize errno=%d\n", err);
    ok(conv == (size_t)-1, "handler-mbsr-nullsize conv=%u\n", (unsigned)conv);
    ok(InvalidParameters == 1, "handler-mbsr-nullsize handlers=%u\n", InvalidParameters);
}

START_TEST(secure_mbstring)
{
    _invalid_parameter_handler Previous;
    if (!load())
    {
        skip("secure restartable multibyte conversion export missing\n");
        return;
    }
    Previous = _set_thread_local_invalid_parameter_handler(CountInvalidParameter);

    check_handler_edges();
    test_boundary_residue();
    test_mbsrtowcs();
    test_bulk_secure_conversion();
    _set_thread_local_invalid_parameter_handler(Previous);
}
