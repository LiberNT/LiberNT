/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A component that Setup leaves out of its list passes nothing on to the component after it
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "setuphost.h"
#include "base/setup/libernt/apps.c"
#include "base/setup/libernt/applang.c"
#include "componentlist.h"

#define CHECK(e) do { Checks++; if (!(e)) { Failures++; printf("line %d: check failed: %s\n", __LINE__, #e); } } while (0)
#define FIRST_FILE L"C:\\Windows\\first.dll"
#define ICU_MARKER L"C:\\Windows\\3rdParty\\ICU-LICENSE"
#define ICU_X86_MARKER L"C:\\Windows\\3rdParty\\ICU-LICENSE-x86"
#define ICU_FILE L"C:\\Windows\\System32\\icu.dll"
#define ICU_X86_FILE L"C:\\Windows\\SysWOW64\\icu.dll"

static const COMPONENT_LINE Inf[] =
{
    { L"Apps.amd64", L"First", { L"First" } },
    { L"Apps.amd64", L"Second", { L"Second" } },
    { L"ICU.amd64", L"Detect", { ICU_MARKER } },
    { L"ICU.amd64", L"DetectFileVersion", { ICU_FILE, L"72" } },
    { L"ICU.x86", L"Detect", { ICU_X86_MARKER } },
    { L"ICU.x86", L"DetectFileVersion", { ICU_X86_FILE, L"72" } },
    { L"First", L"Name", { L"First" } }, { L"First", L"Url", { L"u" } }, { L"First", L"File", { L"first.exe" } },
    { L"First", L"Type", { L"msi" } }, { L"First", L"Sha256", { ZEROS } }, { L"First", L"Arguments", { L"/q" } },
    { L"First", L"Extract", { L"/x:" } }, { L"First", L"Package", { L"first.msi" } },
    { L"First", L"WindowsLicense", { L"eula.rtf" } }, { L"First", L"Space", { L"9" } },
    { L"First", L"Unattended", { L"yes" } }, { L"First", L"SoftwareGraphics", { L"yes" } },
    { L"First", L"Languages", { L"0409" } }, { L"First", L"Detect", { FIRST_FILE } },
    { L"Second", L"Name", { L"Second" } }, { L"Second", L"Url", { L"u" } }, { L"Second", L"File", { L"second.msi" } },
    { L"Second", L"Type", { L"msi" } }, { L"Second", L"Signer", { L"Publisher" } },
};
static const ULONG InfLines = ARRAYSIZE(Inf);
static unsigned Checks, Failures;

int main(void)
{
    POOBE_APP Apps;

    CHECK(LoadOobeApps(&Apps, FALSE) == 2 && !wcscmp(Apps[0].WindowsLicense, L"eula.rtf"));
    free(Apps);

    FixedVersion.dwSignature = VS_FFI_SIGNATURE;
    FixedVersion.dwFileVersionMS = MAKELONG(1, 72);
    VersionedFile = ICU_FILE;
    CHECK(!IsOobeAppPresent(NULL, L"ICU.amd64"));

    Files[1] = ICU_MARKER;
    Files[2] = ICU_X86_MARKER;
    CHECK(IsOobeAppPresent(NULL, L"ICU.amd64"));
    CHECK(!IsOobeAppPresent(NULL, L"ICU.x86"));

    VersionedFile = ICU_X86_FILE;
    CHECK(!IsOobeAppPresent(NULL, L"ICU.amd64"));
    CHECK(IsOobeAppPresent(NULL, L"ICU.x86"));
    FixedVersion.dwFileVersionMS = MAKELONG(9, 71);
    CHECK(!IsOobeAppPresent(NULL, L"ICU.x86"));
    FixedVersion.dwFileVersionMS = MAKELONG(0, 73);
    CHECK(IsOobeAppPresent(NULL, L"ICU.x86"));
    FixedVersion.dwSignature = 0;
    CHECK(!IsOobeAppPresent(NULL, L"ICU.x86"));

    Files[0] = FIRST_FILE;
    CHECK(LoadOobeApps(&Apps, FALSE) == 1 && !wcscmp(Apps[0].Name, L"Second") && Apps[0].Selected);
    CHECK(!Apps[0].WindowsLicense[0]);
    CHECK(!Apps[0].Extract[0] && !Apps[0].Package[0] && !Apps[0].Arguments[0]);
    CHECK(!Apps[0].Sha256[0]);
    CHECK(!Apps[0].SoftwareGraphics && !Apps[0].Unattended && Apps[0].LanguageCount == 0 && Apps[0].SpaceMb == 0);
    free(Apps);
    return (printf("%u checks, %u failures\n", Checks, Failures), Failures != 0);
}
