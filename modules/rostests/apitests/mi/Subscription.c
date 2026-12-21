/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests subscribing to events
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "mitest.h"

#define CLOCK_QUERY \
    L"SELECT * FROM __InstanceModificationEvent WITHIN 1 WHERE TargetInstance ISA 'Win32_OperatingSystem'"

typedef struct _EVENT_CONTEXT
{
    HANDLE Arrived;
    HANDLE Ended;
    LONG Events;
    LONG Endings;
    MI_Result Result;
    MI_Uint32 Status;
    WCHAR Error[128];
} EVENT_CONTEXT;

static const struct
{
    const char *Name;
    const WCHAR *NameSpace;
    const WCHAR *Language;
    const WCHAR *Query;
    MI_Result Result;
    MI_Uint32 Status;
    const WCHAR *Error;
} Failures[] =
{
    { "no query", L"root/cimv2", L"WQL", L"this is no query", MI_RESULT_FAILED, 0x80041058, L"Unparsable query. " },
    { "no event class", L"root/cimv2", L"WQL", L"SELECT * FROM Win32_Process", MI_RESULT_FAILED, 0x80041059,
      L"Class is not an event class. " },
    { "missing class", L"root/cimv2", L"WQL", L"SELECT * FROM Win32_NoSuch", MI_RESULT_INVALID_CLASS, 0x80041010,
      L"Invalid class " },
    { "no interval", L"root/cimv2", L"WQL",
      L"SELECT * FROM __InstanceCreationEvent WHERE TargetInstance ISA 'Win32_Process'", MI_RESULT_FAILED, 0x80042002,
      L"'WITHIN' clause must be used in this query due to lack of event providers " },
    { "other language", L"root/cimv2", L"CQL", CLOCK_QUERY, MI_RESULT_NOT_SUPPORTED, 0x8004100c, L"Not supported " },
    { "missing namespace", L"root/nosuch", L"WQL", CLOCK_QUERY, MI_RESULT_INVALID_NAMESPACE, 0x8004100e,
      L"Invalid namespace " },
    { "null query", L"root/cimv2", L"WQL", NULL, MI_RESULT_INVALID_PARAMETER, 0, L"" }
};

static
VOID
CheckEvent(const MI_Instance *Event)
{
    const MI_Char *Name = NULL;
    MI_Value Value, Clock;
    MI_Class *Class = NULL;
    MI_Uint32 Flags = 0;
    MI_Type Type = MI_BOOLEAN;

    MiTestClassName(Event, L"__InstanceModificationEvent");
    ok_long(Event->ft->GetClass(Event, &Class), MI_RESULT_OK);
    if (Class)
    {
        ok_long(Class->ft->GetClassName(Class, &Name), MI_RESULT_OK);
        ok(Name && !wcscmp(Name, L"__InstanceModificationEvent"), "Class name %ls\n", Name ? Name : L"(null)");
        Class->ft->Delete(Class);
    }
    memset(&Value, 0, sizeof(Value));
    ok_long(Event->ft->GetElement(Event, L"TargetInstance", &Value, &Type, &Flags, NULL), MI_RESULT_OK);
    ok_long(Type, MI_INSTANCE);
    ok(!(Flags & MI_FLAG_NULL), "TargetInstance has flags %x\n", Flags);
    if (Type != MI_INSTANCE || (Flags & MI_FLAG_NULL))
        return;
    MiTestClassName(Value.instance, L"Win32_OperatingSystem");
    ok_long(Value.instance->ft->GetElement(Value.instance, L"LocalDateTime", &Clock, &Type, &Flags, NULL),
            MI_RESULT_OK);
    ok_long(Type, MI_DATETIME);
    ok(!(Flags & MI_FLAG_NULL), "LocalDateTime has flags %x\n", Flags);
    ok_long(Event->ft->GetElement(Event, L"PreviousInstance", &Value, &Type, &Flags, NULL), MI_RESULT_OK);
    ok(Type == MI_INSTANCE && !(Flags & MI_FLAG_NULL), "PreviousInstance has type %d, flags %x\n", Type, Flags);
}

