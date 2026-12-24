/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests reading and listing classes with the Management Infrastructure client
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "mitest.h"

#define KEY_FLAGS (MI_FLAG_TOSUBCLASS | MI_FLAG_DISABLEOVERRIDE)

static MI_Application Application;
static MI_Session Session;

typedef struct _CLASS_CALLBACK
{
    LONG Calls;
    LONG Classes;
    MI_Boolean More;
    MI_Result Result;
    BOOL Details;
    HANDLE Done;
} CLASS_CALLBACK;

static
void
MI_CALL
OnClass(MI_Operation *Operation, void *Context, const MI_Class *Class, MI_Boolean More, MI_Result Result,
        const MI_Char *Error, const MI_Instance *Details, MI_Result (MI_CALL *Acknowledge)(MI_Operation *))
{
    CLASS_CALLBACK *Callback = Context;

    Callback->Calls++;
    if (Class)
        Callback->Classes++;
    Callback->More = More;
    Callback->Result = Result;
    Callback->Details = Details != NULL;
    if (!More)
        SetEvent(Callback->Done);
}

static
MI_Class *
ReadClass(const WCHAR *NameSpace, const WCHAR *Name, MI_Result Expected, BOOL Details)
{
    MI_Operation Operation = { 0 };
    const MI_Class *Class = NULL;
    const MI_Instance *Detail = NULL;
    const MI_Char *Error = NULL;
    MI_Boolean More = MI_TRUE;
    MI_Result Result = 99;
    MI_Class *Copy = NULL;

    Session.ft->GetClass(&Session, 0, NULL, NameSpace, Name, NULL, &Operation);
    ok(Operation.ft != NULL, "%ls: no operation\n", Name);
    if (!Operation.ft)
        return NULL;
    ok_long(Operation.ft->GetClass(&Operation, &Class, &More, &Result, &Error, &Detail), MI_RESULT_OK);
    ok(Result == Expected, "%ls: result %d, expected %d\n", Name, Result, Expected);
    ok(More == MI_FALSE, "%ls: more results\n", Name);
    ok((Class != NULL) == (Expected == MI_RESULT_OK), "%ls: class %p\n", Name, Class);
    ok((Detail != NULL) == Details, "%ls: details %p\n", Name, Detail);
    if (Class)
        ok_long(Class->ft->Clone(Class, &Copy), MI_RESULT_OK);
    ok_long(Operation.ft->Close(&Operation), MI_RESULT_OK);
    return Copy;
}

static
void
CheckClassName(const MI_Class *Class, const WCHAR *Expected)
{
    const MI_Char *Name = NULL;

    ok_long(Class->ft->GetClassName(Class, &Name), MI_RESULT_OK);
    ok(Name && !wcscmp(Name, Expected), "class name %ls, expected %ls\n", Name ? Name : L"-", Expected);
}

