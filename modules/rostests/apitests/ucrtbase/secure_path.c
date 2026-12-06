/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for secure path split and composition functions
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#define PBUF 32
typedef int (CDECL *SPLIT8)(const char *, char *, size_t, char *, size_t, char *, size_t, char *, size_t);
typedef int (CDECL *SPLITW)(const wchar_t *, wchar_t *, size_t, wchar_t *, size_t, wchar_t *, size_t, wchar_t *, size_t);
typedef int (CDECL *MAKE8)(char *, size_t, const char *, const char *, const char *, const char *);
typedef int (CDECL *MAKEW)(wchar_t *, size_t, const wchar_t *, const wchar_t *, const wchar_t *, const wchar_t *);
static SPLIT8 p_splitpath_s; static SPLITW p_wsplitpath_s;
static MAKE8 p_makepath_s; static MAKEW p_wmakepath_s;

static unsigned InvalidParameters;

static void __cdecl CountInvalidParameter(const wchar_t *Expression,
                                          const wchar_t *Function,
                                          const wchar_t *File,
                                          unsigned Line,
                                          uintptr_t Reserved)
{
    ++InvalidParameters;
}

static void fill8(char *d) { memset(d, 0x55, PBUF); }
static void fillw(wchar_t *d) { memset(d, 0x55, PBUF * sizeof(*d)); }
static void out8(const char *tag, const char *got, const char *expect)
{
    if (!memchr(got, 0, PBUF))
        ok(0, "%s unterminated bytes %02x %02x %02x %02x %02x %02x %02x %02x\n", tag,
           (unsigned char)got[0], (unsigned char)got[1], (unsigned char)got[2], (unsigned char)got[3],
           (unsigned char)got[4], (unsigned char)got[5], (unsigned char)got[6], (unsigned char)got[7]);
    else
    {
        size_t n = strlen(expect);
        ok(!strcmp(got, expect), "%s got=%s expected=%s\n", tag, got, expect);
        ok((unsigned char)got[n + 1] == 0x55, "%s sentinel=%02x\n", tag, (unsigned char)got[n + 1]);
    }
}
static void outw(const char *tag, const wchar_t *got, const wchar_t *expect)
{
    size_t i, n;
    for (i = 0; i < PBUF; i++) if (!got[i]) break;
    if (i == PBUF)
        ok(0, "%s unterminated words %04x %04x %04x %04x %04x %04x %04x %04x\n", tag,
           (unsigned int)got[0], (unsigned int)got[1], (unsigned int)got[2], (unsigned int)got[3],
           (unsigned int)got[4], (unsigned int)got[5], (unsigned int)got[6], (unsigned int)got[7]);
    else
    {
        n = wcslen(expect);
        ok(!wcscmp(got, expect), "%s wide output differs\n", tag);
        ok((unsigned int)got[n + 1] == 0x5555, "%s sentinel=%04x\n", tag, (unsigned int)got[n + 1]);
    }
}
static void out8n(const char *tag, const char *got, const char *expect)
{
    if (!memchr(got, 0, PBUF))
        ok(0, "%s unterminated bytes %02x %02x %02x %02x\n", tag,
           (unsigned char)got[0], (unsigned char)got[1], (unsigned char)got[2], (unsigned char)got[3]);
    else
        ok(!strcmp(got, expect), "%s got=%s expected=%s\n", tag, got, expect);
}
static void outwn(const char *tag, const wchar_t *got, const wchar_t *expect)
{
    size_t i;
    for (i = 0; i < PBUF; i++) if (!got[i]) break;
    if (i == PBUF)
        ok(0, "%s unterminated words %04x %04x %04x %04x\n", tag,
           (unsigned int)got[0], (unsigned int)got[1], (unsigned int)got[2], (unsigned int)got[3]);
    else
        ok(!wcscmp(got, expect), "%s wide output differs\n", tag);
}
static void split8(const char *tag, const char *in, int expectret, const char *drive, const char *dir, const char *fname, const char *ext)
{
    char dv[PBUF], di[PBUF], fn[PBUF], ex[PBUF]; int r, e;
    fill8(dv); fill8(di); fill8(fn); fill8(ex); errno = 0;
    r = p_splitpath_s(in, dv, 16, di, 16, fn, 16, ex, 16); e = errno;
    ok(r == expectret, "split8-%s ret=%d expected=%d\n", tag, r, expectret);
    ok(e == expectret, "split8-%s errno=%d expected=%d\n", tag, e, expectret);
    ok((unsigned char)dv[16] == 0x55, "split8-%s drive guard=%02x\n", tag, (unsigned char)dv[16]);
    ok((unsigned char)di[16] == 0x55, "split8-%s dir guard=%02x\n", tag, (unsigned char)di[16]);
    ok((unsigned char)fn[16] == 0x55, "split8-%s fname guard=%02x\n", tag, (unsigned char)fn[16]);
    ok((unsigned char)ex[16] == 0x55, "split8-%s ext guard=%02x\n", tag, (unsigned char)ex[16]);
    if (expectret) { out8n("split8-drive", dv, drive); out8n("split8-dir", di, dir); out8n("split8-fname", fn, fname); out8n("split8-ext", ex, ext); }
    else { out8("split8-drive", dv, drive); out8("split8-dir", di, dir); out8("split8-fname", fn, fname); out8("split8-ext", ex, ext); }
}
static void splitw(const char *tag, const wchar_t *in, int expectret, const wchar_t *drive, const wchar_t *dir, const wchar_t *fname, const wchar_t *ext)
{
    wchar_t dv[PBUF], di[PBUF], fn[PBUF], ex[PBUF]; int r, e;
    fillw(dv); fillw(di); fillw(fn); fillw(ex); errno = 0;
    r = p_wsplitpath_s(in, dv, 16, di, 16, fn, 16, ex, 16); e = errno;
    ok(r == expectret, "splitw-%s ret=%d expected=%d\n", tag, r, expectret);
    ok(e == expectret, "splitw-%s errno=%d expected=%d\n", tag, e, expectret);
    ok((unsigned int)dv[16] == 0x5555, "splitw-%s drive guard=%04x\n", tag, (unsigned int)dv[16]);
    ok((unsigned int)di[16] == 0x5555, "splitw-%s dir guard=%04x\n", tag, (unsigned int)di[16]);
    ok((unsigned int)fn[16] == 0x5555, "splitw-%s fname guard=%04x\n", tag, (unsigned int)fn[16]);
    ok((unsigned int)ex[16] == 0x5555, "splitw-%s ext guard=%04x\n", tag, (unsigned int)ex[16]);
    if (expectret) { outwn("splitw-drive", dv, drive); outwn("splitw-dir", di, dir); outwn("splitw-fname", fn, fname); outwn("splitw-ext", ex, ext); }
    else { outw("splitw-drive", dv, drive); outw("splitw-dir", di, dir); outw("splitw-fname", fn, fname); outw("splitw-ext", ex, ext); }
}
static void make8(const char *tag, size_t size, const char *drive, const char *dir, const char *fname, const char *ext, int expectret, const char *expect)
{
    char d[PBUF]; int r, e; size_t n;
    fill8(d); errno = 0; r = p_makepath_s(d, size, drive, dir, fname, ext); e = errno;
    ok(r == expectret, "make8-%s ret=%d expected=%d\n", tag, r, expectret);
    ok(e == expectret, "make8-%s errno=%d expected=%d\n", tag, e, expectret);
    if (size < PBUF)
        ok((unsigned char)d[size] == 0x55, "make8-%s guard=%02x\n", tag, (unsigned char)d[size]);
    if (!memchr(d, 0, PBUF))
        ok(0, "make8-%s unterminated bytes %02x %02x %02x %02x %02x %02x %02x %02x\n", tag,
           (unsigned char)d[0], (unsigned char)d[1], (unsigned char)d[2], (unsigned char)d[3],
           (unsigned char)d[4], (unsigned char)d[5], (unsigned char)d[6], (unsigned char)d[7]);
    else
        ok(!strcmp(d, expect), "make8-%s got=%s expected=%s\n", tag, d, expect);
    n = strlen(expect);
    if (!expectret)
        ok((unsigned char)d[n + 1] == 0x55, "make8-%s sentinel=%02x\n", tag, (unsigned char)d[n + 1]);
}
static void makew(const char *tag, size_t size, const wchar_t *drive, const wchar_t *dir, const wchar_t *fname, const wchar_t *ext, int expectret, const wchar_t *expect)
{
    wchar_t d[PBUF]; int r, e; size_t i, n;
    fillw(d); errno = 0; r = p_wmakepath_s(d, size, drive, dir, fname, ext); e = errno;
    ok(r == expectret, "makew-%s ret=%d expected=%d\n", tag, r, expectret);
    ok(e == expectret, "makew-%s errno=%d expected=%d\n", tag, e, expectret);
    if (size < PBUF)
        ok((unsigned int)d[size] == 0x5555, "makew-%s guard=%04x\n", tag, (unsigned int)d[size]);
    for (i = 0; i < PBUF; i++) if (!d[i]) break;
    if (i == PBUF)
        ok(0, "makew-%s unterminated words %04x %04x %04x %04x\n", tag,
           (unsigned int)d[0], (unsigned int)d[1], (unsigned int)d[2], (unsigned int)d[3]);
    else
        ok(!wcscmp(d, expect), "makew-%s wide output differs\n", tag);
    n = wcslen(expect);
    if (!expectret)
        ok((unsigned int)d[n + 1] == 0x5555, "makew-%s sentinel=%04x\n", tag, (unsigned int)d[n + 1]);
}
static int load(void)
{
    HMODULE m = LoadLibraryA(TEST_DLL_NAME);
    ok(m != NULL, "load failed\n");
    if (!m) return 0;
#define G(n,p) p=(void*)GetProcAddress(m,n);ok(p!=NULL,n " missing\n")
    G("_splitpath_s",p_splitpath_s);G("_wsplitpath_s",p_wsplitpath_s);G("_makepath_s",p_makepath_s);G("_wmakepath_s",p_wmakepath_s);
#undef G
    return p_splitpath_s && p_wsplitpath_s && p_makepath_s && p_wmakepath_s;
}

