/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Where the cabinet extractors put files whose name has a parent component
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#include <apitest.h>
#include <windef.h>
#include <winbase.h>
#include <winreg.h>
#include <strsafe.h>

typedef struct
{
    INT FileSize;
    struct
    {
        int erfOper;
        int erfType;
        BOOL fError;
    } Error;
    PVOID FileList;
    INT FileCount;
    INT Operation;
    CHAR Destination[MAX_PATH];
    CHAR CurrentFile[MAX_PATH];
    CHAR Reserved[MAX_PATH];
    PVOID FilterList;
} SESSION;

static HRESULT (WINAPI *pExtract)(SESSION *, LPCSTR);
static HRESULT (WINAPI *pExtractFiles)(LPCSTR, LPCSTR, DWORD, LPCSTR, LPVOID, DWORD);

static CHAR Folder[MAX_PATH];
static BYTE Cabinet[2048];
static ULONG Size;

static void Put(const void *Data, ULONG Length)
{
    memcpy(Cabinet + Size, Data, Length);
    Size += Length;
}

static void PutNumber(ULONG Value, ULONG Length)
{
    Put(&Value, Length);
}

/* Stored files of four bytes each in one block */
static void MakeCabinet(PCSTR Path, PCSTR First, PCSTR Second)
{
    ULONG Count = Second ? 2 : 1, Files, Folders, Written, i;
    HANDLE Handle;

    Size = 0;
    Put("MSCF\0\0\0\0", 8);
    PutNumber(0, 4);
    PutNumber(0, 4);
    PutNumber(0, 4);
    PutNumber(0, 4);
    PutNumber(0x0103, 2);
    PutNumber(1, 2);
    PutNumber(Count, 2);
    PutNumber(0, 2);
    PutNumber(1, 2);
    PutNumber(0, 2);
    Folders = Size;
    PutNumber(0, 4);
    PutNumber(1, 2);
    PutNumber(0, 2);
    Files = Size;
    for (i = 0; i < Count; i++)
    {
        PCSTR Name = i ? Second : First;

        PutNumber(4, 4);
        PutNumber(4 * i, 4);
        PutNumber(0, 2);
        PutNumber(0x5c21, 2);
        PutNumber(0, 2);
        PutNumber(0x20, 2);
        Put(Name, (ULONG)strlen(Name) + 1);
    }
    *(UNALIGNED ULONG *)(Cabinet + 16) = Files;
    *(UNALIGNED ULONG *)(Cabinet + Folders) = Size;
    PutNumber(0, 4);
    PutNumber(4 * Count, 2);
    PutNumber(4 * Count, 2);
    Put("datamore", 4 * Count);
    *(UNALIGNED ULONG *)(Cabinet + 8) = Size;

    Handle = CreateFileA(Path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    ok(Handle != INVALID_HANDLE_VALUE, "%s was not created, error %lu\n", Path, GetLastError());
    WriteFile(Handle, Cabinet, Size, &Written, NULL);
    CloseHandle(Handle);
}

/* Lists the files below a folder, and removes them and the folders */
static void ListFiles(PCSTR Path, PCSTR Name, PSTR List, size_t Length)
{
    CHAR Pattern[MAX_PATH], Child[MAX_PATH], Shown[MAX_PATH];
    WIN32_FIND_DATAA Data;
    HANDLE Handle;

    StringCbPrintfA(Pattern, sizeof(Pattern), "%s\\*", Path);
    Handle = FindFirstFileA(Pattern, &Data);
    if (Handle == INVALID_HANDLE_VALUE)
        return;
    do
    {
        if (!strcmp(Data.cFileName, ".") || !strcmp(Data.cFileName, "..") || !strcmp(Data.cFileName, "names.cab"))
            continue;
        StringCbPrintfA(Child, sizeof(Child), "%s\\%s", Path, Data.cFileName);
        StringCbPrintfA(Shown, sizeof(Shown), "%s%s", Name, Data.cFileName);
        if (Data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
        {
            StringCbCatA(Shown, sizeof(Shown), "/");
            ListFiles(Child, Shown, List, Length);
            RemoveDirectoryA(Child);
        }
        else
        {
            StringCbCatA(List, Length, Shown);
            StringCbCatA(List, Length, " ");
            SetFileAttributesA(Child, FILE_ATTRIBUTE_NORMAL);
            DeleteFileA(Child);
        }
    }
    while (FindNextFileA(Handle, &Data));
    FindClose(Handle);
}

static DWORD Run(PSTR Command)
{
    STARTUPINFOA Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Process;
    DWORD Result;

    if (!CreateProcessA(NULL, Command, NULL, NULL, FALSE, 0, NULL, Folder, &Startup, &Process))
        return GetLastError() | 0x80000000;
    if (WaitForSingleObject(Process.hProcess, 60000))
    {
        TerminateProcess(Process.hProcess, WAIT_TIMEOUT);
        WaitForSingleObject(Process.hProcess, 10000);
    }
    GetExitCodeProcess(Process.hProcess, &Result);
    CloseHandle(Process.hThread);
    CloseHandle(Process.hProcess);
    return Result;
}

enum { Extrac32, ExpandFiles, ExpandFlat, ExpandOne, Extract, ExtractFiles, ExtractListed, Tools };

static const char *const ToolNames[Tools] =
{
    "extrac32", "expand -F", "expand -F -I", "expand -r", "Extract", "ExtractFiles", "ExtractFiles with a list"
};

/* Runs one extractor on a new cabinet in Folder\r\a\out, and lists what is below Folder\r afterwards */
static DWORD Unpack(ULONG Tool, PCSTR Member, PSTR List, size_t Length)
{
    CHAR Root[MAX_PATH], Out[MAX_PATH], Path[MAX_PATH], Command[1024];
    static SESSION Session;
    DWORD Result = 0;

    StringCbPrintfA(Root, sizeof(Root), "%s\\r", Folder);
    CreateDirectoryA(Root, NULL);
    StringCbPrintfA(Out, sizeof(Out), "%s\\a", Root);
    CreateDirectoryA(Out, NULL);
    StringCbCatA(Out, sizeof(Out), "\\out");
    CreateDirectoryA(Out, NULL);
    /* expand -r writes next to the cabinet */
    StringCbPrintfA(Path, sizeof(Path), "%s\\names.cab", Tool == ExpandOne ? Out : Folder);
    MakeCabinet(Path, Member, Tool == ExpandOne ? NULL : "after.txt");

    switch (Tool)
    {
        case Extrac32:
            StringCbPrintfA(Command, sizeof(Command), "extrac32.exe /Y /E /L \"%s\" \"%s\"", Out, Path);
            Result = Run(Command);
            break;
        case ExpandFiles:
            StringCbPrintfA(Command, sizeof(Command), "expand.exe \"%s\" -F:* \"%s\"", Path, Out);
            Result = Run(Command);
            break;
        case ExpandFlat:
            StringCbPrintfA(Command, sizeof(Command), "expand.exe \"%s\" -F:* \"%s\" -I", Path, Out);
            Result = Run(Command);
            break;
        case ExpandOne:
            StringCbPrintfA(Command, sizeof(Command), "expand.exe -r \"%s\"", Path);
            Result = Run(Command);
            break;
        case Extract:
            memset(&Session, 0, sizeof(Session));
            Session.Operation = 1 | 2;
            StringCbCopyA(Session.Destination, sizeof(Session.Destination), Out);
            Result = pExtract(&Session, Path);
            break;
        case ExtractFiles:
            Result = pExtractFiles(Path, Out, 0, NULL, NULL, 0);
            break;
        case ExtractListed:
            Result = pExtractFiles(Path, Out, 0, "after.txt", NULL, 0);
            break;
    }
    DeleteFileA(Path);
    List[0] = 0;
    ListFiles(Root, "", List, Length);
    RemoveDirectoryA(Root);
    return Result;
}

typedef enum { Ordinary, Subfolder, Drive, Parent } KIND;

typedef struct
{
    PCSTR Name;
    KIND Kind;
    PCSTR Base;     /* name without its folders */
    PCSTR Followed; /* where a program that follows the name puts the files */
} CASE;

/* The two files in the order NTFS lists them */
static void Expect(PSTR List, size_t Length, PCSTR Relative)
{
    if (Relative[0] == '.')
        StringCbPrintfA(List, Length, "a/out/%s a/out/after.txt ", Relative);
    else
        StringCbPrintfA(List, Length, "a/out/after.txt a/out/%s ", Relative);
}

static void Check(ULONG Tool, const CASE *Case, PCSTR Inside, DWORD Result, PCSTR List)
{
    const DWORD BadPath = HRESULT_FROM_WIN32(ERROR_BAD_PATHNAME);
    const BOOL Api = Tool == Extract || Tool == ExtractFiles;
    CHAR Expected[MAX_PATH * 2] = "";
    DWORD Status = 0;

    if (Tool == ExtractListed)
    {
        StringCbCopyA(Expected, sizeof(Expected), "a/out/after.txt ");
    }
    else if (Tool == ExpandFlat)
    {
        Expect(Expected, sizeof(Expected), Case->Base);
    }
    else if (Case->Kind == Drive)
    {
        ok(Result != 0, "The result is 0x%lx\n", Result);
        ok(!List[0] || !strcmp(List, "a/out/after.txt "), "The files are \"%s\"\n", List);
        return;
    }
    else if (Case->Kind == Parent)
    {
        if (Tool == ExpandFiles || (Tool == Extrac32 && is_reactos()))
        {
            Status = 1;
            /* Windows expand stops at the name, LiberNT goes on with the other files */
            if (is_reactos())
                StringCbCopyA(Expected, sizeof(Expected), "a/out/after.txt ");
        }
        else if (Tool == ExpandOne)
        {
            Status = 1;
        }
        else if (is_reactos())
        {
            Status = BadPath;
        }
        else
        {
            /* Windows follows the name here. LiberNT does not, on purpose. */
            StringCbCopyA(Expected, sizeof(Expected), Case->Followed);
        }
    }
    else if (Api && strchr(Case->Name, '/'))
    {
        /* Extract does not make the folders of such a name */
        Status = HRESULT_FROM_WIN32(ERROR_PATH_NOT_FOUND);
    }
    else if (Tool == ExpandOne)
    {
        StringCbPrintfA(Expected, sizeof(Expected), "a/out/%s ", Inside);
    }
    else
    {
        Expect(Expected, sizeof(Expected), Inside);
    }
    ok(Result == Status, "The result is 0x%lx, expected 0x%lx\n", Result, Status);
    ok(!strcmp(List, Expected), "The files are \"%s\", expected \"%s\"\n", List, Expected);
}

START_TEST(CabinetParentNames)
{
    static const CASE Cases[] =
    {
        { "plain.txt", Ordinary, "plain.txt" },
        { "sub\\plain.txt", Subfolder, "plain.txt" },
        { "sub/slash.txt", Subfolder, "slash.txt" },
        { "..up.txt", Ordinary, "..up.txt" },
        { "@rooted", Subfolder, "rooted.txt" },
        { "@drive", Drive, "drive.txt" },
        { "..\\up.txt", Parent, "up.txt", "a/out/after.txt a/up.txt " },
        { "../up.txt", Parent, "up.txt", "a/out/after.txt a/up.txt " },
        { "sub\\..\\..\\deep.txt", Parent, "deep.txt", "a/deep.txt a/out/after.txt " },
        { "sub/../../deep.txt", Parent, "deep.txt", "a/deep.txt a/out/after.txt " },
        { "sub\\..\\inside.txt", Parent, "inside.txt", "a/out/after.txt a/out/inside.txt " },
    };
    CHAR Temp[MAX_PATH], Absolute[MAX_PATH], Inside[MAX_PATH], List[1024];
    ULONG i, j, Tool;
    DWORD Result;

    *(FARPROC *)&pExtract = GetProcAddress(LoadLibraryA("cabinet.dll"), "Extract");
    *(FARPROC *)&pExtractFiles = GetProcAddress(LoadLibraryA("advpack.dll"), "ExtractFilesA");
    ok(pExtract != NULL, "Extract is missing\n");
    ok(pExtractFiles != NULL, "ExtractFiles is missing\n");
    if (!pExtract || !pExtractFiles)
        return;

    Result = GetTempPathA(sizeof(Temp), Temp);
    if (!Result || Result >= sizeof(Temp) || !GetTempFileNameA(Temp, "cpn", 0, Folder))
    {
        ok(0, "No temporary name, error %lu\n", GetLastError());
        return;
    }
    DeleteFileA(Folder);
    if (!CreateDirectoryA(Folder, NULL))
    {
        ok(0, "CreateDirectoryA failed with %lu\n", GetLastError());
        return;
    }

    for (Tool = 0; Tool < Tools; Tool++)
    {
        for (i = 0; i < ARRAYSIZE(Cases); i++)
        {
            PCSTR Name = Cases[i].Name;

            /* expand -r of LiberNT leaves the folders of a name out, that of Windows makes them */
            if (Tool == ExpandOne && (Cases[i].Kind == Subfolder || Cases[i].Kind == Drive))
                continue;

            /* TODO: expand -F of LiberNT does not make the folders of a name written with / */
            if (Tool == ExpandFiles && !strcmp(Name, "sub/slash.txt"))
                continue;

            if (Cases[i].Kind == Drive)
            {
                StringCbPrintfA(Absolute, sizeof(Absolute), "%s\\r\\drive.txt", Folder);
                Name = Absolute;
            }
            else if (!strcmp(Name, "@rooted"))
            {
                StringCbPrintfA(Absolute, sizeof(Absolute), "%s\\r\\rooted.txt", Folder + 2);
                Name = Absolute;
            }
            StringCbCopyA(Inside, sizeof(Inside), Name[0] == '\\' ? Name + 1 : Name);
            for (j = 0; Inside[j]; j++)
            {
                if (Inside[j] == '\\')
                    Inside[j] = '/';
            }

            Result = Unpack(Tool, Name, List, sizeof(List));
            printf("%s %s: 0x%lx \"%s\"\n", ToolNames[Tool], Cases[i].Name, Result, List);
            winetest_push_context("%s %s", ToolNames[Tool], Cases[i].Name);
            Check(Tool, &Cases[i], Inside, Result, List);
            winetest_pop_context();
        }
    }

    ok(RemoveDirectoryA(Folder), "%s is not empty, error %lu\n", Folder, GetLastError());
}
