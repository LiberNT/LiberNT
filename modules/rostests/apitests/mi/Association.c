/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests the associators and references of instances
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "mitest.h"
#include <winsvc.h>

#define NAMESPACE L"root/cimv2"
#define FIRST_NAME L"LntAssociation1"
#define SECOND_NAME L"LntAssociation2"
#define THIRD_NAME L"LntAssociation3"
#define FIRST_PATH L"Win32_Service.Name='" FIRST_NAME L"'"
#define SECOND_PATH L"Win32_Service.Name='" SECOND_NAME L"'"
#define THIRD_PATH L"Win32_Service.Name='" THIRD_NAME L"'"
#define MAX_RESULTS 64

typedef struct _RESULTS
{
    MI_Instance *Items[MAX_RESULTS];
    MI_Uint32 Count;
    MI_Result Result;
    MI_Uint32 Code;
    BOOL HasDetails;
} RESULTS;

typedef struct _QUERY_CASE
{
    const WCHAR *Text;
    MI_Result Result;
    MI_Uint32 Code;
    MI_Uint32 Count;
    const WCHAR *Names;
} QUERY_CASE;

static MI_Application Application;
static MI_Session Session;

static
void
Collect(MI_Operation *Operation, RESULTS *Results)
{
    const MI_Instance *Instance, *Details;
    MI_Boolean More = MI_TRUE;
    const MI_Char *Message;
    MI_Value Value;
    MI_Type Type;

    memset(Results, 0, sizeof(*Results));
    Results->Result = MI_RESULT_FAILED;
    while (Operation->ft && More)
    {
        Instance = NULL;
        Details = NULL;
        if (Operation->ft->GetInstance(Operation, &Instance, &More, &Results->Result, &Message, &Details) !=
            MI_RESULT_OK)
        {
            ok(0, "GetInstance failed\n");
            break;
        }
        if (Instance && Results->Count < MAX_RESULTS)
        {
            Instance->ft->Clone(Instance, &Results->Items[Results->Count]);
            Results->Count++;
        }
        if (!Details)
            continue;
        Results->HasDetails = TRUE;
        if (Details->ft->GetElement(Details, L"error_Code", &Value, &Type, NULL, NULL) == MI_RESULT_OK &&
            Type == MI_UINT32)
        {
            Results->Code = Value.uint32;
        }
    }
    if (Operation->ft)
        Operation->ft->Close(Operation);
}

static
void
Release(RESULTS *Results)
{
    MI_Uint32 i;

    for (i = 0; i < Results->Count; i++)
        Results->Items[i]->ft->Delete(Results->Items[i]);
}

static
void
RunQuery(const WCHAR *Text, RESULTS *Results)
{
    MI_Operation Operation;

    Session.ft->QueryInstances(&Session, 0, NULL, NAMESPACE, L"WQL", Text, NULL, &Operation);
    Collect(&Operation, Results);
}

static
BOOL
GetText(const MI_Instance *Instance, const WCHAR *Name, WCHAR *Text, ULONG Length)
{
    MI_Uint32 Flags;
    MI_Value Value;
    MI_Type Type;

    Text[0] = UNICODE_NULL;
    if (Instance->ft->GetElement(Instance, Name, &Value, &Type, &Flags, NULL) != MI_RESULT_OK ||
        Type != MI_STRING || (Flags & MI_FLAG_NULL))
    {
        return FALSE;
    }
    lstrcpynW(Text, Value.string, Length);
    return TRUE;
}

static
BOOL
GetTarget(const MI_Instance *Instance, const WCHAR *Role, WCHAR *Class, WCHAR *Key, const WCHAR *KeyName, ULONG Length)
{
    const MI_Char *Name;
    MI_Uint32 Flags;
    MI_Value Value;
    MI_Type Type;

    Class[0] = Key[0] = UNICODE_NULL;
    if (Instance->ft->GetElement(Instance, Role, &Value, &Type, &Flags, NULL) != MI_RESULT_OK ||
        Type != MI_REFERENCE || (Flags & MI_FLAG_NULL))
    {
        return FALSE;
    }
    if (Value.reference->ft->GetClassName(Value.reference, &Name) == MI_RESULT_OK)
        lstrcpynW(Class, Name, Length);
    return GetText(Value.reference, KeyName, Key, Length);
}