static void partial8(const char *tag, const char *got, const void *expected,
                     size_t length, size_t total)
{
    unsigned char full[32];

    memset(full, 0x55, sizeof(full));
    memcpy(full, expected, length);
    ok(memcmp(got, full, total) == 0,
       "%s bytes got=%02x,%02x,%02x,%02x,%02x,%02x,%02x,%02x expected=%02x,%02x,%02x,%02x,%02x,%02x,%02x,%02x\n",
       tag,
       (unsigned char)got[0], (unsigned char)got[1], (unsigned char)got[2], (unsigned char)got[3],
       (unsigned char)got[4], (unsigned char)got[5], (unsigned char)got[6], (unsigned char)got[7],
       full[0], full[1], full[2], full[3], full[4], full[5], full[6], full[7]);
}

static void partialw(const char *tag, const wchar_t *got, const wchar_t *expected,
                     size_t length, size_t total)
{
    wchar_t full[32];

    memset(full, 0x55, sizeof(full));
    memcpy(full, expected, length * sizeof(full[0]));
    ok(memcmp(got, full, total * sizeof(full[0])) == 0,
       "%s words got=%04x,%04x,%04x,%04x,%04x,%04x expected=%04x,%04x,%04x,%04x,%04x,%04x\n",
       tag,
       (unsigned int)got[0], (unsigned int)got[1], (unsigned int)got[2],
       (unsigned int)got[3], (unsigned int)got[4], (unsigned int)got[5],
       (unsigned int)full[0], (unsigned int)full[1], (unsigned int)full[2],
       (unsigned int)full[3], (unsigned int)full[4], (unsigned int)full[5]);
}

