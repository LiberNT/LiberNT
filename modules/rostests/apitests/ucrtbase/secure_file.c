/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for secure file open and temporary file functions
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <fcntl.h>
#include <io.h>
#include <share.h>
#include <sys/stat.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

typedef int (CDECL *FOPEN8)(FILE **, const char *, const char *);
typedef int (CDECL *FOPENW)(FILE **, const wchar_t *, const wchar_t *);
typedef int (CDECL *TMPNAM8)(char *, size_t);
typedef int (CDECL *TMPNAMW)(wchar_t *, size_t);
typedef int (CDECL *TMPFILES)(FILE **);
typedef int (CDECL *PUTENV8)(const char *, const char *);
typedef int (CDECL *FREOPEN8)(FILE **, const char *, const char *, FILE *);
typedef int (CDECL *FREOPENW)(FILE **, const wchar_t *, const wchar_t *, FILE *);
typedef int (CDECL *MKTEMP8)(char *, size_t);
typedef int (CDECL *MKTEMPW)(wchar_t *, size_t);
typedef int (CDECL *SEARCHENV8)(const char *, const char *, char *, size_t);
typedef int (CDECL *SEARCHENVW)(const wchar_t *, const wchar_t *, wchar_t *, size_t);
typedef int (CDECL *CLEARERRS)(FILE *);
typedef int (CDECL *CHSIZES)(int, long long);
typedef int (CDECL *ACCESS8)(const char *, int);
typedef int (CDECL *ACCESSW)(const wchar_t *, int);
typedef int (CDECL *SOPEN8)(int *, const char *, int, int, int);
typedef int (CDECL *SOPENW)(int *, const wchar_t *, int, int, int);
static unsigned InvalidParameters;

static void __cdecl CountInvalidParameter(const wchar_t *Expression,
                                          const wchar_t *Function,
                                          const wchar_t *File,
                                          unsigned Line,
                                          uintptr_t Reserved)
{
    ++InvalidParameters;
}

static FOPEN8 p_fopen_s; static FOPENW p_wfopen_s;
static TMPNAM8 p_tmpnam_s; static TMPNAMW p_wtmpnam_s; static TMPFILES p_tmpfile_s;
static PUTENV8 p_putenv_s; static FREOPEN8 p_freopen_s; static FREOPENW p_wfreopen_s;
static MKTEMP8 p_mktemp_s; static MKTEMPW p_wmktemp_s;
static SEARCHENV8 p_searchenv_s; static SEARCHENVW p_wsearchenv_s;
static CLEARERRS p_clearerr_s; static CHSIZES p_chsize_s;
static ACCESS8 p_access_s; static ACCESSW p_waccess_s;
static SOPEN8 p_sopen_s; static SOPENW p_wsopen_s;

static int load(void)
{
    HMODULE m = GetModuleHandleA(TEST_DLL_NAME);
    ok(m != NULL, "load failed\n");
    if (!m) return 0;
#define G(n,p) p=(void*)GetProcAddress(m,n);ok(p!=NULL,n " missing\n")
    G("fopen_s",p_fopen_s);G("_wfopen_s",p_wfopen_s);G("tmpnam_s",p_tmpnam_s);G("_wtmpnam_s",p_wtmpnam_s);G("tmpfile_s",p_tmpfile_s);G("_putenv_s",p_putenv_s);G("freopen_s",p_freopen_s);G("_wfreopen_s",p_wfreopen_s);G("_mktemp_s",p_mktemp_s);G("_wmktemp_s",p_wmktemp_s);G("_searchenv_s",p_searchenv_s);G("_wsearchenv_s",p_wsearchenv_s);G("clearerr_s",p_clearerr_s);G("_chsize_s",p_chsize_s);G("_access_s",p_access_s);G("_waccess_s",p_waccess_s);G("_sopen_s",p_sopen_s);G("_wsopen_s",p_wsopen_s);
#undef G
    return p_fopen_s && p_wfopen_s && p_tmpnam_s && p_wtmpnam_s && p_tmpfile_s && p_putenv_s && p_freopen_s && p_wfreopen_s && p_mktemp_s && p_wmktemp_s && p_searchenv_s && p_wsearchenv_s && p_clearerr_s && p_chsize_s && p_access_s && p_waccess_s && p_sopen_s && p_wsopen_s;
}
static void closefile(FILE *f) { if (f) fclose(f); }
static void open_invalid8(const char *tag, const char *name, const char *mode)
{
    FILE *f = (FILE *)(ULONG_PTR)0x13579; int r, e;
    errno = 0; r = p_fopen_s(&f, name, mode); e = errno;
    ok(r == EINVAL, "open8-%s ret=%d expected=%d\n", tag, r, EINVAL);
    ok(e == EINVAL, "open8-%s errno=%d expected=%d\n", tag, e, EINVAL);
    ok(f == NULL, "open8-%s output=%p\n", tag, f);
}
static void open_write_read8(void)
{
    FILE *f = NULL; int r, e, ch;
    remove("secfile8.tmp"); errno = 0; r = p_fopen_s(&f, "secfile8.tmp", "w"); e = errno;
    ok(r == 0, "open8-write ret=%d\n", r); ok(e == 0, "open8-write errno=%d\n", e); ok(f != NULL, "open8-write null\n");
    if (f) { ok(fputc('x', f) == 'x', "open8-write putc\n"); closefile(f); }
    f = NULL; errno = 0; r = p_fopen_s(&f, "secfile8.tmp", "r"); e = errno;
    ok(r == 0, "open8-read ret=%d\n", r); ok(e == 0, "open8-read errno=%d\n", e); ok(f != NULL, "open8-read null\n");
    ch = f ? fgetc(f) : -1; ok(ch == 'x', "open8-read ch=%x\n", ch); closefile(f); remove("secfile8.tmp");
}
static void open_write_readw(void)
{
    FILE *f = NULL; int r, e, ch;
    _wremove(L"secfilew.tmp"); errno = 0; r = p_wfopen_s(&f, L"secfilew.tmp", L"w"); e = errno;
    ok(r == 0, "openw-write ret=%d\n", r); ok(e == 0, "openw-write errno=%d\n", e); ok(f != NULL, "openw-write null\n");
    if (f) { ok(fputc('y', f) == 'y', "openw-write putc\n"); closefile(f); }
    f = NULL; errno = 0; r = p_wfopen_s(&f, L"secfilew.tmp", L"r"); e = errno;
    ok(r == 0, "openw-read ret=%d\n", r); ok(e == 0, "openw-read errno=%d\n", e); ok(f != NULL, "openw-read null\n");
    ch = f ? fgetc(f) : -1; ok(ch == 'y', "openw-read ch=%x\n", ch); closefile(f); _wremove(L"secfilew.tmp");
}

static void reopen_failures(void)
{
    static const struct {
        const char *tag, *name, *mode;
        const wchar_t *wname, *wmode;
        int expected;
        BOOL stays_open;
    } cases[] = {
        { "nullname", NULL, "r", NULL, L"r", EBADF, TRUE },
        { "nullmode", "reopen.tmp", NULL, L"reopen.tmp", NULL, EINVAL, TRUE },
        { "emptyname", "", "r", L"", L"r", EINVAL, TRUE },
        { "badmode", "reopen.tmp", "q", L"reopen.tmp", L"q", EINVAL, FALSE },
        { "missing", "missing.tmp", "r", L"missing.tmp", L"r", ENOENT, FALSE }
    };
    unsigned int i, wide;

    for (i = 0; i < ARRAY_SIZE(cases); ++i)
    {
        for (wide = 0; wide < 2; ++wide)
        {
            FILE *src = NULL, *out = (FILE *)(ULONG_PTR)0x13579;
            int fd, r, e;
            long pos;

            r = p_fopen_s(&src, "reopen-source.tmp", "w");
            ok(!r && src, "Cannot open reopen-source.tmp, ret=%d\n", r);
            if (!src) return;
            fd = _fileno(src);
            ok(fd >= 0, "Invalid source descriptor %d\n", fd);
            if (fd >= 0)
            {
                errno = 0;
                r = wide ? p_wfreopen_s(&out, cases[i].wname, cases[i].wmode, src)
                         : p_freopen_s(&out, cases[i].name, cases[i].mode, src);
                e = errno;
                ok(r == cases[i].expected && e == cases[i].expected && out == NULL,
                   "%s wide=%u ret=%d errno=%d out=%p\n", cases[i].tag, wide, r, e, out);
                errno = 0;
                pos = _lseek(fd, 0, SEEK_CUR);
                e = errno;
                ok(cases[i].stays_open ? pos >= 0 && !e : pos == -1 && e == EBADF,
                   "%s wide=%u position=%ld errno=%d\n", cases[i].tag, wide, pos, e);
                /* A rejected parameter leaves the stream open. A failed open closes it. */
                if (pos >= 0) fclose(src);
            }
            else
                fclose(src);
            ok(DeleteFileA("reopen-source.tmp"), "Cannot delete reopen-source.tmp, error %lu\n", GetLastError());
        }
    }
}

