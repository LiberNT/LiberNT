/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test which strings, flags and sizes RtlDosApplyFileIsolationRedirection_Ustr returns
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define UNTOUCHED 0x55555555
#define FLAG_DOT_LOCAL 0x1
#define NAME_CHARS 600

typedef struct _RESULT
{
    NTSTATUS Status;
    UNICODE_STRING Static;
    UNICODE_STRING Dynamic;
    PUNICODE_STRING Used;
    ULONG Flags;
    SIZE_T Offset;
    SIZE_T Required;
    WCHAR Buffer[NAME_CHARS];
} RESULT, *PRESULT;

static UNICODE_STRING DotDll = RTL_CONSTANT_STRING(L".DLL");
static WCHAR Directory[MAX_PATH];
static WCHAR Program[MAX_PATH];

static
VOID
Query(
    _Out_ PRESULT Result,
    _In_ ULONG Flags,
    _In_ PCWSTR Name,
    _In_opt_ PUNICODE_STRING Extension,
    _In_ LONG StaticBytes,
    _In_ BOOLEAN Dynamic)
{
    UNICODE_STRING NameU;

    memset(Result, 0x55, sizeof(*Result));
    RtlInitUnicodeString(&NameU, Name);
    Result->Static.Buffer = Result->Buffer;
    Result->Static.Length = 0;
    Result->Static.MaximumLength = (USHORT)StaticBytes;
    Result->Used = NULL;
    Result->Status = RtlDosApplyFileIsolationRedirection_Ustr(Flags, &NameU, Extension,
                                                              StaticBytes >= 0 ? &Result->Static : NULL,
                                                              Dynamic ? &Result->Dynamic : NULL,
                                                              &Result->Used, &Result->Flags, &Result->Offset,
                                                              &Result->Required);
    if (!Dynamic)
        RtlInitEmptyUnicodeString(&Result->Dynamic, NULL, 0);
}

static
VOID
ExpectNotFound(
    _In_ ULONG Flags,
    _In_ PCWSTR Name,
    _In_opt_ PUNICODE_STRING Extension,
    _In_ NTSTATUS Expected)
{
    RESULT Result;

    Query(&Result, Flags, Name, Extension, sizeof(Result.Buffer), TRUE);
    ok(Result.Status == Expected, "%S: status %lx\n", Name, Result.Status);
    ok(Result.Used == NULL, "%S: used %p\n", Name, Result.Used);
    ok(Result.Flags == 0, "%S: flags %lx\n", Name, Result.Flags);
    ok(Result.Offset == 0, "%S: offset %Ix\n", Name, (UINT_PTR)Result.Offset);
    ok(Result.Required == MAX_PATH * sizeof(WCHAR), "%S: required %Ix\n", Name, (UINT_PTR)Result.Required);
    ok(Result.Static.Length == 0 && Result.Buffer[0] == UNICODE_NULL, "%S: static string changed\n", Name);
    ok(Result.Dynamic.Buffer == NULL && Result.Dynamic.Length == 0 && Result.Dynamic.MaximumLength == 0,
       "%S: dynamic string %p\n", Name, Result.Dynamic.Buffer);
}

static
VOID
ExpectPath(
    _In_ ULONG Flags,
    _In_ PCWSTR Name,
    _In_opt_ PUNICODE_STRING Extension,
    _In_ PCWSTR Expected,
    _In_ ULONG ExpectedFlags)
{
    SIZE_T Bytes = wcslen(Expected) * sizeof(WCHAR), Offset = wcsrchr(Expected, L'\\') + 1 - Expected;
    RESULT Result;

    Query(&Result, Flags, Name, Extension, sizeof(Result.Buffer), TRUE);
    ok(Result.Status == STATUS_SUCCESS, "%S: status %lx\n", Name, Result.Status);
    ok(Result.Used == &Result.Static, "%S: used %p\n", Name, Result.Used);
    ok(Result.Flags == ExpectedFlags, "%S: flags %lx\n", Name, Result.Flags);
    ok(Result.Offset == Offset, "%S: offset %Ix, expected %Ix\n", Name, (UINT_PTR)Result.Offset, (UINT_PTR)Offset);
    ok(Result.Required == MAX_PATH * sizeof(WCHAR), "%S: required %Ix\n", Name, (UINT_PTR)Result.Required);
    ok(Result.Static.Length == Bytes, "%S: %u bytes\n", Name, Result.Static.Length);
    ok(!wcscmp(Result.Buffer, Expected), "%S: %S, expected %S\n", Name, Result.Buffer, Expected);
    ok(Result.Dynamic.Buffer == NULL, "%S: dynamic string %p\n", Name, Result.Dynamic.Buffer);
}

