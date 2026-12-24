/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests the description of failed operations
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "mitest.h"

typedef struct _MI_ERROR_CASE
{
    const char *Name;
    enum { Query, Enumerate, Get } Kind;
    const WCHAR *NameSpace;
    const WCHAR *Text;
    MI_Result Result;
    MI_Uint32 Status;
    MI_Uint16 Category;
    const WCHAR *Message;
    const WCHAR *Call;
} MI_ERROR_CASE;

static const MI_ERROR_CASE Cases[] =
{
    { "query of a missing class", Query, L"root/cimv2", L"SELECT * FROM Win32_NoSuch", MI_RESULT_INVALID_CLASS,
      0x80041010, 10, L"Invalid class ", L"ExecQuery" },
    { "query that is no query", Query, L"root/cimv2", L"this is no query", MI_RESULT_INVALID_QUERY,
      0x80041017, 5, L"Invalid query ", L"ExecQuery" },
    { "query in a missing namespace", Query, L"root/nosuch", L"SELECT * FROM Win32_Process",
      MI_RESULT_INVALID_NAMESPACE, 0x8004100e, 10, L"Invalid namespace ", NULL },
    { "empty query", Query, L"root/cimv2", L"", MI_RESULT_INVALID_PARAMETER, 0x80041008, 5, L"Invalid parameter ",
      NULL },
    { "instances of a missing class", Enumerate, L"root/cimv2", L"Win32_NoSuch", MI_RESULT_INVALID_CLASS,
      0x80041010, 10, L"Invalid class ", L"ExecQuery" },
    { "instances in a missing namespace", Enumerate, L"root/nosuch", L"Win32_Process", MI_RESULT_INVALID_NAMESPACE,
      0x8004100e, 10, L"Invalid namespace ", NULL },
    { "missing instance", Get, L"root/cimv2", L"4294967000", MI_RESULT_NOT_FOUND, 0x80041002, 13, L"Not found ",
      L"GetObject" }
};

static const struct
{
    const WCHAR *Name;
    MI_Type Type;
} NullElements[] =
{
    { L"ErrorType", MI_UINT16 }, { L"OtherErrorType", MI_STRING }, { L"MessageArguments", MI_STRINGA },
    { L"PerceivedSeverity", MI_UINT16 }, { L"ProbableCause", MI_UINT16 }, { L"ProbableCauseDescription", MI_STRING },
    { L"RecommendedActions", MI_STRINGA }, { L"ErrorSource", MI_STRING }, { L"ErrorSourceFormat", MI_UINT16 },
    { L"OtherErrorSourceFormat", MI_STRING }, { L"CIMStatusCodeDescription", MI_STRING }
};

static
VOID
Start(MI_Application *Application, MI_Session *Session, const MI_ERROR_CASE *Case, MI_Operation *Operation)
{
    MI_Instance *Keys = NULL;
    MI_Value Value;

    memset(Operation, 0, sizeof(*Operation));
    if (Case->Kind == Query)
        Session->ft->QueryInstances(Session, 0, NULL, Case->NameSpace, L"WQL", Case->Text, NULL, Operation);
    if (Case->Kind == Enumerate)
        Session->ft->EnumerateInstances(Session, 0, NULL, Case->NameSpace, Case->Text, MI_FALSE, NULL, Operation);
    if (Case->Kind != Get)
        return;
    ok_long(Application->ft->NewInstance(Application, L"Win32_Process", NULL, &Keys), MI_RESULT_OK);
    Value.string = (MI_Char *)Case->Text;
    ok_long(Keys->ft->AddElement(Keys, L"Handle", &Value, MI_STRING, MI_FLAG_KEY), MI_RESULT_OK);
    Session->ft->GetInstance(Session, 0, NULL, Case->NameSpace, Keys, NULL, Operation);
    ok_long(Keys->ft->Delete(Keys), MI_RESULT_OK);
}

static
VOID
CheckOriginal(const MI_ERROR_CASE *Case, const MI_Instance *Details)
{
    MI_Value Value;
    MI_Type Type;
    MI_Uint32 Count = 0;

    memset(&Value, 0, sizeof(Value));
    ok_long(Details->ft->GetElement(Details, L"original_error", &Value, &Type, NULL, NULL), MI_RESULT_OK);
    ok(Type == MI_INSTANCE, "original_error has type %d\n", Type);
    if (Type != MI_INSTANCE || !Value.instance)
        return;
    MiTestClassName(Value.instance, L"__ExtendedStatus");
    ok_long(Value.instance->ft->GetElementCount(Value.instance, &Count), MI_RESULT_OK);
    ok_long(Count, 5);
    MiTestNull(Value.instance, L"Description", MI_STRING);
    MiTestNull(Value.instance, L"StatusCode", MI_UINT32);
    MiTestString(Value.instance, L"Operation", Case->Call);
    if (Case->Kind == Query)
        MiTestString(Value.instance, L"ParameterInfo", Case->Text);
}

static
VOID
CheckDetails(const MI_ERROR_CASE *Case, const MI_TEST_RESULT *Result)
{
    const MI_Instance *Details = Result->Details;
    MI_Uint32 Count = 0;
    WCHAR Text[32];
    ULONG i;

    ok_wstr(Result->Error, Case->Call ? L"" : Case->Message);
    ok(Details != NULL, "No details\n");
    if (!Details)
        return;
    MiTestClassName(Details, Case->Call ? L"MSFT_ExtendedStatus" : L"MSFT_WmiError");
    ok_long(Details->ft->GetElementCount(Details, &Count), MI_RESULT_OK);
    ok_long(Count, Case->Call ? 20 : 19);
    _snwprintf(Text, _countof(Text), L"HRESULT 0x%08x", Case->Status);
    MiTestString(Details, L"MessageID", Text);
    MiTestString(Details, L"Message", Case->Message);
    MiTestString(Details, L"error_WindowsErrorMessage", Case->Message);
    MiTestString(Details, L"error_Type", L"HRESULT");
    MiTestNumber(Details, L"CIMStatusCode", MI_UINT32, Case->Result);
    MiTestNumber(Details, L"error_Code", MI_UINT32, Case->Status);
    MiTestNumber(Details, L"error_Category", MI_UINT16, Case->Category);
    for (i = 0; i < _countof(NullElements); i++)
        MiTestNull(Details, NullElements[i].Name, NullElements[i].Type);
    if (Case->Call)
        CheckOriginal(Case, Details);
    else
        MiTestNull(Details, L"OwningEntity", MI_STRING);
}

START_TEST(ErrorDetails)
{
    MI_Application Application;
    MI_Operation Operation;
    MI_TEST_RESULT Result;
    MI_Session Session;
    ULONG i;

    if (!MiTestOpen(&Application, &Session))
        return;
    for (i = 0; i < _countof(Cases); i++)
    {
        winetest_push_context("%s", Cases[i].Name);
        Start(&Application, &Session, &Cases[i], &Operation);
        MiTestPull(&Operation, &Result);
        ok_long(Result.Result, Cases[i].Result);
        ok_long(Result.Count, 0);
        CheckDetails(&Cases[i], &Result);
        MiTestFree(&Result);
        winetest_pop_context();
    }
    MiTestClose(&Application, &Session);
}
