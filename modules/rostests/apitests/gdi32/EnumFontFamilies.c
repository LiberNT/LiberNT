/*
 * PROJECT:         ReactOS API tests
 * LICENSE:         LGPLv2.1+ - See COPYING.LIB in the top level directory
 * PURPOSE:         Test for EnumFontFamilies[Ex]
 * PROGRAMMERS:     Thomas Faber <thomas.faber@reactos.org>
 */

#include "precomp.h"

static BYTE ContextContinue;
static BYTE ContextStop;

static int EnumProcCalls;

typedef int WRAP_ENUM_FONT_FAMILIES(_In_ HDC, _In_ PCWSTR, _In_ PVOID, _In_ LPARAM);
typedef WRAP_ENUM_FONT_FAMILIES *PWRAP_ENUM_FONT_FAMILIES;

static
int
WrapEnumFontFamiliesA(
    _In_ HDC hdc,
    _In_ PCWSTR Family,
    _In_ PVOID EnumProc,
    _In_ LPARAM lParam)
{
    char FamilyA[100];
    WideCharToMultiByte(CP_ACP, 0, Family, -1, FamilyA, sizeof(FamilyA), NULL, NULL);
    return EnumFontFamiliesA(hdc, FamilyA, EnumProc, lParam);
}

static
int
WrapEnumFontFamiliesW(
    _In_ HDC hdc,
    _In_ PCWSTR Family,
    _In_ PVOID EnumProc,
    _In_ LPARAM lParam)
{
    return EnumFontFamiliesW(hdc, Family, EnumProc, lParam);
}

static
int
WrapEnumFontFamiliesExA(
    _In_ HDC hdc,
    _In_ PCWSTR Family,
    _In_ PVOID EnumProc,
    _In_ LPARAM lParam)
{
    LOGFONTA lf;

    ZeroMemory(&lf, sizeof(lf));
    lf.lfCharSet = DEFAULT_CHARSET;
    lf.lfPitchAndFamily = 0;
    WideCharToMultiByte(CP_ACP, 0, Family, -1, lf.lfFaceName, sizeof(lf.lfFaceName), NULL, NULL);
    return EnumFontFamiliesExA(hdc, &lf, EnumProc, lParam, 0);
}

static
int
WrapEnumFontFamiliesExW(
    _In_ HDC hdc,
    _In_ PCWSTR Family,
    _In_ PVOID EnumProc,
    _In_ LPARAM lParam)
{
    LOGFONTW lf;

    ZeroMemory(&lf, sizeof(lf));
    lf.lfCharSet = DEFAULT_CHARSET;
    lf.lfPitchAndFamily = 0;
    StringCbCopyW(lf.lfFaceName, sizeof(lf.lfFaceName), Family);
    return EnumFontFamiliesExW(hdc, &lf, EnumProc, lParam, 0);
}

static
int
CALLBACK
EnumProcA(
    _In_ const LOGFONTA *elf,
    _In_ const TEXTMETRICA *ntm,
    _In_ DWORD FontType,
    _In_ LPARAM lParam)
{
    EnumProcCalls++;

    ok(lParam == (LPARAM)&ContextContinue ||
       lParam == (LPARAM)&ContextStop,
       "Context is %p, expected %p or %p\n",
       (PVOID)lParam, &ContextContinue, &ContextStop);

    return lParam == (LPARAM)&ContextContinue ? 7 : 0;
}

static
int
CALLBACK
EnumProcW(
    _In_ const LOGFONTW *elf,
    _In_ const TEXTMETRICW *ntm,
    _In_ DWORD FontType,
    _In_ LPARAM lParam)
{
    EnumProcCalls++;

    ok(lParam == (LPARAM)&ContextContinue ||
       lParam == (LPARAM)&ContextStop,
       "Context is %p, expected %p or %p\n",
       (PVOID)lParam, &ContextContinue, &ContextStop);

    return lParam == (LPARAM)&ContextContinue ? 7 : 0;
}