static
BOOL
HasName(const RESULTS *Results, const WCHAR *Name)
{
    WCHAR Text[128];
    MI_Uint32 i;

    for (i = 0; i < Results->Count; i++)
    {
        if (GetText(Results->Items[i], L"Name", Text, ARRAYSIZE(Text)) && !_wcsicmp(Text, Name))
            return TRUE;
    }
    return FALSE;
}

static
SC_HANDLE
Create(SC_HANDLE Manager, const WCHAR *Name, const WCHAR *Dependencies)
{
    SC_HANDLE Service;

    Service = CreateServiceW(Manager, Name, Name, SERVICE_ALL_ACCESS, SERVICE_WIN32_OWN_PROCESS, SERVICE_DEMAND_START,
                             SERVICE_ERROR_NORMAL, L"C:\\none.exe", NULL, NULL, Dependencies, NULL, NULL);
    ok(Service != NULL, "%ls: CreateServiceW failed, error %lu\n", Name, GetLastError());
    return Service;
}

static
void
TestServiceQueries(void)
{
    static const QUERY_CASE Cases[] =
    {
        { L"ASSOCIATORS OF {" FIRST_PATH L"} WHERE AssocClass=Win32_DependentService", 0, 0, 1, SECOND_NAME },
        { L"ASSOCIATORS OF {" SECOND_PATH L"} WHERE AssocClass=Win32_DependentService", 0, 0, 3, FIRST_NAME },
        { L"ASSOCIATORS OF {" SECOND_PATH L"} WHERE ResultClass=Win32_Service", 0, 0, 2, THIRD_NAME },
        { L"ASSOCIATORS OF {" SECOND_PATH L"} WHERE ResultClass=Win32_SystemDriver", 0, 0, 1, L"Null" },
        { L"ASSOCIATORS OF {" SECOND_PATH L"} WHERE AssocClass=Win32_DependentService Role=Antecedent", 0, 0, 1,
          FIRST_NAME },
        { L"ASSOCIATORS OF {" SECOND_PATH L"} WHERE AssocClass=Win32_DependentService Role=Dependent", 0, 0, 2,
          L"Null" },
        { L"ASSOCIATORS OF {" SECOND_PATH L"} WHERE AssocClass=Win32_DependentService ResultRole=Dependent", 0, 0, 1,
          FIRST_NAME },
        { L"ASSOCIATORS OF {" SECOND_PATH L"} WHERE ResultRole=Antecedent ResultClass=Win32_Service", 0, 0, 1,
          THIRD_NAME },
        { L"associators of {" SECOND_PATH L"} where resultrole=antecedent resultclass=win32_service", 0, 0, 1,
          THIRD_NAME },
        { L"ASSOCIATORS OF {" SECOND_PATH L"} WHERE Role=Dependent ResultRole=Dependent", 0, 0, 0, NULL },
        { L"ASSOCIATORS OF {" SECOND_PATH L"} WHERE Role=Element", 0, 0, 0, NULL },
        { L"ASSOCIATORS OF {" SECOND_PATH L"} WHERE AssocClass=NoSuchClass", 0, 0, 0, NULL },
        { L"ASSOCIATORS OF {" SECOND_PATH L"} WHERE ResultClass=NoSuchClass", 0, 0, 0, NULL },
        { L"ASSOCIATORS OF {Win32_SystemDriver.Name='Null'} WHERE ResultClass=Win32_Service", 0, 0, 1, SECOND_NAME },
        { L"REFERENCES OF {" FIRST_PATH L"} WHERE ResultClass=Win32_DependentService", 0, 0, 1, NULL },
        { L"REFERENCES OF {" SECOND_PATH L"} WHERE ResultClass=Win32_DependentService", 0, 0, 3, NULL },
        { L"REFERENCES OF {" SECOND_PATH L"} WHERE ResultClass=Win32_DependentService Role=Antecedent", 0, 0, 1, NULL },
        { L"REFERENCES OF {" SECOND_PATH L"} WHERE ResultClass=Win32_DependentService Role=Dependent", 0, 0, 2, NULL },
        { L"references of {" SECOND_PATH L"} where resultclass=win32_dependentservice role=dependent", 0, 0, 2, NULL },
        { L"REFERENCES OF {" SECOND_PATH L"} WHERE ResultClass=Win32_DependentService Role=Element", 0, 0, 0, NULL },
        { L"REFERENCES OF {" SECOND_PATH L"} WHERE ResultClass=NoSuchClass", 0, 0, 0, NULL },
        { L"SELECT * FROM Win32_DependentService WHERE Dependent=\"Win32_Service.Name='" FIRST_NAME L"'\"", 0, 0, 1,
          NULL },
        { L"ASSOCIATORS OF {Win32_Service.Name='LntNoSuchService'}", 6, 0x80041002, 0, NULL },
        { L"REFERENCES OF {Win32_Service.Name='LntNoSuchService'}", 6, 0x80041002, 0, NULL },
        { L"ASSOCIATORS OF {LntNoSuchClass.Name='x'}", 5, 0x80041010, 0, NULL },
        { L"REFERENCES OF {LntNoSuchClass.Name='x'}", 5, 0x80041010, 0, NULL },
        { L"ASSOCIATORS OF {Win32_Service}", 0, 0, 0, NULL },
        { L"REFERENCES OF {Win32_Service}", 0, 0, 0, NULL },
        { L"ASSOCIATORS OF {" FIRST_PATH L"} WHERE Bad=1", 15, 0x80041017, 0, NULL },
        { L"REFERENCES OF {" FIRST_PATH L"} WHERE Bad=1", 15, 0x80041017, 0, NULL },
        { L"REFERENCES OF {" FIRST_PATH L"} WHERE ResultRole=Dependent", 15, 0x80041017, 0, NULL },
        { L"REFERENCES OF {" FIRST_PATH L"} WHERE AssocClass=Win32_DependentService", 15, 0x80041017, 0, NULL },
    };
    RESULTS Results;
    ULONG i;

    for (i = 0; i < ARRAYSIZE(Cases); i++)
    {
        RunQuery(Cases[i].Text, &Results);
        ok(Results.Result == Cases[i].Result, "%ls: result %d\n", Cases[i].Text, Results.Result);
        ok(Results.Code == Cases[i].Code, "%ls: code 0x%08x\n", Cases[i].Text, Results.Code);
        ok(Results.Count == Cases[i].Count, "%ls: %u results\n", Cases[i].Text, Results.Count);
        if (Cases[i].Names)
            ok(HasName(&Results, Cases[i].Names), "%ls: no %ls\n", Cases[i].Text, Cases[i].Names);
        Release(&Results);
    }
}

