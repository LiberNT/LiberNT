/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test for setting the security attributes of a token and for what its copies keep of them
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include <sddl.h>
#include <tlhelp32.h>

/* TOKEN_SECURITY_ATTRIBUTES_AND_OPERATION_INFORMATION and what it points at, from phnt ntseapi.h (System Informer) */
typedef struct _TEST_ATTRIBUTE
{
    UNICODE_STRING Name;
    USHORT ValueType;
    USHORT Reserved;
    ULONG Flags;
    ULONG ValueCount;
    PVOID Values;
} TEST_ATTRIBUTE;

typedef struct _TEST_ATTRIBUTES
{
    USHORT Version;
    USHORT Reserved;
    ULONG AttributeCount;
    TEST_ATTRIBUTE *Attributes;
} TEST_ATTRIBUTES;

typedef struct _TEST_CHANGE
{
    TEST_ATTRIBUTES *Attributes;
    ULONG *Operations;
} TEST_CHANGE;

enum { None, ReplaceAll, Add, Delete, Replace };

#define NUMBERS CLAIM_SECURITY_ATTRIBUTE_TYPE_UINT64
#define TEXTS CLAIM_SECURITY_ATTRIBUTE_TYPE_STRING
#define ATTRIBUTE(Name, Type, Flags, Count, Values) \
    { RTL_CONSTANT_STRING(L##Name), Type, 0, Flags, Count, Values }

static ULONG64 Numbers[] = { 1, 2, 3 };
static ULONG64 SameNumbers[] = { 9, 9 };
static UNICODE_STRING Texts[] = { RTL_CONSTANT_STRING(L"One"), RTL_CONSTANT_STRING(L"Three") };
static UNICODE_STRING EmptyText[] = { RTL_CONSTANT_STRING(L"") };

static TEST_ATTRIBUTE A12 = ATTRIBUTE("T://A", NUMBERS, 0, 2, Numbers);
static TEST_ATTRIBUTE LowerA1 = ATTRIBUTE("t://a", NUMBERS, 0, 1, Numbers);
static TEST_ATTRIBUTE A1 = ATTRIBUTE("T://A", NUMBERS, 0, 1, Numbers);
static TEST_ATTRIBUTE A3 = ATTRIBUTE("T://A", NUMBERS, 0, 1, &Numbers[2]);
static TEST_ATTRIBUTE ANone = ATTRIBUTE("T://A", NUMBERS, 0, 0, NULL);
static TEST_ATTRIBUTE ASigned = ATTRIBUTE("T://A", CLAIM_SECURITY_ATTRIBUTE_TYPE_INT64, 0, 1, Numbers);
static TEST_ATTRIBUTE B1 = ATTRIBUTE("T://B", NUMBERS, 0, 1, Numbers);
static TEST_ATTRIBUTE S = ATTRIBUTE("T://S", TEXTS, 0, 2, Texts);
static TEST_ATTRIBUTE Kept = ATTRIBUTE("T://K", NUMBERS, CLAIM_SECURITY_ATTRIBUTE_NON_INHERITABLE, 1, Numbers);
static TEST_ATTRIBUTE Ignored = ATTRIBUTE("T://I", NUMBERS, 0x40 /* not compared */, 1, Numbers);
static TEST_ATTRIBUTE Empty = ATTRIBUTE("T://E", TEXTS, 0, 1, EmptyText);
static TEST_ATTRIBUTE Same = ATTRIBUTE("T://D", NUMBERS, 0, 2, SameNumbers);
static TEST_ATTRIBUTE Nameless = ATTRIBUTE("", NUMBERS, 0, 1, Numbers);
static TEST_ATTRIBUTE BadFlag = ATTRIBUTE("T://F", NUMBERS, 0x100, 1, Numbers);
static TEST_ATTRIBUTE HighFlag = ATTRIBUTE("T://F", NUMBERS, 0x80010080, 1, Numbers);
static TEST_ATTRIBUTE BadType = ATTRIBUTE("T://F", 7, 0, 1, Numbers);
static TEST_ATTRIBUTE NoType = ATTRIBUTE("T://F", 0, 0, 1, Numbers);
static TEST_ATTRIBUTE Flag = ATTRIBUTE("T://F", CLAIM_SECURITY_ATTRIBUTE_TYPE_BOOLEAN, 0, 1, Numbers);
static TEST_ATTRIBUTE Reserved = { RTL_CONSTANT_STRING(L"T://R"), NUMBERS, 7, 0, 1, Numbers };
static TEST_ATTRIBUTE Unreadable = ATTRIBUTE("T://U", NUMBERS, 0, 1, (PVOID)8);

static const struct
{
    PCSTR What;
    TEST_ATTRIBUTE *Before;
    ULONG Count;
    TEST_ATTRIBUTE *Changes[3];
    ULONG Operations[3];
    NTSTATUS Status;
    PCWSTR After;
    ULONG Length;
} Cases[] =
{
    { "add", NULL, 1, { &A12 }, { Add }, STATUS_SUCCESS, L"TSA://ProcUnique T://A/2/0=1,2,", 176 },
    { "add texts", NULL, 1, { &S }, { Add }, STATUS_SUCCESS, L"TSA://ProcUnique T://S/3/0=One,Three,", 208 },
    { "add three", NULL, 3, { &A12, &B1, &S }, { Add, Add, Add }, STATUS_SUCCESS,
      L"TSA://ProcUnique T://A/2/0=1,2, T://B/2/0=1, T://S/3/0=One,Three,", 344 },
    { "add a boolean", NULL, 1, { &Flag }, { Add }, STATUS_SUCCESS, L"TSA://ProcUnique T://F/6/0=1," },
    { "add an empty text", NULL, 1, { &Empty }, { Add }, STATUS_INVALID_PARAMETER, L"TSA://ProcUnique " },
    { "add no values", NULL, 1, { &ANone }, { Add }, STATUS_INVALID_PARAMETER, L"TSA://ProcUnique " },
    { "add a value twice", NULL, 1, { &Same }, { Add }, STATUS_OBJECT_NAME_COLLISION, L"TSA://ProcUnique " },
    { "add an attribute twice", NULL, 2, { &A12, &A12 }, { Add, Add }, STATUS_OBJECT_NAME_COLLISION, L"TSA://ProcUnique " },
    { "add what is there", &A12, 1, { &A12 }, { Add }, STATUS_OBJECT_NAME_COLLISION, L"TSA://ProcUnique T://A/2/0=1,2," },
    { "add what is there, other case", &A12, 1, { &LowerA1 }, { Add }, STATUS_OBJECT_NAME_COLLISION,
      L"TSA://ProcUnique T://A/2/0=1,2," },
    { "add a value", &A12, 1, { &A3 }, { Add }, STATUS_SUCCESS, L"TSA://ProcUnique T://A/2/0=1,2,3," },
    { "add another type", &A12, 1, { &ASigned }, { Add }, STATUS_INVALID_PARAMETER, L"TSA://ProcUnique T://A/2/0=1,2," },
    { "add without a name", NULL, 1, { &Nameless }, { Add }, STATUS_INVALID_PARAMETER, L"TSA://ProcUnique " },
    { "add a refused flag", NULL, 1, { &BadFlag }, { Add }, STATUS_INVALID_PARAMETER, L"TSA://ProcUnique " },
    { "add other flags", NULL, 1, { &HighFlag }, { Add }, STATUS_SUCCESS, L"TSA://ProcUnique T://F/2/80010080=1," },
    { "add an unknown type", NULL, 1, { &BadType }, { Add }, STATUS_NOT_SUPPORTED, L"TSA://ProcUnique " },
    { "add no type", NULL, 1, { &NoType }, { Add }, STATUS_NOT_SUPPORTED, L"TSA://ProcUnique " },
    { "add with a reserved value", NULL, 1, { &Reserved }, { Add }, STATUS_INVALID_PARAMETER, L"TSA://ProcUnique " },
    { "add unreadable values", NULL, 1, { &Unreadable }, { Add }, STATUS_ACCESS_VIOLATION, L"TSA://ProcUnique " },
    { "delete a value", &A12, 1, { &A1 }, { Delete }, STATUS_SUCCESS, L"TSA://ProcUnique T://A/2/0=2," },
    { "delete a missing value", &A12, 1, { &A3 }, { Delete }, STATUS_NOT_FOUND, L"TSA://ProcUnique T://A/2/0=1,2," },
    { "delete the attribute", &A12, 1, { &ANone }, { Delete }, STATUS_SUCCESS, L"TSA://ProcUnique " },
    { "delete another type", &A12, 1, { &ASigned }, { Delete }, STATUS_INVALID_PARAMETER, L"TSA://ProcUnique T://A/2/0=1,2," },
    { "delete a missing attribute", NULL, 1, { &A12 }, { Delete }, STATUS_NOT_FOUND, L"TSA://ProcUnique " },
    { "replace", &A12, 1, { &A3 }, { Replace }, STATUS_SUCCESS, L"TSA://ProcUnique T://A/2/0=3," },
    { "replace by nothing", &A12, 1, { &ANone }, { Replace }, STATUS_SUCCESS, L"TSA://ProcUnique " },
    { "replace another type", &A12, 1, { &ASigned }, { Replace }, STATUS_INVALID_PARAMETER, L"TSA://ProcUnique T://A/2/0=1,2," },
    { "replace a missing attribute", NULL, 1, { &A12 }, { Replace }, STATUS_SUCCESS, L"TSA://ProcUnique T://A/2/0=1,2," },
    { "replace twice", NULL, 2, { &A12, &A12 }, { Replace, Replace }, STATUS_SUCCESS, L"TSA://ProcUnique T://A/2/0=1,2," },
    { "replace all", &S, 2, { &A12, &B1 }, { ReplaceAll, Add }, STATUS_SUCCESS, L"T://A/2/0=1,2, T://B/2/0=1," },
    { "replace all, another type", &A12, 1, { &ASigned }, { ReplaceAll }, STATUS_INVALID_PARAMETER, L"TSA://ProcUnique T://A/2/0=1,2," },
    { "replace all after another", &S, 2, { &A12, &B1 }, { Add, ReplaceAll }, STATUS_INVALID_PARAMETER,
      L"TSA://ProcUnique T://S/3/0=One,Three," },
    { "replace all by nothing", &A12, 0, { NULL }, { ReplaceAll }, STATUS_SUCCESS, L"", 16 },
    { "add nothing", &A12, 0, { NULL }, { Add }, STATUS_INVALID_PARAMETER, L"TSA://ProcUnique T://A/2/0=1,2," },
    { "replace all twice", &A12, 2, { &A12, &B1 }, { ReplaceAll, ReplaceAll }, STATUS_SUCCESS, L"T://A/2/0=1,2, T://B/2/0=1,", 152 },
    { "replace all twice, same name", &A12, 2, { &A12, &A3 }, { ReplaceAll, ReplaceAll }, STATUS_SUCCESS, L"T://A/2/0=3,", 80 },
    { "no operation", NULL, 2, { &A12, &B1 }, { None, Add }, STATUS_SUCCESS, L"TSA://ProcUnique T://B/2/0=1," },
    { "unknown operation", NULL, 2, { &A12, &B1 }, { Add, 5 }, STATUS_INVALID_PARAMETER, L"TSA://ProcUnique " },
    { "add, then a failure", NULL, 2, { &A12, &B1 }, { Add, Delete }, STATUS_NOT_FOUND, L"TSA://ProcUnique " },
    { "add, then delete", NULL, 2, { &A12, &A12 }, { Add, Delete }, STATUS_SUCCESS, L"TSA://ProcUnique " },
};

static
NTSTATUS
ChangeAttributes(
    _In_ HANDLE Token,
    _In_ ULONG Count,
    _In_reads_(Count) TEST_ATTRIBUTE *const *Changes,
    _In_reads_(Count) const ULONG *Operations)
{
    TEST_ATTRIBUTE List[3];
    ULONG Copies[3];
    TEST_ATTRIBUTES Attributes = { 1, 0, Count, Count ? List : NULL };
    TEST_CHANGE Change = { &Attributes, Copies };
    ULONG Index;

    CopyMemory(Copies, Operations, sizeof(Copies));
    for (Index = 0; Index < Count; Index++)
        List[Index] = *Changes[Index];
    return NtSetInformationToken(Token, TokenSecurityAttributes, &Change, sizeof(Change));
}

static
VOID
Append(
    _Inout_updates_(Size) PWSTR Text,
    _In_ SIZE_T Size,
    _In_ PCWSTR Format,
    ...)
{
    const SIZE_T Length = wcslen(Text);
    va_list Arguments;

    va_start(Arguments, Format);
    _vsnwprintf(Text + Length, Size - Length - 1, Format, Arguments);
    va_end(Arguments);
    Text[Size - 1] = UNICODE_NULL;
}

static
VOID
CheckAttributes(
    _In_ PCSTR What,
    _In_ HANDLE Token,
    _In_ PCWSTR Expected,
    _In_ ULONG ExpectedLength)
{
    ULONG64 Buffer[128];
    TEST_ATTRIBUTES *Answer = (TEST_ATTRIBUTES *)Buffer;
    WCHAR Text[512] = L"", Others[480] = L"";
    ULONG Length, Index, Value;
    NTSTATUS Status;

    Status = NtQuerySecurityAttributesToken(Token, NULL, 0, Buffer, sizeof(Buffer), &Length);
    ok(Status == STATUS_SUCCESS, "%s: the query returned 0x%lx\n", What, Status);
    if (!NT_SUCCESS(Status))
        return;
    for (Index = 0; Index < Answer->AttributeCount; Index++)
    {
        const TEST_ATTRIBUTE *Attribute = &Answer->Attributes[Index];

        if (Attribute->Name.Length == 16 * sizeof(WCHAR) && !wcsncmp(Attribute->Name.Buffer, L"TSA://ProcUnique", 16))
        {
            Append(Text, ARRAYSIZE(Text), L"TSA://ProcUnique ");
            continue;
        }
        Append(Others, ARRAYSIZE(Others), L"%ls%.*ls/%u/%lx=", *Others ? L" " : L"", Attribute->Name.Length / (int)sizeof(WCHAR),
               Attribute->Name.Buffer, Attribute->ValueType, Attribute->Flags);
        for (Value = 0; Value < Attribute->ValueCount; Value++)
        {
            if (Attribute->ValueType == TEXTS)
            {
                const UNICODE_STRING *String = (const UNICODE_STRING *)Attribute->Values + Value;

                Append(Others, ARRAYSIZE(Others), L"%.*ls,", String->Length / (int)sizeof(WCHAR), String->Buffer);
            }
            else
            {
                Append(Others, ARRAYSIZE(Others), L"%I64u,", ((const ULONG64 *)Attribute->Values)[Value]);
            }
        }
    }
    Append(Text, ARRAYSIZE(Text), L"%ls", Others);
    ok(!wcscmp(Text, Expected), "%s: the token has \"%ls\", expected \"%ls\"\n", What, Text, Expected);
    if (ExpectedLength && sizeof(PVOID) == 8)
        ok(Length == ExpectedLength, "%s: %lu bytes, expected %lu\n", What, Length, ExpectedLength);
}

static
HANDLE
CopyToken(
    _In_ HANDLE Token,
    _In_ TOKEN_TYPE Type)
{
    HANDLE Copy = NULL;

    ok(DuplicateTokenEx(Token, TOKEN_ALL_ACCESS, NULL, SecurityImpersonation, Type, &Copy),
       "DuplicateTokenEx failed, error %lu\n", GetLastError());
    return Copy;
}

static
BOOL
EnablePrivilege(
    _In_ HANDLE Token,
    _In_ PCSTR Name)
{
    TOKEN_PRIVILEGES Privileges = { 1 };

    Privileges.Privileges[0].Attributes = SE_PRIVILEGE_ENABLED;
    return LookupPrivilegeValueA(NULL, Name, &Privileges.Privileges[0].Luid) &&
           AdjustTokenPrivileges(Token, FALSE, &Privileges, 0, NULL, NULL) && GetLastError() == ERROR_SUCCESS;
}

static
BOOL
ImpersonateSystem(VOID)
{
    SID High = { SID_REVISION, 1, { SECURITY_MANDATORY_LABEL_AUTHORITY }, { SECURITY_MANDATORY_HIGH_RID } };
    TOKEN_MANDATORY_LABEL Label = { { &High, SE_GROUP_INTEGRITY } };
    PROCESSENTRY32W Entry = { sizeof(Entry) };
    HANDLE Snapshot, Process, Token = NULL, Copy = NULL;
    BOOL More, Ret = FALSE;

    Snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    for (More = Process32FirstW(Snapshot, &Entry); More && _wcsicmp(Entry.szExeFile, L"winlogon.exe");
         More = Process32NextW(Snapshot, &Entry))
        ;
    CloseHandle(Snapshot);
    if (!More)
        return FALSE;
    Process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, Entry.th32ProcessID);
    if (Process && OpenProcessToken(Process, TOKEN_DUPLICATE | TOKEN_QUERY, &Token) &&
        DuplicateTokenEx(Token, TOKEN_ALL_ACCESS, NULL, SecurityImpersonation, TokenImpersonation, &Copy))
    {
        Ret = EnablePrivilege(Copy, SE_TCB_NAME) && EnablePrivilege(Copy, SE_ASSIGNPRIMARYTOKEN_NAME) &&
              EnablePrivilege(Copy, SE_INCREASE_QUOTA_NAME) &&
              /* FIXME: LiberNT lowers a token of higher integrity than the process to SecurityIdentification */
              SetTokenInformation(Copy, TokenIntegrityLevel, &Label, sizeof(Label)) && SetThreadToken(NULL, Copy);
    }
    if (Copy)
        CloseHandle(Copy);
    if (Token)
        CloseHandle(Token);
    if (Process)
        CloseHandle(Process);
    return Ret;
}

static
VOID
TestCopies(
    _In_ HANDLE Own)
{
    static TEST_ATTRIBUTE *const Changes[] = { &A12, &Kept, &S };
    static const ULONG Operations[] = { Add, Add, Add };
    static const WCHAR All[] = L"TSA://ProcUnique T://A/2/0=1,2, T://K/2/1=1, T://S/3/0=One,Three,";
    WCHAR Path[MAX_PATH];
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Process;
    ULONG64 Buffer[64];
    TEST_ATTRIBUTES *Answer = (TEST_ATTRIBUTES *)Buffer;
    UNICODE_STRING Names[2];
    HANDLE Token, Copy;
    ULONG Length;
    BOOL Ret;

    Token = CopyToken(Own, TokenPrimary);
    ok_ntstatus(ChangeAttributes(Token, 3, Changes, Operations), STATUS_SUCCESS);
    CheckAttributes("token", Token, All, 0);

    Copy = CopyToken(Token, TokenPrimary);
    CheckAttributes("primary copy", Copy, All, 0);
    ok_ntstatus(ChangeAttributes(Copy, 1, Changes, (const ULONG[3]){ Delete }), STATUS_SUCCESS);
    CheckAttributes("changed copy", Copy, L"TSA://ProcUnique T://K/2/1=1, T://S/3/0=One,Three,", 0);
    CheckAttributes("token of a changed copy", Token, All, 0);
    CloseHandle(Copy);
    Copy = CopyToken(Token, TokenImpersonation);
    CheckAttributes("impersonation copy", Copy, All, 0);
    CloseHandle(Copy);
    ok_ntstatus(NtFilterToken(Token, 0, NULL, NULL, NULL, &Copy), STATUS_SUCCESS);
    CheckAttributes("filtered copy", Copy, All, 0);
    CloseHandle(Copy);

    RtlInitUnicodeString(&Names[0], L"T://S");
    RtlInitUnicodeString(&Names[1], L"t://a");
    ok_ntstatus(NtQuerySecurityAttributesToken(Token, Names, 2, Buffer, sizeof(Buffer), &Length), STATUS_SUCCESS);
    ok(Answer->AttributeCount == 2 && Answer->Attributes[0].ValueType == TEXTS && Answer->Attributes[1].ValueType == NUMBERS,
       "The attributes are not in the order they were asked in\n");
    RtlInitUnicodeString(&Names[1], L"T://Z");
    ok_ntstatus(NtQuerySecurityAttributesToken(Token, Names, 2, Buffer, sizeof(Buffer), &Length), STATUS_NOT_FOUND);
    ok_long(Length, 0);

    GetModuleFileNameW(NULL, Path, ARRAYSIZE(Path));
    Ret = CreateProcessAsUserW(Token, Path, NULL, NULL, NULL, FALSE, CREATE_SUSPENDED | CREATE_NO_WINDOW, NULL, NULL, &Startup, &Process);
    ok(Ret, "CreateProcessAsUserW failed, error %lu\n", GetLastError());
    ok(RevertToSelf(), "RevertToSelf failed, error %lu\n", GetLastError());
    if (Ret)
    {
        ok(OpenProcessToken(Process.hProcess, TOKEN_QUERY, &Copy), "OpenProcessToken failed, error %lu\n", GetLastError());
        CheckAttributes("process", Copy, L"TSA://ProcUnique T://A/2/0=1,2, T://S/3/0=One,Three,", 0);
        CloseHandle(Copy);
        TerminateProcess(Process.hProcess, 0);
        WaitForSingleObject(Process.hProcess, INFINITE);
        CloseHandle(Process.hThread);
        CloseHandle(Process.hProcess);
    }
    CloseHandle(Token);
}

#define ASKED_COUNT 107300

static
VOID
TestMany(
    _In_ HANDLE Own)
{
    static ULONG64 Values[5000];
    static TEST_ATTRIBUTE List[300];
    static WCHAR Names[ARRAYSIZE(List)][16];
    static ULONG Operations[ARRAYSIZE(List)];
    TEST_ATTRIBUTES Attributes = { 1, 0, ARRAYSIZE(List), List };
    TEST_CHANGE Change = { &Attributes, Operations };
    static ULONG64 Answer[8192];
    PUNICODE_STRING Asked;
    HANDLE Token;
    ULONG Index, Length = 0;

    for (Index = 0; Index < ARRAYSIZE(Values); Index++)
        Values[Index] = Index;
    for (Index = 0; Index < ARRAYSIZE(List); Index++)
    {
        List[Index] = B1;
        swprintf(Names[Index], ARRAYSIZE(Names[Index]), L"T://%lu", Index);
        RtlInitUnicodeString(&List[Index].Name, Names[Index]);
        Operations[Index] = Add;
    }
    Token = CopyToken(Own, TokenPrimary);
    ok_ntstatus(NtSetInformationToken(Token, TokenSecurityAttributes, &Change, sizeof(Change)), STATUS_SUCCESS);
    ok_ntstatus(NtQuerySecurityAttributesToken(Token, NULL, 0, NULL, 0, &Length), STATUS_BUFFER_TOO_SMALL);
    ok(Length > ARRAYSIZE(List) * sizeof(TEST_ATTRIBUTE), "%lu bytes for %lu attributes\n", Length, (ULONG)ARRAYSIZE(List));
    CloseHandle(Token);

    List[0].ValueCount = ARRAYSIZE(Values);
    List[0].Values = Values;
    Attributes.AttributeCount = 1;
    Token = CopyToken(Own, TokenPrimary);
    ok_ntstatus(NtSetInformationToken(Token, TokenSecurityAttributes, &Change, sizeof(Change)), STATUS_SUCCESS);

    /* The answer would be longer than 4 GB, which its length cannot say */
    Asked = HeapAlloc(GetProcessHeap(), 0, ASKED_COUNT * sizeof(*Asked));
    ok(Asked != NULL, "HeapAlloc failed\n");
    for (Index = 0; Asked && Index < ASKED_COUNT; Index++)
        Asked[Index] = List[0].Name;
    ok_ntstatus(NtQuerySecurityAttributesToken(Token, Asked, ASKED_COUNT, Answer, sizeof(Answer), &Length), STATUS_BUFFER_TOO_SMALL);
    HeapFree(GetProcessHeap(), 0, Asked);
    CloseHandle(Token);
}

static
VOID
TestNoAttributes(
    _In_ HANDLE Own)
{
    static TEST_ATTRIBUTE *const Changes[] = { &A12 };
    static const ULONG Operations[3] = { Add };
    ULONG Operation;
    TEST_CHANGE Change = { NULL, &Operation };
    TEST_ATTRIBUTE Given = B1;
    TEST_ATTRIBUTES Wrong = { 2, 0, 1, &Given };
    HANDLE Token = CopyToken(Own, TokenPrimary);

    ok_ntstatus(ChangeAttributes(Token, 1, Changes, Operations), STATUS_SUCCESS);
    Operation = Add;
    ok_ntstatus(NtSetInformationToken(Token, TokenSecurityAttributes, &Change, sizeof(Change)), STATUS_INVALID_PARAMETER);
    ok_ntstatus(NtSetInformationToken(Token, TokenSecurityAttributes, &Change, sizeof(Change) - 1), STATUS_INFO_LENGTH_MISMATCH);
    Change.Attributes = &Wrong;
    ok_ntstatus(NtSetInformationToken(Token, TokenSecurityAttributes, &Change, sizeof(Change)), STATUS_INVALID_PARAMETER);
    Wrong.Version = 1;
    Change.Operations = NULL;
    ok_ntstatus(NtSetInformationToken(Token, TokenSecurityAttributes, &Change, sizeof(Change)), STATUS_INVALID_PARAMETER);
    Change.Attributes = NULL;
    Change.Operations = &Operation;
    CheckAttributes("add no list", Token, L"TSA://ProcUnique T://A/2/0=1,2,", 0);
    Operation = ReplaceAll;
    ok_ntstatus(NtSetInformationToken(Token, TokenSecurityAttributes, &Change, sizeof(Change)), STATUS_SUCCESS);
    CheckAttributes("replace all by no list", Token, L"", 16);
    CloseHandle(Token);
}

static
VOID
CheckSame(
    _In_ PCSTR What,
    _In_ HANDLE First,
    _In_ HANDLE Second,
    _In_ BOOLEAN Expected)
{
    BOOLEAN Equal = 9;

    ok_ntstatus(NtCompareTokens(First, Second, &Equal), STATUS_SUCCESS);
    ok(Equal == Expected, "%s: equal %u, expected %u\n", What, Equal, Expected);
}

static
VOID
TestCompare(
    _In_ HANDLE Own)
{
    static TEST_ATTRIBUTE *const Changes[] = { &A12 }, *const Others[] = { &A3 }, *const Skipped[] = { &Ignored };
    static const ULONG AddOne[3] = { Add }, ReplaceOne[3] = { Replace };
    HANDLE Token = CopyToken(Own, TokenPrimary), Copy = CopyToken(Own, TokenPrimary);

    CheckSame("copies", Token, Copy, TRUE);
    ok_ntstatus(ChangeAttributes(Copy, 1, Changes, AddOne), STATUS_SUCCESS);
    CheckSame("one has an attribute", Token, Copy, FALSE);
    CheckSame("the other has an attribute", Copy, Token, FALSE);
    ok_ntstatus(ChangeAttributes(Token, 1, Changes, AddOne), STATUS_SUCCESS);
    CheckSame("both have the attribute", Token, Copy, TRUE);
    ok_ntstatus(ChangeAttributes(Token, 1, Others, ReplaceOne), STATUS_SUCCESS);
    CheckSame("other values", Token, Copy, FALSE);
    ok_ntstatus(ChangeAttributes(Copy, 1, Others, ReplaceOne), STATUS_SUCCESS);
    ok_ntstatus(ChangeAttributes(Token, 1, Skipped, AddOne), STATUS_SUCCESS);
    CheckSame("one has an attribute that is not compared", Token, Copy, TRUE);
    CheckSame("the other has an attribute that is not compared", Copy, Token, TRUE);
    CloseHandle(Copy);
    CloseHandle(Token);
}

static
VOID
TestInheritance(
    _In_ HANDLE Own)
{
    static TEST_ATTRIBUTE *const Changes[] = { &Kept, &B1 };
    static const ULONG Operations[3] = { Add, Add };
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Process;
    WCHAR Path[MAX_PATH];
    HANDLE Token;
    BOOL Ret;

    ok(ImpersonateSystem(), "LocalSystem cannot be impersonated again, error %lu\n", GetLastError());
    ok_ntstatus(ChangeAttributes(Own, 2, Changes, Operations), STATUS_SUCCESS);
    ok(RevertToSelf(), "RevertToSelf failed, error %lu\n", GetLastError());
    GetModuleFileNameW(NULL, Path, ARRAYSIZE(Path));
    Ret = CreateProcessW(Path, NULL, NULL, NULL, FALSE, CREATE_SUSPENDED | CREATE_NO_WINDOW, NULL, NULL, &Startup, &Process);
    ok(Ret, "CreateProcessW failed, error %lu\n", GetLastError());
    if (!Ret)
        return;
    ok(OpenProcessToken(Process.hProcess, TOKEN_QUERY, &Token), "OpenProcessToken failed, error %lu\n", GetLastError());
    CheckAttributes("child of this process", Token, L"TSA://ProcUnique T://B/2/0=1,", 0);
    CloseHandle(Token);
    TerminateProcess(Process.hProcess, 0);
    WaitForSingleObject(Process.hProcess, INFINITE);
    CloseHandle(Process.hThread);
    CloseHandle(Process.hProcess);
}

static
NTSTATUS
CreateWithPolicy(
    _In_ HANDLE Token,
    _In_ const ULONG *Policy,
    _In_ SIZE_T Size,
    _Out_ PHANDLE Process)
{
    struct
    {
        SIZE_T TotalLength;
        PS_ATTRIBUTE Attributes[3];
    } List = { sizeof(List) };
    PRTL_USER_PROCESS_PARAMETERS Parameters;
    PS_CREATE_INFO Info = { sizeof(Info) };
    WCHAR Path[MAX_PATH];
    UNICODE_STRING Image;
    HANDLE Thread;
    NTSTATUS Status;

    *Process = NULL;
    GetModuleFileNameW(NULL, Path, ARRAYSIZE(Path));
    ok(RtlDosPathNameToNtPathName_U(Path, &Image, NULL, NULL), "RtlDosPathNameToNtPathName_U failed\n");
    Status = RtlCreateProcessParametersEx(&Parameters, &Image, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL,
                                          RTL_USER_PROCESS_PARAMETERS_NORMALIZED);
    ok_ntstatus(Status, STATUS_SUCCESS);
    List.Attributes[0].Attribute = PS_ATTRIBUTE_IMAGE_NAME;
    List.Attributes[0].Size = Image.Length;
    List.Attributes[0].ValuePtr = Image.Buffer;
    List.Attributes[1].Attribute = PS_ATTRIBUTE_TOKEN;
    List.Attributes[1].Size = sizeof(Token);
    List.Attributes[1].ValuePtr = Token;
    List.Attributes[2].Attribute = PS_ATTRIBUTE_DESKTOP_APP_POLICY;
    List.Attributes[2].Size = Size;
    List.Attributes[2].ValuePtr = (PVOID)Policy;
    Status = NtCreateUserProcess(Process, &Thread, PROCESS_ALL_ACCESS, THREAD_ALL_ACCESS, NULL, NULL, 0,
                                 THREAD_CREATE_FLAGS_CREATE_SUSPENDED, Parameters, &Info, (PPS_ATTRIBUTE_LIST)&List);
    if (NT_SUCCESS(Status))
        NtClose(Thread);
    RtlDestroyProcessParameters(Parameters);
    RtlFreeUnicodeString(&Image);
    return Status;
}

static
VOID
TestPolicy(
    _In_ HANDLE Own)
{
    static ULONG64 Claim[] = { 0x400000005ULL };
    static UNICODE_STRING Identity[] = { RTL_CONSTANT_STRING(L"Full"), RTL_CONSTANT_STRING(L"App"), RTL_CONSTANT_STRING(L"Family") };
    static TEST_ATTRIBUTE Package = ATTRIBUTE("WIN://PKG", NUMBERS, 0, 1, Claim);
    static TEST_ATTRIBUTE Application = ATTRIBUTE("WIN://SYSAPPID", TEXTS, 0, 3, Identity);
    static TEST_ATTRIBUTE *const Changes[] = { &Package, &Application };
    static const ULONG Operations[3] = { Add, Add };
    static const struct { ULONG Policy; PCWSTR Attributes; } Kept[] =
    {
        { PROCESS_CREATION_DESKTOP_APP_BREAKAWAY_DISABLE_PROCESS_TREE,
          L"TSA://ProcUnique WIN://PKG/2/0=17179869221, WIN://SYSAPPID/3/0=Full,App,Family," },
        { PROCESS_CREATION_DESKTOP_APP_BREAKAWAY_OVERRIDE,
          L"TSA://ProcUnique WIN://PKG/2/0=17179869189, WIN://SYSAPPID/3/0=Full,App,Family," },
    };
    HANDLE Token = CopyToken(Own, TokenPrimary), Process, Child;
    NTSTATUS Status;
    ULONG Index;

    ok_ntstatus(ChangeAttributes(Token, 2, Changes, Operations), STATUS_SUCCESS);
    ok_ntstatus(CreateWithPolicy(Token, &Kept[0].Policy, sizeof(ULONG64), &Process), STATUS_INVALID_PARAMETER);
    ok_ntstatus(CreateWithPolicy(Token, (const ULONG *)2, sizeof(ULONG), &Process), STATUS_DATATYPE_MISALIGNMENT);
    ok_ntstatus(CreateWithPolicy(Token, (const ULONG *)4, sizeof(ULONG), &Process), STATUS_ACCESS_VIOLATION);
    for (Index = 0; Index < ARRAYSIZE(Kept); Index++)
    {
        Status = CreateWithPolicy(Token, &Kept[Index].Policy, sizeof(ULONG), &Process);
        ok(Status == STATUS_SUCCESS, "policy %lu: 0x%lx\n", Kept[Index].Policy, Status);
        if (!NT_SUCCESS(Status))
            continue;
        ok_ntstatus(NtOpenProcessToken(Process, TOKEN_QUERY, &Child), STATUS_SUCCESS);
        CheckAttributes("policy", Child, Kept[Index].Attributes, 0);
        NtClose(Child);
        TerminateProcess(Process, 0);
        WaitForSingleObject(Process, INFINITE);
        NtClose(Process);
    }
    CloseHandle(Token);
}

static
VOID
TestAppContainer(
    _In_ HANDLE Own)
{
    static ULONG64 One[] = { 1 };
    static TEST_ATTRIBUTE NoAllPackages = ATTRIBUTE("WIN://NOALLAPPPKG", NUMBERS, 0, 1, One);
    static TEST_ATTRIBUTE *const Change[] = { &NoAllPackages };
    static const ULONG Operation[3] = { Add };
    static const struct { PCWSTR Descriptor; BOOL Before; BOOL After; } Objects[] =
    {
        { L"O:SYG:SYD:(A;;0x1;;;WD)(A;;0x1;;;S-1-15-2-1)", TRUE, FALSE },
        { L"O:SYG:SYD:(A;;0x1;;;WD)(A;;0x1;;;S-1-15-2-2)", TRUE, TRUE },
        { L"O:SYG:SYD:(A;;0x1;;;WD)", FALSE, FALSE },
    };
    NTSTATUS (NTAPI *CreateLowBoxToken)(PHANDLE, HANDLE, ACCESS_MASK, POBJECT_ATTRIBUTES, PSID, ULONG, PSID_AND_ATTRIBUTES, ULONG, HANDLE *);
    GENERIC_MAPPING Mapping = { 1, 1, 1, 1 };
    HANDLE Container = NULL, Token;
    PSECURITY_DESCRIPTOR Descriptor;
    PSID Package = NULL;
    PRIVILEGE_SET Privileges;
    DWORD Length, Granted;
    BOOL Allowed, Expected;
    ULONG Index, Pass;

    CreateLowBoxToken = (PVOID)GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "NtCreateLowBoxToken");
    if (!CreateLowBoxToken)
    {
        skip("NtCreateLowBoxToken is not exported\n");
        return;
    }
    ok(ConvertStringSidToSidW(L"S-1-15-2-1-2-3-4-5-6-7", &Package), "The package identifier failed, error %lu\n", GetLastError());
    ok_ntstatus(CreateLowBoxToken(&Container, Own, TOKEN_ALL_ACCESS, NULL, Package, 0, NULL, 0, NULL), STATUS_SUCCESS);
    LocalFree(Package);
    if (!Container)
    {
        skip("NtCreateLowBoxToken gave no token\n");
        return;
    }
    Token = CopyToken(Container, TokenImpersonation);
    for (Pass = 0; Pass < 2; Pass++)
    {
        if (Pass)
            ok_ntstatus(ChangeAttributes(Token, 1, Change, Operation), STATUS_SUCCESS);
        for (Index = 0; Index < ARRAYSIZE(Objects); Index++)
        {
            Expected = Pass ? Objects[Index].After : Objects[Index].Before;
            if (!ConvertStringSecurityDescriptorToSecurityDescriptorW(Objects[Index].Descriptor, SDDL_REVISION_1, &Descriptor, NULL))
            {
                ok(FALSE, "%ls failed, error %lu\n", Objects[Index].Descriptor, GetLastError());
                continue;
            }
            Length = sizeof(Privileges);
            Allowed = !Expected;
            ok(AccessCheck(Descriptor, Token, 1, &Mapping, &Privileges, &Length, &Granted, &Allowed),
               "AccessCheck failed, error %lu\n", GetLastError());
            ok(Allowed == Expected, "%ls, %s the attribute: allowed %d, expected %d\n", Objects[Index].Descriptor,
               Pass ? "with" : "without", Allowed, Expected);
            LocalFree(Descriptor);
        }
    }
    CloseHandle(Token);
    CloseHandle(Container);
}

