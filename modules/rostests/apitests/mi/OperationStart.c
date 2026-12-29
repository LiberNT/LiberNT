/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests the notification that an operation has started
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "mitest.h"

#define CLOCK_QUERY \
    L"SELECT * FROM __InstanceModificationEvent WITHIN 1 WHERE TargetInstance ISA 'Win32_OperatingSystem'"

typedef enum _START_KIND
{
    StartQuery,
    StartEnumerate,
    StartGet,
    StartInvoke,
    StartGetClass,
    StartListClasses,
    StartSubscribe
} START_KIND;

static const struct
{
    const char *Name;
    START_KIND Kind;
    const WCHAR *NameSpace;
    const WCHAR *Text;
    BOOL Starts;
    MI_Result Result;
} Tests[] =
{
    { "query", StartQuery, L"root/cimv2", L"SELECT Name FROM Win32_ComputerSystem", TRUE, MI_RESULT_OK },
    { "query without rows", StartQuery, L"root/cimv2", L"SELECT * FROM Win32_Process WHERE Name='lntno'", TRUE,
      MI_RESULT_OK },
    { "query of a missing class", StartQuery, L"root/cimv2", L"SELECT * FROM LntNo", TRUE, MI_RESULT_INVALID_CLASS },
    { "query in a missing namespace", StartQuery, L"root/lntno", L"SELECT * FROM LntNo", FALSE,
      MI_RESULT_INVALID_NAMESPACE },
    { "enumerate", StartEnumerate, L"root/cimv2", L"Win32_ComputerSystem", TRUE, MI_RESULT_OK },
    { "get", StartGet, L"root/cimv2", L"Win32_Process", TRUE, MI_RESULT_OK },
    { "invoke", StartInvoke, L"root/cimv2", L"Win32_Process", TRUE, MI_RESULT_OK },
    { "class", StartGetClass, L"root/cimv2", L"Win32_Process", TRUE, MI_RESULT_OK },
    { "missing class", StartGetClass, L"root/cimv2", L"LntNo", TRUE, MI_RESULT_NOT_FOUND },
    { "class in a missing namespace", StartGetClass, L"root/lntno", L"LntNo", FALSE, MI_RESULT_INVALID_NAMESPACE },
    { "class list", StartListClasses, L"root/cimv2", L"Win32_LogicalDisk", TRUE, MI_RESULT_OK },
    { "subscription", StartSubscribe, L"root/cimv2", CLOCK_QUERY, TRUE, MI_RESULT_FAILED },
    { "subscription to a missing class", StartSubscribe, L"root/cimv2", L"SELECT * FROM LntNo", FALSE,
      MI_RESULT_INVALID_CLASS },
    { "subscription in a missing namespace", StartSubscribe, L"root/lntno", CLOCK_QUERY, FALSE,
      MI_RESULT_INVALID_NAMESPACE },
    { "subscription without a query", StartSubscribe, L"root/cimv2", L"no query", FALSE, MI_RESULT_FAILED }
};

typedef struct _START_CONTEXT
{
    HANDLE Ended;
    LONG Calls;
    LONG Starts;
    LONG Objects;
    BOOL Late;
    BOOL Subscription;
    MI_Result Result;
} START_CONTEXT;

static
VOID
Record(START_CONTEXT *Context, MI_Operation *Operation, const void *Object, MI_Boolean More, MI_Result Result)
{
    LONG Call = InterlockedIncrement(&Context->Calls);

    if (Object)
    {
        Context->Objects++;
        ok_long(Result, MI_RESULT_OK);
        if (Context->Subscription && Operation)
            ok_long(Operation->ft->Cancel(Operation, MI_REASON_NONE), MI_RESULT_OK);
    }
    else if (More)
    {
        Context->Starts++;
        ok_long(Result, MI_RESULT_OK);
        if (Call != 1)
            Context->Late = TRUE;
    }
    if (More)
        return;
    Context->Result = Result;
    if (Context->Ended)
        SetEvent(Context->Ended);
}

