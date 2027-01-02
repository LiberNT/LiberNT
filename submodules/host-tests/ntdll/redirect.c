/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The file a module name stands for, asked through the public entry points
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "library.h"

#define FILE_SET L"api-ms-win-core-file-l1-2-1"
#define MANIFEST L"C:\\App\\app.manifest"
#define SHARED_MANIFEST L"C:\\Windows\\winsxs\\manifests\\amd64_one_1.0.manifest"
#define UNCHANGED LDR_GET_DLL_HANDLE_EX_UNCHANGED_REFCOUNT

static WCHAR Name[0x10000], Path[0x10000];

static NTSTATUS LoadDll(PCWSTR SearchPath, PCWSTR Text, PVOID *Base)
{
    UNICODE_STRING DllName;

    RtlInitUnicodeString(&DllName, Text);
    return LdrLoadDll((PWSTR)SearchPath, NULL, &DllName, Base);
}

static NTSTATUS GetHandle(ULONG Flags, PCWSTR SearchPath, PCWSTR Text, PVOID *Base)
{
    UNICODE_STRING DllName;

    RtlInitUnicodeString(&DllName, Text);
    *Base = BAD;
    return LdrGetDllHandleEx(Flags, (PWSTR)SearchPath, NULL, &DllName, Base);
}

static void Unload(PVOID Base, ULONG Times)
{
    for (; Times; Times--)
        HOST_CHECK(LdrUnloadDll(Base) == STATUS_SUCCESS);
    CheckNothingLeft(0);
}

/* Characters n, with the directories a path needs, so that Text has Length characters with End */
static PWSTR MakeName(PWSTR Text, PCWSTR Root, ULONG Length, PCWSTR End)
{
    ULONG First = Characters(Root), Last = Length - Characters(End), i;

    memcpy(Text, Root, First * sizeof(WCHAR));
    for (i = First; i < Last; i++)
        Text[i] = First && i % 100 == 0 && i + 2 < Last ? L'\\' : L'n';
    memcpy(Text + Last, End, (Characters(End) + 1) * sizeof(WCHAR));
    return Text;
}

/* A path of every length, written with the extension, without it and with periods at the end */
static void TestPaths(void)
{
    static const ULONG Lengths[] = { 20, 250, 254, 255, 256, 257, 258, 259, 260, 261, 264, 300, 1000, 32000 };
    static const struct { PCWSTR File, Asked; } Ends[] = { { L".dll", L".dll" }, { L".dll", L"" }, { L"", L"." }, { L"", L"..." } };
    PVOID Base, Again;
    NTSTATUS Status;
    ULONG i, j;

    for (i = 0; i < RTL_NUMBER_OF(Lengths); i++)
    {
        for (j = 0; j < RTL_NUMBER_OF(Ends); j++)
        {
            Reset();
            MakeName(Name, L"C:\\", Lengths[i], Ends[j].Asked);
            MakeName(Path, L"C:\\", Lengths[i] - Characters(Ends[j].Asked) + Characters(Ends[j].File), Ends[j].File);
            AddFile(Path);

            Status = GetHandle(UNCHANGED, NULL, Name, &Base);
            HOST_CHECK_MSG(Status == STATUS_DLL_NOT_FOUND && Base == BAD, "%u characters, end %u, not loaded: %08x", Lengths[i], j, Status);
            Base = BAD;
            Status = LoadDll(NULL, Name, &Base);
            HOST_CHECK_MSG(Status == STATUS_SUCCESS, "%u characters, end %u: %08x", Lengths[i], j, Status);
            if (Status == STATUS_SUCCESS)
            {
                HOST_CHECK(IsText(&EntryOf(Base)->FullDllName, Path) && !(EntryOf(Base)->Flags & LDRP_REDIRECTED));
                Status = GetHandle(UNCHANGED, NULL, Name, &Again);
                HOST_CHECK_MSG(Status == STATUS_SUCCESS && Again == Base, "%u characters, end %u, handle: %08x", Lengths[i], j, Status);
                Status = GetHandle(0, NULL, Name, &Again);
                HOST_CHECK(Status == STATUS_SUCCESS && Again == Base);
                Status = LoadDll(NULL, Name, &Again);
                HOST_CHECK(Status == STATUS_SUCCESS && Again == Base && EntryOf(Base)->DdagNode->LoadCount == 3);
                Unload(Base, 3);
            }
            CheckNothingLeft(0);
        }
    }
}

