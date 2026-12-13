/*
 * PROJECT:         ReactOS api tests
 * LICENSE:         GPL - See COPYING in the top level directory
 * PURPOSE:         Test for wcstombs
 */

#include <apitest.h>

#define WIN32_NO_STATUS
#include <stdio.h>
#include <stdlib.h>
#include <specstrings.h>

#define LStrROS L"ReactOS"
#define StrROS "ReactOS"

typedef size_t (__cdecl *PFN_wcstombs)(char *mbstr, const wchar_t *wcstr, size_t count);
static PFN_wcstombs p_wcstombs;

static BOOL Init(void)
{
    HMODULE hdll = LoadLibraryA(TEST_DLL_NAME);
    p_wcstombs = (PFN_wcstombs)GetProcAddress(hdll, "wcstombs");
    ok(p_wcstombs != NULL, "Failed to load wcstombs from %s\n", TEST_DLL_NAME);
    return p_wcstombs != NULL;
}

START_TEST(wcstombs)
{
    size_t len;
    char out[10];

    if (!Init())
    {
        skip("Skipping tests, because wcstombs is not available\n");
        return;
    }

    len = p_wcstombs(NULL, LStrROS, 0);
    ok_eq_size(len, 7);
    len = p_wcstombs(NULL, LStrROS, ARRAYSIZE(out));
    ok_eq_size(len, 7);

#ifdef TEST_NTDLL
    memset(out, 0xff, sizeof(out));
    len = p_wcstombs(out, LStrROS, 0);
    ok_eq_size(len, (size_t)-1);
    ok((unsigned char)out[0] == 0xff, "out[0] is 0x%x\n", (unsigned char)out[0]);
#endif

    memset(out, 0xff, sizeof(out));
    len = p_wcstombs(out, LStrROS, 1);
#ifdef TEST_NTDLL
    ok_eq_size(len, 0);
#else
    ok_eq_size(len, 1);
#endif
    ok_eq_int(out[0], 'R');
    ok((unsigned char)out[1] == 0xff, "out[1] is 0x%x\n", (unsigned char)out[1]);

    memset(out, 0xff, sizeof(out));
    len = p_wcstombs(out, LStrROS, 2);
#ifdef TEST_NTDLL
    ok_eq_size(len, 1);
#else
    ok_eq_size(len, 2);
#endif
    ok(memcmp(out, "Re", 2) == 0, "out is not Re\n");
    ok((unsigned char)out[2] == 0xff, "out[2] is 0x%x\n", (unsigned char)out[2]);

    memset(out, 0xff, sizeof(out));
    len = p_wcstombs(out, LStrROS, 8);
    ok_eq_size(len, 7);
    ok_str(out, StrROS);
    ok((unsigned char)out[8] == 0xff, "out[8] is 0x%x\n", (unsigned char)out[8]);

    memset(out, 0xff, sizeof(out));
    len = p_wcstombs(out, LStrROS, 7);
#ifdef TEST_NTDLL
    ok_eq_size(len, 6);
#else
    ok_eq_size(len, 7);
#endif
    ok(memcmp(out, "ReactOS", 7) == 0, "out is not ReactOS\n");
    ok((unsigned char)out[7] == 0xff, "out[7] is 0x%x\n", (unsigned char)out[7]);

    memset(out, 0xff, sizeof(out));
    len = p_wcstombs(out, LStrROS, 6);
#ifdef TEST_NTDLL
    ok_eq_size(len, 5);
#else
    ok_eq_size(len, 6);
#endif
    ok(memcmp(out, "ReactO", 6) == 0, "out is not ReactO\n");
    ok((unsigned char)out[6] == 0xff, "out[6] is 0x%x\n", (unsigned char)out[6]);

    memset(out, 0xff, sizeof(out));
    len = p_wcstombs(out, LStrROS, 5);
#ifdef TEST_NTDLL
    ok_eq_size(len, 4);
#else
    ok_eq_size(len, 5);
#endif
    ok(memcmp(out, "React", 5) == 0, "out is not React\n");
    ok((unsigned char)out[5] == 0xff, "out[5] is 0x%x\n", (unsigned char)out[5]);

    memset(out, 0xff, sizeof(out));
    len = p_wcstombs(out, LStrROS, 9);
    ok_eq_size(len, 7);
    ok_str(out, StrROS);
    ok((unsigned char)out[8] == 0xff, "out[8] is 0x%x\n", (unsigned char)out[8]);

    memset(out, 0xff, sizeof(out));
    len = p_wcstombs(out, L"", 1);
    ok_eq_size(len, 0);
    ok_eq_int(out[0], 0);
    ok((unsigned char)out[1] == 0xff, "out[1] is 0x%x\n", (unsigned char)out[1]);
}
