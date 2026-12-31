/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A file association query keeps no registry key or memory, whatever fails
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define HOST_OWN_HEAP
#include "hostshell.h"
#include "dll/win32/windows.storage/CQueryAssociations.cpp"
#include <hostwinreg.h>

typedef CComObjectNoLock<CQueryAssociations> CQuery;

static ULONG Allocations, FailAt;
static LONG Blocks;
static BOOL ExpandedToNull;
static LONG ProgIdError;

extern "C"
{
HANDLE WINAPI GetProcessHeap(void) { return (HANDLE)1; }

LPVOID WINAPI HeapAlloc(HANDLE, DWORD Flags, SIZE_T Size)
{
    if (++Allocations == FailAt)
        return NULL;
    Blocks++;
    return Flags & HEAP_ZERO_MEMORY ? calloc(1, Size) : malloc(Size);
}

BOOL WINAPI HeapFree(HANDLE, DWORD, LPVOID Memory)
{
    if (Memory)
        Blocks--;
    free(Memory);
    return TRUE;
}

DWORD WINAPI SHQueryValueExW(HKEY Key, LPCWSTR Name, LPDWORD Reserved, LPDWORD Type, LPVOID Data, LPDWORD Size)
{
    return RegQueryValueExW(Key, Name, Reserved, Type, (LPBYTE)Data, Size);
}

DWORD WINAPI ExpandEnvironmentStringsW(LPCWSTR Text, LPWSTR Buffer, DWORD Capacity)
{
    DWORD Length = lstrlenW(Text) + 1;

    if (!Buffer && Capacity)
        ExpandedToNull = TRUE;
    else if (Capacity >= Length)
        lstrcpyW(Buffer, Text);
    return Length;
}

DWORD WINAPI SearchPathW(LPCWSTR, LPCWSTR File, LPCWSTR, DWORD Capacity, LPWSTR Path, LPWSTR *)
{
    if (lstrcmpiW(File, L"reader.exe") && lstrcmpiW(File, L"C:\\Some Files\\reader.exe"))
        return 0;
    HOST_CHECK(Capacity > (DWORD)lstrlenW(File));
    lstrcpyW(Path, File);
    return lstrlenW(Path);
}

LPWSTR WINAPI StrChrW(LPCWSTR Text, WCHAR Character) { return (LPWSTR)wcschr(Text, Character); }
LPWSTR WINAPI PathFindExtensionW(LPCWSTR Path)
{
    LPCWSTR Dot = wcsrchr(Path, '.');

    return (LPWSTR)(Dot ? Dot : Path + lstrlenW(Path));
}
LPWSTR WINAPI PathFindFileNameW(LPCWSTR Path)
{
    LPCWSTR Slash = wcsrchr(Path, '\\');

    return (LPWSTR)(Slash ? Slash + 1 : Path);
}
}

BOOL HCR_GetUserChoiceProgIdW(LPCWSTR, LPWSTR, DWORD) { return FALSE; }
BOOL HCR_GetUrlUserChoiceProgIdW(LPCWSTR, LPWSTR, DWORD) { return FALSE; }

static LONG FailProgId(PCSTR Call, HOST_REG_KEY *Key, PCWSTR)
{
    return !strcmp(Call, "query") && !lstrcmpiW(Key->Name, L"ProgID") ? ProgIdError : ERROR_SUCCESS;
}

static BOOL Names(HKEY Key, PCWSTR Name)
{
    return Key && !lstrcmpiW(HostRegHandle(Key)->Key->Name, Name);
}

static void CheckLifetime(void)
{
    HKEY Caller;

    HostRegSetString(HKEY_CLASSES_ROOT, L".test", NULL, L"Test.Reader");
    HostRegSet(HKEY_CLASSES_ROOT, L"Test.Reader", L"EditFlags", REG_DWORD, &Allocations, sizeof(DWORD));
    HostRegSet(HKEY_CLASSES_ROOT, L".missing", L"PerceivedType", REG_DWORD, &Allocations, sizeof(DWORD));
    {
        CQuery Query;

        HOST_CHECK(Query.Init(0, L"Test.Reader", NULL, NULL) == S_OK);
        HOST_CHECK(HostRegHandles == 1 && Query.hkeySource == Query.hkeyProgID);
        HOST_CHECK(Query.Init(0, L".test", NULL, NULL) == S_OK);
        HOST_CHECK(HostRegHandles == 2 && Names(Query.hkeySource, L".test") && Names(Query.hkeyProgID, L"Test.Reader"));
        HOST_CHECK(Query.Init(0, L"C:\\Folder\\Book.test", NULL, NULL) == S_OK);
        HOST_CHECK(HostRegHandles == 2 && Names(Query.hkeyProgID, L"Test.Reader"));
        HOST_CHECK(Blocks == 0);
    }
    HOST_CHECK(HostRegHandles == 0);

    HOST_CHECK(RegOpenKeyExW(HKEY_CLASSES_ROOT, L"Test.Reader", 0, KEY_READ, &Caller) == ERROR_SUCCESS);
    {
        CQuery Query;

        HOST_CHECK(Query.Init(0, NULL, Caller, NULL) == S_OK);
        HOST_CHECK(HostRegHandles == 2 && Query.hkeySource != Caller && Names(Query.hkeySource, L"Test.Reader"));
    }
    HOST_CHECK(HostRegHandles == 1);
    RegCloseKey(Caller);

    {
        CQuery Query;

        HOST_CHECK(Query.Init(0, L".missing", NULL, NULL) == S_OK);
        HOST_CHECK(HostRegHandles == 1 && !Query.hkeyProgID);
        HOST_CHECK(Query.Init(0, L".none", NULL, NULL) == S_OK);
        HOST_CHECK(HostRegHandles == 0 && !Query.hkeySource && !Query.hkeyProgID);
        HOST_CHECK(Query.Init(ASSOCF_INIT_BYEXENAME, L"C:\\none.exe", NULL, NULL) == S_OK);
        HOST_CHECK(HostRegHandles == 0);
        HOST_CHECK(Query.Init(0, NULL, NULL, NULL) == E_INVALIDARG);
    }
    HOST_CHECK(HostRegHandles == 0);
}

