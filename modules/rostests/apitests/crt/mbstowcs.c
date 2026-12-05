/*
 * PROJECT:         ReactOS api tests
 * LICENSE:         GPL - See COPYING in the top level directory
 * PURPOSE:         Test for mbstowcs
 */

#include <apitest.h>

#define WIN32_NO_STATUS
#include <stdio.h>
#include <stdlib.h>
#include <specstrings.h>

#define StrROS "ReactOS"
#define LStrROS L"ReactOS"

typedef size_t (__cdecl *PFN_mbstowcs)(wchar_t *wcstr, const char *mbstr, size_t count);
static PFN_mbstowcs p_mbstowcs;

static BOOL Init(void)
{
    HMODULE hdll = LoadLibraryA(TEST_DLL_NAME);
    p_mbstowcs = (PFN_mbstowcs)GetProcAddress(hdll, "mbstowcs");
    ok(p_mbstowcs != NULL, "Failed to load mbstowcs from %s\n", TEST_DLL_NAME);
    return p_mbstowcs != NULL;
}

START_TEST(mbstowcs)
{
    size_t len;
    wchar_t out[ARRAYSIZE(LStrROS)];

    if (!Init())
    {
        skip("Skipping tests, because mbstowcs is not available\n");
        return;
    }

    len = p_mbstowcs(NULL, StrROS, 0);
    ok_eq_size(len, 7);
    len = p_mbstowcs(NULL, StrROS, ARRAYSIZE(out));
    ok_eq_size(len, 7);
    len = p_mbstowcs(out, StrROS, ARRAYSIZE(out));
    ok_eq_size(len, 7);
    ok_wstr(out, LStrROS);

    memset(out, 0xff, sizeof(out));
    len = p_mbstowcs(out, StrROS, ARRAYSIZE(out));
    ok_eq_size(len, 7);
    ok_wstr(out, LStrROS);

    memset(out, 0xff, sizeof(out));
    len = p_mbstowcs(out, StrROS, 7);
    ok_eq_size(len, 7);
    ok(out[7] == (wchar_t)0xffff, "out[7] is 0x%x\n", out[7]);

    memset(out, 0xff, sizeof(out));
    len = p_mbstowcs(out, "", 1);
    ok_eq_size(len, 0);
    ok_eq_int(out[0], 0);
    ok(out[1] == (wchar_t)0xffff, "out[1] is 0x%x\n", out[1]);
}