static
VOID
TestStrings(VOID)
{
    ULONG DirectoryBytes = (ULONG)wcslen(Directory) * sizeof(WCHAR);
    ULONG Need = DirectoryBytes + sizeof(L"private.dll");
    WCHAR Expected[MAX_PATH];
    UNICODE_STRING Name;
    PUNICODE_STRING Used;
    RESULT Result;
    SIZE_T Size;
    ULONG Flags;
    NTSTATUS Status;

    wcscpy(Expected, Directory);
    wcscat(Expected, L"private.dll");

    Query(&Result, 1, L"private.dll", NULL, -1, TRUE);
    ok_ntstatus(Result.Status, STATUS_SUCCESS);
    ok(Result.Used == &Result.Dynamic, "Used %p\n", Result.Used);
    ok_int(Result.Dynamic.Length, Need - 2);
    ok_int(Result.Dynamic.MaximumLength, Need);
    ok(Result.Dynamic.Buffer && !wcscmp(Result.Dynamic.Buffer, Expected), "Got %S\n", Result.Dynamic.Buffer);
    RtlFreeUnicodeString(&Result.Dynamic);

    Query(&Result, 1, L"private.dll", NULL, Need, TRUE);
    ok_ntstatus(Result.Status, STATUS_SUCCESS);
    ok(Result.Used == &Result.Static, "Used %p\n", Result.Used);
    ok_int(Result.Static.Length, Need - 2);

    Query(&Result, 1, L"private.dll", NULL, Need - 1, TRUE);
    ok_ntstatus(Result.Status, STATUS_SUCCESS);
    ok(Result.Used == &Result.Dynamic, "Used %p\n", Result.Used);
    ok_int(Result.Static.Length, 0);
    ok(!wcscmp(Result.Buffer, Directory), "Static buffer %S\n", Result.Buffer);
    RtlFreeUnicodeString(&Result.Dynamic);

    Query(&Result, 1, L"private.dll", NULL, DirectoryBytes, TRUE);
    ok_ntstatus(Result.Status, STATUS_SUCCESS);
    ok(Result.Used == &Result.Dynamic, "Used %p\n", Result.Used);
    ok(Result.Buffer[0] == UNICODE_NULL && Result.Buffer[1] == 0x5555, "Static buffer %x %x\n", Result.Buffer[0], Result.Buffer[1]);
    RtlFreeUnicodeString(&Result.Dynamic);

    Query(&Result, 1, L"private.dll", NULL, Need - 1, FALSE);
    ok_ntstatus(Result.Status, STATUS_BUFFER_TOO_SMALL);
    ok(Result.Used == NULL, "Used %p\n", Result.Used);
    ok_hex(Result.Flags, 2);
    ok(Result.Offset == 0, "Offset %Ix\n", (UINT_PTR)Result.Offset);
    ok(Result.Buffer[0] == UNICODE_NULL, "Static buffer %x\n", Result.Buffer[0]);

    Query(&Result, 1, L"private.dll", NULL, 1, FALSE);
    ok_ntstatus(Result.Status, STATUS_BUFFER_TOO_SMALL);
    ok(Result.Buffer[0] == 0x5555, "Static buffer %x\n", Result.Buffer[0]);

    Query(&Result, 1, L"private.dll", NULL, -1, FALSE);
    ok_ntstatus(Result.Status, STATUS_INVALID_PARAMETER);

    RtlInitUnicodeString(&Name, L"private.dll");
    Used = (PUNICODE_STRING)UNTOUCHED;
    Flags = UNTOUCHED;
    Size = UNTOUCHED;
    Status = RtlDosApplyFileIsolationRedirection_Ustr(1, &Name, NULL, NULL, NULL, &Used, &Flags, NULL, &Size);
    ok_ntstatus(Status, STATUS_SUCCESS);
    ok(Used == (PUNICODE_STRING)UNTOUCHED, "Used %p\n", Used);
    ok_hex(Flags, 0);
    Status = RtlDosApplyFileIsolationRedirection_Ustr(1, &Name, NULL, NULL, NULL, NULL, NULL, &Size, NULL);
    ok_ntstatus(Status, STATUS_INVALID_PARAMETER);
    ok(Size == 0, "Size %Ix\n", (UINT_PTR)Size);

    memset(&Result, 0x55, sizeof(Result));
    RtlInitEmptyUnicodeString(&Result.Static, Result.Buffer, sizeof(Result.Buffer));
    Status = RtlDosApplyFileIsolationRedirection_Ustr(1, &Name, NULL, &Result.Static, &Result.Dynamic, NULL, NULL, NULL, NULL);
    ok_ntstatus(Status, STATUS_INVALID_PARAMETER);
    ok(Result.Dynamic.Buffer == NULL, "Dynamic %p\n", Result.Dynamic.Buffer);
    Status = RtlDosApplyFileIsolationRedirection_Ustr(1, &Name, NULL, &Result.Static, NULL, NULL, NULL, NULL, NULL);
    ok_ntstatus(Status, STATUS_SUCCESS);
    ok_int(Result.Static.Length, Need - 2);
}

