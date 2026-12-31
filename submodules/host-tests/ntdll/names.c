/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Names of modules of any length: loading, finding and searching
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "library.h"

#define MAX_TEXT 0x10000

static WCHAR Path[MAX_TEXT], Name[MAX_TEXT], Search[MAX_TEXT];

static const ULONG Lengths[] = { 20, 100, 126, 127, 128, 129, 200, 250, 256, 257, 258, 259, 260, 261, 300, 1000, 8000, 32000 };

/* A path of this many characters: Root, directories of at most 100 characters, and the file */
static PWSTR MakePath(PWSTR Text, PCWSTR Root, ULONG Length, PCWSTR File)
{
    ULONG Used = Characters(Root), Tail = Characters(File), i;

    memcpy(Text, Root, Used * sizeof(WCHAR));
    for (i = 1; Used + 1 + Tail < Length; Used++, i++)
        Text[Used] = i % 100 == 0 && Used + 2 + Tail < Length ? L'\\' : L'd';
    if (Text[Used - 1] != L'\\')
        Text[Used++] = L'\\';
    memcpy(Text + Used, File, (Tail + 1) * sizeof(WCHAR));
    return Text;
}

static void CheckLoaded(PVOID Base, PCWSTR FullName, PCWSTR BaseName, ULONG LoadCount, ULONG Length)
{
    PLDR_DATA_TABLE_ENTRY Entry = EntryOf(Base);

    HOST_CHECK_MSG(Entry != NULL, "length %u: not loaded", Length);
    if (!Entry)
        return;
    HOST_CHECK_MSG(IsText(&Entry->FullDllName, FullName), "length %u: full name", Length);
    HOST_CHECK_MSG(IsText(&Entry->BaseDllName, BaseName), "length %u: base name", Length);
    HOST_CHECK_MSG(Entry->FullDllName.Buffer[Entry->FullDllName.Length / sizeof(WCHAR)] == 0, "length %u: end", Length);
    HOST_CHECK_MSG(Entry->BaseDllName.Buffer[Entry->BaseDllName.Length / sizeof(WCHAR)] == 0, "length %u: end", Length);
    HOST_CHECK_MSG(Entry->DdagNode->LoadCount == LoadCount, "length %u: %u references", Length, Entry->DdagNode->LoadCount);
}

static NTSTATUS Find(PCWSTR SearchPath, PCWSTR Text, PVOID *Base)
{
    PLDR_DATA_TABLE_ENTRY Entry;
    UNICODE_STRING DllName;
    BOOLEAN Found;

    *Base = NULL;
    RtlInitUnicodeString(&DllName, Text);
    RtlEnterCriticalSection(&LdrpLoaderLock);
    Found = LdrpCheckForLoadedDll((PWSTR)SearchPath, &DllName, FALSE, FALSE, &Entry);
    RtlLeaveCriticalSection(&LdrpLoaderLock);
    if (Found)
        *Base = Entry->DllBase;
    return Found ? STATUS_SUCCESS : STATUS_DLL_NOT_FOUND;
}

static void Unload(PVOID Base, ULONG Times)
{
    for (; Times; Times--)
        LdrUnloadDll(Base);
    CheckNothingLeft(0);
}