static void read_char8(const char *tag, const char *name, int want)
{
    FILE *f = NULL; int r, e, ch;
    errno = 0; r = p_fopen_s(&f, name, "r"); e = errno;
    ok(r == 0, "read8-%s ret=%d\n", tag, r); ok(e == 0, "read8-%s errno=%d\n", tag, e); ok(f != NULL, "read8-%s null\n", tag);
    ch = f ? fgetc(f) : -1; ok(ch == want, "read8-%s ch=%x\n", tag, ch); closefile(f); remove(name);
}
static void read_charw(const char *tag, const wchar_t *name, int want)
{
    FILE *f = NULL; int r, e, ch;
    errno = 0; r = p_wfopen_s(&f, name, L"r"); e = errno;
    ok(r == 0, "readw-%s ret=%d\n", tag, r); ok(e == 0, "readw-%s errno=%d\n", tag, e); ok(f != NULL, "readw-%s null\n", tag);
    ch = f ? fgetc(f) : -1; ok(ch == want, "readw-%s ch=%x\n", tag, ch); closefile(f); _wremove(name);
}
static void reopen_write_read8(void)
{
    FILE *src = NULL, *out = NULL; int r, e;
    remove("refopen8a.tmp"); remove("refopen8b.tmp");
    errno = 0; r = p_fopen_s(&src, "refopen8a.tmp", "w"); e = errno;
    ok(r == 0, "reopen8-open ret=%d\n", r); ok(e == 0, "reopen8-open errno=%d\n", e); ok(src != NULL, "reopen8-open null\n");
    if (!src) return;
    ok(fputc('a', src) == 'a', "reopen8-first putc\n");
    errno = 0; r = p_freopen_s(&out, "refopen8b.tmp", "w", src); e = errno;
    ok(r == 0, "reopen8 ret=%d\n", r); ok(e == 0, "reopen8 errno=%d\n", e);
    ok(out != NULL, "reopen8 output=%p\n", out); ok(out == src, "reopen8 same out=%p src=%p\n", out, src);
    if (!r && out == src)
    {
        ok(fputc('b', out) == 'b', "reopen8 putc\n");
        r = fclose(out);
        ok(!r, "reopen8 close ret=%d\n", r);
    }
    read_char8("old", "refopen8a.tmp", 'a'); read_char8("new", "refopen8b.tmp", 'b');
}
static void reopen_write_readw(void)
{
    FILE *src = NULL, *out = NULL; int r, e;
    _wremove(L"refopenwa.tmp"); _wremove(L"refopenwb.tmp");
    errno = 0; r = p_wfopen_s(&src, L"refopenwa.tmp", L"w"); e = errno;
    ok(r == 0, "reopenw-open ret=%d\n", r); ok(e == 0, "reopenw-open errno=%d\n", e); ok(src != NULL, "reopenw-open null\n");
    if (!src) return;
    ok(fputc('c', src) == 'c', "reopenw-first putc\n");
    errno = 0; r = p_wfreopen_s(&out, L"refopenwb.tmp", L"w", src); e = errno;
    ok(r == 0, "reopenw ret=%d\n", r); ok(e == 0, "reopenw errno=%d\n", e);
    ok(out != NULL, "reopenw output=%p\n", out); ok(out == src, "reopenw same out=%p src=%p\n", out, src);
    if (!r && out == src)
    {
        ok(fputc('d', out) == 'd', "reopenw putc\n");
        r = fclose(out);
        ok(!r, "reopenw close ret=%d\n", r);
    }
    read_charw("old", L"refopenwa.tmp", 'c'); read_charw("new", L"refopenwb.tmp", 'd');
}


