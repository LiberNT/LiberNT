/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Tests for omitted and mistyped optional arguments of the task scheduler
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>

#define COBJMACROS
#include <initguid.h>
#include <ole2.h>
#include <sddl.h>
#include <taskschd.h>
#include <stdio.h>

static const PCSTR Expected[] =
{
    "connect server empty: 00000000 -1",
    "connect server null: 00000000 -1",
    "connect server omitted: 00000000 -1",
    "connect server error 0: 80020005 0",
    "connect server error 80004005: 80020005 0",
    "connect server bstr null: 00000000 -1",
    "connect server bstr '': 00000000 -1",
    "connect server bstr ' ': 80070035 0",
    "connect server i4 0: 80070035 0",
    "connect server i4 1: 80070035 0",
    "connect server bool 0: 80070035 0",
    "connect server dispatch null: 80020005 0",
    "connect server unknown null: 80020005 0",
    "connect server byref empty: 00000000 -1",
    "connect server byref omitted: 80020005 0",
    "connect server byref bstr '': 00000000 -1",
    "connect server byref bstr null: 00000000 -1",
    "connect user empty: 00000000 -1",
    "connect user null: 00000000 -1",
    "connect user omitted: 00000000 -1",
    "connect user error 0: 80020005 0",
    "connect user error 80004005: 80020005 0",
    "connect user bstr null: 00000000 -1",
    "connect user bstr '': 00000000 -1",
    "connect user bstr ' ': 80070005 0",
    "connect user i4 0: 80070005 0",
    "connect user i4 1: 80070005 0",
    "connect user bool 0: 80070005 0",
    "connect user dispatch null: 80020005 0",
    "connect user unknown null: 80020005 0",
    "connect user byref empty: 00000000 -1",
    "connect user byref omitted: 80020005 0",
    "connect user byref bstr '': 00000000 -1",
    "connect user byref bstr null: 00000000 -1",
    "connect domain empty: 00000000 -1",
    "connect domain null: 00000000 -1",
    "connect domain omitted: 00000000 -1",
    "connect domain error 0: 80020005 0",
    "connect domain error 80004005: 80020005 0",
    "connect domain bstr null: 00000000 -1",
    "connect domain bstr '': 00000000 -1",
    "connect domain bstr ' ': 8007000e 0",
    "connect domain i4 0: 8007000e 0",
    "connect domain i4 1: 8007000e 0",
    "connect domain bool 0: 8007000e 0",
    "connect domain dispatch null: 80020005 0",
    "connect domain unknown null: 80020005 0",
    "connect domain byref empty: 00000000 -1",
    "connect domain byref omitted: 80020005 0",
    "connect domain byref bstr '': 00000000 -1",
    "connect domain byref bstr null: 00000000 -1",
    "connect password empty: 00000000 -1",
    "connect password null: 00000000 -1",
    "connect password omitted: 00000000 -1",
    "connect password error 0: 80020005 0",
    "connect password error 80004005: 80020005 0",
    "connect password bstr null: 00000000 -1",
    "connect password bstr '': 00000000 -1",
    "connect password bstr ' ': 8007000e 0",
    "connect password i4 0: 8007000e 0",
    "connect password i4 1: 8007000e 0",
    "connect password bool 0: 8007000e 0",
    "connect password dispatch null: 80020005 0",
    "connect password unknown null: 80020005 0",
    "connect password byref empty: 00000000 -1",
    "connect password byref omitted: 80020005 0",
    "connect password byref bstr '': 00000000 -1",
    "connect password byref bstr null: 00000000 -1",
    "connect to .: 80070035 0",
    "connect to \\\\.: 80070035 0",
    "invoke connect with 0 omitted: 00000000 -1",
    "invoke connect with 1 omitted: 00000000 -1",
    "invoke connect with 2 omitted: 00000000 -1",
    "invoke connect with 3 omitted: 00000000 -1",
    "invoke connect with 4 omitted: 00000000 -1",
    "folder sddl empty: 00000000 1",
    "folder sddl null: 00000000 1",
    "folder sddl omitted: 00000000 1",
    "folder sddl error 0: 80020005 0",
    "folder sddl error 80004005: 80020005 0",
    "folder sddl bstr null: 00000000 1",
    "folder sddl bstr '': 00000000 1",
    "folder sddl bstr ' ': 00000000 1",
    "folder sddl i4 0: 80070057 0",
    "folder sddl i4 1: 80070057 0",
    "folder sddl bool 0: 80070057 0",
    "folder sddl dispatch null: 80020005 0",
    "folder sddl unknown null: 80020005 0",
    "folder sddl byref empty: 00000000 1",
    "folder sddl byref omitted: 80020005 0",
    "folder sddl byref bstr '': 00000000 1",
    "folder sddl byref bstr null: 00000000 1",
    "service folder LntNo: 80070002",
    "folder LntNo: 80070002",
    "task LntNo: 80070002",
    "delete folder LntNo: 80070002",
    "delete task LntNo: 80070002",
    "service folder \\LntNo: 80070002",
    "folder \\LntNo: 80070002",
    "task \\LntNo: 80070002",
    "delete folder \\LntNo: 80070002",
    "delete task \\LntNo: 80070002",
    "service folder LntNo\\LntNo: 80070002",
    "folder LntNo\\LntNo: 80070002",
    "task LntNo\\LntNo: 80070002",
    "delete folder LntNo\\LntNo: 80070002",
    "delete task LntNo\\LntNo: 80070002",
    "service folder \\LntNo\\LntNo: 80070002",
    "folder \\LntNo\\LntNo: 80070002",
    "task \\LntNo\\LntNo: 80070002",
    "delete folder \\LntNo\\LntNo: 80070002",
    "delete task \\LntNo\\LntNo: 80070002",
    "service folder Microsoft\\LntNo: 80070002",
    "folder Microsoft\\LntNo: 80070002",
    "task Microsoft\\LntNo: 80070002",
    "delete folder Microsoft\\LntNo: 80070002",
    "delete task Microsoft\\LntNo: 80070002",
    "service folder \\Microsoft\\LntNo: 80070002",
    "folder \\Microsoft\\LntNo: 80070002",
    "task \\Microsoft\\LntNo: 80070002",
    "delete folder \\Microsoft\\LntNo: 80070002",
    "delete task \\Microsoft\\LntNo: 80070002",
    "task that is a folder: 80070002",
    "user S-1-5-18: SYSTEM",
    "group S-1-5-18: SYSTEM",
    "user S-1-5-19: LOCAL SERVICE",
    "group S-1-5-19: LOCAL SERVICE",
    "user S-1-5-4: INTERACTIVE",
    "group S-1-5-4: INTERACTIVE",
    "user S-1-5-32-544: Administrators",
    "group S-1-5-32-544: Administrators",
    "user S-1-5-21-1-2-3-1000: S-1-5-21-1-2-3-1000",
    "group S-1-5-21-1-2-3-1000: S-1-5-21-1-2-3-1000",
    "user BA: BA",
    "group BA: BA",
    "user SYSTEM: SYSTEM",
    "group SYSTEM: SYSTEM",
    "user nobody: nobody",
    "group nobody: nobody",
    "own user: name",
    "own group: name",
    "definition user empty: 00000000 1",
    "text user empty: 00000000 1",
    "definition user null: 00000000 1",
    "text user null: 00000000 1",
    "definition user omitted: 00000000 1",
    "text user omitted: 00000000 1",
    "definition user error 0: 80020005 0",
    "text user error 0: 80020005 0",
    "definition user error 80004005: 80020005 0",
    "text user error 80004005: 80020005 0",
    "definition user bstr null: 00000000 1",
    "text user bstr null: 00000000 1",
    "definition user bstr '': 00000000 1",
    "text user bstr '': 00000000 1",
    "definition user bstr ' ': 80070534 0",
    "text user bstr ' ': 80070534 0",
    "definition user i4 0: 80070534 0",
    "text user i4 0: 80070534 0",
    "definition user i4 1: 80070534 0",
    "text user i4 1: 80070534 0",
    "definition user bool 0: 80070534 0",
    "text user bool 0: 80070534 0",
    "definition user dispatch null: 80020005 0",
    "text user dispatch null: 80020005 0",
    "definition user unknown null: 80020005 0",
    "text user unknown null: 80020005 0",
    "definition user byref empty: 00000000 1",
    "text user byref empty: 00000000 1",
    "definition user byref omitted: 80020005 0",
    "text user byref omitted: 80020005 0",
    "definition user byref bstr '': 00000000 1",
    "text user byref bstr '': 00000000 1",
    "definition user byref bstr null: 00000000 1",
    "text user byref bstr null: 00000000 1",
    "definition password empty: 00000000 1",
    "text password empty: 00000000 1",
    "definition password null: 00000000 1",
    "text password null: 00000000 1",
    "definition password omitted: 00000000 1",
    "text password omitted: 00000000 1",
    "definition password error 0: 80020005 0",
    "text password error 0: 80020005 0",
    "definition password error 80004005: 80020005 0",
    "text password error 80004005: 80020005 0",
    "definition password bstr null: 00000000 1",
    "text password bstr null: 00000000 1",
    "definition password bstr '': 00000000 1",
    "text password bstr '': 00000000 1",
    "definition password bstr ' ': 8007025c 0",
    "text password bstr ' ': 8007025c 0",
    "definition password i4 0: 8007025c 0",
    "text password i4 0: 8007025c 0",
    "definition password i4 1: 8007025c 0",
    "text password i4 1: 8007025c 0",
    "definition password bool 0: 8007025c 0",
    "text password bool 0: 8007025c 0",
    "definition password dispatch null: 80020005 0",
    "text password dispatch null: 80020005 0",
    "definition password unknown null: 80020005 0",
    "text password unknown null: 80020005 0",
    "definition password byref empty: 00000000 1",
    "text password byref empty: 00000000 1",
    "definition password byref omitted: 80020005 0",
    "text password byref omitted: 80020005 0",
    "definition password byref bstr '': 00000000 1",
    "text password byref bstr '': 00000000 1",
    "definition password byref bstr null: 00000000 1",
    "text password byref bstr null: 00000000 1",
    "definition sddl empty: 00000000 1",
    "text sddl empty: 00000000 1",
    "definition sddl null: 00000000 1",
    "text sddl null: 00000000 1",
    "definition sddl omitted: 00000000 1",
    "text sddl omitted: 00000000 1",
    "definition sddl error 0: 80020005 0",
    "text sddl error 0: 80020005 0",
    "definition sddl error 80004005: 80020005 0",
    "text sddl error 80004005: 80020005 0",
    "definition sddl bstr null: 00000000 1",
    "text sddl bstr null: 00000000 1",
    "definition sddl bstr '': 00000000 1",
    "text sddl bstr '': 00000000 1",
    "definition sddl bstr ' ': 00000000 1",
    "text sddl bstr ' ': 00000000 1",
    "definition sddl i4 0: 80070057 0",
    "text sddl i4 0: 80070057 0",
    "definition sddl i4 1: 80070057 0",
    "text sddl i4 1: 80070057 0",
    "definition sddl bool 0: 80070057 0",
    "text sddl bool 0: 80070057 0",
    "definition sddl dispatch null: 80020005 0",
    "text sddl dispatch null: 80020005 0",
    "definition sddl unknown null: 80020005 0",
    "text sddl unknown null: 80020005 0",
    "definition sddl byref empty: 00000000 1",
    "text sddl byref empty: 00000000 1",
    "definition sddl byref omitted: 80020005 0",
    "text sddl byref omitted: 80020005 0",
    "definition sddl byref bstr '': 00000000 1",
    "text sddl byref bstr '': 00000000 1",
    "definition sddl byref bstr null: 00000000 1",
    "text sddl byref bstr null: 00000000 1",
    "definition user: name 3",
    "text user: name 3",
};

