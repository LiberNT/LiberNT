/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check keyboard image ownership at the LDEV teardown boundary
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <win32k.h>
#include <hostcheck.h>
#include "subsystems/win/win32k/user/ntuser/dcomposition.h"
#include "subsystems/win/win32k/user/ntuser/composition.h"
#include "drivers/wddm/wddm_bridge.h"

PMDEVOBJ gpmdev;
PPDEVOBJ gppdevDetached;
static int PrimaryRefs, OtherRefs;
static int Exclusive, Checked, Failed;

#define UserIsEnteredExclusive() Exclusive
#define UserEnterExclusive() do { HOST_CHECK(!Exclusive); Exclusive = 1; } while (0)
#define UserLeave() do { HOST_CHECK(Exclusive); Exclusive = 0; } while (0)
#define UserDeleteObject(handle, type) ((void)0)

static void
ReleaseImage(int *Refs)
{
    HOST_CHECK(Exclusive);
    HOST_CHECK(Refs == &PrimaryRefs || Refs == &OtherRefs);
    if (Refs != &PrimaryRefs && Refs != &OtherRefs)
        return;
    HOST_CHECK(*Refs > 1);
    --*Refs;
}

#define EngUnloadImage(image) ReleaseImage(image)
#include "subsystems/win/win32k/user/ntuser/kbdlayout.c"

static void
CheckImages(void)
{
    HOST_CHECK(!Exclusive);
    HOST_CHECK(!Checked);
    Checked = 1;
    Failed = gpkfList != NULL || PrimaryRefs != 1 || OtherRefs != 1;
    printf("primary=%d other=%d list=%s %s\n", PrimaryRefs, OtherRefs,
           gpkfList ? "nonempty" : "empty", Failed ? "FAIL" : "PASS");
}

#define FreeLDEVImpl() CheckImages()
#define UserBeginSessionsEnd()
#define IntReleaseSessionCursors()
#define IntReleaseInputDesktop()
#define DceEmptyCache()
#define GDIOBJ_vDeleteSessionObjects(type)
#define MDEVOBJ_vDestroy(dev)
#define PDEVOBJ_vRelease(dev)
#define EngpReleaseAllGraphicsDevices()
#define FreeDcImpl()
#define FreePaletteImpl()
#define FreeFontSupport()
#define IntCompositionUnload()
#define UserReleaseSessions()
#define IntWin32PowerManagementCleanup()
#define MsqFreeImpl()
#define GDIOBJ_vFreeHandleTable()
#define FreePDEVImpl()
#define FreeDeviceImpl()
#define WddmBridgeCleanup()
#define FreeSafeSemaphoreImpl()
#define FreeInputImpl()
#define FreeTimerImpl()
#define FreeSessionImpl()
#define UserDestroyGlobalHeap()

#include "subsystems/win/win32k/user/ntuser/main.c"

static void
OpenFile(PKBDFILE File, int *Refs)
{
    ++*Refs;
    File->hBase = Refs;
    File->pKbdTbl = (struct _KBDTABLES *)Refs;
    File->pkfNext = gpkfList;
    gpkfList = File;
}

enum Scenario { Empty, Fallback, Shared, Distinct, RemoveHead, RemoveMiddle };

static int
RunCase(enum Scenario Case, const char *Name)
{
    KBDFILE Base, Active, Other;

    /* Hold one reference per image, as required at entry to FreeLDEVImpl. */
    PrimaryRefs = OtherRefs = 1;
    gpkfList = NULL;
    Checked = 0;

    UserEnterExclusive();
    if (Case != Empty)
        OpenFile(&Base, &PrimaryRefs);
    if (Case != Empty && Case != Fallback)
        OpenFile(&Active, Case == Distinct ? &OtherRefs : &PrimaryRefs);
    if (Case == RemoveMiddle)
        OpenFile(&Other, &OtherRefs);
    if (Case == RemoveHead || Case == RemoveMiddle)
    {
        UnloadKbdFile(&Active);
        HOST_CHECK(PrimaryRefs == 2);
        HOST_CHECK(Case == RemoveHead ? gpkfList == &Base : gpkfList == &Other && Other.pkfNext == &Base);
    }
    UserLeave();

    printf("%s: ", Name);
    DriverUnload(NULL);
    HOST_CHECK(Checked);
    return Failed;
}

int
main(void)
{
    int Failures = 0;

    Failures += RunCase(Empty, "empty");
    Failures += RunCase(Fallback, "fallback");
    Failures += RunCase(Shared, "shared");
    Failures += RunCase(Distinct, "distinct");
    Failures += RunCase(RemoveHead, "explicit head");
    Failures += RunCase(RemoveMiddle, "explicit middle");
    HOST_CHECK(Failures == 0);
    return HOST_CHECK_DONE();
}
