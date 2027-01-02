/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Long names and names of other folders in a cabinet
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <windef.h>
#include <winbase.h>
#include <wingdi.h>
#include <winuser.h>
#include <winreg.h>
#include <setupapi.h>
#include <strsafe.h>
#include <fdi.h>

static CHAR Folder[MAX_PATH], File[MAX_PATH], Target[MAX_PATH];
static BYTE Cabinet[8192];
static ULONG Size;
static BOOL TwoFiles;

static void Put(const void *Data, ULONG Length)
{
    memcpy(Cabinet + Size, Data, Length);
    Size += Length;
}

static void PutNumber(ULONG Value, ULONG Length)
{
    Put(&Value, Length);
}

/* One stored file of four bytes; with a next cabinet its block goes on there */
static void MakeCabinet(PCSTR Member, PCSTR Next)
{
    ULONG Files, Folders, Written;
    HANDLE Handle;

    Size = 0;
    Put("MSCF\0\0\0\0", 8);
    PutNumber(0, 4);
    PutNumber(0, 4);
    PutNumber(0, 4);
    PutNumber(0, 4);
    PutNumber(0x0103, 2);
    PutNumber(1, 2);
    PutNumber(TwoFiles ? 2 : 1, 2);
    PutNumber(Next ? 2 : 0, 2);
    PutNumber(1, 2);
    PutNumber(0, 2);
    if (Next)
    {
        Put(Next, (ULONG)strlen(Next) + 1);
        Put("disk", 5);
    }
    Folders = Size;
    PutNumber(0, 4);
    PutNumber(1, 2);
    PutNumber(0, 2);
    Files = Size;
    PutNumber(4, 4);
    PutNumber(0, 4);
    PutNumber(Next ? 0xFFFE : 0, 2);
    PutNumber(0x5c21, 2);
    PutNumber(0, 2);
    PutNumber(0x20, 2);
    Put(Member, (ULONG)strlen(Member) + 1);
    if (TwoFiles)
    {
        PutNumber(4, 4);
        PutNumber(4, 4);
        PutNumber(0, 2);
        PutNumber(0x5c21, 2);
        PutNumber(0, 2);
        PutNumber(0x20, 2);
        Put("second", 7);
    }
    *(UNALIGNED ULONG *)(Cabinet + 16) = Files;
    *(UNALIGNED ULONG *)(Cabinet + Folders) = Size;
    PutNumber(0, 4);
    PutNumber(TwoFiles ? 8 : 4, 2);
    PutNumber(Next ? 0 : TwoFiles ? 8 : 4, 2);
    Put("datamore", TwoFiles ? 8 : 4);
    *(UNALIGNED ULONG *)(Cabinet + 8) = Size;

    Handle = CreateFileA(File, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    ok(Handle != INVALID_HANDLE_VALUE, "%s was not created\n", File);
    WriteFile(Handle, Cabinet, Size, &Written, NULL);
    CloseHandle(Handle);
}

static PSTR LongName(ULONG Length, PCSTR End)
{
    static CHAR Name[2048];

    memset(Name, 'n', Length);
    strcpy(Name + Length - strlen(End), End);
    return Name;
}

static void *CDECL Allocate(ULONG Length) { return malloc(Length); }
static void CDECL Release(void *Block) { free(Block); }
static UINT CDECL Read(INT_PTR Handle, void *Data, UINT Length) { ULONG Done; return ReadFile((HANDLE)Handle, Data, Length, &Done, NULL) ? Done : -1; }
static UINT CDECL Write(INT_PTR Handle, void *Data, UINT Length) { return Length; }
static int CDECL Close(INT_PTR Handle) { return Handle == 1 || CloseHandle((HANDLE)Handle) ? 0 : -1; }
static LONG CDECL Seek(INT_PTR Handle, LONG Distance, int Type) { return SetFilePointer((HANDLE)Handle, Distance, NULL, Type); }

static INT_PTR CDECL Open(char *Name, int Flags, int Mode)
{
    return (INT_PTR)CreateFileA(Name, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
}

static LONG MemberLength, NextLength;

static INT_PTR CDECL Notify(FDINOTIFICATIONTYPE Type, PFDINOTIFICATION Info)
{
    switch (Type)
    {
        case fdintCOPY_FILE: MemberLength = (LONG)strlen(Info->psz1); return 1;
        case fdintNEXT_CABINET: NextLength = (LONG)strlen(Info->psz1); return -1;
        case fdintCLOSE_FILE_INFO: return TRUE;
        default: return 0;
    }
}

static void TestCopy(void)
{
    static const ULONG Lengths[] = { 1, 100, 254, 255, 256, 257, 600, 1500 };
    CHAR Path[MAX_PATH];
    ULONG i, j;
    HFDI Context;
    BOOL Result;
    ERF Error;

    StringCbPrintfA(Path, sizeof(Path), "%s\\", Folder);
    for (i = 0; i < ARRAYSIZE(Lengths); i++)
    {
        for (j = 0; j < 2; j++)
        {
            if (j) MakeCabinet("member", LongName(Lengths[i], "")); else MakeCabinet(LongName(Lengths[i], ""), NULL);
            MemberLength = NextLength = -1;
            memset(&Error, 0, sizeof(Error));
            Context = FDICreate(Allocate, Release, Open, Read, Write, Close, Seek, cpuUNKNOWN, &Error);
            Result = FDICopy(Context, "names.cab", Path, 0, Notify, NULL, NULL);
            winetest_push_context("%s name of %lu", j ? "Next" : "Member", Lengths[i]);
            ok(Result == (!j && Lengths[i] < 256), "FDICopy returned %d\n", Result);
            ok(Error.erfOper == (Lengths[i] >= 256 ? FDIERROR_CORRUPT_CABINET : j ? FDIERROR_USER_ABORT : FDIERROR_NONE), "The error is %d\n", Error.erfOper);
            ok(MemberLength == (Lengths[i] >= 256 ? -1 : j ? 6 : (LONG)Lengths[i]), "The member has %ld characters\n", MemberLength);
            ok(NextLength == (Lengths[i] < 256 && j ? (LONG)Lengths[i] : -1), "The next cabinet has %ld characters\n", NextLength);
            winetest_pop_context();
            FDIDestroy(Context);
        }
    }
}

static UINT CALLBACK IterateA(PVOID Context, UINT Notification, UINT_PTR First, UINT_PTR Second)
{
    if (Notification == SPFILENOTIFY_FILEINCABINET)
    {
        MemberLength = (LONG)strlen(((PFILE_IN_CABINET_INFO_A)First)->NameInCabinet);
        StringCbPrintfA(((PFILE_IN_CABINET_INFO_A)First)->FullTargetName, MAX_PATH, "%s\\target", Folder);
        return FILEOP_DOIT;
    }
    if (Notification == SPFILENOTIFY_NEEDNEWCABINET)
    {
        NextLength = (LONG)strlen(((PCABINET_INFO_A)First)->CabinetFile);
        return ERROR_FILE_NOT_FOUND;
    }
    return NO_ERROR;
}

static UINT CALLBACK IterateW(PVOID Context, UINT Notification, UINT_PTR First, UINT_PTR Second)
{
    if (Notification == SPFILENOTIFY_FILEINCABINET)
    {
        MemberLength = (LONG)wcsnlen(((PFILE_IN_CABINET_INFO_W)First)->NameInCabinet, 5000);
        StringCbPrintfW(((PFILE_IN_CABINET_INFO_W)First)->FullTargetName, MAX_PATH * sizeof(WCHAR), L"%S\\target", Folder);
        return FILEOP_DOIT;
    }
    if (Notification == SPFILENOTIFY_NEEDNEWCABINET)
    {
        NextLength = (LONG)wcsnlen(((PCABINET_INFO_W)First)->CabinetFile, 5000);
        return ERROR_FILE_NOT_FOUND;
    }
    return NO_ERROR;
}

static void TestIterate(ULONG Length, BOOL Next, BOOL Wide)
{
    WCHAR FileW[MAX_PATH];
    BOOL Result;

    if (Next) MakeCabinet("member", LongName(Length, "")); else MakeCabinet(LongName(Length, ""), NULL);
    MemberLength = NextLength = -1;
    StringCbPrintfW(FileW, sizeof(FileW), L"%S", File);
    SetLastError(0xdeadbeef);
    Result = Wide ? SetupIterateCabinetW(FileW, 0, IterateW, NULL) : SetupIterateCabinetA(File, 0, IterateA, NULL);
    winetest_push_context("%s name of %lu%s", Next ? "Next" : "Member", Length, Wide ? ", wide" : "");
    ok(Result == (!Next && Length < 256), "The result is %d\n", Result);
    if (Length >= 256)
        ok(GetLastError() == ERROR_INVALID_DATA, "The error is %lu\n", GetLastError());
    ok(MemberLength == (Length >= 256 ? -1 : Next ? 6 : (LONG)Length), "The member has %ld characters\n", MemberLength);
    ok(NextLength == (Length < 256 && Next ? (LONG)Length : -1), "The next cabinet has %ld characters\n", NextLength);
    winetest_pop_context();
}

static DWORD Patience = 60000;

static DWORD Run(PSTR Command)
{
    STARTUPINFOA Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Process;
    DWORD Result;

    if (!CreateProcessA(NULL, Command, NULL, NULL, FALSE, 0, NULL, Folder, &Startup, &Process))
        return GetLastError() | 0x80000000;
    if (WaitForSingleObject(Process.hProcess, Patience))
    {
        TerminateProcess(Process.hProcess, WAIT_TIMEOUT);
        WaitForSingleObject(Process.hProcess, INFINITE);
    }
    GetExitCodeProcess(Process.hProcess, &Result);
    CloseHandle(Process.hThread);
    CloseHandle(Process.hProcess);
    return Result;
}

typedef struct
{
    INT FileSize;
    ERF Error;
    PVOID FileList;
    INT FileCount;
    INT Operation;
    CHAR Destination[MAX_PATH];
    CHAR CurrentFile[MAX_PATH];
    CHAR Reserved[MAX_PATH];
    PVOID FilterList;
} SESSION;

static void TestExtract(void)
{
    static const struct { ULONG Length; HRESULT Result; } Cases[] =
    {
        { 6, S_OK },
        { 256, E_FAIL },
        { 300, E_FAIL },
    };
    HRESULT (WINAPI *pExtract)(SESSION *, LPCSTR);
    static SESSION Session;
    HRESULT Result;
    ULONG i;

    *(FARPROC *)&pExtract = GetProcAddress(LoadLibraryA("cabinet.dll"), "Extract");
    ok(pExtract != NULL, "Extract is missing\n");
    if (!pExtract)
        return;
    for (i = 0; i < ARRAYSIZE(Cases); i++)
    {
        MakeCabinet(LongName(Cases[i].Length, ""), NULL);
        memset(&Session, 0, sizeof(Session));
        Session.Operation = 1 | 2;
        StringCbCopyA(Session.Destination, sizeof(Session.Destination), Folder);
        SetLastError(0);
        Result = pExtract(&Session, File);
        ok(Result == Cases[i].Result, "Name of %lu: 0x%lx\n", Cases[i].Length, Result);
    }
    StringCbPrintfA(Target, sizeof(Target), "%s\\%s", Folder, LongName(6, ""));
    DeleteFileA(Target);
}

/* A file that was extracted with a name of nearly MAX_PATH characters can only be deleted like this */
static void DeleteLong(PCSTR Path)
{
    WCHAR Long[2 * MAX_PATH + 4];

    StringCchPrintfW(Long, ARRAYSIZE(Long), L"\\\\?\\%S", Path);
    DeleteFileW(Long);
}

/* Lists and deletes everything below a folder */
static void ListFiles(PCSTR Path, PCSTR Name, PSTR List, ULONG Length)
{
    CHAR Pattern[2 * MAX_PATH], Child[2 * MAX_PATH], Shown[2 * MAX_PATH];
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
        StringCbPrintfA(Shown, sizeof(Shown), "%s%s", Name, strlen(Data.cFileName) > 40 ? "long" : Data.cFileName);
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
            DeleteLong(Child);
        }
    }
    while (FindNextFileA(Handle, &Data));
    FindClose(Handle);
}