static void check_split_error8(void)
{
    static const unsigned char drive_part[] = { 0, ':', 0 };
    static const unsigned char dir_part[] = { 0, 'd', 'i', 'r', '\\', 0 };
    static const unsigned char fname_part[] = { 0, 'i', 'l', 'e', 0 };
    static const unsigned char zero_part[] = { 0 };
    char dv[PBUF], di[PBUF], fn[PBUF], ex[PBUF];
    int r, e;

    fill8(dv); fill8(di); fill8(fn); fill8(ex);
    errno = 7;
    r = p_splitpath_s("C:\\dir\\file.ext", dv, 3, di, 4, fn, 5, ex, 5);
    e = errno;
    ok(r == ERANGE, "split8-shortdir-residue ret=%d\n", r);
    ok(e == ERANGE, "split8-shortdir-residue errno=%d\n", e);
    partial8("split8-shortdir-residue-drive", dv, drive_part, sizeof(drive_part), 12);
    partial8("split8-shortdir-residue-dir", di, zero_part, sizeof(zero_part), 12);
    partial8("split8-shortdir-residue-fname", fn, zero_part, sizeof(zero_part), 12);
    partial8("split8-shortdir-residue-ext", ex, zero_part, sizeof(zero_part), 12);

    fill8(dv); fill8(di); fill8(fn); fill8(ex);
    errno = 7;
    r = p_splitpath_s("C:\\dir\\file.ext", dv, 3, di, 6, fn, 4, ex, 5);
    e = errno;
    ok(r == ERANGE, "split8-shortfname-residue ret=%d\n", r);
    ok(e == ERANGE, "split8-shortfname-residue errno=%d\n", e);
    partial8("split8-shortfname-residue-drive", dv, drive_part, sizeof(drive_part), 12);
    partial8("split8-shortfname-residue-dir", di, dir_part, sizeof(dir_part), 12);
    partial8("split8-shortfname-residue-fname", fn, zero_part, sizeof(zero_part), 12);
    partial8("split8-shortfname-residue-ext", ex, zero_part, sizeof(zero_part), 12);

    fill8(dv); fill8(di); fill8(fn); fill8(ex);
    errno = 7;
    r = p_splitpath_s("C:\\dir\\file.ext", dv, 3, di, 6, fn, 5, ex, 4);
    e = errno;
    ok(r == ERANGE, "split8-shortext-residue ret=%d\n", r);
    ok(e == ERANGE, "split8-shortext-residue errno=%d\n", e);
    partial8("split8-shortext-residue-drive", dv, drive_part, sizeof(drive_part), 12);
    partial8("split8-shortext-residue-dir", di, dir_part, sizeof(dir_part), 12);
    partial8("split8-shortext-residue-fname", fn, fname_part, sizeof(fname_part), 12);
    partial8("split8-shortext-residue-ext", ex, zero_part, sizeof(zero_part), 12);
}

static void check_split_errorw(void)
{
    static const wchar_t drive_part[] = { 0, L':', 0 };
    static const wchar_t dir_part[] = { 0, L'd', L'i', L'r', L'\\', 0 };
    static const wchar_t fname_part[] = { 0, L'i', L'l', L'e', 0 };
    static const wchar_t zero_part[] = { 0 };
    wchar_t dv[PBUF], di[PBUF], fn[PBUF], ex[PBUF];
    int r, e;

    fillw(dv); fillw(di); fillw(fn); fillw(ex);
    errno = 7;
    r = p_wsplitpath_s(L"C:\\dir\\file.ext", dv, 3, di, 4, fn, 5, ex, 5);
    e = errno;
    ok(r == ERANGE, "splitw-shortdir-residue ret=%d\n", r);
    ok(e == ERANGE, "splitw-shortdir-residue errno=%d\n", e);
    partialw("splitw-shortdir-residue-drive", dv, drive_part, 3, 8);
    partialw("splitw-shortdir-residue-dir", di, zero_part, 1, 8);
    partialw("splitw-shortdir-residue-fname", fn, zero_part, 1, 8);
    partialw("splitw-shortdir-residue-ext", ex, zero_part, 1, 8);

    fillw(dv); fillw(di); fillw(fn); fillw(ex);
    errno = 7;
    r = p_wsplitpath_s(L"C:\\dir\\file.ext", dv, 3, di, 6, fn, 4, ex, 5);
    e = errno;
    ok(r == ERANGE, "splitw-shortfname-residue ret=%d\n", r);
    ok(e == ERANGE, "splitw-shortfname-residue errno=%d\n", e);
    partialw("splitw-shortfname-residue-drive", dv, drive_part, 3, 8);
    partialw("splitw-shortfname-residue-dir", di, dir_part, 6, 8);
    partialw("splitw-shortfname-residue-fname", fn, zero_part, 1, 8);
    partialw("splitw-shortfname-residue-ext", ex, zero_part, 1, 8);

    fillw(dv); fillw(di); fillw(fn); fillw(ex);
    errno = 7;
    r = p_wsplitpath_s(L"C:\\dir\\file.ext", dv, 3, di, 6, fn, 5, ex, 4);
    e = errno;
    ok(r == ERANGE, "splitw-shortext-residue ret=%d\n", r);
    ok(e == ERANGE, "splitw-shortext-residue errno=%d\n", e);
    partialw("splitw-shortext-residue-drive", dv, drive_part, 3, 8);
    partialw("splitw-shortext-residue-dir", di, dir_part, 6, 8);
    partialw("splitw-shortext-residue-fname", fn, fname_part, 5, 8);
    partialw("splitw-shortext-residue-ext", ex, zero_part, 1, 8);
}