/* The name of a file that is in no directory, with and without the private DLLs of the program */
static void TestNames(void)
{
    static const ULONG Lengths[] = { 1, 100, 250, 253, 254, 255, 256, 257, 258, 259, 260, 261, 300, 1000, 32000 };
    static const PCWSTR Ends[] = { L"", L".dll", L"." };
    NTSTATUS Status;
    PVOID Base;
    ULONG i, j, Private;

    for (i = 0; i < RTL_NUMBER_OF(Lengths); i++)
    {
        for (j = 0; j < RTL_NUMBER_OF(Ends); j++)
        {
            for (Private = 0; Private < 2 && Lengths[i] > Characters(Ends[j]); Private++)
            {
                Reset();
                World.Parameters.Flags |= Private ? RTL_USER_PROCESS_PARAMETERS_PRIVATE_DLL_PATH : 0;
                MakeName(Name, L"", Lengths[i], Ends[j]);
                Base = BAD;
                Status = LoadDll(NULL, Name, &Base);
                HOST_CHECK_MSG(Status == STATUS_DLL_NOT_FOUND, "%u characters, end %u: %08x", Lengths[i], j, Status);
                Status = GetHandle(UNCHANGED, NULL, Name, &Base);
                HOST_CHECK_MSG(Status == STATUS_DLL_NOT_FOUND && Base == BAD, "%u characters, end %u, handle: %08x", Lengths[i], j, Status);
                HOST_CHECK(World.HardErrors == 0);
                CheckNothingLeft(0);
            }
        }
    }

    /* All that a string can hold, and nothing */
    for (j = 0; j < RTL_NUMBER_OF(Ends); j++)
    {
        for (i = 0; i < 2; i++)
        {
            UNICODE_STRING Text = { 0xFFFE, 0xFFFE, Name };

            Reset();
            MakeName(Name, i ? L"C:\\" : L"", 32767, Ends[j]);
            Base = BAD;
            Status = LdrLoadDll(NULL, NULL, &Text, &Base);
            HOST_CHECK_MSG(Status == STATUS_NAME_TOO_LONG, "longest %u, end %u: %08x", i, j, Status);
            Status = LdrGetDllHandleEx(UNCHANGED, NULL, NULL, &Text, &Base);
            /* Without the period the name fits, and no directory comes before it */
            HOST_CHECK_MSG(Status == (!i && j == 2 ? STATUS_DLL_NOT_FOUND : STATUS_NAME_TOO_LONG) && Base == BAD,
                           "longest %u, end %u, handle: %08x", i, j, Status);
            CheckNothingLeft(0);
        }
    }
    HOST_CHECK(LoadDll(NULL, L"", &Base) == STATUS_DLL_NOT_FOUND);
    HOST_CHECK(GetHandle(UNCHANGED, NULL, L"", &Base) == STATUS_DLL_NOT_FOUND);
    CheckNothingLeft(0);
}

