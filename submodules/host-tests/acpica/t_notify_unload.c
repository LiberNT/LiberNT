/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Unload of a table succeeds with a Notify on one of its devices still queued, which is then dropped
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <acpi.h>
#include <accommon.h>
#include <acnamesp.h>
#include <stdio.h>
#include <string.h>
#include <pthread.h>
#include "notify_unload_aml.h"
#include "wdsa_aml.h"
#include "hostosl.h"

static unsigned Checks, Failures;
static const char *Scenario;
#define CHECK(e, ...) do { Checks++; if (!(e)) { Failures++; printf("%s:%d: [%s] check failed: %s: ", __FILE__, __LINE__, Scenario, #e); printf(__VA_ARGS__); putchar('\n'); } } while (0)

#define MAX_NOTIFIES 8
static ACPI_HANDLE Notified[MAX_NOTIFIES];
static UINT32 NotifiedCount;
static const char *UnloadInHandler;
static ACPI_STATUS UnloadInHandlerStatus;

/* Threaded scenario: the method's thread, the notify's thread and the test meet only at these flags */
static pthread_mutex_t Gate = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t GateChanged = PTHREAD_COND_INITIALIZER;
static int Threaded, HandlerRunning, HandlerRelease, UnloadWaiting, MethodDone;
static _Thread_local int IsMethodThread;
static pthread_t DispatchThread, MethodThread;
static ACPI_OSD_EXEC_CALLBACK DispatchFunction;
static void *DispatchContext;
static ACPI_STATUS MethodStatus, HandlerStaStatus;
static UINT64 HandlerSta;

static void Raise(int *Flag)
{
    pthread_mutex_lock(&Gate);
    *Flag = 1;
    pthread_cond_broadcast(&GateChanged);
    pthread_mutex_unlock(&Gate);
}

static void WaitFor(int *Flag)
{
    pthread_mutex_lock(&Gate);
    while (!*Flag)
        pthread_cond_wait(&GateChanged, &Gate);
    pthread_mutex_unlock(&Gate);
}

static unsigned UnloadEvents;

static ACPI_STATUS TableEvent(UINT32 Event, void *Table, void *Context)
{
    if (Event == ACPI_TABLE_EVENT_UNLOAD)
        UnloadEvents++;
    return AE_OK;
}

static void SystemNotify(ACPI_HANDLE Node, UINT32 Value, void *Context)
{
    if (NotifiedCount < MAX_NOTIFIES)
        Notified[NotifiedCount] = Node;
    NotifiedCount++;
    if (UnloadInHandler != NULL)
    {
        UnloadInHandlerStatus = AcpiEvaluateObject(NULL, (ACPI_STRING)UnloadInHandler, NULL, NULL);
        UnloadInHandler = NULL;
    }
    if (Threaded)
    {
        ACPI_OBJECT Result;
        ACPI_BUFFER Buffer = { sizeof(Result), &Result };

        Raise(&HandlerRunning);
        WaitFor(&HandlerRelease);
        HandlerStaStatus = AcpiEvaluateObjectTyped(Node, "_STA", NULL, &Buffer, ACPI_TYPE_INTEGER);
        if (ACPI_SUCCESS(HandlerStaStatus))
            HandlerSta = Result.Integer.Value;
    }
}

static void *DispatchMain(void *Unused)
{
    DispatchFunction(DispatchContext);
    return NULL;
}

/* AcpiOsExecute of the method's thread: run the notify on a thread of its own, as a work item would, and let the
   method go on only once the handler runs */
static void RunOnThread(ACPI_OSD_EXEC_CALLBACK Function, void *Context)
{
    HostOslExecuteHook = NULL;
    DispatchFunction = Function;
    DispatchContext = Context;
    pthread_create(&DispatchThread, NULL, DispatchMain, NULL);
    WaitFor(&HandlerRunning);
}

static void OnWait(ACPI_SEMAPHORE Handle)
{
    if (IsMethodThread)
        Raise(&UnloadWaiting);
}

static void *MethodMain(void *Method)
{
    IsMethodThread = 1;
    MethodStatus = AcpiEvaluateObject(NULL, (ACPI_STRING)Method, NULL, NULL);
    Raise(&MethodDone);
    return NULL;
}

