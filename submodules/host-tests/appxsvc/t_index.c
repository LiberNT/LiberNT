/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A deployment stopped or refused at any write leaves each user one working version of a package and no other files
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define WIN32_LEAN_AND_MEAN
#include "sdk/lib/appxindex/appxindex.c"
#include "base/services/appxsvc/index.c"
#include <setjmp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(e) do { Checks++; if (!(e)) { Failures++; printf("%s:%d: write %u, recovery write %u: %s\n", Case, __LINE__, StopWrite, RecoveryWrite, #e); } } while (0)

#define USER_A L"S-1-5-21-1-2-3-1001"
#define USER_B L"S-1-5-21-1-2-3-1002"
#define OLD L"Test.App_1.0.0.0_x64__abcdefghjkmnp"
#define NEW L"Test.App_1.10.0.0_x64__abcdefghjkmnp"
#define OTHER L"Test.Other_1.0.0.0_x64__abcdefghjkmnp"

typedef struct _VALUE
{
    WCHAR Name[32];
    DWORD Type, Size;
    BYTE Data[128];
} VALUE;

typedef struct _KEY
{
    BOOL Used;
    WCHAR Path[256];
    ULONGLONG Time;
    VALUE Values[10];
} KEY;

typedef enum _STOP_KIND
{
    StopNever,
    StopProcess,
    StopError,
    StopErrorsFromNow
} STOP_KIND;

static KEY Keys[64], Saved[64];
static ULONGLONG Clock;
static STOP_KIND StopKind;
static unsigned Checks, Failures, Writes, StopWrite, RecoveryWrite, OpenKeys;
static const char *Case = "";
static BOOL Signed, Held;
static BYTE BlockMapHash[APPX_BLOCK_MAP_HASH_SIZE] = { 1, 2, 3 };
static jmp_buf Stopped;

HANDLE WINAPI GetProcessHeap(VOID) { return (HANDLE)1; }
LPVOID WINAPI HeapAlloc(HANDLE Heap, DWORD Flags, SIZE_T Size) { return calloc(1, Size); }
BOOL WINAPI HeapFree(HANDLE Heap, DWORD Flags, LPVOID Memory) { free(Memory); return TRUE; }
HLOCAL WINAPI LocalFree(HLOCAL Memory) { return NULL; }
DWORD WINAPI GetLastError(VOID) { return ERROR_SUCCESS; }
LONG WINAPI CompareFileTime(const FILETIME *First, const FILETIME *Second) { return memcmp(First, Second, sizeof(*First)); }

int WINAPI CompareStringOrdinal(LPCWCH First, int FirstLength, LPCWCH Second, int SecondLength, BOOL IgnoreCase)
{
    int Result;

    if (FirstLength < 0)
        FirstLength = wcslen(First);
    if (SecondLength < 0)
        SecondLength = wcslen(Second);
    Result = (IgnoreCase ? _wcsnicmp : wcsncmp)(First, Second, min(FirstLength, SecondLength));
    if (!Result)
        Result = FirstLength - SecondLength;
    return Result < 0 ? CSTR_LESS_THAN : Result ? CSTR_GREATER_THAN : CSTR_EQUAL;
}

BOOL WINAPI ConvertStringSecurityDescriptorToSecurityDescriptorW(LPCWSTR Text, DWORD Revision, PSECURITY_DESCRIPTOR *Descriptor, PULONG Size)
{
    *Descriptor = (PSECURITY_DESCRIPTOR)1;
    return TRUE;
}

/* The writes reach the disk in order, so what a stop leaves is every write before it */
static BOOL BeforeWrite(VOID)
{
    Writes++;
    if (StopKind == StopErrorsFromNow)
        return Writes < StopWrite;
    if (StopKind == StopNever || Writes != StopWrite)
        return TRUE;
    if (StopKind == StopProcess)
        longjmp(Stopped, 1);
    return FALSE;
}

static KEY *FindKey(PCWSTR Path)
{
    unsigned i;

    for (i = 0; i < ARRAYSIZE(Keys); i++)
    {
        if (Keys[i].Used && !_wcsicmp(Keys[i].Path, Path))
            return &Keys[i];
    }
    return NULL;
}

