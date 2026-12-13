/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Tests for secure error-message functions
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <string.h>
#include <wchar.h>

typedef int (CDECL *SYSERR8)(char *, size_t, int);
typedef int (CDECL *USERERR8)(char *, size_t, const char *);
typedef int (CDECL *SYSERRW)(wchar_t *, size_t, int);
static SYSERR8 pstrerror_s;
static USERERR8 p_strerror_s;
static SYSERRW p_wcserror_s;

#define ERRBUF_SIZE 96

static const char *const expected_syserr[] =
{
    "No error",
    "Operation not permitted",
    "No such file or directory",
    "No such process",
    "Interrupted function call",
    "Input/output error",
    "No such device or address",
    "Arg list too long",
    "Exec format error",
    "Bad file descriptor",
    "No child processes",
    "Resource temporarily unavailable",
    "Not enough space",
    "Permission denied",
    "Bad address",
    "Unknown error",
    "Resource device",
    "File exists",
    "Improper link",
    "No such device",
    "Not a directory",
    "Is a directory",
    "Invalid argument",
    "Too many open files in system",
    "Too many open files",
    "Inappropriate I/O control operation",
    "Unknown error",
    "File too large",
    "No space left on device",
    "Invalid seek",
    "Read-only file system",
    "Too many links",
    "Broken pipe",
    "Domain error",
    "Result too large",
    "Unknown error",
    "Resource deadlock avoided",
    "Unknown error",
    "Filename too long",
    "No locks available",
    "Function not implemented",
    "Directory not empty",
    "Illegal byte sequence",
    "Unknown error"
};

static void bytes(char *d) { memset(d, 0x66, ERRBUF_SIZE); }
static void words(wchar_t *d) { memset(d, 0x66, ERRBUF_SIZE * sizeof(*d)); }
static int tail8(const char *d, size_t start)
{
    size_t i;
    for (i = start; i < start + 4; i++)
        if ((unsigned char)d[i] != 0x66) return 0;
    return 1;
}
static int tailw(const wchar_t *d, size_t start)
{
    size_t i;
    for (i = start; i < start + 4; i++)
        if ((unsigned int)d[i] != 0x6666) return 0;
    return 1;
}
static void check8(const char *tag, size_t size, int num, int expectret, int experrno, const char *expect)
{
    char d[ERRBUF_SIZE]; int r, e; size_t n;
    bytes(d); errno = 7; r = pstrerror_s(d, size, num); e = errno;
    ok(r == expectret, "sys8-%s ret=%d expected=%d\n", tag, r, expectret);
    ok(e == experrno, "sys8-%s errno=%d expected=%d\n", tag, e, experrno);
    if (!memchr(d, 0, ERRBUF_SIZE))
        ok(0, "sys8-%s unterminated bytes %02x %02x %02x %02x %02x %02x %02x %02x\n", tag,
           (unsigned char)d[0], (unsigned char)d[1], (unsigned char)d[2], (unsigned char)d[3],
           (unsigned char)d[4], (unsigned char)d[5], (unsigned char)d[6], (unsigned char)d[7]);
    else
        ok(!strcmp(d, expect), "sys8-%s got=%s expected=%s\n", tag, d, expect);
    n = strlen(expect);
    ok(tail8(d, n + 1), "sys8-%s tail not preserved\n", tag);
}
static void checkuser(const char *tag, size_t size, int start_errno, const char *msg, int expectret, int experrno, const char *expect)
{
    char d[ERRBUF_SIZE]; int r, e; size_t n;
    bytes(d); errno = start_errno; r = p_strerror_s(d, size, msg); e = errno;
    ok(r == expectret, "user8-%s ret=%d expected=%d\n", tag, r, expectret);
    ok(e == experrno, "user8-%s errno=%d expected=%d\n", tag, e, experrno);
    if (!memchr(d, 0, ERRBUF_SIZE))
        ok(0, "user8-%s unterminated bytes %02x %02x %02x %02x %02x %02x %02x %02x\n", tag,
           (unsigned char)d[0], (unsigned char)d[1], (unsigned char)d[2], (unsigned char)d[3],
           (unsigned char)d[4], (unsigned char)d[5], (unsigned char)d[6], (unsigned char)d[7]);
    else
        ok(!strcmp(d, expect), "user8-%s got=%s expected=%s\n", tag, d, expect);
    n = strlen(expect);
    ok(tail8(d, n + 1), "user8-%s tail not preserved\n", tag);
}
static void checkw(const char *tag, size_t size, int num, int expectret, int experrno, const wchar_t *expect)
{
    wchar_t d[ERRBUF_SIZE]; int r, e; size_t n;
    words(d); errno = 7; r = p_wcserror_s(d, size, num); e = errno;
    ok(r == expectret, "sysw-%s ret=%d expected=%d\n", tag, r, expectret);
    ok(e == experrno, "sysw-%s errno=%d expected=%d\n", tag, e, experrno);
    {
        size_t i;
        for (i = 0; i < ERRBUF_SIZE; i++) if (!d[i]) break;
        if (i == ERRBUF_SIZE)
            ok(0, "sysw-%s unterminated words %04x %04x %04x %04x %04x %04x %04x %04x\n", tag,
               (unsigned int)d[0], (unsigned int)d[1], (unsigned int)d[2], (unsigned int)d[3],
               (unsigned int)d[4], (unsigned int)d[5], (unsigned int)d[6], (unsigned int)d[7]);
        else
            ok(!wcscmp(d, expect), "sysw-%s wide value differs\n", tag);
    }
    n = wcslen(expect);
    ok(tailw(d, n + 1), "sysw-%s tail not preserved\n", tag);
}
static int load(void)
{
    HMODULE m = LoadLibraryA(TEST_DLL_NAME);
    ok(m != NULL, "load failed\n");
    if (!m) return 0;
#define G(n,p) p=(void*)GetProcAddress(m,n);ok(p!=NULL,n " missing\n")
    G("strerror_s",pstrerror_s);G("_strerror_s",p_strerror_s);G("_wcserror_s",p_wcserror_s);
#undef G
    return 1;
}

