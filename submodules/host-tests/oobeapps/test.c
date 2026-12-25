/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     First-boot components selected by default for the setup language
 * COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>
 */

#include <stdio.h>
#include <string.h>

static int Failures;

#define CHECK(c) do { if (!(c)) { printf("%s:%d: %s\n", __FILE__, __LINE__, #c); Failures++; } } while (0)

enum { APP_ALL, APP_JA, APP_JA_PRESENT, APP_JA_KO, APP_COUNT };

static void
Reset(OOBE_APP *Apps)
{
    memset(Apps, 0, sizeof(OOBE_APP) * APP_COUNT);
    Apps[APP_ALL].Selected = TRUE;
    Apps[APP_JA].Selected = TRUE;
    Apps[APP_JA].LanguageCount = 1;
    Apps[APP_JA].Languages[0] = 0x0411;
    Apps[APP_JA_PRESENT].Present = TRUE;
    Apps[APP_JA_PRESENT].LanguageCount = 1;
    Apps[APP_JA_PRESENT].Languages[0] = 0x0411;
    Apps[APP_JA_KO].LanguageCount = 2;
    Apps[APP_JA_KO].Languages[0] = 0x0411;
    Apps[APP_JA_KO].Languages[1] = 0x0412;
}

static void
Name(OOBE_APP *App, const wchar_t *Section, const wchar_t *Requires)
{
    memset(App, 0, sizeof(*App));
    wcscpy(App->Section, Section);
    wcscpy(App->Name, Section);
    wcscpy(App->Requires, Requires);
}

static void
TestRequirements(void)
{
    OOBE_APP Apps[6];
    ULONG Count;

    Name(&Apps[0], L"Shell", L"ICU");
    Name(&Apps[1], L"ICU", L"");
    Name(&Apps[2], L"Other", L"");
    CHECK(FindOobeAppRequirement(Apps, 3, &Apps[0]) == &Apps[1]);
    CHECK(FindOobeAppRequirement(Apps, 3, &Apps[1]) == NULL);
    wcscpy(Apps[0].Requires, L"icu");
    CHECK(FindOobeAppRequirement(Apps, 3, &Apps[0]) == &Apps[1]);
    CHECK(FindOobeAppRequirement(Apps, 1, &Apps[0]) == NULL);

    Name(&Apps[0], L"Shell", L"ICU");
    Name(&Apps[1], L"Self", L"Self");
    Name(&Apps[2], L"Loop1", L"Loop2");
    Name(&Apps[3], L"Loop2", L"Loop1");
    Name(&Apps[4], L"Tool", L"Shell");
    Name(&Apps[5], L"ICU", L"");
    Count = DropOobeAppsWithoutRequirement(Apps, 6);
    CHECK(Count == 3);
    CHECK(Count == 3 && !wcscmp(Apps[0].Section, L"Shell") && !wcscmp(Apps[1].Section, L"Tool") &&
          !wcscmp(Apps[2].Section, L"ICU"));

    Name(&Apps[0], L"Tool", L"Shell");
    Name(&Apps[1], L"Shell", L"ICU");
    Name(&Apps[2], L"Other", L"");
    Count = DropOobeAppsWithoutRequirement(Apps, 3);
    CHECK(Count == 1 && !wcscmp(Apps[0].Section, L"Other"));
    CHECK(DropOobeAppsWithoutRequirement(Apps, 0) == 0);

    Name(&Apps[0], L"Tool", L"Shell");
    Name(&Apps[1], L"Shell", L"ICU");
    Name(&Apps[2], L"ICU", L"");
    Name(&Apps[3], L"Other", L"");
    Apps[0].Selected = TRUE;
    SelectOobeAppRequirements(Apps, 4);
    CHECK(Apps[0].Selected && Apps[1].Selected && Apps[2].Selected && !Apps[3].Selected);
    Apps[0].Selected = Apps[1].Selected = Apps[2].Selected = FALSE;
    Apps[2].Present = TRUE;
    Apps[1].Selected = TRUE;
    SelectOobeAppRequirements(Apps, 4);
    CHECK(Apps[1].Selected && !Apps[2].Selected && !Apps[0].Selected);

    Apps[0].Selected = Apps[1].Selected = Apps[2].Selected = FALSE;
    Apps[2].Present = FALSE;
    Apps[0].Unattended = TRUE;
    CHECK(IsOobeAppChosen(Apps, 4, 0, TRUE) && IsOobeAppChosen(Apps, 4, 1, TRUE) && IsOobeAppChosen(Apps, 4, 2, TRUE));
    CHECK(!IsOobeAppChosen(Apps, 4, 3, TRUE));
    CHECK(!IsOobeAppChosen(Apps, 4, 0, FALSE) && !IsOobeAppChosen(Apps, 4, 2, FALSE));
    Apps[1].Present = TRUE;
    CHECK(IsOobeAppChosen(Apps, 4, 0, TRUE) && !IsOobeAppChosen(Apps, 4, 1, TRUE) && !IsOobeAppChosen(Apps, 4, 2, TRUE));
    Apps[1].Present = FALSE;
    Apps[0].Unattended = FALSE;
    Apps[3].Selected = TRUE;
    Apps[1].Selected = TRUE;
    CHECK(IsOobeAppChosen(Apps, 4, 2, FALSE) && !IsOobeAppChosen(Apps, 4, 2, TRUE) && !IsOobeAppChosen(Apps, 4, 0, FALSE));

    CHECK(IsOobeAppRequirementMet(Apps, 4, &Apps[3]));
    Apps[2].Result = 1603;
    CHECK(!IsOobeAppRequirementMet(Apps, 4, &Apps[1]));
    Apps[2].Present = TRUE;
    CHECK(IsOobeAppRequirementMet(Apps, 4, &Apps[1]));
    Apps[2].Present = FALSE;
    Apps[2].Result = ERROR_SUCCESS;
    CHECK(IsOobeAppRequirementMet(Apps, 4, &Apps[1]));
    CHECK(!IsOobeAppRequirementMet(Apps, 1, &Apps[1]));
}