static const PCSTR Forms[] =
{
    "empty", "null", "omitted", "error 0", "error 80004005", "bstr null", "bstr ''", "bstr ' '", "i4 0", "i4 1", "bool 0",
    "dispatch null", "unknown null", "byref empty", "byref omitted", "byref bstr ''", "byref bstr null",
};

static ULONG Line;

static void Check(PCSTR Format, ...)
{
    CHAR Text[256];
    va_list Args;

    va_start(Args, Format);
    _vsnprintf(Text, sizeof(Text) - 1, Format, Args);
    va_end(Args);
    Text[sizeof(Text) - 1] = 0;
    if (Line < _countof(Expected))
        ok(!strcmp(Text, Expected[Line]), "%lu: got '%s', expected '%s'\n", Line, Text, Expected[Line]);
    else
        ok(FALSE, "%lu: got '%s'\n", Line, Text);
    Line++;
}

static VARIANT Make(ULONG Form)
{
    static VARIANT Inner;
    static BSTR Text;
    VARIANT Value;

    VariantInit(&Value);
    VariantInit(&Inner);
    if (!Text)
        Text = SysAllocString(L"");
    switch (Form)
    {
        case 1: V_VT(&Value) = VT_NULL; break;
        case 2: V_VT(&Value) = VT_ERROR; V_ERROR(&Value) = DISP_E_PARAMNOTFOUND; break;
        case 3: V_VT(&Value) = VT_ERROR; V_ERROR(&Value) = S_OK; break;
        case 4: V_VT(&Value) = VT_ERROR; V_ERROR(&Value) = E_FAIL; break;
        case 5: V_VT(&Value) = VT_BSTR; V_BSTR(&Value) = NULL; break;
        case 6: V_VT(&Value) = VT_BSTR; V_BSTR(&Value) = SysAllocString(L""); break;
        case 7: V_VT(&Value) = VT_BSTR; V_BSTR(&Value) = SysAllocString(L" "); break;
        case 8: V_VT(&Value) = VT_I4; V_I4(&Value) = 0; break;
        case 9: V_VT(&Value) = VT_I4; V_I4(&Value) = 1; break;
        case 10: V_VT(&Value) = VT_BOOL; V_BOOL(&Value) = VARIANT_FALSE; break;
        case 11: V_VT(&Value) = VT_DISPATCH; V_DISPATCH(&Value) = NULL; break;
        case 12: V_VT(&Value) = VT_UNKNOWN; V_UNKNOWN(&Value) = NULL; break;
        case 13: V_VT(&Value) = VT_VARIANT | VT_BYREF; V_VARIANTREF(&Value) = &Inner; break;
        case 14:
            V_VT(&Inner) = VT_ERROR;
            V_ERROR(&Inner) = DISP_E_PARAMNOTFOUND;
            V_VT(&Value) = VT_VARIANT | VT_BYREF;
            V_VARIANTREF(&Value) = &Inner;
            break;
        case 15: V_VT(&Value) = VT_BSTR | VT_BYREF; V_BSTRREF(&Value) = &Text; break;
        case 16:
            V_VT(&Inner) = VT_BSTR;
            V_BSTR(&Inner) = NULL;
            V_VT(&Value) = VT_BSTR | VT_BYREF;
            V_BSTRREF(&Value) = &V_BSTR(&Inner);
            break;
    }
    return Value;
}