static
void
CheckElement(const MI_Class *Class, const WCHAR *Name, MI_Type Type, BOOL Key)
{
    MI_Uint32 Flags = 0, Index = ~0u, Again = 0, QualifierFlags = 0, Position;
    MI_Boolean Exists = MI_TRUE;
    MI_QualifierSet Set = { 0 };
    MI_Type Found = 99;
    const MI_Char *Text = NULL;
    MI_Char *Reference = NULL;
    MI_Value Value;
    MI_Result Result;

    Result = Class->ft->GetElement(Class, Name, &Value, &Exists, &Found, &Reference, &Set, &Flags, &Index);
    ok(Result == MI_RESULT_OK, "%ls: GetElement returned %d\n", Name, Result);
    if (Result != MI_RESULT_OK)
        return;
    ok(Found == Type, "%ls: type %d, expected %d\n", Name, Found, Type);
    ok(!Exists, "%ls: has a value\n", Name);
    ok(Reference == NULL, "%ls: reference class %ls\n", Name, Reference);
    ok(Flags == (MI_FLAG_PROPERTY | MI_FLAG_NULL | MI_FLAG_READONLY | (Key ? MI_FLAG_KEY : 0)), "%ls: flags 0x%x\n",
       Name, Flags);
    Result = Class->ft->GetElementAt(Class, Index, &Text, &Value, &Exists, &Found, &Reference, &Set, &Again);
    ok(Result == MI_RESULT_OK, "%ls: GetElementAt returned %d\n", Name, Result);
    ok(Text && !_wcsicmp(Text, Name), "%ls: element %u is %ls\n", Name, Index, Text ? Text : L"-");
    ok(Again == Flags, "%ls: flags 0x%x and 0x%x\n", Name, Flags, Again);
    ok(Set.ft != NULL, "%ls: no qualifiers\n", Name);
    if (!Set.ft)
        return;
    Result = Set.ft->GetQualifier(&Set, L"key", &Found, &QualifierFlags, &Value, &Position);
    ok(Result == (Key ? MI_RESULT_OK : MI_RESULT_NOT_FOUND), "%ls: GetQualifier returned %d\n", Name, Result);
    if (Key && Result == MI_RESULT_OK)
    {
        ok(Found == MI_BOOLEAN && Value.boolean, "%ls: key has type %d value %d\n", Name, Found, Value.boolean);
        ok(QualifierFlags == KEY_FLAGS, "%ls: key has flags 0x%x\n", Name, QualifierFlags);
    }
    Result = Set.ft->GetQualifier(&Set, L"CIMTYPE", &Found, &QualifierFlags, &Value, &Position);
    ok(Result == MI_RESULT_NOT_FOUND, "%ls: CIMTYPE is listed, result %d\n", Name, Result);
    ok_long(Set.ft->GetQualifierCount(&Set, &Position), MI_RESULT_OK);
    Result = Set.ft->GetQualifierAt(&Set, Position, &Text, &Found, &QualifierFlags, &Value);
    ok(Result == MI_RESULT_NOT_FOUND, "%ls: the qualifier past the end returned %d\n", Name, Result);
}

static
void
CheckParameter(const MI_Class *Class, const WCHAR *Method, const WCHAR *Name, MI_Type Type, const WCHAR *Direction,
               MI_Sint32 Id)
{
    MI_ParameterSet Parameters = { 0 };
    MI_QualifierSet Set = { 0 };
    MI_Uint32 Flags, Index;
    const MI_Char *Other = !_wcsicmp(Direction, L"in") ? L"out" : L"in";
    MI_Char *Reference = NULL;
    MI_Type Found = 99;
    MI_Value Value;
    MI_Result Result;

    Result = Class->ft->GetMethod(Class, Method, NULL, &Parameters, NULL);
    ok(Result == MI_RESULT_OK, "%ls: GetMethod returned %d\n", Method, Result);
    if (Result != MI_RESULT_OK || !Parameters.ft)
        return;
    Result = Parameters.ft->GetParameter(&Parameters, Name, &Found, &Reference, &Set, &Index);
    ok(Result == MI_RESULT_OK, "%ls %ls: GetParameter returned %d\n", Method, Name, Result);
    if (Result != MI_RESULT_OK || !Set.ft)
        return;
    ok(Found == Type, "%ls %ls: type %d, expected %d\n", Method, Name, Found, Type);
    ok(Set.ft->GetQualifier(&Set, Direction, &Found, &Flags, &Value, &Index) == MI_RESULT_OK, "%ls %ls: is not %ls\n",
       Method, Name, Direction);
    ok(Set.ft->GetQualifier(&Set, Other, &Found, &Flags, &Value, &Index) == MI_RESULT_NOT_FOUND, "%ls %ls: is %ls\n",
       Method, Name, Other);
    Result = Set.ft->GetQualifier(&Set, L"ID", &Found, &Flags, &Value, &Index);
    ok(Result == MI_RESULT_OK && Found == MI_SINT32 && Value.sint32 == Id, "%ls %ls: ID result %d type %d value %d\n",
       Method, Name, Result, Found, Result == MI_RESULT_OK ? Value.sint32 : -1);
}

