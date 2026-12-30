/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Single-source-of-truth region and locale display names in kernelbase/nls
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <wchar.h>

extern int _vsnwprintf(wchar_t *Buffer, size_t Count, const wchar_t *Format, va_list ap);
int vswprintf(wchar_t *Buffer, size_t Count, const wchar_t *Format, va_list ap)
{
    return _vsnwprintf(Buffer, Count, Format, ap);
}

#include "dll/win32/kernelbase/nls/nls_display.c"
#include <hostcheck.h>

static LANGID g_MockUiLang = 0x0409;

NTSTATUS NTAPI
RtlGetThreadPreferredUILanguages(
    ULONG Flags,
    PULONG Count,
    PWSTR Buffer,
    PULONG Size)
{
    static const WCHAR HexDigits[] = L"0123456789ABCDEF";
    WCHAR Hex[5];
    ULONG Needed = 6;

    (void)Flags;
    if (!Size)
        return STATUS_INVALID_PARAMETER;

    Hex[0] = HexDigits[(g_MockUiLang >> 12) & 0xF];
    Hex[1] = HexDigits[(g_MockUiLang >> 8) & 0xF];
    Hex[2] = HexDigits[(g_MockUiLang >> 4) & 0xF];
    Hex[3] = HexDigits[g_MockUiLang & 0xF];
    Hex[4] = UNICODE_NULL;

    if (!Buffer || *Size < Needed)
    {
        *Size = Needed;
        return STATUS_BUFFER_TOO_SMALL;
    }

    memcpy(Buffer, Hex, 5 * sizeof(WCHAR));
    Buffer[5] = UNICODE_NULL;
    if (Count)
        *Count = 1;
    *Size = Needed;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI
NtQueryDefaultUILanguage(
    LANGID *LangId)
{
    if (!LangId)
        return STATUS_INVALID_PARAMETER;
    *LangId = g_MockUiLang;
    return STATUS_SUCCESS;
}

static UINT
AppendNlsString(WCHAR *Pool, UINT Pos, const WCHAR *Text)
{
    UINT Len = (UINT)wcslen(Text);

    Pool[Pos] = (WCHAR)Len;
    memcpy(Pool + Pos + 1, Text, (Len + 1) * sizeof(WCHAR));
    return Pos + Len + 2;
}

static void
CheckGeo(GEOID GeoId, GEOCLASS GeoClass, PCWSTR Iso2, USHORT UnCode,
         LANGID LangId, PCWSTR Fallback, PCWSTR Expected)
{
    WCHAR Buf[128] = { 0 };
    BOOL Ok;

    Ok = NlsFormatGeoFriendlyName(GeoId, GeoClass, Iso2, UnCode, LangId, Fallback, Buf, ARRAY_SIZE(Buf));
    HOST_CHECK(Ok == TRUE);
    HOST_CHECK(wcscmp(Buf, Expected) == 0);
}

static void
CheckLocale(const NLS_LOCALE_DATA *Loc, const WCHAR *Pool, WORD Type, PCWSTR Expected)
{
    WCHAR Buf[128] = { 0 };
    BOOL Ok;

    Ok = NlsFormatLocalizedLocaleInfo(Loc, Pool, Type, Buf, ARRAY_SIZE(Buf));
    HOST_CHECK(Ok == TRUE);
    HOST_CHECK(wcscmp(Buf, Expected) == 0);
}

int
main(void)
{
    static const WCHAR ZhCn[] = { 0x4E2D, 0x56FD, 0 };
    static const WCHAR ZhHk[] = { 0x4E2D, 0x56FD, 0x9999, 0x6E2F, 0x7279, 0x522B, 0x884C, 0x653F, 0x533A, 0 };
    static const WCHAR ZhMo[] = { 0x4E2D, 0x56FD, 0x6FB3, 0x95E8, 0x7279, 0x522B, 0x884C, 0x653F, 0x533A, 0 };
    static const WCHAR ZhTw[] = { 0x4E2D, 0x56FD, 0x53F0, 0x6E7E, 0 };
    static const WCHAR ZhUs[] = { 0x7F8E, 0x56FD, 0 };
    static const WCHAR ZhCnDisp[] = { 0x7B80, 0x4F53, 0x4E2D, 0x6587, L'(', 0x4E2D, 0x56FD, 0x5927, 0x9646, L')', 0 };
    static const WCHAR ZhTwDisp[] = { 0x7E41, 0x4F53, 0x4E2D, 0x6587, L'(', 0x4E2D, 0x56FD, 0x53F0, 0x6E7E, L')', 0 };

    static const WCHAR TwCn[] = { 0x4E2D, 0x570B, 0 };
    static const WCHAR TwHk[] = { 0x9999, 0x6E2F, 0x7279, 0x5225, 0x884C, 0x653F, 0x5340, 0 };
    static const WCHAR TwMo[] = { 0x6FB3, 0x9580, 0x7279, 0x5225, 0x884C, 0x653F, 0x5340, 0 };
    static const WCHAR TwTw[] = { 0x53F0, 0x7063, 0 };
    static const WCHAR TwZhTwDisp[] = { 0x4E2D, 0x6587, L' ', L'(', 0x7E41, 0x9AD4, L',', L' ', 0x53F0, 0x7063, L')', 0 };
    static const WCHAR TwZhHkDisp[] = { 0x4E2D, 0x6587, L' ', L'(', 0x7E41, 0x9AD4, L',', L' ', 0x9999, 0x6E2F, 0x7279, 0x5225, 0x884C, 0x653F, 0x5340, L')', 0 };

    static const WCHAR JaHk[] = { 0x9999, 0x6E2F, 0x7279, 0x5225, 0x884C, 0x653F, 0x533A, 0 };
    static const WCHAR JaMo[] = { 0x30DE, 0x30AB, 0x30AA, 0 };
    static const WCHAR JaTw[] = { 0x53F0, 0x6E7E, 0 };
    static const WCHAR KoTw[] = { 0xB300, 0xB9CC, 0 };

    WCHAR Pool[2048] = { 0 };
    UINT Pos = 1;
    NLS_LOCALE_DATA LocZhCn = { 0 }, LocZhTw = { 0 }, LocZhHk = { 0 }, LocZhMo = { 0 };
    WCHAR SmallBuf[4] = { 0 };
    BOOL Ok;

    /* Populate minimal NLS string pool matching locale.nls layout */
    LocZhCn.ilanguage = 0x0804;
    LocZhCn.sname = Pos; Pos = AppendNlsString(Pool, Pos, L"zh-CN");
    LocZhCn.siso3166ctryname = Pos; Pos = AppendNlsString(Pool, Pos, L"CN");
    LocZhCn.senglanguage = Pos; Pos = AppendNlsString(Pool, Pos, L"Chinese (Simplified)");
    LocZhCn.sparent = Pos; Pos = AppendNlsString(Pool, Pos, L"zh-Hans");
    LocZhCn.sengdisplayname = Pos; Pos = AppendNlsString(Pool, Pos, L"Chinese (Simplified, China)");

    LocZhTw.ilanguage = 0x0404;
    LocZhTw.sname = Pos; Pos = AppendNlsString(Pool, Pos, L"zh-TW");
    LocZhTw.siso3166ctryname = Pos; Pos = AppendNlsString(Pool, Pos, L"TW");
    LocZhTw.senglanguage = Pos; Pos = AppendNlsString(Pool, Pos, L"Chinese (Traditional)");
    LocZhTw.sparent = Pos; Pos = AppendNlsString(Pool, Pos, L"zh-Hant");
    LocZhTw.sengdisplayname = Pos; Pos = AppendNlsString(Pool, Pos, L"Chinese (Traditional, Taiwan)");

    LocZhHk.ilanguage = 0x0C04;
    LocZhHk.sname = Pos; Pos = AppendNlsString(Pool, Pos, L"zh-HK");
    LocZhHk.siso3166ctryname = Pos; Pos = AppendNlsString(Pool, Pos, L"HK");
    LocZhHk.senglanguage = LocZhTw.senglanguage;
    LocZhHk.sparent = LocZhTw.sparent;
    LocZhHk.sengdisplayname = Pos; Pos = AppendNlsString(Pool, Pos, L"Chinese (Traditional, Hong Kong SAR China)");

    LocZhMo.ilanguage = 0x1404;
    LocZhMo.sname = Pos; Pos = AppendNlsString(Pool, Pos, L"zh-MO");
    LocZhMo.siso3166ctryname = Pos; Pos = AppendNlsString(Pool, Pos, L"MO");
    LocZhMo.senglanguage = LocZhTw.senglanguage;
    LocZhMo.sparent = LocZhTw.sparent;
    LocZhMo.sengdisplayname = Pos; Pos = AppendNlsString(Pool, Pos, L"Chinese (Traditional, Macao SAR China)");

    /* 1. English UI: Windows 11 exact parity (Hong Kong SAR, Macao SAR, Taiwan) */
    g_MockUiLang = 0x0409;
    CheckGeo(45, GEOCLASS_NATION, L"CN", 156, 0, L"China", L"China");
    CheckGeo(104, GEOCLASS_NATION, L"HK", 344, 0, L"Hong Kong SAR China", L"Hong Kong SAR");
    CheckGeo(151, GEOCLASS_NATION, L"MO", 446, 0, L"Macao SAR China", L"Macao SAR");
    CheckGeo(237, GEOCLASS_NATION, L"TW", 158, 0, L"Taiwan", L"Taiwan");
    CheckGeo(244, GEOCLASS_NATION, L"US", 840, 0, L"United States", L"United States");

    CheckLocale(&LocZhCn, Pool, LOCALE_SLOCALIZEDDISPLAYNAME, L"Chinese (Simplified, Mainland China)");
    CheckLocale(&LocZhHk, Pool, LOCALE_SLOCALIZEDDISPLAYNAME, L"Chinese (Traditional, Hong Kong SAR)");
    CheckLocale(&LocZhMo, Pool, LOCALE_SLOCALIZEDDISPLAYNAME, L"Chinese (Traditional, Macao SAR)");
    Ok = NlsFormatLocalizedLocaleInfo(&LocZhTw, Pool, LOCALE_SLOCALIZEDDISPLAYNAME, SmallBuf, ARRAY_SIZE(SmallBuf));
    HOST_CHECK(Ok == FALSE); /* falls through to locale.nls "Chinese (Traditional, Taiwan)" */
    CheckLocale(&LocZhHk, Pool, LOCALE_SLOCALIZEDCOUNTRYNAME, L"Hong Kong SAR");
    CheckLocale(&LocZhMo, Pool, LOCALE_SLOCALIZEDCOUNTRYNAME, L"Macao SAR");
    CheckLocale(&LocZhTw, Pool, LOCALE_SLOCALIZEDCOUNTRYNAME, L"Taiwan");

    /* 2. Simplified Chinese UI: Windows 11 China prefix for HK/MO/TW */
    g_MockUiLang = 0x0804;
    CheckGeo(45, GEOCLASS_NATION, L"CN", 156, 0, L"China", ZhCn);
    CheckGeo(104, GEOCLASS_NATION, L"HK", 344, 0, L"Hong Kong SAR China", ZhHk);
    CheckGeo(151, GEOCLASS_NATION, L"MO", 446, 0, L"Macao SAR China", ZhMo);
    CheckGeo(237, GEOCLASS_NATION, L"TW", 158, 0, L"Taiwan", ZhTw);
    CheckGeo(244, GEOCLASS_NATION, L"US", 840, 0, L"United States", ZhUs);
    /* Explicit LangId overrides thread UI language */
    CheckGeo(104, GEOCLASS_NATION, L"HK", 344, 0x0409, L"Hong Kong SAR China", L"Hong Kong SAR");
    CheckGeo(237, GEOCLASS_NATION, L"TW", 158, 0x0409, L"Taiwan", L"Taiwan");

    CheckLocale(&LocZhCn, Pool, LOCALE_SLOCALIZEDDISPLAYNAME, ZhCnDisp);
    CheckLocale(&LocZhTw, Pool, LOCALE_SLOCALIZEDDISPLAYNAME, ZhTwDisp);
    CheckLocale(&LocZhCn, Pool, LOCALE_SLOCALIZEDCOUNTRYNAME, ZhCn);
    CheckLocale(&LocZhHk, Pool, LOCALE_SLOCALIZEDCOUNTRYNAME, ZhHk);
    CheckLocale(&LocZhMo, Pool, LOCALE_SLOCALIZEDCOUNTRYNAME, ZhMo);
    CheckLocale(&LocZhTw, Pool, LOCALE_SLOCALIZEDCOUNTRYNAME, ZhTw);

    /* 3. Traditional Chinese UI (zh-TW and zh-HK): Windows 11 exact parity */
    g_MockUiLang = 0x0404;
    CheckGeo(45, GEOCLASS_NATION, L"CN", 156, 0, L"China", TwCn);
    CheckGeo(104, GEOCLASS_NATION, L"HK", 344, 0, L"Hong Kong SAR China", TwHk);
    CheckGeo(151, GEOCLASS_NATION, L"MO", 446, 0, L"Macao SAR China", TwMo);
    CheckGeo(237, GEOCLASS_NATION, L"TW", 158, 0, L"Taiwan", TwTw);
    CheckLocale(&LocZhTw, Pool, LOCALE_SLOCALIZEDDISPLAYNAME, TwZhTwDisp);
    CheckLocale(&LocZhHk, Pool, LOCALE_SLOCALIZEDDISPLAYNAME, TwZhHkDisp);
    CheckLocale(&LocZhTw, Pool, LOCALE_SLOCALIZEDCOUNTRYNAME, TwTw);
    CheckLocale(&LocZhHk, Pool, LOCALE_SLOCALIZEDCOUNTRYNAME, TwHk);
    CheckLocale(&LocZhMo, Pool, LOCALE_SLOCALIZEDCOUNTRYNAME, TwMo);

    g_MockUiLang = 0x0C04;
    CheckGeo(104, GEOCLASS_NATION, L"HK", 344, 0, L"Hong Kong SAR China", TwHk);
    CheckGeo(237, GEOCLASS_NATION, L"TW", 158, 0, L"Taiwan", TwTw);

    /* 4. Japanese and Korean UI: Windows 11 exact parity */
    g_MockUiLang = 0x0411;
    CheckGeo(104, GEOCLASS_NATION, L"HK", 344, 0, L"Hong Kong SAR China", JaHk);
    CheckGeo(151, GEOCLASS_NATION, L"MO", 446, 0, L"Macao SAR China", JaMo);
    CheckGeo(237, GEOCLASS_NATION, L"TW", 158, 0, L"Taiwan", JaTw);
    CheckLocale(&LocZhHk, Pool, LOCALE_SLOCALIZEDCOUNTRYNAME, JaHk);
    CheckLocale(&LocZhMo, Pool, LOCALE_SLOCALIZEDCOUNTRYNAME, JaMo);
    CheckLocale(&LocZhTw, Pool, LOCALE_SLOCALIZEDCOUNTRYNAME, JaTw);

    g_MockUiLang = 0x0412;
    CheckGeo(237, GEOCLASS_NATION, L"TW", 158, 0, L"Taiwan", KoTw);
    CheckLocale(&LocZhTw, Pool, LOCALE_SLOCALIZEDCOUNTRYNAME, KoTw);

    /* 5. Buffer overflow and unknown fallback edge cases */
    g_MockUiLang = 0x0409;
    Ok = NlsFormatGeoFriendlyName(104, GEOCLASS_NATION, L"HK", 344, 0, L"Hong Kong SAR China", SmallBuf, ARRAY_SIZE(SmallBuf));
    HOST_CHECK(Ok == FALSE);
    Ok = NlsFormatGeoFriendlyName(127, GEOCLASS_NATION, L"XX", 0, 0, NULL, SmallBuf, ARRAY_SIZE(SmallBuf));
    HOST_CHECK(Ok == FALSE);

    return HOST_CHECK_DONE();
}
