/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     First-boot components selected by default for the setup language and by requirement
 * COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>
 */

#include <stdio.h>
#include <string.h>

static int Failures;

#define CHECK(c) do { if (!(c)) { printf("%s:%d: %s\n", __FILE__, __LINE__, #c); Failures++; } } while (0)

enum { APP_ALL, APP_JA, APP_JA_PRESENT, APP_JA_KO, APP_COUNT };
enum { REQ_ICU, REQ_PWSH, REQ_OTHER, REQ_COUNT };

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
ResetRequirements(OOBE_APP *Apps)
{
    memset(Apps, 0, sizeof(OOBE_APP) * REQ_COUNT);
    wcscpy(Apps[REQ_ICU].Section, L"ICU.amd64");
    wcscpy(Apps[REQ_PWSH].Section, L"PowerShell.x64");
    wcscpy(Apps[REQ_PWSH].Requires, L"icu.AMD64");
    wcscpy(Apps[REQ_OTHER].Section, L"Chrome.x64");
}

static void
TestRequirements(void)
{
    OOBE_APP Apps[REQ_COUNT];

    ResetRequirements(Apps);
    Apps[REQ_PWSH].Selected = TRUE;
    SelectOobeAppRequirements(Apps, REQ_COUNT);
    CHECK(Apps[REQ_ICU].Selected);
    CHECK(Apps[REQ_PWSH].Selected);
    CHECK(!Apps[REQ_OTHER].Selected);
    SelectOobeAppRequirements(Apps, REQ_COUNT);
    CHECK(Apps[REQ_ICU].Selected);
    CHECK(!Apps[REQ_OTHER].Selected);

    ResetRequirements(Apps);
    SelectOobeAppRequirements(Apps, REQ_COUNT);
    CHECK(!Apps[REQ_ICU].Selected);
    CHECK(!Apps[REQ_PWSH].Selected);

    ResetRequirements(Apps);
    Apps[REQ_PWSH].Selected = TRUE;
    Apps[REQ_ICU].Present = TRUE;
    SelectOobeAppRequirements(Apps, REQ_COUNT);
    CHECK(!Apps[REQ_ICU].Selected);
    CHECK(Apps[REQ_PWSH].Selected);

    ResetRequirements(Apps);
    Apps[REQ_PWSH].Selected = TRUE;
    wcscpy(Apps[REQ_PWSH].Requires, L"ICU.arm64");
    SelectOobeAppRequirements(Apps, REQ_COUNT);
    CHECK(!Apps[REQ_ICU].Selected);
    CHECK(!Apps[REQ_OTHER].Selected);
    CHECK(Apps[REQ_PWSH].Selected);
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

    TestRequirements();

    printf("oobeapps language defaults and requirements: %d failure(s)\n", Failures);
    return Failures != 0;
}
