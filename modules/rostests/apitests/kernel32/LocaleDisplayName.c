#include "precomp.h"

typedef LANGID (WINAPI *PFN_SETTHREADUILANGUAGE)(LANGID);
typedef INT (WINAPI *PFN_GETLOCALEINFOEX)(LPCWSTR, LCTYPE, LPWSTR, INT);

static VOID
ExpectLocaleString(PCSTR Tag, LCID Lcid, LCTYPE Type, PCWSTR Expected)
{
    WCHAR Buffer[256];
    INT Size, Ret;

    Size = GetLocaleInfoW(Lcid, Type, NULL, 0);
    ok(Size == (INT)wcslen(Expected) + 1, "%s: size %d, expected %u\n",
       Tag, Size, (UINT)wcslen(Expected) + 1);

    ZeroMemory(Buffer, sizeof(Buffer));
    Ret = GetLocaleInfoW(Lcid, Type, Buffer, ARRAYSIZE(Buffer));
    ok(Ret == Size, "%s: ret %d, expected %d\n", Tag, Ret, Size);
    ok(wcscmp(Buffer, Expected) == 0, "%s: got %S, expected %S\n", Tag, Buffer, Expected);
}

START_TEST(LocaleDisplayName)
{
    static const WCHAR ZhEnUs[] = { 0x82f1, 0x8bed, L'(', 0x7f8e, 0x56fd, L')', 0 };
    static const WCHAR ZhEn[] = { 0x82f1, 0x8bed, 0 };
    static const WCHAR ZhUs[] = { 0x7f8e, 0x56fd, 0 };
    static const WCHAR ZhZhCn[] = { 0x7b80, 0x4f53, 0x4e2d, 0x6587, L'(', 0x4e2d, 0x56fd, 0x5927, 0x9646, L')', 0 };
    static const WCHAR ZhZhHans[] = { 0x4e2d, 0x6587, L'(', 0x7b80, 0x4f53, L')', 0 };
    static const WCHAR ZhCn[] = { 0x4e2d, 0x56fd, 0 };
    static const WCHAR ZhZhTw[] = { 0x7e41, 0x4f53, 0x4e2d, 0x6587, L'(', 0x4e2d, 0x56fd, 0x53f0, 0x6e7e, L')', 0 };
    static const WCHAR ZhJaJp[] = { 0x65e5, 0x8bed, L'(', 0x65e5, 0x672c, L')', 0 };
    static const WCHAR ZhDeCh[] = { 0x5fb7, 0x8bed, L'(', 0x745e, 0x58eb, L')', 0 };
    static const WCHAR ZhInv[] = {
        0x56fa, 0x5b9a, 0x8bed, 0x8a00, L'(', 0x56fa, 0x5b9a, 0x56fd, 0x5bb6, L'/', 0x5730, 0x533a, L')', 0
    };
    static const WCHAR ZhSrLatnRs[] = {
        0x585e, 0x5c14, 0x7ef4, 0x4e9a, 0x8bed, L'(',
        0x62c9, 0x4e01, 0x8bed, 0xff0c,
        0x585e, 0x5c14, 0x7ef4, 0x4e9a, L')', 0
    };
    static const struct
    {
        PCWSTR Name;
        LCTYPE Type;
        PCWSTR Expected;
    } Japanese[] =
    {
        { L"en-US", LOCALE_SLOCALIZEDDISPLAYNAME, L"\u82f1\u8a9e (\u7c73\u56fd)" },
        { L"en-GB", LOCALE_SLOCALIZEDCOUNTRYNAME, L"\u82f1\u56fd" },
        { L"zh-HK", LOCALE_SLOCALIZEDDISPLAYNAME, L"\u7e41\u4f53\u4e2d\u56fd\u8a9e (\u9999\u6e2f\u7279\u5225\u884c\u653f\u533a)" },
        { L"zh-MO", LOCALE_SLOCALIZEDDISPLAYNAME, L"\u7e41\u4f53\u4e2d\u56fd\u8a9e (\u30de\u30ab\u30aa\u7279\u5225\u884c\u653f\u533a)" },
        { L"zh-MO", LOCALE_SLOCALIZEDCOUNTRYNAME, L"\u30de\u30ab\u30aa" },
        { L"fa", LOCALE_SLOCALIZEDDISPLAYNAME, L"\u30da\u30eb\u30b7\u30e3\u8a9e" },
        { L"fa-IR", LOCALE_SLOCALIZEDLANGUAGENAME, L"\u30da\u30eb\u30b7\u30e3\u8a9e" },
        { L"fa-IR", LOCALE_SLOCALIZEDDISPLAYNAME, L"\u30da\u30eb\u30b7\u30a2\u8a9e (\u30a4\u30e9\u30f3)" },
        { L"sr-Latn-RS", LOCALE_SLOCALIZEDDISPLAYNAME, L"\u30bb\u30eb\u30d3\u30a2\u8a9e (\u30e9\u30c6\u30f3\u3001\u30bb\u30eb\u30d3\u30a2)" },
        { L"sr-Cyrl-RS", LOCALE_SLOCALIZEDLANGUAGENAME, L"\u30bb\u30eb\u30d3\u30a2\u8a9e (\u30ad\u30ea\u30eb)" },
        { L"ff-Adlm", LOCALE_SLOCALIZEDDISPLAYNAME, L"\u30d5\u30e9\u8a9e (\u30a2\u30c9\u30e9\u30e0)" },
        { L"", LOCALE_SLOCALIZEDDISPLAYNAME, L"\u30ed\u30b1\u30fc\u30eb\u306b\u4f9d\u5b58\u3057\u306a\u3044\u8a00\u8a9e (\u30ed\u30b1\u30fc\u30eb\u306b\u4f9d\u5b58\u3057\u306a\u3044\u56fd)" },
    };
    UINT i;
    static const WCHAR JaJaJp[] = { 0x65e5, 0x672c, 0x8a9e, L' ', L'(', 0x65e5, 0x672c, L')', 0 };
    static const WCHAR TwEnUs[] = { 0x82f1, 0x6587, L' ', L'(', 0x7f8e, 0x570b, L')', 0 };
    static const WCHAR TwZhTw[] = { 0x4e2d, 0x6587, L' ', L'(', 0x7e41, 0x9ad4, L',', L' ', 0x53f0, 0x7063, L')', 0 };
    HMODULE hKernel32 = GetModuleHandleW(L"kernel32.dll");
    PFN_SETTHREADUILANGUAGE pSetThreadUILanguage;
    PFN_GETLOCALEINFOEX pGetLocaleInfoEx;
    WCHAR Buffer[256];
    DWORD Number = 0;
    INT Ret;

    pSetThreadUILanguage = (PFN_SETTHREADUILANGUAGE)GetProcAddress(hKernel32, "SetThreadUILanguage");
    pGetLocaleInfoEx = (PFN_GETLOCALEINFOEX)GetProcAddress(hKernel32, "GetLocaleInfoEx");
    if (!pSetThreadUILanguage || !pGetLocaleInfoEx)
    {
        skip("SetThreadUILanguage or GetLocaleInfoEx unavailable\n");
        return;
    }

    ok(pSetThreadUILanguage(0x0409) == 0x0409, "SetThreadUILanguage(0409) failed\n");
    ExpectLocaleString("en UI -> en-US disp", 0x0409, LOCALE_SLOCALIZEDDISPLAYNAME, L"English (United States)");
    ExpectLocaleString("en UI -> en-US lang", 0x0409, LOCALE_SLOCALIZEDLANGUAGENAME, L"English");
    ExpectLocaleString("en UI -> en-US ctry", 0x0409, LOCALE_SLOCALIZEDCOUNTRYNAME, L"United States");
    ExpectLocaleString("en UI -> zh-CN disp", 0x0804, LOCALE_SLOCALIZEDDISPLAYNAME, L"Chinese (Simplified, Mainland China)");
    ExpectLocaleString("en UI -> invariant", LOCALE_INVARIANT, LOCALE_SLOCALIZEDDISPLAYNAME, L"Invariant Language (Invariant Country)");

    SetLastError(0xdeadbeef);
    Ret = GetLocaleInfoW(0x0409, LOCALE_SLOCALIZEDDISPLAYNAME | LOCALE_RETURN_NUMBER,
                         (LPWSTR)&Number, sizeof(Number) / sizeof(WCHAR));
    ok(Ret == 0, "LOCALE_RETURN_NUMBER should fail, got %d\n", Ret);
    ok(GetLastError() == ERROR_INVALID_FLAGS, "expected ERROR_INVALID_FLAGS, got %lu\n", GetLastError());

    ok(pSetThreadUILanguage(0x0804) == 0x0804, "SetThreadUILanguage(0804) failed\n");
    ExpectLocaleString("zh-CN UI -> en-US disp", 0x0409, LOCALE_SLOCALIZEDDISPLAYNAME, ZhEnUs);
    ExpectLocaleString("zh-CN UI -> en-US lang", 0x0409, LOCALE_SLOCALIZEDLANGUAGENAME, ZhEn);
    ExpectLocaleString("zh-CN UI -> en-US ctry", 0x0409, LOCALE_SLOCALIZEDCOUNTRYNAME, ZhUs);
    ExpectLocaleString("zh-CN UI -> zh-CN disp", 0x0804, LOCALE_SLOCALIZEDDISPLAYNAME, ZhZhCn);
    ExpectLocaleString("zh-CN UI -> zh-CN lang", 0x0804, LOCALE_SLOCALIZEDLANGUAGENAME, ZhZhHans);
    ExpectLocaleString("zh-CN UI -> zh-CN ctry", 0x0804, LOCALE_SLOCALIZEDCOUNTRYNAME, ZhCn);
    ExpectLocaleString("zh-CN UI -> zh-TW disp", 0x0404, LOCALE_SLOCALIZEDDISPLAYNAME, ZhZhTw);
    ExpectLocaleString("zh-CN UI -> ja-JP disp", 0x0411, LOCALE_SLOCALIZEDDISPLAYNAME, ZhJaJp);
    ExpectLocaleString("zh-CN UI -> de-CH disp", 0x0807, LOCALE_SLOCALIZEDDISPLAYNAME, ZhDeCh);
    ExpectLocaleString("zh-CN UI -> invariant", LOCALE_INVARIANT, LOCALE_SLOCALIZEDDISPLAYNAME, ZhInv);

    SetLastError(0xdeadbeef);
    Ret = GetLocaleInfoW(0x0409, LOCALE_SLOCALIZEDDISPLAYNAME, Buffer, 2);
    ok(Ret == 0, "short buffer should fail, got %d\n", Ret);
    ok(GetLastError() == ERROR_INSUFFICIENT_BUFFER, "expected ERROR_INSUFFICIENT_BUFFER, got %lu\n", GetLastError());

    ZeroMemory(Buffer, sizeof(Buffer));
    Ret = pGetLocaleInfoEx(L"sr-Latn-RS", LOCALE_SLOCALIZEDDISPLAYNAME, Buffer, ARRAYSIZE(Buffer));
    ok(Ret == (INT)wcslen(ZhSrLatnRs) + 1, "sr-Latn-RS ret %d\n", Ret);
    ok(wcscmp(Buffer, ZhSrLatnRs) == 0, "sr-Latn-RS got %S\n", Buffer);

    ok(pSetThreadUILanguage(0x0411) == 0x0411, "SetThreadUILanguage(0411) failed\n");
    ExpectLocaleString("ja-JP UI -> en-US disp", 0x0409, LOCALE_SLOCALIZEDDISPLAYNAME,
                       L"\u82f1\u8a9e (\u7c73\u56fd)");
    for (i = 0; i < ARRAYSIZE(Japanese); ++i)
    {
        ZeroMemory(Buffer, sizeof(Buffer));
        Ret = pGetLocaleInfoEx(Japanese[i].Name, Japanese[i].Type, Buffer, ARRAYSIZE(Buffer));
        ok(Ret == (INT)wcslen(Japanese[i].Expected) + 1 && !wcscmp(Buffer, Japanese[i].Expected),
           "ja-JP UI -> %S type %lu got %S (%d), expected %S\n",
           Japanese[i].Name, Japanese[i].Type, Buffer, Ret, Japanese[i].Expected);
    }
    ExpectLocaleString("ja-JP UI -> ja-JP disp", 0x0411, LOCALE_SLOCALIZEDDISPLAYNAME, JaJaJp);

    ok(pSetThreadUILanguage(0x0404) == 0x0404, "SetThreadUILanguage(0404) failed\n");
    ExpectLocaleString("zh-TW UI -> en-US disp", 0x0409, LOCALE_SLOCALIZEDDISPLAYNAME, TwEnUs);
    ExpectLocaleString("zh-TW UI -> zh-TW disp", 0x0404, LOCALE_SLOCALIZEDDISPLAYNAME, TwZhTw);

    {
        HKEY hUsKey;

        if (RegOpenKeyExW(HKEY_LOCAL_MACHINE,
                          L"SYSTEM\\CurrentControlSet\\Control\\Keyboard Layouts\\00000409",
                          0, KEY_QUERY_VALUE, &hUsKey) == ERROR_SUCCESS)
        {
            WCHAR EnLayout[128] = { 0 }, ZhLayout[128] = { 0 };
            DWORD cbLoaded = 0;
            LSTATUS stEn, stZh;

            pSetThreadUILanguage(0x0409);
            stEn = RegLoadMUIStringW(hUsKey, L"Layout Display Name", EnLayout, sizeof(EnLayout), &cbLoaded, 0, NULL);
            pSetThreadUILanguage(0x0804);
            stZh = RegLoadMUIStringW(hUsKey, L"Layout Display Name", ZhLayout, sizeof(ZhLayout), &cbLoaded, 0, NULL);
            if (stEn == ERROR_SUCCESS && stZh == ERROR_SUCCESS)
            {
                ok(wcscmp(EnLayout, L"US") == 0, "expected US under 0409, got %S\n", EnLayout);
                ok(wcscmp(ZhLayout, EnLayout) != 0,
                   "RegLoadMUIStringW cache must distinguish thread UI language (got %S)\n", ZhLayout);
            }
            RegCloseKey(hUsKey);
        }
    }

    RtlSetThreadPreferredUILanguages(0, NULL, NULL);
}
