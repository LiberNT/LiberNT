/*
 * PROJECT:     ReactOS API tests
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     Tests for _mbccpy, _mbccpy_l, _mbccpy_s and _mbccpy_s_l
 */

#include <apitest.h>
#include <errno.h>
#include <locale.h>
#include <mbctype.h>
#include <mbstring.h>
#define WIN32_NO_STATUS
#include <pseh/pseh2.h>
#include <ndk/mmfuncs.h>

typedef void (__cdecl *PFN_mbccpy_l)(unsigned char *, const unsigned char *, _locale_t);
typedef int (__cdecl *PFN_mbccpy_s_l)(unsigned char *, size_t, int *, const unsigned char *, _locale_t);
static PFN_mbccpy_l p_mbccpy_l;
static PFN_mbccpy_s_l p_mbccpy_s_l;
static int TestCase;

static void
CheckSecure(BOOL NullDest, size_t MaxSize, const unsigned char *Source, _locale_t Locale,
            int ExpectedRet, int ExpectedErrno, int ExpectedCopied,
            const unsigned char ExpectedDest[4])
{
    unsigned char Dest[4] = { 0x11, 0x22, 0x33, 0x44 };
    int Copied = -7;
    int Result = -999;
    int CaseNo = ++TestCase;

    errno = 0;
    StartSeh()
        Result = p_mbccpy_s_l(NullDest ? NULL : Dest, MaxSize, &Copied, Source, Locale);
    EndSeh(STATUS_SUCCESS);
    trace("secure case %d result %d errno %d copied %d dest %02x %02x %02x %02x\n",
          CaseNo, Result, errno, Copied, Dest[0], Dest[1], Dest[2], Dest[3]);
    ok(Result == ExpectedRet, "secure case %d result %d, expected %d\n", CaseNo, Result, ExpectedRet);
    ok(errno == ExpectedErrno, "secure case %d errno %d, expected %d\n", CaseNo, errno, ExpectedErrno);
    ok(Copied == ExpectedCopied, "secure case %d copied %d, expected %d\n", CaseNo, Copied, ExpectedCopied);
    if (!NullDest)
        ok(!memcmp(Dest, ExpectedDest, 4), "secure case %d dest %02x %02x %02x %02x, expected %02x %02x %02x %02x\n",
           CaseNo, Dest[0], Dest[1], Dest[2], Dest[3],
           ExpectedDest[0], ExpectedDest[1], ExpectedDest[2], ExpectedDest[3]);
}


static void
CheckSecureNoCopied(size_t MaxSize, const unsigned char *Source, _locale_t Locale,
                    int ExpectedRet, int ExpectedErrno, const unsigned char ExpectedDest[4])
{
    unsigned char Dest[4] = { 0x11, 0x22, 0x33, 0x44 };
    int Result = -999;
    int CaseNo = ++TestCase;

    errno = 0;
    StartSeh()
        Result = p_mbccpy_s_l(Dest, MaxSize, NULL, Source, Locale);
    EndSeh(STATUS_SUCCESS);
    trace("secure-nullcopied case %d result %d errno %d dest %02x %02x %02x %02x\n",
          CaseNo, Result, errno, Dest[0], Dest[1], Dest[2], Dest[3]);
    ok(Result == ExpectedRet, "secure-nullcopied case %d result %d, expected %d\n", CaseNo, Result, ExpectedRet);
    ok(errno == ExpectedErrno, "secure-nullcopied case %d errno %d, expected %d\n", CaseNo, errno, ExpectedErrno);
    ok(!memcmp(Dest, ExpectedDest, 4), "secure-nullcopied case %d dest %02x %02x %02x %02x, expected %02x %02x %02x %02x\n",
       CaseNo, Dest[0], Dest[1], Dest[2], Dest[3],
       ExpectedDest[0], ExpectedDest[1], ExpectedDest[2], ExpectedDest[3]);
}

