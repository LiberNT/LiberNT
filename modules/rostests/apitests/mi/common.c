/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Helpers shared by the tests of the Management Infrastructure client
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "mitest.h"

typedef MI_Result (MI_MAIN_CALL *PFN_MI_INITIALIZE)(MI_Uint32, const MI_Char *, MI_Instance **, MI_Application *);

static
void
MiTestTake(MI_TEST_RESULT *Result, const MI_Instance *Instance, MI_Boolean More, MI_Result Code, const MI_Char *Error,
           const MI_Instance *Details)
{
    if (Instance)
    {
        Result->Count++;
        if (Result->Instance)
            Result->Instance->ft->Delete(Result->Instance);
        Result->Instance = NULL;
        Instance->ft->Clone(Instance, &Result->Instance);
    }
    if (More)
    {
        Result->WithMore++;
        return;
    }
    Result->Finals++;
    Result->LastHadInstance = Instance != NULL;
    Result->Result = Code;
    if (Error)
        lstrcpynW(Result->Error, Error, _countof(Result->Error));
    if (Details)
        Details->ft->Clone(Details, &Result->Details);
}

static
void
MI_CALL
MiTestCallback(MI_Operation *Operation, void *Context, const MI_Instance *Instance, MI_Boolean More, MI_Result Code,
               const MI_Char *Error, const MI_Instance *Details, MI_Result (MI_CALL *Acknowledge)(MI_Operation *))
{
    MI_TEST_RESULT *Result = Context;

    MiTestTake(Result, Instance, More, Code, Error, Details);
    if (!More)
        SetEvent(Result->Done);
}

BOOL
MiTestOpen(MI_Application *Application, MI_Session *Session)
{
    PFN_MI_INITIALIZE Initialize;

    memset(Application, 0, sizeof(*Application));
    memset(Session, 0, sizeof(*Session));
    Initialize = (PFN_MI_INITIALIZE)GetProcAddress(LoadLibraryW(L"mi.dll"), "MI_Application_InitializeV1");
    ok(Initialize != NULL, "No MI_Application_InitializeV1\n");
    if (!Initialize || Initialize(0, NULL, NULL, Application) != MI_RESULT_OK)
        return FALSE;
    ok_long(Application->ft->NewSession(Application, NULL, NULL, NULL, NULL, NULL, Session), MI_RESULT_OK);
    return Session->ft != NULL;
}

void
MiTestClose(MI_Application *Application, MI_Session *Session)
{
    ok_long(Session->ft->Close(Session, NULL, NULL), MI_RESULT_OK);
    ok_long(Application->ft->Close(Application), MI_RESULT_OK);
}

void
MiTestCallbacks(MI_TEST_RESULT *Result, MI_OperationCallbacks *Callbacks)
{
    memset(Result, 0, sizeof(*Result));
    memset(Callbacks, 0, sizeof(*Callbacks));
    Result->Done = CreateEventW(NULL, TRUE, FALSE, NULL);
    Callbacks->callbackContext = Result;
    Callbacks->instanceResult = MiTestCallback;
}

void
MiTestPull(MI_Operation *Operation, MI_TEST_RESULT *Result)
{
    const MI_Instance *Instance, *Details;
    MI_Boolean More = MI_TRUE;
    const MI_Char *Error;
    MI_Result Code;

    memset(Result, 0, sizeof(*Result));
    ok(Operation->ft != NULL, "No operation\n");
    while (Operation->ft && More)
    {
        Error = NULL;
        Details = NULL;
        if (Operation->ft->GetInstance(Operation, &Instance, &More, &Code, &Error, &Details) != MI_RESULT_OK)
        {
            ok(0, "GetInstance failed\n");
            break;
        }
        MiTestTake(Result, Instance, More, Code, Error, Details);
    }
    if (Operation->ft)
        ok_long(Operation->ft->Close(Operation), MI_RESULT_OK);
}

void
MiTestWait(MI_Operation *Operation, MI_TEST_RESULT *Result)
{
    ok_long(WaitForSingleObject(Result->Done, INFINITE), WAIT_OBJECT_0);
    if (Operation->ft)
        ok_long(Operation->ft->Close(Operation), MI_RESULT_OK);
    CloseHandle(Result->Done);
}

void
MiTestFree(MI_TEST_RESULT *Result)
{
    if (Result->Instance)
        Result->Instance->ft->Delete(Result->Instance);
    if (Result->Details)
        Result->Details->ft->Delete(Result->Details);
    Result->Instance = NULL;
    Result->Details = NULL;
}

static
BOOL
MiTestGet(const MI_Instance *Instance, const WCHAR *Name, MI_Type Expected, BOOL ExpectNull, MI_Value *Value)
{
    MI_Uint32 Flags = 0;
    MI_Type Type = MI_BOOLEAN;
    MI_Result Result;

    memset(Value, 0, sizeof(*Value));
    if (!Instance)
    {
        ok(0, "%ls: no instance\n", Name);
        return FALSE;
    }
    Result = Instance->ft->GetElement(Instance, Name, Value, &Type, &Flags, NULL);
    ok(Result == MI_RESULT_OK, "%ls: result %d\n", Name, Result);
    if (Result != MI_RESULT_OK)
        return FALSE;
    ok(Type == Expected, "%ls: type %d, expected %d\n", Name, Type, Expected);
    ok(!(Flags & MI_FLAG_NULL) == !ExpectNull, "%ls: flags %x\n", Name, Flags);
    return Type == Expected && !(Flags & MI_FLAG_NULL);
}

void
MiTestString(const MI_Instance *Instance, const WCHAR *Name, const WCHAR *Expected)
{
    MI_Value Value;

    if (MiTestGet(Instance, Name, MI_STRING, FALSE, &Value))
        ok(!wcscmp(Value.string, Expected), "%ls: '%ls', expected '%ls'\n", Name, Value.string, Expected);
}

void
MiTestNumber(const MI_Instance *Instance, const WCHAR *Name, MI_Type Type, MI_Uint64 Expected)
{
    MI_Value Value;
    MI_Uint64 Number;

    if (!MiTestGet(Instance, Name, Type, FALSE, &Value))
        return;
    Number = Type == MI_UINT16 ? Value.uint16 : Type == MI_UINT32 ? Value.uint32 : Value.uint64;
    ok(Number == Expected, "%ls: %I64u, expected %I64u\n", Name, Number, Expected);
}

void
MiTestNull(const MI_Instance *Instance, const WCHAR *Name, MI_Type Type)
{
    MI_Value Value;

    MiTestGet(Instance, Name, Type, TRUE, &Value);
}

void
MiTestClassName(const MI_Instance *Instance, const WCHAR *Expected)
{
    const MI_Char *Name = NULL;

    ok(Instance != NULL, "No instance of %ls\n", Expected);
    if (!Instance)
        return;
    ok_long(Instance->ft->GetClassName(Instance, &Name), MI_RESULT_OK);
    ok(Name && !_wcsicmp(Name, Expected), "Class '%ls', expected '%ls'\n", Name ? Name : L"", Expected);
}