static
void
TestReferenceValues(void)
{
    static const struct
    {
        const WCHAR *Value;
        MI_Uint32 Count;
        BOOL Valid;
    } Cases[] =
    {
        { FIRST_PATH, 1, TRUE },
        { L"Win32_Service.Name=\\\"" FIRST_NAME L"\\\"", 1, TRUE },
        { L"win32_service.name='LNTASSOCIATION1'", 1, TRUE },
        { L"Win32_BaseService.Name='" FIRST_NAME L"'", 1, TRUE },
        { L"CIM_Service.Name='" FIRST_NAME L"'", 1, TRUE },
        { L"Win32_Service='" FIRST_NAME L"'", 1, TRUE },
        { L"\\\\\\\\.\\\\root\\\\cimv2:" FIRST_PATH, 1, TRUE },
        { L"\\\\\\\\LNTOTHERSERVER\\\\root\\\\cimv2:" FIRST_PATH, 0, TRUE },
        { L"Win32_Process.Handle='" FIRST_NAME L"'", 0, TRUE },
        { L"ROOT\\\\CIMV2:" FIRST_PATH, 0, FALSE },
        { L"Win32_Service.Name=" FIRST_NAME, 0, FALSE },
        { L"Win32_Service.Name = '" FIRST_NAME L"'", 0, FALSE },
        { FIRST_NAME, 0, FALSE },
        { L"", 0, FALSE }
    };
    static const WCHAR *const Operators[] = { L">", L"<", L">=", L"<=", L" LIKE " };
    RESULTS Results;
    WCHAR Text[512];
    ULONG i;

    for (i = 0; i < ARRAYSIZE(Cases); i++)
    {
        swprintf(Text, ARRAYSIZE(Text), L"SELECT * FROM Win32_DependentService WHERE Dependent=\"%ls\"", Cases[i].Value);
        RunQuery(Text, &Results);
        ok(Results.Result == (Cases[i].Valid ? MI_RESULT_OK : MI_RESULT_INVALID_QUERY),
           "%ls: result %d\n", Cases[i].Value, Results.Result);
        ok(Results.Code == (Cases[i].Valid ? 0 : 0x80041017), "%ls: code 0x%08x\n", Cases[i].Value, Results.Code);
        ok(Results.Count == Cases[i].Count, "%ls: %u results\n", Cases[i].Value, Results.Count);
        Release(&Results);
    }
    for (i = 0; i < ARRAYSIZE(Operators); i++)
    {
        swprintf(Text, ARRAYSIZE(Text), L"SELECT * FROM Win32_DependentService WHERE Dependent%ls\"" FIRST_PATH L"\"",
                 Operators[i]);
        RunQuery(Text, &Results);
        ok(Results.Code == 0x80041017, "%ls: code 0x%08x\n", Operators[i], Results.Code);
        ok(Results.Count == 0, "%ls: %u results\n", Operators[i], Results.Count);
        Release(&Results);
    }
    RunQuery(L"SELECT * FROM Win32_DependentService WHERE Dependent=\"" SECOND_PATH L"\" AND Antecedent<>\"" THIRD_PATH
             L"\"", &Results);
    ok(Results.Count == 1, "not equal: %u results\n", Results.Count);
    Release(&Results);
}