static void
CheckCopyNull(BOOL NullDest, const unsigned char *Source, _locale_t Locale, NTSTATUS ExpectedStatus)
{
    unsigned char Dest[4] = { 0x11, 0x22, 0x33, 0x44 };
    int CaseNo = ++TestCase;

    StartSeh()
        p_mbccpy_l(NullDest ? NULL : Dest, Source, Locale);
    EndSeh(ExpectedStatus);
    trace("copy-null case %d dest %02x %02x %02x %02x\n", CaseNo, Dest[0], Dest[1], Dest[2], Dest[3]);
    if (!NullDest && ExpectedStatus == STATUS_SUCCESS)
    {
        if (Source)
            ok(Dest[0] == 0x11, "copy-null case %d first byte %02x, expected 11\n", CaseNo, Dest[0]);
        else
            ok(Dest[0] == 0x00, "copy-null case %d first byte %02x, expected 00\n", CaseNo, Dest[0]);
        ok(Dest[1] == 0x22 && Dest[2] == 0x33 && Dest[3] == 0x44,
           "copy-null case %d tail %02x %02x %02x, expected 22 33 44\n",
           CaseNo, Dest[1], Dest[2], Dest[3]);
    }
}

static void
CheckCopy(const unsigned char *Source, _locale_t Locale, const unsigned char ExpectedDest[4])
{
    unsigned char Dest[4] = { 0x11, 0x22, 0x33, 0x44 };
    int CaseNo = ++TestCase;

    StartSeh()
        p_mbccpy_l(Dest, Source, Locale);
    EndSeh(STATUS_SUCCESS);
    trace("copy case %d dest %02x %02x %02x %02x\n", CaseNo, Dest[0], Dest[1], Dest[2], Dest[3]);
    ok(!memcmp(Dest, ExpectedDest, 4), "copy case %d dest %02x %02x %02x %02x, expected %02x %02x %02x %02x\n",
       CaseNo, Dest[0], Dest[1], Dest[2], Dest[3],
       ExpectedDest[0], ExpectedDest[1], ExpectedDest[2], ExpectedDest[3]);
}

