/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the BaseNamedObjects isolation attribute: what it takes, who keeps the prefix, and what CreateProcess passes
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#include <ndk/obfuncs.h>
#include <ndk/psfuncs.h>
#include <ndk/sefuncs.h>

static WCHAR BnoRoot[64];
static WCHAR CmdPath[MAX_PATH];
static WCHAR CmdNtPath[MAX_PATH + 4];

static ULONG
CountHandles(HANDLE Object)
{
    OBJECT_BASIC_INFORMATION Basic = {0};
    NTSTATUS Status = NtQueryObject(Object, ObjectBasicInformation, &Basic, sizeof(Basic), NULL);

    ok_ntstatus(Status, STATUS_SUCCESS);
    return Basic.HandleCount;
}

/* Every name carries the process ID, so that what a stopping process still holds is never in the way */
static PCWSTR
MakeName(PWSTR Buffer, ULONG Count, PCWSTR Name)
{
    StringCchPrintfW(Buffer, Count, L"%s%lx", Name, GetCurrentProcessId());
    return Buffer;
}

static HANDLE
MakeObject(PCWSTR Parent, PCWSTR Name, PCWSTR Child, WCHAR Type)
{
    WCHAR Path[512], Unique[256];
    UNICODE_STRING String, Target;
    OBJECT_ATTRIBUTES Attributes;
    HANDLE Handle = NULL;
    NTSTATUS Status;

    StringCchPrintfW(Path, RTL_NUMBER_OF(Path), L"%s\\%s%s", Parent, MakeName(Unique, RTL_NUMBER_OF(Unique), Name), Child);
    RtlInitUnicodeString(&String, Path);
    RtlInitUnicodeString(&Target, L"\\BaseNamedObjects");
    InitializeObjectAttributes(&Attributes, &String, OBJ_CASE_INSENSITIVE, NULL, NULL);
    if (Type == L'd') Status = NtCreateDirectoryObject(&Handle, DIRECTORY_ALL_ACCESS, &Attributes);
    else if (Type == L'l') Status = NtCreateSymbolicLinkObject(&Handle, SYMBOLIC_LINK_ALL_ACCESS, &Attributes, &Target);
    else Status = NtCreateEvent(&Handle, EVENT_ALL_ACCESS, &Attributes, NotificationEvent, FALSE);
    ok(Status == STATUS_SUCCESS, "%S: status 0x%lx\n", Path, Status);
    return Handle;
}

static NTSTATUS
Start(HANDLE Token, HANDLE Parent, PPS_BNO_ISOLATION_PARAMETERS Isolation, PHANDLE Process)
{
    struct
    {
        SIZE_T TotalLength;
        PS_ATTRIBUTE Attributes[4];
    } List = {0};
    PRTL_USER_PROCESS_PARAMETERS Parameters;
    PS_CREATE_INFO Info = {sizeof(Info)};
    UNICODE_STRING Image;
    HANDLE Thread = NULL;
    NTSTATUS Status;
    ULONG Count = 0;

    *Process = NULL;
    RtlInitUnicodeString(&Image, CmdPath);
    Status = RtlCreateProcessParametersEx(&Parameters, &Image, NULL, NULL, &Image, NULL, NULL, NULL, NULL, NULL, RTL_USER_PROCESS_PARAMETERS_NORMALIZED);
    ok_ntstatus(Status, STATUS_SUCCESS);

    List.Attributes[Count].Attribute = PS_ATTRIBUTE_IMAGE_NAME;
    List.Attributes[Count].Size = wcslen(CmdNtPath) * sizeof(WCHAR);
    List.Attributes[Count++].ValuePtr = CmdNtPath;
    if (Token)
    {
        List.Attributes[Count].Attribute = PS_ATTRIBUTE_TOKEN;
        List.Attributes[Count].Size = sizeof(Token);
        List.Attributes[Count++].ValuePtr = Token;
    }
    if (Parent)
    {
        List.Attributes[Count].Attribute = PS_ATTRIBUTE_PARENT_PROCESS;
        List.Attributes[Count].Size = sizeof(Parent);
        List.Attributes[Count++].ValuePtr = Parent;
    }
    if (Isolation)
    {
        List.Attributes[Count].Attribute = PS_ATTRIBUTE_BNO_ISOLATION;
        List.Attributes[Count].Size = sizeof(*Isolation);
        List.Attributes[Count++].ValuePtr = Isolation;
    }
    List.TotalLength = FIELD_OFFSET(PS_ATTRIBUTE_LIST, Attributes) + Count * sizeof(PS_ATTRIBUTE);

    Status = NtCreateUserProcess(Process, &Thread, PROCESS_ALL_ACCESS, THREAD_ALL_ACCESS, NULL, NULL, 0,
                                 THREAD_CREATE_FLAGS_CREATE_SUSPENDED, Parameters, &Info, (PPS_ATTRIBUTE_LIST)&List);
    RtlDestroyProcessParameters(Parameters);
    if (Thread) NtClose(Thread);
    if (NT_SUCCESS(Status))
    {
        if (Info.SuccessState.FileHandle) NtClose(Info.SuccessState.FileHandle);
        if (Info.SuccessState.SectionHandle) NtClose(Info.SuccessState.SectionHandle);
    }
    else *Process = NULL;
    return Status;
}