static ACPI_HANDLE HandleOf(const char *Path)
{
    ACPI_HANDLE Result = NULL;

    if (ACPI_FAILURE(AcpiGetHandle(NULL, (ACPI_STRING)Path, &Result)))
        return NULL;
    return Result;
}

static UINT64 Ddbh(void)
{
    ACPI_OBJECT Result;
    ACPI_BUFFER Buffer = { sizeof(Result), &Result };

    if (ACPI_FAILURE(AcpiEvaluateObjectTyped(NULL, "\\_SB.I2C1.DDBH", NULL, &Buffer, ACPI_TYPE_INTEGER)))
        return ~0ULL;
    return Result.Integer.Value;
}

static ACPI_STATUS Run(const char *Method)
{
    NotifiedCount = 0;
    memset(Notified, 0, sizeof(Notified));
    return AcpiEvaluateObject(NULL, (ACPI_STRING)Method, NULL, NULL);
}

static UINT32 SavedOwnerMask[ACPI_NUM_OWNERID_MASKS];

/* CYCL runs three methods, each taking an owner ID, before its LoadTable: leave three free IDs, then Owner */
static void SteerOwnerIds(ACPI_OWNER_ID Owner)
{
    ACPI_OWNER_ID Free[3], Id;
    UINT32 Count = 0;

    for (Id = Owner + 1; Id < ACPI_OWNER_ID_MAX && Count < 3; Id++)
    {
        if (!(SavedOwnerMask[(Id - 1) / 32] & ((UINT32)1 << ((Id - 1) % 32))))
            Free[Count++] = Id;
    }
    CHECK(Count == 3, "no three free owner IDs above %u", Owner);
    if (Count != 3)
        return;
    memset(AcpiGbl_OwnerIdMask, 0xFF, sizeof(AcpiGbl_OwnerIdMask));
    for (Count = 0; Count < 3; Count++)
        AcpiGbl_OwnerIdMask[(Free[Count] - 1) / 32] &= ~((UINT32)1 << ((Free[Count] - 1) % 32));
    AcpiGbl_OwnerIdMask[(Owner - 1) / 32] &= ~((UINT32)1 << ((Owner - 1) % 32));
    AcpiGbl_LastOwnerIdIndex = (UINT8)((Free[0] - 1) / 32);
    AcpiGbl_NextOwnerIdOffset = (UINT8)((Free[0] - 1) % 32);
}

static void CheckNoNotifyInFlight(void)
{
    UINT32 Owner;

    for (Owner = 0; Owner < ACPI_NOTIFY_COUNT_MAX_OWNER; Owner++)
    {
        CHECK(AcpiGbl_NotifyExecuteCount[Owner] == 0, "owner %u: %u notifies counted as running", Owner,
              AcpiGbl_NotifyExecuteCount[Owner]);
        CHECK(!AcpiGbl_NotifyUnloading[Owner], "owner %u left gated", Owner);
    }
}

