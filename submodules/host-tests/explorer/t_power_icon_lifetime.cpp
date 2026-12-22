/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The battery status icon does not leak an icon handle on every poll
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdio.h>

#define STDMETHODCALLTYPE
#define _In_
#define TRUE 1
#define FALSE 0
#define S_OK 0
#define E_FAIL ((HRESULT)0x80004005)
#define NIM_ADD 0
#define NIM_MODIFY 1
#define NIM_DELETE 2
#define ID_ICON_POWER 1
#define TRACE(...) ((void)0)
#define MAX_ICONS 8192

typedef int BOOL, HRESULT;
typedef unsigned UINT;
typedef void *HINSTANCE;
typedef struct ICON *HICON;

static unsigned Checks, Failures;
#define CHECK(e) do { Checks++; if (!(e)) { Failures++; printf("%s:%d: check failed: %s\n", __FILE__, __LINE__, #e); } } while (0)

static bool Live[MAX_ICONS];
static unsigned Loaded, LiveCount, PeakCount, BadDestroys;
static BOOL HasBattery;
static HICON Shown;

static bool IsLive(HICON Icon)
{
    size_t Index = (size_t)Icon;

    return Index != 0 && Index < MAX_ICONS && Live[Index];
}

static BOOL DestroyIcon(HICON Icon)
{
    if (!IsLive(Icon) || Icon == Shown)
    {
        BadDestroys++;
        return FALSE;
    }
    Live[(size_t)Icon] = false;
    LiveCount--;
    return TRUE;
}

struct CSysTray
{
    HRESULT Result = S_OK;
    int LastCode = -1;
    unsigned Calls = 0;

    HRESULT NotifyIcon(int Code, UINT Id, HICON Icon, const wchar_t *Tip)
    {
        Calls++;
        LastCode = Code;
        if (Code != NIM_DELETE)
            CHECK(IsLive(Icon));
        if (Result == S_OK)
            Shown = (Code == NIM_DELETE) ? NULL : Icon;
        return Result;
    }
};

static HINSTANCE g_hInstance;
static const wchar_t *g_strTooltip = L"";
static HICON g_hIconBattery;
static BOOL g_bPowerIconShown;

static BOOL Power_HasBattery(void)
{
    return HasBattery;
}

static HICON DynamicLoadIcon(HINSTANCE Instance)
{
    if (++Loaded >= MAX_ICONS)
        return NULL;
    Live[Loaded] = true;
    if (++LiveCount > PeakCount)
        PeakCount = LiveCount;
    return (HICON)(size_t)Loaded;
}

#include "power_icon_code.h"

int main()
{
    CSysTray Tray;
    int Poll;

    HasBattery = TRUE;
    CHECK(Power_Init(&Tray) == S_OK && Tray.LastCode == NIM_ADD);
    for (Poll = 0; Poll < 4096; Poll++)
        Power_Update(&Tray);
    CHECK(Tray.LastCode == NIM_MODIFY);
    CHECK(LiveCount == 1 && PeakCount <= 2);
    CHECK(IsLive(g_hIconBattery) && Shown == g_hIconBattery);
    printf("after 4096 polls: %u icons, peak %u\n", LiveCount, PeakCount);

    HasBattery = FALSE;
    CHECK(Power_Update(&Tray) == S_OK && Tray.LastCode == NIM_DELETE);
    CHECK(LiveCount == 0 && Shown == NULL);
    Tray.Calls = 0;
    CHECK(Power_Update(&Tray) == S_OK && Tray.Calls == 0);
    HasBattery = TRUE;
    CHECK(Power_Update(&Tray) == S_OK && Tray.LastCode == NIM_ADD && LiveCount == 1);

    CHECK(Power_Shutdown(&Tray) == S_OK && Tray.LastCode == NIM_DELETE);
    CHECK(LiveCount == 0);
    Tray.Calls = 0;
    CHECK(Power_Shutdown(&Tray) == S_OK && Tray.Calls == 0);

    CHECK(BadDestroys == 0);
    printf("%u checks, %u failures\n", Checks, Failures);
    return Failures != 0;
}