static void TestPrograms(void)
{
    static const struct { PCSTR Name, Extracted, Expanded; } Names[] =
    {
        { "plain", "out/plain ", "plain " },
        { "sub\\plain", "out/sub/plain ", NULL },
        { "..\\up", NULL, "" },
        { "../up", NULL, "" },
        { "sub\\..\\..\\up", NULL, "" },
        { "sub\\..\\plain", NULL, "" },
        { "@150", "out/long ", "long " },
        { "@255", "", NULL },
        { "@256", NULL, NULL },
        { "@1000", NULL, NULL },
        { "#fit", NULL, NULL },
        { "#over", NULL, NULL },
    };
    /* For expand -F: with two files, where the program or Windows 11 stops at a different path length or at a .. */
    static const struct { PCSTR Files; DWORD Status; PCSTR OtherFiles; DWORD OtherStatus; } Files[] =
    {
        { "out/plain out/second ", 0 },
        { "out/second out/sub/plain ", 0 },
        { "out/second ", 1, "", 1 },
        { "out/second ", 1, "", 1 },
        { "out/second ", 1, "", 1 },
        { "out/second ", 1, "", 1 },
        { "out/long out/second ", 0 },
        { "out/second ", 1, "out/long out/second ", 0 },
        { "", 1 },
        { "", 1 },
        { "out/long out/second ", 0 },
        { "out/second ", 1, "out/long out/second ", 0 },
    };
    CHAR Command[1024], List[1024];
    PCSTR Name, Expected;
    ULONG i, j;
    DWORD Result;

    C_ASSERT(ARRAYSIZE(Files) == ARRAYSIZE(Names));
    ListFiles(Folder, "", List, 0);
    for (i = 0; i < ARRAYSIZE(Names); i++)
    {
        for (j = 0; j < 3; j++)
        {
            StringCbPrintfA(Target, sizeof(Target), "%s\\out", Folder);
            if (Names[i].Name[0] == '#')
                Name = LongName(MAX_PATH - 2 - (ULONG)strlen(Target) + (Names[i].Name[1] == 'o'), "");
            else
                Name = Names[i].Name[0] == '@' ? LongName(atoi(Names[i].Name + 1), "") : Names[i].Name;
            TwoFiles = j == 2;
            MakeCabinet(Name, NULL);
            TwoFiles = FALSE;
            CreateDirectoryA(Target, NULL);
            if (j == 0)
                StringCbPrintfA(Command, sizeof(Command), "extrac32.exe /Y /E /L \"%s\" \"%s\"", Target, File);
            else if (j == 1)
                StringCbPrintfA(Command, sizeof(Command), "expand.exe -r \"%s\"", File);
            else
                StringCbPrintfA(Command, sizeof(Command), "expand.exe \"%s\" -F:* \"%s\"", File, Target);
            Result = Run(Command);
            List[0] = 0;
            ListFiles(Folder, "", List, sizeof(List));
            winetest_push_context("%s %s", j == 0 ? "extrac32" : j == 1 ? "expand -r" : "expand -F", Names[i].Name);
            Expected = j == 0 ? Names[i].Extracted : j == 1 ? Names[i].Expanded : NULL;
            ok(Result < 2, "The program ended with 0x%lx\n", Result);
            if (Expected)
                ok(!strcmp(List, Expected), "The files are \"%s\"\n", List);
            if (j == 1 && Expected)
                ok(!Result == !!Expected[0], "The program returned %lu\n", Result);
            if (j == 2)
            {
                ok((Result == Files[i].Status && !strcmp(List, Files[i].Files)) ||
                   (Files[i].OtherFiles && Result == Files[i].OtherStatus && !strcmp(List, Files[i].OtherFiles)),
                   "The program returned %lu, the files are \"%s\"\n", Result, List);
            }
            winetest_pop_context();
        }
    }
}