static
void
CheckMethods(const MI_Class *Class)
{
    MI_ParameterSet Parameters = { 0 };
    MI_QualifierSet Set = { 0 };
    MI_Uint32 Count = 0, Index;
    const MI_Char *Name;
    MI_Type Type = 99;
    MI_Result Result;

    ok_long(Class->ft->GetMethodCount(Class, &Count), MI_RESULT_OK);
    ok(Count >= 4, "%u methods\n", Count);
    Result = Class->ft->GetMethodAt(Class, Count, &Name, &Set, &Parameters);
    ok(Result == MI_RESULT_METHOD_NOT_FOUND, "the method past the end returned %d\n", Result);
    Result = Class->ft->GetMethod(Class, L"NoSuchMethod", &Set, &Parameters, &Index);
    ok(Result == MI_RESULT_METHOD_NOT_FOUND, "a missing method returned %d\n", Result);
    Result = Class->ft->GetMethod(Class, L"create", &Set, &Parameters, &Index);
    ok(Result == MI_RESULT_OK, "GetMethod returned %d\n", Result);
    if (Result != MI_RESULT_OK)
        return;
    ok_long(Class->ft->GetMethodAt(Class, Index, &Name, &Set, &Parameters), MI_RESULT_OK);
    ok(!wcscmp(Name, L"Create"), "method name %ls\n", Name);
    ok_long(Parameters.ft->GetMethodReturnType(&Parameters, &Type, &Set), MI_RESULT_OK);
    ok_long(Type, MI_UINT32);
    ok_long(Parameters.ft->GetParameterCount(&Parameters, &Count), MI_RESULT_OK);
    ok_long(Count, 4);
    Result = Parameters.ft->GetParameterAt(&Parameters, Count, &Name, &Type, NULL, &Set);
    ok(Result == MI_RESULT_NOT_FOUND, "the parameter past the end returned %d\n", Result);
    Result = Parameters.ft->GetParameter(&Parameters, L"ReturnValue", &Type, NULL, &Set, &Index);
    ok(Result == MI_RESULT_NOT_FOUND, "ReturnValue as parameter returned %d\n", Result);
    CheckParameter(Class, L"Create", L"CommandLine", MI_STRING, L"in", 0);
    CheckParameter(Class, L"Create", L"CurrentDirectory", MI_STRING, L"in", 1);
    CheckParameter(Class, L"Create", L"ProcessStartupInformation", MI_INSTANCE, L"in", 2);
    CheckParameter(Class, L"Create", L"ProcessId", MI_UINT32, L"out", 3);
    CheckParameter(Class, L"GetOwner", L"User", MI_STRING, L"out", 0);
    CheckParameter(Class, L"GetOwner", L"Domain", MI_STRING, L"out", 1);
    CheckParameter(Class, L"Terminate", L"Reason", MI_UINT32, L"in", 0);
}

static
void
TestProcessClass(void)
{
    MI_Class *Class = ReadClass(L"root/cimv2", L"Win32_Process", MI_RESULT_OK, FALSE);
    const MI_Char *Text = NULL;
    MI_Uint32 Count = 0;
    MI_Result Result;

    if (!Class)
        return;
    CheckClassName(Class, L"Win32_Process");
    ok_long(Class->ft->GetNameSpace(Class, &Text), MI_RESULT_OK);
    ok(Text && !_wcsicmp(Text, L"root/cimv2"), "namespace %ls\n", Text ? Text : L"-");
    ok_long(Class->ft->GetServerName(Class, &Text), MI_RESULT_OK);
    ok(Text && *Text, "no server name\n");
    CheckElement(Class, L"Handle", MI_STRING, TRUE);
    CheckElement(Class, L"Name", MI_STRING, FALSE);
    CheckElement(Class, L"ProcessId", MI_UINT32, FALSE);
    CheckElement(Class, L"CreationDate", MI_DATETIME, FALSE);
    CheckElement(Class, L"workingsetsize", MI_UINT64, FALSE);
    ok_long(Class->ft->GetElementCount(Class, &Count), MI_RESULT_OK);
    Result = Class->ft->GetElementAt(Class, Count, &Text, NULL, NULL, NULL, NULL, NULL, NULL);
    ok(Result == MI_RESULT_NO_SUCH_PROPERTY, "the element past the end returned %d\n", Result);
    Result = Class->ft->GetElement(Class, L"NoSuchElement", NULL, NULL, NULL, NULL, NULL, NULL, NULL);
    ok(Result == MI_RESULT_NO_SUCH_PROPERTY, "a missing element returned %d\n", Result);
    CheckMethods(Class);
    ok_long(Class->ft->Delete(Class), MI_RESULT_OK);
}

