/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Paths and search path elements longer than MAX_PATH stay inside the buffers they are copied to
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <wctype.h>
#include "dll/win32/dbghelp/path.c"
#include <hostcheck.h>
#include <sys/wait.h>
#include <unistd.h>

DWORD dbghelp_options;

static DWORD LastError;
static struct process Process;
static char LastDirectory[1024];
static ULONG DirectoriesMade;

/* One directory with one file in it: the only things FindFirstFileW finds */
static WCHAR OnlyDirectory[512], OnlyFile[MAX_PATH];

HANDLE WINAPI GetProcessHeap(VOID)
{
    return (HANDLE)(ULONG_PTR)0x1000;
}

LPVOID WINAPI HeapAlloc(HANDLE Heap, DWORD Flags, SIZE_T Bytes)
{
    (void)Heap;
    return (Flags & HEAP_ZERO_MEMORY) ? calloc(1, Bytes) : malloc(Bytes);
}

BOOL WINAPI HeapFree(HANDLE Heap, DWORD Flags, LPVOID Block)
{
    (void)Heap; (void)Flags;
    free(Block);
    return TRUE;
}

VOID WINAPI SetLastError(DWORD Error)
{
    LastError = Error;
}

DWORD WINAPI GetLastError(VOID)
{
    return LastError;
}

int WINAPI lstrlenW(LPCWSTR Text)
{
    return (int)wcslen(Text);
}

LPWSTR WINAPI lstrcpyW(LPWSTR Target, LPCWSTR Source)
{
    LPWSTR Next = Target;

    while ((*Next++ = *Source++) != 0)
        ;
    return Target;
}

INT WINAPI MultiByteToWideChar(UINT CodePage, DWORD Flags, LPCCH Source, INT SourceLength, LPWSTR Target, INT TargetLength)
{
    INT Length = (INT)strlen(Source) + 1, Index;

    (void)CodePage; (void)Flags; (void)SourceLength;
    for (Index = 0; Index < Length && Index < TargetLength; Index++)
        Target[Index] = (UCHAR)Source[Index];
    if (TargetLength && Length > TargetLength)
    {
        SetLastError(ERROR_INSUFFICIENT_BUFFER);
        return 0;
    }
    return Length;
}

INT WINAPI WideCharToMultiByte(UINT CodePage, DWORD Flags, LPCWCH Source, INT SourceLength, LPSTR Target, INT TargetLength,
                               LPCCH DefaultChar, LPBOOL UsedDefaultChar)
{
    INT Length = (INT)wcslen(Source) + 1, Index;

    (void)CodePage; (void)Flags; (void)SourceLength; (void)DefaultChar; (void)UsedDefaultChar;
    for (Index = 0; Index < Length && Index < TargetLength; Index++)
        Target[Index] = (char)Source[Index];
    return Length;
}

BOOL WINAPI IsDBCSLeadByte(BYTE Char)
{
    (void)Char;
    return FALSE;
}

DWORD WINAPI GetFileAttributesA(LPCSTR Path)
{
    (void)Path;
    SetLastError(ERROR_FILE_NOT_FOUND);
    return INVALID_FILE_ATTRIBUTES;
}

BOOL WINAPI CreateDirectoryA(LPCSTR Path, LPSECURITY_ATTRIBUTES Security)
{
    (void)Security;
    DirectoriesMade++;
    if (strlen(Path) > 247)
    {
        SetLastError(ERROR_FILENAME_EXCED_RANGE);
        return FALSE;
    }
    strcpy(LastDirectory, Path);
    return TRUE;
}

HANDLE WINAPI FindFirstFileW(LPCWSTR Pattern, LPWIN32_FIND_DATAW Data)
{
    static const WCHAR Any[] = L"\\*.*";
    size_t Length = wcslen(Pattern), Suffix = ARRAY_SIZE(Any) - 1;

    if (Length != wcslen(OnlyDirectory) + Suffix || wcscmp(Pattern + Length - Suffix, Any) ||
        memcmp(Pattern, OnlyDirectory, (Length - Suffix) * sizeof(WCHAR)))
    {
        SetLastError(ERROR_PATH_NOT_FOUND);
        return INVALID_HANDLE_VALUE;
    }
    memset(Data, 0, sizeof(*Data));
    wcscpy(Data->cFileName, OnlyFile);
    return (HANDLE)(ULONG_PTR)1;
}

