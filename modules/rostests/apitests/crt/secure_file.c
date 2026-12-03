/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Tests for secure file open and temporary file functions
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */

#include <apitest.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <wchar.h>

typedef int (CDECL *FOPEN8)(FILE **, const char *, const char *);
typedef int (CDECL *FOPENW)(FILE **, const wchar_t *, const wchar_t *);
typedef int (CDECL *TMPNAM8)(char *, size_t);
typedef int (CDECL *TMPNAMW)(wchar_t *, size_t);
typedef int (CDECL *TMPFILES)(FILE **);
typedef int (CDECL *PUTENV8)(const char *, const char *);
static FOPEN8 p_fopen_s; static FOPENW p_wfopen_s;
static TMPNAM8 p_tmpnam_s; static TMPNAMW p_wtmpnam_s; static TMPFILES p_tmpfile_s;
static PUTENV8 p_putenv_s;

static int load(void)
{
    HMODULE m = LoadLibraryA(TEST_DLL_NAME);
    ok(m != NULL, "load failed\n");
    if (!m) return 0;
#define G(n,p) p=(void*)GetProcAddress(m,n);ok(p!=NULL,n " missing\n")
    G("fopen_s",p_fopen_s);G("_wfopen_s",p_wfopen_s);G("tmpnam_s",p_tmpnam_s);G("_wtmpnam_s",p_wtmpnam_s);G("tmpfile_s",p_tmpfile_s);G("_putenv_s",p_putenv_s);
#undef G
    return p_fopen_s && p_wfopen_s && p_tmpnam_s && p_wtmpnam_s && p_tmpfile_s && p_putenv_s;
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