static ITaskService *Create(void)
{
    ITaskService *Service = NULL;
    HRESULT Result;

    Result = CoCreateInstance(&CLSID_TaskScheduler, NULL, CLSCTX_INPROC_SERVER, &IID_ITaskService, (void **)&Service);
    ok(Result == S_OK, "0x%08lx\n", Result);
    return Service;
}

static void TestConnect(void)
{
    static const PCSTR Names[] = { "server", "user", "domain", "password" };
    static const PCWSTR Servers[] = { L".", L"\\\\." };
    IID NoInterface = {0};
    VARIANT Values[4], Empty;
    VARIANT_BOOL Connected;
    ITaskService *Service;
    DISPPARAMS Params;
    HRESULT Result;
    ULONG i, j;

    VariantInit(&Empty);
    for (i = 0; i < _countof(Names); i++)
    {
        for (j = 0; j < _countof(Forms); j++)
        {
            if (!(Service = Create()))
                return;
            Values[0] = Values[1] = Values[2] = Values[3] = Empty;
            Values[i] = Make(j);
            Result = ITaskService_Connect(Service, Values[0], Values[1], Values[2], Values[3]);
            Connected = 0x55;
            ITaskService_get_Connected(Service, &Connected);
            Check("connect %s %s: %08lx %d", Names[i], Forms[j], Result, Connected);
            VariantClear(&Values[i]);
            ITaskService_Release(Service);
        }
    }
    for (i = 0; i < _countof(Servers); i++)
    {
        if (!(Service = Create()))
            return;
        V_VT(&Values[0]) = VT_BSTR;
        V_BSTR(&Values[0]) = SysAllocString(Servers[i]);
        Result = ITaskService_Connect(Service, Values[0], Empty, Empty, Empty);
        Connected = 0x55;
        ITaskService_get_Connected(Service, &Connected);
        Check("connect to %ls: %08lx %d", Servers[i], Result, Connected);
        VariantClear(&Values[0]);
        ITaskService_Release(Service);
    }
    for (i = 0; i <= _countof(Values); i++)
    {
        if (!(Service = Create()))
            return;
        for (j = 0; j < _countof(Values); j++)
            Values[j] = Make(2);
        memset(&Params, 0, sizeof(Params));
        Params.rgvarg = Values;
        Params.cArgs = i;
        Result = ITaskService_Invoke(Service, 4, &NoInterface, LOCALE_USER_DEFAULT, DISPATCH_METHOD, &Params, NULL, NULL, NULL);
        Connected = 0x55;
        ITaskService_get_Connected(Service, &Connected);
        Check("invoke connect with %lu omitted: %08lx %d", i, Result, Connected);
        ITaskService_Release(Service);
    }
}

