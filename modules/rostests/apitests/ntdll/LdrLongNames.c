/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test how the loader finds modules by long names and paths
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include <strsafe.h>

#define NAME_CHARS (UNICODE_STRING_MAX_CHARS + 1)
#define MODULE     L"ldrlong.dll"

static WCHAR Name[NAME_CHARS], Other[NAME_CHARS];
static WCHAR System[MAX_PATH], Temp[MAX_PATH];

static const struct
{
    PCSTR Text;
    PCWSTR Ending;
} Endings[] =
{
    { "no extension", L"" },
    { "extension", L".dll" },
    { "period", L"." },
};

static void InitName(PUNICODE_STRING String, PCWSTR Text)
{
    String->Buffer = (PWSTR)Text;
    String->Length = (USHORT)(wcslen(Text) * sizeof(WCHAR));
    String->MaximumLength = (USHORT)min(String->Length + sizeof(WCHAR), UNICODE_STRING_MAX_BYTES);
}

static NTSTATUS Load(PCWSTR Path, PCWSTR Text, PVOID *Base)
{
    UNICODE_STRING String;

    InitName(&String, Text);
    *Base = InvalidPointer;
    return LdrLoadDll((PWSTR)Path, NULL, &String, Base);
}

static NTSTATUS Find(PCWSTR Text, PVOID *Base)
{
    UNICODE_STRING String;

    InitName(&String, Text);
    *Base = InvalidPointer;
    return LdrGetDllHandle(NULL, NULL, &String, Base);
}

static void FillName(PWSTR Text, UINT Length, PCWSTR Ending)
{
    UINT i, Start = Length - (UINT)wcslen(Ending);

    for (i = 0; i < Start; i++)
        Text[i] = L'q';
    StringCchCopyW(Text + Start, NAME_CHARS - Start, Ending);
}

static void TestMissing(void)
{
    static const UINT Lengths[] = { 100, 250, 254, 257, 258, 259, 260, 300, 990, 4000, 32000 };
    UNICODE_STRING String, Dynamic, Extension = RTL_CONSTANT_STRING(L".dll"), *Used;
    NTSTATUS Status;
    PVOID Base;
    UINT i, k;

    for (i = 0; i < _countof(Lengths); i++)
    {
        for (k = 0; k < _countof(Endings); k++)
        {
            FillName(Name, Lengths[i], Endings[k].Ending);
            Status = Load(NULL, Name, &Base);
            ok(Status == STATUS_DLL_NOT_FOUND, "%u characters, %s: load gave 0x%lx\n", Lengths[i], Endings[k].Text, Status);
            Status = Find(Name, &Base);
            ok(Status == STATUS_DLL_NOT_FOUND, "%u characters, %s: lookup gave 0x%lx\n", Lengths[i], Endings[k].Text, Status);

            /* TODO: the function itself is not asked about a long name without an extension */
            if (Endings[k].Ending[0] == UNICODE_NULL && Lengths[i] > 255)
                continue;

            InitName(&String, Name);
            RtlInitEmptyUnicodeString(&Dynamic, NULL, 0);
            Used = NULL;
            Status = RtlDosApplyFileIsolationRedirection_Ustr(RTL_DOS_APPLY_FILE_REDIRECTION_USTR_FLAG_RESPECT_DOT_LOCAL, &String,
                                                              &Extension, NULL, &Dynamic, &Used, NULL, NULL, NULL);
            ok(Status == STATUS_SXS_KEY_NOT_FOUND, "%u characters, %s: redirection gave 0x%lx\n", Lengths[i], Endings[k].Text,
               Status);
            ok(Used == NULL && Dynamic.Buffer == NULL, "%u characters, %s: redirected\n", Lengths[i], Endings[k].Text);
        }
    }
}

/* The name with its extension has to fit into a string, and to be loaded the path of the file in each directory as well */
static void TestLimit(void)
{
    static const struct
    {
        UINT Length;
        PCWSTR Ending;
        NTSTATUS Lookup;
    } Cases[] =
    {
        { 32760, L"", STATUS_DLL_NOT_FOUND },
        { 32761, L"", STATUS_DLL_NOT_FOUND },
        { 32762, L"", STATUS_DLL_NOT_FOUND },
        { 32763, L"", STATUS_NAME_TOO_LONG },
        { 32766, L"", STATUS_NAME_TOO_LONG },
        { 32765, L".dll", STATUS_DLL_NOT_FOUND },
        { 32766, L".dll", STATUS_DLL_NOT_FOUND },
        { 32767, L".dll", STATUS_NAME_TOO_LONG },
    };
    NTSTATUS Status;
    PVOID Base;
    UINT i;

    for (i = 0; i < _countof(Cases); i++)
    {
        FillName(Name, Cases[i].Length, Cases[i].Ending);
        Status = Load(NULL, Name, &Base);
        ok(Status == STATUS_NAME_TOO_LONG, "%u characters%ls: load gave 0x%lx\n", Cases[i].Length, Cases[i].Ending, Status);
        Status = Find(Name, &Base);
        ok(Status == Cases[i].Lookup, "%u characters%ls: lookup gave 0x%lx\n", Cases[i].Length, Cases[i].Ending, Status);
    }
}