static
void
MI_CALL
EventCallback(MI_Operation *Operation, void *CallbackContext, const MI_Instance *Instance, const MI_Char *Bookmark,
              const MI_Char *MachineID, MI_Boolean More, MI_Result Result, const MI_Char *Error,
              const MI_Instance *Details, MI_Result (MI_CALL *Acknowledge)(MI_Operation *))
{
    EVENT_CONTEXT *Context = CallbackContext;

    ok(!Bookmark && !MachineID && !Acknowledge, "Bookmark %p, machine %p, acknowledge %p\n", Bookmark, MachineID,
       Acknowledge);
    if (More)
    {
        ok(Instance != NULL, "No event\n");
        ok_long(Result, MI_RESULT_OK);
        if (InterlockedIncrement(&Context->Events) == 1 && Instance)
            CheckEvent(Instance);
        SetEvent(Context->Arrived);
        return;
    }
    ok(!Instance, "The end has an event\n");
    Context->Result = Result;
    if (Error)
        lstrcpynW(Context->Error, Error, _countof(Context->Error));
    if (Details)
    {
        MI_Value Value;

        MiTestClassName(Details, L"MSFT_WmiError");
        ok_long(Details->ft->GetElement(Details, L"error_Code", &Value, NULL, NULL, NULL), MI_RESULT_OK);
        Context->Status = Value.uint32;
    }
    ok_long(InterlockedIncrement(&Context->Endings), 1);
    SetEvent(Context->Ended);
}

static
VOID
Subscribe(MI_Session *Session, const WCHAR *NameSpace, const WCHAR *Language, const WCHAR *Query,
          EVENT_CONTEXT *Context, MI_Operation *Operation)
{
    MI_OperationCallbacks Callbacks;

    memset(Context, 0, sizeof(*Context));
    memset(&Callbacks, 0, sizeof(Callbacks));
    Context->Arrived = CreateEventW(NULL, TRUE, FALSE, NULL);
    Context->Ended = CreateEventW(NULL, TRUE, FALSE, NULL);
    Callbacks.callbackContext = Context;
    Callbacks.indicationResult = EventCallback;
    Session->ft->Subscribe(Session, 0, NULL, NameSpace, Language, Query, NULL, &Callbacks, Operation);
    ok(Operation->ft != NULL, "No operation\n");
}

static
VOID
Finish(EVENT_CONTEXT *Context, MI_Operation *Operation)
{
    if (Operation->ft)
        ok_long(Operation->ft->Close(Operation), MI_RESULT_OK);
    ok_long(Context->Endings, 1);
    CloseHandle(Context->Arrived);
    CloseHandle(Context->Ended);
}

START_TEST(Subscription)
{
    MI_Application Application;
    EVENT_CONTEXT Context;
    MI_Operation Operation;
    MI_Session Session;
    HANDLE Handles[2];
    ULONG i;

    if (!MiTestOpen(&Application, &Session))
        return;
    for (i = 0; i < _countof(Failures); i++)
    {
        winetest_push_context("%s", Failures[i].Name);
        Subscribe(&Session, Failures[i].NameSpace, Failures[i].Language, Failures[i].Query, &Context, &Operation);
        ok_long(WaitForSingleObject(Context.Ended, INFINITE), WAIT_OBJECT_0);
        ok_long(Context.Result, Failures[i].Result);
        ok_long(Context.Status, Failures[i].Status);
        ok_wstr(Context.Error, Failures[i].Error);
        ok_long(Context.Events, 0);
        Finish(&Context, &Operation);
        winetest_pop_context();
    }

    Subscribe(&Session, L"root/cimv2", L"WQL", CLOCK_QUERY, &Context, &Operation);
    Handles[0] = Context.Arrived;
    Handles[1] = Context.Ended;
    ok_long(WaitForMultipleObjects(2, Handles, FALSE, INFINITE), WAIT_OBJECT_0);
    if (Operation.ft)
        ok_long(Operation.ft->Cancel(&Operation, MI_REASON_NONE), MI_RESULT_OK);
    ok_long(WaitForSingleObject(Context.Ended, INFINITE), WAIT_OBJECT_0);
    ok_long(Context.Result, MI_RESULT_FAILED);
    ok_long(Context.Status, 0x80041032);
    ok_wstr(Context.Error, L"Call cancelled ");
    Finish(&Context, &Operation);
    MiTestClose(&Application, &Session);
}