static void TestFolder(ITaskFolder *Root)
{
    BSTR Name = SysAllocString(L"LntArguments");
    ITaskFolder *Folder;
    HRESULT Result;
    VARIANT Value;
    ULONG i;

    for (i = 0; i < _countof(Forms); i++)
    {
        Value = Make(i);
        Folder = NULL;
        Result = ITaskFolder_CreateFolder(Root, Name, Value, &Folder);
        Check("folder sddl %s: %08lx %d", Forms[i], Result, Folder != NULL);
        if (Folder)
            ITaskFolder_Release(Folder);
        ITaskFolder_DeleteFolder(Root, Name, 0);
        VariantClear(&Value);
    }
    SysFreeString(Name);
}

static void TestMissing(ITaskService *Service, ITaskFolder *Root)
{
    static const PCWSTR Paths[] = { L"LntNo", L"\\LntNo", L"LntNo\\LntNo", L"\\LntNo\\LntNo", L"Microsoft\\LntNo", L"\\Microsoft\\LntNo" };
    IRegisteredTask *Task;
    ITaskFolder *Folder;
    HRESULT Result;
    BSTR Path;
    ULONG i;

    for (i = 0; i < _countof(Paths); i++)
    {
        Path = SysAllocString(Paths[i]);
        Folder = NULL;
        Result = ITaskService_GetFolder(Service, Path, &Folder);
        Check("service folder %ls: %08lx", Paths[i], Result);
        if (Folder)
            ITaskFolder_Release(Folder);
        Folder = NULL;
        Result = ITaskFolder_GetFolder(Root, Path, &Folder);
        Check("folder %ls: %08lx", Paths[i], Result);
        if (Folder)
            ITaskFolder_Release(Folder);
        Task = NULL;
        Result = ITaskFolder_GetTask(Root, Path, &Task);
        Check("task %ls: %08lx", Paths[i], Result);
        if (Task)
            IRegisteredTask_Release(Task);
        Check("delete folder %ls: %08lx", Paths[i], ITaskFolder_DeleteFolder(Root, Path, 0));
        Check("delete task %ls: %08lx", Paths[i], ITaskFolder_DeleteTask(Root, Path, 0));
        SysFreeString(Path);
    }
    Path = SysAllocString(L"Microsoft");
    Task = NULL;
    Result = ITaskFolder_GetTask(Root, Path, &Task);
    Check("task that is a folder: %08lx", Result);
    if (Task)
        IRegisteredTask_Release(Task);
    SysFreeString(Path);
}