static void check_split_errno8(void)
{
    char dv[PBUF], di[PBUF], fn[PBUF], ex[PBUF];
    int r, e;

    fill8(dv); fill8(di); fill8(fn); fill8(ex);
    errno = 7;
    r = p_splitpath_s("C:\\dir\\file.ext", dv, 3, di, 6, fn, 5, ex, 5);
    e = errno;
    ok(r == 0, "split8-errno-exact ret=%d\n", r);
    ok(e == 7, "split8-errno-exact errno=%d\n", e);
    out8("split8-errno-drive", dv, "C:");
    out8("split8-errno-dir", di, "\\dir\\");
    out8("split8-errno-fname", fn, "file");
    out8("split8-errno-ext", ex, ".ext");

    errno = 7;
    r = p_splitpath_s("file", NULL, 0, NULL, 0, NULL, 0, NULL, 0);
    e = errno;
    ok(r == 0, "split8-errno-allnull ret=%d\n", r);
    ok(e == 7, "split8-errno-allnull errno=%d\n", e);

    fill8(dv); fill8(di); fill8(fn); fill8(ex);
    errno = 7;
    r = p_splitpath_s("C:\\dir\\file.ext", NULL, 0, di, 6, NULL, 0, ex, 5);
    e = errno;
    ok(r == 0, "split8-errno-selectnull ret=%d\n", r);
    ok(e == 7, "split8-errno-selectnull errno=%d\n", e);
    out8("split8-errno-select-dir", di, "\\dir\\");
    out8("split8-errno-select-ext", ex, ".ext");
}

static void check_split_errno_wide(void)
{
    wchar_t di[PBUF], ex[PBUF];
    int r, e;

    errno = 7;
    r = p_wsplitpath_s(L"file", NULL, 0, NULL, 0, NULL, 0, NULL, 0);
    e = errno;
    ok(r == 0, "splitw-errno-allnull ret=%d\n", r);
    ok(e == 7, "splitw-errno-allnull errno=%d\n", e);

    fillw(di); fillw(ex);
    errno = 7;
    r = p_wsplitpath_s(L"C:\\dir\\file.ext", NULL, 0, di, 6, NULL, 0, ex, 5);
    e = errno;
    ok(r == 0, "splitw-errno-selectnull ret=%d\n", r);
    ok(e == 7, "splitw-errno-selectnull errno=%d\n", e);
    outw("splitw-errno-select-dir", di, L"\\dir\\");
    outw("splitw-errno-select-ext", ex, L".ext");
}

static void check_split_validation8(void)
{
    static const unsigned char zero_part[] = { 0 };
    char dv[PBUF], di[PBUF], fn[PBUF], ex[PBUF];
    int r, e;

    fill8(dv); fill8(di); fill8(fn); fill8(ex);
    errno = 7;
    r = p_splitpath_s("file", NULL, 1, di, 3, fn, 5, ex, 1);
    e = errno;
    ok(r == EINVAL, "split8-invaliddrive-valid ret=%d\n", r);
    ok(e == EINVAL, "split8-invaliddrive-valid errno=%d\n", e);
    partial8("split8-invaliddrive-dir", di, zero_part, sizeof(zero_part), 12);
    partial8("split8-invaliddrive-fname", fn, zero_part, sizeof(zero_part), 12);
    partial8("split8-invaliddrive-ext", ex, zero_part, sizeof(zero_part), 12);

    fill8(dv); fill8(di); fill8(fn); fill8(ex);
    errno = 7;
    r = p_splitpath_s("file", dv, 0, di, 3, fn, 5, ex, 1);
    e = errno;
    ok(r == EINVAL, "split8-zerodrive-valid ret=%d\n", r);
    ok(e == EINVAL, "split8-zerodrive-valid errno=%d\n", e);
    partial8("split8-zerodrive-drive", dv, zero_part, sizeof(zero_part), 12);
    partial8("split8-zerodrive-dir", di, zero_part, sizeof(zero_part), 12);
    partial8("split8-zerodrive-fname", fn, zero_part, sizeof(zero_part), 12);
    partial8("split8-zerodrive-ext", ex, zero_part, sizeof(zero_part), 12);

    fill8(dv); fill8(di); fill8(fn); fill8(ex);
    errno = 7;
    r = p_splitpath_s("file", dv, 3, NULL, 1, fn, 5, ex, 1);
    e = errno;
    ok(r == EINVAL, "split8-invaliddir-valid ret=%d\n", r);
    ok(e == EINVAL, "split8-invaliddir-valid errno=%d\n", e);
    partial8("split8-invaliddir-drive", dv, zero_part, sizeof(zero_part), 12);
    partial8("split8-invaliddir-fname", fn, zero_part, sizeof(zero_part), 12);
    partial8("split8-invaliddir-ext", ex, zero_part, sizeof(zero_part), 12);

    fill8(dv); fill8(di); fill8(fn); fill8(ex);
    errno = 7;
    r = p_splitpath_s("file", dv, 3, di, 0, fn, 5, ex, 1);
    e = errno;
    ok(r == EINVAL, "split8-zerodir-valid ret=%d\n", r);
    ok(e == EINVAL, "split8-zerodir-valid errno=%d\n", e);
    partial8("split8-zerodir-drive", dv, zero_part, sizeof(zero_part), 12);
    partial8("split8-zerodir-dir", di, zero_part, sizeof(zero_part), 12);
    partial8("split8-zerodir-fname", fn, zero_part, sizeof(zero_part), 12);
    partial8("split8-zerodir-ext", ex, zero_part, sizeof(zero_part), 12);
}

static void check_split_validationw(void)
{
    static const wchar_t zero_part[] = { 0 };
    wchar_t dv[PBUF], di[PBUF], fn[PBUF], ex[PBUF];
    int r, e;

    fillw(dv); fillw(di); fillw(fn); fillw(ex);
    errno = 7;
    r = p_wsplitpath_s(L"file", NULL, 1, di, 3, fn, 5, ex, 1);
    e = errno;
    ok(r == EINVAL, "splitw-invaliddrive-valid ret=%d\n", r);
    ok(e == EINVAL, "splitw-invaliddrive-valid errno=%d\n", e);
    partialw("splitw-invaliddrive-dir", di, zero_part, 1, 8);
    partialw("splitw-invaliddrive-fname", fn, zero_part, 1, 8);
    partialw("splitw-invaliddrive-ext", ex, zero_part, 1, 8);

    fillw(dv); fillw(di); fillw(fn); fillw(ex);
    errno = 7;
    r = p_wsplitpath_s(L"file", dv, 0, di, 3, fn, 5, ex, 1);
    e = errno;
    ok(r == EINVAL, "splitw-zerodrive-valid ret=%d\n", r);
    ok(e == EINVAL, "splitw-zerodrive-valid errno=%d\n", e);
    partialw("splitw-zerodrive-drive", dv, zero_part, 1, 8);
    partialw("splitw-zerodrive-dir", di, zero_part, 1, 8);
    partialw("splitw-zerodrive-fname", fn, zero_part, 1, 8);
    partialw("splitw-zerodrive-ext", ex, zero_part, 1, 8);
}