static int lower_alpha(int ch) { return ch >= 'a' && ch <= 'z'; }
static int decimal_digit(int ch) { return ch >= '0' && ch <= '9'; }
static void mktemp_valid8(void)
{
    char pat[32], first[32]; FILE *out = NULL; int r, e, rr;
    strcpy(pat, "mk8XXXXXX"); errno = 0; r = p_mktemp_s(pat, sizeof(pat)); e = errno;
    ok(r == 0, "mktemp8 ret=%d\n", r); ok(e == 0, "mktemp8 errno=%d\n", e);
    ok(strlen(pat) == 9 && memcmp(pat, "mk8", 3) == 0, "mktemp8 shape=%s\n", pat);
    ok(lower_alpha((unsigned char)pat[3]), "mktemp8 alpha=%02x\n", (unsigned char)pat[3]);
    ok(decimal_digit((unsigned char)pat[4]) && decimal_digit((unsigned char)pat[5]) && decimal_digit((unsigned char)pat[6]) && decimal_digit((unsigned char)pat[7]) && decimal_digit((unsigned char)pat[8]), "mktemp8 digits=%s\n", pat);
    if (r || strncmp(pat, "mk8", 3) || !lower_alpha(pat[3]) || strspn(pat + 4, "0123456789") != 5 || pat[9]) return;
    strcpy(first, pat);
    rr = p_fopen_s(&out, pat, "w"); ok(rr == 0 && out != NULL, "mktemp8 create ret=%d stream=%p\n", rr, out);
    if (!out) return;
    closefile(out);
    strcpy(pat, "mk8XXXXXX"); errno = 0; r = p_mktemp_s(pat, sizeof(pat)); e = errno;
    ok(r == 0, "mktemp8-second ret=%d\n", r);
    ok(strlen(pat) == 9 && pat[3] == first[3] + 1, "mktemp8-second alpha=%s first=%s\n", pat, first);
    ok(strcmp(pat + 4, first + 4) == 0, "mktemp8-second digits=%s first=%s\n", pat, first);
    remove(first);
}
static void mktemp_validw(void)
{
    wchar_t pat[32], first[32]; FILE *out = NULL; int r, e, rr;
    wcscpy(pat, L"mkwXXXXXX"); errno = 0; r = p_wmktemp_s(pat, 32); e = errno;
    ok(r == 0, "mktempw ret=%d\n", r); ok(e == 0, "mktempw errno=%d\n", e);
    ok(wcslen(pat) == 9 && memcmp(pat, L"mkw", 3 * sizeof(wchar_t)) == 0, "mktempw shape=%ls\n", pat);
    ok(lower_alpha((int)pat[3]), "mktempw alpha=%04x\n", (unsigned int)pat[3]);
    ok(decimal_digit((int)pat[4]) && decimal_digit((int)pat[5]) && decimal_digit((int)pat[6]) && decimal_digit((int)pat[7]) && decimal_digit((int)pat[8]), "mktempw digits=%ls\n", pat);
    if (r || wcsncmp(pat, L"mkw", 3) || !lower_alpha(pat[3]) || wcsspn(pat + 4, L"0123456789") != 5 || pat[9]) return;
    wcscpy(first, pat);
    rr = p_wfopen_s(&out, pat, L"w"); ok(rr == 0 && out != NULL, "mktempw create ret=%d stream=%p\n", rr, out);
    if (!out) return;
    closefile(out);
    wcscpy(pat, L"mkwXXXXXX"); errno = 0; r = p_wmktemp_s(pat, 32); e = errno;
    ok(r == 0, "mktempw-second ret=%d\n", r);
    ok(wcslen(pat) == 9 && pat[3] == first[3] + 1, "mktempw-second alpha=%ls first=%ls\n", pat, first);
    ok(wcscmp(pat + 4, first + 4) == 0, "mktempw-second digits=%ls first=%ls\n", pat, first);
    _wremove(first);
}
static void mktemp_exhaust8(void)
{
    char pat[32], first[32], name[32]; FILE *out; int r, e, i;
    strcpy(pat, "mx8XXXXXX"); r = p_mktemp_s(pat, sizeof(pat));
    if (r || strncmp(pat, "mx8", 3) || !lower_alpha(pat[3]) || strspn(pat + 4, "0123456789") != 5 || pat[9])
    {
        ok(0, "Invalid mktemp8 exhaustion fixture name, ret=%d\n", r);
        return;
    }
    strcpy(first, pat);
    for (i = 0; i < 26; i++)
    {
        strcpy(name, first); name[3] = (char)('a' + i); out = NULL;
        if (p_fopen_s(&out, name, "w") == 0 && out) { closefile(out); }
    }
    strcpy(pat, "mx8XXXXXX"); errno = 0; r = p_mktemp_s(pat, sizeof(pat)); e = errno;
    ok(r == EEXIST, "mktemp8-exhaust ret=%d\n", r); ok(e == EEXIST, "mktemp8-exhaust errno=%d\n", e);
    ok(pat[0] == 0, "mktemp8-exhaust first=%02x\n", (unsigned char)pat[0]);
    for (i = 0; i < 26; i++) { strcpy(name, first); name[3] = (char)('a' + i); remove(name); }
}
static void mktemp_exhaustw(void)
{
    wchar_t pat[32], first[32], name[32]; FILE *out; int r, e, i;
    wcscpy(pat, L"mxwXXXXXX"); r = p_wmktemp_s(pat, 32);
    if (r || wcsncmp(pat, L"mxw", 3) || !lower_alpha(pat[3]) || wcsspn(pat + 4, L"0123456789") != 5 || pat[9])
    {
        ok(0, "Invalid mktempw exhaustion fixture name, ret=%d\n", r);
        return;
    }
    wcscpy(first, pat);
    for (i = 0; i < 26; i++)
    {
        wcscpy(name, first); name[3] = (wchar_t)('a' + i); out = NULL;
        if (p_wfopen_s(&out, name, L"w") == 0 && out) { closefile(out); }
    }
    wcscpy(pat, L"mxwXXXXXX"); errno = 0; r = p_wmktemp_s(pat, 32); e = errno;
    ok(r == EEXIST, "mktempw-exhaust ret=%d\n", r); ok(e == EEXIST, "mktempw-exhaust errno=%d\n", e);
    ok(pat[0] == 0, "mktempw-exhaust first=%04x\n", (unsigned int)pat[0]);
    for (i = 0; i < 26; i++) { wcscpy(name, first); name[3] = (wchar_t)('a' + i); _wremove(name); }
}
static void mktemp_invalid8(const char *tag, const char *text, size_t size, int clears)
{
    char pat[32]; int r, e;
    memset(pat, 0x55, sizeof(pat)); if (text) strcpy(pat, text);
    errno = 0; r = p_mktemp_s(pat, size); e = errno;
    ok(r == EINVAL, "mktemp8-%s ret=%d\n", tag, r); ok(e == EINVAL, "mktemp8-%s errno=%d\n", tag, e);
    ok((pat[0] == 0) == clears, "mktemp8-%s first=%02x\n", tag, (unsigned char)pat[0]);
}
static void mktemp_invalidw(const char *tag, const wchar_t *text, size_t size, int clears)
{
    wchar_t pat[32]; int r, e;
    memset(pat, 0x55, sizeof(pat)); if (text) wcscpy(pat, text);
    errno = 0; r = p_wmktemp_s(pat, size); e = errno;
    ok(r == EINVAL, "mktempw-%s ret=%d\n", tag, r); ok(e == EINVAL, "mktempw-%s errno=%d\n", tag, e);
    ok((pat[0] == 0) == clears, "mktempw-%s first=%04x\n", tag, (unsigned int)pat[0]);
}


static void searchenv_invalid8(void)
{
    char buf[32]; int r,e;
    memset(buf,0x55,sizeof(buf)); strcpy(buf,"keep"); errno=0; r=p_searchenv_s(NULL,"SEARCHENVTEST",buf,sizeof(buf)); e=errno;
    ok(r==EINVAL,"search8-nullfile ret=%d\n",r);ok(e==EINVAL,"search8-nullfile errno=%d\n",e);ok(buf[0]==0,"search8-nullfile first=%02x\n",(unsigned char)buf[0]);
    errno=0; r=p_searchenv_s("x.tmp","SEARCHENVTEST",NULL,10); e=errno;
    ok(r==EINVAL,"search8-nullbuf ret=%d\n",r);ok(e==EINVAL,"search8-nullbuf errno=%d\n",e);
    strcpy(buf,"keep"); errno=0; r=p_searchenv_s("x.tmp","SEARCHENVTEST",buf,0); e=errno;
    ok(r==EINVAL,"search8-zero ret=%d\n",r);ok(e==EINVAL,"search8-zero errno=%d\n",e);ok(strcmp(buf,"keep")==0,"search8-zero buf=%s\n",buf);
    memset(buf,0x55,sizeof(buf)); errno=0; r=p_searchenv_s("","SEARCHENVTEST",buf,sizeof(buf)); e=errno;
    ok(r==ENOENT,"search8-empty ret=%d\n",r);ok(e==ENOENT,"search8-empty errno=%d\n",e);ok(buf[0]==0,"search8-empty first=%02x\n",(unsigned char)buf[0]);
}
static void searchenv_missing8(void)
{
    char buf[64]; int r,e;
    p_putenv_s("SEARCHENV_MISSING",""); memset(buf,0x55,sizeof(buf)); strcpy(buf,"untouched"); errno=0;
    r=p_searchenv_s("not-present-zq.tmp","SEARCHENV_MISSING",buf,sizeof(buf)); e=errno;
    ok(r==ENOENT,"search8-noenv ret=%d\n",r);ok(e==ENOENT,"search8-noenv errno=%d\n",e);ok(buf[0]==0,"search8-noenv first=%02x\n",(unsigned char)buf[0]);
}
static void searchenv_paths8(const char *temp)
{
    char dir[MAX_PATH],path[MAX_PATH],env[MAX_PATH],buf[MAX_PATH],want[MAX_PATH]; FILE *f=NULL; int r,e; size_t n;
    snprintf(dir,sizeof(dir),"%ssearchd",temp); CreateDirectoryA(dir,NULL);
    snprintf(path,sizeof(path),"%s\\secenv.tmp",dir); remove(path);
    if(p_fopen_s(&f,path,"w")==0&&f)closefile(f);
    snprintf(env,sizeof(env),"%s",dir); p_putenv_s("SEARCHENVTEST",env);
    memset(buf,0x55,sizeof(buf)); errno=0; r=p_searchenv_s("secenv.tmp","SEARCHENVTEST",buf,sizeof(buf)); e=errno;
    snprintf(want,sizeof(want),"%s\\secenv.tmp",dir);
    ok(r==0,"search8-env ret=%d\n",r);ok(e==0,"search8-env errno=%d\n",e);ok(strcmp(buf,want)==0,"search8-env out=%s want=%s\n",buf,want);
    memset(buf,0x55,sizeof(buf)); n=strlen(want); errno=0; r=p_searchenv_s("secenv.tmp","SEARCHENVTEST",buf,n); e=errno;
    ok(r==ERANGE,"search8-short ret=%d\n",r);ok(e==ERANGE,"search8-short errno=%d\n",e);ok(buf[0]==0,"search8-short first=%02x\n",(unsigned char)buf[0]);
    memset(buf,0x55,sizeof(buf)); errno=0; r=p_searchenv_s("secwd.tmp","SEARCHENVTEST",buf,sizeof(buf)); e=errno;
    ok(r==ENOENT,"search8-notfound ret=%d\n",r);ok(e==ENOENT,"search8-notfound errno=%d\n",e);ok(buf[0]==0,"search8-notfound first=%02x\n",(unsigned char)buf[0]);
    remove(path);RemoveDirectoryA(dir);
}
static void searchenv_cwd8(const char *temp)
{
    char path[MAX_PATH],buf[MAX_PATH],want[MAX_PATH]; FILE *f=NULL; int r,e;
    snprintf(path,sizeof(path),"%ssecwd.tmp",temp);remove(path);
    if(p_fopen_s(&f,path,"w")==0&&f)closefile(f);
    memset(buf,0x55,sizeof(buf)); errno=0; r=p_searchenv_s("secwd.tmp","SEARCHENVTEST",buf,sizeof(buf)); e=errno;
    snprintf(want,sizeof(want),"%ssecwd.tmp",temp);
    ok(r==0,"search8-cwd ret=%d\n",r);ok(e==0,"search8-cwd errno=%d\n",e);ok(strcmp(buf,want)==0,"search8-cwd out=%s want=%s\n",buf,want);
    remove(path);
}
static void searchenv_wide(const char *temp)
{
    wchar_t wbuf[MAX_PATH],wwant[MAX_PATH],wfile[32]; char path[MAX_PATH]; FILE *f=NULL; DWORD length; int r,e;
    wcscpy(wfile,L"secwd.tmp");
    length = GetFullPathNameW(wfile, ARRAY_SIZE(wwant), wwant, NULL);
    ok(length && length < ARRAY_SIZE(wwant), "Cannot resolve wide fixture path\n");
    if (!length || length >= ARRAY_SIZE(wwant)) return;
    snprintf(path,sizeof(path),"%ssecwd.tmp",temp);remove(path);if(p_fopen_s(&f,path,"w")==0&&f)closefile(f);
    memset(wbuf,0x55,sizeof(wbuf)); errno=0; r=p_wsearchenv_s(wfile,L"SEARCHENVTEST",wbuf,MAX_PATH); e=errno;
    ok(r==0,"searchw-cwd ret=%d\n",r);ok(e==0,"searchw-cwd errno=%d\n",e);ok(wcscmp(wbuf,wwant)==0,"searchw-cwd out=%ls want=%ls\n",wbuf,wwant);remove(path);
    memset(wbuf,0x55,sizeof(wbuf)); wcscpy(wbuf,L"keep"); errno=0; r=p_wsearchenv_s(NULL,L"SEARCHENVTEST",wbuf,MAX_PATH); e=errno;
    ok(r==EINVAL,"searchw-nullfile ret=%d\n",r);ok(e==EINVAL,"searchw-nullfile errno=%d\n",e);ok(wbuf[0]==0,"searchw-nullfile first=%04x\n",(unsigned int)wbuf[0]);
    memset(wbuf,0x55,sizeof(wbuf)); errno=0; r=p_wsearchenv_s(L"",L"SEARCHENVTEST",wbuf,MAX_PATH); e=errno;
    ok(r==ENOENT,"searchw-empty ret=%d\n",r);ok(e==ENOENT,"searchw-empty errno=%d\n",e);ok(wbuf[0]==0,"searchw-empty first=%04x\n",(unsigned int)wbuf[0]);
    memset(wbuf,0x55,sizeof(wbuf)); wcscpy(wbuf,L"untouched"); errno=0; r=p_wsearchenv_s(L"not-present-zq.tmp",L"SEARCHENV_MISSING",wbuf,MAX_PATH); e=errno;
    ok(r==ENOENT,"searchw-noenv ret=%d\n",r);ok(e==ENOENT,"searchw-noenv errno=%d\n",e);ok(wbuf[0]==0,"searchw-noenv first=%04x\n",(unsigned int)wbuf[0]);
}