int main(void)
{
    ACPI_HANDLE I2c1, OldAcmu, Acmu;
    UINT64 OldDdbh;
    ACPI_OBJECT Arg;
    ACPI_OBJECT_LIST Args = { 1, &Arg };
    ACPI_OWNER_ID OldOwner, OldOwnerOfFirst;
    int Waited;
    unsigned Events;
    ACPI_STATUS Status;

    setvbuf(stdout, NULL, _IONBF, 0);
    Scenario = "setup";
    HostOslBuildTables(NotifyUnloadAml, WdsaAml);
    CHECK(AcpiInitializeSubsystem() == AE_OK, "subsystem");
    CHECK(AcpiInitializeTables(NULL, 4, FALSE) == AE_OK, "tables");
    CHECK(AcpiLoadTables() == AE_OK, "loading the table");
    CHECK(AcpiInitializeObjects(ACPI_FULL_INITIALIZATION) == AE_OK, "objects");
    CHECK(AcpiInstallNotifyHandler(ACPI_ROOT_OBJECT, ACPI_SYSTEM_NOTIFY, SystemNotify, NULL) == AE_OK, "notify handler");
    CHECK(AcpiInstallTableHandler(TableEvent, NULL) == AE_OK, "table handler");
    I2c1 = HandleOf("\\_SB.I2C1");
    CHECK(I2c1 != NULL, "no I2C1");
    if (Failures != 0)
        return 1;

    Scenario = "attach";
    Status = Run("\\_SB.I2C1.LATB");
    CHECK(Status == AE_OK, "LATB: %s", AcpiFormatException(Status));
    OldAcmu = HandleOf("\\_SB.I2C1.ACMU");
    CHECK(OldAcmu != NULL && Ddbh() != 0, "WDSA not loaded");
    HostOslRunQueued();
    CHECK(NotifiedCount == 1 && Notified[0] == OldAcmu, "%u notifies, expected one on ACMU", NotifiedCount);
    CheckNoNotifyInFlight();

    Scenario = "Notify then Unload, as the Surface RT's UATB";
    OldDdbh = Ddbh();
    OldOwnerOfFirst = OldAcmu != NULL ? ((ACPI_NAMESPACE_NODE *)OldAcmu)->OwnerId : 0;
    Status = Run("\\_SB.I2C1.UATB");
    CHECK(Status == AE_OK, "UATB: %s", AcpiFormatException(Status));
    CHECK(Ddbh() == 0, "DDBH %llu left set: the method stopped at the Unload", (unsigned long long)Ddbh());
    CHECK(HandleOf("\\_SB.I2C1.ACMU") == NULL, "ACMU still in the namespace");
    HostOslRunQueued();
    CHECK(NotifiedCount == 0, "%u notifies delivered on a node of the unloaded table", NotifiedCount);
    CheckNoNotifyInFlight();

    Scenario = "attach after the detach";
    Status = Run("\\_SB.I2C1.LATB");
    CHECK(Status == AE_OK, "LATB: %s", AcpiFormatException(Status));
    Acmu = HandleOf("\\_SB.I2C1.ACMU");
    CHECK(Acmu != NULL, "WDSA not loaded again");
    HostOslRunQueued();
    CHECK(NotifiedCount == 1 && Notified[0] == Acmu, "%u notifies, expected one on the new ACMU", NotifiedCount);
    CheckNoNotifyInFlight();

    Scenario = "Unload of the Integer of a table unloaded since";
    CHECK(Acmu == NULL || OldAcmu == NULL || ((ACPI_NAMESPACE_NODE *)Acmu)->OwnerId != OldOwnerOfFirst,
          "the reload reused owner %u: the stale Integer names it again", OldOwnerOfFirst);
    Arg.Type = ACPI_TYPE_INTEGER;
    Arg.Integer.Value = OldDdbh;
    Status = AcpiEvaluateObject(NULL, "\\_SB.I2C1.UARG", &Args, NULL);
    CHECK(Status == AE_AML_OPERAND_VALUE, "UARG(%llx): %s", (unsigned long long)OldDdbh, AcpiFormatException(Status));
    CHECK(Acmu != NULL && HandleOf("\\_SB.I2C1.ACMU") == Acmu && Ddbh() != 0, "WDSA unloaded by a stale Integer");
    CheckNoNotifyInFlight();

    Scenario = "Unload of an Integer no LoadTable returned";
    Status = Run("\\_SB.I2C1.UBAD");
    CHECK(Status == AE_AML_OPERAND_VALUE, "UBAD: %s", AcpiFormatException(Status));
    CHECK(Acmu != NULL && HandleOf("\\_SB.I2C1.ACMU") == Acmu && Ddbh() != 0, "WDSA unloaded by a stray Integer");
    HostOslRunQueued();
    CHECK(NotifiedCount == 0, "%u notifies", NotifiedCount);
    CheckNoNotifyInFlight();

    Scenario = "Unload and LoadTable again in one method";
    OldOwner = Acmu != NULL ? ((ACPI_NAMESPACE_NODE *)Acmu)->OwnerId : 0;
    memcpy(SavedOwnerMask, AcpiGbl_OwnerIdMask, sizeof(SavedOwnerMask));
    SteerOwnerIds(OldOwner);
    Status = Run("\\_SB.I2C1.CYCL");
    memcpy(AcpiGbl_OwnerIdMask, SavedOwnerMask, sizeof(SavedOwnerMask));
    CHECK(Status == AE_OK, "CYCL: %s", AcpiFormatException(Status));
    Acmu = HandleOf("\\_SB.I2C1.ACMU");
    CHECK(Acmu != NULL && Ddbh() != 0, "WDSA not loaded again");
    CHECK(Acmu == NULL || ((ACPI_NAMESPACE_NODE *)Acmu)->OwnerId == OldOwner,
          "the new table got owner %u, not %u: owner reuse not covered", Acmu ? ((ACPI_NAMESPACE_NODE *)Acmu)->OwnerId : 0,
          OldOwner);
    HostOslRunQueued();
    CHECK(NotifiedCount == 1 && Notified[0] == Acmu, "%u notifies, expected only the one on the reloaded ACMU",
          NotifiedCount);
    CheckNoNotifyInFlight();

    Scenario = "Unload keeps the notifies of other tables";
    Status = Run("\\_SB.I2C1.BOTH");
    CHECK(Status == AE_OK, "BOTH: %s", AcpiFormatException(Status));
    CHECK(Ddbh() == 0 && HandleOf("\\_SB.I2C1.ACMU") == NULL, "WDSA not unloaded");
    HostOslRunQueued();
    CHECK(NotifiedCount == 1 && Notified[0] == I2c1, "%u notifies, expected only the one on I2C1", NotifiedCount);
    CheckNoNotifyInFlight();

    Scenario = "Unload waits for a handler of the table running on another thread";
    Status = Run("\\_SB.I2C1.LDTB");
    CHECK(Status == AE_OK, "LDTB: %s", AcpiFormatException(Status));
    OldAcmu = HandleOf("\\_SB.I2C1.ACMU");
    CHECK(OldAcmu != NULL && Ddbh() != 0, "WDSA not loaded");
    NotifiedCount = 0;
    Threaded = 1;
    HostOslExecuteHook = RunOnThread;
    HostOslWaitHook = OnWait;
    pthread_create(&MethodThread, NULL, MethodMain, "\\_SB.I2C1.UATB");
    pthread_mutex_lock(&Gate);
    while (!UnloadWaiting && !MethodDone)
        pthread_cond_wait(&GateChanged, &Gate);
    Waited = UnloadWaiting && !MethodDone;
    pthread_mutex_unlock(&Gate);
    Raise(&HandlerRelease);
    pthread_join(MethodThread, NULL);
    if (HandlerRunning)
        pthread_join(DispatchThread, NULL);
    HostOslWaitHook = NULL;
    HostOslExecuteHook = NULL;
    Threaded = 0;
    CHECK(HandlerRunning, "the notify never ran");
    CHECK(Waited, "UATB returned (%s) while the handler still ran: Unload did not wait for it", AcpiFormatException(MethodStatus));
    CHECK(MethodStatus == AE_OK, "UATB: %s", AcpiFormatException(MethodStatus));
    CHECK(Ddbh() == 0 && HandleOf("\\_SB.I2C1.ACMU") == NULL, "WDSA not unloaded");
    CHECK(NotifiedCount == 1 && Notified[0] == OldAcmu, "%u notifies, expected one on ACMU", NotifiedCount);
    CHECK(HandlerStaStatus == AE_OK && HandlerSta == 0x0F, "the handler could not use its device while Unload waited: %s",
          AcpiFormatException(HandlerStaStatus));
    CheckNoNotifyInFlight();

    Scenario = "Unload while a notify handler of the table runs";
    Status = Run("\\_SB.I2C1.LDTB");
    CHECK(Status == AE_OK, "LDTB: %s", AcpiFormatException(Status));
    Acmu = HandleOf("\\_SB.I2C1.ACMU");
    Status = Run("\\_SB.I2C1.NACM");
    CHECK(Status == AE_OK, "NACM: %s", AcpiFormatException(Status));
    UnloadInHandler = "\\_SB.I2C1.ULTB";
    UnloadInHandlerStatus = AE_OK;
    Events = UnloadEvents;
    HostOslRunQueued();
    CHECK(NotifiedCount == 1 && Notified[0] == Acmu, "%u notifies, expected one on ACMU", NotifiedCount);
    CHECK(UnloadInHandlerStatus == AE_ABORT_METHOD, "Unload under a running handler: %s",
          AcpiFormatException(UnloadInHandlerStatus));
    CHECK(Acmu != NULL && HandleOf("\\_SB.I2C1.ACMU") == Acmu && Ddbh() != 0, "the table went away under its handler");
    CHECK(UnloadEvents == Events, "the refused Unload reported the table unloaded");
    CheckNoNotifyInFlight();

    Scenario = "Unload from a handler of another table's notify";
    Status = Run("\\_SB.I2C1.NI2C");
    CHECK(Status == AE_OK, "NI2C: %s", AcpiFormatException(Status));
    UnloadInHandler = "\\_SB.I2C1.ULTB";
    UnloadInHandlerStatus = AE_OK;
    Events = UnloadEvents;
    HostOslRunQueued();
    CHECK(NotifiedCount == 1 && Notified[0] == I2c1, "%u notifies, expected one on I2C1", NotifiedCount);
    CHECK(UnloadInHandlerStatus == AE_ABORT_METHOD, "Unload from a notify handler: %s", AcpiFormatException(UnloadInHandlerStatus));
    CHECK(Acmu != NULL && HandleOf("\\_SB.I2C1.ACMU") == Acmu && Ddbh() != 0, "WDSA unloaded from a notify handler");
    CHECK(UnloadEvents == Events, "the refused Unload reported the table unloaded");
    CheckNoNotifyInFlight();

    Scenario = "Unload from a handler of a predefined scope's notify";
    Status = Run("\\_SB.I2C1.NSBX");
    CHECK(Status == AE_OK, "NSBX: %s", AcpiFormatException(Status));
    UnloadInHandler = "\\_SB.I2C1.ULTB";
    UnloadInHandlerStatus = AE_OK;
    HostOslRunQueued();
    CHECK(NotifiedCount == 1 && Notified[0] == HandleOf("\\_SB"), "%u notifies, expected one on \\_SB", NotifiedCount);
    CHECK(UnloadInHandlerStatus == AE_ABORT_METHOD, "Unload from a notify handler: %s", AcpiFormatException(UnloadInHandlerStatus));
    CHECK(Acmu != NULL && HandleOf("\\_SB.I2C1.ACMU") == Acmu && Ddbh() != 0, "WDSA unloaded from a notify handler");
    CheckNoNotifyInFlight();

    Scenario = "Unload once the handler returned";
    Status = Run("\\_SB.I2C1.ULTB");
    CHECK(Status == AE_OK, "ULTB: %s", AcpiFormatException(Status));
    CHECK(Ddbh() == 0 && HandleOf("\\_SB.I2C1.ACMU") == NULL, "WDSA not unloaded");
    CheckNoNotifyInFlight();

    Scenario = "Unload of an Integer with owner 0";
    Arg.Type = ACPI_TYPE_INTEGER;
    Arg.Integer.Value = OldDdbh & 0xFFFF;
    Status = AcpiEvaluateObject(NULL, "\\_SB.I2C1.UARG", &Args, NULL);
    CHECK(Status == AE_AML_OPERAND_VALUE, "UARG(%llx): %s", (unsigned long long)Arg.Integer.Value, AcpiFormatException(Status));

    Scenario = "Unload of an Integer naming the DSDT";
    Arg.Integer.Value = ((UINT64)AcpiGbl_RootTableList.Tables[AcpiGbl_DsdtIndex].OwnerId << 16) | (AcpiGbl_DsdtIndex + 1);
    Status = AcpiEvaluateObject(NULL, "\\_SB.I2C1.UARG", &Args, NULL);
    CHECK(Status == AE_AML_OPERAND_VALUE, "UARG(%llx): %s", (unsigned long long)Arg.Integer.Value, AcpiFormatException(Status));
    CHECK(HandleOf("\\_SB.I2C1") == I2c1, "the DSDT was unloaded");

    CHECK(AcpiTerminate() == AE_OK, "terminate");
    printf("%u checks, %u failures\n", Checks, Failures);
    return Failures != 0;
}
