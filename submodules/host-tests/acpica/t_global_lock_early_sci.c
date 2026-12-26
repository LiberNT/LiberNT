/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The global lock handler finds its pending lock when the SCI arrives as the lock event is enabled
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdio.h>

#define __LIBERNT__ 1
#define TRUE 1
#define FALSE 0
#define AE_OK 0
#define AE_ERROR 1
#define AE_NO_MEMORY 4
#define AE_TIME 0x11
#define AE_NO_HARDWARE_RESPONSE 0x18
#define ACPI_EVENT_GLOBAL 1
#define ACPI_NUM_FIXED_EVENTS 5
#define ACPI_INTERRUPT_HANDLED 1
#define ACPI_FAILURE(Status) ((Status) != AE_OK)
#define ACPI_FUNCTION_TRACE(Name)
#define return_ACPI_STATUS(Status) return (Status)
#define ACPI_ERROR(Arguments)

typedef unsigned int UINT32;
typedef UINT32 ACPI_STATUS;
typedef unsigned char BOOLEAN;
typedef void *ACPI_SPINLOCK;
typedef UINT32 (*ACPI_EVENT_HANDLER)(void *Context);
typedef struct
{
    ACPI_EVENT_HANDLER Handler;
    void *Context;
} ACPI_FIXED_EVENT_HANDLER;

static BOOLEAN AcpiGbl_ReducedHardware, AcpiGbl_UseGlobalLock, AcpiGbl_GlobalLockPresent, AcpiGbl_GlobalLockPending;
static ACPI_SPINLOCK AcpiGbl_GlobalLockPendingLock;
static ACPI_FIXED_EVENT_HANDLER AcpiGbl_FixedEventHandlers[ACPI_NUM_FIXED_EVENTS];
static int LockStorage, Created, Deleted, Events, EventsWithoutLock, EventPending, Installs, Removals, BadDeletes;
static ACPI_STATUS InstallResult, CreateResult, MutexResult, DisableResult;
static BOOLEAN NoGlobalLock, ReducedHardware;
static const char *Case;
static int Checks, Failures;

static ACPI_STATUS AcpiOsCreateLock(ACPI_SPINLOCK *Lock)
{
    if (CreateResult != AE_OK)
        return CreateResult;
    *Lock = &LockStorage;
    Created++;
    return AE_OK;
}

static void AcpiOsDeleteLock(ACPI_SPINLOCK Lock)
{
    if (Lock == &LockStorage)
        Deleted++;
    else
        BadDeletes++;
}

static UINT32 AcpiEvGlobalLockHandler(void *Context)
{
    (void)Context;
    Events++;
    if (!AcpiGbl_GlobalLockPendingLock)
        EventsWithoutLock++;
    return ACPI_INTERRUPT_HANDLED;
}

static ACPI_STATUS AcpiInstallFixedEventHandler(UINT32 Event, ACPI_EVENT_HANDLER Handler, void *Context)
{
    Installs++;
    if (InstallResult != AE_OK)
        return InstallResult;
    AcpiGbl_FixedEventHandlers[Event].Handler = Handler;
    AcpiGbl_FixedEventHandlers[Event].Context = Context;
    if (EventPending)
        Handler(Context);
    return AE_OK;
}

static ACPI_STATUS AcpiRemoveFixedEventHandler(UINT32 Event, ACPI_EVENT_HANDLER Handler)
{
    (void)Handler;
    Removals++;
    if (MutexResult != AE_OK)
        return MutexResult;
    AcpiGbl_FixedEventHandlers[Event].Handler = NULL;
    AcpiGbl_FixedEventHandlers[Event].Context = NULL;
    return DisableResult;
}

#include "global_lock_code.h"

#define CHECK(x) Check((x), #x, __LINE__)

static void Check(int Passed, const char *What, int Line)
{
    Checks++;
    if (Passed)
        return;
    Failures++;
    printf("FAIL %s: %d: %s\n", Case, Line, What);
}

static void CheckRemoval(ACPI_STATUS Result)
{
    Removals = 0;
    DisableResult = Result;
    CHECK(AcpiEvRemoveGlobalLockHandler() == Result);
    CHECK(Removals == 1);
    CHECK(!AcpiGbl_FixedEventHandlers[ACPI_EVENT_GLOBAL].Handler);
    CHECK(Created == Deleted);
    CHECK(BadDeletes == 0);
    CHECK(AcpiGbl_GlobalLockPendingLock == NULL);
    CHECK(!AcpiGbl_GlobalLockPresent);
}