/* Which one of the files is loaded */
static void TestOrder(void)
{
    enum { APP, SYSTEM, FIRST, LOCAL, SXS, OTHER, KERNEL, NONE };
    static const PCWSTR Files[] =
    {
        L"C:\\App\\one.dll", SYSTEM_DIRECTORY L"\\one.dll", L"C:\\First\\one.dll", L"C:\\App\\app.exe.Local\\one.dll",
        L"C:\\Windows\\winsxs\\amd64_one_1.0\\one.dll", L"D:\\Other\\one.dll", SYSTEM_DIRECTORY L"\\kernel32.dll"
    };
    static const struct
    {
        PCWSTR Name, SearchPath;
        BOOLEAN Known, Private;
        ULONG Context, File;
    } Cases[] =
    {
        /* The directories in their order */
        { L"one", NULL, FALSE, FALSE, 0, APP },
        { L"one.dll", NULL, FALSE, FALSE, 0, APP },
        { L"ONE", L"C:\\First;C:\\App", FALSE, FALSE, 0, FIRST },
        { L"one", L"C:\\None;;C:\\First\\", FALSE, FALSE, 0, FIRST },
        { L"one", L"C:\\None", FALSE, FALSE, 0, NONE },
        { L"one", L"C:\\Windows\\System32", FALSE, FALSE, 0, SYSTEM },
        { L"C:\\First\\one", NULL, FALSE, FALSE, 0, FIRST },
        /* A known DLL comes before them, but not for a path */
        { L"one", L"C:\\First", TRUE, FALSE, 0, SYSTEM },
        { L"C:\\First\\one", NULL, TRUE, FALSE, 0, FIRST },
        /* The activation context comes before the known DLLs */
        { L"one", NULL, TRUE, FALSE, 1, SXS },
        { L"one.dll", L"C:\\First", TRUE, FALSE, 1, SXS },
        { L"one", NULL, FALSE, FALSE, 2, OTHER },
        { L"C:\\First\\one.dll", NULL, FALSE, FALSE, 1, FIRST },
        { L"one", NULL, FALSE, FALSE, 3, APP },
        { SYSTEM_DIRECTORY L"\\one.dll", NULL, FALSE, FALSE, 3, SXS },
        { SYSTEM_DIRECTORY L"\\one", NULL, FALSE, FALSE, 3, SXS },
        /* The private DLLs come before all, for a path too */
        { L"one", L"C:\\First", TRUE, TRUE, 1, LOCAL },
        { L"C:\\First\\one", NULL, FALSE, TRUE, 0, LOCAL },
        { L"one", L"C:\\First", TRUE, FALSE, 0, SYSTEM },
        /* An API set means its host in the system directory */
        { FILE_SET, NULL, FALSE, FALSE, 0, KERNEL },
        { FILE_SET L".dll", NULL, FALSE, FALSE, 0, KERNEL },
        { L"API-MS-Win-Core-File-L1-2-1.DLL", L"C:\\None", FALSE, TRUE, 1, KERNEL },
        { FILE_SET L"9", NULL, FALSE, FALSE, 0, KERNEL },
        { L"api-ms-win-none-l1-1-0", NULL, FALSE, FALSE, 0, NONE },
        { FILE_SET L".", NULL, FALSE, FALSE, 0, NONE },
    };
    NTSTATUS Status;
    PVOID Base, Again;
    ULONG i, j;

    for (i = 0; i < RTL_NUMBER_OF(Cases); i++)
    {
        Reset();
        for (j = 0; j < RTL_NUMBER_OF(Files); j++) AddFile(Files[j]);
        World.Files[SYSTEM].KnownDll = Cases[i].Known;
        World.Parameters.Flags |= Cases[i].Private ? RTL_USER_PROCESS_PARAMETERS_PRIVATE_DLL_PATH : 0;
        if (Cases[i].Context == 2)
            SetContext(L"one.dll", FALSE, MANIFEST, NULL, L"D:\\Other\\", 0);
        else if (Cases[i].Context)
            SetContext(L"one.dll", Cases[i].Context == 3, SHARED_MANIFEST, L"amd64_one_1.0", NULL, 0);

        Status = LoadDll(Cases[i].SearchPath, Cases[i].Name, &Base);
        HOST_CHECK_MSG(Status == (Cases[i].File == NONE ? STATUS_DLL_NOT_FOUND : STATUS_SUCCESS), "case %u: %08x", i, Status);
        if (Status == STATUS_SUCCESS)
        {
            BOOLEAN Redirected = Cases[i].File == LOCAL || Cases[i].File == SXS || Cases[i].File == OTHER;

            HOST_CHECK_MSG(FindView(Base)->File == &World.Files[Cases[i].File], "case %u: file %u", i, (ULONG)(FindView(Base)->File - World.Files));
            HOST_CHECK_MSG(!(EntryOf(Base)->Flags & LDRP_REDIRECTED) == !Redirected, "case %u: flags", i);
            Status = GetHandle(UNCHANGED, Cases[i].SearchPath, Cases[i].Name, &Again);
            HOST_CHECK_MSG(Status == STATUS_SUCCESS && Again == Base, "case %u, handle: %08x", i, Status);
            Status = LoadDll(Cases[i].SearchPath, Cases[i].Name, &Again);
            HOST_CHECK_MSG(Status == STATUS_SUCCESS && Again == Base, "case %u, again: %08x", i, Status);
            Unload(Base, 2);
        }
        else
        {
            Status = GetHandle(UNCHANGED, Cases[i].SearchPath, Cases[i].Name, &Again);
            HOST_CHECK_MSG(Status == STATUS_DLL_NOT_FOUND && Again == BAD, "case %u, handle: %08x", i, Status);
        }
        CheckNothingLeft(0);
        HOST_CHECK_MSG(World.ContextReleases == 0, "case %u: contexts left", i);
    }
}