BOOL WINAPI FindNextFileW(HANDLE Find, LPWIN32_FIND_DATAW Data)
{
    (void)Find; (void)Data;
    SetLastError(ERROR_NO_MORE_FILES);
    return FALSE;
}

BOOL WINAPI FindClose(HANDLE Find)
{
    (void)Find;
    return TRUE;
}

HANDLE WINAPI CreateFileW(LPCWSTR Name, DWORD Access, DWORD Share, LPSECURITY_ATTRIBUTES Security, DWORD Disposition, DWORD Flags,
                          HANDLE Template)
{
    (void)Name; (void)Access; (void)Share; (void)Security; (void)Disposition; (void)Flags; (void)Template;
    SetLastError(ERROR_FILE_NOT_FOUND);
    return INVALID_HANDLE_VALUE;
}

struct process *process_find_by_handle(HANDLE Handle)
{
    return Handle == (HANDLE)(ULONG_PTR)0x2000 ? &Process : NULL;
}

static WCHAR *Append(WCHAR *Target, ULONG Count, const WCHAR *Tail)
{
    size_t Length = wcslen(Target);

    while (Count--)
        Target[Length++] = L'a';
    Target[Length] = 0;
    return wcscat(Target, Tail);
}

static char *Narrow(char *Target, const WCHAR *Source)
{
    size_t Index = 0;

    do
        Target[Index] = (char)Source[Index];
    while (Source[Index++]);
    return Target;
}

static VOID SetTree(ULONG DirectoryLength, ULONG FileLength)
{
    wcscpy(OnlyDirectory, L"C:\\");
    Append(OnlyDirectory, DirectoryLength - 3, L"");
    OnlyFile[0] = 0;
    Append(OnlyFile, FileLength - 4, L".pdb");
}

static VOID TestMakePath(VOID)
{
    WCHAR Path[1024];
    char PathA[1024];
    BOOL Result;

    wcscpy(Path, L"C:\\b\\");
    Append(Path, 400, L"\\c");
    Result = MakeSureDirectoryPathExists(Narrow(PathA, Path));
    HOST_CHECK(!Result);
    HOST_CHECK_MSG(LastError == ERROR_FILENAME_EXCED_RANGE, "error %u", LastError);
    HOST_CHECK(!strcmp(LastDirectory, "C:\\b"));
    HOST_CHECK_MSG(DirectoriesMade == 2, "%u directories", DirectoriesMade);
}

static VOID TestMakePathShort(VOID)
{
    WCHAR Path[1024];
    char PathA[1024];

    wcscpy(Path, L"C:\\b\\c\\");
    Append(Path, 400, L"");
    HOST_CHECK(MakeSureDirectoryPathExists(Narrow(PathA, Path)));
    HOST_CHECK(!strcmp(LastDirectory, "C:\\b\\c"));
}

static VOID CheckFindInPath(const WCHAR *Search, BOOL Expected)
{
    WCHAR Buffer[MAX_PATH], Path[1024];
    char BufferA[MAX_PATH], PathA[1024], SearchA[2048];
    BOOL Result;

    wcscpy(Path, L"D:\\sources\\");
    Append(Path, 400, L"\\");
    wcscat(Path, OnlyFile);

    Buffer[0] = 0;
    LastError = 0;
    Result = SymFindFileInPathW((HANDLE)(ULONG_PTR)0x2000, Search, Path, NULL, 0, 0, 0, Buffer, NULL, NULL);
    HOST_CHECK(Result == Expected);
    HOST_CHECK_MSG(Result || LastError == ERROR_FILE_NOT_FOUND, "error %u", LastError);
    HOST_CHECK(!Result || !memcmp(Buffer, OnlyDirectory, wcslen(OnlyDirectory) * sizeof(WCHAR)));

    BufferA[0] = 0;
    LastError = 0;
    Result = SymFindFileInPath((HANDLE)(ULONG_PTR)0x2000, Narrow(SearchA, Search), Narrow(PathA, Path), NULL, 0, 0, 0, BufferA, NULL,
                               NULL);
    HOST_CHECK(Result == Expected);
    HOST_CHECK_MSG(Result || LastError == ERROR_FILE_NOT_FOUND, "error %u", LastError);
    HOST_CHECK(!Result || (BufferA[0] == 'C' && strlen(BufferA) == wcslen(OnlyDirectory) + 1 + wcslen(OnlyFile)));
}