/* The same file by its path, by a search path entry, and by its name alone when it is loaded */
static void TestLengths(void)
{
    PVOID Base, Again;
    NTSTATUS Status;
    ULONG i;

    for (i = 0; i < RTL_NUMBER_OF(Lengths); i++)
    {
        Reset();
        MakePath(Path, L"C:\\", Lengths[i], L"long.dll");
        HOST_CHECK(Characters(Path) == Lengths[i]);
        AddFile(Path);

        Status = Load(NULL, Path, &Base);
        HOST_CHECK_MSG(Status == STATUS_SUCCESS, "length %u: %08x", Lengths[i], Status);
        if (Status != STATUS_SUCCESS)
        {
            CheckNothingLeft(0);
            continue;
        }
        CheckLoaded(Base, Path, L"long.dll", 1, Lengths[i]);
        HOST_CHECK(SameText(World.MappingName, Path, min(Lengths[i], RTL_NUMBER_OF(World.MappingName) - 1)));

        Status = Load(NULL, Path, &Again);
        HOST_CHECK_MSG(Status == STATUS_SUCCESS && Again == Base, "length %u, again: %08x", Lengths[i], Status);
        Status = Load(NULL, L"LONG", &Again);
        HOST_CHECK_MSG(Status == STATUS_SUCCESS && Again == Base, "length %u, by name: %08x", Lengths[i], Status);
        CheckLoaded(Base, Path, L"long.dll", 3, Lengths[i]);
        Status = Find(NULL, Path, &Again);
        HOST_CHECK_MSG(Status == STATUS_SUCCESS && Again == Base, "length %u, lookup", Lengths[i]);
        Unload(Base, 3);

        /* The last directory of the search path has it */
        MakePath(Name, L"C:\\", Lengths[i], L"long.dll");
        Name[Lengths[i] - 9] = 0;
        memcpy(Search, L"C:\\None;;", 9 * sizeof(WCHAR));
        memcpy(Search + 9, Name, (Lengths[i] - 8) * sizeof(WCHAR));
        Status = Load(Search, L"long", &Base);
        HOST_CHECK_MSG(Status == STATUS_SUCCESS, "length %u, searched: %08x", Lengths[i], Status);
        if (Status == STATUS_SUCCESS)
        {
            CheckLoaded(Base, Path, L"long.dll", 1, Lengths[i]);
            HOST_CHECK_MSG(LdrpGetModuleLoadPath(Base) && SameText(LdrpGetModuleLoadPath(Base), Search, Characters(Search) + 1),
                           "length %u: load path", Lengths[i]);
            Unload(Base, 1);
        }
    }
}

/* Names that are there in no directory */
static void TestMissing(void)
{
    static const PCWSTR Ends[] = { L"", L".dll", L"." };
    ULONG i, j, Queries;
    NTSTATUS Status;
    PVOID Base;

    for (i = 0; i < RTL_NUMBER_OF(Lengths); i++)
    {
        for (j = 0; j < RTL_NUMBER_OF(Ends); j++)
        {
            Reset();
            for (Name[0] = 0; Characters(Name) < Lengths[i] - Characters(Ends[j]); )
            {
                ULONG Used = Characters(Name);

                Name[Used] = L'n';
                Name[Used + 1] = 0;
                if (Lengths[i] - Used > 64)
                {
                    ULONG k;

                    for (k = 0; k < 48; k++) Name[Used + k] = L'n';
                    Name[Used + 48] = 0;
                }
            }
            memcpy(Name + Characters(Name), Ends[j], (Characters(Ends[j]) + 1) * sizeof(WCHAR));
            Base = BAD;
            Status = Load(NULL, Name, &Base);
            HOST_CHECK_MSG(Status == STATUS_DLL_NOT_FOUND && Base == BAD, "length %u%ls: %08x", Lengths[i], j ? L" with an end" : L"", Status);
            HOST_CHECK(World.HardErrors == 0);
            Queries = World.Queries;
            HOST_CHECK_MSG(Queries == 2, "length %u: looked in %u directories", Lengths[i], Queries);
            CheckNothingLeft(0);

            MakePath(Path, L"C:\\", Lengths[i], L"n.dll");
            Status = Load(NULL, Path, &Base);
            HOST_CHECK_MSG(Status == STATUS_DLL_NOT_FOUND && Base == BAD, "path of %u: %08x", Lengths[i], Status);
            CheckNothingLeft(0);
        }
    }
}

