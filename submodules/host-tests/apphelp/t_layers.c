/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Layers of a program in the registry
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "dll/appcompat/apphelp/layer.c"
#include <pseh/pseh2.h>
#include <sys/wait.h>
#include <unistd.h>
#include "hostcheck.h"

#define USER_KEY L"\\Registry\\User\\S-1-5-21"
#define FLAGS_KEY L"\\Software\\Microsoft\\Windows NT\\CurrentVersion\\AppCompatFlags"
#define PROGRAM L"C:\\app\\test.exe"
#define FILL 0xcccc

#ifndef REG_MULTI_SZ
#define REG_DWORD 4
#define REG_MULTI_SZ 7
#endif

typedef struct _KEY
{
    PCWSTR Name;
    BOOL Exists;
    BOOL HasLayers;
} KEY;

typedef struct _VALUE
{
    KEY *Key;
    WCHAR Name[700];
    ULONG Type;
    ULONG Size;
    WCHAR Data[512];
} VALUE;

ULONG g_ShimDebugLevel;
BOOL WINAPI SdbDeletePermLayerKeys(PCWSTR wszPath, BOOL bMachine);
BOOL WINAPI SdbSetPermLayerKeys(PCWSTR wszPath, PCWSTR wszLayers, BOOL bMachine);
VOID HostUseProcessorBlock(PVOID Pcr);

static KEY Machine = { L"\\Registry\\Machine" FLAGS_KEY };
static KEY User = { USER_KEY FLAGS_KEY };
static VALUE Values[4];
static LONG OpenKeys;
static LONG Allocations;
static LONG AllocationsUntilFailure;
static UINT DriveType;
static ULONG FileCount;
static ULONG FilesFound;

WCHAR *__cdecl wcspbrk(const WCHAR *s, const WCHAR *Set)
{
    for (; *s; ++s)
        for (const WCHAR *p = Set; *p; ++p)
            if (*p == *s)
                return (WCHAR *)s;
    return NULL;
}

size_t __cdecl wcscspn(const WCHAR *s, const WCHAR *Set)
{
    const WCHAR *End = wcspbrk(s, Set);

    return End ? (size_t)(End - s) : wcslen(s);
}

size_t __cdecl wcsspn(const WCHAR *s, const WCHAR *Set)
{
    size_t n = 0;

    while (s[n] && wcschr(Set, s[n]))
        ++n;
    return n;
}

BOOL WINAPIV ShimDbgPrint(SHIM_LOG_LEVEL Level, PCSTR FunctionName, PCSTR Format, ...) { return TRUE; }

static PVOID Allocate(SIZE_T Size)
{
    if (AllocationsUntilFailure && !--AllocationsUntilFailure)
        return NULL;
    ++Allocations;
    return calloc(1, Size);
}

LPVOID SdbpAlloc(SIZE_T size) { return Allocate(size); }

void SdbpFree(LPVOID mem)
{
    if (mem)
        --Allocations;
    free(mem);
}

DWORD SdbpStrlen(PCWSTR string) { return (DWORD)wcslen(string); }
DWORD SdbpStrsize(PCWSTR string) { return (SdbpStrlen(string) + 1) * sizeof(WCHAR); }

NTSTATUS NTAPI RtlFormatCurrentUserKeyPath(PUNICODE_STRING Path)
{
    PWSTR Buffer = Allocate(sizeof(USER_KEY));

    if (!Buffer)
        return STATUS_NO_MEMORY;
    wcscpy(Buffer, USER_KEY);
    RtlInitUnicodeString(Path, Buffer);
    return STATUS_SUCCESS;
}

VOID NTAPI RtlFreeUnicodeString(PUNICODE_STRING String)
{
    SdbpFree(String->Buffer);
    RtlZeroMemory(String, sizeof(*String));
}

static NTSTATUS ProcessStatus;
static ULONG_PTR Wow64Process;

NTSTATUS NTAPI NtQueryInformationProcess(HANDLE Process, PROCESSINFOCLASS Class, PVOID Information, ULONG Length, PULONG Returned)
{
    HOST_CHECK(Class == ProcessWow64Information && Length == sizeof(ULONG_PTR));
    if (NT_SUCCESS(ProcessStatus))
        *(PULONG_PTR)Information = Wow64Process;
    return ProcessStatus;
}