static VOID
Stop(HANDLE Process)
{
    if (!Process) return;
    NtTerminateProcess(Process, 0);
    NtClose(Process);
}

static HANDLE
OpenToken(HANDLE Process)
{
    HANDLE Token = NULL;
    NTSTATUS Status = NtOpenProcessToken(Process, TOKEN_ALL_ACCESS, &Token);

    ok_ntstatus(Status, STATUS_SUCCESS);
    return Token;
}

static VOID
CheckPrefix(ULONG Line, HANDLE Token, PCWSTR Expected)
{
    UCHAR Buffer[512];
    PTOKEN_BNO_ISOLATION_INFORMATION Isolation = (PTOKEN_BNO_ISOLATION_INFORMATION)Buffer;
    ULONG Length = 0, Wanted = sizeof(*Isolation) + (Expected ? (wcslen(Expected) + 1) * sizeof(WCHAR) : 0);
    NTSTATUS Status = NtQueryInformationToken(Token, TokenBnoIsolation, Buffer, sizeof(Buffer), &Length);

    ok_(__FILE__, Line)(Status == STATUS_SUCCESS, "status 0x%lx\n", Status);
    if (!NT_SUCCESS(Status)) return;
    ok_(__FILE__, Line)(Length == Wanted, "length %lu, expected %lu\n", Length, Wanted);
    ok_(__FILE__, Line)(Isolation->IsolationEnabled == (Expected != NULL), "enabled %u\n", Isolation->IsolationEnabled);
    if (Expected && Isolation->IsolationPrefix)
        ok_(__FILE__, Line)(!wcscmp(Isolation->IsolationPrefix, Expected), "prefix %S, expected %S\n", Isolation->IsolationPrefix, Expected);
    else
        ok_(__FILE__, Line)(!Expected && !Isolation->IsolationPrefix, "prefix %p\n", Isolation->IsolationPrefix);
}

static PS_BNO_ISOLATION_PARAMETERS
Isolate(PCWSTR Prefix, ULONG Count, HANDLE *Handles, BOOLEAN Enabled)
{
    PS_BNO_ISOLATION_PARAMETERS Isolation = {{0}};

    RtlInitUnicodeString(&Isolation.IsolationPrefix, Prefix);
    Isolation.HandleCount = Count;
    Isolation.Handles = Handles;
    Isolation.IsolationEnabled = Enabled;
    return Isolation;
}