static void check_make_error8(void)
{
    static const unsigned char full_part[] =
        { 0, ':', '\\', 'd', 'i', 'r', '\\', 'f', 'i', 'l', 'e', '.', 't', 'x', 't' };
    static const unsigned char dir_part[] = { 0, 'i', 'r', '\\' };
    static const unsigned char file_part[] = { 0, 'i', 'l', 'e' };
    static const unsigned char ext_part[] = { 0, 't', 'x', 't' };
    char d[PBUF];
    int r, e;

    fill8(d);
    errno = 7;
    r = p_makepath_s(d, 15, "C", "\\dir\\", "file", ".txt");
    e = errno;
    ok(r == ERANGE, "make8-shortfull-residue ret=%d\n", r);
    ok(e == ERANGE, "make8-shortfull-residue errno=%d\n", e);
    partial8("make8-shortfull-residue-bytes", d, full_part, sizeof(full_part), 16);

    fill8(d);
    errno = 7;
    r = p_makepath_s(d, 4, NULL, "dir", NULL, NULL);
    e = errno;
    ok(r == ERANGE, "make8-dirshort-residue ret=%d\n", r);
    ok(e == ERANGE, "make8-dirshort-residue errno=%d\n", e);
    partial8("make8-dirshort-residue-bytes", d, dir_part, sizeof(dir_part), 8);

    fill8(d);
    errno = 7;
    r = p_makepath_s(d, 4, NULL, NULL, "file", NULL);
    e = errno;
    ok(r == ERANGE, "make8-fileshort-residue ret=%d\n", r);
    ok(e == ERANGE, "make8-fileshort-residue errno=%d\n", e);
    partial8("make8-fileshort-residue-bytes", d, file_part, sizeof(file_part), 8);

    fill8(d);
    errno = 7;
    r = p_makepath_s(d, 4, NULL, NULL, NULL, "txt");
    e = errno;
    ok(r == ERANGE, "make8-extshort-residue ret=%d\n", r);
    ok(e == ERANGE, "make8-extshort-residue errno=%d\n", e);
    partial8("make8-extshort-residue-bytes", d, ext_part, sizeof(ext_part), 8);
}

static void check_make_errorw(void)
{
    static const wchar_t full_part[] =
        { 0, L':', L'\\', L'd', L'i', L'r', L'\\', L'f', L'i', L'l', L'e', L'.', L't', L'x', L't' };
    static const wchar_t dir_part[] = { 0, L'i', L'r', L'\\' };
    static const wchar_t file_part[] = { 0, L'i', L'l', L'e' };
    static const wchar_t ext_part[] = { 0, L't', L'x', L't' };
    wchar_t d[PBUF];
    int r, e;

    fillw(d);
    errno = 7;
    r = p_wmakepath_s(d, 15, L"C", L"\\dir\\", L"file", L".txt");
    e = errno;
    ok(r == ERANGE, "makew-shortfull-residue ret=%d\n", r);
    ok(e == ERANGE, "makew-shortfull-residue errno=%d\n", e);
    partialw("makew-shortfull-residue-words", d, full_part, 15, 16);

    fillw(d);
    errno = 7;
    r = p_wmakepath_s(d, 4, NULL, L"dir", NULL, NULL);
    e = errno;
    ok(r == ERANGE, "makew-dirshort-residue ret=%d\n", r);
    ok(e == ERANGE, "makew-dirshort-residue errno=%d\n", e);
    partialw("makew-dirshort-residue-words", d, dir_part, 4, 8);

    fillw(d);
    errno = 7;
    r = p_wmakepath_s(d, 4, NULL, NULL, L"file", NULL);
    e = errno;
    ok(r == ERANGE, "makew-fileshort-residue ret=%d\n", r);
    ok(e == ERANGE, "makew-fileshort-residue errno=%d\n", e);
    partialw("makew-fileshort-residue-words", d, file_part, 4, 8);

    fillw(d);
    errno = 7;
    r = p_wmakepath_s(d, 4, NULL, NULL, NULL, L"txt");
    e = errno;
    ok(r == ERANGE, "makew-extshort-residue ret=%d\n", r);
    ok(e == ERANGE, "makew-extshort-residue errno=%d\n", e);
    partialw("makew-extshort-residue-words", d, ext_part, 4, 8);
}

static void check_make_errno8(void)
{
    char d[PBUF];
    int r, e;

    fill8(d);
    errno = 7;
    r = p_makepath_s(d, 16, "C", "\\dir\\", "file", ".txt");
    e = errno;
    ok(r == 0, "make8-errno-exact ret=%d\n", r);
    ok(e == 7, "make8-errno-exact errno=%d\n", e);
    out8("make8-errno-output", d, "C:\\dir\\file.txt");

    fill8(d);
    errno = 7;
    r = p_makepath_s(d, 1, NULL, NULL, NULL, NULL);
    e = errno;
    ok(r == 0, "make8-errno-empty ret=%d\n", r);
    ok(e == 7, "make8-errno-empty errno=%d\n", e);
}

static void check_make_errno_wide(void)
{
    wchar_t d[PBUF];
    int r, e;

    fillw(d);
    errno = 7;
    r = p_wmakepath_s(d, 16, L"C", L"\\dir\\", L"file", L".txt");
    e = errno;
    ok(r == 0, "makew-errno-exact ret=%d\n", r);
    ok(e == 7, "makew-errno-exact errno=%d\n", e);
    outw("makew-errno-output", d, L"C:\\dir\\file.txt");
}