static KEY *FindKey(POBJECT_ATTRIBUTES Attributes, BOOL *Layers)
{
    KEY *Keys[] = { &Machine, &User };

    for (ULONG n = 0; n < _countof(Keys); ++n)
    {
        size_t Length = wcslen(Keys[n]->Name);
        PCWSTR Name = Attributes->ObjectName->Buffer;

        if (wcsncmp(Name, Keys[n]->Name, Length))
            continue;
        *Layers = !wcscmp(Name + Length, L"\\Layers");
        HOST_CHECK(*Layers || !Name[Length]);
        return Keys[n];
    }
    HOST_CHECK(FALSE);
    return NULL;
}

NTSTATUS NTAPI NtOpenKey(PHANDLE Handle, ACCESS_MASK Access, POBJECT_ATTRIBUTES Attributes)
{
    BOOL Layers;
    KEY *Key = FindKey(Attributes, &Layers);

    if (!Key->Exists || (Layers && !Key->HasLayers))
        return STATUS_OBJECT_NAME_NOT_FOUND;
    ++OpenKeys;
    *Handle = Key;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI NtCreateKey(PHANDLE Handle, ACCESS_MASK Access, POBJECT_ATTRIBUTES Attributes, ULONG Index,
                           PUNICODE_STRING Class, ULONG Options, PULONG Disposition)
{
    BOOL Layers;
    KEY *Key = FindKey(Attributes, &Layers);

    if (Layers && !Key->Exists)
        return STATUS_OBJECT_NAME_NOT_FOUND;
    if (Layers)
        Key->HasLayers = TRUE;
    Key->Exists = TRUE;
    ++OpenKeys;
    *Handle = Key;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI NtClose(HANDLE Handle)
{
    --OpenKeys;
    return STATUS_SUCCESS;
}

static VALUE *FindValue(KEY *Key, PCWSTR Name)
{
    for (ULONG n = 0; n < _countof(Values); ++n)
        if (Values[n].Key == Key && !_wcsicmp(Values[n].Name, Name))
            return &Values[n];
    return NULL;
}

NTSTATUS NTAPI NtQueryValueKey(HANDLE Handle, PUNICODE_STRING Name, KEY_VALUE_INFORMATION_CLASS Class, PVOID Buffer,
                               ULONG Length, PULONG Returned)
{
    PKEY_VALUE_PARTIAL_INFORMATION Information = Buffer;
    VALUE *Value = FindValue(Handle, Name->Buffer);
    ULONG Head = FIELD_OFFSET(KEY_VALUE_PARTIAL_INFORMATION, Data);

    HOST_CHECK(Class == KeyValuePartialInformation);
    if (!Value)
        return STATUS_OBJECT_NAME_NOT_FOUND;
    *Returned = Head + Value->Size;
    Information->TitleIndex = 0;
    Information->Type = Value->Type;
    Information->DataLength = Value->Size;
    memcpy(Information->Data, Value->Data, min(Value->Size, Length - Head));
    return *Returned > Length ? STATUS_BUFFER_OVERFLOW : STATUS_SUCCESS;
}

NTSTATUS NTAPI NtSetValueKey(HANDLE Handle, PUNICODE_STRING Name, ULONG Index, ULONG Type, PVOID Data, ULONG Size)
{
    VALUE *Value = FindValue(Handle, Name->Buffer);

    if (!Value)
        Value = FindValue(NULL, L"");
    Value->Key = Handle;
    wcscpy(Value->Name, Name->Buffer);
    Value->Type = Type;
    Value->Size = Size;
    memcpy(Value->Data, Data, Size);
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI NtDeleteValueKey(HANDLE Handle, PUNICODE_STRING Name)
{
    VALUE *Value = FindValue(Handle, Name->Buffer);

    if (!Value)
        return STATUS_OBJECT_NAME_NOT_FOUND;
    memset(Value, 0, sizeof(*Value));
    return STATUS_SUCCESS;
}

DWORD WINAPI GetLastError(void) { return ERROR_FILE_NOT_FOUND; }
UINT WINAPI GetDriveTypeW(LPCWSTR Root) { return Root[0] == L'C' ? DRIVE_FIXED : DriveType; }

DWORD WINAPI GetLongPathNameW(LPCWSTR Short, LPWSTR Long, DWORD Size)
{
    WCHAR Text[1024];
    PWSTR Tilde;
    DWORD Length;

    if (!Short || !*Short || wcsstr(Short, L"missing"))
        return 0;
    wcscpy(Text, Short);
    Tilde = wcsstr(Text, L"PROGRA~1");
    if (Tilde)
    {
        wcscpy(Tilde, L"Program Files");
        wcscpy(Tilde + 13, Short + (Tilde - Text) + 8);
    }
    Length = (DWORD)wcslen(Text);
    if (Length >= Size)
        return Length + 1;
    wcscpy(Long, Text);
    return Length;
}

static VOID SetFile(LPWIN32_FIND_DATAW Data)
{
    memset(Data, 0, sizeof(*Data));
    Data->dwFileAttributes = FilesFound == 1 ? FILE_ATTRIBUTE_DIRECTORY : FILE_ATTRIBUTE_NORMAL;
    Data->nFileSizeLow = 1 << FilesFound;
    ++FilesFound;
}

HANDLE WINAPI FindFirstFileW(LPCWSTR Name, LPWIN32_FIND_DATAW Data)
{
    HOST_CHECK(Name[wcslen(Name) - 1] == L'*');
    if (!FileCount)
        return INVALID_HANDLE_VALUE;
    FilesFound = 0;
    SetFile(Data);
    return &FilesFound;
}

BOOL WINAPI FindNextFileW(HANDLE Handle, LPWIN32_FIND_DATAW Data)
{
    if (FilesFound == FileCount)
        return FALSE;
    SetFile(Data);
    return TRUE;
}

BOOL WINAPI FindClose(HANDLE Handle) { return TRUE; }

static VOID Reset(VOID)
{
    memset(Values, 0, sizeof(Values));
    Machine.Exists = Machine.HasLayers = User.Exists = User.HasLayers = TRUE;
    DriveType = DRIVE_FIXED;
    FileCount = 0;
}

static VOID Store(KEY *Key, PCWSTR Name, ULONG Type, PCWSTR Text, ULONG Size)
{
    UNICODE_STRING String;

    RtlInitUnicodeString(&String, Name);
    NtSetValueKey(Key, &String, 0, Type, (PVOID)Text, Size);
}

static VOID StoreText(KEY *Key, PCWSTR Name, PCWSTR Text) { Store(Key, Name, REG_SZ, Text, SdbpStrsize(Text)); }

static BOOL Holds(KEY *Key, PCWSTR Name, PCWSTR Text)
{
    VALUE *Value = FindValue(Key, Name);

    return Text ? Value && Value->Type == REG_SZ && Value->Size == SdbpStrsize(Text) && !wcscmp(Value->Data, Text) : !Value;
}

static VOID CheckBalance(PCSTR What)
{
    HOST_CHECK_MSG(Allocations == 0, "%s: %d allocations left", What, Allocations);
    HOST_CHECK_MSG(OpenKeys == 0, "%s: %d keys open", What, OpenKeys);
    Allocations = OpenKeys = AllocationsUntilFailure = 0;
}

static VOID TestDrive(VOID)
{
    static const struct { PCWSTR Path; UINT Type; BOOL Allowed; } Cases[] =
    {
        { NULL, 0, FALSE }, { L"D:\\a.exe", DRIVE_FIXED, TRUE }, { L"D:\\a.exe", DRIVE_CDROM, TRUE },
        { L"D:\\a.exe", DRIVE_REMOTE, FALSE }, { L"D:\\", DRIVE_REMOVABLE, TRUE }, { L"D:", DRIVE_FIXED, FALSE },
        { L"\\\\server\\a.exe", DRIVE_FIXED, FALSE }, { L"a.exe", DRIVE_FIXED, FALSE },
    };

    Reset();
    for (ULONG n = 0; n < _countof(Cases); ++n)
    {
        DriveType = Cases[n].Type;
        HOST_CHECK_MSG(AllowPermLayer(Cases[n].Path) == Cases[n].Allowed, "allowed layer %u", n);
    }
}

static VOID CheckGet(PCSTR What, DWORD Flags, DWORD Size, BOOL Expected, DWORD ExpectedSize, PCWSTR ExpectedText)
{
    WCHAR Buffer[600];
    volatile BOOL Fault = FALSE;
    volatile BOOL Result = FALSE;
    DWORD Bytes = Size;
    ULONG Index;

    for (Index = 0; Index < _countof(Buffer); ++Index)
        Buffer[Index] = FILL;
    Result = SdbGetPermLayerKeys(PROGRAM, Buffer, &Bytes, Flags);
    HOST_CHECK_MSG(Result == Expected && Bytes == ExpectedSize, "%s, buffer of %u bytes: result %d, %u bytes", What, Size, Result, Bytes);
    if (Expected)
        HOST_CHECK_MSG(!wcscmp(Buffer, ExpectedText), "%s, buffer of %u bytes: wrong text", What, Size);
    for (Index = Size / sizeof(WCHAR); Index < _countof(Buffer) && Buffer[Index] == FILL; ++Index)
        ;
    HOST_CHECK_MSG(Index == _countof(Buffer), "%s, buffer of %u bytes: written at byte %u", What, Size, (UINT)(Index * sizeof(WCHAR)));

    Bytes = 0;
    _SEH2_TRY
    {
        Result = SdbGetPermLayerKeys(PROGRAM, NULL, &Bytes, Flags);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Fault = TRUE;
    }
    _SEH2_END;
    HOST_CHECK_MSG(!Fault && Result == !!ExpectedSize && Bytes == ExpectedSize, "%s, no buffer: fault %d, result %d, %u bytes",
                   What, Fault, Result, Bytes);
    Allocations = OpenKeys = 0;
}

static VOID TestGet(VOID)
{
    WCHAR Long[512];
    DWORD Size = 0;

    Reset();
    HOST_CHECK(!SdbGetPermLayerKeys(NULL, Long, &Size, GPLK_USER) && !SdbGetPermLayerKeys(PROGRAM, Long, NULL, GPLK_USER));
    CheckGet("no value", GPLK_USER | GPLK_MACHINE, 100, FALSE, 0, NULL);
    StoreText(&Machine, PROGRAM, L"WINXPSP3 WINXPSP2");
    StoreText(&User, PROGRAM, L"RUNASADMIN WINXPSP3");
    CheckGet("no flag", 0, 100, FALSE, 0, NULL);
    CheckGet("machine", GPLK_MACHINE, 100, TRUE, 36, L"WINXPSP3 WINXPSP2");
    CheckGet("machine", GPLK_MACHINE, 36, TRUE, 36, L"WINXPSP3 WINXPSP2");
    CheckGet("machine", GPLK_MACHINE, 34, FALSE, 36, NULL);
    CheckGet("user", GPLK_USER, 40, TRUE, 40, L"RUNASADMIN WINXPSP3");
    CheckGet("user", GPLK_USER, 20, FALSE, 40, NULL);
    CheckGet("both", GPLK_USER | GPLK_MACHINE, 100, TRUE, 76, L"WINXPSP3 WINXPSP2 RUNASADMIN WINXPSP3");
    CheckGet("both", GPLK_USER | GPLK_MACHINE, 76, TRUE, 76, L"WINXPSP3 WINXPSP2 RUNASADMIN WINXPSP3");
    CheckGet("both", GPLK_USER | GPLK_MACHINE, 74, FALSE, 76, NULL);
    CheckGet("both", GPLK_USER | GPLK_MACHINE, 38, FALSE, 76, NULL);
    CheckGet("both", GPLK_USER | GPLK_MACHINE, 36, FALSE, 76, NULL);
    StoreText(&User, PROGRAM, L"");
    Values[1].Key = NULL;
    CheckGet("machine of both", GPLK_USER | GPLK_MACHINE, 36, TRUE, 36, L"WINXPSP3 WINXPSP2");
    CheckGet("machine of both", GPLK_USER | GPLK_MACHINE, 100, TRUE, 36, L"WINXPSP3 WINXPSP2");

    Store(&Machine, PROGRAM, REG_SZ, L"TEST", 8);
    CheckGet("no terminator", GPLK_MACHINE, 100, TRUE, 10, L"TEST");
    CheckGet("no terminator", GPLK_MACHINE, 8, FALSE, 10, NULL);
    Store(&Machine, PROGRAM, REG_MULTI_SZ, L"TEST\0", 12);
    CheckGet("list of strings", GPLK_MACHINE, 100, FALSE, 0, NULL);
    Store(&Machine, PROGRAM, REG_DWORD, L"TEST", 4);
    CheckGet("number", GPLK_MACHINE, 100, FALSE, 0, NULL);
    for (ULONG n = 0; n < 300; ++n)
        Long[n] = L'A';
    Long[300] = 0;
    StoreText(&Machine, PROGRAM, Long);
    CheckGet("long value", GPLK_MACHINE, 700, TRUE, 602, Long);
    Machine.HasLayers = FALSE;
    CheckGet("no key", GPLK_MACHINE, 100, FALSE, 0, NULL);
}

static VOID TestSet(VOID)
{
    KEY *Keys[] = { &User, &Machine };

    for (ULONG n = 0; n < _countof(Keys); ++n)
    {
        Reset();
        Keys[n]->Exists = Keys[n]->HasLayers = FALSE;
        HOST_CHECK_MSG(SdbDeletePermLayerKeys(PROGRAM, n), "key %u: nothing to delete", n);
        HOST_CHECK_MSG(SdbSetPermLayerKeys(PROGRAM, NULL, n) && SdbSetPermLayerKeys(PROGRAM, L"", n), "key %u: no layers", n);
        HOST_CHECK(!Keys[n]->Exists);
        HOST_CHECK_MSG(SdbSetPermLayerKeys(PROGRAM, L"TEST", n) && Holds(Keys[n], PROGRAM, L"TEST"), "key %u: first layer", n);
        HOST_CHECK(SdbSetPermLayerKeys(PROGRAM, NULL, n) && Holds(Keys[n], PROGRAM, NULL));
        HOST_CHECK(SdbDeletePermLayerKeys(PROGRAM, n));
        HOST_CHECK(!SdbDeletePermLayerKeys(NULL, n) && !SdbDeletePermLayerKeys(L"", n));
        CheckBalance("set and delete");
    }

    Reset();
    HOST_CHECK_MSG(SdbSetPermLayerKeys(L"C:\\missing\\a.exe", L"TEST", FALSE) && Holds(&User, L"C:\\missing\\a.exe", L"TEST"),
                   "a program that does not exist");
    HOST_CHECK(SdbSetPermLayerKeys(L"C:\\PROGRA~1\\a.exe", L"TEST", FALSE) && Holds(&User, L"C:\\Program Files\\a.exe", L"TEST"));
    HOST_CHECK(!SdbSetPermLayerKeys(L"C:\\missing~1\\a.exe", L"TEST", FALSE));
    CheckBalance("names");
}

static VOID TestPathLength(VOID)
{
    static const struct { ULONG Length; BOOL Fits; } Cases[] =
    {
        { 100, TRUE }, { 200, TRUE }, { 259, TRUE }, { 260, FALSE }, { 300, FALSE }, { 519, FALSE }, { 600, FALSE }
    };
    WCHAR Path[700];

    for (ULONG n = 0; n < _countof(Cases); ++n)
    {
        Reset();
        wcscpy(Path, L"C:\\dir\\");
        for (ULONG i = 7; i < Cases[n].Length; ++i)
            Path[i] = L'a';
        Path[Cases[n].Length] = 0;
        HOST_CHECK_MSG(SdbSetPermLayerKeys(Path, L"TEST", FALSE) == Cases[n].Fits, "path of %u characters", Cases[n].Length);
        HOST_CHECK_MSG(Holds(&User, Path, Cases[n].Fits ? L"TEST" : NULL), "path of %u characters: wrong value", Cases[n].Length);
        CheckBalance("long path");
    }
}

static VOID TestMedia(VOID)
{
    static const UINT Types[] = { DRIVE_REMOVABLE, DRIVE_CDROM, DRIVE_REMOTE };
    WCHAR Path[300], Name[300];

    for (ULONG n = 0; n < _countof(Types); ++n)
    {
        Reset();
        DriveType = Types[n];
        FileCount = 4;
        HOST_CHECK_MSG(SdbSetPermLayerKeys(L"D:\\dir\\a.exe", L"TEST", FALSE) &&
                       Holds(&User, L"SIGN.MEDIA=4 dir\\a.exe", L"TEST"), "drive type %u", Types[n]);
        CheckBalance("medium");
    }
    Reset();
    HOST_CHECK(SdbSetPermLayerKeys(L"D:\\dir\\a.exe", L"TEST", FALSE) && Holds(&User, L"D:\\dir\\a.exe", L"TEST"));

    Reset();
    DriveType = DRIVE_CDROM;
    HOST_CHECK(!SdbSetPermLayerKeys(L"D:\\dir\\a.exe", L"TEST", FALSE));
    CheckBalance("empty medium");
    FileCount = 12;
    HOST_CHECK_MSG(SdbSetPermLayerKeys(L"D:\\dir\\a.exe", L"TEST", FALSE) && Holds(&User, L"SIGN.MEDIA=100 dir\\a.exe", L"TEST"),
                   "medium with many files");
    CheckBalance("medium with many files");

    for (ULONG Length = 240; Length < 260; ++Length)
    {
        BOOL Fits = Length + 10 < MAX_PATH;

        Reset();
        DriveType = DRIVE_CDROM;
        FileCount = 4;
        wcscpy(Path, L"D:\\dir\\");
        for (ULONG i = 7; i < Length; ++i)
            Path[i] = L'a';
        Path[Length] = 0;
        wcscpy(Name, L"SIGN.MEDIA=4 ");
        wcscat(Name, Path + 3);
        HOST_CHECK_MSG(SdbSetPermLayerKeys(Path, L"TEST", FALSE) == Fits, "medium, path of %u characters", Length);
        HOST_CHECK_MSG(Holds(&User, Name, Fits ? L"TEST" : NULL) && !Values[Fits].Key, "medium, path of %u characters: wrong name", Length);
        CheckBalance("medium, long path");
    }
}

static VOID CheckState(PCWSTR Before, PCWSTR Layer, DWORD Flags, BOOL Enable, BOOL Expected, PCWSTR After, ULONG Line)
{
    BOOL Result;

    Reset();
    if (Before)
        StoreText(&User, PROGRAM, Before);
    Result = SetPermLayerState(PROGRAM, Layer, Flags, FALSE, Enable);
    HOST_CHECK_MSG(Result == Expected, "state of line %u: result %d", Line, Result);
    HOST_CHECK_MSG(Holds(&User, PROGRAM, After), "state of line %u: wrong value", Line);
    CheckBalance("state");
}

#define CHECK_STATE(Before, Layer, Flags, Enable, Expected, After) CheckState(Before, Layer, Flags, Enable, Expected, After, __LINE__)

static VOID TestState(VOID)
{
    WCHAR Old[320], New[320];

    CHECK_STATE(NULL, NULL, 0, TRUE, FALSE, NULL);
    CHECK_STATE(NULL, L"", 0, TRUE, TRUE, NULL);
    CHECK_STATE(NULL, L"TEST", 0, FALSE, TRUE, NULL);
    CHECK_STATE(NULL, L"TEST", 0, TRUE, TRUE, L"TEST");
    CHECK_STATE(L"TEST", L"", 0, TRUE, TRUE, L"TEST");
    CHECK_STATE(L"TEST", L"test", 0, TRUE, TRUE, L"test");
    CHECK_STATE(L"TEST", L"TEST1", 0, TRUE, TRUE, L"TEST1 TEST");
    CHECK_STATE(L"TEST2 TEST1 TEST", L"TEST1", 0, FALSE, TRUE, L"TEST2 TEST");
    CHECK_STATE(L"TEST2", L"TEST2", 0, FALSE, TRUE, NULL);
    CHECK_STATE(L"# TEST", L"TEST2", 2, TRUE, TRUE, L"!# TEST2 TEST");
    CHECK_STATE(L"!# TEST3 TEST TEST2", L"TEST2", 2, FALSE, TRUE, L"# TEST3 TEST");
    CHECK_STATE(L"!#!# TEST2 \t  TEST2 !#  \t TEST    ", L"TEST2", 0, TRUE, TRUE, L"!# TEST2 !# TEST");
    CHECK_STATE(L"     !#!# TEST2 \t  TEST2 !#  \t TEST    ", L"", 1, FALSE, TRUE, L"! TEST2 TEST2 !# TEST");
    CHECK_STATE(L"TEST2", L"TEST TEST2", 3, TRUE, FALSE, L"TEST2");
    CHECK_STATE(L"TEST2", L"#", 0, TRUE, FALSE, L"TEST2");
    CHECK_STATE(L"TEST2", L"!TEST", 0, TRUE, FALSE, L"TEST2");
    CHECK_STATE(NULL, L"TEST\tTEST2", 0, TRUE, FALSE, NULL);
    CHECK_STATE(NULL, L"TEST<", 0, TRUE, FALSE, NULL);
    CHECK_STATE(NULL, L"TEST>", 0, TRUE, FALSE, NULL);
    CHECK_STATE(NULL, L"$TEST", 0, TRUE, FALSE, NULL);
    CHECK_STATE(NULL, L"TEST", 0x3f, TRUE, TRUE, L"!#$~^@ TEST");
    CHECK_STATE(L"@$ TEST", L"TEST2", 0x20, FALSE, TRUE, L"$ TEST");
    CHECK_STATE(L"!# TEST", L"TEST", 0, FALSE, TRUE, NULL);
    CHECK_STATE(L"# ONE<a b> TWO<c>", L"NEW", 0, TRUE, TRUE, L"# NEW ONE<a b> TWO<c>");
    CHECK_STATE(L"ONE<a b> TWO<c>", L"ONE", 0, FALSE, TRUE, L"TWO<c>");
    CHECK_STATE(L"TWO ONE<a b", L"NEW", 0, TRUE, TRUE, L"NEW TWO");
    for (ULONG Flag = 6; Flag < 32; ++Flag)
        CHECK_STATE(NULL, L"TEST", 1u << Flag, TRUE, FALSE, NULL);

    for (ULONG Length = 248; Length < 300; ++Length)
    {
        BOOL Fits = Length + 5 < 256;

        for (ULONG i = 0; i < Length; ++i)
            Old[i] = L'A' + i % 26;
        Old[Length] = 0;
        wcscpy(New, L"TEST ");
        wcscat(New, Old);
        CheckState(Old, L"TEST", 0, TRUE, Fits, Fits ? New : Old, Length);
    }
    HOST_CHECK(!SetPermLayerState(NULL, L"TEST", 0, FALSE, TRUE) && !SetPermLayerState(L"", L"TEST", 0, FALSE, FALSE));
}

static VOID TestWithoutMemory(VOID)
{
    for (LONG Failure = 1; Failure <= 4; ++Failure)
    {
        for (ULONG n = 0; n < 6; ++n)
        {
            volatile BOOL Fault = FALSE;
            WCHAR Buffer[100];
            DWORD Size = sizeof(Buffer);

            Reset();
            StoreText(&Machine, PROGRAM, L"TEST");
            StoreText(&User, PROGRAM, L"TEST");
            AllocationsUntilFailure = Failure;
            _SEH2_TRY
            {
                if (n < 2)
                    SdbGetPermLayerKeys(PROGRAM, Buffer, &Size, n ? GPLK_MACHINE : GPLK_USER);
                else if (n < 4)
                    SdbSetPermLayerKeys(PROGRAM, L"NEW", n - 2);
                else
                    SdbDeletePermLayerKeys(PROGRAM, n - 4);
            }
            _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
            {
                Fault = TRUE;
                Allocations = OpenKeys = 0;
            }
            _SEH2_END;
            HOST_CHECK_MSG(!Fault, "call %u, allocation %d: memory fault", n, Failure);
            CheckBalance("no memory");
        }
    }
}

static BOOL HasFlag(NTSTATUS Status, ULONG_PTR Process, ACCESS_MASK Expected)
{
    pid_t Child = fork();
    int Result = 1;

    if (!Child)
    {
        ProcessStatus = Status;
        Wow64Process = Process;
        _exit(Wow64QueryFlag() != Expected);
    }
    return waitpid(Child, &Result, 0) == Child && !Result;
}

static void TestRegistryView(void)
{
    HOST_CHECK(HasFlag(STATUS_SUCCESS, 0, 0));
    HOST_CHECK(HasFlag(STATUS_SUCCESS, 0x7ffd0000, KEY_WOW64_64KEY));
    HOST_CHECK(HasFlag(STATUS_INVALID_INFO_CLASS, 0x7ffd0000, 0));
}

int main(void)
{
    static TEB Teb;

    Teb.NtTib.Self = &Teb.NtTib;
    HostUseProcessorBlock(&Teb);
    wcscpy((PWSTR)SharedUserData->NtSystemRoot, L"C:\\Windows");
    TestRegistryView();
    TestDrive();
    TestGet();
    TestSet();
    TestPathLength();
    TestMedia();
    TestState();
    TestWithoutMemory();
    return HOST_CHECK_DONE();
}