static void clearerr_secure(void)
{
    FILE *f=NULL; int r,e;
    errno=0;r=p_clearerr_s(NULL);e=errno;ok(r==EINVAL,"clearerr-null ret=%d\n",r);ok(e==EINVAL,"clearerr-null errno=%d\n",e);
    remove("clearerr.tmp");if(p_fopen_s(&f,"clearerr.tmp","w+")==0&&f){fputc('x',f);rewind(f);fgetc(f);fgetc(f);}
    ok(f!=NULL&&feof(f),"clearerr eof file=%p feof=%d\n",f,f?feof(f):-1);
    if(f){errno=0;r=p_clearerr_s(f);e=errno;ok(r==0,"clearerr ret=%d\n",r);ok(e==0,"clearerr errno=%d\n",e);ok(!feof(f)&&!ferror(f),"clearerr flags eof=%d err=%d\n",feof(f),ferror(f));closefile(f);}
    remove("clearerr.tmp");
}
static void chsize_secure(void)
{
    FILE *f=NULL;char z[3]={1,1,1};int fd=-1,r,e;long n;
    remove("chsize.tmp");if(p_fopen_s(&f,"chsize.tmp","w+b")==0&&f){fwrite("abcde",1,5,f);fflush(f);fd=_fileno(f);}
    ok(fd>=0,"chsize open fd=%d\n",fd);
    if(fd>=0){errno=0;r=p_chsize_s(fd,3);e=errno;n=_lseek(fd,0,SEEK_END);ok(r==0,"chsize-trunc ret=%d\n",r);ok(e==0,"chsize-trunc errno=%d\n",e);ok(n==3,"chsize-trunc len=%ld\n",n);
    errno=0;r=p_chsize_s(fd,6);e=errno;n=_lseek(fd,0,SEEK_END);ok(r==0,"chsize-extend ret=%d\n",r);ok(e==0,"chsize-extend errno=%d\n",e);ok(n==6,"chsize-extend len=%ld\n",n);
    _lseek(fd,3,SEEK_SET);_read(fd,z,3);ok(z[0]==0&&z[1]==0&&z[2]==0,"chsize zeroes=%02x%02x%02x\n",(unsigned char)z[0],(unsigned char)z[1],(unsigned char)z[2]);
    errno=0;r=p_chsize_s(fd,-1);e=errno;ok(r==EINVAL,"chsize-negative ret=%d\n",r);ok(e==EINVAL,"chsize-negative errno=%d\n",e);
    }
    closefile(f);
    errno=0;r=p_chsize_s(-1,1);e=errno;ok(r==EBADF,"chsize-badfd ret=%d\n",r);ok(e==EBADF,"chsize-badfd errno=%d\n",e);
    remove("chsize.tmp");
}


static void access_check8(const char *tag,const char *path,int mode,int want)
{
    int r,e;errno=0;r=p_access_s(path,mode);e=errno;ok(r==want,"access8-%s ret=%d\n",tag,r);ok(e==want,"access8-%s errno=%d\n",tag,e);
}
static void access_checkw(const char *tag,const wchar_t *path,int mode,int want)
{
    int r,e;errno=0;r=p_waccess_s(path,mode);e=errno;ok(r==want,"accessw-%s ret=%d\n",tag,r);ok(e==want,"accessw-%s errno=%d\n",tag,e);
}
static void access_secure(void)
{
    FILE *f=NULL;remove("access.tmp");if(p_fopen_s(&f,"access.tmp","w")==0&&f)closefile(f);
    access_check8("null",NULL,0,EINVAL);access_check8("mode1","access.tmp",1,EINVAL);access_check8("mode8","access.tmp",8,EINVAL);access_check8("modeneg","access.tmp",-1,EINVAL);
    access_check8("exist0","access.tmp",0,0);access_check8("exist2","access.tmp",2,0);access_check8("exist4","access.tmp",4,0);access_check8("exist6","access.tmp",6,0);
    access_check8("missing","not-access-zq.tmp",0,ENOENT);access_check8("missing1","not-access-zq.tmp",1,EINVAL);access_check8("missing8","not-access-zq.tmp",8,EINVAL);
    access_checkw("null",NULL,0,EINVAL);access_checkw("mode1",L"access.tmp",1,EINVAL);access_checkw("mode8",L"access.tmp",8,EINVAL);access_checkw("modeneg",L"access.tmp",-1,EINVAL);
    access_checkw("exist0",L"access.tmp",0,0);access_checkw("exist2",L"access.tmp",2,0);access_checkw("exist4",L"access.tmp",4,0);access_checkw("exist6",L"access.tmp",6,0);
    access_checkw("missing",L"not-access-zq.tmp",0,ENOENT);access_checkw("missing1",L"not-access-zq.tmp",1,EINVAL);access_checkw("missing8",L"not-access-zq.tmp",8,EINVAL);remove("access.tmp");
}


