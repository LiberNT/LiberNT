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
#define FAILED(hr) ((hr) < 0)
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
static BOOL HasBattery, LoadFails;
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

/* As the notification area does, refuse to add an icon twice and to change or remove one that is not there */
struct CSysTray
{
    HRESULT Result = S_OK;
    bool Present = false;
    int LastCode = -1;
    unsigned Calls = 0;

    HRESULT NotifyIcon(int Code, UINT Id, HICON Icon, const wchar_t *Tip)
    {
        Calls++;
        LastCode = Code;
        if (Code != NIM_DELETE)
            CHECK(IsLive(Icon));
        if (Result != S_OK || Present == (Code == NIM_ADD))
            return E_FAIL;
        Present = Code != NIM_DELETE;
        Shown = Present ? Icon : NULL;
        return S_OK;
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
    if (LoadFails || ++Loaded >= MAX_ICONS)
        return NULL;
    Live[Loaded] = true;
    if (++LiveCount > PeakCount)
        PeakCount = LiveCount;
    return (HICON)(size_t)Loaded;
}

#include "power_icon_code.h"

static void TestFailedLoad()
{
    CSysTray Tray;
    HICON Previous;

    HasBattery = TRUE;
    LoadFails = TRUE;
    CHECK(FAILED(Power_Init(&Tray)) && Tray.Calls == 0);
    CHECK(FAILED(Power_Update(&Tray)) && Tray.Calls == 0 && LiveCount == 0);
    LoadFails = FALSE;
    CHECK(Power_Update(&Tray) == S_OK && Tray.LastCode == NIM_ADD && LiveCount == 1 && IsLive(Shown));

    Previous = Shown;
    Tray.Calls = 0;
    LoadFails = TRUE;
    CHECK(FAILED(Power_Update(&Tray)) && FAILED(Power_Init(&Tray)) && Tray.Calls == 0);
    CHECK(LiveCount == 1 && Shown == Previous && IsLive(Previous) && g_hIconBattery == Previous);
    LoadFails = FALSE;
    CHECK(Power_Update(&Tray) == S_OK && Tray.LastCode == NIM_MODIFY);
    CHECK(LiveCount == 1 && Shown != Previous && IsLive(Shown));

    LoadFails = TRUE;
    CHECK(Power_Shutdown(&Tray) == S_OK && LiveCount == 0 && !Tray.Present);
    LoadFails = FALSE;
}

static void TestRefused()
{
    CSysTray Tray;
    HICON Previous;

    HasBattery = TRUE;
    Tray.Result = E_FAIL;
    CHECK(FAILED(Power_Init(&Tray)) && Tray.LastCode == NIM_ADD);
    CHECK(FAILED(Power_Update(&Tray)) && Tray.LastCode == NIM_ADD);
    CHECK(LiveCount == 0);
    Tray.Result = S_OK;
    CHECK(Power_Update(&Tray) == S_OK && Tray.LastCode == NIM_ADD);
    CHECK(LiveCount == 1 && IsLive(Shown));

    Previous = Shown;
    Tray.Result = E_FAIL;
    CHECK(FAILED(Power_Update(&Tray)));
    CHECK(LiveCount == 1 && Shown == Previous && IsLive(Previous));
    Tray.Result = S_OK;
    CHECK(Power_Update(&Tray) == S_OK && Tray.LastCode == NIM_MODIFY);
    CHECK(LiveCount == 1 && Shown != Previous && IsLive(Shown));

    Previous = Shown;
    CHECK(Power_Init(&Tray) == S_OK && Shown != Previous);
    CHECK(Power_Update(&Tray) == S_OK && LiveCount == 1 && IsLive(Shown));

    Tray.Present = false;
    Shown = NULL;
    CHECK(Power_Update(&Tray) == S_OK && Tray.Present && LiveCount == 1 && IsLive(Shown));
    Tray.Present = false;
    Shown = NULL;
    CHECK(FAILED(Power_Shutdown(&Tray)) && LiveCount == 1);
    CHECK(Power_Init(&Tray) == S_OK && Tray.Present && LiveCount == 1 && IsLive(Shown));

    Previous = Shown;
    HasBattery = FALSE;
    Tray.Result = E_FAIL;
    CHECK(FAILED(Power_Update(&Tray)) && Tray.LastCode == NIM_DELETE);
    CHECK(LiveCount == 1 && Shown == Previous && IsLive(Previous));
    Tray.Calls = 0;
    Tray.Result = S_OK;
    CHECK(Power_Update(&Tray) == S_OK && Tray.Calls == 1 && Tray.LastCode == NIM_DELETE);
    CHECK(LiveCount == 0 && !Tray.Present);

    HasBattery = TRUE;
    CHECK(Power_Update(&Tray) == S_OK && Tray.LastCode == NIM_ADD);
    Tray.Result = E_FAIL;
    CHECK(FAILED(Power_Shutdown(&Tray)) && LiveCount == 1 && IsLive(Shown));
    Tray.Result = S_OK;
    CHECK(Power_Shutdown(&Tray) == S_OK && LiveCount == 0 && !Tray.Present);
}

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

    TestRefused();
    TestFailedLoad();

    CHECK(BadDestroys == 0);
    printf("%u checks, %u failures\n", Checks, Failures);
    return Failures != 0;
}