static void CheckModule(PCSTR Text, PVOID Base, PCWSTR FullName, PCWSTR BaseName)
{
    PLDR_DATA_TABLE_ENTRY Entry = NULL;
    NTSTATUS Status;

    Status = LdrFindEntryForAddress(Base, &Entry);
    ok(Status == STATUS_SUCCESS, "%s: no module at %p, 0x%lx\n", Text, Base, Status);
    if (!NT_SUCCESS(Status))
        return;
    ok(Entry->FullDllName.Length == wcslen(FullName) * sizeof(WCHAR) &&
       !_wcsnicmp(Entry->FullDllName.Buffer, FullName, Entry->FullDllName.Length / sizeof(WCHAR)),
       "%s: full name of %u characters %.80ls\n", Text, Entry->FullDllName.Length / 2, Entry->FullDllName.Buffer);
    ok(Entry->FullDllName.Buffer[Entry->FullDllName.Length / sizeof(WCHAR)] == UNICODE_NULL, "%s: full name not ended\n", Text);
    ok(Entry->BaseDllName.Length == wcslen(BaseName) * sizeof(WCHAR) &&
       !_wcsnicmp(Entry->BaseDllName.Buffer, BaseName, Entry->BaseDllName.Length / sizeof(WCHAR)),
       "%s: base name %.80ls\n", Text, Entry->BaseDllName.Buffer);
    ok(Entry->BaseDllName.Buffer == Entry->FullDllName.Buffer + (Entry->FullDllName.Length - Entry->BaseDllName.Length) / sizeof(WCHAR),
       "%s: base name at %p, full name at %p\n", Text, Entry->BaseDllName.Buffer, Entry->FullDllName.Buffer);
}

/* The text is long, the path it stands for is short */
static void TestCollapsed(void)
{
    static const struct
    {
        PCSTR Text;
        PCWSTR Part;
        PCWSTR File;
    } Cases[] =
    {
        { "periods", L".\\", MODULE },
        { "no extension", L".\\", L"ldrlong" },
        { "missing directories", L"none\\..\\", MODULE },
        { "slashes", L"./", MODULE },
    };
    static const UINT Lengths[] = { 200, 270, 300, 990, 4000, 32000 };
    WCHAR Short[MAX_PATH];
    char Text[60];
    PVOID Base, Again;
    NTSTATUS Status;
    UINT i, k;
    size_t Length;

    StringCchPrintfW(Short, _countof(Short), L"%s" MODULE, Temp);
    StringCchPrintfW(Other, _countof(Other), L"%s\\version.dll", System);
    ok(CopyFileW(Other, Short, FALSE), "CopyFileW failed with error %lu\n", GetLastError());

    for (k = 0; k < _countof(Cases); k++)
    {
        for (i = 0; i < _countof(Lengths); i++)
        {
            StringCchCopyW(Name, _countof(Name), Temp);
            for (Length = wcslen(Name); Length < Lengths[i]; Length += wcslen(Cases[k].Part))
                StringCchCopyW(Name + Length, _countof(Name) - Length, Cases[k].Part);
            StringCchCopyW(Name + Length, _countof(Name) - Length, Cases[k].File);
            sprintf(Text, "%s, %u characters", Cases[k].Text, (UINT)wcslen(Name));

            Status = Find(Name, &Base);
            ok(Status == STATUS_DLL_NOT_FOUND, "%s: lookup before gave 0x%lx\n", Text, Status);
            Status = Load(NULL, Name, &Base);
            ok(Status == STATUS_SUCCESS, "%s: load gave 0x%lx\n", Text, Status);
            if (!NT_SUCCESS(Status))
                continue;
            CheckModule(Text, Base, Short, MODULE);
            Status = Find(Name, &Again);
            ok(Status == STATUS_SUCCESS && Again == Base, "%s: lookup gave 0x%lx, %p\n", Text, Status, Again);
            Status = Load(NULL, Name, &Again);
            ok(Status == STATUS_SUCCESS && Again == Base, "%s: second load gave 0x%lx, %p\n", Text, Status, Again);
            if (NT_SUCCESS(Status))
                LdrUnloadDll(Again);
            Status = LdrUnloadDll(Base);
            ok(Status == STATUS_SUCCESS, "%s: unload gave 0x%lx\n", Text, Status);
            Status = Find(Name, &Base);
            ok(Status == STATUS_DLL_NOT_FOUND, "%s: lookup after gave 0x%lx\n", Text, Status);
        }
    }
    DeleteFileW(Short);
}