static void sopen_error8(const char *tag,const char *path,int oflags,int shflags,int pmode,int want)
{
    int fd=0x13579,r,e;errno=0;r=p_sopen_s(&fd,path,oflags,shflags,pmode);e=errno;
    ok(r==want,"sopen8-%s ret=%d want=%d\n",tag,r,want);ok(e==want,"sopen8-%s errno=%d want=%d\n",tag,e,want);ok(fd==-1,"sopen8-%s fd=%d\n",tag,fd);
    if(fd>=0)_close(fd);
}
static void sopen_errorw(const char *tag,const wchar_t *path,int oflags,int shflags,int pmode,int want)
{
    int fd=0x13579,r,e;errno=0;r=p_wsopen_s(&fd,path,oflags,shflags,pmode);e=errno;
    ok(r==want,"sopenw-%s ret=%d want=%d\n",tag,r,want);ok(e==want,"sopenw-%s errno=%d want=%d\n",tag,e,want);ok(fd==-1,"sopenw-%s fd=%d\n",tag,fd);
    if(fd>=0)_close(fd);
}
static void sopen_valid8(void)
{
    int fd=-1,r,e,wr=-1,rr=-1;long pos=-2;char buf[4]={0,0,0,0};
    remove("sopen8.tmp");errno=0;r=p_sopen_s(&fd,"sopen8.tmp",_O_CREAT|_O_TRUNC|_O_RDWR|_O_BINARY,_SH_DENYNO,_S_IREAD|_S_IWRITE);e=errno;
    ok(r==0,"sopen8-open ret=%d\n",r);ok(e==0,"sopen8-open errno=%d\n",e);ok(fd>=0,"sopen8-open fd=%d\n",fd);
    if(fd>=0){wr=_write(fd,"abc",3);pos=_lseek(fd,0,SEEK_SET);rr=_read(fd,buf,3);_close(fd);}
    ok(wr==3,"sopen8 write=%d\n",wr);ok(pos==0,"sopen8 seek=%ld\n",pos);ok(rr==3,"sopen8 read=%d\n",rr);ok(memcmp(buf,"abc",4)==0,"sopen8 data=%02x%02x%02x%02x\n",(unsigned char)buf[0],(unsigned char)buf[1],(unsigned char)buf[2],(unsigned char)buf[3]);
    remove("sopen8.tmp");
}
static void sopen_validw(void)
{
    int fd=-1,r,e,wr=-1,rr=-1;long pos=-2;char buf[4]={0,0,0,0};
    _wremove(L"sopenw.tmp");errno=0;r=p_wsopen_s(&fd,L"sopenw.tmp",_O_CREAT|_O_TRUNC|_O_RDWR|_O_BINARY,_SH_DENYNO,_S_IREAD|_S_IWRITE);e=errno;
    ok(r==0,"sopenw-open ret=%d\n",r);ok(e==0,"sopenw-open errno=%d\n",e);ok(fd>=0,"sopenw-open fd=%d\n",fd);
    if(fd>=0){wr=_write(fd,"def",3);pos=_lseek(fd,0,SEEK_SET);rr=_read(fd,buf,3);_close(fd);}
    ok(wr==3,"sopenw write=%d\n",wr);ok(pos==0,"sopenw seek=%ld\n",pos);ok(rr==3,"sopenw read=%d\n",rr);ok(memcmp(buf,"def",4)==0,"sopenw data=%02x%02x%02x%02x\n",(unsigned char)buf[0],(unsigned char)buf[1],(unsigned char)buf[2],(unsigned char)buf[3]);
    _wremove(L"sopenw.tmp");
}

static void sopen_success8(const char *tag,const char *path,int oflags,int shflags,int pmode)
{
    int fd=0x13579,r,e;errno=0;r=p_sopen_s(&fd,path,oflags,shflags,pmode);e=errno;
    ok(r==0,"sopen8-%s ret=%d\n",tag,r);ok(e==0,"sopen8-%s errno=%d\n",tag,e);ok(fd>=0,"sopen8-%s fd=%d\n",tag,fd);
    if(fd>=0)_close(fd);
}
static void sopen_successw(const char *tag,const wchar_t *path,int oflags,int shflags,int pmode)
{
    int fd=0x13579,r,e;errno=0;r=p_wsopen_s(&fd,path,oflags,shflags,pmode);e=errno;
    ok(r==0,"sopenw-%s ret=%d\n",tag,r);ok(e==0,"sopenw-%s errno=%d\n",tag,e);ok(fd>=0,"sopenw-%s fd=%d\n",tag,fd);
    if(fd>=0)_close(fd);
}
static void sopen_share8(const char *tag,int firstof,int firstsh,int secondof,int want)
{
    int fd1=-1,fd2=0x13579,r1,r2,e1,e2;
    errno=0;r1=p_sopen_s(&fd1,"sopen8x.tmp",firstof|_O_BINARY,firstsh,0);e1=errno;
    ok(r1==0,"sopen8-share%s firstret=%d\n",tag,r1);ok(e1==0,"sopen8-share%s firsterrno=%d\n",tag,e1);ok(fd1>=0,"sopen8-share%s firstfd=%d\n",tag,fd1);
    errno=0;r2=p_sopen_s(&fd2,"sopen8x.tmp",secondof|_O_BINARY,_SH_DENYNO,0);e2=errno;
    ok(r2==want,"sopen8-share%s ret=%d want=%d\n",tag,r2,want);ok(e2==want,"sopen8-share%s errno=%d want=%d\n",tag,e2,want);
    if(want) ok(fd2==-1,"sopen8-share%s fd=%d\n",tag,fd2); else ok(fd2>=0,"sopen8-share%s fd=%d\n",tag,fd2);
    if(fd2>=0)_close(fd2);if(fd1>=0)_close(fd1);
}
static void sopen_sharew(const char *tag,int firstof,int firstsh,int secondof,int want)
{
    int fd1=-1,fd2=0x13579,r1,r2,e1,e2;
    errno=0;r1=p_wsopen_s(&fd1,L"sopen8x.tmp",firstof|_O_BINARY,firstsh,0);e1=errno;
    ok(r1==0,"sopenw-share%s firstret=%d\n",tag,r1);ok(e1==0,"sopenw-share%s firsterrno=%d\n",tag,e1);ok(fd1>=0,"sopenw-share%s firstfd=%d\n",tag,fd1);
    errno=0;r2=p_wsopen_s(&fd2,L"sopen8x.tmp",secondof|_O_BINARY,_SH_DENYNO,0);e2=errno;
    ok(r2==want,"sopenw-share%s ret=%d want=%d\n",tag,r2,want);ok(e2==want,"sopenw-share%s errno=%d want=%d\n",tag,e2,want);
    if(want) ok(fd2==-1,"sopenw-share%s fd=%d\n",tag,fd2); else ok(fd2>=0,"sopenw-share%s fd=%d\n",tag,fd2);
    if(fd2>=0)_close(fd2);if(fd1>=0)_close(fd1);
}