static PWSTR OwnSid(void)
{
    union { TOKEN_USER User; BYTE Bytes[256]; } Buffer;
    PWSTR Text = NULL;
    HANDLE Token;
    DWORD Size;

    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &Token))
        return NULL;
    if (GetTokenInformation(Token, TokenUser, &Buffer, sizeof(Buffer), &Size))
        ConvertSidToStringSidW(Buffer.User.User.Sid, &Text);
    CloseHandle(Token);
    return Text;
}

static PCSTR Classify(PCWSTR Text, PCWSTR Own)
{
    WCHAR Name[256], Domain[256], Full[520];
    DWORD NameSize = _countof(Name), DomainSize = _countof(Domain);
    SID_NAME_USE Use;
    PSID Sid = NULL;
    BOOL Found;

    if (!Text)
        return "none";
    if (!wcscmp(Text, Own))
        return "sid";
    Found = ConvertStringSidToSidW(Own, &Sid) && LookupAccountSidW(NULL, Sid, Name, &NameSize, Domain, &DomainSize, &Use);
    LocalFree(Sid);
    if (!Found)
        return "unknown";
    _snwprintf(Full, _countof(Full), L"%s\\%s", Domain, Name);
    return !wcscmp(Text, Name) ? "name" : !wcscmp(Text, Full) ? "domain and name" : "other";
}