static void check_handler_edges(void)
{
    char dv[PBUF], di[PBUF], fn[PBUF], ex[PBUF], out[PBUF];
    wchar_t wdv[PBUF], wdi[PBUF], wfn[PBUF], wex[PBUF], wout[PBUF];
    int r, e;

    fill8(dv); fill8(di); fill8(fn); fill8(ex);
    InvalidParameters = 0;
    errno = 7;
    r = p_splitpath_s(NULL, dv, 16, di, 16, fn, 16, ex, 16);
    e = errno;
    ok(r == EINVAL, "handler-split8-null ret=%d\n", r);
    ok(e == EINVAL, "handler-split8-null errno=%d\n", e);
    ok(InvalidParameters == 1, "handler-split8-null handlers=%u\n", InvalidParameters);

    fill8(dv);
    InvalidParameters = 0;
    errno = 7;
    r = p_splitpath_s("C:\\dir\\file.ext", dv, 2, NULL, 0, NULL, 0, NULL, 0);
    e = errno;
    ok(r == ERANGE, "handler-split8-short ret=%d\n", r);
    ok(e == ERANGE, "handler-split8-short errno=%d\n", e);
    ok(InvalidParameters == 0, "handler-split8-short handlers=%u\n", InvalidParameters);

    InvalidParameters = 0;
    errno = 7;
    r = p_makepath_s(NULL, 31, "C", NULL, "file", NULL);
    e = errno;
    ok(r == EINVAL, "handler-make8-null ret=%d\n", r);
    ok(e == EINVAL, "handler-make8-null errno=%d\n", e);
    ok(InvalidParameters == 1, "handler-make8-null handlers=%u\n", InvalidParameters);

    fill8(out);
    InvalidParameters = 0;
    errno = 7;
    r = p_makepath_s(out, 2, "C", NULL, NULL, NULL);
    e = errno;
    ok(r == ERANGE, "handler-make8-short ret=%d\n", r);
    ok(e == ERANGE, "handler-make8-short errno=%d\n", e);
    ok(InvalidParameters == 1, "handler-make8-short handlers=%u\n", InvalidParameters);

    fillw(wdv); fillw(wdi); fillw(wfn); fillw(wex);
    InvalidParameters = 0;
    errno = 7;
    r = p_wsplitpath_s(NULL, wdv, 16, wdi, 16, wfn, 16, wex, 16);
    e = errno;
    ok(r == EINVAL, "handler-splitw-null ret=%d\n", r);
    ok(e == EINVAL, "handler-splitw-null errno=%d\n", e);
    ok(InvalidParameters == 1, "handler-splitw-null handlers=%u\n", InvalidParameters);

    fillw(wdv);
    InvalidParameters = 0;
    errno = 7;
    r = p_wsplitpath_s(L"C:\\dir\\file.ext", wdv, 2, NULL, 0, NULL, 0, NULL, 0);
    e = errno;
    ok(r == ERANGE, "handler-splitw-short ret=%d\n", r);
    ok(e == ERANGE, "handler-splitw-short errno=%d\n", e);
    ok(InvalidParameters == 0, "handler-splitw-short handlers=%u\n", InvalidParameters);

    InvalidParameters = 0;
    errno = 7;
    r = p_wmakepath_s(NULL, 31, L"C", NULL, L"file", NULL);
    e = errno;
    ok(r == EINVAL, "handler-makew-null ret=%d\n", r);
    ok(e == EINVAL, "handler-makew-null errno=%d\n", e);
    ok(InvalidParameters == 1, "handler-makew-null handlers=%u\n", InvalidParameters);

    fillw(wout);
    InvalidParameters = 0;
    errno = 7;
    r = p_wmakepath_s(wout, 2, L"C", NULL, NULL, NULL);
    e = errno;
    ok(r == ERANGE, "handler-makew-short ret=%d\n", r);
    ok(e == ERANGE, "handler-makew-short errno=%d\n", e);
    ok(InvalidParameters == 1, "handler-makew-short handlers=%u\n", InvalidParameters);
}

