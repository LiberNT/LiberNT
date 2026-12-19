/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The boot manager keeps starting a system in network update mode normally after unfinished starts
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "../../../bootloader/bootmgr/main.c"

#include <stdio.h>

static const char BootState[] = "Starts=2\r\n";
static const WCHAR *LoadOptions;
static int Failures;

#define CHECK(Condition) \
    do { if (!(Condition)) { printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #Condition); ++Failures; } } while (0)

BOOLEAN FwDebugEnabled;

PVOID FwReadBootFile(PCWSTR Path, PULONG Size)
{
    *Size = sizeof(BootState) - 1;
    return (PVOID)BootState;
}

VOID FwFreePages(PVOID Memory, SIZE_T Size)
{
}

BOOLEAN FwRewriteBootFile(PCWSTR Path, const VOID *Data, ULONG Size)
{
    return TRUE;
}

BOOLEAN FwWriteBootFile(PCWSTR Path, const VOID *Data, ULONG Size)
{
    return TRUE;
}

VOID FwPrint(PCWSTR Format, ...)
{
}

BOOLEAN BcdGetString(PBCD_OBJECT Object, ULONG Element, PWSTR Buffer, ULONG Chars)
{
    if (Element != BcdLibraryString_LoadOptionsString || !LoadOptions)
        return FALSE;
    wcsncpy(Buffer, LoadOptions, Chars);
    Buffer[Chars - 1] = UNICODE_NULL;
    return TRUE;
}

static ULONG
StartProfile(const WCHAR *Options)
{
    BM_ENTRY Entry;
    BM_STARTUP Startup, Recovery;
    PBM_STARTUP Chosen;

    RtlZeroMemory(&Entry, sizeof(Entry));
    RtlZeroMemory(&Startup, sizeof(Startup));
    wcsncpy(Entry.Id, BM_LIBERNT_ENTRY, RTL_NUMBER_OF(Entry.Id) - 1);
    LoadOptions = Options;
    Chosen = BmCountLiberNTStart(&Entry, &Startup, &Recovery);
    CHECK(Chosen->LastStartFailed);
    return Chosen->Profile;
}

int main(void)
{
    CHECK(StartProfile(L"DEBUG DEBUGPORT=NET LOCAL_BROADCAST=1") == BM_PROFILE_SAFE_MODE);
    CHECK(StartProfile(NULL) == BM_PROFILE_SAFE_MODE);
    CHECK(StartProfile(L"DEBUG DEBUGPORT=NET LOCAL_BROADCAST=1 HTTPSYNCURL=http://10.42.0.1/sync.tar") == 0);

    printf("%s: %d failures\n", __FILE__, Failures);
    return Failures != 0;
}