START_TEST(_mbccpy)
{
    static const unsigned char A[] = "a";
    static const unsigned char Empty[] = "";
    static const unsigned char Pair[] = { 0x82, 0xa0, 'x', 0x00 };
    static const unsigned char Invalid[] = { 0x82, 'A', 0x00 };
    static const unsigned char Dangling[] = { 0x82, 0x00 };
    static const unsigned char Halfwidth[] = { 0xa1, 0x00 };
    static const unsigned char Unchanged[4] = { 0x11, 0x22, 0x33, 0x44 };
    static const unsigned char CopiedA[4] = { 'a', 0x22, 0x33, 0x44 };
    static const unsigned char CopiedNul[4] = { 0x00, 0x22, 0x33, 0x44 };
    static const unsigned char CopiedLead[4] = { 0x82, 0x22, 0x33, 0x44 };
    static const unsigned char CopiedHalfwidth[4] = { 0xa1, 0x22, 0x33, 0x44 };
    static const unsigned char CopiedPair[4] = { 0x82, 0xa0, 0x33, 0x44 };
    static const unsigned char CopiedInvalid[4] = { 0x82, 'A', 0x33, 0x44 };
    _locale_t JapaneseLocale;
    _locale_t CLocale;
    unsigned char WrapperDest[4] = { 0x11, 0x22, 0x33, 0x44 };

    p_mbccpy_l = (PFN_mbccpy_l)GetProcAddress(GetModuleHandleA("msvcrt.dll"), "_mbccpy_l");
    p_mbccpy_s_l = (PFN_mbccpy_s_l)GetProcAddress(GetModuleHandleA("msvcrt.dll"), "_mbccpy_s_l");
    ok(p_mbccpy_l != NULL, "_mbccpy_l is not exported\n");
    ok(p_mbccpy_s_l != NULL, "_mbccpy_s_l is not exported\n");
    if (!p_mbccpy_l || !p_mbccpy_s_l)
        return;

    CLocale = _create_locale(LC_CTYPE, "C");
    JapaneseLocale = _create_locale(LC_CTYPE, "Japanese_Japan.932");
    ok(CLocale != NULL, "_create_locale failed for C\n");
    ok(JapaneseLocale != NULL, "_create_locale failed for Japanese\n");
    if (!CLocale || !JapaneseLocale)
        return;

    CheckSecure(FALSE, 1, A, CLocale, 0, 0, 1, CopiedA);
    CheckSecure(FALSE, 0, A, CLocale, EINVAL, EINVAL, 0, Unchanged);
    CheckSecure(FALSE, 1, NULL, CLocale, EINVAL, EINVAL, 0, CopiedNul);
    CheckSecure(TRUE, 1, A, CLocale, EINVAL, EINVAL, 0, Unchanged);
    CheckSecure(FALSE, 1, Pair, CLocale, 0, 0, 1, CopiedLead);
    CheckSecure(FALSE, 1, Empty, CLocale, 0, 0, 1, CopiedNul);

    CheckSecure(FALSE, 2, Pair, JapaneseLocale, 0, 0, 2, CopiedPair);
    CheckSecure(FALSE, 1, Pair, JapaneseLocale, ERANGE, ERANGE, 0, CopiedNul);
    CheckSecure(FALSE, 2, Invalid, JapaneseLocale, 0, 0, 2, CopiedInvalid);
    CheckSecure(FALSE, 2, Dangling, JapaneseLocale, EILSEQ, EILSEQ, 1, CopiedNul);
    CheckSecure(FALSE, 1, Dangling, JapaneseLocale, EILSEQ, EILSEQ, 1, CopiedNul);
    CheckSecure(FALSE, 1, Invalid, JapaneseLocale, ERANGE, ERANGE, 0, CopiedNul);
    CheckSecure(FALSE, 3, Pair, JapaneseLocale, 0, 0, 2, CopiedPair);
    CheckSecureNoCopied(2, Pair, JapaneseLocale, 0, 0, CopiedPair);
    CheckSecureNoCopied(2, Dangling, JapaneseLocale, EILSEQ, EILSEQ, CopiedNul);
    CheckSecure(FALSE, 1, Halfwidth, JapaneseLocale, 0, 0, 1, CopiedHalfwidth);
    CheckSecure(FALSE, 1, Empty, JapaneseLocale, 0, 0, 1, CopiedNul);

    CheckCopy(A, CLocale, CopiedA);
    CheckCopy(Pair, CLocale, CopiedLead);
    CheckCopy(A, JapaneseLocale, CopiedA);
    CheckCopy(Pair, JapaneseLocale, CopiedPair);
    CheckCopy(Invalid, JapaneseLocale, CopiedInvalid);
    CheckCopy(Dangling, JapaneseLocale, CopiedNul);
    CheckCopy(Halfwidth, JapaneseLocale, CopiedHalfwidth);
    CheckCopyNull(FALSE, NULL, CLocale, STATUS_SUCCESS);
    CheckCopyNull(FALSE, NULL, JapaneseLocale, STATUS_SUCCESS);
    CheckCopyNull(TRUE, A, CLocale, STATUS_SUCCESS);
    CheckCopyNull(TRUE, A, JapaneseLocale, STATUS_SUCCESS);

    ok(setlocale(LC_CTYPE, "Japanese_Japan.932") != NULL, "setlocale Japanese failed\n");
    CheckSecure(FALSE, 2, Pair, NULL, 0, 0, 1, CopiedLead);
    CheckCopy(Pair, NULL, CopiedLead);

    _mbccpy(WrapperDest, A);
    ok(!memcmp(WrapperDest, CopiedA, 4), "_mbccpy wrapper dest %02x %02x %02x %02x\n",
       WrapperDest[0], WrapperDest[1], WrapperDest[2], WrapperDest[3]);

    _free_locale(CLocale);
    _free_locale(JapaneseLocale);
    setlocale(LC_CTYPE, "C");
}
