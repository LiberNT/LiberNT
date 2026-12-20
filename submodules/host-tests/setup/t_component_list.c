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

static const COMPONENT_LINE Inf[] =
{
    { L"Apps.amd64", L"First", { L"First" } },
    { L"Apps.amd64", L"Second", { L"Second" } },
    { L"First", L"Name", { L"First" } }, { L"First", L"Url", { L"u" } }, { L"First", L"File", { L"first.exe" } },
    { L"First", L"Type", { L"msi" } }, { L"First", L"Sha256", { ZEROS } }, { L"First", L"Arguments", { L"/q" } },
    { L"First", L"Extract", { L"/x:" } }, { L"First", L"Package", { L"first.msi" } },
    { L"First", L"WindowsLicense", { L"eula.rtf" } }, { L"First", L"Space", { L"9" } },
    { L"First", L"Unattended", { L"yes" } }, { L"First", L"SoftwareGraphics", { L"yes" } },
    { L"First", L"Languages", { L"0409" } }, { L"First", L"Detect", { FIRST_FILE } },
    { L"Second", L"Name", { L"Second" } }, { L"Second", L"Url", { L"u" } }, { L"Second", L"File", { L"second.msi" } },
    { L"Second", L"Type", { L"msi" } }, { L"Second", L"Signer", { L"Publisher" } },
    { L"Runtime", L"DetectVersion32", { L"Software\\Runtime", L"pv" } },
};
static const ULONG InfLines = ARRAYSIZE(Inf);
static unsigned Checks, Failures;

static PCWSTR Version;
static DWORD VersionType = REG_SZ;

LSTATUS WINAPI
RegGetValueW(HKEY Key, LPCWSTR Path, LPCWSTR Name, DWORD Flags, LPDWORD Type, PVOID Data, LPDWORD Size)
{
    DWORD Bytes;

    if (!Version || Key != HKEY_LOCAL_MACHINE || wcscmp(Path, L"Software\\Runtime") != 0 ||
        wcscmp(Name, L"pv") != 0 || !(Flags & RRF_SUBKEY_WOW6432KEY))
        return ERROR_FILE_NOT_FOUND;
    if (VersionType != REG_SZ && (Flags & RRF_RT_REG_SZ))
        return ERROR_UNSUPPORTED_TYPE;
    Bytes = (wcslen(Version) + 1) * sizeof(WCHAR);
    if (*Size < Bytes)
        return ERROR_MORE_DATA;
    memcpy(Data, Version, Bytes);
    *Size = Bytes;
    if (Type)
        *Type = VersionType;
    return ERROR_SUCCESS;
}

int main(void)
{
    POOBE_APP Apps;

    CHECK(LoadOobeApps(&Apps, FALSE) == 2 && !wcscmp(Apps[0].WindowsLicense, L"eula.rtf"));
    free(Apps);

    Files[0] = FIRST_FILE;
    CHECK(LoadOobeApps(&Apps, FALSE) == 1 && !wcscmp(Apps[0].Name, L"Second") && Apps[0].Selected);
    CHECK(!Apps[0].WindowsLicense[0]);
    CHECK(!Apps[0].Extract[0] && !Apps[0].Package[0] && !Apps[0].Arguments[0]);
    CHECK(!Apps[0].Sha256[0]);
    CHECK(!Apps[0].SoftwareGraphics && !Apps[0].Unattended && Apps[0].LanguageCount == 0 && Apps[0].SpaceMb == 0);
    free(Apps);

    CHECK(!IsOobeAppPresent(NULL, L"Runtime"));
    Version = L"";
    CHECK(!IsOobeAppPresent(NULL, L"Runtime"));
    Version = L"0.0.0.0";
    CHECK(!IsOobeAppPresent(NULL, L"Runtime"));
    Version = L"1.0.0.";
    CHECK(!IsOobeAppPresent(NULL, L"Runtime"));
    Version = L"missing";
    CHECK(!IsOobeAppPresent(NULL, L"Runtime"));
    Version = L"0.0.0.1";
    CHECK(IsOobeAppPresent(NULL, L"Runtime"));
    Version = L"159.0.4402.72";
    CHECK(IsOobeAppPresent(NULL, L"Runtime"));
    VersionType = REG_DWORD;
    CHECK(!IsOobeAppPresent(NULL, L"Runtime"));
    return (printf("%u checks, %u failures\n", Checks, Failures), Failures != 0);
}
