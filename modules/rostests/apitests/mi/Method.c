/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests calling the methods of classes and instances
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "mitest.h"

#define REG_KEY L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion"

static MI_Application Application;
static MI_Session Session;

static
MI_Instance *
NewInstance(const WCHAR *ClassName)
{
    MI_Instance *Instance = NULL;

    ok_long(Application.ft->NewInstance(&Application, ClassName, NULL, &Instance), MI_RESULT_OK);
    return Instance;
}

static
VOID
AddString(MI_Instance *Instance, const WCHAR *Name, const WCHAR *Text, MI_Uint32 Flags)
{
    MI_Value Value;

    Value.string = (MI_Char *)Text;
    ok_long(Instance->ft->AddElement(Instance, Name, &Value, MI_STRING, Flags), MI_RESULT_OK);
}

static
VOID
AddNumber(MI_Instance *Instance, const WCHAR *Name, MI_Type Type, MI_Uint32 Number)
{
    MI_Value Value;

    memset(&Value, 0, sizeof(Value));
    Value.uint32 = Number;
    ok_long(Instance->ft->AddElement(Instance, Name, &Value, Type, 0), MI_RESULT_OK);
}

static
VOID
Call(const WCHAR *NameSpace, const WCHAR *ClassName, const WCHAR *Method, const MI_Instance *Object,
     MI_Instance *Arguments, MI_TEST_RESULT *Result)
{
    MI_Operation Operation;

    memset(&Operation, 0, sizeof(Operation));
    Session.ft->Invoke(&Session, 0, NULL, NameSpace, ClassName, Method, Object, Arguments, NULL, &Operation);
    MiTestPull(&Operation, Result);
    ok_long(Result->Finals, 1);
    if (Arguments)
        ok_long(Arguments->ft->Delete(Arguments), MI_RESULT_OK);
}

static
VOID
CheckFailure(const WCHAR *ClassName, const WCHAR *Method, MI_Instance *Arguments, MI_Result Expected,
             MI_Uint32 Status, const WCHAR *Error, const WCHAR *Message)
{
    MI_TEST_RESULT Result;

    Call(L"root/cimv2", ClassName, Method, NULL, Arguments, &Result);
    ok_long(Result.Result, Expected);
    ok_long(Result.Count, 0);
    ok_wstr(Result.Error, Error);
    MiTestClassName(Result.Details, L"MSFT_WmiError");
    MiTestString(Result.Details, L"Message", Message);
    MiTestNumber(Result.Details, L"error_Code", MI_UINT32, Status);
    MiTestFree(&Result);
}

static
VOID
TestCreate(VOID)
{
    WCHAR System[MAX_PATH], Command[MAX_PATH + 16];
    MI_Instance *Arguments;
    MI_TEST_RESULT Result;
    HANDLE Process;
    MI_Value Value;

    GetSystemDirectoryW(System, _countof(System));
    _snwprintf(Command, _countof(Command), L"%ls\\cmd.exe /c pause", System);
    Arguments = NewInstance(L"__Parameters");
    AddString(Arguments, L"CommandLine", Command, 0);
    Call(L"root/cimv2", L"Win32_Process", L"Create", NULL, Arguments, &Result);
    ok_long(Result.Result, MI_RESULT_OK);
    ok_long(Result.Count, 1);
    ok(Result.LastHadInstance, "The result came without its instance\n");
    MiTestClassName(Result.Instance, L"__PARAMETERS");
    MiTestNumber(Result.Instance, L"ReturnValue", MI_UINT32, 0);
    if (Result.Instance && Result.Instance->ft->GetElement(Result.Instance, L"ProcessId", &Value, NULL, NULL, NULL) ==
                               MI_RESULT_OK)
    {
        Process = OpenProcess(PROCESS_TERMINATE, FALSE, Value.uint32);
        ok(Process != NULL, "No process %u\n", Value.uint32);
        TerminateProcess(Process, 0);
        CloseHandle(Process);
    }
    MiTestFree(&Result);

    Arguments = NewInstance(L"__Parameters");
    AddString(Arguments, L"CommandLine", L"C:\\no such program.exe", 0);
    Call(L"root/cimv2", L"win32_process", L"CREATE", NULL, Arguments, &Result);
    ok_long(Result.Result, MI_RESULT_OK);
    MiTestNumber(Result.Instance, L"ReturnValue", MI_UINT32, 9);
    MiTestNull(Result.Instance, L"ProcessId", MI_UINT32);
    MiTestFree(&Result);
}

static
VOID
TestInstanceMethod(const WCHAR *ClassName)
{
    WCHAR User[256], Handle[16];
    DWORD Length = _countof(User);
    MI_TEST_RESULT Result;
    MI_Instance *Process;

    ok(GetUserNameW(User, &Length), "GetUserNameW failed, error %lu\n", GetLastError());
    _snwprintf(Handle, _countof(Handle), L"%lu", GetCurrentProcessId());
    Process = NewInstance(L"Win32_Process");
    AddString(Process, L"Caption", L"not a key", 0);
    AddString(Process, L"Handle", Handle, MI_FLAG_KEY);
    Call(L"root/cimv2", ClassName, L"GetOwner", Process, NULL, &Result);
    ok_long(Result.Result, MI_RESULT_OK);
    MiTestNumber(Result.Instance, L"ReturnValue", MI_UINT32, 0);
    MiTestString(Result.Instance, L"User", User);
    MiTestFree(&Result);
    ok_long(Process->ft->Delete(Process), MI_RESULT_OK);
}

