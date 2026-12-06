/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Tests for the $Recycle.Bin item pairs SHFileOperation writes
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "shelltest.h"
#include <sddl.h>
#include <strsafe.h>

#pragma pack(push, 1)
typedef struct _TEST_INFO_V2
{
    ULONGLONG Version;
    ULONGLONG FileSize;
    FILETIME DeletionTime;
    DWORD PathLength;
} TEST_INFO_V2;
#pragma pack(pop)

C_ASSERT(sizeof(TEST_INFO_V2) == 28);

static BOOL GetUserSidString(LPWSTR Sid, SIZE_T cch)
{
    HANDLE hToken;
    BYTE Buffer[256];
    DWORD Length;
    LPWSTR String;
    BOOL Ret = FALSE;

    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &hToken))
        return FALSE;
    if (GetTokenInformation(hToken, TokenUser, Buffer, sizeof(Buffer), &Length) &&
        ConvertSidToStringSidW(((PTOKEN_USER)Buffer)->User.Sid, &String))
    {
        Ret = SUCCEEDED(StringCchCopyW(Sid, cch, String));
        LocalFree(String);
    }
    CloseHandle(hToken);
    return Ret;
}

static BOOL WriteTestFile(LPCWSTR Path, DWORD Size, BYTE Seed)
{
    BYTE Data[4096];
    DWORD Written;
    HANDLE hFile;
    BOOL Ret;

    if (Size > sizeof(Data))
        return FALSE;
    for (DWORD i = 0; i < Size; i++)
        Data[i] = (BYTE)(Seed + i * 7);

    hFile = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (hFile == INVALID_HANDLE_VALUE)
        return FALSE;
    Ret = WriteFile(hFile, Data, Size, &Written, NULL) && Written == Size;
    CloseHandle(hFile);
    return Ret;
}