static
void
TestParents(void)
{
    static const WCHAR *const Chain[] =
    {
        L"__InstanceCreationEvent", L"__InstanceOperationEvent", L"__Event", L"__IndicationRelated", L"__SystemClass"
    };
    MI_Class *Class = ReadClass(L"root/cimv2", Chain[0], MI_RESULT_OK, FALSE), *Parent;
    const MI_Char *Name;
    MI_Result Result;
    ULONG i;

    for (i = 0; Class && i < ARRAYSIZE(Chain); i++)
    {
        BOOL Last = i + 1 == ARRAYSIZE(Chain);

        CheckClassName(Class, Chain[i]);
        Name = NULL;
        Result = Class->ft->GetParentClassName(Class, &Name);
        ok(Result == (Last ? MI_RESULT_INVALID_SUPERCLASS : MI_RESULT_OK), "%ls: GetParentClassName returned %d\n",
           Chain[i], Result);
        ok(Last ? Name == NULL : Name && !wcscmp(Name, Chain[i + 1]), "%ls: parent %ls\n", Chain[i],
           Name ? Name : L"-");
        Parent = NULL;
        Result = Class->ft->GetParentClass(Class, &Parent);
        ok(Result == (Last ? MI_RESULT_INVALID_SUPERCLASS : MI_RESULT_OK), "%ls: GetParentClass returned %d\n",
           Chain[i], Result);
        ok_long(Class->ft->Delete(Class), MI_RESULT_OK);
        Class = Parent;
    }
}

static
LONG
CountClasses(const WCHAR *Parent, const WCHAR *Name, MI_Result Expected, LONG *Total)
{
    MI_Operation Operation = { 0 };
    const MI_Class *Class;
    const MI_Char *Text;
    MI_Boolean More = MI_TRUE;
    MI_Result Result = 99;
    LONG Found = 0;

    *Total = 0;
    Session.ft->EnumerateClasses(&Session, 0, NULL, L"root/cimv2", Parent, MI_FALSE, NULL, &Operation);
    while (More && Operation.ft)
    {
        Class = NULL;
        if (Operation.ft->GetClass(&Operation, &Class, &More, &Result, NULL, NULL) != MI_RESULT_OK)
            break;
        if (!Class)
            continue;
        ++*Total;
        if (Class->ft->GetClassName(Class, &Text) == MI_RESULT_OK && !wcscmp(Text, Name))
            Found++;
    }
    ok(Result == Expected, "%ls: result %d, expected %d\n", Parent ? Parent : L"-", Result, Expected);
    ok(More == MI_FALSE, "%ls: not finished\n", Parent ? Parent : L"-");
    if (Operation.ft)
        ok_long(Operation.ft->Close(&Operation), MI_RESULT_OK);
    return Found;
}

static
void
TestEnumerate(void)
{
    LONG All, Total;

    ok_long(CountClasses(NULL, L"Win32_Process", MI_RESULT_OK, &All), 1);
    ok(All > 40, "%ld classes\n", All);
    ok_long(CountClasses(L"", L"__Event", MI_RESULT_OK, &Total), 1);
    ok_long(Total, All);
    ok_long(CountClasses(L"__Event", L"__InstanceCreationEvent", MI_RESULT_OK, &Total), 1);
    ok(Total < All, "%ld events, %ld classes\n", Total, All);
    ok_long(CountClasses(L"Win32_Process", L"Win32_Process", MI_RESULT_OK, &Total), 0);
    ok_long(Total, 0);
    ok_long(CountClasses(L"LiberNT_NoSuchClass", L"", MI_RESULT_INVALID_CLASS, &Total), 0);
    ok_long(Total, 0);
}