static
void
TestEnumFontFamilies(
    _In_ HDC hdc,
    _In_ PCWSTR FontName,
    _In_ BOOLEAN ExpectToFind)
{
    const struct
    {
        PWRAP_ENUM_FONT_FAMILIES Wrapper;
        PCSTR Name;
        BOOLEAN Wide;
    } *fun, functions[] =
    {
        { WrapEnumFontFamiliesA,    "EnumFontFamiliesA",    FALSE },
        { WrapEnumFontFamiliesW,    "EnumFontFamiliesW",    TRUE },
        { WrapEnumFontFamiliesExA,  "EnumFontFamiliesExA",  FALSE },
        { WrapEnumFontFamiliesExW,  "EnumFontFamiliesExW",  TRUE },
    };
    const struct
    {
        PVOID Context;
        PCSTR Description;
    } *ctx, contexts[] =
    {
        { &ContextContinue, "Continue" },
        { &ContextStop,     "Stop" },
    };
    int ret;
    DWORD error;
    unsigned iFunction;
    unsigned iContext;

    for (iContext = 0; iContext < _countof(contexts); iContext++)
    {
        ctx = &contexts[iContext];
        for (iFunction = 0; iFunction < _countof(functions); iFunction++)
        {
            fun = &functions[iFunction];
            EnumProcCalls = 0;
            SetLastError(0xdeadbeef);
            ret = fun->Wrapper(hdc,
                               FontName,
                               fun->Wide ? (PVOID)EnumProcW : (PVOID)EnumProcA,
                               (LPARAM)ctx->Context);
            error = GetLastError();
            ok(error == 0xdeadbeef, "[%s, %s, '%ls'] error is %lu\n", fun->Name, ctx->Description, FontName, error);
            if (ExpectToFind)
            {
                if (ctx->Context == &ContextContinue)
                {
                    ok(ret == 7, "[%s, %s, '%ls'] ret is %d, expected 7\n", fun->Name, ctx->Description, FontName, ret);
                    ok(EnumProcCalls >= 1, "[%s, %s, '%ls'] EnumProcCalls is %d\n", fun->Name, ctx->Description, FontName, EnumProcCalls);
                }
                else
                {
                    ok(ret == 0, "[%s, %s, '%ls'] ret is %d, expected 0\n", fun->Name, ctx->Description, FontName, ret);
                    ok(EnumProcCalls == 1, "[%s, %s, '%ls'] EnumProcCalls is %d\n", fun->Name, ctx->Description, FontName, EnumProcCalls);
                }
            }
            else
            {
                ok(ret == 1, "[%s, %s, '%ls'] ret is %d, expected 1\n", fun->Name, ctx->Description, FontName, ret);
                ok(EnumProcCalls == 0, "[%s, %s, '%ls'] EnumProcCalls is %d\n", fun->Name, ctx->Description, FontName, EnumProcCalls);
            }
        }
    }
}

static int CALLBACK
EnumCascadiaStyles(
    _In_ const LOGFONTW *Font,
    _In_ const TEXTMETRICW *Metrics,
    _In_ DWORD FontType,
    _In_ LPARAM Context)
{
    unsigned Style;

    if (FontType & TRUETYPE_FONTTYPE)
    {
        Style = (Font->lfWeight >= FW_BOLD) + 2 * (Font->lfItalic != 0);
        *(unsigned *)Context |= 1u << Style;
    }
    return 1;
}