static
void
MI_CALL
InstanceCallback(MI_Operation *Operation, void *CallbackContext, const MI_Instance *Instance, MI_Boolean More,
                 MI_Result Result, const MI_Char *Error, const MI_Instance *Details,
                 MI_Result (MI_CALL *Acknowledge)(MI_Operation *))
{
    ok(!Acknowledge, "Acknowledge %p\n", Acknowledge);
    Record(CallbackContext, Operation, Instance, More, Result);
}

static
void
MI_CALL
ClassCallback(MI_Operation *Operation, void *CallbackContext, const MI_Class *Class, MI_Boolean More,
              MI_Result Result, const MI_Char *Error, const MI_Instance *Details,
              MI_Result (MI_CALL *Acknowledge)(MI_Operation *))
{
    ok(!Acknowledge, "Acknowledge %p\n", Acknowledge);
    Record(CallbackContext, Operation, Class, More, Result);
}

static
void
MI_CALL
EventCallback(MI_Operation *Operation, void *CallbackContext, const MI_Instance *Instance, const MI_Char *Bookmark,
              const MI_Char *MachineID, MI_Boolean More, MI_Result Result, const MI_Char *Error,
              const MI_Instance *Details, MI_Result (MI_CALL *Acknowledge)(MI_Operation *))
{
    ok(!Bookmark && !MachineID && !Acknowledge, "Bookmark %p, machine %p, acknowledge %p\n", Bookmark, MachineID,
       Acknowledge);
    Record(CallbackContext, Operation, Instance, More, Result);
}

static
VOID
Start(MI_Session *Session, ULONG Test, MI_Uint32 Flags, const MI_Instance *Key, MI_OperationCallbacks *Callbacks,
      MI_Operation *Operation)
{
    const WCHAR *NameSpace = Tests[Test].NameSpace;
    const WCHAR *Text = Tests[Test].Text;

    switch (Tests[Test].Kind)
    {
        case StartQuery:
            Session->ft->QueryInstances(Session, Flags, NULL, NameSpace, L"WQL", Text, Callbacks, Operation);
            break;
        case StartEnumerate:
            Session->ft->EnumerateInstances(Session, Flags, NULL, NameSpace, Text, MI_FALSE, Callbacks, Operation);
            break;
        case StartGet:
            Session->ft->GetInstance(Session, Flags, NULL, NameSpace, Key, Callbacks, Operation);
            break;
        case StartInvoke:
            Session->ft->Invoke(Session, Flags, NULL, NameSpace, Text, L"GetOwner", Key, NULL, Callbacks, Operation);
            break;
        case StartGetClass:
            Session->ft->GetClass(Session, Flags, NULL, NameSpace, Text, Callbacks, Operation);
            break;
        case StartListClasses:
            Session->ft->EnumerateClasses(Session, Flags, NULL, NameSpace, Text, MI_FALSE, Callbacks, Operation);
            break;
        case StartSubscribe:
            Session->ft->Subscribe(Session, Flags, NULL, NameSpace, L"WQL", Text, NULL, Callbacks, Operation);
            break;
    }
}

static
VOID
CheckContext(const START_CONTEXT *Context, ULONG Test, MI_Uint32 Flags)
{
    ok_long(Context->Starts, Flags && Tests[Test].Starts ? 1 : 0);
    ok(!Context->Late, "The start was not the first result\n");
    ok_long(Context->Result, Tests[Test].Result);
    if (Context->Subscription && Tests[Test].Starts)
        ok(Context->Objects > 0, "No event\n");
}