static void sopen_validation(void)
{
    int r,e;
    errno=0;r=p_sopen_s(NULL,"sopen8.tmp",_O_RDONLY,_SH_DENYNO,0);e=errno;
    ok(r==EINVAL,"sopen8-nullout ret=%d\n",r);ok(e==EINVAL,"sopen8-nullout errno=%d\n",e);
    errno=0;r=p_wsopen_s(NULL,L"sopenw.tmp",_O_RDONLY,_SH_DENYNO,0);e=errno;
    ok(r==EINVAL,"sopenw-nullout ret=%d\n",r);ok(e==EINVAL,"sopenw-nullout errno=%d\n",e);
    sopen_valid8();sopen_validw();
    sopen_error8("nullname",NULL,_O_RDONLY,_SH_DENYNO,0,EINVAL);
    sopen_error8("missing","not-sopen-zq.tmp",_O_RDONLY,_SH_DENYNO,0,ENOENT);
    sopen_error8("excl","sopen8x.tmp",_O_CREAT|_O_EXCL|_O_RDWR|_O_BINARY,_SH_DENYNO,_S_IREAD|_S_IWRITE,EEXIST);
    sopen_error8("accmode","sopen8x.tmp",_O_WRONLY|_O_RDWR|_O_BINARY,_SH_DENYNO,0,EINVAL);
    sopen_success8("unsupported","sopen8x.tmp",0x80000|_O_RDONLY|_O_BINARY,_SH_DENYNO,0);
    sopen_error8("truncread","sopen8x.tmp",_O_RDONLY|_O_TRUNC|_O_BINARY,_SH_DENYNO,0,EINVAL);
    sopen_error8("share0","sopen8x.tmp",_O_RDONLY|_O_BINARY,0,0,EINVAL);
    sopen_error8("share8","sopen8x.tmp",_O_RDONLY|_O_BINARY,8,0,EINVAL);
    sopen_error8("badpmode","sopen8x.tmp",_O_CREAT|_O_RDWR|_O_BINARY,_SH_DENYNO,0x8000,EINVAL);
    sopen_error8("badpmodenocreate","sopen8x.tmp",_O_RDONLY|_O_BINARY,_SH_DENYNO,0x8000,EINVAL);
    sopen_errorw("nullname",NULL,_O_RDONLY,_SH_DENYNO,0,EINVAL);
    sopen_errorw("missing",L"not-sopen-zq.tmp",_O_RDONLY,_SH_DENYNO,0,ENOENT);
    sopen_errorw("excl",L"sopen8x.tmp",_O_CREAT|_O_EXCL|_O_RDWR|_O_BINARY,_SH_DENYNO,_S_IREAD|_S_IWRITE,EEXIST);
    sopen_errorw("accmode",L"sopen8x.tmp",_O_WRONLY|_O_RDWR|_O_BINARY,_SH_DENYNO,0,EINVAL);
    sopen_successw("unsupported",L"sopen8x.tmp",0x80000|_O_RDONLY|_O_BINARY,_SH_DENYNO,0);
    sopen_errorw("truncread",L"sopen8x.tmp",_O_RDONLY|_O_TRUNC|_O_BINARY,_SH_DENYNO,0,EINVAL);
    sopen_errorw("share0",L"sopen8x.tmp",_O_RDONLY|_O_BINARY,0,0,EINVAL);
    sopen_errorw("share8",L"sopen8x.tmp",_O_RDONLY|_O_BINARY,8,0,EINVAL);
    sopen_errorw("badpmode",L"sopen8x.tmp",_O_CREAT|_O_RDWR|_O_BINARY,_SH_DENYNO,0x8000,EINVAL);
    sopen_errorw("badpmodenocreate",L"sopen8x.tmp",_O_RDONLY|_O_BINARY,_SH_DENYNO,0x8000,EINVAL);
    sopen_share8("denywrite-write",_O_RDONLY,_SH_DENYWR,_O_WRONLY,EACCES);
    sopen_share8("denywrite-read",_O_RDONLY,_SH_DENYWR,_O_RDONLY,0);
    sopen_share8("denyread-read",_O_WRONLY,_SH_DENYRD,_O_RDONLY,EACCES);
    sopen_share8("denyread-write",_O_WRONLY,_SH_DENYRD,_O_WRONLY,0);
    sopen_share8("denyall-read",_O_RDONLY,_SH_DENYRW,_O_RDONLY,EACCES);
    sopen_share8("denynone-write",_O_RDONLY,_SH_DENYNO,_O_WRONLY,0);
    sopen_sharew("denywrite-write",_O_RDONLY,_SH_DENYWR,_O_WRONLY,EACCES);
    sopen_sharew("denynone-write",_O_RDONLY,_SH_DENYNO,_O_WRONLY,0);
}

static void tmpnam_shape8(const char *tag, TMPNAM8 fn)
{
    char a[64], b[64]; int r, e; size_t i, dot;
    memset(a, 0x55, sizeof(a)); memset(b, 0x55, sizeof(b));
    errno = 0; r = fn(a, sizeof(a)); e = errno;
    ok(r == 0, "%s ret=%d\n", tag, r); ok(e == 0, "%s errno=%d\n", tag, e);
    {
        char temp[MAX_PATH];
        DWORD len = GetTempPathA(ARRAY_SIZE(temp), temp);
        ok(len != 0 && len < ARRAY_SIZE(temp), "%s temp length=%lu\n", tag, len);
        ok(strncmp(a, temp, len) == 0, "%s prefix %02x %02x\n", tag, (unsigned char)a[0], (unsigned char)a[1]);
        ok(a[len] == 'u', "%s secure marker=%02x\n", tag, (unsigned char)a[len]);
        dot = 0; for (i = len + 1; i < sizeof(a) && a[i]; i++) if (a[i] == '.') dot = i;
    }
    ok(dot > 2, "%s dot=%u\n", tag, (unsigned int)dot);
    errno = 0; r = fn(b, sizeof(b));
    ok(r == 0, "%s second ret=%d\n", tag, r); ok(strcmp(a, b) != 0, "%s not unique\n", tag);
    memset(a, 0x55, sizeof(a)); errno = 0; r = fn(a, 2); e = errno;
    ok(r == ERANGE, "%s-short ret=%d\n", tag, r); ok(e == ERANGE, "%s-short errno=%d\n", tag, e);
    ok(a[0] == 0, "%s-short first=%02x\n", tag, (unsigned char)a[0]); ok((unsigned char)a[2] == 0x55, "%s-short guard=%02x\n", tag, (unsigned char)a[2]);
    errno = 0; r = fn(NULL, 64); e = errno;
    ok(r == EINVAL, "%s-null ret=%d\n", tag, r); ok(e == EINVAL, "%s-null errno=%d\n", tag, e);
}
static void tmpnam_shapew(const char *tag, TMPNAMW fn)
{
    wchar_t a[64], b[64]; int r, e; size_t i, dot;
    memset(a, 0x55, sizeof(a)); memset(b, 0x55, sizeof(b));
    errno = 0; r = fn(a, 64); e = errno;
    ok(r == 0, "%s ret=%d\n", tag, r); ok(e == 0, "%s errno=%d\n", tag, e);
    {
        wchar_t temp[MAX_PATH];
        DWORD len = GetTempPathW(ARRAY_SIZE(temp), temp);
        ok(len != 0 && len < ARRAY_SIZE(temp), "%s temp length=%lu\n", tag, len);
        ok(wcsncmp(a, temp, len) == 0, "%s prefix %04x %04x\n", tag, (unsigned int)a[0], (unsigned int)a[1]);
        ok(a[len] == L'x', "%s secure marker=%04x\n", tag, (unsigned int)a[len]);
        dot = 0; for (i = len + 1; i < 64 && a[i]; i++) if (a[i] == L'.') dot = i;
    }
    ok(dot > 2, "%s dot=%u\n", tag, (unsigned int)dot);
    r = fn(b, 64); ok(r == 0, "%s second ret=%d\n", tag, r); ok(wcscmp(a, b) != 0, "%s not unique\n", tag);
    memset(a, 0x55, sizeof(a)); errno = 0; r = fn(a, 2); e = errno;
    ok(r == ERANGE, "%s-short ret=%d\n", tag, r); ok(e == ERANGE, "%s-short errno=%d\n", tag, e);
    ok(a[0] == 0, "%s-short first=%04x\n", tag, (unsigned int)a[0]); ok((unsigned int)a[2] == 0x5555, "%s-short guard=%04x\n", tag, (unsigned int)a[2]);
}