static void
TestCascadiaFamily(
    _In_ HDC hdc,
    _In_ PCWSTR FontName)
{
    unsigned Styles = 0;
    HFONT Font;
    HGDIOBJ Previous;
    WCHAR Face[LF_FACESIZE] = { 0 };
    SIZE Wide = { 0 }, Narrow = { 0 };

    WrapEnumFontFamiliesExW(hdc, FontName, EnumCascadiaStyles, (LPARAM)&Styles);
    ok(Styles == 0xf, "%ls returned style mask %#x, expected regular, bold, italic and bold italic\n",
       FontName, Styles);
    Font = CreateFontW(-24, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                       OUT_TT_ONLY_PRECIS, CLIP_DEFAULT_PRECIS, DEFAULT_QUALITY,
                       FIXED_PITCH | FF_MODERN, FontName);
    ok(Font != NULL, "Could not create %ls\n", FontName);
    if (!Font)
        return;

    Previous = SelectObject(hdc, Font);
    ok(Previous != NULL && Previous != HGDI_ERROR, "Could not select %ls\n", FontName);
    if (Previous && Previous != HGDI_ERROR)
    {
        ok(GetTextFaceW(hdc, _countof(Face), Face) > 0 && !lstrcmpiW(Face, FontName),
           "Requested %ls, realized %ls\n", FontName, Face);
        ok(GetTextExtentPoint32W(hdc, L"W", 1, &Wide) &&
           GetTextExtentPoint32W(hdc, L"i", 1, &Narrow) &&
           Wide.cx > 0 && Wide.cx == Narrow.cx, "%ls has character widths %ld and %ld\n",
           FontName, Wide.cx, Narrow.cx);
        SelectObject(hdc, Previous);
    }
    DeleteObject(Font);
}

typedef struct
{
    UINT Count;
    BYTE CharSets[64];
    WCHAR Scripts[64][LF_FACESIZE];
    DWORD Csb0;
    DWORD FontType;
} CHARSET_ENUM;

static
int
CALLBACK
EnumCharSets(
    _In_ const LOGFONTW *LogFont,
    _In_ const TEXTMETRICW *Metric,
    _In_ DWORD FontType,
    _In_ LPARAM lParam)
{
    CHARSET_ENUM *Enum = (CHARSET_ENUM *)lParam;
    const ENUMLOGFONTEXW *Elf = (const ENUMLOGFONTEXW *)LogFont;
    const NEWTEXTMETRICEXW *Ntm = (const NEWTEXTMETRICEXW *)Metric;

    if (LogFont->lfWeight != FW_NORMAL || LogFont->lfItalic)
        return 1;
    if (Enum->Count < _countof(Enum->CharSets))
    {
        Enum->CharSets[Enum->Count] = LogFont->lfCharSet;
        lstrcpynW(Enum->Scripts[Enum->Count], Elf->elfScript, LF_FACESIZE);
    }
    if (FontType & TRUETYPE_FONTTYPE)
        Enum->Csb0 = Ntm->ntmFontSig.fsCsb[0];
    Enum->FontType = FontType;
    Enum->Count++;
    return 1;
}

static
UINT
CountCsbCharSets(
    _In_ DWORD Csb0)
{
    UINT Bit, Count = 0;
    DWORD Csb[2] = { 0, 0 };
    CHARSETINFO Info;

    for (Bit = 0; Bit < 32; Bit++)
    {
        Csb[0] = 1u << Bit;
        if ((Csb0 & Csb[0]) && TranslateCharsetInfo(Csb, &Info, TCI_SRCFONTSIG))
            Count++;
    }
    return Count;
}

