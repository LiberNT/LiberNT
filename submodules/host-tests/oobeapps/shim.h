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
#include <wchar.h>

#define OOBE_APPLANG_HOST 1

#define _In_
#define _In_reads_(x)
#define _Inout_updates_(x)
#define TRUE 1
#define FALSE 0
#define MAX_PATH 260
#define ASSERT(x) assert(x)
#define ARRAYSIZE(a) (sizeof(a) / sizeof((a)[0]))

typedef void VOID;
typedef int BOOL;
typedef uint16_t LANGID;
typedef uint32_t ULONG, DWORD;
typedef wchar_t WCHAR;

typedef struct _OOBE_APP
{
    WCHAR Section[64];
    WCHAR ReplacedBy[64];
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
    BOOL SoftwareGraphics;
    DWORD Result;
    ULONG LanguageCount;
    LANGID Languages[8];
    BOOL ProductsRemoved;
} OOBE_APP, *POOBE_APP;

VOID
SelectOobeAppsForLanguage(
    POOBE_APP Apps,
    ULONG Count,
    LANGID LangId);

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

#endif