START_TEST(secure_error)
{
    char d[ERRBUF_SIZE]; wchar_t w[ERRBUF_SIZE]; int r, e;
    if (!load()) { skip("secure error dll missing\n"); return; }

    if (pstrerror_s)
    {
        check8("einval", 48, EINVAL, 0, 7, "Invalid argument");
        check8("einval-exact", 17, EINVAL, 0, 7, "Invalid argument");
        check8("einval-short1", 16, EINVAL, 0, 7, "Invalid argumen");
        check8("einval-5", 5, EINVAL, 0, 7, "Inva");
        check8("einval-1", 1, EINVAL, 0, 7, "");
        check8("enoent", 30, ENOENT, 0, 7, "No such file or directory");
        check8("erange", 30, ERANGE, 0, 7, "Result too large");
        check8("zero", 30, 0, 0, 7, "No error");
        check8("negative", 30, -1, 0, 7, "Unknown error");
        check8("large", 30, 9999, 0, 7, "Unknown error");
    {
        int i;
        for (i = 0; i <= 43; i++)
        {
            char tag[12];
            sprintf(tag, "table-%d", i);
            check8(tag, 80, i, 0, 7, expected_syserr[i]);
        }
    }

        bytes(d); errno = 7; r = pstrerror_s(NULL, 30, EINVAL); e = errno;
        ok(r == EINVAL, "sys8-null ret=%d\n", r); ok(e == EINVAL, "sys8-null errno=%d\n", e);
        bytes(d); errno = 7; r = pstrerror_s(d, 0, EINVAL); e = errno;
        ok(r == EINVAL, "sys8-zero ret=%d\n", r); ok(e == EINVAL, "sys8-zero errno=%d\n", e);
        ok(tail8(d, 0), "sys8-zero output changed\n");
    }
    else skip("strerror_s missing\n");

    if (p_strerror_s)
    {
        checkuser("null", 48, EINVAL, NULL, 0, EINVAL, "Invalid argument");
        checkuser("empty", 48, EINVAL, "", 0, EINVAL, "Invalid argument");
        checkuser("prefix", 48, EINVAL, "prefix", 0, EINVAL, "prefix: Invalid argument");
        checkuser("prefix-exact", 25, EINVAL, "prefix", 0, EINVAL, "prefix: Invalid argument");
        checkuser("prefix-short1", 24, EINVAL, "prefix", 0, EINVAL, "prefix: Invalid argumen");
        checkuser("prefix-5", 5, EINVAL, "prefix", 0, ERANGE, ": Re");
        checkuser("enoent", 48, ENOENT, "open", 0, ENOENT, "open: No such file or directory");
        checkuser("long-prefix", 48, EINVAL, "abcdefghijklmnop", 0, EINVAL, "abcdefghijklmnop: Invalid argument");
        errno = 7; bytes(d); r = p_strerror_s(NULL, 48, "prefix"); e = errno;
        ok(r == EINVAL, "user8-null ret=%d\n", r); ok(e == EINVAL, "user8-null errno=%d\n", e);
        errno = 7; bytes(d); r = p_strerror_s(d, 0, "prefix"); e = errno;
        ok(r == EINVAL, "user8-zero ret=%d\n", r); ok(e == EINVAL, "user8-zero errno=%d\n", e);
        ok(tail8(d, 0), "user8-zero output changed\n");
    }
    else skip("_strerror_s missing\n");

    if (p_wcserror_s)
    {
        checkw("einval", 48, EINVAL, 0, 7, L"Invalid argument");
        checkw("einval-exact", 17, EINVAL, 0, 7, L"Invalid argument");
        checkw("einval-short1", 16, EINVAL, 0, 7, L"Invalid argumen");
        checkw("einval-5", 5, EINVAL, 0, 7, L"Inva");
        checkw("einval-1", 1, EINVAL, 0, 7, L"");
        checkw("enoent", 30, ENOENT, 0, 7, L"No such file or directory");
        checkw("erange", 30, ERANGE, 0, 7, L"Result too large");
        checkw("zero", 30, 0, 0, 7, L"No error");
        checkw("negative", 30, -1, 0, 7, L"Unknown error");
        checkw("large", 30, 9999, 0, 7, L"Unknown error");
        errno = 7; r = p_wcserror_s(NULL, 30, EINVAL); e = errno;
        ok(r == EINVAL, "sysw-null ret=%d\n", r); ok(e == EINVAL, "sysw-null errno=%d\n", e);
        errno = 7; words(w); r = p_wcserror_s(w, 0, EINVAL); e = errno;
        ok(r == EINVAL, "sysw-zero ret=%d\n", r); ok(e == EINVAL, "sysw-zero errno=%d\n", e);
        ok(tailw(w, 0), "sysw-zero output changed\n");
    }
    else skip("_wcserror_s missing\n");
}
