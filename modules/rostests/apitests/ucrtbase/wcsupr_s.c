/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Cover secure wide uppercase conversion validation
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include "secure_string_case.h"

START_TEST(wcsupr_s)
{
    RunWideCases(_wcsupr_s,
                 "00410042004300300039002d00210000",
                 "00e900410042004303b1000055555555");
}