static
void
TestNameSpaces(void)
{
    static const WCHAR *const NameSpaces[] = { L"root/cimv2", L"root\\cimv2", L"ROOT\\CIMV2", L"Root/CimV2" };
    MI_Operation Operation;
    const MI_Char *Name;
    RESULTS Results;
    ULONG i;

    for (i = 0; i < ARRAYSIZE(NameSpaces); i++)
    {
        Session.ft->EnumerateInstances(&Session, 0, NULL, NameSpaces[i], L"Win32_OperatingSystem", MI_FALSE, NULL,
                                       &Operation);
        Collect(&Operation, &Results);
        ok(Results.Count == 1, "%ls: %u results\n", NameSpaces[i], Results.Count);
        Name = NULL;
        if (Results.Count)
            Results.Items[0]->ft->GetNameSpace(Results.Items[0], &Name);
        ok(Name && !wcscmp(Name, NAMESPACE), "%ls: namespace '%ls'\n", NameSpaces[i], Name ? Name : L"-");
        Release(&Results);
    }
}

static
void
TestReferenceContent(void)
{
    WCHAR Class[128], Key[128];
    MI_Uint32 Flags = 0, Count = 0;
    const MI_Char *Name;
    RESULTS Results;
    MI_Value Value;
    MI_Type Type;

    RunQuery(L"REFERENCES OF {" FIRST_PATH L"} WHERE ResultClass=Win32_DependentService", &Results);
    ok(Results.Count == 1, "%u results\n", Results.Count);
    if (Results.Count)
    {
        ok(Results.Items[0]->ft->GetClassName(Results.Items[0], &Name) == MI_RESULT_OK &&
           !wcscmp(Name, L"Win32_DependentService"), "Wrong class\n");
        ok(Results.Items[0]->ft->GetNameSpace(Results.Items[0], &Name) == MI_RESULT_OK &&
           !_wcsicmp(Name, NAMESPACE), "Wrong namespace\n");
        Results.Items[0]->ft->GetElementCount(Results.Items[0], &Count);
        ok(Count == 3, "%u elements\n", Count);
        ok(GetTarget(Results.Items[0], L"Antecedent", Class, Key, L"Name", ARRAYSIZE(Key)), "No antecedent\n");
        ok(!wcscmp(Class, L"Win32_Service"), "Antecedent class '%ls'\n", Class);
        ok(!wcscmp(Key, SECOND_NAME), "Antecedent '%ls'\n", Key);
        ok(GetTarget(Results.Items[0], L"Dependent", Class, Key, L"Name", ARRAYSIZE(Key)), "No dependent\n");
        ok(!wcscmp(Class, L"Win32_Service"), "Dependent class '%ls'\n", Class);
        ok(!wcscmp(Key, FIRST_NAME), "Dependent '%ls'\n", Key);
        ok(Results.Items[0]->ft->GetElement(Results.Items[0], L"TypeOfDependency", &Value, &Type, &Flags, NULL) ==
           MI_RESULT_OK, "No TypeOfDependency\n");
        ok(Type == MI_UINT16, "Type %d\n", Type);
        ok((Flags & MI_FLAG_NULL) != 0, "Flags 0x%x\n", Flags);
    }
    Release(&Results);
}

