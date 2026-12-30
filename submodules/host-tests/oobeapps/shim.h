/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Environment for compiling the first-boot component language defaults
 * COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>
 */

#ifndef OOBEAPPS_TEST_SHIM_H
#define OOBEAPPS_TEST_SHIM_H

#include <assert.h>
#include <stdint.h>
#include <string.h>
#include <wchar.h>

#define OOBE_APPLANG_HOST 1

#define _In_
#define _In_opt_
#define _In_reads_(x)
#define _In_reads_opt_(x)
#define _Inout_updates_(x)
#define _Out_
#define _Out_writes_(x)
#define TRUE 1
#define FALSE 0
#define MAX_PATH 260
#define LANG_CHINESE  0x04
#define LANG_JAPANESE 0x11
#define LANG_KOREAN   0x12
#define PRIMARYLANGID(lgid) ((uint16_t)(lgid) & 0x3ff)
#define ASSERT(x) assert(x)
#define ARRAYSIZE(a) (sizeof(a) / sizeof((a)[0]))
#define ERROR_SUCCESS 0
#define MoveMemory memmove
#define _wcsicmp wcscasecmp
#define DPRINT1(...) ((void)0)

typedef void VOID;
typedef int BOOL;
typedef uint16_t LANGID;
typedef uint32_t ULONG, DWORD;
typedef size_t SIZE_T;
typedef wchar_t WCHAR, *PWSTR;
typedef const wchar_t *PCWSTR;

typedef struct _OOBE_APP
{
    WCHAR Section[64];
    WCHAR ReplacedBy[64];
    WCHAR Requires[64];
    WCHAR Name[128];
    WCHAR Url[512];
    WCHAR File[MAX_PATH];
    WCHAR Arguments[256];
    WCHAR Signer[128];
    WCHAR Sha256[65];
    ULONG SpaceMb;
    BOOL Msi;
    BOOL Present;
    BOOL Unattended;
    BOOL Selected;
    BOOL SelectionChanged;
    ULONG LanguageCount;
    LANGID Languages[8];
    BOOL SoftwareGraphics;
    DWORD Result;
    BOOL ProductsRemoved;
} OOBE_APP, *POOBE_APP;

typedef struct _OOBE_INPUT_PLAN
{
    WCHAR PrimaryProfile[96];
    WCHAR SecondaryProfile[96];
} OOBE_INPUT_PLAN, *POOBE_INPUT_PLAN;

typedef struct _SETUP_CHOICE
{
    WCHAR Id[96];
    WCHAR Name[128];
} SETUP_CHOICE, *PSETUP_CHOICE;

VOID
SelectOobeAppsForLanguage(
    _Inout_updates_(Count) POOBE_APP Apps,
    _In_ ULONG Count,
    _In_ LANGID LangId);

LANGID
ParseOobeTipLanguage(
    PCWSTR ChoiceId);

VOID
NormalizeOobeLayoutOrTip(
    LANGID UiLang,
    PCWSTR ChoiceId,
    PWSTR Profile,
    SIZE_T cchProfile);

VOID
BuildOobeInputPlan(
    LANGID UiLang,
    PCWSTR PrimaryChoice,
    PCWSTR SecondaryChoice,
    POOBE_INPUT_PLAN Plan);

BOOL
IsSoftwareGraphicsCleared(
    const OOBE_APP* Apps,
    ULONG Count);

BOOL
AreOobeAppsRivals(
    const OOBE_APP* First,
    const OOBE_APP* Second);

POOBE_APP
FindOobeAppSubstitute(
    POOBE_APP Apps,
    ULONG Count,
    const OOBE_APP* App);

POOBE_APP
FindOobeAppRequirement(
    POOBE_APP Apps,
    ULONG Count,
    const OOBE_APP* App);

ULONG
DropOobeAppsWithoutRequirement(
    POOBE_APP Apps,
    ULONG Count);

VOID
SelectOobeAppRequirements(
    POOBE_APP Apps,
    ULONG Count);

BOOL
IsOobeAppChosen(
    POOBE_APP Apps,
    ULONG Count,
    ULONG Index,
    BOOL UnattendedOnly);

BOOL
IsOobeAppRequirementMet(
    POOBE_APP Apps,
    ULONG Count,
    const OOBE_APP* App);

#endif