#define CLASS_NAME L"{00000000-0000-0000-0000-000000000001}"

static void CheckClass(BOOL HaveKey, LONG Error, ULONG FailedAllocation, BOOL Resolved)
{
    CQuery Query;

    HostRegClear();
    HostRegSetString(HKEY_CLASSES_ROOT, CLASS_NAME, NULL, L"A class");
    HostRegSetString(HKEY_CLASSES_ROOT, L"Test.Reader", NULL, L"A reader");
    if (HaveKey)
        HostRegSetString(HKEY_CLASSES_ROOT, CLASS_NAME L"\\ProgID", NULL, L"Test.Reader");
    HostRegHook = FailProgId;
    ProgIdError = Error;
    Allocations = 0;
    FailAt = FailedAllocation;

    HOST_CHECK(Query.Init(0, CLASS_NAME, NULL, NULL) == S_OK);
    HOST_CHECK_MSG(HostRegHandles == (Resolved ? 2 : 1), "%d keys open", HostRegHandles);
    HOST_CHECK(Names(Query.hkeySource, CLASS_NAME));
    HOST_CHECK(Resolved ? Names(Query.hkeyProgID, L"Test.Reader") : !Query.hkeyProgID);
    HOST_CHECK(Blocks == 0);
    HOST_CHECK(Query.Init(0, L"", NULL, NULL) == E_INVALIDARG);
    HOST_CHECK(HostRegHandles == 0);
    HostRegHook = NULL;
    FailAt = 0;
}

static void CheckProgId(void)
{
    CheckClass(FALSE, ERROR_SUCCESS, 0, FALSE);
    CheckClass(TRUE, ERROR_ACCESS_DENIED, 0, FALSE);
    CheckClass(TRUE, ERROR_SUCCESS, 1, FALSE);
    CheckClass(TRUE, ERROR_SUCCESS, 0, TRUE);
}

static void CheckExecutable(PCWSTR Command, HRESULT Expected, PCWSTR ExpectedPath)
{
    WCHAR Path[MAX_PATH];
    DWORD Length;
    HRESULT Result;
    CQuery Query;
    ULONG Fail;

    HostRegClear();
    HostRegSetString(HKEY_CLASSES_ROOT, L"Test.Reader\\shell\\open\\command", NULL, Command);
    HOST_CHECK(Query.Init(0, L"Test.Reader", NULL, NULL) == S_OK);
    for (Fail = 0; Fail <= 2; Fail++)
    {
        lstrcpyW(Path, L"untouched");
        Length = MAX_PATH;
        Allocations = 0;
        FailAt = Fail;
        Result = Query.GetExecutable(NULL, Path, MAX_PATH, &Length);
        FailAt = 0;
        HOST_CHECK(Allocations == (Fail ? Fail : 2));
        HOST_CHECK_MSG(Result == (Fail ? E_OUTOFMEMORY : Expected), "allocation %u: 0x%08X", Fail, Result);
        HOST_CHECK(!lstrcmpW(Path, Fail || FAILED(Expected) ? L"untouched" : ExpectedPath));
        HOST_CHECK(Length == (Fail ? MAX_PATH : FAILED(Expected) ? 0 : (DWORD)lstrlenW(ExpectedPath)));
        HOST_CHECK(!ExpandedToNull);
        HOST_CHECK(Blocks == 0);
        HOST_CHECK(HostRegHandles == 1);
    }

    Length = MAX_PATH;
    Result = Query.GetString(0, ASSOCSTR_EXECUTABLE, NULL, Path, &Length);
    HOST_CHECK(Result == Expected);
    HOST_CHECK(FAILED(Expected) || (!lstrcmpW(Path, ExpectedPath) && Length == (DWORD)lstrlenW(ExpectedPath) + 1));
    HOST_CHECK(Blocks == 0);
}

static void CheckCommand(void)
{
    CheckExecutable(L"\"reader.exe\" %1", S_OK, L"reader.exe");
    CheckExecutable(L"reader.exe %1", S_OK, L"reader.exe");
    CheckExecutable(L"C:\\Some Files\\reader.exe %1", S_OK, L"C:\\Some Files\\reader.exe");
    CheckExecutable(L"%1 %*", S_OK, L"%1");
    CheckExecutable(L"other.exe %1", HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND), NULL);
}

int main(int argc, char **argv)
{
    if (argc < 2 || !strcmp(argv[1], "lifetime"))
        CheckLifetime();
    if (argc < 2 || !strcmp(argv[1], "progid"))
        CheckProgId();
    if (argc < 2 || !strcmp(argv[1], "command"))
        CheckCommand();
    return HOST_CHECK_DONE();
}