static
void
CheckKeysOnly(const RESULTS *Results, BOOL KeysOnly)
{
    MI_Uint32 i, j, Count, Flags, Other = 0;
    const MI_Char *Name;
    MI_Value Value;
    MI_Type Type;

    for (i = 0; i < Results->Count; i++)
    {
        Count = 0;
        Results->Items[i]->ft->GetElementCount(Results->Items[i], &Count);
        for (j = 0; j < Count; j++)
        {
            Results->Items[i]->ft->GetElementAt(Results->Items[i], j, &Name, &Value, &Type, &Flags);
            if (Flags & MI_FLAG_KEY)
                ok(!(Flags & MI_FLAG_NULL), "Key %ls is empty\n", Name);
            else if (!(Flags & MI_FLAG_NULL))
                Other++;
        }
    }
    ok((Other == 0) == KeysOnly, "%u values without a key\n", Other);
}

static
void
TestInstanceCalls(void)
{
    MI_Operation Operation;
    RESULTS Source, Results;
    MI_Instance *Object;
    MI_Value Value;
    ULONG Keys;

    RunQuery(L"SELECT * FROM Win32_Service WHERE Name='" SECOND_NAME L"'", &Source);
    ok(Source.Count == 1, "%u results\n", Source.Count);
    if (!Source.Count)
        return;
    for (Keys = 0; Keys < 2; Keys++)
    {
        Session.ft->AssociatorInstances(&Session, 0, NULL, NAMESPACE, Source.Items[0], L"Win32_DependentService", NULL,
                                        NULL, NULL, Keys != 0, NULL, &Operation);
        Collect(&Operation, &Results);
        ok(Results.Result == MI_RESULT_OK, "Result %d\n", Results.Result);
        ok(Results.Count == 3, "%u results\n", Results.Count);
        ok(HasName(&Results, FIRST_NAME), "No %ls\n", FIRST_NAME);
        CheckKeysOnly(&Results, Keys != 0);
        Release(&Results);
        Session.ft->ReferenceInstances(&Session, 0, NULL, NAMESPACE, Source.Items[0], L"Win32_DependentService", NULL,
                                       Keys != 0, NULL, &Operation);
        Collect(&Operation, &Results);
        ok(Results.Result == MI_RESULT_OK, "Result %d\n", Results.Result);
        ok(Results.Count == 3, "%u results\n", Results.Count);
        Release(&Results);
        Session.ft->EnumerateInstances(&Session, 0, NULL, NAMESPACE, L"Win32_OperatingSystem", Keys != 0, NULL,
                                       &Operation);
        Collect(&Operation, &Results);
        ok(Results.Result == MI_RESULT_OK, "Result %d\n", Results.Result);
        ok(Results.Count == 1, "%u results\n", Results.Count);
        CheckKeysOnly(&Results, Keys != 0);
        Release(&Results);
    }
    Session.ft->AssociatorInstances(&Session, 0, NULL, NAMESPACE, Source.Items[0], L"Win32_DependentService",
                                    L"Win32_Service", L"Dependent", L"Antecedent", MI_FALSE, NULL, &Operation);
    Collect(&Operation, &Results);
    ok(Results.Result == MI_RESULT_OK, "Result %d\n", Results.Result);
    ok(Results.Count == 1, "%u results\n", Results.Count);
    ok(HasName(&Results, THIRD_NAME), "No %ls\n", THIRD_NAME);
    Release(&Results);
    Session.ft->AssociatorInstances(&Session, 0, NULL, NAMESPACE, Source.Items[0], L"Win32_DependentService", L"", L"",
                                    L"", MI_FALSE, NULL, &Operation);
    Collect(&Operation, &Results);
    ok(Results.Result == MI_RESULT_OK, "Result %d\n", Results.Result);
    ok(Results.Count == 3, "%u results\n", Results.Count);
    Release(&Results);
    Session.ft->ReferenceInstances(&Session, 0, NULL, NAMESPACE, Source.Items[0], L"Win32_DependentService",
                                   L"Antecedent", MI_FALSE, NULL, &Operation);
    Collect(&Operation, &Results);
    ok(Results.Result == MI_RESULT_OK, "Result %d\n", Results.Result);
    ok(Results.Count == 1, "%u results\n", Results.Count);
    Release(&Results);
    Release(&Source);

    Session.ft->AssociatorInstances(&Session, 0, NULL, NAMESPACE, NULL, NULL, NULL, NULL, NULL, MI_FALSE, NULL,
                                    &Operation);
    Collect(&Operation, &Results);
    ok(Results.Result == MI_RESULT_INVALID_PARAMETER, "Result %d\n", Results.Result);
    ok(!Results.HasDetails, "Details\n");
    ok(!Results.Count, "%u results\n", Results.Count);
    Session.ft->ReferenceInstances(&Session, 0, NULL, NAMESPACE, NULL, NULL, NULL, MI_FALSE, NULL, &Operation);
    Collect(&Operation, &Results);
    ok(Results.Result == MI_RESULT_INVALID_PARAMETER, "Result %d\n", Results.Result);
    ok(!Results.HasDetails, "Details\n");
    ok(!Results.Count, "%u results\n", Results.Count);

    ok(Application.ft->NewInstance(&Application, L"Win32_Service", NULL, &Object) == MI_RESULT_OK, "No instance\n");
    Session.ft->AssociatorInstances(&Session, 0, NULL, NAMESPACE, Object, NULL, NULL, NULL, NULL, MI_FALSE, NULL,
                                    &Operation);
    Collect(&Operation, &Results);
    ok(Results.Result == MI_RESULT_OK, "Result %d\n", Results.Result);
    ok(!Results.Count, "%u results\n", Results.Count);
    Value.string = (MI_Char *)L"LntNoSuchService";
    Object->ft->AddElement(Object, L"Name", &Value, MI_STRING, MI_FLAG_KEY);
    Session.ft->AssociatorInstances(&Session, 0, NULL, NAMESPACE, Object, NULL, NULL, NULL, NULL, MI_FALSE, NULL,
                                    &Operation);
    Collect(&Operation, &Results);
    ok(Results.Result == MI_RESULT_NOT_FOUND, "Result %d\n", Results.Result);
    ok(Results.Code == 0x80041002, "Code 0x%08x\n", Results.Code);
    ok(!Results.Count, "%u results\n", Results.Count);
    Object->ft->Delete(Object);
}