static
VOID
TestCallbacks(MI_Session *Session, ULONG Test, MI_Uint32 Flags, const MI_Instance *Key)
{
    MI_OperationCallbacks Callbacks;
    START_CONTEXT Context;
    MI_Operation Operation;

    memset(&Callbacks, 0, sizeof(Callbacks));
    memset(&Context, 0, sizeof(Context));
    Context.Ended = CreateEventW(NULL, TRUE, FALSE, NULL);
    Context.Subscription = Tests[Test].Kind == StartSubscribe;
    Callbacks.callbackContext = &Context;
    if (Context.Subscription)
        Callbacks.indicationResult = EventCallback;
    else if (Tests[Test].Kind == StartGetClass || Tests[Test].Kind == StartListClasses)
        Callbacks.classResult = ClassCallback;
    else
        Callbacks.instanceResult = InstanceCallback;
    Start(Session, Test, Flags, Key, &Callbacks, &Operation);
    ok_long(WaitForSingleObject(Context.Ended, INFINITE), WAIT_OBJECT_0);
    ok_long(Operation.ft->Close(&Operation), MI_RESULT_OK);
    CheckContext(&Context, Test, Flags);
    CloseHandle(Context.Ended);
}

static
VOID
TestResults(MI_Session *Session, ULONG Test, MI_Uint32 Flags, const MI_Instance *Key)
{
    const MI_Instance *Instance, *Details;
    const MI_Char *Bookmark, *Error, *MachineID;
    MI_Boolean More = MI_TRUE;
    const MI_Class *Class;
    const void *Object;
    START_CONTEXT Context;
    MI_Operation Operation;
    MI_Result Result, Status;

    memset(&Context, 0, sizeof(Context));
    Context.Subscription = Tests[Test].Kind == StartSubscribe;
    Start(Session, Test, Flags, Key, NULL, &Operation);
    while (More)
    {
        Instance = NULL;
        Class = NULL;
        Details = (const MI_Instance *)1;
        Error = L"unset";
        Result = MI_RESULT_FAILED;
        if (Context.Subscription)
            Status = Operation.ft->GetIndication(&Operation, &Instance, &Bookmark, &MachineID, &More, &Result, &Error,
                                                 &Details);
        else if (Tests[Test].Kind == StartGetClass || Tests[Test].Kind == StartListClasses)
            Status = Operation.ft->GetClass(&Operation, &Class, &More, &Result, &Error, &Details);
        else
            Status = Operation.ft->GetInstance(&Operation, &Instance, &More, &Result, &Error, &Details);
        ok_long(Status, MI_RESULT_OK);
        if (Status != MI_RESULT_OK)
            break;
        Object = Instance ? (const void *)Instance : (const void *)Class;
        if (More && !Object)
            ok(!Error && !Details, "The start has error %p, details %p\n", Error, Details);
        Record(&Context, &Operation, Object, More, Result);
    }
    ok_long(Operation.ft->Close(&Operation), MI_RESULT_OK);
    CheckContext(&Context, Test, Flags);
}

START_TEST(OperationStart)
{
    static const MI_Uint32 Flags[] = { 0, MI_OPERATIONFLAGS_REPORT_OPERATION_STARTED };
    MI_Application Application;
    MI_Instance *Key = NULL;
    WCHAR Handle[16];
    MI_Session Session;
    MI_Value Value;
    ULONG i, j;

    if (!MiTestOpen(&Application, &Session))
        return;
    swprintf(Handle, _countof(Handle), L"%lu", GetCurrentProcessId());
    ok_long(Application.ft->NewInstance(&Application, L"Win32_Process", NULL, &Key), MI_RESULT_OK);
    Value.string = Handle;
    ok_long(Key->ft->AddElement(Key, L"Handle", &Value, MI_STRING, MI_FLAG_KEY), MI_RESULT_OK);
    for (i = 0; i < _countof(Tests); i++)
    {
        for (j = 0; j < _countof(Flags); j++)
        {
            winetest_push_context("%s, flags %x", Tests[i].Name, Flags[j]);
            TestCallbacks(&Session, i, Flags[j], Key);
            winetest_pop_context();
            winetest_push_context("%s, flags %x, without callbacks", Tests[i].Name, Flags[j]);
            TestResults(&Session, i, Flags[j], Key);
            winetest_pop_context();
        }
    }
    Key->ft->Delete(Key);
    MiTestClose(&Application, &Session);
}
