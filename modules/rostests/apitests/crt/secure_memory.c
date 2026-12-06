/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Tests for secure memory copy functions
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <string.h>

typedef int (CDECL *MEMFN)(void *, size_t, const void *, size_t);
static MEMFN pmemcpy_s, pmemmove_s;

static void fillc(char *d) { memset(d, 0x55, 12); }
static void bytes(const char *n, int got, int err, int ret, const char *d, const char *exp)
{
    ok(got == ret, "%s ret=%d expected=%d\n", n, got, ret);
    ok(err == ret, "%s errno=%d expected=%d\n", n, err, ret);
    if (exp) ok(!memcmp(d, exp, 12), "%s bytes %02x %02x %02x %02x %02x %02x %02x %02x\n", n,
        (unsigned char)d[0], (unsigned char)d[1], (unsigned char)d[2], (unsigned char)d[3],
        (unsigned char)d[4], (unsigned char)d[5], (unsigned char)d[6], (unsigned char)d[7]);
}

static int load(void)
{
    HMODULE m = LoadLibraryA(TEST_DLL_NAME);
    ok(m != NULL, "load failed\n");
    if (!m) return 0;
#define G(x) p##x=(void*)GetProcAddress(m,#x);ok(p##x!=NULL,#x " missing\n")
    G(memcpy_s);G(memmove_s);
#undef G
    return pmemcpy_s && pmemmove_s;
}

START_TEST(secure_memory)
{
    char c[12], z[12];
    int r, e;
    static const char copied[]={'a','b','c',0x55,0x55,0x55,0x55,0x55,0x55,0x55,0x55,0x55};
    static const char full[]={'a','b','c','d','e','f','g','h',0x55,0x55,0x55,0x55};
    static const char zero8[]={0,0,0,0,0,0,0,0,0x55,0x55,0x55,0x55};
    static const char same[]={0x55,0x55,0x55,0x55,0x55,0x55,0x55,0x55,0x55,0x55,0x55,0x55};

    if (!load()) { skip("secure memory exports missing\n"); return; }

#define C(fn,size,src,count,expect,exp) do{fillc(c);errno=0;r=fn(c,size,src,count);e=errno;bytes(#fn "-" #expect "-" #count,r,e,expect,c,exp);}while(0)
    memcpy(z,"abcdefgh",8);

    C(pmemcpy_s,8,z,3,0,copied);
    C(pmemcpy_s,8,z,8,0,full);
    C(pmemcpy_s,4,z,5,ERANGE,NULL);
    C(pmemcpy_s,8,NULL,4,EINVAL,NULL);
    C(pmemcpy_s,8,z,0,0,same);
    C(pmemmove_s,8,z,3,0,copied);
    C(pmemmove_s,4,z,5,ERANGE,NULL);
    C(pmemmove_s,8,NULL,4,EINVAL,NULL);
    C(pmemmove_s,8,z,0,0,same);

    fillc(c); errno=0; r=pmemcpy_s(c,8,NULL,4); e=errno; bytes("memcpy-null-src-zero",r,e,EINVAL,c,zero8);
    fillc(c); errno=0; r=pmemcpy_s(c,8,z,9); e=errno; bytes("memcpy-range-zero",r,e,ERANGE,c,zero8);
    fillc(c); errno=0; r=pmemmove_s(c,8,NULL,4); e=errno; bytes("memmove-null-src-content",r,e,EINVAL,c,same);
    fillc(c); errno=0; r=pmemmove_s(c,8,z,9); e=errno; bytes("memmove-range-content",r,e,ERANGE,c,same);
}