static void tmpnam_secure_sequence(void)
{
    char a[64], b[64], *dot;
    wchar_t wa[64], wb[64], *wdot;
    int r, e;

    memset(a, 0x55, sizeof(a));
    errno = 7; r = p_tmpnam_s(a, sizeof(a)); e = errno;
    ok(r == 0, "tmpnam-seq8-first ret=%d\n", r);
    ok(e == 7, "tmpnam-seq8-first errno=%d\n", e);
    dot = strchr(a, '.');
    ok(dot != NULL && strcmp(dot, ".0") == 0, "tmpnam-seq8-first suffix=%s\n", dot ? dot : "missing");

    memset(b, 0x55, sizeof(b));
    errno = 7; r = p_tmpnam_s(b, sizeof(b)); e = errno;
    ok(r == 0, "tmpnam-seq8-second ret=%d\n", r);
    ok(e == 7, "tmpnam-seq8-second errno=%d\n", e);
    dot = strchr(b, '.');
    ok(dot != NULL && strcmp(dot, ".1") == 0, "tmpnam-seq8-second suffix=%s\n", dot ? dot : "missing");

    memset(wa, 0x55, sizeof(wa));
    errno = 7; r = p_wtmpnam_s(wa, 64); e = errno;
    ok(r == 0, "tmpnamseqw-first ret=%d\n", r);
    ok(e == 7, "tmpnamseqw-first errno=%d\n", e);
    wdot = wcschr(wa, L'.');
    ok(wdot != NULL && wcscmp(wdot, L".0") == 0, "tmpnamseqw-first suffix=%ls\n", wdot ? wdot : L"missing");

    memset(wb, 0x55, sizeof(wb));
    errno = 7; r = p_wtmpnam_s(wb, 64); e = errno;
    ok(r == 0, "tmpnamseqw-second ret=%d\n", r);
    ok(e == 7, "tmpnamseqw-second errno=%d\n", e);
    wdot = wcschr(wb, L'.');
    ok(wdot != NULL && wcscmp(wdot, L".1") == 0, "tmpnamseqw-second suffix=%ls\n", wdot ? wdot : L"missing");
}

static void file_errno_preservation(void)
{
    FILE *f = NULL, *out = NULL;
    char pat[32], search[MAX_PATH];
    wchar_t wpat[32], wsearch[MAX_PATH];
    int fd = -1, r, e;

    remove("sfe-open.tmp");
    errno = 7; r = p_fopen_s(&f, "sfe-open.tmp", "w"); e = errno;
    ok(r == 0, "errno-open ret=%d\n", r); ok(e == 7, "errno-open errno=%d\n", e); ok(f != NULL, "errno-open stream\n");
    if (f) closefile(f);
    errno = 7; r = p_fopen_s(&f, "sfe-open.tmp", "r"); e = errno;
    ok(r == 0, "errno-read ret=%d\n", r); ok(e == 7, "errno-read errno=%d\n", e); ok(f != NULL, "errno-read stream\n");
    if (f)
    {
        errno = 7; r = p_freopen_s(&out, "sfe-reopen.tmp", "w", f); e = errno;
        ok(r == 0, "errno-reopen ret=%d\n", r); ok(e == 7, "errno-reopen errno=%d\n", e);
        ok(out == f, "errno-reopen out=%p src=%p\n", out, f);
        if (out) closefile(out);
    }
    remove("sfe-open.tmp"); remove("sfe-reopen.tmp");

    strcpy(pat, "sfeXXXXXX"); errno = 7; r = p_mktemp_s(pat, sizeof(pat)); e = errno;
    ok(r == 0, "errno-mktemp8 ret=%d\n", r); ok(e == 7, "errno-mktemp8 errno=%d\n", e);
    wcscpy(wpat, L"sfeXXXXXX"); errno = 7; r = p_wmktemp_s(wpat, 32); e = errno;
    ok(r == 0, "errno-mktempw ret=%d\n", r); ok(e == 7, "errno-mktempw errno=%d\n", e);

    f = NULL; remove("sfe-search.tmp");
    if (p_fopen_s(&f, "sfe-search.tmp", "w") == 0 && f) closefile(f);
    memset(search, 0x55, sizeof(search)); errno = 7; r = p_searchenv_s("sfe-search.tmp", "SEARCHENV_MISSING", search, sizeof(search)); e = errno;
    ok(r == 0, "errno-search8 ret=%d\n", r); ok(e == 7, "errno-search8 errno=%d\n", e);
    memset(wsearch, 0x55, sizeof(wsearch)); errno = 7; r = p_wsearchenv_s(L"sfe-search.tmp", L"SEARCHENV_MISSING", wsearch, ARRAY_SIZE(wsearch)); e = errno;
    ok(r == 0, "errno-searchw ret=%d\n", r); ok(e == 7, "errno-searchw errno=%d\n", e);
    remove("sfe-search.tmp");

    f = NULL; remove("sfe-io.tmp");
    if (p_fopen_s(&f, "sfe-io.tmp", "w+b") == 0 && f)
    {
        fputc('x', f); rewind(f); fgetc(f); fgetc(f);
        errno = 7; r = p_clearerr_s(f); e = errno;
        ok(r == 0, "errno-clearerr ret=%d\n", r); ok(e == 7, "errno-clearerr errno=%d\n", e); ok(!feof(f), "errno-clearerr eof=%d\n", feof(f));
        fd = _fileno(f);
        errno = 7; r = p_chsize_s(fd, 1); e = errno;
        ok(r == 0, "errno-chsize ret=%d\n", r); ok(e == 7, "errno-chsize errno=%d\n", e);
        closefile(f);
    }
    remove("sfe-io.tmp");

    f = NULL; remove("sfe-access.tmp");
    if (p_fopen_s(&f, "sfe-access.tmp", "w") == 0 && f) closefile(f);
    errno = 7; r = p_access_s("sfe-access.tmp", 0); e = errno;
    ok(r == 0, "errno-access ret=%d\n", r); ok(e == 7, "errno-access errno=%d\n", e);
    fd = -1; errno = 7; r = p_sopen_s(&fd, "sfe-access.tmp", _O_RDONLY | _O_BINARY, _SH_DENYNO, 0); e = errno;
    ok(r == 0, "errno-sopen ret=%d\n", r); ok(e == 7, "errno-sopen errno=%d\n", e); ok(fd >= 0, "errno-sopen fd=%d\n", fd);
    if (fd >= 0) _close(fd);
    remove("sfe-access.tmp");
}