static KEY *ParentOf(const KEY *Key)
{
    WCHAR Path[256];

    wcscpy(Path, Key->Path);
    if (!wcsrchr(Path, L'\\'))
        return NULL;
    *wcsrchr(Path, L'\\') = 0;
    return FindKey(Path);
}

static void Touch(KEY *Key)
{
    if (Key)
        Key->Time = ++Clock;
}

static KEY *AddKey(PCWSTR Path)
{
    KEY *Key = FindKey(Path);
    WCHAR Parent[256];
    unsigned i;

    if (Key)
        return Key;
    wcscpy(Parent, Path);
    if (wcsrchr(Parent, L'\\'))
    {
        *wcsrchr(Parent, L'\\') = 0;
        AddKey(Parent);
    }
    for (i = 0; i < ARRAYSIZE(Keys) && Keys[i].Used; i++)
        ;
    if (i == ARRAYSIZE(Keys))
        abort();
    memset(&Keys[i], 0, sizeof(Keys[i]));
    Keys[i].Used = TRUE;
    wcscpy(Keys[i].Path, Path);
    Touch(ParentOf(&Keys[i]));
    return &Keys[i];
}

static PCWSTR PathOf(HKEY Root, PCWSTR Path)
{
    static WCHAR Full[256];

    if (Root == HKEY_LOCAL_MACHINE)
        return Path;
    if (_snwprintf(Full, ARRAYSIZE(Full), L"%s\\%s", ((KEY *)Root)->Path, Path) >= (int)ARRAYSIZE(Full) - 1)
        abort();
    return Full;
}

LSTATUS WINAPI RegOpenKeyExW(HKEY Root, LPCWSTR Path, DWORD Options, REGSAM Access, PHKEY Result)
{
    KEY *Key = FindKey(PathOf(Root, Path));

    if (!Key)
        return ERROR_FILE_NOT_FOUND;
    OpenKeys++;
    *Result = (HKEY)Key;
    return ERROR_SUCCESS;
}

LSTATUS WINAPI RegCreateKeyExW(HKEY Root, LPCWSTR Path, DWORD Reserved, LPWSTR Class, DWORD Options, REGSAM Access,
                               const LPSECURITY_ATTRIBUTES Attributes, PHKEY Result, LPDWORD Disposition)
{
    Path = PathOf(Root, Path);
    if (!FindKey(Path) && !BeforeWrite())
        return ERROR_DISK_FULL;
    OpenKeys++;
    *Result = (HKEY)AddKey(Path);
    return ERROR_SUCCESS;
}

LSTATUS WINAPI RegCloseKey(HKEY Key)
{
    if (!OpenKeys)
        abort();
    OpenKeys--;
    return ERROR_SUCCESS;
}

LSTATUS WINAPI RegSetKeySecurity(HKEY Key, SECURITY_INFORMATION Information, PSECURITY_DESCRIPTOR Descriptor)
{
    return BeforeWrite() ? ERROR_SUCCESS : ERROR_DISK_FULL;
}

LSTATUS WINAPI RegFlushKey(HKEY Key)
{
    return BeforeWrite() ? ERROR_SUCCESS : ERROR_DISK_FULL;
}

LSTATUS WINAPI RegSetValueExW(HKEY Handle, LPCWSTR Name, DWORD Reserved, DWORD Type, const BYTE *Data, DWORD Size)
{
    KEY *Key = (KEY *)Handle;
    unsigned i;

    if (!BeforeWrite())
        return ERROR_DISK_FULL;
    for (i = 0; i < ARRAYSIZE(Key->Values) && Key->Values[i].Name[0] && _wcsicmp(Key->Values[i].Name, Name); i++)
        ;
    if (i == ARRAYSIZE(Key->Values) || Size > sizeof(Key->Values[i].Data))
        abort();
    wcscpy(Key->Values[i].Name, Name);
    Key->Values[i].Type = Type;
    Key->Values[i].Size = Size;
    memcpy(Key->Values[i].Data, Data, Size);
    Touch(Key);
    return ERROR_SUCCESS;
}