static VOID
Try(ULONG Line, PCWSTR Name, ULONG Count, HANDLE *Handles, NTSTATUS Expected)
{
    PS_BNO_ISOLATION_PARAMETERS Isolation;
    WCHAR Prefix[256];
    HANDLE Process;
    NTSTATUS Status;
    ULONG Before = CountHandles(Handles[0]);

    Isolation = Isolate(MakeName(Prefix, RTL_NUMBER_OF(Prefix), Name), Count, Handles, TRUE);
    Status = Start(NULL, NULL, &Isolation, &Process);
    ok_(__FILE__, Line)(Status == Expected, "status 0x%lx, expected 0x%lx\n", Status, Expected);
    if (Process && NT_SUCCESS(Expected))
    {
        ULONG After = CountHandles(Handles[0]), Added = 0, i;
        HANDLE Token = OpenToken(Process);

        for (i = 0; i < Count; i++) Added += Handles[i] == Handles[0];
        ok_(__FILE__, Line)(After == Before + Added, "%lu handles after %lu, expected %lu more\n", After, Before, Added);
        CheckPrefix(Line, Token, Prefix);
        NtClose(Token);
    }
    Stop(Process);
}

static VOID
TestParameters(VOID)
{
    PS_BNO_ISOLATION_PARAMETERS Isolation;
    WCHAR Prefix[256];
    HANDLE Handles[11], Process;
    BOOL IsWow64 = FALSE;
    NTSTATUS Status;
    ULONG i;

    MakeName(Prefix, RTL_NUMBER_OF(Prefix), L"bnoP");
    for (i = 0; i < RTL_NUMBER_OF(Handles); i++) Handles[i] = i ? Handles[0] : MakeObject(BnoRoot, L"bnoP", L"", L'd');

#define REFUSED(Expected) do { Status = Start(NULL, NULL, &Isolation, &Process); ok_ntstatus(Status, Expected); Stop(Process); } while (0)
    Isolation = Isolate(Prefix, 0, NULL, TRUE);
    REFUSED(STATUS_INVALID_PARAMETER_MIX);
    Isolation = Isolate(Prefix, 1, Handles, FALSE);
    REFUSED(STATUS_INVALID_PARAMETER_MIX);
    Isolation = Isolate(L"", 0, NULL, FALSE);
    REFUSED(STATUS_INVALID_PARAMETER_MIX);
    Isolation = Isolate(L"", 1, Handles, TRUE);
    REFUSED(STATUS_INVALID_PARAMETER_MIX);
    /* WoW64 reads the handles before the kernel sees the attribute */
    IsWow64Process(GetCurrentProcess(), &IsWow64);
    Isolation = Isolate(Prefix, 1, NULL, TRUE);
    REFUSED(IsWow64 ? STATUS_ACCESS_VIOLATION : STATUS_INVALID_PARAMETER);
    Isolation = Isolate(Prefix, 11, Handles, TRUE);
    REFUSED(STATUS_INVALID_PARAMETER);
    Isolation = Isolate(Prefix, 0x40000000, Handles, TRUE);
    REFUSED(STATUS_INVALID_PARAMETER);
    Isolation = Isolate(Prefix, 1, Handles, TRUE);
    Isolation.IsolationPrefix.Length--;
    REFUSED(STATUS_INVALID_PARAMETER);
    Isolation = Isolate(Prefix, 1, Handles, TRUE);
    Isolation.IsolationPrefix.MaximumLength = Isolation.IsolationPrefix.Length - sizeof(WCHAR);
    REFUSED(STATUS_INVALID_PARAMETER);
    Isolation = Isolate(Prefix, 1, Handles, TRUE);
    Isolation.IsolationPrefix.Buffer = NULL;
    REFUSED(STATUS_INVALID_PARAMETER);
    Handles[1] = (HANDLE)(ULONG_PTR)0x7770;
    Isolation = Isolate(Prefix, 1, Handles + 1, TRUE);
    REFUSED(STATUS_INVALID_HANDLE);
    Handles[1] = Handles[0];

    Try(__LINE__, L"bnoP", 10, Handles, STATUS_SUCCESS);
    NtClose(Handles[0]);

    for (i = 134; i <= 137; i++)
    {
        UNICODE_STRING Name;
        OBJECT_ATTRIBUTES Attributes;
        WCHAR Path[320];
        ULONG j;

        for (j = wcslen(MakeName(Prefix, RTL_NUMBER_OF(Prefix), L"bnoL")); j < i; j++) Prefix[j] = L'x';
        Prefix[i] = UNICODE_NULL;
        StringCchPrintfW(Path, RTL_NUMBER_OF(Path), L"%s\\%s", BnoRoot, Prefix);
        RtlInitUnicodeString(&Name, Path);
        InitializeObjectAttributes(&Attributes, &Name, OBJ_CASE_INSENSITIVE, NULL, NULL);
        Status = NtCreateDirectoryObject(&Handles[0], DIRECTORY_ALL_ACCESS, &Attributes);
        ok_ntstatus(Status, STATUS_SUCCESS);
        Isolation = Isolate(Prefix, 1, Handles, TRUE);
        Status = Start(NULL, NULL, &Isolation, &Process);
        ok(Status == (i < 136 ? STATUS_SUCCESS : STATUS_NAME_TOO_LONG), "%lu characters: status 0x%lx\n", i, Status);
        Stop(Process);
        NtClose(Handles[0]);
    }
}

