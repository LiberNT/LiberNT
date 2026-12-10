/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for unsigned-char locale initialization
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <locale.h>

typedef int (__cdecl *INITIALIZE_LCONV_FN)(void);

static void CheckLconvBytes(unsigned char Expected, const char *Label)
{
    struct lconv *Locale = localeconv();

    ok(Locale != NULL, "%s localeconv returned null\n", Label);
    if (Locale == NULL)
        return;

    ok((unsigned char)Locale->int_frac_digits == Expected,
       "%s int_frac_digits is %u, expected %u\n",
       Label, (unsigned char)Locale->int_frac_digits, Expected);
    ok((unsigned char)Locale->frac_digits == Expected,
       "%s frac_digits is %u, expected %u\n",
       Label, (unsigned char)Locale->frac_digits, Expected);
    ok((unsigned char)Locale->p_cs_precedes == Expected,
       "%s p_cs_precedes is %u, expected %u\n",
       Label, (unsigned char)Locale->p_cs_precedes, Expected);
    ok((unsigned char)Locale->p_sep_by_space == Expected,
       "%s p_sep_by_space is %u, expected %u\n",
       Label, (unsigned char)Locale->p_sep_by_space, Expected);
    ok((unsigned char)Locale->n_cs_precedes == Expected,
       "%s n_cs_precedes is %u, expected %u\n",
       Label, (unsigned char)Locale->n_cs_precedes, Expected);
    ok((unsigned char)Locale->n_sep_by_space == Expected,
       "%s n_sep_by_space is %u, expected %u\n",
       Label, (unsigned char)Locale->n_sep_by_space, Expected);
    ok((unsigned char)Locale->p_sign_posn == Expected,
       "%s p_sign_posn is %u, expected %u\n",
       Label, (unsigned char)Locale->p_sign_posn, Expected);
    ok((unsigned char)Locale->n_sign_posn == Expected,
       "%s n_sign_posn is %u, expected %u\n",
       Label, (unsigned char)Locale->n_sign_posn, Expected);
}

START_TEST(runtime_lconv_init)
{
    INITIALIZE_LCONV_FN InitializeLconv;
    HMODULE Ucrtbase = GetModuleHandleA("ucrtbase.dll");
    int Result;
    int Error;

    ok(Ucrtbase != NULL, "ucrtbase.dll is not loaded\n");
    if (Ucrtbase == NULL)
        return;

    InitializeLconv = (INITIALIZE_LCONV_FN)GetProcAddress(Ucrtbase, "__initialize_lconv_for_unsigned_char");
    ok(InitializeLconv != NULL, "__initialize_lconv_for_unsigned_char is not exported\n");
    if (InitializeLconv == NULL)
        return;

    CheckLconvBytes(127, "initial");
    errno = 7;
    Result = InitializeLconv();
    Error = errno;
    ok_eq_int(Result, 0);
    ok_eq_int(Error, 7);
    CheckLconvBytes(255, "unsigned-char");

    errno = 7;
    Result = InitializeLconv();
    Error = errno;
    ok_eq_int(Result, 0);
    ok_eq_int(Error, 7);
    CheckLconvBytes(255, "repeated");
}