/* A module of the activation context and one of the same name are two */
static void TestTwoModules(void)
{
    PVOID Plain, Redirected, Base;

    Reset();
    AddFile(L"C:\\App\\one.dll");
    AddFile(L"C:\\Windows\\winsxs\\amd64_one_1.0\\one.dll");
    HOST_CHECK(LoadDll(NULL, L"one", &Plain) == STATUS_SUCCESS);
    SetContext(L"one.dll", FALSE, SHARED_MANIFEST, L"amd64_one_1.0", NULL, 0);
    HOST_CHECK(GetHandle(UNCHANGED, NULL, L"one", &Base) == STATUS_DLL_NOT_FOUND);
    HOST_CHECK(LoadDll(NULL, L"one", &Redirected) == STATUS_SUCCESS && Redirected != Plain);
    HOST_CHECK(GetHandle(UNCHANGED, NULL, L"one", &Base) == STATUS_SUCCESS && Base == Redirected);
    World.ContextName = NULL;
    HOST_CHECK(GetHandle(UNCHANGED, NULL, L"one", &Base) == STATUS_SUCCESS && Base == Plain);
    HOST_CHECK(LdrUnloadDll(Plain) == STATUS_SUCCESS);
    HOST_CHECK(GetHandle(UNCHANGED, NULL, L"one", &Base) == STATUS_DLL_NOT_FOUND);
    Unload(Redirected, 1);
}

static void TestParameters(void)
{
    UNICODE_STRING Text = RTL_CONSTANT_STRING(L"one");
    PVOID Base, Handle;
    ULONG Locks;

    Reset();
    AddFile(L"C:\\App\\one.dll");
    HOST_CHECK(LdrLoadDll(NULL, NULL, &Text, &Base) == STATUS_SUCCESS);
    HOST_CHECK(LdrpTopLevelDllBeingLoaded == NULL);
    HOST_CHECK(GetHandle(0x80, NULL, L"one", &Handle) == STATUS_INVALID_PARAMETER && Handle == BAD);
    HOST_CHECK(GetHandle(UNCHANGED | LDR_GET_DLL_HANDLE_EX_PIN, NULL, L"one", &Handle) == STATUS_INVALID_PARAMETER);
    HOST_CHECK(LdrGetDllHandleEx(0, NULL, NULL, &Text, NULL) == STATUS_INVALID_PARAMETER);
    HOST_CHECK(LdrGetDllHandle(NULL, NULL, &Text, &Handle) == STATUS_SUCCESS && Handle == Base);

    /* A module that is there needs no loader lock */
    Locks = World.LoaderLocks;
    HOST_CHECK(LdrLoadDll(NULL, NULL, &Text, &Handle) == STATUS_SUCCESS && Handle == Base && World.LoaderLocks == Locks);
    HOST_CHECK(GetHandle(0, NULL, L"one", &Handle) == STATUS_SUCCESS && World.LoaderLocks == Locks);
    HOST_CHECK(EntryOf(Base)->DdagNode->LoadCount == 3);
    HOST_CHECK(LdrGetDllHandleEx(LDR_GET_DLL_HANDLE_EX_PIN, NULL, NULL, &Text, NULL) == STATUS_SUCCESS);
    HOST_CHECK(EntryOf(Base)->DdagNode->LoadCount == MAXULONG);
}