static VOID
TestObjects(VOID)
{
    HANDLE Handles[2], Outer;

    Handles[0] = MakeObject(BnoRoot, L"bnoA", L"", L'd');
    Handles[1] = MakeObject(BnoRoot, L"bnoA", L"\\Global", L'l');
    Try(__LINE__, L"bnoA", 2, Handles, STATUS_SUCCESS);
    NtClose(Handles[1]);
    Handles[1] = MakeObject(BnoRoot, L"bnoA", L"\\sub", L'd');
    Try(__LINE__, L"bnoA", 1, Handles + 1, STATUS_INVALID_PARAMETER);
    NtClose(Handles[1]);
    Handles[1] = MakeObject(BnoRoot, L"bnoA", L"\\event", L'e');
    Try(__LINE__, L"bnoA", 1, Handles + 1, STATUS_INVALID_PARAMETER);
    NtClose(Handles[1]);
    Try(__LINE__, L"bno", 1, Handles, STATUS_INVALID_PARAMETER);
    Handles[1] = MakeObject(BnoRoot, L"bnoB", L"", L'd');
    Try(__LINE__, L"bnoA", 2, Handles, STATUS_INVALID_PARAMETER);
    NtClose(Handles[1]);
    NtClose(Handles[0]);

    Outer = MakeObject(BnoRoot, L"bnoK", L"", L'd');
    Handles[0] = MakeObject(BnoRoot, L"bnoK", L"\\Global", L'l');
    Try(__LINE__, L"BNOk", 1, Handles, STATUS_SUCCESS);
    NtClose(Handles[0]);
    NtClose(Outer);

    Handles[0] = MakeObject(BnoRoot, L"bnoE", L"", L'e');
    Try(__LINE__, L"bnoE", 1, Handles, STATUS_INVALID_PARAMETER);
    NtClose(Handles[0]);
    Handles[0] = MakeObject(BnoRoot, L"bnoS", L"", L'l');
    Try(__LINE__, L"bnoS", 1, Handles, STATUS_SUCCESS);
    NtClose(Handles[0]);
    Handles[0] = MakeObject(L"", L"bnoR", L"", L'd');
    Try(__LINE__, L"bnoR", 1, Handles, STATUS_INVALID_PARAMETER);
    NtClose(Handles[0]);
    Handles[0] = CreateEventW(NULL, TRUE, FALSE, NULL);
    Try(__LINE__, L"bnoN", 1, Handles, STATUS_INVALID_PARAMETER);
    NtClose(Handles[0]);

    Outer = MakeObject(BnoRoot, L"bnoO", L"", L'd');
    {
        WCHAR Path[256], Unique[64];

        StringCchPrintfW(Path, RTL_NUMBER_OF(Path), L"%s\\%s", BnoRoot, MakeName(Unique, RTL_NUMBER_OF(Unique), L"bnoO"));
        Handles[0] = MakeObject(Path, L"bnoI", L"", L'd');
        Try(__LINE__, L"bnoI", 1, Handles, STATUS_SUCCESS);
        NtClose(Handles[0]);
    }
    NtClose(Outer);
}