START_TEST(secure_path)
{
    char a[PBUF], b[PBUF], c[PBUF], d[PBUF]; wchar_t wa[PBUF]; int r, e;
    _invalid_parameter_handler Previous;
    if (!load()) { skip("secure path exports missing\n"); return; }
    Previous = _set_thread_local_invalid_parameter_handler(CountInvalidParameter);

    check_handler_edges();

    check_split_errno8();
    check_split_errno_wide();
    check_split_validation8();
    check_split_validationw();
    check_split_error8();
    check_split_errorw();
    check_make_errno8();
    check_make_errno_wide();
    check_make_error8();
    check_make_errorw();

    split8("full", "C:\\dir\\file.ext", 0, "C:", "\\dir\\", "file", ".ext");
    split8("slash", "C:/dir/sub/file", 0, "C:", "/dir/sub/", "file", "");
    split8("relative", "dir/file.ext", 0, "", "dir/", "file", ".ext");
    split8("plain", "file", 0, "", "", "file", "");
    split8("hidden", ".hidden", 0, "", "", "", ".hidden");
    split8("dirhidden", "dir/.hidden", 0, "", "dir/", "", ".hidden");
    split8("twodots", "archive.tar.gz", 0, "", "", "archive.tar", ".gz");
    split8("driveonly", "C:", 0, "C:", "", "", "");
    split8("unc", "\\\\server\\share\\file.ext", 0, "", "\\\\server\\share\\", "file", ".ext");
    split8("driverel", "C:file.txt", 0, "C:", "", "file", ".txt");
    split8("digitdrive", "1:x.txt", 0, "1:", "", "x", ".txt");
    split8("empty", "", 0, "", "", "", "");
    split8("trailingdot", "file.", 0, "", "", "file", ".");
    split8("dotdir", "dir.\\file", 0, "", "dir.\\", "file", "");
    split8("dotonly", ".", 0, "", "", "", ".");
    split8("dotdot", "..", 0, "", "", ".", ".");
    split8("innerdots", "a..b", 0, "", "", "a.", ".b");
    split8("trailingslash", "dir/file.ext/", 0, "", "dir/file.ext/", "", "");
    split8("odddrive", "AB:file.txt", 0, "", "", "AB:file", ".txt");
    split8("twocolons", "C::file.txt", 0, "C:", "", ":file", ".txt");
    split8("multislash", "C:\\\\dir//file..x", 0, "C:", "\\\\dir//", "file.", ".x");

    fill8(a);fill8(b);fill8(c);fill8(d);errno=0;r=p_splitpath_s("C:\\dir\\file.ext",a,3,b,6,c,5,d,5);e=errno;
    ok(r==0,"split8-exact ret=%d\n",r);ok(e==0,"split8-exact errno=%d\n",e);out8("split8-exact-drive",a,"C:");out8("split8-exact-dir",b,"\\dir\\");out8("split8-exact-fname",c,"file");out8("split8-exact-ext",d,".ext");
    fill8(a);fill8(b);fill8(c);fill8(d);errno=0;r=p_splitpath_s("C:\\dir\\file.ext",a,2,b,16,c,16,d,16);e=errno;
    ok(r==ERANGE,"split8-shortdrive ret=%d\n",r);ok(e==ERANGE,"split8-shortdrive errno=%d\n",e);out8n("split8-shortdrive-drive",a,"");out8n("split8-shortdrive-dir",b,"");out8n("split8-shortdrive-fname",c,"");out8n("split8-shortdrive-ext",d,"");
    fill8(a);fill8(b);fill8(c);fill8(d);errno=0;r=p_splitpath_s("C:\\dir\\file.ext",a,16,b,4,c,16,d,16);e=errno;
    ok(r==ERANGE,"split8-shortdir ret=%d\n",r);ok(e==ERANGE,"split8-shortdir errno=%d\n",e);out8n("split8-shortdir-drive",a,"");out8n("split8-shortdir-dir",b,"");out8n("split8-shortdir-fname",c,"");out8n("split8-shortdir-ext",d,"");
    fill8(a);fill8(b);fill8(c);fill8(d);errno=0;r=p_splitpath_s(NULL,a,16,b,16,c,16,d,16);e=errno;
    ok(r==EINVAL,"split8-nullin ret=%d\n",r);ok(e==EINVAL,"split8-nullin errno=%d\n",e);out8n("split8-nullin-drive",a,"");out8n("split8-nullin-dir",b,"");out8n("split8-nullin-fname",c,"");out8n("split8-nullin-ext",d,"");
    errno=0;r=p_splitpath_s("file",NULL,1,NULL,0,NULL,0,NULL,0);e=errno;
    ok(r==EINVAL,"split8-nullsize ret=%d\n",r);ok(e==EINVAL,"split8-nullsize errno=%d\n",e);
    fill8(a);errno=0;r=p_splitpath_s("file",a,0,NULL,0,NULL,0,NULL,0);e=errno;
    ok(r==EINVAL,"split8-zerosize ret=%d\n",r);ok(e==EINVAL,"split8-zerosize errno=%d\n",e);ok((unsigned char)a[0]==0,"split8-zerosize first=%02x\n",(unsigned char)a[0]);
    errno=0;r=p_splitpath_s("file",NULL,0,NULL,0,NULL,0,NULL,0);e=errno;
    ok(r==0,"split8-allnull ret=%d\n",r);ok(e==0,"split8-allnull errno=%d\n",e);
    fill8(a);fill8(b);fill8(c);fill8(d);errno=0;r=p_splitpath_s("C:\\dir\\file.ext",a,16,b,16,c,4,d,16);e=errno;
    ok(r==ERANGE,"split8-shortfname ret=%d\n",r);ok(e==ERANGE,"split8-shortfname errno=%d\n",e);out8n("split8-shortfname-drive",a,"");out8n("split8-shortfname-dir",b,"");out8n("split8-shortfname-fname",c,"");out8n("split8-shortfname-ext",d,"");
    fill8(a);fill8(b);fill8(c);fill8(d);errno=0;r=p_splitpath_s("C:\\dir\\file.ext",a,16,b,16,c,16,d,4);e=errno;
    ok(r==ERANGE,"split8-shortext ret=%d\n",r);ok(e==ERANGE,"split8-shortext errno=%d\n",e);out8n("split8-shortext-drive",a,"");out8n("split8-shortext-dir",b,"");out8n("split8-shortext-fname",c,"");out8n("split8-shortext-ext",d,"");
    fill8(a);fill8(b);fill8(c);fill8(d);errno=0;r=p_splitpath_s("C:\\dir\\file.ext",NULL,0,b,16,NULL,0,d,16);e=errno;
    ok(r==0,"split8-selectnull ret=%d\n",r);ok(e==0,"split8-selectnull errno=%d\n",e);out8("split8-selectnull-dir",b,"\\dir\\");out8("split8-selectnull-ext",d,".ext");

    splitw("full", L"C:\\dir\\file.ext", 0, L"C:", L"\\dir\\", L"file", L".ext");
    splitw("slash", L"C:/dir/sub/file", 0, L"C:", L"/dir/sub/", L"file", L"");
    splitw("relative", L"dir/file.ext", 0, L"", L"dir/", L"file", L".ext");
    splitw("hidden", L".hidden", 0, L"", L"", L"", L".hidden");
    splitw("twodots", L"archive.tar.gz", 0, L"", L"", L"archive.tar", L".gz");
    splitw("driveonly", L"C:", 0, L"C:", L"", L"", L"");
    splitw("unc", L"\\\\server\\share\\file.ext", 0, L"", L"\\\\server\\share\\", L"file", L".ext");
    splitw("driverel", L"C:file.txt", 0, L"C:", L"", L"file", L".txt");
    splitw("empty", L"", 0, L"", L"", L"", L"");
    splitw("trailingdot", L"file.", 0, L"", L"", L"file", L".");
    splitw("odddrive", L"AB:file.txt", 0, L"", L"", L"AB:file", L".txt");
    splitw("twocolons", L"C::file.txt", 0, L"C:", L"", L":file", L".txt");
    fillw(wa);errno=0;r=p_wsplitpath_s(L"C:\\dir\\file.ext",wa,2,NULL,0,NULL,0,NULL,0);e=errno;
    ok(r==ERANGE,"splitw-shortdrive ret=%d\n",r);ok(e==ERANGE,"splitw-shortdrive errno=%d\n",e);outwn("splitw-shortdrive-drive",wa,L"");

    make8("full",16,"C","\\dir\\","file",".txt",0,"C:\\dir\\file.txt");
    make8("exact",16,"C","\\dir\\","file",".txt",0,"C:\\dir\\file.txt");
    make8("short",15,"C","\\dir\\","file",".txt",ERANGE,"");
    make8("addslash",31,NULL,"dir","file","txt",0,"dir\\file.txt");
    make8("slashgiven",31,NULL,"dir/","file","txt",0,"dir/file.txt");
    make8("backslashgiven",31,NULL,"dir\\","file","txt",0,"dir\\file.txt");
    make8("dirroot",31,NULL,"/","file",NULL,0,"/file");
    make8("dirbackroot",31,NULL,"\\","file",NULL,0,"\\file");
    make8("extdotonly",31,NULL,NULL,"file",".",0,"file.");
    make8("dotext",31,NULL,NULL,"file",".txt",0,"file.txt");
    make8("noextdot",31,NULL,NULL,"file","txt",0,"file.txt");
    make8("plain",31,NULL,NULL,"file",NULL,0,"file");
    make8("empty",1,NULL,NULL,NULL,NULL,0,"");
    make8("driveonly",31,"C",NULL,NULL,NULL,0,"C:");
    make8("longdrive",31,"CD",NULL,"file",NULL,0,"C:file");
    make8("driverel",31,"C",NULL,"file","txt",0,"C:file.txt");
    make8("drive-dir",31,"C","dir","file",NULL,0,"C:dir\\file");
    make8("drivecolon",31,"C:",NULL,"file",NULL,0,"C:file");
    make8("driveexact",3,"C",NULL,NULL,NULL,0,"C:");
    make8("driveshort",2,"C",NULL,NULL,NULL,ERANGE,"");
    make8("direxact",5,NULL,"dir",NULL,NULL,0,"dir\\");
    make8("dirshort",4,NULL,"dir",NULL,NULL,ERANGE,"");
    make8("fileexact",5,NULL,NULL,"file",NULL,0,"file");
    make8("fileshort",4,NULL,NULL,"file",NULL,ERANGE,"");
    make8("extexact",5,NULL,NULL,NULL,"txt",0,".txt");
    make8("extshort",4,NULL,NULL,NULL,"txt",ERANGE,"");
    make8("sizeone",1,NULL,NULL,"file",NULL,ERANGE,"");
    make8("emptyext",31,NULL,NULL,"file","",0,"file");
    make8("nofname",31,NULL,NULL,NULL,"txt",0,".txt");
    make8("fnameempty",31,NULL,NULL,"","txt",0,".txt");
    errno=0;r=p_makepath_s(NULL,31,"C",NULL,"file",NULL);e=errno;
    ok(r==EINVAL,"make8-nullpath ret=%d\n",r);ok(e==EINVAL,"make8-nullpath errno=%d\n",e);
    fill8(a);errno=0;r=p_makepath_s(a,0,"C",NULL,"file",NULL);e=errno;
    ok(r==EINVAL,"make8-zeropath ret=%d\n",r);ok(e==EINVAL,"make8-zeropath errno=%d\n",e);ok((unsigned char)a[0]==0x55,"make8-zeropath first=%02x\n",(unsigned char)a[0]);

    makew("full",16,L"C",L"\\dir\\",L"file",L".txt",0,L"C:\\dir\\file.txt");
    makew("short",15,L"C",L"\\dir\\",L"file",L".txt",ERANGE,L"");
    makew("addslash",31,NULL,L"dir",L"file",L"txt",0,L"dir\\file.txt");
    makew("slashgiven",31,NULL,L"dir/",L"file",L"txt",0,L"dir/file.txt");
    makew("drivecd",31,L"CD",NULL,L"file",NULL,0,L"C:file");
    makew("dirempty",31,NULL,L"",L"file",L"txt",0,L"file.txt");
    makew("extdotonly",31,NULL,NULL,L"file",L".",0,L"file.");
    makew("fileempty",31,NULL,NULL,L"",L"txt",0,L".txt");
    makew("plain",31,NULL,NULL,L"file",NULL,0,L"file");
    makew("empty",1,NULL,NULL,NULL,NULL,0,L"");
    makew("driveonly",31,L"C",NULL,NULL,NULL,0,L"C:");
    makew("driverel",31,L"C",NULL,L"file",L"txt",0,L"C:file.txt");
    makew("driveexact",3,L"C",NULL,NULL,NULL,0,L"C:");
    makew("driveshort",2,L"C",NULL,NULL,NULL,ERANGE,L"");
    makew("direxact",5,NULL,L"dir",NULL,NULL,0,L"dir\\");
    makew("fileexact",5,NULL,NULL,L"file",NULL,0,L"file");
    makew("extexact",5,NULL,NULL,NULL,L"txt",0,L".txt");
    makew("nofname",31,NULL,NULL,NULL,L"txt",0,L".txt");
    errno=0;r=p_wmakepath_s(NULL,31,L"C",NULL,L"file",NULL);e=errno;
    ok(r==EINVAL,"makew-nullpath ret=%d\n",r);ok(e==EINVAL,"makew-nullpath errno=%d\n",e);
    _set_thread_local_invalid_parameter_handler(Previous);
    (void)b;(void)c;(void)d;
}
