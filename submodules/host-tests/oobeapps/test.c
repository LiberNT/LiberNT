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
SelectOne(OOBE_APP *Apps, LANGID LangId)
{
    SelectOobeAppsForLanguages(Apps, APP_COUNT, &LangId, 1);
}

int
main(void)
{
    static const LANGID EnglishJapanese[] = { 0x0409, 0x0411 };
    static const LANGID EnglishKorean[] = { 0x0409, 0x0412 };
    OOBE_APP Apps[APP_COUNT];

    Reset(Apps);
    SelectOne(Apps, 0x0411);
    CHECK(Apps[APP_ALL].Selected);
    CHECK(Apps[APP_JA].Selected);
    CHECK(!Apps[APP_JA_PRESENT].Selected);
    CHECK(Apps[APP_JA_KO].Selected);

    Reset(Apps);
    SelectOne(Apps, 0x0409);
    CHECK(Apps[APP_ALL].Selected);
    CHECK(!Apps[APP_JA].Selected);
    CHECK(!Apps[APP_JA_PRESENT].Selected);
    CHECK(!Apps[APP_JA_KO].Selected);

    Reset(Apps);
    Apps[APP_ALL].Selected = FALSE;
    SelectOne(Apps, 0x0412);
    CHECK(!Apps[APP_ALL].Selected);
    CHECK(!Apps[APP_JA].Selected);
    CHECK(Apps[APP_JA_KO].Selected);

    SelectOne(Apps, 0x0411);
    CHECK(Apps[APP_JA].Selected);
    SelectOne(Apps, 0x0409);
    CHECK(!Apps[APP_JA].Selected);
    CHECK(!Apps[APP_JA_KO].Selected);

    Reset(Apps);
    SelectOobeAppsForLanguages(Apps, APP_COUNT, EnglishJapanese, 2);
    CHECK(Apps[APP_ALL].Selected);
    CHECK(Apps[APP_JA].Selected);
    CHECK(!Apps[APP_JA_PRESENT].Selected);
    CHECK(Apps[APP_JA_KO].Selected);

    SelectOobeAppsForLanguages(Apps, APP_COUNT, EnglishKorean, 2);
    CHECK(!Apps[APP_JA].Selected);
    CHECK(Apps[APP_JA_KO].Selected);

    SelectOobeAppsForLanguages(Apps, APP_COUNT, EnglishJapanese, 1);
    CHECK(!Apps[APP_JA].Selected);
    CHECK(!Apps[APP_JA_KO].Selected);

    printf("oobeapps language defaults: %d failure(s)\n", Failures);
    return Failures != 0;
}
