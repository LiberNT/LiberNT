/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Tests for secure path split and composition functions
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <string.h>
#include <wchar.h>

#define PBUF 32
typedef int (CDECL *SPLIT8)(const char *, char *, size_t, char *, size_t, char *, size_t, char *, size_t);
typedef int (CDECL *SPLITW)(const wchar_t *, wchar_t *, size_t, wchar_t *, size_t, wchar_t *, size_t, wchar_t *, size_t);
typedef int (CDECL *MAKE8)(char *, size_t, const char *, const char *, const char *, const char *);
typedef int (CDECL *MAKEW)(wchar_t *, size_t, const wchar_t *, const wchar_t *, const wchar_t *, const wchar_t *);
static SPLIT8 p_splitpath_s; static SPLITW p_wsplitpath_s;
static MAKE8 p_makepath_s; static MAKEW p_wmakepath_s;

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

START_TEST(secure_path)
{
    char a[PBUF], b[PBUF], c[PBUF], d[PBUF]; wchar_t wa[PBUF]; int r, e;
    if (!load()) { skip("secure path exports missing\n"); return; }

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
    ok(r==EINVAL,"split8-zerosize ret=%d\n",r);ok(e==EINVAL,"split8-zerosize errno=%d\n",e);ok((unsigned char)a[0]==0x55,"split8-zerosize first=%02x\n",(unsigned char)a[0]);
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
    fillw(wa);errno=0;r=p_wsplitpath_s(L"C:\\dir\\file.ext",wa,2,NULL,0,NULL,0,NULL,0);e=errno;
    ok(r==ERANGE,"splitw-shortdrive ret=%d\n",r);ok(e==ERANGE,"splitw-shortdrive errno=%d\n",e);outwn("splitw-shortdrive-drive",wa,L"");

    make8("full",16,"C","\\dir\\","file",".txt",0,"C:\\dir\\file.txt");
    make8("exact",16,"C","\\dir\\","file",".txt",0,"C:\\dir\\file.txt");
    make8("short",15,"C","\\dir\\","file",".txt",ERANGE,"");
    make8("addslash",31,NULL,"dir","file","txt",0,"dir\\file.txt");
    make8("slashgiven",31,NULL,"dir/","file","txt",0,"dir/file.txt");
    make8("backslashgiven",31,NULL,"dir\\","file","txt",0,"dir\\file.txt");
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
    (void)b;(void)c;(void)d;
}