static ACPI_STATUS Run(const char *Name, ACPI_STATUS Result, int Pending, ACPI_STATUS Create)
{
    Case = Name;
    AcpiGbl_ReducedHardware = ReducedHardware;
    AcpiGbl_UseGlobalLock = !NoGlobalLock;
    AcpiGbl_GlobalLockPresent = FALSE;
    AcpiGbl_GlobalLockPending = TRUE;
    AcpiGbl_GlobalLockPendingLock = NULL;
    Created = Deleted = Events = EventsWithoutLock = Installs = Removals = BadDeletes = 0;
    InstallResult = Result;
    CreateResult = Create;
    AcpiGbl_FixedEventHandlers[ACPI_EVENT_GLOBAL].Handler = NULL;
    EventPending = Pending;
    return AcpiEvInitGlobalLockHandler();
}

int main(void)
{
    ACPI_STATUS Status;

    Status = Run("pending event", AE_OK, 1, AE_OK);
    CHECK(Status == AE_OK);
    CHECK(Events == 1);
    CHECK(EventsWithoutLock == 0);
    CHECK(AcpiGbl_GlobalLockPendingLock == &LockStorage);
    CHECK(AcpiGbl_GlobalLockPresent);
    CHECK(!AcpiGbl_GlobalLockPending);
    CheckRemoval(AE_OK);

    Status = Run("no pending event", AE_OK, 0, AE_OK);
    CHECK(Status == AE_OK);
    CHECK(Events == 0);
    CHECK(Created == 1);
    CHECK(Deleted == 0);
    CHECK(AcpiGbl_GlobalLockPendingLock == &LockStorage);
    CHECK(AcpiGbl_GlobalLockPresent);
    CheckRemoval(AE_OK);

    Status = Run("the event cannot be disabled", AE_OK, 0, AE_OK);
    CHECK(Status == AE_OK);
    CheckRemoval(AE_ERROR);

    Status = Run("no events mutex for the removal", AE_OK, 0, AE_OK);
    CHECK(Status == AE_OK);
    MutexResult = AE_TIME;
    CHECK(AcpiEvRemoveGlobalLockHandler() == AE_TIME);
    MutexResult = AE_OK;
    CHECK(AcpiGbl_FixedEventHandlers[ACPI_EVENT_GLOBAL].Handler == AcpiEvGlobalLockHandler);
    CHECK(AcpiGbl_GlobalLockPendingLock == &LockStorage);
    CHECK(Deleted == 0);
    CHECK(!AcpiGbl_GlobalLockPresent);
    AcpiEvGlobalLockHandler(NULL);
    CHECK(EventsWithoutLock == 0);
    CheckRemoval(AE_OK);

    Status = Run("no global lock hardware", AE_NO_HARDWARE_RESPONSE, 0, AE_OK);
    CHECK(Status == AE_OK);
    CHECK(!AcpiGbl_GlobalLockPresent);
    CHECK(Created == Deleted);
    CHECK(AcpiGbl_GlobalLockPendingLock == NULL);
    CheckRemoval(AE_OK);

    Status = Run("no memory for the pending lock", AE_OK, 1, AE_NO_MEMORY);
    CHECK(Status == AE_NO_MEMORY);
    CHECK(Installs == 0);
    CHECK(Events == 0);
    CHECK(Created == 0);
    CHECK(AcpiGbl_GlobalLockPendingLock == NULL);
    CHECK(!AcpiGbl_GlobalLockPresent);
    CHECK(AcpiGbl_GlobalLockPending);
    CheckRemoval(AE_OK);

    Status = Run("handler installation fails", AE_ERROR, 1, AE_OK);
    CHECK(Status == AE_ERROR);
    CHECK(Installs == 1);
    CHECK(Events == 0);
    CHECK(Created == 1);
    CHECK(Deleted == 1);
    CHECK(AcpiGbl_GlobalLockPendingLock == NULL);
    CHECK(!AcpiGbl_GlobalLockPresent);
    CheckRemoval(AE_OK);

    ReducedHardware = TRUE;
    Status = Run("reduced hardware", AE_OK, 1, AE_OK);
    CHECK(Status == AE_OK);
    CHECK(Installs == 0);
    CHECK(Created == 0);
    CheckRemoval(AE_OK);
    ReducedHardware = FALSE;

    NoGlobalLock = TRUE;
    Status = Run("global lock not used", AE_OK, 1, AE_OK);
    CHECK(Status == AE_OK);
    CHECK(Installs == 0);
    CHECK(Created == 0);
    CheckRemoval(AE_OK);

    printf("%d checks, %d failed\n", Checks, Failures);
    return Failures != 0;
}