static
VOID
TestContext(VOID)
{
    static const ULONG BadFlags[] = { 2, 3, 4, 8, 0x10, 0x80000000 };
    static const PCWSTR Missing[] =
    {
        L"", L"none", L"kernel32.dll", L"private.", L"sub\\private.dll", L".\\private.dll", L"C:\\private.dll", L"C:private.dll"
    };
    WCHAR Expected[MAX_PATH], Windows[MAX_PATH], Name[MAX_PATH];
    RESULT Result, Named;
    ULONG Index;
    static const PCWSTR SystemNames[] =
    {
        L"%s\\System32\\comctl32.dll", L"%s\\system32\\.\\comctl32.dll", L"%s\\system32\\\\comctl32.dll", L"\\\\?\\%s\\System32\\comctl32.dll"
    };
    static const PCWSTR OtherNames[] =
    {
        L"%s\\System32/comctl32.dll", L"\\??\\%s\\System32\\comctl32.dll", L"%s\\comctl32.dll", L"%s\\System32\\sub\\comctl32.dll",
        L"%s\\System32\\private.dll", L"%s\\System32\\direct.dll"
    };

    wcscpy(Expected, Directory);
    wcscat(Expected, L"private.dll");
    ExpectPath(1, L"private.dll", &DotDll, Expected, 0);
    ExpectPath(0, L"private.dll", NULL, Expected, 0);
    wcscpy(wcsrchr(Expected, L'.'), L".DLL");
    ExpectPath(1, L"private", &DotDll, Expected, 0);
    ExpectPath(1, L"direct.dll", &DotDll, L"c:\\there\\other.dll", 0);

    GetWindowsDirectoryW(Windows, RTL_NUMBER_OF(Windows));
    wcscpy(Expected, Windows);
    wcscat(Expected, L"\\sub\\loaded.dll");
    Query(&Result, 1, L"loaded.dll", NULL, sizeof(Result.Buffer), FALSE);
    ok_ntstatus(Result.Status, STATUS_SUCCESS);
    ok(!_wcsicmp(Result.Buffer, Expected), "Got %S, expected %S\n", Result.Buffer, Expected);

    for (Index = 0; Index < RTL_NUMBER_OF(Missing); Index++)
        ExpectNotFound(1, Missing[Index], &DotDll, STATUS_SXS_KEY_NOT_FOUND);
    ExpectNotFound(1, L"private", NULL, STATUS_SXS_KEY_NOT_FOUND);
    for (Index = 0; Index < RTL_NUMBER_OF(BadFlags); Index++)
        ExpectNotFound(BadFlags[Index], L"private.dll", &DotDll, STATUS_INVALID_PARAMETER);

    for (Index = 0; Index < RTL_NUMBER_OF(OtherNames); Index++)
    {
        StringCchPrintfW(Name, RTL_NUMBER_OF(Name), OtherNames[Index], Windows);
        ExpectNotFound(1, Name, &DotDll, STATUS_SXS_KEY_NOT_FOUND);
    }

    Query(&Named, 1, L"comctl32.dll", NULL, sizeof(Named.Buffer), FALSE);
    ok_ntstatus(Named.Status, STATUS_SUCCESS);
    ok(wcsstr(Named.Buffer, L"common-controls_6595b64144ccf1df_6.") != NULL, "Got %S\n", Named.Buffer);
    for (Index = 0; Index < RTL_NUMBER_OF(SystemNames); Index++)
    {
        StringCchPrintfW(Name, RTL_NUMBER_OF(Name), SystemNames[Index], Windows);
        Query(&Result, Index & 1, Name, &DotDll, sizeof(Result.Buffer), FALSE);
        ok(Result.Status == STATUS_SUCCESS, "%S: status %lx\n", Name, Result.Status);
        ok(wcsstr(Result.Buffer, L"common-controls_6595b64144ccf1df_5.82") != NULL, "%S: got %S\n", Name, Result.Buffer);
    }
}