static void TestAccounts(ITaskService *Service)
{
    static const PCWSTR Sids[] = { L"S-1-5-18", L"S-1-5-19", L"S-1-5-4", L"S-1-5-32-544", L"S-1-5-21-1-2-3-1000", L"BA", L"SYSTEM", L"nobody" };
    ITaskDefinition *Definition = NULL;
    IPrincipal *Principal = NULL;
    PWSTR Own = OwnSid();
    BSTR Value, Text;
    ULONG i;

    ok(Own != NULL, "%lu\n", GetLastError());
    if (ITaskService_NewTask(Service, 0, &Definition) == S_OK && ITaskDefinition_get_Principal(Definition, &Principal) == S_OK && Own)
    {
        for (i = 0; i <= _countof(Sids); i++)
        {
            Value = SysAllocString(i < _countof(Sids) ? Sids[i] : Own);
            Text = NULL;
            IPrincipal_put_UserId(Principal, Value);
            IPrincipal_get_UserId(Principal, &Text);
            if (i < _countof(Sids))
                Check("user %ls: %ls", Value, Text ? Text : L"none");
            else
                Check("own user: %s", Classify(Text, Own));
            SysFreeString(Text);
            Text = NULL;
            IPrincipal_put_GroupId(Principal, Value);
            IPrincipal_get_GroupId(Principal, &Text);
            if (i < _countof(Sids))
                Check("group %ls: %ls", Value, Text ? Text : L"none");
            else
                Check("own group: %s", Classify(Text, Own));
            SysFreeString(Text);
            SysFreeString(Value);
        }
    }
    if (Principal)
        IPrincipal_Release(Principal);
    if (Definition)
        ITaskDefinition_Release(Definition);
    LocalFree(Own);
}

static void CheckUser(PCSTR Name, IRegisteredTask *Task, PCWSTR Own)
{
    ITaskDefinition *Definition = NULL;
    TASK_LOGON_TYPE Logon = -1;
    IPrincipal *Principal = NULL;
    BSTR User = NULL;

    if (Task && IRegisteredTask_get_Definition(Task, &Definition) == S_OK)
    {
        if (ITaskDefinition_get_Principal(Definition, &Principal) == S_OK)
        {
            IPrincipal_get_UserId(Principal, &User);
            IPrincipal_get_LogonType(Principal, &Logon);
            IPrincipal_Release(Principal);
        }
        ITaskDefinition_Release(Definition);
    }
    Check("%s user: %s %d", Name, Classify(User, Own), Logon);
    SysFreeString(User);
}

