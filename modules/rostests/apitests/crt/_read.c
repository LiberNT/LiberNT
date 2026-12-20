/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Tests for _read in UTF-16 text modes
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <fcntl.h>

typedef int (CDECL *PFN_open)(const char *, int, ...);
typedef int (CDECL *PFN_read)(int, void *, unsigned int);
typedef int (CDECL *PFN_close)(int);
typedef int (CDECL *PFN_unlink)(const char *);

static PFN_open popen;
static PFN_read pread;
static PFN_close pclose;
static PFN_unlink punlink;

static void probe_one(const char *label, int mode, const unsigned char *data, DWORD data_len,
                      unsigned int count, int expected_ret, const unsigned char *expected)
{
    char path[MAX_PATH];
    HANDLE file;
    DWORD written;
    int fd, ret, i;
    unsigned char buf[16];

    GetTempPathA(sizeof(path), path);
    strcat(path, "readsmall.tmp");
    file = CreateFileA(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    ok(file != INVALID_HANDLE_VALUE, "%s: CreateFileA failed\n", label);
    if (file == INVALID_HANDLE_VALUE)
        return;
    WriteFile(file, data, data_len, &written, NULL);
    CloseHandle(file);

    fd = popen(path, _O_RDONLY | mode);
    ok(fd >= 0, "%s: _open failed fd=%d\n", label, fd);
    if (fd < 0)
        return;
    memset(buf, 0xcc, sizeof(buf));
    *_errno() = 0;
    ret = pread(fd, buf, count);
    ok(ret == expected_ret, "%s: got ret %d, expected %d\n", label, ret, expected_ret);
    if (ret == expected_ret && ret > 0)
    {
        for (i = 0; i < ret; i++)
            ok(buf[i] == expected[i], "%s: byte %d is 0x%02x, expected 0x%02x\n",
               label, i, buf[i], expected[i]);
    }
    pclose(fd);
    punlink(path);
}

START_TEST(_read)
{
    static const unsigned char a_[2] = { 0x41,0x00 };
    static const unsigned char acr[4] = { 0x41,0x00, 0x0d,0x00 };
    static const unsigned char acrlf[6] = { 0x41,0x00, 0x0d,0x00, 0x0a,0x00 };
    static const unsigned char acrlfb_raw[8] = { 0x41,0x00, 0x0d,0x00, 0x0a,0x00, 0x42,0x00 };
    static const unsigned char cr[2] = { 0x0d,0x00 };
    static const unsigned char crlf[4] = { 0x0d,0x00, 0x0a,0x00 };
    static const unsigned char acrlfb[] = { 0x41,0x00, 0x0d,0x00, 0x0a,0x00, 0x42,0x00 };
    static const unsigned char crlfa[] = { 0x0d,0x00, 0x0a,0x00, 0x41,0x00 };
    static const unsigned char acrb[] = { 0x41,0x00, 0x0d,0x00, 0x42,0x00 };
    HMODULE dll = LoadLibraryA(TEST_DLL_NAME);

    ok(dll != NULL, "LoadLibraryA(%s) failed\n", TEST_DLL_NAME);
    if (!dll)
        return;
    popen = (PFN_open)GetProcAddress(dll, "_open");
    pread = (PFN_read)GetProcAddress(dll, "_read");
    pclose = (PFN_close)GetProcAddress(dll, "_close");
    punlink = (PFN_unlink)GetProcAddress(dll, "_unlink");
    ok(popen && pread && pclose && punlink, "missing export open=%p read=%p close=%p unlink=%p\n", popen, pread, pclose, punlink);
    if (!popen || !pread || !pclose || !punlink)
        return;

    probe_one("w-acrlfb-2", _O_WTEXT, acrlfb, sizeof(acrlfb), 2, 2, a_);
    probe_one("w-acrlfb-4", _O_WTEXT, acrlfb, sizeof(acrlfb), 4, 4, acr);
    probe_one("w-acrlfb-6", _O_WTEXT, acrlfb, sizeof(acrlfb), 6, 6, acrlf);
    probe_one("w-acrlfb-8", _O_WTEXT, acrlfb, sizeof(acrlfb), 8, 8, acrlfb_raw);
    probe_one("w-crlfa-2", _O_WTEXT, crlfa, sizeof(crlfa), 2, 2, cr);
    probe_one("w-crlfa-4", _O_WTEXT, crlfa, sizeof(crlfa), 4, 4, crlf);
    probe_one("w-acrb-2", _O_WTEXT, acrb, sizeof(acrb), 2, 2, a_);
    probe_one("w-acrb-4", _O_WTEXT, acrb, sizeof(acrb), 4, 4, acr);
    probe_one("u-acrlfb-2", _O_U16TEXT, acrlfb, sizeof(acrlfb), 2, 2, a_);
    probe_one("u-acrlfb-4", _O_U16TEXT, acrlfb, sizeof(acrlfb), 4, 2, a_);
}