static
VOID
CreateEmptyFile(
    _In_ PCWSTR Name,
    _In_ BOOLEAN Create)
{
    HANDLE File;

    if (!Create)
    {
        ok(DeleteFileW(Name), "Deleting %S failed: %lu\n", Name, GetLastError());
        return;
    }
    File = CreateFileW(Name, GENERIC_WRITE, 0, NULL, CREATE_NEW, 0, NULL);
    ok(File != INVALID_HANDLE_VALUE, "Creating %S failed: %lu\n", Name, GetLastError());
    CloseHandle(File);
}

static
VOID
TestDotLocal(VOID)
{
    PRTL_USER_PROCESS_PARAMETERS Parameters = NtCurrentPeb()->ProcessParameters;
    ULONG OldFlags = Parameters->Flags;
    WCHAR Local[MAX_PATH], Beside[MAX_PATH], Inside[MAX_PATH], Expected[MAX_PATH], Private[MAX_PATH];
    UNICODE_STRING Empty = RTL_CONSTANT_STRING(L"");
    PWSTR ExpectedName;

    ok(!(OldFlags & RTL_USER_PROCESS_PARAMETERS_PRIVATE_DLL_PATH), "Process flags %lx\n", OldFlags);

    wcscpy(Local, Program);
    wcscat(Local, L".Local");
    wcscpy(Beside, Directory);
    wcscat(Beside, L"lnthere.dll");
    wcscpy(Private, Directory);
    wcscat(Private, L"private.dll");
    wcscpy(Inside, Local);
    wcscat(Inside, L"\\lnthere.dll");
    wcscpy(Expected, Beside);
    ExpectedName = wcsrchr(Expected, L'\\') + 1;

    CreateEmptyFile(Beside, TRUE);
    CreateEmptyFile(Private, TRUE);

    ExpectNotFound(1, L"lnthere.dll", &DotDll, STATUS_SXS_KEY_NOT_FOUND);
    Parameters->Flags |= RTL_USER_PROCESS_PARAMETERS_PRIVATE_DLL_PATH;

    ExpectNotFound(0, L"lnthere.dll", &DotDll, STATUS_SXS_KEY_NOT_FOUND);
    ExpectPath(0, L"private.dll", &DotDll, Private, 0);
    ExpectPath(1, L"private.dll", &DotDll, Private, FLAG_DOT_LOCAL);
    ExpectPath(1, L"lnthere.dll", &DotDll, Beside, FLAG_DOT_LOCAL);
    ExpectPath(1, L"c:\\none\\lnthere.dll", &DotDll, Beside, FLAG_DOT_LOCAL);
    ExpectPath(1, L"none/lnthere.dll", &DotDll, Beside, FLAG_DOT_LOCAL);
    ExpectPath(1, L"\\\\?\\c:\\lnthere.dll", &DotDll, Beside, FLAG_DOT_LOCAL);
    ExpectNotFound(1, L"c:lnthere.dll", &DotDll, STATUS_SXS_KEY_NOT_FOUND);
    ExpectNotFound(1, L"c:\\lntnone.dll", NULL, STATUS_SXS_KEY_NOT_FOUND);
    wcscpy(ExpectedName, L"LNTHERE.DLL");
    ExpectPath(1, L"LNTHERE", &DotDll, Expected, FLAG_DOT_LOCAL);
    wcscpy(ExpectedName, L"lnthere.DLL");
    ExpectPath(1, L"lnthere", NULL, Expected, FLAG_DOT_LOCAL);
    ExpectPath(1, L"lnthere", &Empty, Expected, FLAG_DOT_LOCAL);

    ok(CreateDirectoryW(Local, NULL), "Creating %S failed: %lu\n", Local, GetLastError());
    ExpectPath(1, L"lnthere.dll", &DotDll, Beside, FLAG_DOT_LOCAL);
    CreateEmptyFile(Inside, TRUE);
    ExpectPath(1, L"lnthere.dll", &DotDll, Inside, FLAG_DOT_LOCAL);
    ExpectPath(1, L"c:\\lnthere.dll", &DotDll, Inside, FLAG_DOT_LOCAL);
    CreateEmptyFile(Beside, FALSE);
    ExpectPath(1, L"lnthere.dll", &DotDll, Inside, FLAG_DOT_LOCAL);

    Parameters->Flags = OldFlags;
    CreateEmptyFile(Inside, FALSE);
    CreateEmptyFile(Private, FALSE);
    ok(RemoveDirectoryW(Local), "Removing %S failed: %lu\n", Local, GetLastError());
}