static VOID
TestTokens(VOID)
{
    SID_IDENTIFIER_AUTHORITY Authority = {SECURITY_APP_PACKAGE_AUTHORITY};
    PS_BNO_ISOLATION_PARAMETERS Isolation;
    WCHAR Prefix[64], Other[64], Upper[64];
    HANDLE First, Second, Process, Child, Token, Copy, New;
    UCHAR Package[SECURITY_MAX_SID_SIZE];
    NTSTATUS Status;
    ULONG i;

    First = MakeObject(BnoRoot, L"bnoT", L"", L'd');
    Second = MakeObject(BnoRoot, L"bnoU", L"", L'd');
    MakeName(Prefix, RTL_NUMBER_OF(Prefix), L"bnoT");
    MakeName(Other, RTL_NUMBER_OF(Other), L"bnoU");
    MakeName(Upper, RTL_NUMBER_OF(Upper), L"BNOt");

    Isolation = Isolate(Prefix, 1, &First, TRUE);
    Status = Start(NULL, NULL, &Isolation, &Process);
    ok_ntstatus(Status, STATUS_SUCCESS);
    if (!Process) return;
    ok_long(CountHandles(First), 2);
    Token = OpenToken(Process);
    CheckPrefix(__LINE__, Token, Prefix);

    Status = NtDuplicateToken(Token, TOKEN_ALL_ACCESS, NULL, FALSE, TokenPrimary, &Copy);
    ok_ntstatus(Status, STATUS_SUCCESS);
    CheckPrefix(__LINE__, Copy, Prefix);
    New = NULL;
    Status = NtFilterToken(Token, 0, NULL, NULL, NULL, &New);
    ok_ntstatus(Status, STATUS_SUCCESS);
    CheckPrefix(__LINE__, New, Prefix);
    if (New) NtClose(New);
    RtlInitializeSid(Package, &Authority, SECURITY_APP_PACKAGE_RID_COUNT);
    for (i = 0; i < SECURITY_APP_PACKAGE_RID_COUNT; i++)
        *RtlSubAuthoritySid(Package, i) = i == 0 ? SECURITY_APP_PACKAGE_BASE_RID : 7400 + i;
    New = NULL;
    Status = NtCreateLowBoxToken(&New, Token, TOKEN_ALL_ACCESS, NULL, Package, 0, NULL, 0, NULL);
    ok_ntstatus(Status, STATUS_SUCCESS);
    CheckPrefix(__LINE__, New, Prefix);
    if (New) NtClose(New);
    ok_long(CountHandles(First), 2);

    Status = Start(Copy, NULL, NULL, &Child);
    ok_ntstatus(Status, STATUS_SUCCESS);
    New = OpenToken(Child);
    CheckPrefix(__LINE__, New, NULL);
    NtClose(New);
    Stop(Child);
    Status = Start(NULL, Process, NULL, &Child);
    ok_ntstatus(Status, STATUS_SUCCESS);
    New = OpenToken(Child);
    CheckPrefix(__LINE__, New, NULL);
    NtClose(New);
    Stop(Child);

    Isolation = Isolate(Other, 1, &Second, TRUE);
    Status = Start(Copy, NULL, &Isolation, &Child);
    ok_ntstatus(Status, STATUS_SUCCESS);
    New = OpenToken(Child);
    CheckPrefix(__LINE__, New, Other);
    ok_long(CountHandles(Second), 2);
    NtClose(New);
    Stop(Child);

    NtClose(Token);
    Stop(Process);
    ok_long(CountHandles(First), 2);
    Isolation = Isolate(Upper, 1, &First, TRUE);
    Status = Start(NULL, NULL, &Isolation, &Process);
    ok_ntstatus(Status, STATUS_SUCCESS);
    Token = OpenToken(Process);
    CheckPrefix(__LINE__, Token, Prefix);
    ok_long(CountHandles(First), 2);
    NtClose(Token);
    Stop(Process);

    NtClose(Copy);
    NtClose(First);
    NtClose(Second);
}