static void TestRegister(ITaskService *Service, ITaskFolder *Root)
{
    static const WCHAR Xml[] =
        L"<Task version=\"1.2\" xmlns=\"http://schemas.microsoft.com/windows/2004/02/mit/task\">"
        L"<Actions><Exec><Command>cmd.exe</Command></Exec></Actions></Task>";
    static const PCSTR Names[] = { "user", "password", "sddl" };
    BSTR Name = SysAllocString(L"LntArgumentsTask"), Text = SysAllocString(Xml);
    ITaskDefinition *Definition = NULL;
    IRegisteredTask *Task;
    VARIANT Values[3];
    PWSTR Own;
    HRESULT Result;
    ULONG i, j, k;

    Result = ITaskService_NewTask(Service, 0, &Definition);
    ok(Result == S_OK, "0x%08lx\n", Result);
    if (Result != S_OK)
        return;
    Result = ITaskDefinition_put_XmlText(Definition, Text);
    ok(Result == S_OK, "0x%08lx\n", Result);
    for (i = 0; i < _countof(Names); i++)
    {
        for (j = 0; j < _countof(Forms); j++)
        {
            for (k = 0; k < _countof(Values); k++)
                VariantInit(&Values[k]);
            Values[i] = Make(j);
            Task = NULL;
            Result = ITaskFolder_RegisterTaskDefinition(Root, Name, Definition, TASK_CREATE_OR_UPDATE, Values[0], Values[1],
                                                        TASK_LOGON_INTERACTIVE_TOKEN, Values[2], &Task);
            Check("definition %s %s: %08lx %d", Names[i], Forms[j], Result, Task != NULL);
            if (Task)
                IRegisteredTask_Release(Task);
            ITaskFolder_DeleteTask(Root, Name, 0);
            Task = NULL;
            Result = ITaskFolder_RegisterTask(Root, Name, Text, TASK_CREATE_OR_UPDATE, Values[0], Values[1],
                                              TASK_LOGON_INTERACTIVE_TOKEN, Values[2], &Task);
            Check("text %s %s: %08lx %d", Names[i], Forms[j], Result, Task != NULL);
            if (Task)
                IRegisteredTask_Release(Task);
            ITaskFolder_DeleteTask(Root, Name, 0);
            VariantClear(&Values[i]);
        }
    }
    for (k = 0; k < _countof(Values); k++)
        VariantInit(&Values[k]);
    V_VT(&Values[0]) = VT_BSTR;
    Own = OwnSid();
    ok(Own != NULL, "%lu\n", GetLastError());
    V_BSTR(&Values[0]) = SysAllocString(Own);
    Task = NULL;
    Result = ITaskFolder_RegisterTaskDefinition(Root, Name, Definition, TASK_CREATE_OR_UPDATE, Values[0], Values[1],
                                                TASK_LOGON_INTERACTIVE_TOKEN, Values[2], &Task);
    ok(Result == S_OK, "0x%08lx\n", Result);
    CheckUser("definition", Task, Own);
    if (Task)
        IRegisteredTask_Release(Task);
    ITaskFolder_DeleteTask(Root, Name, 0);
    Task = NULL;
    Result = ITaskFolder_RegisterTask(Root, Name, Text, TASK_CREATE_OR_UPDATE, Values[0], Values[1],
                                      TASK_LOGON_INTERACTIVE_TOKEN, Values[2], &Task);
    ok(Result == S_OK, "0x%08lx\n", Result);
    CheckUser("text", Task, Own);
    if (Task)
        IRegisteredTask_Release(Task);
    ITaskFolder_DeleteTask(Root, Name, 0);
    VariantClear(&Values[0]);
    LocalFree(Own);
    ITaskDefinition_Release(Definition);
    SysFreeString(Text);
    SysFreeString(Name);
}

START_TEST(Arguments)
{
    BSTR Path = SysAllocString(L"\\");
    ITaskService *Service;
    ITaskFolder *Root = NULL;
    HRESULT Result;
    VARIANT Empty;

    CoInitialize(NULL);
    TestConnect();
    if ((Service = Create()))
    {
        VariantInit(&Empty);
        Result = ITaskService_Connect(Service, Empty, Empty, Empty, Empty);
        ok(Result == S_OK, "0x%08lx\n", Result);
        Result = ITaskService_GetFolder(Service, Path, &Root);
        ok(Result == S_OK, "0x%08lx\n", Result);
        if (Root)
        {
            TestFolder(Root);
            TestMissing(Service, Root);
            TestAccounts(Service);
            TestRegister(Service, Root);
            ITaskFolder_Release(Root);
        }
        ITaskService_Release(Service);
    }
    ok(Line == _countof(Expected), "%lu lines, %u expected\n", Line, (unsigned)_countof(Expected));
    SysFreeString(Path);
    CoUninitialize();
}