/* The longest name a string can hold */
static void TestLimit(void)
{
    static const struct { ULONG Length; PCWSTR End; NTSTATUS Status; } Cases[] =
    {
        { 32700, L"", STATUS_DLL_NOT_FOUND },
        { 32700, L".dll", STATUS_DLL_NOT_FOUND },
        { 32763, L"", STATUS_NAME_TOO_LONG },
        { 32766, L"", STATUS_NAME_TOO_LONG },
        { 32766, L".dll", STATUS_NAME_TOO_LONG },
    };
    NTSTATUS Status;
    PVOID Base;
    ULONG i, j;

    for (i = 0; i < RTL_NUMBER_OF(Cases); i++)
    {
        Reset();
        for (j = 0; j < Cases[i].Length; j++) Name[j] = L'n';
        memcpy(Name + j - Characters(Cases[i].End), Cases[i].End, (Characters(Cases[i].End) + 1) * sizeof(WCHAR));
        Status = Load(NULL, Name, &Base);
        HOST_CHECK_MSG(Status == Cases[i].Status, "%u: %08x", i, Status);
        CheckNothingLeft(0);
    }
}

/* What a path names counts, not the way it is written */
static void TestSpelling(void)
{
    static const struct { PCWSTR Name; BOOLEAN Loads; } Cases[] =
    {
        { L"C:\\App\\sub\\one.dll", TRUE },
        { L"c:\\app\\SUB\\ONE.DLL", TRUE },
        { L"C:/App/sub/one.dll", TRUE },
        { L"C:\\App\\.\\none\\..\\sub\\one.dll", TRUE },
        { L"C:\\App\\sub\\one", TRUE },
        { L"\\App\\sub\\one", TRUE },
        { L"sub\\one", TRUE },
        { L"sub/one.dll", TRUE },
        { L"one", TRUE },
        { L"One.Dll", TRUE },
        { L"one.", FALSE },
        { L"C:\\App\\sub\\one.", FALSE },
        { L"C:\\App\\one.dll", FALSE },
        { L"two.dll", FALSE },
    };
    PVOID Base, Again;
    NTSTATUS Status;
    ULONG i, j;

    for (i = 0; i < RTL_NUMBER_OF(Cases); i++)
    {
        Reset();
        AddFile(L"C:\\App\\sub\\one.dll");
        HOST_CHECK(Load(NULL, L"C:\\App\\sub\\one.dll", &Base) == STATUS_SUCCESS);
        Again = BAD;
        Status = Load(NULL, Cases[i].Name, &Again);
        HOST_CHECK_MSG(Status == (Cases[i].Loads ? STATUS_SUCCESS : STATUS_DLL_NOT_FOUND) && Again == (Cases[i].Loads ? Base : BAD),
                       "case %u: %08x", i, Status);
        Unload(Base, 1 + (Again == Base));
    }

    /* Many superfluous parts */
    for (i = 0; i < RTL_NUMBER_OF(Lengths); i++)
    {
        Reset();
        AddFile(L"C:\\App\\one.dll");
        memcpy(Name, L"C:\\App\\", 7 * sizeof(WCHAR));
        for (j = 7; j + 8 < Lengths[i]; j += 2)
        {
            Name[j] = L'.';
            Name[j + 1] = L'\\';
        }
        memcpy(Name + j, L"one.dll", sizeof(L"one.dll"));
        Status = Load(NULL, Name, &Base);
        HOST_CHECK_MSG(Status == STATUS_SUCCESS, "%u characters: %08x", Lengths[i], Status);
        if (Status == STATUS_SUCCESS)
        {
            CheckLoaded(Base, L"C:\\App\\one.dll", L"one.dll", 1, Lengths[i]);
            Status = Find(NULL, Name, &Again);
            HOST_CHECK_MSG(Status == STATUS_SUCCESS && Again == Base, "%u characters: lookup", Lengths[i]);
            Unload(Base, 1);
        }
    }
}