static void run_secure_file(const char *temp)
{
    FILE *f = NULL; int r, e;
    tmpnam_secure_sequence();
    file_errno_preservation();
    open_invalid8("nullname", NULL, "r");
    open_invalid8("nullmode", "secfile8.tmp", NULL);
    open_invalid8("badmode", "secfile8.tmp", "q");
    errno = 0; f = (FILE *)(ULONG_PTR)0x13579; r = p_fopen_s(NULL, "secfile8.tmp", "r"); e = errno;
    ok(r == EINVAL, "open8-nullout ret=%d\n", r); ok(e == EINVAL, "open8-nullout errno=%d\n", e);
    errno = 0; f = (FILE *)(ULONG_PTR)0x13579; r = p_fopen_s(&f, "secfile-no-such-7f31.tmp", "r"); e = errno;
    ok(r == ENOENT, "open8-missing ret=%d\n", r); ok(e == ENOENT, "open8-missing errno=%d\n", e); ok(f == NULL, "open8-missing output=%p\n", f);
    open_write_read8();
    errno = 0; f = (FILE *)(ULONG_PTR)0x13579; r = p_wfopen_s(&f, NULL, L"r"); e = errno;
    ok(r == EINVAL, "openw-nullname ret=%d\n", r); ok(e == EINVAL, "openw-nullname errno=%d\n", e); ok(f == NULL, "openw-nullname output=%p\n", f);
    errno = 0; f = (FILE *)(ULONG_PTR)0x13579; r = p_wfopen_s(&f, L"secfile-no-such-7f31.tmp", L"r"); e = errno;
    ok(r == ENOENT, "openw-missing ret=%d\n", r); ok(e == ENOENT, "openw-missing errno=%d\n", e); ok(f == NULL, "openw-missing output=%p\n", f);
    open_write_readw();
    tmpnam_shape8("tmpnam8", p_tmpnam_s);
    tmpnam_shapew("tmpnamw", p_wtmpnam_s);
    mktemp_valid8();
    mktemp_validw();
    mktemp_exhaust8();
    mktemp_exhaustw();
    mktemp_invalid8("fivex", "mk8XXXXX", 10, 1);
    mktemp_invalid8("trailing", "mk8XXXXXXx", 11, 1);
    mktemp_invalid8("nonul", "mk8XXXXXX", 9, 1);
    mktemp_invalid8("zerosize", "mk8XXXXXX", 0, 0);
    errno = 0; r = p_mktemp_s(NULL, 10); e = errno;
    ok(r == EINVAL, "mktemp8-null ret=%d\n", r); ok(e == EINVAL, "mktemp8-null errno=%d\n", e);
    mktemp_invalidw("fivex", L"mkwXXXXX", 10, 1);
    mktemp_invalidw("trailing", L"mkwXXXXXXx", 11, 1);
    mktemp_invalidw("nonul", L"mkwXXXXXX", 9, 1);
    mktemp_invalidw("zerosize", L"mkwXXXXXX", 0, 0);
    errno = 0; r = p_wmktemp_s(NULL, 10); e = errno;
    ok(r == EINVAL, "mktempw-null ret=%d\n", r); ok(e == EINVAL, "mktempw-null errno=%d\n", e);
    searchenv_invalid8();
    searchenv_missing8();
    searchenv_paths8(temp);
    searchenv_cwd8(temp);
    searchenv_wide(temp);
    clearerr_secure();
    chsize_secure();
    access_secure();
    {
        FILE *sf = NULL;
        remove("sopen8x.tmp");
        r = p_fopen_s(&sf, "sopen8x.tmp", "w");
        ok(!r && sf, "Cannot create share-mode fixture, ret=%d\n", r);
        if (!r && sf)
        {
            closefile(sf);
            sopen_validation();
        }
        remove("sopen8x.tmp");
    }
    errno = 0; r = p_freopen_s(NULL, "refopen8.tmp", "r", NULL); e = errno;
    ok(r == EINVAL, "reopen8-nullout ret=%d\n", r); ok(e == EINVAL, "reopen8-nullout errno=%d\n", e);
    errno = 0; f = (FILE *)(ULONG_PTR)0x13579; r = p_freopen_s(&f, "refopen8.tmp", "r", NULL); e = errno;
    ok(r == EINVAL, "reopen8-nullstream ret=%d\n", r); ok(e == EINVAL, "reopen8-nullstream errno=%d\n", e); ok(f == NULL, "reopen8-nullstream output=%p\n", f);
    reopen_failures();
    reopen_write_read8();
    errno = 0; r = p_wfreopen_s(NULL, L"refopenw.tmp", L"r", NULL); e = errno;
    ok(r == EINVAL, "reopenw-nullout ret=%d\n", r); ok(e == EINVAL, "reopenw-nullout errno=%d\n", e);
    errno = 0; f = (FILE *)(ULONG_PTR)0x13579; r = p_wfreopen_s(&f, L"refopenw.tmp", L"r", NULL); e = errno;
    ok(r == EINVAL, "reopenw-nullstream ret=%d\n", r); ok(e == EINVAL, "reopenw-nullstream errno=%d\n", e); ok(f == NULL, "reopenw-nullstream output=%p\n", f);
    reopen_write_readw();
    errno = 0; r = p_tmpfile_s(NULL); e = errno;
    ok(r == EINVAL, "tmpfile-null ret=%d\n", r); ok(e == EINVAL, "tmpfile-null errno=%d\n", e);
    ok(InvalidParameters == 62, "invalid handler count=%u\n", InvalidParameters);
}

static void tmpfile_in_private_root(const char *work)
{
    HANDLE mutex;
    DWORD wait, drives, flags = DDD_NO_BROADCAST_SYSTEM;
    char drive[] = "Z:", root[] = "Z:\\", target[MAX_PATH];
    FILE *f = NULL;
    int r, e;

    /* Legacy tmpfile_s creates its file in the current drive's root. */
    mutex = CreateMutexA(NULL, FALSE, "LiberNT_apitest_secure_file_drive");
    if (!mutex) { skip("Cannot reserve a temporary drive letter\n"); return; }
    wait = WaitForSingleObject(mutex, INFINITE);
    if (wait != WAIT_OBJECT_0 && wait != WAIT_ABANDONED)
    {
        skip("Cannot lock the temporary drive fixture\n");
        CloseHandle(mutex);
        return;
    }
    drives = GetLogicalDrives();
    for (; drives && drive[0] >= 'D'; --drive[0])
    {
        if (drives & (1u << (drive[0] - 'A'))) continue;
        if (QueryDosDeviceA(drive, target, ARRAY_SIZE(target)) || GetLastError() != ERROR_FILE_NOT_FOUND)
            continue;
        if (DefineDosDeviceA(flags, drive, work)) break;
    }
    if (!drives || drive[0] < 'D')
        skip("Cannot map a temporary drive into the private directory\n");
    else
    {
        root[0] = drive[0];
        if (!SetCurrentDirectoryA(root))
            ok(0, "Cannot enter private drive %s, error %lu\n", root, GetLastError());
        else
        {
            r = p_putenv_s("TMP", "missing-temp-directory");
            ok(!r, "Cannot set TMP, ret=%d\n", r);
            if (!r)
            {
                errno = 7; r = p_tmpfile_s(&f); e = errno;
                ok(r == ENOENT, "tmpfile ret=%d errno=%d stream=%p\n", r, e, f);
                ok(e == ENOENT, "tmpfile errno=%d\n", e);
                ok(f == NULL, "tmpfile stream=%p\n", f);
            }
            ok(SetCurrentDirectoryA(work), "Cannot leave private drive, error %lu\n", GetLastError());
        }
        ok(DefineDosDeviceA(flags | DDD_REMOVE_DEFINITION | DDD_EXACT_MATCH_ON_REMOVE, drive, work),
           "Cannot remove drive %s, error %lu\n", drive, GetLastError());
    }
    ReleaseMutex(mutex);
    CloseHandle(mutex);
}

START_TEST(secure_file)
{
    static const char *const env_names[] = { "TMP", "SEARCHENVTEST", "SEARCHENV_MISSING" };
    char *saved[ARRAY_SIZE(env_names)] = { NULL };
    char original[MAX_PATH], temp[MAX_PATH], work[MAX_PATH], prefix[MAX_PATH];
    unsigned int i, attempt;
    DWORD length;

    if (!load()) { skip("secure file exports missing\n"); return; }
    _set_thread_local_invalid_parameter_handler(CountInvalidParameter);
    length = GetCurrentDirectoryA(ARRAY_SIZE(original), original);
    ok(length && length < ARRAY_SIZE(original), "Cannot save working directory\n");
    if (!length || length >= ARRAY_SIZE(original)) return;
    length = GetTempPathA(ARRAY_SIZE(temp), temp);
    /* Reserve space for the directory name and longest nested search fixture. */
    ok(length && length + 50 < sizeof(temp), "Invalid temp path length %lu\n", length);
    if (!length || length + 50 >= sizeof(temp)) return;
    for (attempt = 0; ; ++attempt)
    {
        snprintf(work, sizeof(work), "%ssf-%lx-%u", temp, GetCurrentProcessId(), attempt);
        if (CreateDirectoryA(work, NULL)) break;
        if (GetLastError() != ERROR_ALREADY_EXISTS || attempt == 255)
        {
            ok(0, "Cannot create a private test directory, error %lu\n", GetLastError());
            return;
        }
    }
    if (!SetCurrentDirectoryA(work))
        ok(0, "Cannot enter private test directory, error %lu\n", GetLastError());
    else
    {
        for (i = 0; i < ARRAY_SIZE(env_names); ++i)
        {
            const char *value = getenv(env_names[i]);
            if (value && !(saved[i] = _strdup(value))) break;
        }
        ok(i == ARRAY_SIZE(env_names), "Cannot save fixture environment\n");
        if (i == ARRAY_SIZE(env_names))
        {
            snprintf(prefix, sizeof(prefix), "%s\\", work);
            run_secure_file(prefix);
            tmpfile_in_private_root(work);
            for (i = 0; i < ARRAY_SIZE(env_names); ++i)
                ok(!p_putenv_s(env_names[i], saved[i] ? saved[i] : ""), "Cannot restore %s\n", env_names[i]);
        }
        for (i = 0; i < ARRAY_SIZE(env_names); ++i) free(saved[i]);
        ok(SetCurrentDirectoryA(original), "Cannot restore working directory, error %lu\n", GetLastError());
    }
    ok(RemoveDirectoryA(work), "Private test directory still contains files, error %lu\n", GetLastError());
}