LSTATUS WINAPI RegQueryValueExW(HKEY Handle, LPCWSTR Name, LPDWORD Reserved, LPDWORD Type, LPBYTE Data, LPDWORD Size)
{
    KEY *Key = (KEY *)Handle;
    DWORD Space = *Size;
    unsigned i;

    for (i = 0; i < ARRAYSIZE(Key->Values) && _wcsicmp(Key->Values[i].Name, Name); i++)
        ;
    if (i == ARRAYSIZE(Key->Values))
        return ERROR_FILE_NOT_FOUND;
    *Type = Key->Values[i].Type;
    *Size = Key->Values[i].Size;
    if (!Data)
        return ERROR_SUCCESS;
    if (Space < *Size)
        return ERROR_MORE_DATA;
    memcpy(Data, Key->Values[i].Data, *Size);
    return ERROR_SUCCESS;
}

static KEY *Child(KEY *Parent, DWORD Index)
{
    unsigned i;

    for (i = 0; i < ARRAYSIZE(Keys); i++)
    {
        if (Keys[i].Used && ParentOf(&Keys[i]) == Parent && !Index--)
            return &Keys[i];
    }
    return NULL;
}

LSTATUS WINAPI RegQueryInfoKeyW(HKEY Key, LPWSTR Class, LPDWORD ClassSize, LPDWORD Reserved, LPDWORD Count, LPDWORD MaxName,
                                LPDWORD MaxClass, LPDWORD Values, LPDWORD MaxValueName, LPDWORD MaxValue, LPDWORD Security,
                                PFILETIME Time)
{
    for (*Count = 0; Child((KEY *)Key, *Count); ++*Count)
        ;
    memcpy(Time, &((KEY *)Key)->Time, sizeof(*Time));
    return ERROR_SUCCESS;
}

LSTATUS WINAPI RegEnumKeyExW(HKEY Key, DWORD Index, LPWSTR Name, LPDWORD Length, LPDWORD Reserved, LPWSTR Class,
                             LPDWORD ClassLength, PFILETIME Time)
{
    KEY *Found = Child((KEY *)Key, Index);

    if (!Found)
        return ERROR_NO_MORE_ITEMS;
    wcscpy(Name, wcsrchr(Found->Path, L'\\') + 1);
    *Length = wcslen(Name);
    return ERROR_SUCCESS;
}

LSTATUS WINAPI RegDeleteKeyExW(HKEY Parent, LPCWSTR Name, REGSAM Access, DWORD Reserved)
{
    KEY *Key = FindKey(PathOf(Parent, Name));

    if (!Key)
        return ERROR_FILE_NOT_FOUND;
    if (Child(Key, 0))
        return ERROR_ACCESS_DENIED;
    if (!BeforeWrite())
        return ERROR_DISK_FULL;
    Key->Used = FALSE;
    Touch(ParentOf(Key));
    return ERROR_SUCCESS;
}

/* The folders of the packages are kept as keys too */
static KEY *FindFiles(PCWSTR FullName)
{
    WCHAR Path[256];

    _snwprintf(Path, ARRAYSIZE(Path), L"Files\\%s", FullName);
    return FindKey(Path);
}

LONG AppxStageRemove(PCWSTR FullName)
{
    KEY *Files = FindFiles(FullName);

    CHECK(AppxIndexReadState(APPX_INDEX_PACKAGES, NULL, FullName) != APPX_STATE_READY);
    if (Files && (Held || !BeforeWrite()))
        return ERROR_SHARING_VIOLATION;
    if (Files)
        Files->Used = FALSE;
    return ERROR_SUCCESS;
}

BOOL AppxStageExists(PCWSTR FullName) { return FindFiles(FullName) != NULL; }

LONG AppxStageCommit(PCWSTR Folder, PCWSTR FullName)
{
    WCHAR Path[256];

    CHECK(!wcscmp(Folder, L"staged"));
    CHECK(AppxIndexReadState(APPX_INDEX_PACKAGES, NULL, FullName) == APPX_STATE_PENDING && !FindFiles(FullName));
    if (!BeforeWrite())
        return ERROR_DISK_FULL;
    _snwprintf(Path, ARRAYSIZE(Path), L"Files\\%s", FullName);
    AddKey(Path);
    return ERROR_SUCCESS;
}