/* A period in a directory is no extension, periods at the end go, and a file without one is found by name and period */
static void TestExtension(void)
{
    static const struct { PCWSTR File, Name; NTSTATUS Status; } Cases[] =
    {
        { L"C:\\App\\one.dll", L"one", STATUS_SUCCESS },
        { L"C:\\App\\one.DLL", L"one.dll", STATUS_SUCCESS },
        { L"C:\\App\\one", L"one.", STATUS_SUCCESS },
        { L"C:\\App\\one", L"one...", STATUS_SUCCESS },
        { L"C:\\App\\one", L"one", STATUS_DLL_NOT_FOUND },
        { L"C:\\App\\one.dll", L"one.", STATUS_DLL_NOT_FOUND },
        { L"C:\\App\\one.two", L"one.two", STATUS_SUCCESS },
        { L"C:\\App\\one.two.dll", L"one.two", STATUS_DLL_NOT_FOUND },
        { L"C:\\a.b\\one.dll", L"C:\\a.b\\one", STATUS_SUCCESS },
        { L"C:\\a.b\\one.dll", L"C:/a.b/one", STATUS_SUCCESS },
        { L"C:\\App\\one.dll", L"", STATUS_DLL_NOT_FOUND },
        { L"C:\\App\\one.dll", L".", STATUS_OBJECT_TYPE_MISMATCH },
        { L"C:\\App\\one.dll", L"..", STATUS_OBJECT_TYPE_MISMATCH },
    };
    NTSTATUS Status;
    PVOID Base;
    ULONG i;

    for (i = 0; i < RTL_NUMBER_OF(Cases); i++)
    {
        Reset();
        AddFile(Cases[i].File);
        Status = Load(NULL, Cases[i].Name, &Base);
        HOST_CHECK_MSG(Status == Cases[i].Status, "case %u: %08x", i, Status);
        if (Status == STATUS_SUCCESS)
        {
            CheckLoaded(Base, Cases[i].File, Characters(Cases[i].File) > 7 ? wcsrchr(Cases[i].File, L'\\') + 1 : L"", 1, i);
            Unload(Base, 1);
        }
        CheckNothingLeft(0);
    }
}

/* The native names of shares and of devices */
static void TestNativeName(void)
{
    static const struct { PCWSTR File, Name, Full; } Cases[] =
    {
        { L"UNC\\server\\share\\one.dll", L"\\\\server\\share\\one.dll", L"\\\\server\\share\\one.dll" },
        { L"C:\\App\\one.dll", L"\\\\?\\C:\\App\\one.dll", L"\\\\?\\C:\\App\\one.dll" },
        { L"UNC\\server\\share\\one.dll", L"\\\\?\\UNC\\server\\share\\one.dll", L"\\\\?\\UNC\\server\\share\\one.dll" },
        { L"C:\\App\\one.dll", L"\\\\.\\C:\\App\\one.dll", L"\\\\.\\C:\\App\\one.dll" },
    };
    NTSTATUS Status;
    PVOID Base;
    ULONG i;

    for (i = 0; i < RTL_NUMBER_OF(Cases); i++)
    {
        Reset();
        AddFile(Cases[i].File);
        Status = Load(NULL, Cases[i].Name, &Base);
        HOST_CHECK_MSG(Status == STATUS_SUCCESS, "case %u: %08x", i, Status);
        if (Status == STATUS_SUCCESS)
        {
            CheckLoaded(Base, Cases[i].Full, L"one.dll", 1, i);
            Unload(Base, 1);
        }
    }
}

/* Blanks at the end of a path do not count, also when the path fits exactly and other text is behind it */
static void TestBlanks(void)
{
    LDRP_NAME_BUFFER Buffer;
    ULONG Length, i;
    PVOID Base;

    Reset();
    for (Length = 20; Length < 600; Length++)
    {
        MakePath(Path, L"C:\\", Length, L"blank.dll");
        memcpy(Name, Path, Length * sizeof(WCHAR));
        memcpy(Name + Length, L" ", 2 * sizeof(WCHAR));
        LdrpInitializeNameBuffer(&Buffer);
        for (i = 0; i < _countof(Buffer.Inline); i++)
            Buffer.Inline[i] = L'x';
        HOST_CHECK(LdrpGetFullDllPath(Name, &Buffer) == STATUS_SUCCESS);
        HOST_CHECK_MSG(IsText(&Buffer.Name, Path) && Buffer.Name.Buffer[Length] == 0, "length %u: wrong path", Length);
        LdrpFreeNameBuffer(&Buffer);
    }

    AddFile(MakePath(Path, L"C:\\", 126, L"blank.dll"));
    memcpy(Name, Path, 126 * sizeof(WCHAR));
    memcpy(Name + 126, L" ", 2 * sizeof(WCHAR));
    HOST_CHECK(Load(NULL, Name, &Base) == STATUS_SUCCESS);
    CheckLoaded(Base, Path, L"blank.dll", 1, 126);
    Unload(Base, 1);
}