static
void
TestDisks(void)
{
    WCHAR Class[128], Key[128];
    RESULTS Results;

    RunQuery(L"ASSOCIATORS OF {Win32_LogicalDisk.DeviceID='C:'} WHERE AssocClass=Win32_LogicalDiskToPartition",
             &Results);
    ok(Results.Result == MI_RESULT_OK, "Result %d\n", Results.Result);
    ok(Results.Count == 1, "%u results\n", Results.Count);
    Release(&Results);
    RunQuery(L"REFERENCES OF {Win32_LogicalDisk.DeviceID='C:'} WHERE ResultClass=Win32_LogicalDiskToPartition",
             &Results);
    ok(Results.Result == MI_RESULT_OK, "Result %d\n", Results.Result);
    ok(Results.Count == 1, "%u results\n", Results.Count);
    if (Results.Count)
    {
        ok(GetTarget(Results.Items[0], L"Dependent", Class, Key, L"DeviceID", ARRAYSIZE(Key)), "No dependent\n");
        ok(!wcscmp(Class, L"Win32_LogicalDisk"), "Dependent class '%ls'\n", Class);
        ok(!wcscmp(Key, L"C:"), "Dependent '%ls'\n", Key);
        ok(GetTarget(Results.Items[0], L"Antecedent", Class, Key, L"DeviceID", ARRAYSIZE(Key)), "No antecedent\n");
        ok(!wcscmp(Class, L"Win32_DiskPartition"), "Antecedent class '%ls'\n", Class);
        ok(!wcsncmp(Key, L"Disk #", 6), "Antecedent '%ls'\n", Key);
    }
    Release(&Results);
}

