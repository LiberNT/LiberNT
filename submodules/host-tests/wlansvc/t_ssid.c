/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     WLAN profile SSID names become the UTF-8 octets of the SSID
 * COPYRIGHT:   Copyright 2026 LiberNT
 */
#include <stdio.h>
#include <string.h>

#define FALSE 0
#define TRUE 1
#define CP_UTF8 65001
#define WC_ERR_INVALID_CHARS 0x00000080
#define DOT11_SSID_MAX_LENGTH 32

typedef int BOOL;
typedef char CHAR;
typedef unsigned char UCHAR;
typedef unsigned int ULONG;
typedef unsigned short WCHAR;
typedef const WCHAR *LPCWSTR;
typedef const char *LPCCH;
typedef char *LPSTR;
typedef int *LPBOOL;
typedef unsigned int UINT;
typedef unsigned int DWORD;
typedef struct
{
    ULONG uSSIDLength;
    UCHAR ucSSID[DOT11_SSID_MAX_LENGTH];
} DOT11_SSID, *PDOT11_SSID;

static int Failures;
static int Checks;
#define CHECK(c) do { Checks++; if (!(c)) { Failures++; printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)
#define ASSERT(c) CHECK(c)

static size_t wcslen(LPCWSTR s)
{
    size_t n = 0;

    while (s[n])
        n++;
    return n;
}

/* UTF-16 to UTF-8 as documented for WideCharToMultiByte: 0 when the output does not fit or, with
 * WC_ERR_INVALID_CHARS, when the input holds an unpaired surrogate. */
static int WideCharToMultiByte(UINT CodePage, DWORD Flags, LPCWSTR Src, int SrcLength, LPSTR Dst, int DstLength,
                               LPCCH DefaultChar, LPBOOL UsedDefault)
{
    int i, n = 0;

    CHECK(CodePage == CP_UTF8);
    CHECK(Flags == WC_ERR_INVALID_CHARS);
    CHECK(SrcLength >= 0);
    for (i = 0; i < SrcLength; i++)
    {
        unsigned int c = Src[i];
        unsigned char b[4];
        int k, len;

        if (c >= 0xD800 && c <= 0xDBFF && i + 1 < SrcLength && Src[i + 1] >= 0xDC00 && Src[i + 1] <= 0xDFFF)
            c = 0x10000 + ((c - 0xD800) << 10) + (Src[++i] - 0xDC00);
        else if (c >= 0xD800 && c <= 0xDFFF)
            return 0;
        if (c < 0x80)
            b[0] = c, len = 1;
        else if (c < 0x800)
            b[0] = 0xC0 | (c >> 6), b[1] = 0x80 | (c & 0x3F), len = 2;
        else if (c < 0x10000)
            b[0] = 0xE0 | (c >> 12), b[1] = 0x80 | ((c >> 6) & 0x3F), b[2] = 0x80 | (c & 0x3F), len = 3;
        else
            b[0] = 0xF0 | (c >> 18), b[1] = 0x80 | ((c >> 12) & 0x3F), b[2] = 0x80 | ((c >> 6) & 0x3F),
            b[3] = 0x80 | (c & 0x3F), len = 4;
        if (n + len > DstLength)
            return 0;
        for (k = 0; k < len; k++)
            Dst[n++] = (char)b[k];
    }
    return n;
}

#include "wlansvc_ssid_code.h"

static void Expect(const WCHAR *Name, BOOL Result, const char *Octets, size_t Length)
{
    DOT11_SSID Ssid;

    memset(&Ssid, 0, sizeof(Ssid));
    CHECK(SsidFromText(Name, &Ssid) == Result);
    CHECK(Ssid.uSSIDLength == Length);
    CHECK(memcmp(Ssid.ucSSID, Octets, Length) == 0);
}

int main(void)
{
    static const WCHAR Ascii[] = { 'H', 'o', 'm', 'e', 0 };
    static const WCHAR Apostrophe[] = { 'O', 0x2019, 's', ' ', 'i', 'P', 'h', 'o', 'n', 'e', 0 };
    static const WCHAR Accent[] = { 'C', 'a', 'f', 0x00E9, 0 };
    static const WCHAR Emoji[] = { 'A', 0xD83D, 0xDE00, 0 };
    static const WCHAR LoneSurrogate[] = { 'A', 0xD83D, 'B', 0 };
    static const WCHAR Empty[] = { 0 };
    WCHAR Long[34];
    WCHAR Wide[12];
    char Octets[33];
    int i;

    Expect(Ascii, TRUE, "Home", 4);
    Expect(Apostrophe, TRUE, "O\xE2\x80\x99s iPhone", 12);
    Expect(Accent, TRUE, "Caf\xC3\xA9", 5);
    Expect(Emoji, TRUE, "A\xF0\x9F\x98\x80", 5);
    Expect(LoneSurrogate, FALSE, "", 0);
    Expect(Empty, FALSE, "", 0);

    for (i = 0; i < 32; i++)
    {
        Long[i] = 'a' + i % 26;
        Octets[i] = (char)Long[i];
    }
    Long[32] = 0;
    Expect(Long, TRUE, Octets, 32);
    Long[32] = 'x';
    Long[33] = 0;
    Expect(Long, FALSE, "", 0);

    /* Ten curly apostrophes are 30 octets, eleven are 33: longer than an SSID. */
    for (i = 0; i < 10; i++)
    {
        Wide[i] = 0x2019;
        memcpy(Octets + 3 * i, "\xE2\x80\x99", 3);
    }
    Wide[10] = 0;
    Expect(Wide, TRUE, Octets, 30);
    Wide[10] = 0x2019;
    Wide[11] = 0;
    Expect(Wide, FALSE, "", 0);

    printf("wlansvc.ssid: %d checks, %d failures\n", Checks, Failures);
    return Failures != 0;
}