static VOID
CheckLink(PCWSTR Directory, PCWSTR Name, PCWSTR Expected)
{
    UNICODE_STRING String, Target;
    OBJECT_ATTRIBUTES Attributes;
    WCHAR Path[512], Buffer[512];
    HANDLE Link;
    NTSTATUS Status;

    StringCchPrintfW(Path, RTL_NUMBER_OF(Path), L"%s\\%s", Directory, Name);
    RtlInitUnicodeString(&String, Path);
    InitializeObjectAttributes(&Attributes, &String, OBJ_CASE_INSENSITIVE, NULL, NULL);
    Status = NtOpenSymbolicLinkObject(&Link, SYMBOLIC_LINK_QUERY, &Attributes);
    ok(Status == STATUS_SUCCESS, "%S: status 0x%lx\n", Path, Status);
    if (!NT_SUCCESS(Status)) return;

    ok(CountHandles(Link) == 2, "%S: %lu handles\n", Name, CountHandles(Link));
    RtlZeroMemory(Buffer, sizeof(Buffer));
    RtlInitEmptyUnicodeString(&Target, Buffer, sizeof(Buffer) - sizeof(WCHAR));
    Status = NtQuerySymbolicLinkObject(Link, &Target, NULL);
    ok_ntstatus(Status, STATUS_SUCCESS);
    ok(!wcscmp(Buffer, Expected), "%S: target %S, expected %S\n", Name, Buffer, Expected);
    NtClose(Link);
}