static LONG Deploy(PCWSTR Sid, PCWSTR FullName, PCWSTR OldFullName)
{
    static APPX_APPLICATION Applications[] = { { L"App", L"a.exe", L"First" }, { L"Second.App", L"b\\b.exe", L"Second" } };
    static APPX_MANIFEST Manifest;
    APPX_INDEX_ENTRY Entry = { FullName, FullName, &Manifest };

    if (Signed)
    {
        Entry.BlockMapHash = BlockMapHash;
        Entry.StagedFolder = L"staged";
    }
    wcscpy(Manifest.Publisher, L"CN=Test");
    wcscpy(Manifest.DisplayName, FullName);
    wcscpy(Manifest.PublisherDisplayName, L"Test");
    wcscpy(Manifest.Logo, L"logo.png");
    Manifest.ApplicationCount = ARRAYSIZE(Applications);
    Manifest.Applications = Applications;
    return AppxIndexUpdate(Sid, &Entry, OldFullName, 42);
}

static void CheckApplication(PCWSTR FullName, PCWSTR Id, PCWSTR Value, PCWSTR Expected)
{
    PWSTR Text;

    CHECK(AppxIndexReadApplication(FullName, Id, Value, &Text) == ERROR_SUCCESS);
    CHECK(Text && !wcscmp(Text, Expected));
    AppxIndexFree(Text);
}

static void CheckApplications(PCWSTR FullName)
{
    PWSTR Text;

    CheckApplication(FullName, L"App", APPX_VALUE_EXECUTABLE, L"a.exe");
    CheckApplication(FullName, L"App", APPX_VALUE_ENTRY_POINT, L"First");
    CheckApplication(FullName, L"Second.App", APPX_VALUE_EXECUTABLE, L"b\\b.exe");
    CheckApplication(FullName, L"second.app", APPX_VALUE_ENTRY_POINT, L"Second");
    CHECK(AppxIndexReadApplication(FullName, L"Third", APPX_VALUE_EXECUTABLE, &Text) == ERROR_FILE_NOT_FOUND && !Text);
    CHECK(AppxIndexReadApplication(FullName, L"", APPX_VALUE_EXECUTABLE, &Text) == ERROR_FILE_NOT_FOUND && !Text);
    CHECK(AppxIndexReadApplication(FullName, L"..\\App", APPX_VALUE_EXECUTABLE, &Text) == ERROR_FILE_NOT_FOUND && !Text);
}

/* Which of the two versions the user sees: 0 none, 1 the old one, 2 the new one, -1 anything else */
static int Visible(PCWSTR Sid)
{
    static const PCWSTR Values[] = { APPX_VALUE_PATH, APPX_VALUE_PUBLISHER, APPX_VALUE_DISPLAY_NAME,
                                     APPX_VALUE_PUBLISHER_DISPLAY_NAME, APPX_VALUE_DESCRIPTION, APPX_VALUE_LOGO };
    static const BYTE Hash[APPX_HASH_SIZE];
    PAPPX_NAME_LIST Names;
    ULONGLONG Time;
    PWSTR Text;
    int Result = 0;
    unsigned i, j;

    if (AppxIndexListUser(Sid, &Names) != ERROR_SUCCESS)
        return -1;
    for (i = 0; i < Names->Count; i++)
    {
        for (j = 0; j < ARRAYSIZE(Values); j++)
        {
            CHECK(AppxIndexReadString(Names->Names[i], Values[j], &Text) == ERROR_SUCCESS);
            CHECK(Text && (j || !wcscmp(Text, Names->Names[i])));
            AppxIndexFree(Text);
        }
        CHECK(AppxIndexReadInstallTime(Sid, Names->Names[i], &Time) == ERROR_SUCCESS && Time == 42);
        CHECK(AppxIndexSameManifest(Names->Names[i], Hash));
        CHECK(AppxIndexHasUser(Sid, Names->Names[i]));
        CheckApplications(Names->Names[i]);
        if (!wcscmp(Names->Names[i], OTHER))
            continue;
        Result = Result ? -1 : !wcscmp(Names->Names[i], OLD) ? 1 : !wcscmp(Names->Names[i], NEW) ? 2 : -1;
    }
    AppxIndexFree(Names);
    return Result;
}

static unsigned Entries(PCWSTR Path)
{
    PAPPX_NAME_LIST Names;
    unsigned Count;

    if (AppxIndexListKeys(Path, &Names) != ERROR_SUCCESS)
        return ~0u;
    Count = Names->Count;
    AppxIndexFree(Names);
    return Count;
}