START_TEST(RtlFileIsolation)
{
    static const char Manifest[] =
        "<assembly xmlns=\"urn:schemas-microsoft-com:asm.v1\" manifestVersion=\"1.0\">"
        "<assemblyIdentity type=\"win32\" name=\"lnttest\" version=\"1.0.0.0\"/>"
        "<file name=\"private.dll\"/>"
        "<file name=\"loaded.dll\" loadFrom=\"%SystemRoot%\\sub\\\"/>"
        "<file name=\"direct.dll\" loadFrom=\"c:\\there\\other.dll\"/>"
        "<dependency><dependentAssembly><assemblyIdentity type=\"win32\" name=\"Microsoft.Windows.Common-Controls\" "
        "version=\"6.0.0.0\" processorArchitecture=\"*\" publicKeyToken=\"6595b64144ccf1df\" language=\"*\"/>"
        "</dependentAssembly></dependency></assembly>";
    WCHAR Path[MAX_PATH];
    ACTCTXW Request = { sizeof(Request) };
    ULONG_PTR Cookie;
    HANDLE File, Context;
    DWORD Written;

    GetModuleFileNameW(NULL, Program, RTL_NUMBER_OF(Program));
    wcscpy(Directory, Program);
    wcsrchr(Directory, L'\\')[1] = UNICODE_NULL;
    wcscpy(Path, Directory);
    wcscat(Path, L"lntfile.man");

    File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    ok(File != INVALID_HANDLE_VALUE, "Creating %S failed: %lu\n", Path, GetLastError());
    if (File == INVALID_HANDLE_VALUE)
        return;
    ok(WriteFile(File, Manifest, sizeof(Manifest) - 1, &Written, NULL), "WriteFile failed: %lu\n", GetLastError());
    CloseHandle(File);

    Request.lpSource = Path;
    Context = CreateActCtxW(&Request);
    ok(Context != INVALID_HANDLE_VALUE, "CreateActCtxW failed: %lu\n", GetLastError());
    if (Context != INVALID_HANDLE_VALUE)
    {
        ok(ActivateActCtx(Context, &Cookie), "ActivateActCtx failed: %lu\n", GetLastError());
        TestStrings();
        TestContext();
        TestDotLocal();
        ok(DeactivateActCtx(0, Cookie), "DeactivateActCtx failed: %lu\n", GetLastError());
        ReleaseActCtx(Context);
    }
    DeleteFileW(Path);
}
