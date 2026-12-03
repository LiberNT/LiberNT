/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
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
    HMODULE m = LoadLibraryA(TEST_DLL_NAME);
    ok(m != NULL, "load failed\n");
    if (!m) return 0;
#define G(n,p) p=(void*)GetProcAddress(m,n);ok(p!=NULL,n " missing\n")
    G("fopen_s",p_fopen_s);G("_wfopen_s",p_wfopen_s);G("tmpnam_s",p_tmpnam_s);G("_wtmpnam_s",p_wtmpnam_s);G("tmpfile_s",p_tmpfile_s);G("_putenv_s",p_putenv_s);G("freopen_s",p_freopen_s);G("_wfreopen_s",p_wfreopen_s);G("_mktemp_s",p_mktemp_s);G("_wmktemp_s",p_wmktemp_s);G("_searchenv_s",p_searchenv_s);G("_wsearchenv_s",p_wsearchenv_s);G("clearerr_s",p_clearerr_s);G("_chsize_s",p_chsize_s);G("_access_s",p_access_s);G("_waccess_s",p_waccess_s);G("_sopen_s",p_sopen_s);G("_wsopen_s",p_wsopen_s);
#undef G
    return p_fopen_s && p_wfopen_s && p_tmpnam_s && p_wtmpnam_s && p_tmpfile_s && p_putenv_s && p_freopen_s && p_wfreopen_s && p_mktemp_s && p_wmktemp_s && p_searchenv_s && p_wsearchenv_s && p_clearerr_s && p_chsize_s && p_access_s && p_waccess_s && p_sopen_s && p_wsopen_s;
}
static void closefile(FILE *f) { if (f) fclose(f); }
static int use_writable_root(void)
{
    char root[] = "C:\\"; DWORD drives = GetLogicalDrives(); int i;
    for (i = 2; i < 26; i++)
    {
        char probe[MAX_PATH]; HANDLE h; UINT type;
        if (!(drives & (1u << i))) continue;
        root[0] = (char)('A' + i);
        type = GetDriveTypeA(root);
        if (type != DRIVE_FIXED && type != DRIVE_REMOVABLE && type != DRIVE_RAMDISK) continue;
        strcpy(probe, root); strcat(probe, "secfile-root-probe-7f31.tmp");
        h = CreateFileA(probe, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
        if (h == INVALID_HANDLE_VALUE) continue;
        CloseHandle(h); DeleteFileA(probe);
        return SetCurrentDirectoryA(root) != 0;
    }
    return 0;
}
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

static int reopen_source_index;
static FILE *reopen_source8(void)
{
    char name[32]; FILE *f = NULL;
    sprintf(name, "refopen-src%d.tmp", ++reopen_source_index);
    if (p_fopen_s(&f, name, "w") != 0) return NULL;
    return f;
}
static FILE *reopen_sourcew(void)
{
    char name[32]; wchar_t wname[32]; FILE *f = NULL; size_t i;
    sprintf(name, "refopen-src%d.tmp", ++reopen_source_index);
    for (i = 0; i <= strlen(name); i++) wname[i] = (wchar_t)name[i];
    if (p_wfopen_s(&f, wname, L"w") != 0) return NULL;
    return f;
}
static void reopen_invalid8(const char *tag, const char *name, const char *mode)
{
    FILE *src = reopen_source8(), *out = (FILE *)(ULONG_PTR)0x13579; int r, e;
    ok(src != NULL, "reopen8-%s source=%p\n", tag, src);
    errno = 0; r = p_freopen_s(&out, name, mode, src); e = errno;
    ok(r == EINVAL, "reopen8-%s ret=%d\n", tag, r);
    ok(e == EINVAL, "reopen8-%s errno=%d\n", tag, e);
    ok(out == NULL, "reopen8-%s output=%p\n", tag, out);
}
static void reopen_invalidw(const char *tag, const wchar_t *name, const wchar_t *mode)
{
    FILE *src = reopen_sourcew(), *out = (FILE *)(ULONG_PTR)0x13579; int r, e;
    ok(src != NULL, "reopenw-%s source=%p\n", tag, src);
    errno = 0; r = p_wfreopen_s(&out, name, mode, src); e = errno;
    ok(r == EINVAL, "reopenw-%s ret=%d\n", tag, r);
    ok(e == EINVAL, "reopenw-%s errno=%d\n", tag, e);
    ok(out == NULL, "reopenw-%s output=%p\n", tag, out);
}
static void reopen_error8(const char *tag, const char *name, const char *mode, int expected)
{
    FILE *src = reopen_source8(), *out = (FILE *)(ULONG_PTR)0x13579; int r, e;
    ok(src != NULL, "reopen8-%s source=%p\n", tag, src);
    errno = 0; r = p_freopen_s(&out, name, mode, src); e = errno;
    ok(r == expected, "reopen8-%s ret=%d expected=%d\n", tag, r, expected);
    ok(e == expected, "reopen8-%s errno=%d expected=%d\n", tag, e, expected);
    ok(out == NULL, "reopen8-%s output=%p\n", tag, out);
}
static void reopen_errorw(const char *tag, const wchar_t *name, const wchar_t *mode, int expected)
{
    FILE *src = reopen_sourcew(), *out = (FILE *)(ULONG_PTR)0x13579; int r, e;
    ok(src != NULL, "reopenw-%s source=%p\n", tag, src);
    errno = 0; r = p_wfreopen_s(&out, name, mode, src); e = errno;
    ok(r == expected, "reopenw-%s ret=%d expected=%d\n", tag, r, expected);
    ok(e == expected, "reopenw-%s errno=%d expected=%d\n", tag, e, expected);
    ok(out == NULL, "reopenw-%s output=%p\n", tag, out);
}

static void reopen_close_probe8(const char *tag, const char *newname, const char *mode, int stays_open)
{
    char original[32]; FILE *src = NULL, *out = NULL; int r, e, fd, lr, le;
    sprintf(original, "reclose8-%d.tmp", ++reopen_source_index); remove(original);
    r = p_fopen_s(&src, original, "w");
    ok(r == 0 && src != NULL, "reclose8-%s source ret=%d stream=%p\n", tag, r, src);
    fd = src ? _fileno(src) : -1;
    ok(fd >= 0, "reclose8-%s fd=%d\n", tag, fd);
    if (src) fputc('u', src);
    errno = 0; r = p_freopen_s(&out, newname, mode, src); e = errno; (void)r; (void)e;
    errno = 0; lr = _lseek(fd, 0, SEEK_CUR); le = errno;
    if (stays_open)
    {
        ok(lr >= 0, "reclose8-%s open lseek=%d errno=%d\n", tag, lr, le);
        ok(le == 0, "reclose8-%s open errno=%d\n", tag, le);
    }
    else
    {
        ok(lr == -1, "reclose8-%s closed lseek=%d errno=%d\n", tag, lr, le);
        ok(le == EBADF, "reclose8-%s closed errno=%d\n", tag, le);
    }
}
static void reopen_close_probew(const char *tag, const wchar_t *newname, const wchar_t *mode, int stays_open)
{
    char original8[32]; wchar_t original[32]; FILE *src = NULL, *out = NULL; int r, e, fd, lr, le; size_t i;
    sprintf(original8, "reclosew-%d.tmp", ++reopen_source_index);
    for (i = 0; i <= strlen(original8); i++) original[i] = (wchar_t)original8[i];
    _wremove(original);
    r = p_wfopen_s(&src, original, L"w");
    ok(r == 0 && src != NULL, "reclosew-%s source ret=%d stream=%p\n", tag, r, src);
    fd = src ? _fileno(src) : -1;
    ok(fd >= 0, "reclosew-%s fd=%d\n", tag, fd);
    if (src) fputc('u', src);
    errno = 0; r = p_wfreopen_s(&out, newname, mode, src); e = errno; (void)r; (void)e;
    errno = 0; lr = _lseek(fd, 0, SEEK_CUR); le = errno;
    if (stays_open)
    {
        ok(lr >= 0, "reclosew-%s open lseek=%d errno=%d\n", tag, lr, le);
        ok(le == 0, "reclosew-%s open errno=%d\n", tag, le);
    }
    else
    {
        ok(lr == -1, "reclosew-%s closed lseek=%d errno=%d\n", tag, lr, le);
        ok(le == EBADF, "reclosew-%s closed errno=%d\n", tag, le);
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
    FILE *src = NULL, *out = (FILE *)(ULONG_PTR)0x13579; int r, e;
    remove("refopen8a.tmp"); remove("refopen8b.tmp");
    errno = 0; r = p_fopen_s(&src, "refopen8a.tmp", "w"); e = errno;
    ok(r == 0, "reopen8-open ret=%d\n", r); ok(e == 0, "reopen8-open errno=%d\n", e); ok(src != NULL, "reopen8-open null\n");
    ok(src && fputc('a', src) == 'a', "reopen8-first putc\n");
    errno = 0; r = p_freopen_s(&out, "refopen8b.tmp", "w", src); e = errno;
    ok(r == 0, "reopen8 ret=%d\n", r); ok(e == 0, "reopen8 errno=%d\n", e);
    ok(out != NULL, "reopen8 output=%p\n", out); ok(out == src, "reopen8 same out=%p src=%p\n", out, src);
    if (out)
    {
        ok(fputc('b', out) == 'b', "reopen8 putc\n");
        ok(fclose(out) == 0, "reopen8 close\n");
    }
    else
    {
        ok(1, "reopen8 putc skipped\n"); ok(1, "reopen8 close skipped\n");
    }
    read_char8("old", "refopen8a.tmp", 'a'); read_char8("new", "refopen8b.tmp", 'b');
}
static void reopen_write_readw(void)
{
    FILE *src = NULL, *out = (FILE *)(ULONG_PTR)0x13579; int r, e;
    _wremove(L"refopenwa.tmp"); _wremove(L"refopenwb.tmp");
    errno = 0; r = p_wfopen_s(&src, L"refopenwa.tmp", L"w"); e = errno;
    ok(r == 0, "reopenw-open ret=%d\n", r); ok(e == 0, "reopenw-open errno=%d\n", e); ok(src != NULL, "reopenw-open null\n");
    ok(src && fputc('c', src) == 'c', "reopenw-first putc\n");
    errno = 0; r = p_wfreopen_s(&out, L"refopenwb.tmp", L"w", src); e = errno;
    ok(r == 0, "reopenw ret=%d\n", r); ok(e == 0, "reopenw errno=%d\n", e);
    ok(out != NULL, "reopenw output=%p\n", out); ok(out == src, "reopenw same out=%p src=%p\n", out, src);
    if (out)
    {
        ok(fputc('d', out) == 'd', "reopenw putc\n");
        ok(fclose(out) == 0, "reopenw close\n");
    }
    else
    {
        ok(1, "reopenw putc skipped\n"); ok(1, "reopenw close skipped\n");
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
    strcpy(first, pat);
    rr = p_fopen_s(&out, pat, "w"); ok(rr == 0 && out != NULL, "mktemp8 create ret=%d stream=%p\n", rr, out); closefile(out);
    strcpy(pat, "mk8XXXXXX"); errno = 0; r = p_mktemp_s(pat, sizeof(pat)); e = errno;
    ok(r == 0, "mktemp8-second ret=%d\n", r);
    ok(strlen(pat) == 9 && pat[3] == first[3] + 1, "mktemp8-second alpha=%s first=%s\n", pat, first);
    ok(strcmp(pat + 4, first + 4) == 0, "mktemp8-second digits=%s first=%s\n", pat, first);
    remove(first); remove(pat);
}
static void mktemp_validw(void)
{
    wchar_t pat[32], first[32]; FILE *out = NULL; int r, e, rr;
    wcscpy(pat, L"mkwXXXXXX"); errno = 0; r = p_wmktemp_s(pat, 32); e = errno;
    ok(r == 0, "mktempw ret=%d\n", r); ok(e == 0, "mktempw errno=%d\n", e);
    ok(wcslen(pat) == 9 && memcmp(pat, L"mkw", 3 * sizeof(wchar_t)) == 0, "mktempw shape=%ls\n", pat);
    ok(lower_alpha((int)pat[3]), "mktempw alpha=%04x\n", (unsigned int)pat[3]);
    ok(decimal_digit((int)pat[4]) && decimal_digit((int)pat[5]) && decimal_digit((int)pat[6]) && decimal_digit((int)pat[7]) && decimal_digit((int)pat[8]), "mktempw digits=%ls\n", pat);
    wcscpy(first, pat);
    rr = p_wfopen_s(&out, pat, L"w"); ok(rr == 0 && out != NULL, "mktempw create ret=%d stream=%p\n", rr, out); closefile(out);
    wcscpy(pat, L"mkwXXXXXX"); errno = 0; r = p_wmktemp_s(pat, 32); e = errno;
    ok(r == 0, "mktempw-second ret=%d\n", r);
    ok(wcslen(pat) == 9 && pat[3] == first[3] + 1, "mktempw-second alpha=%ls first=%ls\n", pat, first);
    ok(wcscmp(pat + 4, first + 4) == 0, "mktempw-second digits=%ls first=%ls\n", pat, first);
    _wremove(first); _wremove(pat);
}
static void mktemp_exhaust8(void)
{
    char pat[32], first[32], name[32]; FILE *out; int r, e, i;
    strcpy(pat, "mx8XXXXXX"); r = p_mktemp_s(pat, sizeof(pat));
    ok(r == 0 && strlen(pat) == 9, "mktemp8-exhaust seed ret=%d name=%s\n", r, pat);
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
    ok(r == 0 && wcslen(pat) == 9, "mktempw-exhaust seed ret=%d name=%ls\n", r, pat);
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


static int ends8(const char *s, const char *suffix)
{
    size_t a=strlen(s), b=strlen(suffix); return a>=b && strcmp(s+a-b,suffix)==0;
}
static int endsw(const wchar_t *s, const wchar_t *suffix)
{
    size_t a=wcslen(s), b=wcslen(suffix); return a>=b && wcscmp(s+a-b,suffix)==0;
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
    wchar_t wbuf[MAX_PATH],wwant[MAX_PATH],wfile[32]; char path[MAX_PATH]; FILE *f=NULL; size_t wi; int r,e;
    for(wi=0;temp[wi]&&wi+1<MAX_PATH;wi++)wwant[wi]=(unsigned char)temp[wi];wwant[wi]=0;
    wcscat(wwant,L"secwd.tmp"); wcscpy(wfile,L"secwd.tmp");
    snprintf(path,sizeof(path),"%ssecwd.tmp",temp);remove(path);if(p_fopen_s(&f,path,"w")==0&&f)closefile(f);
    memset(wbuf,0x55,sizeof(wbuf)); errno=0; r=p_wsearchenv_s(wfile,L"SEARCHENVTEST",wbuf,MAX_PATH); e=errno;
    ok(r==0,"searchw-cwd ret=%d\n",r);ok(e==0,"searchw-cwd errno=%d\n",e);ok(wcscmp(wbuf,wwant)==0,"searchw-cwd out=%ls want=%ls\n",wbuf,wwant);remove(path);
    memset(wbuf,0x55,sizeof(wbuf)); wcscpy(wbuf,L"keep"); errno=0; r=p_wsearchenv_s(NULL,L"SEARCHENVTEST",wbuf,MAX_PATH); e=errno;
    ok(r==EINVAL,"searchw-nullfile ret=%d\n",r);ok(e==EINVAL,"searchw-nullfile errno=%d\n",e);ok(wbuf[0]==0,"searchw-nullfile first=%04x\n",(unsigned int)wbuf[0]);
    memset(wbuf,0x55,sizeof(wbuf)); errno=0; r=p_wsearchenv_s(L"",L"SEARCHENVTEST",wbuf,MAX_PATH); e=errno;
    ok(r==ENOENT,"searchw-empty ret=%d\n",r);ok(e==ENOENT,"searchw-empty errno=%d\n",e);ok(wbuf[0]==0,"searchw-empty first=%04x\n",(unsigned int)wbuf[0]);
    memset(wbuf,0x55,sizeof(wbuf)); wcscpy(wbuf,L"untouched"); errno=0; r=p_wsearchenv_s(L"not-present-zq.tmp",L"SEARCHENV_MISSING",wbuf,MAX_PATH); e=errno;
    ok(r==ENOENT,"searchw-noenv ret=%d\n",r);ok(e==ENOENT,"searchw-noenv errno=%d\n",e);ok(wbuf[0]==0,"searchw-noenv first=%04x\n",(unsigned int)wbuf[0]);
    (void)ends8;(void)endsw;
}


static void clearerr_secure(void)
{
    FILE *f=NULL; int r,e;
    errno=0;r=p_clearerr_s(NULL);e=errno;ok(r==EINVAL,"clearerr-null ret=%d\n",r);ok(e==EINVAL,"clearerr-null errno=%d\n",e);
    remove("clearerr.tmp");if(p_fopen_s(&f,"clearerr.tmp","w+")==0&&f){fputc('x',f);rewind(f);fgetc(f);fgetc(f);}
    ok(f!=NULL&&feof(f),"clearerr eof file=%p feof=%d\n",f,f?feof(f):-1);
    if(f){errno=0;r=p_clearerr_s(f);e=errno;ok(r==0,"clearerr ret=%d\n",r);ok(e==0,"clearerr errno=%d\n",e);ok(!feof(f)&&!ferror(f),"clearerr flags eof=%d err=%d\n",feof(f),ferror(f));closefile(f);}
    else{ok(0,"clearerr ret skipped\n");ok(0,"clearerr errno skipped\n");ok(0,"clearerr flags skipped\n");}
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
    closefile(f);}
    else{int i;for(i=0;i<8;i++)ok(0,"chsize skipped\n");}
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
    access_check8("null",NULL,0,EINVAL);access_check8("mode1","access.tmp",1,0);access_check8("mode8","access.tmp",8,0);access_check8("modeneg","access.tmp",-1,EINVAL);
    access_check8("exist0","access.tmp",0,0);access_check8("exist2","access.tmp",2,0);access_check8("exist4","access.tmp",4,0);access_check8("exist6","access.tmp",6,0);
    access_check8("missing","not-access-zq.tmp",0,ENOENT);access_check8("missing1","not-access-zq.tmp",1,ENOENT);access_check8("missing8","not-access-zq.tmp",8,ENOENT);
    access_checkw("null",NULL,0,EINVAL);access_checkw("mode1",L"access.tmp",1,0);access_checkw("mode8",L"access.tmp",8,0);access_checkw("modeneg",L"access.tmp",-1,EINVAL);
    access_checkw("exist0",L"access.tmp",0,0);access_checkw("exist2",L"access.tmp",2,0);access_checkw("exist4",L"access.tmp",4,0);access_checkw("exist6",L"access.tmp",6,0);
    access_checkw("missing",L"not-access-zq.tmp",0,ENOENT);access_checkw("missing1",L"not-access-zq.tmp",1,ENOENT);access_checkw("missing8",L"not-access-zq.tmp",8,ENOENT);remove("access.tmp");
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
    ok(a[0] == '\\' && a[1] == 's', "%s prefix %02x %02x\n", tag, (unsigned char)a[0], (unsigned char)a[1]);
    dot = 0; for (i = 2; i < sizeof(a) && a[i]; i++) if (a[i] == '.') dot = i;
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
    ok(a[0] == L'\\' && a[1] == L's', "%s prefix %04x %04x\n", tag, (unsigned int)a[0], (unsigned int)a[1]);
    dot = 0; for (i = 2; i < 64 && a[i]; i++) if (a[i] == L'.') dot = i;
    ok(dot > 2, "%s dot=%u\n", tag, (unsigned int)dot);
    r = fn(b, 64); ok(r == 0, "%s second ret=%d\n", tag, r); ok(wcscmp(a, b) != 0, "%s not unique\n", tag);
    memset(a, 0x55, sizeof(a)); errno = 0; r = fn(a, 2); e = errno;
    ok(r == ERANGE, "%s-short ret=%d\n", tag, r); ok(e == ERANGE, "%s-short errno=%d\n", tag, e);
    ok(a[0] == 0, "%s-short first=%04x\n", tag, (unsigned int)a[0]); ok((unsigned int)a[2] == 0x5555, "%s-short guard=%04x\n", tag, (unsigned int)a[2]);
}

START_TEST(secure_file)
{
    FILE *f = NULL; int r, e;
    char temp[MAX_PATH]; DWORD tn;
    if (!load()) { skip("secure file exports missing\n"); return; }
    tn = GetTempPathA(MAX_PATH, temp);
    ok(tn != 0 && tn < MAX_PATH, "temp path len=%lu\n", tn);
    ok(SetCurrentDirectoryA(temp) != 0, "chdir temp failed\n");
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
        if (p_fopen_s(&sf, "sopen8x.tmp", "w") == 0 && sf) closefile(sf);
        _chmod("sopen8x.tmp", _S_IREAD | _S_IWRITE);
        sopen_validation();
        remove("sopen8x.tmp");
    }
    errno = 0; r = p_freopen_s(NULL, "refopen8.tmp", "r", NULL); e = errno;
    ok(r == EINVAL, "reopen8-nullout ret=%d\n", r); ok(e == EINVAL, "reopen8-nullout errno=%d\n", e);
    reopen_invalid8("nullname", NULL, "r");
    reopen_invalid8("nullmode", "refopen8.tmp", NULL);
    reopen_invalid8("emptyname", "", "r");
    errno = 0; f = (FILE *)(ULONG_PTR)0x13579; r = p_freopen_s(&f, "refopen8.tmp", "r", NULL); e = errno;
    ok(r == EINVAL, "reopen8-nullstream ret=%d\n", r); ok(e == EINVAL, "reopen8-nullstream errno=%d\n", e); ok(f == NULL, "reopen8-nullstream output=%p\n", f);
    reopen_error8("badmode", "refopen8.tmp", "q", EINVAL);
    reopen_error8("missing", "refopen-no-such-7f31.tmp", "r", ENOENT);
    reopen_close_probe8("nullname", NULL, "r", 1);
    reopen_close_probe8("nullmode", "refopen8.tmp", NULL, 1);
    reopen_close_probe8("emptyname", "", "r", 1);
    reopen_close_probe8("badmode", "refopen8.tmp", "q", 0);
    reopen_close_probe8("missing", "refopen-no-such-7f31.tmp", "r", 0);
    reopen_write_read8();
    errno = 0; r = p_wfreopen_s(NULL, L"refopenw.tmp", L"r", NULL); e = errno;
    ok(r == EINVAL, "reopenw-nullout ret=%d\n", r); ok(e == EINVAL, "reopenw-nullout errno=%d\n", e);
    reopen_invalidw("nullname", NULL, L"r");
    reopen_invalidw("nullmode", L"refopenw.tmp", NULL);
    reopen_invalidw("emptyname", L"", L"r");
    errno = 0; f = (FILE *)(ULONG_PTR)0x13579; r = p_wfreopen_s(&f, L"refopenw.tmp", L"r", NULL); e = errno;
    ok(r == EINVAL, "reopenw-nullstream ret=%d\n", r); ok(e == EINVAL, "reopenw-nullstream errno=%d\n", e); ok(f == NULL, "reopenw-nullstream output=%p\n", f);
    reopen_errorw("badmode", L"refopenw.tmp", L"q", EINVAL);
    reopen_errorw("missing", L"refopen-no-such-7f31.tmp", L"r", ENOENT);
    reopen_close_probew("nullmode", L"refopenw.tmp", NULL, 1);
    reopen_close_probew("emptyname", L"", L"r", 1);
    reopen_write_readw();
    ok(use_writable_root(), "tmpfile writable root unavailable\n");
    errno = 0; r = p_putenv_s("TMP", "C:\\libernt-no-such-tmp-7f31"); e = errno;
    ok(r == 0, "tmpfile putenv ret=%d\n", r); ok(e == 0, "tmpfile putenv errno=%d\n", e);
    errno = 0; f = NULL; r = p_tmpfile_s(&f); e = errno;
    ok(r == 0, "tmpfile ret=%d\n", r); ok(e == 0, "tmpfile errno=%d\n", e); ok(f != NULL, "tmpfile output=%p\n", f);
    if (f)
    {
        ok(fputc('z', f) == 'z', "tmpfile putc\n");
        rewind(f);
        ok(fgetc(f) == 'z', "tmpfile readback\n");
        closefile(f);
    }
    else
    {
        ok(1, "tmpfile putc skipped after failure\n");
        ok(1, "tmpfile readback skipped after failure\n");
    }
    errno = 0; r = p_tmpfile_s(NULL); e = errno;
    ok(r == EINVAL, "tmpfile-null ret=%d\n", r); ok(e == EINVAL, "tmpfile-null errno=%d\n", e);
}