static void Reset(BOOL Installed, BOOL SecondUser)
{
    StopKind = StopNever;
    memset(Keys, 0, sizeof(Keys));
    CHECK(AppxIndexCreate() == ERROR_SUCCESS);
    CHECK(Deploy(USER_A, OTHER, NULL) == ERROR_SUCCESS);
    if (Installed)
        CHECK(Deploy(USER_A, OLD, NULL) == ERROR_SUCCESS);
    if (SecondUser)
        CHECK((Installed ? AppxIndexRegister(USER_B, OLD, 42) : Deploy(USER_B, OLD, NULL)) == ERROR_SUCCESS);
    CHECK(Visible(USER_A) == Installed);
    OpenKeys = 0;
}

/* A package marked ready has all its values, whether or not a user has it yet */
static void CheckReady(PCWSTR FullName)
{
    static const PCWSTR Values[] = { APPX_VALUE_PATH, APPX_VALUE_PUBLISHER, APPX_VALUE_DISPLAY_NAME,
                                     APPX_VALUE_PUBLISHER_DISPLAY_NAME, APPX_VALUE_DESCRIPTION, APPX_VALUE_LOGO };
    static const BYTE Hash[APPX_HASH_SIZE];
    PWSTR Text;
    unsigned i;

    if (AppxIndexReadState(APPX_INDEX_PACKAGES, NULL, FullName) != APPX_STATE_READY)
        return;
    for (i = 0; i < ARRAYSIZE(Values); i++)
    {
        CHECK(AppxIndexReadString(FullName, Values[i], &Text) == ERROR_SUCCESS);
        AppxIndexFree(Text);
    }
    CHECK(AppxIndexSameManifest(FullName, Hash));
    CheckApplications(FullName);
    CHECK((FindFiles(FullName) != NULL) == Signed);
}

/* Recovery changes nothing a reader sees and leaves no entry a reader does not see */
static void CheckRecovered(int Seen, BOOL SecondUser)
{
    CHECK(Visible(USER_A) == Seen);
    CHECK(Visible(USER_B) == (SecondUser ? 1 : 0));
    CHECK(AppxIndexHasUser(USER_A, OTHER));
    CHECK(Entries(APPX_INDEX_USERS L"\\" USER_A) == 1 + (Seen != 0));
    CHECK(Entries(APPX_INDEX_PACKAGES) == 1 + (Seen != 0) + (SecondUser && Seen != 1));
    CHECK(Entries(L"Files") == (Signed ? Entries(APPX_INDEX_PACKAGES) : 0));
}

static void Recover(int Seen, BOOL SecondUser)
{
    /* These change between the stop and the return from it */
    static BOOL Finished;

    memcpy(Saved, Keys, sizeof(Keys));
    for (RecoveryWrite = 1, Finished = FALSE; !Finished; RecoveryWrite++)
    {
        memcpy(Keys, Saved, sizeof(Keys));
        Writes = 0;
        StopWrite = RecoveryWrite;
        StopKind = StopProcess;
        if (!setjmp(Stopped))
        {
            CHECK(AppxIndexRecover() == ERROR_SUCCESS);
            Finished = TRUE;
        }
        StopKind = StopNever;
        CHECK(Visible(USER_A) == Seen);
        CHECK(AppxIndexRecover() == ERROR_SUCCESS);
        CheckRecovered(Seen, SecondUser);
    }
    RecoveryWrite = 0;
}

typedef LONG OPERATION(VOID);
static LONG InstallOld(VOID) { return Deploy(USER_A, OLD, NULL); }
static LONG Install(VOID) { return Deploy(USER_A, NEW, NULL); }
static LONG Update(VOID) { return Deploy(USER_A, NEW, OLD); }
static LONG Remove(VOID) { return AppxIndexUnregister(USER_A, OLD); }

