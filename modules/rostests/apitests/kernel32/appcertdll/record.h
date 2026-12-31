/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     What the ProcessCertification test and its DLL share
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#define APPCERT_RECORD_NAME L"kernel32_appcert_record"
#define APPCERT_CALLS 8

/* The DLL notes here what it was told, and gives Answer to the first question */
typedef struct _APPCERT_RECORD
{
    LONG Loads;
    LONG Calls;
    LONG Answer;
    ULONG Reasons[APPCERT_CALLS];
    WCHAR Paths[APPCERT_CALLS][MAX_PATH];
} APPCERT_RECORD;