static VOID
TestCreateProcess(BOOL Enabled, PCWSTR Prefix, DWORD Expected)
{
    PROC_THREAD_BNOISOLATION_ATTRIBUTE Value = {Enabled};
    PROCESS_INFORMATION Info = {0};
    STARTUPINFOEXW Startup = {{sizeof(Startup)}};
    UCHAR Buffer[256];
    SIZE_T Size = sizeof(Buffer);
    WCHAR Path[256], Target[256];
    HANDLE Directory, Token;
    UNICODE_STRING Name;
    OBJECT_ATTRIBUTES Attributes;
    NTSTATUS Status;
    BOOL Success;
    ULONG i;

    for (i = 0; i < RTL_NUMBER_OF(Value.IsolationPrefix) && Prefix[i]; i++) Value.IsolationPrefix[i] = Prefix[i];
    Startup.lpAttributeList = (LPPROC_THREAD_ATTRIBUTE_LIST)Buffer;
    ok(InitializeProcThreadAttributeList(Startup.lpAttributeList, 1, 0, &Size), "error %lu\n", GetLastError());
    ok(UpdateProcThreadAttribute(Startup.lpAttributeList, 0, PROC_THREAD_ATTRIBUTE_BNO_ISOLATION, &Value, sizeof(Value), NULL, NULL),
       "error %lu\n", GetLastError());
    SetLastError(0xdeadbeef);
    Success = CreateProcessW(CmdPath, NULL, NULL, NULL, FALSE, CREATE_SUSPENDED | EXTENDED_STARTUPINFO_PRESENT, NULL, NULL, &Startup.StartupInfo, &Info);
    ok(Success == (Expected == ERROR_SUCCESS), "%S: started %d, error %lu\n", Prefix, Success, GetLastError());
    if (!Success && Expected != ERROR_SUCCESS) ok(GetLastError() == Expected, "%S: error %lu, expected %lu\n", Prefix, GetLastError(), Expected);
    DeleteProcThreadAttributeList(Startup.lpAttributeList);
    if (!Success) return;

    Token = OpenToken(Info.hProcess);
    CheckPrefix(__LINE__, Token, Enabled ? Prefix : NULL);
    NtClose(Token);

    StringCchPrintfW(Path, RTL_NUMBER_OF(Path), L"%s\\%s", BnoRoot, Prefix);
    RtlInitUnicodeString(&Name, Path);
    InitializeObjectAttributes(&Attributes, &Name, OBJ_CASE_INSENSITIVE, NULL, NULL);
    if (*Prefix)
    {
        Status = NtOpenDirectoryObject(&Directory, DIRECTORY_QUERY, &Attributes);
        ok_ntstatus(Status, Enabled ? STATUS_SUCCESS : STATUS_OBJECT_NAME_NOT_FOUND);
        if (NT_SUCCESS(Status))
        {
            ok_long(CountHandles(Directory), 2);
            NtClose(Directory);
            CheckLink(Path, L"Local", Path);
            CheckLink(Path, L"Global", L"\\BaseNamedObjects");
            StringCchPrintfW(Target, RTL_NUMBER_OF(Target), L"%s\\Session", BnoRoot);
            CheckLink(Path, L"Session", Target);
            StringCchPrintfW(Target, RTL_NUMBER_OF(Target), L"%s\\AppContainerNamedObjects", BnoRoot);
            CheckLink(Path, L"AppContainerNamedObjects", Target);
        }
    }

    Stop(Info.hProcess);
    NtClose(Info.hThread);
}

START_TEST(BnoIsolation)
{
    WCHAR Long[200], Name[64];
    ULONG SessionId = NtCurrentPeb()->SessionId;
    ULONG i;

    if (SessionId) StringCchPrintfW(BnoRoot, RTL_NUMBER_OF(BnoRoot), L"\\Sessions\\%lu\\BaseNamedObjects", SessionId);
    else StringCchCopyW(BnoRoot, RTL_NUMBER_OF(BnoRoot), L"\\BaseNamedObjects");
    GetSystemDirectoryW(CmdPath, RTL_NUMBER_OF(CmdPath));
    StringCchCatW(CmdPath, RTL_NUMBER_OF(CmdPath), L"\\cmd.exe");
    StringCchPrintfW(CmdNtPath, RTL_NUMBER_OF(CmdNtPath), L"\\??\\%s", CmdPath);

    TestParameters();
    TestObjects();
    TestTokens();

    TestCreateProcess(TRUE, MakeName(Name, RTL_NUMBER_OF(Name), L"bnoC"), ERROR_SUCCESS);
    TestCreateProcess(FALSE, L"", ERROR_SUCCESS);
    TestCreateProcess(FALSE, MakeName(Name, RTL_NUMBER_OF(Name), L"bnoD"), ERROR_SUCCESS);
    TestCreateProcess(TRUE, L"", ERROR_INVALID_PARAMETER);
    TestCreateProcess(TRUE, L"Global", ERROR_INVALID_PARAMETER);
    TestCreateProcess(TRUE, L"bnoX\\bnoY", ERROR_PATH_NOT_FOUND);
    MakeName(Long, RTL_NUMBER_OF(Long), L"bnoZ");
    for (i = wcslen(Long); i < 136; i++) Long[i] = L'z';
    Long[136] = UNICODE_NULL;
    TestCreateProcess(TRUE, Long, ERROR_INVALID_PARAMETER);
    Long[135] = UNICODE_NULL;
    TestCreateProcess(TRUE, Long, ERROR_SUCCESS);
}