static BOOL CheckTestFile(LPCWSTR Path, DWORD Size, BYTE Seed)
{
    BYTE Data[4096];
    DWORD Read;
    HANDLE hFile;
    BOOL Ret;

    hFile = CreateFileW(Path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (hFile == INVALID_HANDLE_VALUE)
        return FALSE;
    Ret = ReadFile(hFile, Data, sizeof(Data), &Read, NULL) && Read == Size;
    CloseHandle(hFile);
    for (DWORD i = 0; Ret && i < Size; i++)
        Ret = Data[i] == (BYTE)(Seed + i * 7);
    return Ret;
}

static int RecycleItem(LPCWSTR Path)
{
    WCHAR From[MAX_PATH + 1] = {};
    StringCchCopyW(From, MAX_PATH, Path);
    SHFILEOPSTRUCTW Operation = { NULL, FO_DELETE, From, NULL,
                                  FOF_ALLOWUNDO | FOF_NOCONFIRMATION | FOF_SILENT | FOF_NOERRORUI };
    int Result = SHFileOperationW(&Operation);
    ok(!Operation.fAnyOperationsAborted, "Operation aborted for %ls\n", Path);
    return Result;
}

static BOOL FindInfo(LPCWSTR Folder, LPCWSTR Original, LPWSTR Suffix, SIZE_T cchSuffix,
                     BYTE *Info, DWORD cbInfo, DWORD *pcbRead)
{
    WCHAR Pattern[MAX_PATH], Path[MAX_PATH];
    WIN32_FIND_DATAW FindData;
    HANDLE hFind;
    BOOL Found = FALSE;

    StringCchPrintfW(Pattern, _countof(Pattern), L"%s\\$I*", Folder);
    hFind = FindFirstFileW(Pattern, &FindData);
    if (hFind == INVALID_HANDLE_VALUE)
        return FALSE;
    do
    {
        StringCchPrintfW(Path, _countof(Path), L"%s\\%s", Folder, FindData.cFileName);
        HANDLE hFile = CreateFileW(Path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
        if (hFile == INVALID_HANDLE_VALUE)
            continue;
        DWORD Read = 0;
        BOOL ReadOk = ReadFile(hFile, Info, cbInfo, &Read, NULL);
        CloseHandle(hFile);
        if (!ReadOk || Read < sizeof(TEST_INFO_V2))
            continue;
        TEST_INFO_V2 *Header = (TEST_INFO_V2 *)Info;
        if (Header->Version != 2 || Read < sizeof(*Header) + Header->PathLength * sizeof(WCHAR))
            continue;
        if (_wcsicmp((LPCWSTR)(Header + 1), Original) != 0)
            continue;
        StringCchCopyW(Suffix, cchSuffix, FindData.cFileName + 2);
        *pcbRead = Read;
        Found = TRUE;
    } while (!Found && FindNextFileW(hFind, &FindData));
    FindClose(hFind);
    return Found;
}

static void CheckItem(LPCWSTR Folder, LPCWSTR Original, ULONGLONG ExpectedSize,
                      const FILETIME *Before, const FILETIME *After, BOOL IsDirectory,
                      LPWSTR DataPath, SIZE_T cchDataPath, LPWSTR InfoPath, SIZE_T cchInfoPath)
{
    BYTE Info[sizeof(TEST_INFO_V2) + MAX_PATH * sizeof(WCHAR)];
    WCHAR Suffix[MAX_PATH];
    DWORD cbInfo = 0;

    DataPath[0] = InfoPath[0] = UNICODE_NULL;
    BOOL Found = FindInfo(Folder, Original, Suffix, _countof(Suffix), Info, sizeof(Info), &cbInfo);
    ok(Found, "No $I record names %ls\n", Original);
    if (!Found)
        return;

    TEST_INFO_V2 *Header = (TEST_INFO_V2 *)Info;
    DWORD PathLength = (DWORD)wcslen(Original) + 1;
    ok(Header->FileSize == ExpectedSize, "FileSize %I64u, expected %I64u\n", Header->FileSize, ExpectedSize);
    ok(Header->PathLength == PathLength, "PathLength %lu, expected %lu\n", Header->PathLength, PathLength);
    ok(cbInfo == sizeof(*Header) + PathLength * sizeof(WCHAR), "Record size %lu\n", cbInfo);
    ok(CompareFileTime(&Header->DeletionTime, Before) >= 0, "Deletion time before the operation\n");
    ok(CompareFileTime(&Header->DeletionTime, After) <= 0, "Deletion time after the operation\n");

    LPCWSTR Extension = PathFindExtensionW(PathFindFileNameW(Original));
    ok(wcslen(Suffix) == 6 + wcslen(Extension), "Suffix %ls\n", Suffix);
    ok(_wcsicmp(Suffix + 6, Extension) == 0, "Suffix %ls keeps no extension %ls\n", Suffix, Extension);
    BOOL Alphanumeric = TRUE;
    for (int i = 0; i < 6; i++)
        Alphanumeric = Alphanumeric && ((Suffix[i] >= L'A' && Suffix[i] <= L'Z') || (Suffix[i] >= L'0' && Suffix[i] <= L'9'));
    ok(Alphanumeric, "Suffix %ls is not six upper-case letters or digits\n", Suffix);

    StringCchPrintfW(InfoPath, cchInfoPath, L"%s\\$I%s", Folder, Suffix);
    StringCchPrintfW(DataPath, cchDataPath, L"%s\\$R%s", Folder, Suffix);
    DWORD Attributes = GetFileAttributesW(DataPath);
    ok(Attributes != INVALID_FILE_ATTRIBUTES, "No $R item %ls\n", DataPath);
    if (Attributes != INVALID_FILE_ATTRIBUTES)
        ok(!!(Attributes & FILE_ATTRIBUTE_DIRECTORY) == !!IsDirectory, "Attributes 0x%lx\n", Attributes);
}

static ULONGLONG QueryItemCount(LPCWSTR Root, ULONGLONG *pSize)
{
    SHQUERYRBINFO Info = { sizeof(Info) };
    HRESULT hr = SHQueryRecycleBinW(Root, &Info);
    ok_hr(hr, S_OK);
    *pSize = Info.i64Size;
    return Info.i64NumItems;
}

START_TEST(RecycleBin)
{
    WCHAR Temp[MAX_PATH], Root[4], Sid[256], Folder[MAX_PATH], BinRoot[MAX_PATH];
    WCHAR File[MAX_PATH], Dir[MAX_PATH], Child[MAX_PATH];
    WCHAR DataPath[MAX_PATH], InfoPath[MAX_PATH];
    FILETIME Before, After;
    ULONGLONG Count0, Count1, Count2, Size0, Size1, Size2;

    if (!GetTempPathW(_countof(Temp), Temp) || !GetUserSidString(Sid, _countof(Sid)))
    {
        skip("No temporary directory or user SID\n");
        return;
    }
    StringCchPrintfW(Root, _countof(Root), L"%c:\\", Temp[0]);
    if (GetDriveTypeW(Root) != DRIVE_FIXED)
    {
        skip("%ls is not a fixed drive\n", Root);
        return;
    }
    StringCchPrintfW(BinRoot, _countof(BinRoot), L"%s$Recycle.Bin", Root);
    StringCchPrintfW(Folder, _countof(Folder), L"%s\\%s", BinRoot, Sid);
    StringCchPrintfW(File, _countof(File), L"%srbtest_%lu.txt", Temp, GetCurrentProcessId());
    StringCchPrintfW(Dir, _countof(Dir), L"%srbtest_%lu.d", Temp, GetCurrentProcessId());

    Count0 = QueryItemCount(Root, &Size0);

    ok(WriteTestFile(File, 1234, 0x31), "Cannot create %ls\n", File);
    GetSystemTimeAsFileTime(&Before);
    ok_int(RecycleItem(File), 0);
    GetSystemTimeAsFileTime(&After);
    ok(GetFileAttributesW(File) == INVALID_FILE_ATTRIBUTES, "%ls still exists\n", File);

    DWORD Attributes = GetFileAttributesW(BinRoot);
    ok(Attributes != INVALID_FILE_ATTRIBUTES, "No %ls\n", BinRoot);
    ok((Attributes & (FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM)) == (FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM),
       "%ls attributes 0x%lx\n", BinRoot, Attributes);
    Attributes = GetFileAttributesW(Folder);
    ok(Attributes != INVALID_FILE_ATTRIBUTES && (Attributes & FILE_ATTRIBUTE_DIRECTORY), "No folder %ls\n", Folder);

    CheckItem(Folder, File, 1234, &Before, &After, FALSE, DataPath, _countof(DataPath), InfoPath, _countof(InfoPath));
    if (DataPath[0])
        ok(CheckTestFile(DataPath, 1234, 0x31), "%ls does not hold the deleted data\n", DataPath);

    Count1 = QueryItemCount(Root, &Size1);
    ok(Count1 == Count0 + 1, "Item count %I64u, expected %I64u\n", Count1, Count0 + 1);
    ok(Size1 >= Size0 + 1234, "Size %I64u after %I64u\n", Size1, Size0);

    if (DataPath[0])
        ok(DeleteFileW(DataPath), "Cannot delete %ls (%lu)\n", DataPath, GetLastError());
    if (InfoPath[0])
        ok(DeleteFileW(InfoPath), "Cannot delete %ls (%lu)\n", InfoPath, GetLastError());
    Count2 = QueryItemCount(Root, &Size2);
    ok(Count2 == Count0, "Item count %I64u after removing the pair, expected %I64u\n", Count2, Count0);

    ok(CreateDirectoryW(Dir, NULL), "Cannot create %ls\n", Dir);
    StringCchPrintfW(Child, _countof(Child), L"%s\\a.bin", Dir);
    ok(WriteTestFile(Child, 100, 1), "Cannot create %ls\n", Child);
    StringCchPrintfW(Child, _countof(Child), L"%s\\b.bin", Dir);
    ok(WriteTestFile(Child, 200, 2), "Cannot create %ls\n", Child);
    GetSystemTimeAsFileTime(&Before);
    ok_int(RecycleItem(Dir), 0);
    GetSystemTimeAsFileTime(&After);
    ok(GetFileAttributesW(Dir) == INVALID_FILE_ATTRIBUTES, "%ls still exists\n", Dir);

    CheckItem(Folder, Dir, 300, &Before, &After, TRUE, DataPath, _countof(DataPath), InfoPath, _countof(InfoPath));
    if (DataPath[0])
    {
        StringCchPrintfW(Child, _countof(Child), L"%s\\b.bin", DataPath);
        ok(CheckTestFile(Child, 200, 2), "%ls does not hold the deleted data\n", Child);
        DeleteFileW(Child);
        StringCchPrintfW(Child, _countof(Child), L"%s\\a.bin", DataPath);
        DeleteFileW(Child);
        ok(RemoveDirectoryW(DataPath), "Cannot remove %ls (%lu)\n", DataPath, GetLastError());
    }
    if (InfoPath[0])
        ok(DeleteFileW(InfoPath), "Cannot delete %ls (%lu)\n", InfoPath, GetLastError());
}

struct ConflictPrompt
{
    HWND Check, Skip;
};

struct ConflictObserver
{
    HANDLE Done;
    HWND LastPrompt;
    UINT Prompts;
    UINT ApplyToAll;
};

static BOOL CALLBACK FindConflictButton(HWND window, LPARAM parameter)
{
    auto prompt = reinterpret_cast<ConflictPrompt *>(parameter);
    WCHAR name[128], type[16];
    if (!IsWindowVisible(window) || !GetClassNameW(window, type, _countof(type)) ||
        wcscmp(type, L"Button") || !GetWindowTextW(window, name, _countof(name)))
        return TRUE;
    if (wcsstr(name, L"conflicts"))
        prompt->Check = window;
    if (GetDlgCtrlID(window) == IDNO || !_wcsicmp(name, L"&Skip") || !_wcsicmp(name, L"Skip"))
        prompt->Skip = window;
    return TRUE;
}

static BOOL CALLBACK AnswerConflict(HWND window, LPARAM parameter)
{
    auto observer = reinterpret_cast<ConflictObserver *>(parameter);
    DWORD pid;
    GetWindowThreadProcessId(window, &pid);
    WCHAR type[16];
    if (pid != GetCurrentProcessId() || !IsWindowVisible(window) || window == observer->LastPrompt ||
        !GetClassNameW(window, type, _countof(type)) || wcscmp(type, L"#32770"))
        return TRUE;

    ConflictPrompt prompt = {};
    EnumChildWindows(window, FindConflictButton, reinterpret_cast<LPARAM>(&prompt));
    if (!prompt.Skip)
        return TRUE;
    observer->LastPrompt = window;
    ++observer->Prompts;
    if (prompt.Check && SendMessageTimeoutW(prompt.Check, BM_CLICK, 0, 0, SMTO_ABORTIFHUNG, 1000, NULL))
        ++observer->ApplyToAll;
    SendMessageTimeoutW(prompt.Skip, BM_CLICK, 0, 0, SMTO_ABORTIFHUNG, 1000, NULL);
    return TRUE;
}

static DWORD WINAPI ObserveCopyConflicts(void *parameter)
{
    auto observer = static_cast<ConflictObserver *>(parameter);
    while (WaitForSingleObject(observer->Done, 50) == WAIT_TIMEOUT)
        EnumDesktopWindows(GetThreadDesktop(GetCurrentThreadId()), AnswerConflict, reinterpret_cast<LPARAM>(observer));
    return 0;
}

static void CheckQueuedCopyConflicts(PCWSTR root)
{
    CComPtr<IShellItem> folder;
    CComPtr<IFileOperation> operation;
    HRESULT hr = SHCreateItemFromParsingName(root, NULL, IID_IShellItem, reinterpret_cast<void **>(&folder));
    ok_hex(hr, S_OK);
    if (FAILED(hr)) return;
    hr = CoCreateInstance(CLSID_FileOperation, NULL, CLSCTX_INPROC_SERVER, IID_IFileOperation, reinterpret_cast<void **>(&operation));
    ok_hex(hr, S_OK);
    if (FAILED(hr)) return;

    WCHAR source[3][MAX_PATH] = {}, target[3][MAX_PATH] = {};
    hr = operation->SetOperationFlags(FOF_SILENT | FOF_NOERRORUI);
    for (UINT i = 0; i < _countof(source) && SUCCEEDED(hr); ++i)
    {
        WCHAR name[16];
        StringCchPrintfW(name, _countof(name), L"to%u.txt", i);
        hr = StringCchPrintfW(source[i], _countof(source[i]), L"%s\\from%u.txt", root, i);
        if (SUCCEEDED(hr))
            hr = StringCchPrintfW(target[i], _countof(target[i]), L"%s\\%s", root, name);
        if (FAILED(hr)) break;
        if (!WriteTestFile(source[i], 1, (BYTE)('a' + i)) ||
            (i < 2 && !WriteTestFile(target[i], 1, (BYTE)('A' + i))))
        {
            hr = E_FAIL;
            break;
        }

        CComPtr<IShellItem> item;
        hr = SHCreateItemFromParsingName(source[i], NULL, IID_IShellItem, reinterpret_cast<void **>(&item));
        if (SUCCEEDED(hr))
            hr = operation->CopyItem(item, folder, name, NULL);
    }
    ok_hex(hr, S_OK);
    if (SUCCEEDED(hr))
    {
        ConflictObserver observer = { CreateEventW(NULL, TRUE, FALSE, NULL) };
        HANDLE thread = observer.Done ? CreateThread(NULL, 0, ObserveCopyConflicts, &observer, 0, NULL) : NULL;
        ok(thread != NULL, "Could not start the conflict dialog observer\n");
        if (thread)
        {
            hr = operation->PerformOperations();
            SetEvent(observer.Done);
            WaitForSingleObject(thread, INFINITE);
            CloseHandle(thread);
            ok_hex(hr, S_OK);
            BOOL aborted = FALSE;
            hr = operation->GetAnyOperationsAborted(&aborted);
            ok(hr == S_OK && aborted, "GetAnyOperationsAborted returned %#lx, %d\n", hr, aborted);
            ok(observer.Prompts == 1 && observer.ApplyToAll == 1,
               "Saw %u conflict prompts, with %u batch choices\n", observer.Prompts, observer.ApplyToAll);
            for (UINT i = 0; i < _countof(source); ++i)
            {
                ok(CheckTestFile(source[i], 1, (BYTE)('a' + i)), "Source %u changed\n", i);
                ok(CheckTestFile(target[i], 1, (BYTE)((i < 2 ? 'A' : 'a') + i)), "Unexpected target %u\n", i);
            }
        }
        if (observer.Done) CloseHandle(observer.Done);
    }
    for (UINT i = 0; i < _countof(source); ++i)
    {
        if (source[i][0]) DeleteFileW(source[i]);
        if (target[i][0]) DeleteFileW(target[i]);
    }
}

static void RemoveTestTree(PCWSTR Root)
{
    WCHAR From[MAX_PATH + 1] = {};
    SHFILEOPSTRUCTW Operation = {};

    StringCchCopyW(From, _countof(From) - 1, Root);
    Operation.wFunc = FO_DELETE;
    Operation.pFrom = From;
    Operation.fFlags = FOF_NOCONFIRMATION | FOF_SILENT | FOF_NOERRORUI;
    SHFileOperationW(&Operation);
}

static void CheckFolderMergeConflicts(PCWSTR root)
{
    WCHAR source[MAX_PATH] = {}, destination[MAX_PATH] = {}, sourceTree[MAX_PATH] = {}, destinationTree[MAX_PATH] = {};
    WCHAR sourceSub[MAX_PATH] = {}, destinationSub[MAX_PATH] = {}, sourceA[MAX_PATH] = {}, destinationA[MAX_PATH] = {};
    WCHAR sourceB[MAX_PATH] = {}, destinationB[MAX_PATH] = {}, sourceC[MAX_PATH] = {}, destinationC[MAX_PATH] = {};
    CComPtr<IShellItem> sourceItem, destinationFolder;
    CComPtr<IFileOperation> operation;
    HRESULT hr;

    ok(SUCCEEDED(StringCchPrintfW(source, _countof(source), L"%s\\src", root)) &&
       SUCCEEDED(StringCchPrintfW(destination, _countof(destination), L"%s\\dst", root)) &&
       SUCCEEDED(StringCchPrintfW(sourceTree, _countof(sourceTree), L"%s\\Tree", source)) &&
       SUCCEEDED(StringCchPrintfW(destinationTree, _countof(destinationTree), L"%s\\Tree", destination)) &&
       SUCCEEDED(StringCchPrintfW(sourceSub, _countof(sourceSub), L"%s\\Sub", sourceTree)) &&
       SUCCEEDED(StringCchPrintfW(destinationSub, _countof(destinationSub), L"%s\\Sub", destinationTree)) &&
       SUCCEEDED(StringCchPrintfW(sourceA, _countof(sourceA), L"%s\\a.txt", sourceTree)) &&
       SUCCEEDED(StringCchPrintfW(destinationA, _countof(destinationA), L"%s\\a.txt", destinationTree)) &&
       SUCCEEDED(StringCchPrintfW(sourceB, _countof(sourceB), L"%s\\b.txt", sourceSub)) &&
       SUCCEEDED(StringCchPrintfW(destinationB, _countof(destinationB), L"%s\\b.txt", destinationSub)) &&
       SUCCEEDED(StringCchPrintfW(sourceC, _countof(sourceC), L"%s\\c.txt", sourceSub)) &&
       SUCCEEDED(StringCchPrintfW(destinationC, _countof(destinationC), L"%s\\c.txt", destinationSub)),
       "The temporary path is too long\n");
    BOOL built = CreateDirectoryW(source, NULL) && CreateDirectoryW(destination, NULL) &&
                 CreateDirectoryW(sourceTree, NULL) && CreateDirectoryW(destinationTree, NULL) &&
                 CreateDirectoryW(sourceSub, NULL) && CreateDirectoryW(destinationSub, NULL) &&
                 WriteTestFile(sourceA, 1, 'a') && WriteTestFile(destinationA, 1, 'A') &&
                 WriteTestFile(sourceB, 1, 'b') && WriteTestFile(destinationB, 1, 'B') &&
                 WriteTestFile(sourceC, 1, 'c');
    ok(built, "Could not create the folder merge tree\n");
    if (!built)
        return;

    hr = SHCreateItemFromParsingName(sourceTree, NULL, IID_IShellItem, reinterpret_cast<void **>(&sourceItem));
    ok_hex(hr, S_OK);
    if (SUCCEEDED(hr))
        hr = SHCreateItemFromParsingName(destination, NULL, IID_IShellItem, reinterpret_cast<void **>(&destinationFolder));
    if (SUCCEEDED(hr))
        hr = CoCreateInstance(CLSID_FileOperation, NULL, CLSCTX_INPROC_SERVER, IID_IFileOperation, reinterpret_cast<void **>(&operation));
    if (SUCCEEDED(hr))
        hr = operation->SetOperationFlags(FOF_SILENT | FOF_NOERRORUI);
    if (SUCCEEDED(hr))
        hr = operation->CopyItem(sourceItem, destinationFolder, L"Tree", NULL);
    ok_hex(hr, S_OK);
    if (SUCCEEDED(hr))
    {
        ConflictObserver observer = { CreateEventW(NULL, TRUE, FALSE, NULL) };
        HANDLE thread = observer.Done ? CreateThread(NULL, 0, ObserveCopyConflicts, &observer, 0, NULL) : NULL;
        ok(thread != NULL, "Could not start the conflict dialog observer\n");
        if (thread)
        {
            hr = operation->PerformOperations();
            SetEvent(observer.Done);
            WaitForSingleObject(thread, INFINITE);
            CloseHandle(thread);
            ok_hex(hr, S_OK);
            BOOL aborted = FALSE;
            hr = operation->GetAnyOperationsAborted(&aborted);
            ok(hr == S_OK && aborted, "GetAnyOperationsAborted returned %#lx, %d\n", hr, aborted);
            ok(observer.Prompts == 1 && observer.ApplyToAll == 1,
               "Saw %u conflict prompts, with %u batch choices\n", observer.Prompts, observer.ApplyToAll);
            ok(CheckTestFile(sourceA, 1, 'a') && CheckTestFile(sourceB, 1, 'b') && CheckTestFile(sourceC, 1, 'c'),
               "A source file changed\n");
            ok(CheckTestFile(destinationA, 1, 'A') && CheckTestFile(destinationB, 1, 'B'),
               "A conflicting destination file was replaced\n");
            ok(CheckTestFile(destinationC, 1, 'c'), "The non-conflicting file was not copied\n");
        }
        if (observer.Done) CloseHandle(observer.Done);
    }
}

START_TEST(FolderMergeConflicts)
{
    if (!winetest_interactive || PRIMARYLANGID(GetUserDefaultUILanguage()) != LANG_ENGLISH)
    {
        skip("Requires an English interactive file-conflict dialog\n");
        return;
    }
    HRESULT hr = OleInitialize(NULL);
    ok(SUCCEEDED(hr), "OleInitialize returned %#lx\n", hr);
    if (FAILED(hr)) return;
    WCHAR temp[MAX_PATH], root[MAX_PATH], name[40];
    GUID guid;
    DWORD length = GetTempPathW(_countof(temp), temp);
    BOOL created = length && length < _countof(temp) && SUCCEEDED(CoCreateGuid(&guid)) &&
                   StringFromGUID2(guid, name, _countof(name)) && PathCombineW(root, temp, name) &&
                   CreateDirectoryW(root, NULL);
    ok(created, "Could not create the temporary directory\n");
    if (created)
    {
        CheckFolderMergeConflicts(root);
        RemoveTestTree(root);
        ok(!PathFileExistsW(root), "Could not remove the temporary directory\n");
    }
    OleUninitialize();
}

START_TEST(QueuedCopyConflicts)
{
    if (!winetest_interactive || PRIMARYLANGID(GetUserDefaultUILanguage()) != LANG_ENGLISH)
    {
        skip("Requires an English interactive file-conflict dialog\n");
        return;
    }
    HRESULT hr = OleInitialize(NULL);
    ok(SUCCEEDED(hr), "OleInitialize returned %#lx\n", hr);
    if (FAILED(hr)) return;
    WCHAR temp[MAX_PATH], root[MAX_PATH], name[40];
    GUID guid;
    DWORD length = GetTempPathW(_countof(temp), temp);
    BOOL created = length && length < _countof(temp) && SUCCEEDED(CoCreateGuid(&guid)) &&
                   StringFromGUID2(guid, name, _countof(name)) && PathCombineW(root, temp, name) &&
                   CreateDirectoryW(root, NULL);
    ok(created, "Could not create the temporary directory\n");
    if (created)
    {
        CheckQueuedCopyConflicts(root);
        ok(RemoveDirectoryW(root), "Could not remove the temporary directory\n");
    }
    OleUninitialize();
}