/* The memory for the name ends */
static void TestMemory(void)
{
    PVOID Base;

    Reset();
    World.NoMemory = TRUE;
    MakeName(Name, L"", 1000, L"");
    HOST_CHECK(LoadDll(NULL, Name, &Base) == STATUS_NO_MEMORY);
    HOST_CHECK(GetHandle(UNCHANGED, NULL, Name, &Base) == STATUS_NO_MEMORY);
    HOST_CHECK(LoadDll(NULL, FILE_SET, &Base) == STATUS_NO_MEMORY);
    CheckNothingLeft(0);
}

#ifndef HOST_OLD_FILES
/* The callee gets a name with its extension now. For a short one that changes nothing. */
static void TestSameResult(void)
{
    static const PCWSTR Names[] =
    {
        L"one", L"ONE", L"one.dll", L"one.", L"one..", L"one.two", L".one", L".", L"..", L"\\", L"C:", L"C:one", L"C:\\", L"C:\\one",
        L"C:\\App\\one", L"C:\\App\\one.dll", L"C:\\App\\one.", L"C:\\a.b\\one", L"C:/App/one", L"C:/a.b/one", L"sub\\one", L"sub/one",
        L"sub\\", L"sub/", SYSTEM_DIRECTORY L"\\one", SYSTEM_DIRECTORY L"\\one.dll", SYSTEM_DIRECTORY L"\\one.", SYSTEM_DIRECTORY L"\\",
        SYSTEM_DIRECTORY L"/one", L"\\\\?\\C:\\Windows\\System32\\one.dll", L"\\\\server\\share\\one", FILE_SET, FILE_SET L".dll",
        FILE_SET L".", FILE_SET L"9", L"api-", L"api-one", L"ext-one", L"api-ms-win-none-l1-1-0",
    };
    UNICODE_STRING DllName, Old, New, *OldName, *NewName;
    BOOLEAN OldRedirected, NewRedirected, OldFromApiSet, NewFromApiSet;
    NTSTATUS OldStatus, NewStatus;
    ULONG i, Way, Redirections = 0;

    for (Way = 0; Way < 8; Way++)
    {
        for (i = 0; i < RTL_NUMBER_OF(Names); i++)
        {
            Reset();
            AddFile(L"C:\\App\\app.exe.Local\\one.dll");
            World.Parameters.Flags |= Way & 1 ? RTL_USER_PROCESS_PARAMETERS_PRIVATE_DLL_PATH : 0;
            if (Way & 6)
                SetContext(L"one.dll", (Way & 6) == 4, SHARED_MANIFEST, L"amd64_one_1.0", (Way & 6) == 6 ? L"%R%\\sub\\" : NULL,
                           (Way & 6) == 6 ? ACTIVATION_CONTEXT_DATA_DLL_REDIRECTION_PATH_EXPAND : 0);

            RtlInitUnicodeString(&DllName, Names[i]);
            RtlInitEmptyUnicodeString(&Old, NULL, 0);
            OldName = &DllName;
            OldStatus = LdrpApplyFileNameRedirection(&DllName, &LdrApiDefaultExtension, NULL, &Old, &OldName, &OldRedirected, &OldFromApiSet);
            NewStatus = LdrpRedirectDllName(&DllName, &New, &NewName, &NewRedirected, &NewFromApiSet);
            HOST_CHECK_MSG(NewStatus == OldStatus, "way %u, name %u: %08x, not %08x", Way, i, NewStatus, OldStatus);
            HOST_CHECK_MSG(NewRedirected == OldRedirected && NewFromApiSet == OldFromApiSet, "way %u, name %u: redirected", Way, i);
            HOST_CHECK((NewName == &New) == NewRedirected && (NewName == &New || NewName == &DllName));
            HOST_CHECK_MSG(RtlEqualUnicodeString(OldName, NewName, FALSE), "way %u, name %u: another name", Way, i);
            Redirections += NewRedirected;
            RtlFreeUnicodeString(&Old);
            RtlFreeUnicodeString(&New);
            CheckNothingLeft(0);
        }
    }
    HOST_CHECK(Redirections > 60);
}
#endif

int main(void)
{
    RUN(TestPaths);
    RUN(TestNames);
    RUN(TestOrder);
    RUN(TestTwoModules);
    RUN(TestParameters);
    RUN(TestMemory);
#ifndef HOST_OLD_FILES
    RUN(TestSameResult);
#endif
    return HOST_CHECK_DONE();
}