START_TEST(TokenSecurityAttributes)
{
    static TEST_ATTRIBUTE *const Change[] = { &A12 };
    static const ULONG Operation[3] = { Add };
    HANDLE Own, Token, Limited;
    NTSTATUS Status;
    ULONG Index;

    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_ALL_ACCESS, &Own))
    {
        ok(FALSE, "OpenProcessToken failed, error %lu\n", GetLastError());
        return;
    }
    Token = CopyToken(Own, TokenPrimary);
    ok_ntstatus(ChangeAttributes(Token, 1, Change, Operation), STATUS_PRIVILEGE_NOT_HELD);
    CheckAttributes("no privilege", Token, L"TSA://ProcUnique ", 104);

    EnablePrivilege(Own, SE_DEBUG_NAME);
    if (!ImpersonateSystem())
    {
        skip("LocalSystem cannot be impersonated, error %lu\n", GetLastError());
        CloseHandle(Token);
        CloseHandle(Own);
        return;
    }
    ok(DuplicateHandle(GetCurrentProcess(), Token, GetCurrentProcess(), &Limited, TOKEN_QUERY, FALSE, 0),
       "DuplicateHandle failed, error %lu\n", GetLastError());
    ok_ntstatus(ChangeAttributes(Limited, 1, Change, Operation), STATUS_ACCESS_DENIED);
    CloseHandle(Limited);
    CloseHandle(Token);

    for (Index = 0; Index < ARRAYSIZE(Cases); Index++)
    {
        Token = CopyToken(Own, TokenPrimary);
        if (Cases[Index].Before)
        {
            Status = ChangeAttributes(Token, 1, &Cases[Index].Before, Operation);
            ok(Status == STATUS_SUCCESS, "%s: the first attribute returned 0x%lx\n", Cases[Index].What, Status);
        }
        Status = ChangeAttributes(Token, Cases[Index].Count, Cases[Index].Changes, Cases[Index].Operations);
        ok(Status == Cases[Index].Status, "%s: returned 0x%lx, expected 0x%lx\n", Cases[Index].What, Status, Cases[Index].Status);
        CheckAttributes(Cases[Index].What, Token, Cases[Index].After, Cases[Index].Length);
        CloseHandle(Token);
    }
    TestNoAttributes(Own);
    TestCompare(Own);
    TestPolicy(Own);
    TestAppContainer(Own);
    TestMany(Own);
    TestCopies(Own);
    TestInheritance(Own);
    CloseHandle(Own);
}
