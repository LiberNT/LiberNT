/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check keyboard image ownership at the LDEV teardown boundary
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdio.h>
#include <stdlib.h>

#define VOID void
#define NTAPI
#define IN
#define _In_
#define _Function_class_(x)
#define PDRIVER_OBJECT void *
#define ASSERT(x) do { if (!(x)) { fprintf(stderr, "Failed: %s\n", #x); exit(1); } } while (0)
#define NT_ASSERT ASSERT

typedef struct _KBDFILE
{
    struct _KBDFILE *pkfNext;
    int *hBase;
    void *pKbdTbl;
} KBDFILE, *PKBDFILE;

static PKBDFILE gpkfList;
static int PrimaryRefs, OtherRefs;
static int Exclusive, Checked, Failed;

#define UserIsEnteredExclusive() Exclusive
#define UserEnterExclusive() do { ASSERT(!Exclusive); Exclusive = 1; } while (0)
#define UserLeave() do { ASSERT(Exclusive); Exclusive = 0; } while (0)
#define UserDeleteObject(handle, type) ((void)0)

static void
EngUnloadImage(int *Refs)
{
    ASSERT(Exclusive);
    ASSERT(Refs == &PrimaryRefs || Refs == &OtherRefs);
    ASSERT(*Refs > 1);
    --*Refs;
}

#include "keyboard_files.h"

static void
FreeLDEVImpl(void)
{
    ASSERT(!Exclusive);
    ASSERT(!Checked);
    Checked = 1;
    Failed = gpkfList != NULL || PrimaryRefs != 1 || OtherRefs != 1;
    printf("primary=%d other=%d list=%s %s\n", PrimaryRefs, OtherRefs,
           gpkfList ? "nonempty" : "empty", Failed ? "FAIL" : "PASS");
}

static void *gpmdev, *gppdevDetached, *gpsi;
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

#include "keyboard_driver.h"

static void
OpenFile(PKBDFILE File, int *Refs)
{
    ++*Refs;
    File->hBase = Refs;
    File->pKbdTbl = Refs;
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
        ASSERT(PrimaryRefs == 2);
        ASSERT(Case == RemoveHead ? gpkfList == &Base : gpkfList == &Other && Other.pkfNext == &Base);
    }
    UserLeave();

    printf("%s: ", Name);
    DriverUnload(NULL);
    ASSERT(Checked);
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
    return Failures;
}