/* A file in the format of compress.exe, whose missing character is in its header */
static void TestCompressed(void)
{
    static const BYTE Data[] = { 'S', 'Z', 'D', 'D', 0x88, 0xF0, 0x27, 0x33, 'A', 't', 4, 0, 0, 0, 0x0F, 'd', 'a', 't', 'a' };
    CHAR Command[1024], List[1024];
    HANDLE Handle;
    DWORD Result, Written;

    StringCbPrintfA(Target, sizeof(Target), "%s\\lz.tx_", Folder);
    Handle = CreateFileA(Target, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    ok(Handle != INVALID_HANDLE_VALUE, "%s was not created\n", Target);
    WriteFile(Handle, Data, sizeof(Data), &Written, NULL);
    CloseHandle(Handle);
    DeleteFileA(File);
    StringCbPrintfA(Command, sizeof(Command), "expand.exe -r \"%s\"", Target);
    Result = Run(Command);
    List[0] = 0;
    ListFiles(Folder, "", List, sizeof(List));
    ok(Result == 0, "The program returned %lu\n", Result);
    ok(!strcmp(List, "lz.txt lz.tx_ "), "The files are \"%s\"\n", List);
}

/* expand -r has one file to write; extrac32 gets a destination of nearly MAX_PATH characters */
static void TestSeveralMembers(void)
{
    static const PCSTR First[] = { "plain", "..\\up" };
    CHAR Command[1024], List[1024];
    DWORD Result;
    ULONG i;

    for (i = 0; i < ARRAYSIZE(First); i++)
    {
        TwoFiles = TRUE;
        MakeCabinet(First[i], NULL);
        TwoFiles = FALSE;
        StringCbPrintfA(Command, sizeof(Command), "expand.exe -r \"%s\"", File);
        Result = Run(Command);
        List[0] = 0;
        ListFiles(Folder, "", List, sizeof(List));
        winetest_push_context("expand -r of %s and another file", First[i]);
        ok(Result == 0, "The program returned %lu\n", Result);
        ok(!List[0], "The files are \"%s\"\n", List);
        winetest_pop_context();
    }

    MakeCabinet("plain", NULL);
    StringCbPrintfA(Command, sizeof(Command), "extrac32.exe /Y /E /L \"C:\\%s\" \"%s\"", LongName(MAX_PATH - 4, ""), File);
    Result = Run(Command);
    ok(Result == 1, "extrac32 to a long destination returned 0x%lx\n", Result);
}

static PCSTR Program;
static ULONG Requests;
static INT Errors[2];
static PCSTR Supplied;

static void MakeContinuation(PCSTR Path, USHORT Set, PCSTR Previous, PCSTR Next)
{
    ULONG Files, Folders, Written;
    HANDLE Handle;

    Size = 0;
    Put("MSCF\0\0\0\0", 8);
    PutNumber(0, 4);
    PutNumber(0, 4);
    PutNumber(0, 4);
    PutNumber(0, 4);
    PutNumber(0x0103, 2);
    PutNumber(1, 2);
    PutNumber(1, 2);
    PutNumber(Next ? 3 : 1, 2);
    PutNumber(Set, 2);
    PutNumber(1, 2);
    Put(Previous, (ULONG)strlen(Previous) + 1);
    Put("disk", 5);
    if (Next)
    {
        Put(Next, (ULONG)strlen(Next) + 1);
        Put("disk", 5);
    }
    Folders = Size;
    PutNumber(0, 4);
    PutNumber(1, 2);
    PutNumber(0, 2);
    Files = Size;
    PutNumber(4, 4);
    PutNumber(0, 4);
    PutNumber(0xFFFD, 2);
    PutNumber(0x5c21, 2);
    PutNumber(0, 2);
    PutNumber(0x20, 2);
    Put("member", 7);
    *(UNALIGNED ULONG *)(Cabinet + 16) = Files;
    *(UNALIGNED ULONG *)(Cabinet + Folders) = Size;
    PutNumber(0, 4);
    PutNumber(4, 2);
    PutNumber(8, 2);
    Put("more", 4);
    *(UNALIGNED ULONG *)(Cabinet + 8) = Size;

    Handle = CreateFileA(Path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    ok(Handle != INVALID_HANDLE_VALUE, "%s was not created\n", Path);
    WriteFile(Handle, Cabinet, Size, &Written, NULL);
    CloseHandle(Handle);
}

static INT_PTR CDECL NotifyContinuation(FDINOTIFICATIONTYPE Type, PFDINOTIFICATION Info)
{
    if (Type == fdintCOPY_FILE)
        return 1;
    if (Type == fdintNEXT_CABINET)
    {
        Errors[Requests] = Info->fdie;
        return ++Requests < ARRAYSIZE(Errors) ? 0 : -1;
    }
    return Type == fdintCLOSE_FILE_INFO;
}

static UINT CALLBACK IterateContinuation(PVOID Context, UINT Notification, UINT_PTR First, UINT_PTR Second)
{
    if (Notification == SPFILENOTIFY_FILEINCABINET)
    {
        StringCbPrintfA(((PFILE_IN_CABINET_INFO_A)First)->FullTargetName, MAX_PATH, "%s\\target", Folder);
        return FILEOP_DOIT;
    }
    if (Notification == SPFILENOTIFY_NEEDNEWCABINET)
    {
        if (++Requests > 1)
            return ERROR_CANCELLED;
        if (Supplied)
            StringCbPrintfA((PSTR)Second, MAX_PATH, "%s\\%s\\", Folder, Supplied);
    }
    return NO_ERROR;
}

static void TestContinuation(void)
{
    static const struct { PCSTR Name; INT Error; ULONG Requests; } Cases[] =
    {
        { "missing", FDIERROR_CABINET_NOT_FOUND, 1 },
        { "not a cabinet", FDIERROR_NOT_A_CABINET, 1 },
        { "long previous name", FDIERROR_CORRUPT_CABINET, 1 },
        { "long next name", FDIERROR_CORRUPT_CABINET, 1 },
        { "other set", FDIERROR_WRONG_CABINET, 2 },
    };
    CHAR Second[MAX_PATH], Other[MAX_PATH], Command[1024], List[1024], Path[MAX_PATH], Name[] = "names.cab";
    ULONG i, j;
    BOOL Result;
    DWORD Status, Written;
    HANDLE Handle;
    HFDI Context;
    ERF Error;

    StringCbPrintfA(Second, sizeof(Second), "%s\\second.cab", Folder);
    StringCbPrintfA(Other, sizeof(Other), "%s\\other", Folder);
    CreateDirectoryA(Other, NULL);
    StringCbCatA(Other, sizeof(Other), "\\second.cab");
    for (i = 0; i < ARRAYSIZE(Cases); i++)
    {
        MakeCabinet("member", "second.cab");
        DeleteFileA(Second);
        if (i == 1)
        {
            Handle = CreateFileA(Second, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
            WriteFile(Handle, "This text is longer than the header of a cabinet", 47, &Written, NULL);
            CloseHandle(Handle);
        }
        if (i == 2)
            MakeContinuation(Second, 1, LongName(300, ""), NULL);
        if (i == 3)
            MakeContinuation(Second, 1, "names.cab", LongName(300, ""));
        if (i == 4)
            MakeContinuation(Second, 2, "names.cab", NULL);
        winetest_push_context("Second cabinet: %s", Cases[i].Name);

        Requests = 0;
        Errors[0] = Errors[1] = -1;
        StringCbPrintfA(Path, sizeof(Path), "%s\\", Folder);
        Context = FDICreate(Allocate, Release, Open, Read, Write, Close, Seek, cpuUNKNOWN, &Error);
        Result = FDICopy(Context, Name, Path, 0, NotifyContinuation, NULL, NULL);
        ok(!Result && Error.erfOper == FDIERROR_USER_ABORT, "FDICopy returned %d, error %d\n", Result, Error.erfOper);
        ok(Errors[1] == Cases[i].Error, "The second request has error %d\n", Errors[1]);
        FDIDestroy(Context);

        Requests = 0;
        Supplied = NULL;
        SetLastError(0xdeadbeef);
        Result = SetupIterateCabinetA(File, 0, IterateContinuation, NULL);
        ok(!Result, "SetupIterateCabinet succeeded\n");
        if (Cases[i].Requests == 1)
            ok(GetLastError() == ERROR_INVALID_DATA, "The error is %lu\n", GetLastError());
        ok(Requests == Cases[i].Requests, "%lu cabinets were requested\n", Requests);

        MakeContinuation(Other, 1, "names.cab", NULL);
        Requests = 0;
        Supplied = "other";
        Result = SetupIterateCabinetA(File, 0, IterateContinuation, NULL);
        ok(Result && Requests == 1, "With another folder: %d after %lu requests, error %lu\n", Result, Requests, GetLastError());
        DeleteFileA(Other);

        Patience = 20000;
        for (j = 0; j < 4 && Cases[i].Requests == 1; j++)
        {
            StringCbPrintfA(Target, sizeof(Target), "%s\\out", Folder);
            CreateDirectoryA(Target, NULL);
            if (j == 0)
                StringCbPrintfA(Command, sizeof(Command), "\"%s\" CabinetNames continuation \"%s\"", Program, Folder);
            else if (j == 1)
                StringCbPrintfA(Command, sizeof(Command), "extrac32.exe /Y /E /L \"%s\" \"%s\"", Target, File);
            else if (j == 2)
                StringCbPrintfA(Command, sizeof(Command), "expand.exe \"%s\" \"%s\\target\"", File, Target);
            else
                StringCbPrintfA(Command, sizeof(Command), "expand.exe \"%s\" -F:* \"%s\"", File, Target);
            Status = Run(Command);
            ok(Status == 1, "%s returned 0x%lx\n", j == 0 ? "Extract" : j == 1 ? "extrac32" : j == 2 ? "expand" : "expand -F", Status);
            if (i != 0 && i != 2)
                break;
        }
        Patience = 60000;
        winetest_pop_context();
    }
    DeleteFileA(Second);
    List[0] = 0;
    ListFiles(Folder, "", List, sizeof(List));
}

START_TEST(CabinetNames)
{
    CHAR Temp[MAX_PATH], Command[1024];
    DWORD Result;
    ULONG i;
    char **Arguments;
    int Count = winetest_get_mainargs(&Arguments);
    static const ULONG Lengths[] = { 100, 255, 256, 259, 260, 300, 600, 1500 };

    Program = Arguments[0];
    if ((Count == 5 && !strcmp(Arguments[2], "iterate")) || (Count == 4 && !strcmp(Arguments[2], "continuation")))
    {
        StringCbCopyA(Folder, sizeof(Folder), Arguments[Count - 1]);
    }
    else if (Count > 2)
    {
        ok(0, "Unexpected arguments\n");
        return;
    }
    else
    {
        Result = GetTempPathA(sizeof(Temp), Temp);
        if (!Result || Result >= sizeof(Temp) || !GetTempFileNameA(Temp, "cab", 0, Folder))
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
    }
    StringCbPrintfA(File, sizeof(File), "%s\\names.cab", Folder);
    if (Count == 5)
    {
        i = atoi(Arguments[3]);
        TestIterate(i / 10, i % 2, (i / 2) % 2);
        return;
    }
    if (Count == 4)
    {
        static SESSION Session;
        HRESULT (WINAPI *pExtract)(SESSION *, LPCSTR);

        *(FARPROC *)&pExtract = GetProcAddress(LoadLibraryA("cabinet.dll"), "Extract");
        Session.Operation = 1 | 2;
        StringCbCopyA(Session.Destination, sizeof(Session.Destination), Folder);
        ExitProcess(pExtract && FAILED(pExtract(&Session, File)));
    }
    TestCopy();
    for (i = 0; i < 4 * ARRAYSIZE(Lengths); i++)
    {
        StringCbPrintfA(Command, sizeof(Command), "\"%s\" CabinetNames iterate %lu \"%s\"", Arguments[0], 10 * Lengths[i / 4] + i % 4, Folder);
        Result = Run(Command);
        ok(Result == 0, "Length %lu, case %lu: exit code 0x%lx\n", Lengths[i / 4], i % 4, Result);
    }
    TestPrograms();
    TestCompressed();
    TestExtract();
    TestSeveralMembers();
    TestContinuation();
    DeleteFileA(File);
    RemoveDirectoryA(Folder);
}
