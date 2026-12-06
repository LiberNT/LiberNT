/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Cover secure wide lowercase conversion validation
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include "secure_string_case.h"

START_TEST(wcslwr_s)
{
    RunWideCases(_wcslwr_s,
                 "00610062006300300039002d00210000",
                 "00e900610062006303b1000055555555");
}
