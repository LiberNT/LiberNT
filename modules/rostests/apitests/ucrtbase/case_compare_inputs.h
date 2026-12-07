/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Share case-insensitive comparison inputs
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#ifndef CASE_COMPARE_INPUTS_H
#define CASE_COMPARE_INPUTS_H

static const unsigned char LeftInputs[][8] =
{
    "abc",
    "abc",
    "abd",
    "abc",
    "ab",
    "abc_",
    "zzz",
    "[",
    "\xC0",
    "\x80" "A",
    "\x82\x60",
    "\x82\x60",
    "\xa1",
    "a\x80" "z",
    "a\0Z",
    "",
    "",
    "A",
};

static const unsigned char RightInputs[][8] =
{
    "ABC",
    "ABD",
    "ABC",
    "AB",
    "ABC",
    "ABCD",
    "ZZZ",
    "a",
    "\xE0",
    "\x81" "a",
    "\x82\x80",
    "a",
    "\xa2",
    "A\x80" "Z",
    "A\0z",
    "",
    "A",
    "",
};

#endif
