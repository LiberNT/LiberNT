/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Decode signature data with indefinite lengths, texts in parts and odd object identifiers
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <wincrypt.h>
#include <wintrust.h>

#define CHECK ok
#define FindDecoder(Name) ((DECODER)GetProcAddress(GetModuleHandleW(L"wintrust.dll"), Name))
#include "bercases.h"

START_TEST(BerForms)
{
    CheckForms();
    CheckErrors();
    CheckTexts();
    CheckBits();
    CheckImages();
    CheckNoCopy();
}
