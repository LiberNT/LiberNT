/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     First-boot decoupled language, physical keyboard and TSF TIP planning tests
 * COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>
 *              Copyright 2026 LiberNT
 */

#include <stdio.h>
#include <string.h>

#include "../../../base/setup/libernt/imehint.h"

static int Failures;

#define CHECK(c) do { if (!(c)) { printf("%s:%d: %s\n", __FILE__, __LINE__, #c); Failures++; } } while (0)

#define ZH_TIP L"0804:{6B3A3F40-51D2-4C1E-9A37-1F528C0E4D71}{6B3A3F41-51D2-4C1E-9A37-1F528C0E4D71}"
#define JA_TIP L"0411:{6B3A3F50-51D2-4C1E-9A37-1F528C0E4D71}{6B3A3F51-51D2-4C1E-9A37-1F528C0E4D71}"

int
main(void)
{
    OOBE_INPUT_PLAN Plan;
    OOBE_APP Apps[2];

    CHECK(ParseOobeTipLanguage(NULL) == 0);
    CHECK(ParseOobeTipLanguage(L"") == 0);
    CHECK(ParseOobeTipLanguage(L"00000409") == 0);
    CHECK(ParseOobeTipLanguage(ZH_TIP) == 0x0804);
    CHECK(ParseOobeTipLanguage(JA_TIP) == 0x0411);

    BuildOobeInputPlan(0x0804, L"00000409", NULL, &Plan);
    CHECK(wcscmp(Plan.PrimaryProfile, L"0409:00000409") == 0);
    CHECK(Plan.SecondaryProfile[0] == L'\0');

    BuildOobeInputPlan(0x0804, L"00000407", L"", &Plan);
    CHECK(wcscmp(Plan.PrimaryProfile, L"0407:00000407") == 0);
    CHECK(Plan.SecondaryProfile[0] == L'\0');

    BuildOobeInputPlan(0x0809, L"00000409", NULL, &Plan);
    CHECK(wcscmp(Plan.PrimaryProfile, L"0809:00000409") == 0);
    CHECK(Plan.SecondaryProfile[0] == L'\0');

    BuildOobeInputPlan(0x0804, ZH_TIP, NULL, &Plan);
    CHECK(wcscmp(Plan.PrimaryProfile, ZH_TIP) == 0);
    CHECK(Plan.SecondaryProfile[0] == L'\0');

    BuildOobeInputPlan(0x0804, ZH_TIP, L"00000409", &Plan);
    CHECK(wcscmp(Plan.PrimaryProfile, ZH_TIP) == 0);
    CHECK(wcscmp(Plan.SecondaryProfile, L"0409:00000409") == 0);

    BuildOobeInputPlan(0x0804, ZH_TIP, JA_TIP, &Plan);
    CHECK(wcscmp(Plan.PrimaryProfile, ZH_TIP) == 0);
    CHECK(wcscmp(Plan.SecondaryProfile, JA_TIP) == 0);

    BuildOobeInputPlan(0x0409, L"00000409", ZH_TIP, &Plan);
    CHECK(wcscmp(Plan.PrimaryProfile, L"0409:00000409") == 0);
    CHECK(wcscmp(Plan.SecondaryProfile, ZH_TIP) == 0);

    BuildOobeInputPlan(0x0804, L"00000409", L"00000409", &Plan);
    CHECK(wcscmp(Plan.PrimaryProfile, L"0409:00000409") == 0);
    CHECK(Plan.SecondaryProfile[0] == L'\0');

    BuildOobeInputPlan(0x0804, ZH_TIP, ZH_TIP, &Plan);
    CHECK(wcscmp(Plan.PrimaryProfile, ZH_TIP) == 0);
    CHECK(Plan.SecondaryProfile[0] == L'\0');

    memset(Apps, 0, sizeof(Apps));
    Apps[0].LanguageCount = 1;
    Apps[0].Languages[0] = 0x0411;
    Apps[1].Selected = TRUE;
    SelectOobeAppsForLanguage(Apps, 2, 0x0411);
    CHECK(Apps[0].Selected);
    CHECK(Apps[1].Selected);
    SelectOobeAppsForLanguage(Apps, 2, 0x0409);
    CHECK(!Apps[0].Selected);
    Apps[0].Present = TRUE;
    SelectOobeAppsForLanguage(Apps, 2, 0x0411);
    CHECK(!Apps[0].Selected);
    Apps[0].Present = FALSE;
    Apps[0].SelectionChanged = TRUE;
    SelectOobeAppsForLanguage(Apps, 2, 0x0411);
    CHECK(!Apps[0].Selected);
    Apps[0].Selected = TRUE;
    SelectOobeAppsForLanguage(Apps, 2, 0x0409);
    CHECK(Apps[0].Selected);

    memset(Apps, 0, sizeof(Apps));
    CHECK(!IsSoftwareGraphicsCleared(Apps, 2));
    Apps[1].SoftwareGraphics = TRUE;
    Apps[1].Selected = TRUE;
    CHECK(!IsSoftwareGraphicsCleared(Apps, 2));
    Apps[1].Selected = FALSE;
    CHECK(IsSoftwareGraphicsCleared(Apps, 2));
    CHECK(!IsSoftwareGraphicsCleared(Apps, 1));
    CHECK(!IsSoftwareGraphicsCleared(Apps, 0));
    Apps[1].Present = TRUE;
    CHECK(!IsSoftwareGraphicsCleared(Apps, 2));

    {
        SETUP_CHOICE PhysicalOnly[2] =
        {
            { L"00000409", L"US" },
            { L"00000407", L"German" },
        };
        SETUP_CHOICE ZhAndPhysical[3] =
        {
            { ZH_TIP, L"Chinese (Simplified) - LiberNT Pinyin" },
            { L"00000409", L"US" },
            { L"00000407", L"German" },
        };
        SETUP_CHOICE ZhJaAndPhysical[3] =
        {
            { ZH_TIP, L"Chinese (Simplified) - LiberNT Pinyin" },
            { JA_TIP, L"Japanese - LiberNT Kana" },
            { L"00000409", L"US" },
        };

        CHECK(!ShouldShowOobeImeHint(FALSE, 0x0804, PhysicalOnly, 2));
        CHECK(!ShouldShowOobeImeHint(FALSE, 0x0411, PhysicalOnly, 2));
        CHECK(ShouldShowOobeImeHint(TRUE, 0x0409, PhysicalOnly, 2));
        CHECK(ShouldShowOobeImeHint(TRUE, 0x0804, PhysicalOnly, 2));
        CHECK(ShouldShowOobeImeHint(TRUE, 0x0411, PhysicalOnly, 2));

        CHECK(!ShouldShowOobeImeHint(TRUE, 0x0804, ZhAndPhysical, 3));
        CHECK(ShouldShowOobeImeHint(TRUE, 0x0411, ZhAndPhysical, 3));
        CHECK(ShouldShowOobeImeHint(TRUE, 0x0412, ZhAndPhysical, 3));
        CHECK(ShouldShowOobeImeHint(TRUE, 0x0404, ZhAndPhysical, 3));
        CHECK(!ShouldShowOobeImeHint(TRUE, 0x0409, ZhAndPhysical, 3));

        CHECK(!ShouldShowOobeImeHint(TRUE, 0x0411, ZhJaAndPhysical, 3));

        CHECK(!ShouldShowOobeSecondLayoutHint(0, L"00000411"));
        CHECK(!ShouldShowOobeSecondLayoutHint(5, NULL));
        CHECK(!ShouldShowOobeSecondLayoutHint(5, L""));
        CHECK(ShouldShowOobeSecondLayoutHint(5, L"00000411"));
        CHECK(ShouldShowOobeSecondLayoutHint(5, JA_TIP));
    }

    printf("oobeapps input plan & graphics defaults: %d failure(s)\n", Failures);
    return Failures != 0;
}