static void TestOperation(const char *Name, OPERATION *Operation, int Before, int After, BOOL SecondUser)
{
    static unsigned Write;
    static STOP_KIND Kind;
    static BOOL Finished;
    static int Last;
    LONG Error;
    int Seen;

    Case = Name;
    for (Kind = StopProcess; Kind <= StopErrorsFromNow; Kind++)
    {
        for (Write = 1, Finished = FALSE, Last = Before; !Finished; Write++)
        {
            Reset(Before == 1, SecondUser);
            Writes = 0;
            StopWrite = Write;
            StopKind = Kind;
            Error = ERROR_SUCCESS;
            if (!setjmp(Stopped))
            {
                Error = Operation();
                CHECK(OpenKeys == 0);
                if (Writes < Write)
                {
                    Finished = TRUE;
                    CHECK(Error == ERROR_SUCCESS && Visible(USER_A) == After);
                }
            }
            StopKind = StopNever;
            CheckReady(OLD);
            CheckReady(NEW);
            Seen = Visible(USER_A);
            CHECK(Seen == Before || Seen == After);
            CHECK(Visible(USER_B) == (SecondUser ? 1 : 0));
            if (Kind == StopProcess)
            {
                /* Once the change shows, stopping later does not take it back */
                CHECK(Last == Before || Seen == After);
                Last = Seen;
            }
            else if (Error == ERROR_SUCCESS)
            {
                CHECK(Seen == After);
            }
            Recover(Seen, SecondUser);
            StopWrite = Write;
            if (Seen == Before)
                CHECK(Operation() == ERROR_SUCCESS);
            CHECK(Visible(USER_A) == After);
        }
        CHECK(Write > 3);
    }
    StopWrite = 0;
}

/* A folder that cannot be removed serves the same package again, but only when its installation had ended */
static void TestHeldFolder(void)
{
    static unsigned Write;
    static BOOL Finished;
    static unsigned Partial;
    BOOL Left;

    Case = "folder held open";
    Reset(TRUE, FALSE);
    Held = TRUE;
    CHECK(Remove() == ERROR_SHARING_VIOLATION && Visible(USER_A) == 0);
    CHECK(AppxIndexRecover() == ERROR_SUCCESS && Visible(USER_A) == 0 && FindFiles(OLD));
    CHECK(Deploy(USER_B, OLD, NULL) == ERROR_SUCCESS && Visible(USER_B) == 1);
    CheckReady(OLD);
    CHECK(AppxIndexUnregister(USER_B, OLD) == ERROR_SHARING_VIOLATION);
    BlockMapHash[0] ^= 1;
    CHECK(Deploy(USER_A, OLD, NULL) == ERROR_SHARING_VIOLATION && Visible(USER_A) == 0);
    Held = FALSE;
    CHECK(Deploy(USER_A, OLD, NULL) == ERROR_SUCCESS && Visible(USER_A) == 1);
    BlockMapHash[0] ^= 1;

    for (Write = 1, Finished = FALSE; !Finished; Write++)
    {
        Reset(FALSE, FALSE);
        Writes = 0;
        StopWrite = Write;
        StopKind = StopProcess;
        if (!setjmp(Stopped))
        {
            InstallOld();
            Finished = Writes < Write;
        }
        StopKind = StopNever;
        Left = AppxIndexReadState(APPX_INDEX_PACKAGES, NULL, OLD) == APPX_STATE_PENDING && FindFiles(OLD);
        Held = TRUE;
        if (Left)
        {
            Partial++;
            CHECK(InstallOld() == ERROR_SHARING_VIOLATION && Visible(USER_A) == 0);
        }
        Held = FALSE;
    }
    CHECK(Partial);
    StopWrite = 0;
}

int main(void)
{
    CHECK(AppxNameVersion(OLD) == 0x0001000000000000ULL && AppxNameVersion(NEW) == 0x0001000A00000000ULL);
    CHECK(AppxNameSameSlot(OLD, NEW) && !AppxNameSameSlot(OLD, OTHER));
    for (Signed = FALSE; Signed <= TRUE; Signed++)
    {
        TestOperation(Signed ? "install, signed" : "install", Install, 0, 2, FALSE);
        TestOperation(Signed ? "update, signed" : "update", Update, 1, 2, FALSE);
        TestOperation(Signed ? "remove, signed" : "remove", Remove, 1, 0, FALSE);
        TestOperation(Signed ? "update, second user, signed" : "update, second user", Update, 1, 2, TRUE);
        TestOperation(Signed ? "remove, second user, signed" : "remove, second user", Remove, 1, 0, TRUE);
    }
    /* Only the files of a signed package are shared by users */
    Signed = TRUE;
    TestOperation("install what the second user has", InstallOld, 0, 1, TRUE);
    TestHeldFolder();
    printf("%u checks, %u failures\n", Checks, Failures);
    return Failures != 0;
}