static void LoadDeep(PCSTR Case, UINT Chars, PCWSTR Path, PCWSTR Text, PCWSTR FullName)
{
    char Label[80];
    PVOID Base, Again;
    NTSTATUS Status;
    UINT i;

    sprintf(Label, "directory of %u, %s", Chars, Case);
    Status = Load(Path, Text, &Base);
    ok(Status == STATUS_SUCCESS, "%s: load gave 0x%lx\n", Label, Status);
    if (!NT_SUCCESS(Status))
        return;
    CheckModule(Label, Base, FullName, MODULE);
    Status = Find(MODULE, &Again);
    ok(Status == STATUS_SUCCESS && Again == Base, "%s: lookup by base name gave 0x%lx, %p\n", Label, Status, Again);
    Status = Find(FullName, &Again);
    ok(Status == STATUS_SUCCESS && Again == Base, "%s: lookup by path gave 0x%lx, %p\n", Label, Status, Again);
    for (i = 0; i <= wcslen(FullName); i++)
        Other[i] = RtlUpcaseUnicodeChar(FullName[i]);
    Status = Load(NULL, Other, &Again);
    ok(Status == STATUS_SUCCESS && Again == Base, "%s: load in capitals gave 0x%lx, %p\n", Label, Status, Again);
    if (NT_SUCCESS(Status))
        LdrUnloadDll(Again);
    Status = LdrUnloadDll(Base);
    ok(Status == STATUS_SUCCESS, "%s: unload gave 0x%lx\n", Label, Status);
}

/* The path itself is long */
static void TestDeep(UINT Levels)
{
    static const WCHAR Part[] = L"\\0123456789ABCDEF0123456789ABCDEF0123456789ABCDEF0123456789ABCDEF0123456789ABCDEF0123456789ABCDEF";
    static WCHAR Directory[NAME_CHARS], File[NAME_CHARS], Path[NAME_CHARS];
    PWSTR Plain = Directory + 4, PlainFile = File + 4;
    PVOID Base, Again;
    NTSTATUS Status;
    size_t Root;
    UINT i, Chars;
    BOOL Created;

    StringCchPrintfW(Directory, _countof(Directory), L"\\\\?\\%s", Temp);
    Root = wcslen(Directory) - 1;
    Directory[Root] = UNICODE_NULL;
    for (i = 0; i < Levels; i++)
    {
        StringCchCatW(Directory, _countof(Directory), Part);
        CreateDirectoryW(Directory, NULL);
    }
    Chars = (UINT)wcslen(Plain);
    StringCchPrintfW(File, _countof(File), L"%s\\" MODULE, Directory);
    StringCchPrintfW(Other, _countof(Other), L"%s\\version.dll", System);
    Created = CopyFileW(Other, File, FALSE);
    ok(Created, "directory of %u: CopyFileW failed with error %lu\n", Chars, GetLastError());

    LoadDeep("path", Chars, NULL, PlainFile, PlainFile);
    LoadDeep("literal path", Chars, NULL, File, File);
    LoadDeep("search path", Chars, Plain, MODULE, PlainFile);
    LoadDeep("search path without extension", Chars, Plain, L"ldrlong", PlainFile);
    StringCchPrintfW(Path, _countof(Path), L"C:\\none;%s;%s", Plain, System);
    LoadDeep("second in the search path", Chars, Path, MODULE, PlainFile);
    StringCchCopyW(Path, _countof(Path), Plain);
    *wcsrchr(Path, L'\\') = UNICODE_NULL;
    StringCchPrintfW(Name, _countof(Name), L"%s\\" MODULE, Part + 1);
    LoadDeep("relative path", Chars, Path, Name, PlainFile);

    /* One file under two names is one module */
    Status = Load(NULL, PlainFile, &Base);
    ok(Status == STATUS_SUCCESS, "directory of %u: load gave 0x%lx\n", Chars, Status);
    if (NT_SUCCESS(Status))
    {
        Status = Load(NULL, File, &Again);
        ok(Status == STATUS_SUCCESS && Again == Base, "directory of %u: literal load gave 0x%lx, %p\n", Chars, Status, Again);
        if (NT_SUCCESS(Status))
            LdrUnloadDll(Again);
        Status = Find(File, &Again);
        ok(Status == STATUS_SUCCESS && Again == Base, "directory of %u: literal lookup gave 0x%lx, %p\n", Chars, Status, Again);
        CheckModule("two names", Base, PlainFile, MODULE);
        LdrUnloadDll(Base);
    }

    StringCchPrintfW(Name, _countof(Name), L"%s\\none.dll", Plain);
    Status = Load(NULL, Name, &Base);
    ok(Status == STATUS_DLL_NOT_FOUND, "directory of %u: missing file gave 0x%lx\n", Chars, Status);
    Status = Find(Name, &Base);
    ok(Status == STATUS_DLL_NOT_FOUND, "directory of %u: lookup of a missing file gave 0x%lx\n", Chars, Status);
    Status = Load(Plain, L"none.dll", &Base);
    ok(Status == STATUS_DLL_NOT_FOUND, "directory of %u: missing name gave 0x%lx\n", Chars, Status);

    DeleteFileW(File);
    while (wcslen(Directory) > Root)
    {
        RemoveDirectoryW(Directory);
        *wcsrchr(Directory, L'\\') = UNICODE_NULL;
    }
}