static VOID TestLongElement(VOID)
{
    WCHAR Search[1024];

    SetTree(20, 12);
    wcscpy(Search, L"C:\\");
    Append(Search, 400, L"");
    CheckFindInPath(Search, FALSE);
}

static VOID TestLongElementFirst(VOID)
{
    WCHAR Search[1024];

    SetTree(20, 12);
    wcscpy(Search, L"C:\\");
    Append(Search, 400, L";");
    wcscat(Search, OnlyDirectory);
    CheckFindInPath(Search, TRUE);
}

static VOID TestManyElements(VOID)
{
    WCHAR Search[1024];
    ULONG Index;

    SetTree(20, 12);
    Search[0] = 0;
    for (Index = 0; Index < 30; Index++)
        Append(wcscat(Search, L"D:\\"), 10, L";");
    wcscat(Search, OnlyDirectory);
    CheckFindInPath(Search, TRUE);
}

static VOID TestPatternDoesNotFit(VOID)
{
    SetTree(MAX_PATH - 1, 12);
    CheckFindInPath(OnlyDirectory, FALSE);
}

static VOID TestFileFits(VOID)
{
    SetTree(200, MAX_PATH - 1 - 201);
    CheckFindInPath(OnlyDirectory, TRUE);
}

static VOID TestFileDoesNotFit(VOID)
{
    SetTree(200, MAX_PATH - 201);
    CheckFindInPath(OnlyDirectory, FALSE);
}

static VOID TestLongRoot(VOID)
{
    WCHAR Root[1024], Buffer[MAX_PATH];
    char RootA[1024], BufferA[MAX_PATH];

    SetTree(20, 12);
    wcscpy(Root, L"C:\\");
    Append(Root, 400, L"");
    Narrow(RootA, Root);
    HOST_CHECK(!SearchTreeForFileW(Root, L"a.pdb", Buffer));
    HOST_CHECK(!EnumDirTreeW(NULL, Root, L"a.pdb", Buffer, NULL, NULL));
    HOST_CHECK(!SearchTreeForFile(RootA, "a.pdb", BufferA));
    HOST_CHECK(!EnumDirTree(NULL, RootA, "a.pdb", BufferA, NULL, NULL));
}

static VOID TestLongRealPath(VOID)
{
    static const GUID Guid;
    struct module Module;
    SYMSRV_INDEX_INFOW Info;
    WCHAR RealPath[1024];
    BOOL Unmatched;

    SetTree(20, 12);
    memset(&Module, 0, sizeof(Module));
    wcscpy(RealPath, L"\\Device\\HarddiskVolume2\\");
    Module.process = &Process;
    Module.real_path = Append(RealPath, 400, L"\\a.dll");
    wcscpy(Module.module.LoadedImageName, L"C:\\a.dll");
    HOST_CHECK(!path_find_symbol_file(&Module, L"a.pdb", TRUE, &Guid, 0, 0, &Info, &Unmatched));
}

static VOID Run(const char *Name, VOID (*Test)(VOID))
{
    int Status;
    pid_t Child;

    fflush(stdout);
    fflush(stderr);
    Child = fork();
    if (Child == 0)
    {
        HostCheckFailures = 0;
        Test();
        fflush(stderr);
        _exit(HostCheckFailures != 0);
    }
    waitpid(Child, &Status, 0);
    HOST_CHECK_MSG(WIFEXITED(Status) && WEXITSTATUS(Status) == 0, "%s ended with 0x%x", Name, Status);
}

int main(void)
{
    Run("directory path over MAX_PATH", TestMakePath);
    Run("last component over MAX_PATH", TestMakePathShort);
    Run("long element", TestLongElement);
    Run("long element before the right one", TestLongElementFirst);
    Run("many elements", TestManyElements);
    Run("search pattern does not fit", TestPatternDoesNotFit);
    Run("file fits exactly", TestFileFits);
    Run("file does not fit", TestFileDoesNotFit);
    Run("long root", TestLongRoot);
    Run("long real path", TestLongRealPath);
    return HOST_CHECK_DONE();
}