static
void
TestAdapters(void)
{
    WCHAR Text[256], Class[128], Key[128], Description[128], Other[128];
    RESULTS Settings, Results;
    MI_Uint32 i;

    RunQuery(L"SELECT * FROM Win32_NetworkAdapterSetting", &Settings);
    ok(Settings.Result == MI_RESULT_OK, "Result %d\n", Settings.Result);
    if (!Settings.Count)
        skip("No network adapter\n");
    for (i = 0; i < Settings.Count; i++)
    {
        ok(GetTarget(Settings.Items[i], L"Element", Class, Key, L"DeviceID", ARRAYSIZE(Key)), "No element\n");
        ok(!wcscmp(Class, L"Win32_NetworkAdapter"), "Element class '%ls'\n", Class);
        _snwprintf(Text, ARRAYSIZE(Text), L"SELECT * FROM Win32_NetworkAdapter WHERE DeviceID='%ls'", Key);
        RunQuery(Text, &Results);
        ok(Results.Count == 1, "%ls: %u results\n", Text, Results.Count);
        if (Results.Count)
            ok(GetText(Results.Items[0], L"Description", Description, ARRAYSIZE(Description)), "No description\n");
        Release(&Results);
        _snwprintf(Text, ARRAYSIZE(Text), L"ASSOCIATORS OF {Win32_NetworkAdapter.DeviceID='%ls'} "
                   L"WHERE ResultClass=Win32_NetworkAdapterConfiguration", Key);
        RunQuery(Text, &Results);
        ok(Results.Result == MI_RESULT_OK, "%ls: result %d\n", Text, Results.Result);
        ok(Results.Count == 1, "%ls: %u results\n", Text, Results.Count);
        if (Results.Count)
        {
            ok(GetText(Results.Items[0], L"Description", Other, ARRAYSIZE(Other)), "No description\n");
            ok(!wcscmp(Other, Description), "'%ls' for '%ls'\n", Other, Description);
        }
        Release(&Results);
    }
    Release(&Settings);
}

START_TEST(Association)
{
    SC_HANDLE Manager, First, Second, Third;

    if (!MiTestOpen(&Application, &Session))
        return;
    Manager = OpenSCManagerW(NULL, NULL, SC_MANAGER_ALL_ACCESS);
    ok(Manager != NULL, "OpenSCManagerW failed, error %lu\n", GetLastError());
    if (Manager)
    {
        Third = Create(Manager, THIRD_NAME, NULL);
        Second = Create(Manager, SECOND_NAME, THIRD_NAME L"\0Null\0");
        First = Create(Manager, FIRST_NAME, SECOND_NAME L"\0");
        TestServiceQueries();
        TestReferenceValues();
        TestReferenceContent();
        TestInstanceCalls();
        ok(DeleteService(First), "DeleteService failed, error %lu\n", GetLastError());
        ok(DeleteService(Second), "DeleteService failed, error %lu\n", GetLastError());
        ok(DeleteService(Third), "DeleteService failed, error %lu\n", GetLastError());
        CloseServiceHandle(First);
        CloseServiceHandle(Second);
        CloseServiceHandle(Third);
        CloseServiceHandle(Manager);
    }
    TestNameSpaces();
    TestDisks();
    TestAdapters();
    MiTestClose(&Application, &Session);
}