int
main(void)
{
    OOBE_APP Apps[APP_COUNT];

    Reset(Apps);
    SelectOobeAppsForLanguage(Apps, APP_COUNT, 0x0411);
    CHECK(Apps[APP_ALL].Selected);
    CHECK(Apps[APP_JA].Selected);
    CHECK(!Apps[APP_JA_PRESENT].Selected);
    CHECK(Apps[APP_JA_KO].Selected);

    Reset(Apps);
    SelectOobeAppsForLanguage(Apps, APP_COUNT, 0x0409);
    CHECK(Apps[APP_ALL].Selected);
    CHECK(!Apps[APP_JA].Selected);
    CHECK(!Apps[APP_JA_PRESENT].Selected);
    CHECK(!Apps[APP_JA_KO].Selected);

    Reset(Apps);
    Apps[APP_ALL].Selected = FALSE;
    SelectOobeAppsForLanguage(Apps, APP_COUNT, 0x0412);
    CHECK(!Apps[APP_ALL].Selected);
    CHECK(!Apps[APP_JA].Selected);
    CHECK(Apps[APP_JA_KO].Selected);

    SelectOobeAppsForLanguage(Apps, APP_COUNT, 0x0411);
    CHECK(Apps[APP_JA].Selected);
    SelectOobeAppsForLanguage(Apps, APP_COUNT, 0x0409);
    CHECK(!Apps[APP_JA].Selected);
    CHECK(!Apps[APP_JA_KO].Selected);

    Reset(Apps);
    Apps[APP_ALL].Selected = FALSE;
    CHECK(!IsSoftwareGraphicsCleared(Apps, APP_COUNT));
    Apps[APP_JA].SoftwareGraphics = TRUE;
    CHECK(!IsSoftwareGraphicsCleared(Apps, APP_COUNT));
    Apps[APP_JA].Selected = FALSE;
    CHECK(IsSoftwareGraphicsCleared(Apps, APP_COUNT));
    CHECK(!IsSoftwareGraphicsCleared(Apps, APP_JA));
    CHECK(!IsSoftwareGraphicsCleared(Apps, 0));
    Apps[APP_JA].Present = TRUE;
    CHECK(!IsSoftwareGraphicsCleared(Apps, APP_COUNT));

    TestRequirements();

    printf("oobeapps language defaults: %d failure(s)\n", Failures);
    return Failures != 0;
}