/* What the answer is for names that lead nowhere */
static void TestNowhere(void)
{
    static const struct
    {
        PCWSTR Text;
        NTSTATUS Expected, Lookup;
    } Cases[] =
    {
        { L"C:\\none\\none.dll", STATUS_DLL_NOT_FOUND, STATUS_DLL_NOT_FOUND },
        { L"C:\\none.dll", STATUS_DLL_NOT_FOUND, STATUS_DLL_NOT_FOUND },
        { L"C:\\none\\", STATUS_DLL_NOT_FOUND, STATUS_DLL_NOT_FOUND },
        { L"none\\none.dll", STATUS_DLL_NOT_FOUND, STATUS_DLL_NOT_FOUND },
        { L"Q:\\none.dll", STATUS_DLL_NOT_FOUND, STATUS_DLL_NOT_FOUND },
        { L"C:\\a<b.dll", STATUS_DLL_NOT_FOUND, STATUS_DLL_NOT_FOUND },
        { L"a<b.dll", STATUS_DLL_NOT_FOUND, STATUS_DLL_NOT_FOUND },
        { L"C:\\a\\\\b.dll", STATUS_DLL_NOT_FOUND, STATUS_DLL_NOT_FOUND },
        { L"\\\\?\\C:\\none.dll", STATUS_DLL_NOT_FOUND, STATUS_DLL_NOT_FOUND },
        { L"\\\\?\\Q:\\none.dll", STATUS_DLL_NOT_FOUND, STATUS_DLL_NOT_FOUND },
        { L"\\none.dll", STATUS_DLL_NOT_FOUND, STATUS_DLL_NOT_FOUND },
        { L"C:none.dll", STATUS_DLL_NOT_FOUND, STATUS_DLL_NOT_FOUND },
        { L".", STATUS_OBJECT_TYPE_MISMATCH, STATUS_DLL_NOT_FOUND },
        { L"..", STATUS_OBJECT_TYPE_MISMATCH, STATUS_DLL_NOT_FOUND },
        { L" ", STATUS_DLL_NOT_FOUND, STATUS_DLL_NOT_FOUND },
    };
    NTSTATUS Status;
    PVOID Base;
    UINT i;

    for (i = 0; i < _countof(Cases); i++)
    {
        Status = Load(NULL, Cases[i].Text, &Base);
        ok(Status == Cases[i].Expected, "\"%ls\": load gave 0x%lx\n", Cases[i].Text, Status);
        Status = Find(Cases[i].Text, &Base);
        ok(Status == Cases[i].Lookup, "\"%ls\": lookup gave 0x%lx\n", Cases[i].Text, Status);
    }

    /* A directory under the name of a module */
    StringCchPrintfW(Name, _countof(Name), L"%s" MODULE, Temp);
    CreateDirectoryW(Name, NULL);
    Status = Load(NULL, Name, &Base);
    ok(Status == STATUS_FILE_IS_A_DIRECTORY, "directory: load gave 0x%lx\n", Status);
    Status = Load(Temp, MODULE, &Base);
    ok(Status == STATUS_FILE_IS_A_DIRECTORY, "directory in the search path: load gave 0x%lx\n", Status);
    RemoveDirectoryW(Name);
}

START_TEST(LdrLongNames)
{
    GetSystemDirectoryW(System, _countof(System));
    GetTempPathW(_countof(Temp), Temp);

    TestMissing();
    TestLimit();
    TestCollapsed();
    TestDeep(2);
    TestDeep(4);
    TestDeep(30);
    TestNowhere();
}