static
VOID
TestQueriedInstance(VOID)
{
    MI_TEST_RESULT Found, Result;
    MI_Uint32 Flags = 0;
    MI_Operation Operation;
    WCHAR Query[96];

    _snwprintf(Query, _countof(Query), L"SELECT * FROM Win32_Process WHERE ProcessId = %lu", GetCurrentProcessId());
    Session.ft->QueryInstances(&Session, 0, NULL, L"root/cimv2", L"WQL", Query, NULL, &Operation);
    MiTestPull(&Operation, &Found);
    ok_long(Found.Count, 1);
    if (!Found.Instance)
        return;
    ok_long(Found.Instance->ft->GetElement(Found.Instance, L"Handle", NULL, NULL, &Flags, NULL), MI_RESULT_OK);
    ok((Flags & MI_FLAG_KEY) != 0, "Handle has flags %x\n", Flags);
    ok_long(Found.Instance->ft->GetElement(Found.Instance, L"Caption", NULL, NULL, &Flags, NULL), MI_RESULT_OK);
    ok(!(Flags & MI_FLAG_KEY), "Caption has flags %x\n", Flags);
    Call(L"root/cimv2", NULL, L"GetOwner", Found.Instance, NULL, &Result);
    ok_long(Result.Result, MI_RESULT_OK);
    MiTestNumber(Result.Instance, L"ReturnValue", MI_UINT32, 0);
    MiTestFree(&Result);
    MiTestFree(&Found);
}

static
VOID
TestArgumentTypes(VOID)
{
    static const MI_Type Types[] = { MI_SINT32, MI_UINT64, MI_SINT64, MI_UINT16, MI_UINT8, MI_BOOLEAN };
    WCHAR Expected[MAX_PATH];
    MI_Instance *Arguments;
    MI_TEST_RESULT Result;
    ULONG i;

    Arguments = NewInstance(L"__Parameters");
    AddNumber(Arguments, L"hDefKey", MI_UINT32, 0x80000002);
    AddString(Arguments, L"sSubKeyName", REG_KEY, 0);
    AddString(Arguments, L"sValueName", L"SystemRoot", 0);
    Call(L"root/cimv2", L"StdRegProv", L"GetStringValue", NULL, Arguments, &Result);
    ok_long(Result.Result, MI_RESULT_OK);
    GetWindowsDirectoryW(Expected, _countof(Expected));
    MiTestNumber(Result.Instance, L"ReturnValue", MI_UINT32, 0);
    MiTestString(Result.Instance, L"sValue", Expected);
    MiTestFree(&Result);

    for (i = 0; i < _countof(Types); i++)
    {
        winetest_push_context("type %d", Types[i]);
        Arguments = NewInstance(L"__Parameters");
        AddNumber(Arguments, L"hDefKey", Types[i], 0x80000002);
        CheckFailure(L"StdRegProv", L"GetStringValue", Arguments, MI_RESULT_TYPE_MISMATCH, 0x80041005,
                     L"Type mismatch ", L"Type mismatch for parameter \"hDefKey\"");
        winetest_pop_context();
    }
    Arguments = NewInstance(L"__Parameters");
    AddNumber(Arguments, L"CommandLine", MI_UINT32, 1);
    CheckFailure(L"Win32_Process", L"Create", Arguments, MI_RESULT_TYPE_MISMATCH, 0x80041005, L"Type mismatch ",
                 L"Type mismatch for parameter \"CommandLine\"");
}

static
VOID
TestInvalid(const WCHAR *NameSpace, const WCHAR *ClassName, const WCHAR *Method, MI_Result Expected, BOOL Details)
{
    MI_TEST_RESULT Result;

    Call(NameSpace, ClassName, Method, NULL, NULL, &Result);
    ok_long(Result.Result, Expected);
    ok_long(Result.Count, 0);
    ok((Result.Details != NULL) == Details, "Details %p\n", Result.Details);
    MiTestFree(&Result);
}

START_TEST(Method)
{
    MI_Instance *Arguments;

    if (!MiTestOpen(&Application, &Session))
        return;
    TestCreate();
    TestInstanceMethod(L"Win32_Process");
    TestInstanceMethod(NULL);
    TestQueriedInstance();
    TestArgumentTypes();
    CheckFailure(L"Win32_Process", L"NoSuch", NULL, MI_RESULT_NOT_FOUND, 0x80041002, L"Not found ",
                 L"Method \"NoSuch\" not found");
    CheckFailure(L"Win32_NoSuch", L"Create", NULL, MI_RESULT_INVALID_CLASS, 0x80041010, L"Invalid class ",
                 L"Invalid class ");
    Arguments = NewInstance(L"__Parameters");
    AddString(Arguments, L"Bogus", L"x", 0);
    CheckFailure(L"Win32_Process", L"Create", Arguments, MI_RESULT_NOT_FOUND, 0x80041002, L"Not found ",
                 L"Invalid parameter \"Bogus\"");
    TestInvalid(NULL, L"Win32_Process", L"Create", MI_RESULT_INVALID_PARAMETER, FALSE);
    TestInvalid(L"root/cimv2", NULL, L"Create", MI_RESULT_INVALID_PARAMETER, FALSE);
    TestInvalid(L"root/cimv2", L"Win32_Process", NULL, MI_RESULT_INVALID_PARAMETER, FALSE);
    TestInvalid(L"root/nosuch", L"Win32_Process", L"Create", MI_RESULT_INVALID_NAMESPACE, TRUE);
    TestInvalid(L"root/cimv2", L"Win32_Process", L"GetOwner", MI_RESULT_FAILED, TRUE);
    MiTestClose(&Application, &Session);
}