/* One file under two names is one module */
static void TestTwoNames(void)
{
    PFAKE_FILE First, Second;
    PVOID Base, Again;

    Reset();
    MakePath(Path, L"C:\\", 400, L"first.dll");
    MakePath(Name, L"D:\\", 500, L"second.dll");
    First = AddFile(Path);
    Second = AddFile(Name);
    Second->Image = First->Image;
    HOST_CHECK(Load(NULL, Path, &Base) == STATUS_SUCCESS);
    HOST_CHECK(Load(NULL, Name, &Again) == STATUS_SUCCESS && Again == Base);
    HOST_CHECK(World.Mapped == 1 && World.Handles == 0);
    HOST_CHECK(Find(NULL, L"second.dll", &Again) != STATUS_SUCCESS);
    CheckLoaded(Base, Path, L"first.dll", 2, 400);
    Unload(Base, 2);
}

/* Which answers of a directory lead to the next one */
static void TestSearch(void)
{
    static const struct { NTSTATUS First, Result; BOOLEAN Second; } Cases[] =
    {
        { STATUS_OBJECT_NAME_NOT_FOUND, STATUS_SUCCESS, TRUE },
        { STATUS_OBJECT_PATH_NOT_FOUND, STATUS_SUCCESS, TRUE },
        { STATUS_OBJECT_NAME_INVALID, STATUS_SUCCESS, TRUE },
        { STATUS_NO_MEDIA_IN_DEVICE, STATUS_SUCCESS, TRUE },
        { STATUS_DEVICE_NOT_READY, STATUS_SUCCESS, TRUE },
        { STATUS_ACCESS_DENIED, STATUS_SUCCESS, TRUE },
        { STATUS_SHARING_VIOLATION, STATUS_SUCCESS, TRUE },
        { STATUS_LOGON_FAILURE, STATUS_SUCCESS, TRUE },
        { STATUS_ACCESS_DENIED, STATUS_DLL_NOT_FOUND, FALSE },
        { STATUS_INSUFFICIENT_RESOURCES, STATUS_INSUFFICIENT_RESOURCES, TRUE },
    };
    PFAKE_FILE First, Second;
    NTSTATUS Status;
    PVOID Base;
    ULONG i;

    for (i = 0; i < RTL_NUMBER_OF(Cases); i++)
    {
        Reset();
        First = AddFile(L"C:\\First\\one.dll");
        First->QueryStatus = Cases[i].First;
        Second = AddFile(Cases[i].Second ? L"C:\\Second\\one.dll" : L"C:\\Other\\one.dll");
        Status = Load(L"C:\\First;C:\\Second\\", L"one", &Base);
        HOST_CHECK_MSG(Status == Cases[i].Result, "case %u: %08x", i, Status);
        if (Status == STATUS_SUCCESS)
        {
            CheckLoaded(Base, Second->Path, L"one.dll", 1, i);
            Unload(Base, 1);
        }
        CheckNothingLeft(0);
    }

    /* A directory with the name of the module ends the search */
    for (i = 0; i < 2; i++)
    {
        Reset();
        AddFile(L"C:\\First\\one.dll")->OpenStatus = STATUS_FILE_IS_A_DIRECTORY;
        AddFile(L"C:\\Second\\one.dll");
        Base = BAD;
        Status = Load(L"C:\\First;C:\\Second", i ? L"C:\\First\\one.dll" : L"one.dll", &Base);
        HOST_CHECK_MSG(Status == STATUS_FILE_IS_A_DIRECTORY && Base == BAD, "directory %u: %08x", i, Status);
        CheckNothingLeft(0);
    }
}

int main(void)
{
    RUN(TestLengths);
    RUN(TestMissing);
    RUN(TestLimit);
    RUN(TestSpelling);
    RUN(TestExtension);
    RUN(TestNativeName);
    RUN(TestBlanks);
    RUN(TestTwoNames);
    RUN(TestSearch);
    return HOST_CHECK_DONE();
}