static void
TestCharSets(
    _In_ HDC hdc,
    _In_ PCWSTR FontName)
{
    CHARSET_ENUM Enum = { 0 }, One;
    LOGFONTW lf = { 0 };
    CHARSETINFO AcpInfo;
    UINT i, j;
    BOOL HasAcp = FALSE;

    lf.lfCharSet = DEFAULT_CHARSET;
    lstrcpynW(lf.lfFaceName, FontName, LF_FACESIZE);
    EnumFontFamiliesExW(hdc, &lf, EnumCharSets, (LPARAM)&Enum, 0);
    if (!Enum.Count)
    {
        skip("%ls is not installed\n", FontName);
        return;
    }
    for (i = 0; i < Enum.Count && i < _countof(Enum.CharSets); i++)
        trace("%ls: %u charset %u script %u chars\n", FontName, i, Enum.CharSets[i], lstrlenW(Enum.Scripts[i]));
    if (Enum.FontType & TRUETYPE_FONTTYPE)
        ok(Enum.Count == CountCsbCharSets(Enum.Csb0), "%ls: %u charsets enumerated, %u in fsCsb %#lx\n",
           FontName, Enum.Count, CountCsbCharSets(Enum.Csb0), Enum.Csb0);
    for (i = 0; i < Enum.Count && i < _countof(Enum.CharSets); i++)
    {
        ok(Enum.Scripts[i][0] != 0, "%ls: charset %u has no script name\n", FontName, Enum.CharSets[i]);
        for (j = 0; j < i && (Enum.FontType & TRUETYPE_FONTTYPE); j++)
        {
            ok(Enum.CharSets[i] != Enum.CharSets[j], "%ls: charset %u enumerated twice\n", FontName, Enum.CharSets[i]);
            ok(lstrcmpW(Enum.Scripts[i], Enum.Scripts[j]) != 0, "%ls: charsets %u and %u share a script name\n",
               FontName, Enum.CharSets[j], Enum.CharSets[i]);
        }
        if (TranslateCharsetInfo(ULongToPtr(GetACP()), &AcpInfo, TCI_SRCCODEPAGE) &&
            Enum.CharSets[i] == AcpInfo.ciCharset)
            HasAcp = TRUE;
    }
    if (HasAcp)
        ok(Enum.CharSets[0] == AcpInfo.ciCharset, "%ls: first charset %u, expected the ACP charset %u\n",
           FontName, Enum.CharSets[0], AcpInfo.ciCharset);

    for (i = 0; (Enum.FontType & TRUETYPE_FONTTYPE) && i < Enum.Count && i < _countof(Enum.CharSets); i++)
    {
        ZeroMemory(&One, sizeof(One));
        lf.lfCharSet = Enum.CharSets[i];
        EnumFontFamiliesExW(hdc, &lf, EnumCharSets, (LPARAM)&One, 0);
        ok(One.Count == 1 && One.CharSets[0] == Enum.CharSets[i] && !lstrcmpW(One.Scripts[0], Enum.Scripts[i]),
           "%ls: charset %u enumerated %u times, first %u\n", FontName, Enum.CharSets[i], One.Count, One.CharSets[0]);
    }
}

START_TEST(EnumFontFamilies)
{
    HDC hdc;

    hdc = CreateCompatibleDC(NULL);
    if (!hdc)
    {
        skip("No DC\n");
        return;
    }

    if (GetEnvironmentVariableW(L"LIBERNT_TEST_CASCADIA", NULL, 0))
    {
        TestCascadiaFamily(hdc, L"Cascadia Code");
        TestCascadiaFamily(hdc, L"Cascadia Mono");
        DeleteDC(hdc);
        return;
    }

    TestEnumFontFamilies(hdc, L"ThisFontDoesNotExist", FALSE);
    /* Basic fonts that should be installed */
    TestEnumFontFamilies(hdc, L"MS Sans Serif", TRUE);
    TestEnumFontFamilies(hdc, L"Tahoma", TRUE);
    TestEnumFontFamilies(hdc, L"System", TRUE);
    /* Show case insensitivity */
    TestEnumFontFamilies(hdc, L"tahOmA", TRUE);
    /* Special fonts that we have a hack for in win32k ;) */
    TestEnumFontFamilies(hdc, L"Marlett", TRUE);
    TestEnumFontFamilies(hdc, L"Symbol", TRUE);
    TestEnumFontFamilies(hdc, L"VGA", FALSE);

    TestCharSets(hdc, L"Arial");
    TestCharSets(hdc, L"Tahoma");
    TestCharSets(hdc, L"MS Sans Serif");
    TestCharSets(hdc, L"Noto Sans JP");
    TestCharSets(hdc, L"MS UI Gothic");

    DeleteDC(hdc);
}