static
void
TestCallback(const WCHAR *Name, MI_Result Expected)
{
    CLASS_CALLBACK Callback = { 0 };
    MI_OperationCallbacks Callbacks = { 0 };
    MI_Operation Operation = { 0 };
    LONG Classes = Expected == MI_RESULT_OK;

    Callback.Done = CreateEventW(NULL, TRUE, FALSE, NULL);
    Callbacks.callbackContext = &Callback;
    Callbacks.classResult = OnClass;
    Session.ft->GetClass(&Session, 0, NULL, L"root/cimv2", Name, &Callbacks, &Operation);
    WaitForSingleObject(Callback.Done, INFINITE);
    ok_long(Operation.ft->Close(&Operation), MI_RESULT_OK);
    ok_long(Callback.Calls, 1);
    ok_long(Callback.Classes, Classes);
    ok_long(Callback.More, MI_FALSE);
    ok_long(Callback.Result, Expected);
    ok_long(Callback.Details, Expected != MI_RESULT_OK);
    CloseHandle(Callback.Done);
}

static
void
TestInstanceClass(void)
{
    MI_Operation Operation = { 0 };
    const MI_Instance *Instance = NULL;
    MI_Class *Class = NULL;
    MI_Boolean More;
    MI_Result Result;

    Session.ft->EnumerateInstances(&Session, 0, NULL, L"root/cimv2", L"Win32_OperatingSystem", MI_FALSE, NULL,
                                   &Operation);
    ok_long(Operation.ft->GetInstance(&Operation, &Instance, &More, &Result, NULL, NULL), MI_RESULT_OK);
    ok(Instance != NULL, "no instance, result %d\n", Result);
    if (Instance)
    {
        ok_long(Instance->ft->GetClass(Instance, &Class), MI_RESULT_OK);
        if (Class)
        {
            CheckClassName(Class, L"Win32_OperatingSystem");
            CheckElement(Class, L"Version", MI_STRING, FALSE);
            ok_long(Class->ft->Delete(Class), MI_RESULT_OK);
        }
    }
    ok_long(Operation.ft->Close(&Operation), MI_RESULT_OK);
}

static
void
TestPartialInstance(void)
{
    MI_Operation Operation = { 0 };
    MI_TEST_RESULT Read = { 0 };
    MI_Class *Class = NULL;

    Session.ft->QueryInstances(&Session, 0, NULL, L"root/cimv2", L"WQL", L"SELECT Caption FROM Win32_OperatingSystem",
                               NULL, &Operation);
    MiTestPull(&Operation, &Read);
    ok(Read.Instance != NULL, "no instance, result %d\n", Read.Result);
    if (Read.Instance)
    {
        ok_long(Read.Instance->ft->GetClass(Read.Instance, &Class), MI_RESULT_OK);
        if (Class)
        {
            CheckClassName(Class, L"Win32_OperatingSystem");
            CheckElement(Class, L"Version", MI_STRING, FALSE);
            ok_long(Class->ft->Delete(Class), MI_RESULT_OK);
        }
    }
    MiTestFree(&Read);
}

START_TEST(ClassInfo)
{
    if (!MiTestOpen(&Application, &Session))
        return;
    TestProcessClass();
    TestParents();
    ReadClass(L"root/cimv2", L"LiberNT_NoSuchClass", MI_RESULT_NOT_FOUND, TRUE);
    ReadClass(L"root/cimv2", NULL, MI_RESULT_INVALID_PARAMETER, FALSE);
    ReadClass(L"root/cimv2", L"", MI_RESULT_INVALID_PARAMETER, FALSE);
    ReadClass(NULL, L"Win32_Process", MI_RESULT_INVALID_PARAMETER, FALSE);
    ReadClass(L"root/libernt_none", L"Win32_Process", MI_RESULT_INVALID_NAMESPACE, TRUE);
    TestEnumerate();
    TestCallback(L"Win32_BIOS", MI_RESULT_OK);
    TestCallback(L"LiberNT_NoSuchClass", MI_RESULT_NOT_FOUND);
    TestInstanceClass();
    TestPartialInstance();
    MiTestClose(&Application, &Session);
}
