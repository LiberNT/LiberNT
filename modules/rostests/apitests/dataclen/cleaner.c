/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Test the data driven disk cleanup handler
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#define CONST_VTABLE
#include <apitest.h>
#include <winreg.h>
#include <objbase.h>
#include <oaidl.h>
#include <emptyvc.h>
#include <strsafe.h>

#define DDEVCF_DOSUBDIRS           0x00000001
#define DDEVCF_REMOVEAFTERCLEAN    0x00000002
#define DDEVCF_REMOVEREADONLY      0x00000004
#define DDEVCF_REMOVESYSTEM        0x00000008
#define DDEVCF_REMOVEHIDDEN        0x00000010
#define DDEVCF_DONTSHOWIFZERO      0x00000020
#define DDEVCF_REMOVEDIRS          0x00000040
#define DDEVCF_RUNIFOUTOFDISKSPACE 0x00000080
#define DDEVCF_REMOVEPARENTDIR     0x00000100

#define TEST_KEY L"Software\\LiberNT_dataclen_apitest"

static const CLSID CLSID_Cleaner = {0xC0E13E61, 0x0CC6, 0x11D1, {0xBB, 0xB6, 0x00, 0x60, 0x97, 0x8B, 0x2A, 0xE6}};
static const IID IID_Cache = {0x8FCE5227, 0x04DA, 0x11D1, {0xA0, 0x04, 0x00, 0x80, 0x5F, 0x8A, 0xBE, 0x06}};
static const IID IID_Cache2 = {0x02B7E3BA, 0x4DB3, 0x11D2, {0xB2, 0xD9, 0x00, 0xC0, 0x4F, 0x8E, 0xEC, 0x8C}};

static WCHAR Root[MAX_PATH], Volume[4];
static HKEY Key;
static LONG Scans, Purges, ScanLast, PurgeLast;
static DWORDLONG LastFreed, LastLeft;
static HRESULT CallbackResult;

static HRESULT STDMETHODCALLTYPE Callback_QueryInterface(IEmptyVolumeCacheCallBack *This, REFIID Iid, void **Object)
{
    *Object = This;
    return S_OK;
}

static ULONG STDMETHODCALLTYPE Callback_AddRef(IEmptyVolumeCacheCallBack *This)
{
    return 2;
}

static ULONG STDMETHODCALLTYPE Callback_Release(IEmptyVolumeCacheCallBack *This)
{
    return 1;
}

static HRESULT STDMETHODCALLTYPE
Callback_ScanProgress(IEmptyVolumeCacheCallBack *This, DWORDLONG Used, DWORD Flags, LPCWSTR Status)
{
    Scans++;
    if (Flags & EVCCBF_LASTNOTIFICATION)
        ScanLast++;
    return CallbackResult;
}

static HRESULT STDMETHODCALLTYPE
Callback_PurgeProgress(IEmptyVolumeCacheCallBack *This, DWORDLONG Freed, DWORDLONG Left, DWORD Flags, LPCWSTR Status)
{
    Purges++;
    LastFreed = Freed;
    LastLeft = Left;
    if (Flags & EVCCBF_LASTNOTIFICATION)
        PurgeLast++;
    return CallbackResult;
}

static const IEmptyVolumeCacheCallBackVtbl CallbackVtbl =
{
    Callback_QueryInterface, Callback_AddRef, Callback_Release, Callback_ScanProgress, Callback_PurgeProgress
};
static IEmptyVolumeCacheCallBack Callback = { (IEmptyVolumeCacheCallBackVtbl *)&CallbackVtbl };

static void MakePath(WCHAR *Path, PCWSTR Name)
{
    StringCchPrintfW(Path, MAX_PATH, L"%s\\%s", Root, Name);
}

static BOOL Exists(PCWSTR Name)
{
    WCHAR Path[MAX_PATH];

    MakePath(Path, Name);
    return GetFileAttributesW(Path) != INVALID_FILE_ATTRIBUTES;
}

static void MakeFile(PCWSTR Name, DWORD Size, DWORD Attributes, UINT DaysOld)
{
    static const BYTE Zero[1024];
    WCHAR Path[MAX_PATH];
    ULARGE_INTEGER Time;
    FILETIME Old;
    HANDLE File;
    DWORD Done;

    MakePath(Path, Name);
    File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    ok(File != INVALID_HANDLE_VALUE, "%ls: error %lu\n", Name, GetLastError());
    for (; Size; Size -= Done)
        if (!WriteFile(File, Zero, min(Size, sizeof(Zero)), &Done, NULL) || !Done)
            break;
    GetSystemTimeAsFileTime(&Old);
    Time.LowPart = Old.dwLowDateTime;
    Time.HighPart = Old.dwHighDateTime;
    Time.QuadPart -= DaysOld * 864000000000ULL;
    Old.dwLowDateTime = Time.LowPart;
    Old.dwHighDateTime = Time.HighPart;
    SetFileTime(File, &Old, &Old, &Old);
    CloseHandle(File);
    if (Attributes)
        SetFileAttributesW(Path, Attributes);
}

static void MakeDir(PCWSTR Name)
{
    WCHAR Path[MAX_PATH];

    MakePath(Path, Name);
    ok(CreateDirectoryW(Path, NULL), "%ls: error %lu\n", Name, GetLastError());
}

static void RemoveTree(PCWSTR Path)
{
    WCHAR Child[MAX_PATH];
    WIN32_FIND_DATAW Data;
    HANDLE Find;

    StringCchPrintfW(Child, _countof(Child), L"%s\\*", Path);
    Find = FindFirstFileW(Child, &Data);
    if (Find != INVALID_HANDLE_VALUE)
    {
        do
        {
            if (!wcscmp(Data.cFileName, L".") || !wcscmp(Data.cFileName, L".."))
                continue;
            StringCchPrintfW(Child, _countof(Child), L"%s\\%s", Path, Data.cFileName);
            SetFileAttributesW(Child, FILE_ATTRIBUTE_NORMAL);
            if (Data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
                RemoveTree(Child);
            else
                DeleteFileW(Child);
        } while (FindNextFileW(Find, &Data));
        FindClose(Find);
    }
    RemoveDirectoryW(Path);
}

static void SetString(PCWSTR Name, DWORD Type, PCWSTR Text)
{
    RegSetValueExW(Key, Name, 0, Type, (const BYTE *)Text, (wcslen(Text) + 1) * sizeof(WCHAR));
}

static void SetNumber(PCWSTR Name, DWORD Value)
{
    RegSetValueExW(Key, Name, 0, REG_DWORD, (const BYTE *)&Value, sizeof(Value));
}

static void Begin(PCWSTR Files, DWORD Flags)
{
    if (Key)
        RegCloseKey(Key);
    RegDeleteKeyW(HKEY_CURRENT_USER, TEST_KEY);
    RegCreateKeyExW(HKEY_CURRENT_USER, TEST_KEY, 0, NULL, 0, KEY_ALL_ACCESS, NULL, &Key, NULL);
    RemoveTree(Root);
    CreateDirectoryW(Root, NULL);
    SetString(L"Folder", REG_SZ, Root);
    if (Files)
        SetString(L"FileList", REG_SZ, Files);
    SetNumber(L"Flags", Flags);
    Scans = Purges = ScanLast = PurgeLast = 0;
    LastFreed = LastLeft = ~0ULL;
    CallbackResult = S_OK;
}

static IEmptyVolumeCache *Create(void)
{
    IEmptyVolumeCache *Cache = NULL;
    HRESULT hr;

    hr = CoCreateInstance(&CLSID_Cleaner, NULL, CLSCTX_INPROC_SERVER, &IID_Cache, (void **)&Cache);
    ok(hr == S_OK, "CoCreateInstance returned 0x%08lx\n", hr);
    return Cache;
}

static HRESULT Start(IEmptyVolumeCache *Cache, DWORD In, DWORD *Out)
{
    LPWSTR Name = NULL, Text = NULL;
    HRESULT hr;

    *Out = In;
    hr = IEmptyVolumeCache_Initialize(Cache, Key, Volume, &Name, &Text, Out);
    CoTaskMemFree(Name);
    CoTaskMemFree(Text);
    return hr;
}

static void Clean_(int Line, DWORD In, DWORD Flags, DWORDLONG Size)
{
    IEmptyVolumeCache *Cache = Create();
    DWORDLONG Used = 0xDEAD;
    DWORD Out;
    HRESULT hr;

    if (!Cache)
        return;
    hr = Start(Cache, In, &Out);
    ok_(__FILE__, Line)(hr == S_OK, "Initialize returned 0x%08lx\n", hr);
    ok_(__FILE__, Line)(Out == Flags, "flags are 0x%lx, expected 0x%lx\n", Out, Flags);
    hr = IEmptyVolumeCache_GetSpaceUsed(Cache, &Used, &Callback);
    ok_(__FILE__, Line)(hr == S_OK, "GetSpaceUsed returned 0x%08lx\n", hr);
    ok_(__FILE__, Line)(Used == Size, "%I64u bytes to free, expected %I64u\n", Used, Size);
    hr = IEmptyVolumeCache_Purge(Cache, Used, &Callback);
    ok_(__FILE__, Line)(hr == S_OK, "Purge returned 0x%08lx\n", hr);
    Out = 0xDEAD;
    hr = IEmptyVolumeCache_Deactivate(Cache, &Out);
    ok_(__FILE__, Line)(hr == S_OK, "Deactivate returned 0x%08lx\n", hr);
    ok_(__FILE__, Line)(Scans >= 1 && Purges >= 1, "%ld scan and %ld purge notifications\n", Scans, Purges);
    ok_(__FILE__, Line)(ScanLast == 1 && PurgeLast == 1, "%ld and %ld last notifications\n", ScanLast, PurgeLast);
    ok_(__FILE__, Line)(LastFreed == Size && !LastLeft, "%I64u bytes were freed, %I64u left\n", LastFreed, LastLeft);
    IEmptyVolumeCache_Release(Cache);
}
#define Clean(In, Flags, Size) Clean_(__LINE__, In, Flags, Size)

static void Test_Identity(void)
{
    LPWSTR Name = (LPWSTR)1, Text = (LPWSTR)1;
    IEmptyVolumeCache *Cache = Create();
    IUnknown *Unknown = NULL;
    HRESULT hr;
    DWORD Out;

    if (!Cache)
        return;
    hr = IEmptyVolumeCache_QueryInterface(Cache, &IID_Cache2, (void **)&Unknown);
    ok(hr == E_NOINTERFACE, "IEmptyVolumeCache2 returned 0x%08lx\n", hr);

    Begin(L"*.tmp", 0);
    SetString(L"Display", REG_SZ, L"Test name");
    SetString(L"Description", REG_SZ, L"Test text");
    Out = 0;
    hr = IEmptyVolumeCache_Initialize(Cache, Key, Volume, &Name, &Text, &Out);
    ok(hr == S_OK, "Initialize returned 0x%08lx\n", hr);
    ok(Name == NULL, "the name does not come from the registry\n");
    ok(Text == NULL, "the description does not come from the registry\n");
    hr = IEmptyVolumeCache_ShowProperties(Cache, NULL);
    ok(hr == S_OK, "ShowProperties returned 0x%08lx\n", hr);
    IEmptyVolumeCache_Deactivate(Cache, &Out);
    IEmptyVolumeCache_Release(Cache);
}

static void Test_Initialize(void)
{
    static const struct { DWORD Flags, In, Out; HRESULT Result; } Cases[] =
    {
        { 0, 0, 0, S_OK },
        { DDEVCF_REMOVEAFTERCLEAN, 0, 0, S_OK },
        { DDEVCF_DONTSHOWIFZERO, 0, EVCF_DONTSHOWIFZERO, S_OK },
        { DDEVCF_REMOVEAFTERCLEAN | DDEVCF_DONTSHOWIFZERO, 0, EVCF_DONTSHOWIFZERO, S_OK },
        { DDEVCF_RUNIFOUTOFDISKSPACE, 0, 0, S_FALSE },
        { DDEVCF_RUNIFOUTOFDISKSPACE, EVCF_OUTOFDISKSPACE, 0, S_OK },
        { 0, EVCF_SETTINGSMODE, EVCF_SETTINGSMODE, S_OK },
        { 0, EVCF_OUTOFDISKSPACE, 0, S_OK },
    };
    IEmptyVolumeCache *Cache;
    DWORDLONG Used;
    HRESULT hr;
    DWORD Out;
    ULONG i;

    for (i = 0; i < _countof(Cases); i++)
    {
        Begin(L"*.tmp", Cases[i].Flags);
        MakeFile(L"a.tmp", 10, 0, 0);
        Cache = Create();
        if (!Cache)
            return;
        hr = Start(Cache, Cases[i].In, &Out);
        ok(hr == Cases[i].Result, "%lu: Initialize returned 0x%08lx, expected 0x%08lx\n", i, hr, Cases[i].Result);
        ok(Out == Cases[i].Out, "%lu: flags are 0x%lx, expected 0x%lx\n", i, Out, Cases[i].Out);
        IEmptyVolumeCache_Release(Cache);
    }

    Begin(L"*.tmp", 0);
    RegDeleteValueW(Key, L"Folder");
    Cache = Create();
    hr = Start(Cache, 0, &Out);
    ok(hr == S_FALSE, "without a folder Initialize returned 0x%08lx\n", hr);
    IEmptyVolumeCache_Release(Cache);

    Begin(NULL, 0);
    MakeFile(L"a.tmp", 10, 0, 0);
    Cache = Create();
    hr = Start(Cache, 0, &Out);
    ok(hr == S_OK, "without a file list Initialize returned 0x%08lx\n", hr);
    Used = 0xDEAD;
    hr = IEmptyVolumeCache_GetSpaceUsed(Cache, &Used, &Callback);
    ok(hr == S_OK && !Used, "without a file list GetSpaceUsed returned 0x%08lx, %I64u bytes\n", hr, Used);
    IEmptyVolumeCache_Release(Cache);

    Begin(L"*.tmp", 0);
    SetString(L"Folder", REG_SZ, L"Z:\\LiberNT_no_such_folder");
    Cache = Create();
    hr = Start(Cache, 0, &Out);
    ok(hr == S_FALSE, "folder on another volume: Initialize returned 0x%08lx\n", hr);
    IEmptyVolumeCache_Release(Cache);
}

static void Test_Files(void)
{
    Begin(L"*.tmp|*.old", 0);
    MakeDir(L"sub");
    MakeFile(L"a.tmp", 1000, 0, 0);
    MakeFile(L"b.old", 200, 0, 0);
    MakeFile(L"c.txt", 30, 0, 0);
    MakeFile(L"sub\\d.tmp", 4, 0, 0);
    Clean(0, 0, 1200);
    ok(!Exists(L"a.tmp"), "a.tmp is still there\n");
    ok(!Exists(L"b.old"), "b.old is still there\n");
    ok(Exists(L"c.txt"), "c.txt is gone\n");
    ok(Exists(L"sub\\d.tmp"), "sub\\d.tmp is gone\n");

    Begin(L"*.tmp:*.old", 0);
    MakeFile(L"a.tmp", 1000, 0, 0);
    MakeFile(L"b.old", 200, 0, 0);
    Clean(0, 0, 1200);

    Begin(NULL, 0);
    RegSetValueExW(Key, L"FileList", 0, REG_MULTI_SZ, (const BYTE *)L"*.tmp\0*.old\0", 13 * sizeof(WCHAR));
    MakeFile(L"a.tmp", 1000, 0, 0);
    MakeFile(L"b.old", 200, 0, 0);
    Clean(0, 0, 1000);
    ok(Exists(L"b.old"), "the second entry of a multi-string list was used\n");

    Begin(L"*", DDEVCF_DOSUBDIRS);
    MakeDir(L"sub");
    MakeDir(L"sub\\deep");
    MakeFile(L"a.tmp", 1000, 0, 0);
    MakeFile(L"sub\\deep\\b.old", 200, 0, 0);
    Clean(0, 0, 1200);
    ok(!Exists(L"sub\\deep\\b.old"), "sub\\deep\\b.old is still there\n");
    ok(Exists(L"sub\\deep"), "sub\\deep is gone\n");
}

static void Test_Attributes(void)
{
    static const struct { DWORD Flag, Attribute; } Cases[] =
    {
        { DDEVCF_REMOVEREADONLY, FILE_ATTRIBUTE_READONLY },
        { DDEVCF_REMOVESYSTEM, FILE_ATTRIBUTE_SYSTEM },
        { DDEVCF_REMOVEHIDDEN, FILE_ATTRIBUTE_HIDDEN },
    };
    ULONG i;

    for (i = 0; i < _countof(Cases); i++)
    {
        Begin(L"*.tmp", 0);
        MakeFile(L"a.tmp", 500, Cases[i].Attribute, 0);
        Clean(0, 0, 0);
        ok(Exists(L"a.tmp"), "%lu: the file is gone\n", i);

        Begin(L"*.tmp", Cases[i].Flag);
        MakeFile(L"a.tmp", 500, Cases[i].Attribute, 0);
        Clean(0, 0, 500);
        ok(!Exists(L"a.tmp"), "%lu: the file is still there\n", i);
    }
}

static void Test_LastAccess(void)
{
    Begin(L"*.tmp", 0);
    SetNumber(L"LastAccess", 7);
    MakeFile(L"new.tmp", 100, 0, 6);
    MakeFile(L"old.tmp", 20, 0, 8);
    Clean(0, 0, 20);
    ok(Exists(L"new.tmp"), "new.tmp is gone\n");
    ok(!Exists(L"old.tmp"), "old.tmp is still there\n");

    Begin(L"*.tmp", 0);
    SetNumber(L"LastAccess", 7);
    MakeFile(L"new.tmp", 100, 0, 6);
    MakeFile(L"old.tmp", 20, 0, 8);
    Clean(EVCF_OUTOFDISKSPACE, 0, 20);
}

static void MakeOld(PCWSTR Name)
{
    WCHAR Path[MAX_PATH];
    ULARGE_INTEGER Time;
    FILETIME Old;
    HANDLE File;

    MakePath(Path, Name);
    GetSystemTimeAsFileTime(&Old);
    Time.LowPart = Old.dwLowDateTime;
    Time.HighPart = Old.dwHighDateTime;
    Time.QuadPart -= 30 * 864000000000ULL;
    Old.dwLowDateTime = Time.LowPart;
    Old.dwHighDateTime = Time.HighPart;
    File = CreateFileW(Path, FILE_WRITE_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL,
                       OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, NULL);
    ok(File != INVALID_HANDLE_VALUE, "%ls: error %lu\n", Name, GetLastError());
    ok(SetFileTime(File, &Old, &Old, &Old), "%ls: error %lu\n", Name, GetLastError());
    CloseHandle(File);
}

static void Test_Directories(void)
{
    /* A directory only goes when it is empty, old enough and the list takes everything */
    static const struct { PCWSTR Files; DWORD Flags, Days; BOOL Old; DWORD Size; BOOL Cache, Deep, Empty; } Cases[] =
    {
        { L"cache", DDEVCF_REMOVEDIRS | DDEVCF_DOSUBDIRS, 0, FALSE, 0, TRUE, TRUE, TRUE },
        { L"empty", DDEVCF_REMOVEDIRS | DDEVCF_DOSUBDIRS, 0, FALSE, 0, TRUE, TRUE, TRUE },
        { L"empty", DDEVCF_REMOVEDIRS, 0, FALSE, 0, TRUE, TRUE, TRUE },
        { L"*", DDEVCF_REMOVEDIRS | DDEVCF_DOSUBDIRS, 0, FALSE, 15, FALSE, FALSE, FALSE },
        { L"*.*", DDEVCF_REMOVEDIRS | DDEVCF_DOSUBDIRS, 0, FALSE, 15, FALSE, FALSE, FALSE },
        { L"*.*", DDEVCF_REMOVEDIRS, 0, FALSE, 12, TRUE, TRUE, TRUE },
        { L"*.*", DDEVCF_DOSUBDIRS, 0, FALSE, 15, TRUE, TRUE, TRUE },
        { L"*.tmp", DDEVCF_REMOVEDIRS | DDEVCF_DOSUBDIRS, 0, FALSE, 5, TRUE, TRUE, TRUE },
        { L"*", DDEVCF_REMOVEDIRS | DDEVCF_DOSUBDIRS, 7, FALSE, 7, TRUE, TRUE, TRUE },
        { L"*", DDEVCF_REMOVEDIRS | DDEVCF_DOSUBDIRS, 7, TRUE, 7, TRUE, FALSE, FALSE },
    };
    WCHAR Path[MAX_PATH];
    ULONG i;

    for (i = 0; i < _countof(Cases); i++)
    {
        Begin(Cases[i].Files, Cases[i].Flags);
        if (Cases[i].Days)
            SetNumber(L"LastAccess", Cases[i].Days);
        MakeDir(L"cache");
        MakeDir(L"cache\\deep");
        MakeDir(L"empty");
        MakeFile(L"cache\\a.tmp", 1, 0, 30);
        MakeFile(L"cache\\deep\\b.txt", 2, 0, 30);
        MakeFile(L"g.tmp", 4, 0, 30);
        MakeFile(L"new", 8, 0, 0);
        if (Cases[i].Old)
        {
            MakeOld(L"cache\\deep");
            MakeOld(L"empty");
        }
        Clean(0, 0, Cases[i].Size);
        ok(Exists(L"cache") == Cases[i].Cache, "%lu: cache is %d\n", i, Exists(L"cache"));
        ok(Exists(L"cache\\deep") == Cases[i].Deep, "%lu: cache\\deep is %d\n", i, Exists(L"cache\\deep"));
        ok(Exists(L"empty") == Cases[i].Empty, "%lu: empty is %d\n", i, Exists(L"empty"));
    }

    /* What the temporary files entry of Windows asks for */
    Begin(L"*.*", DDEVCF_REMOVEDIRS | DDEVCF_DOSUBDIRS);
    SetNumber(L"LastAccess", 7);
    MakeDir(L"new");
    MakeDir(L"new\\deep");
    MakeFile(L"new\\new.tmp", 100, 0, 0);
    MakeFile(L"new\\old.tmp", 20, 0, 30);
    MakeFile(L"new\\deep\\old", 3, 0, 30);
    MakeFile(L"new.tmp", 1000, 0, 0);
    MakeFile(L"old", 50000, 0, 30);
    MakeFile(L"readonly.tmp", 7000, FILE_ATTRIBUTE_READONLY, 30);
    Clean(0, 0, 50023);
    ok(Exists(L"new\\new.tmp"), "new\\new.tmp is gone\n");
    ok(!Exists(L"new\\old.tmp"), "new\\old.tmp is still there\n");
    ok(!Exists(L"old"), "old is still there\n");
    ok(Exists(L"readonly.tmp"), "readonly.tmp is gone\n");
    ok(Exists(L"new\\deep"), "new\\deep is gone\n");

    Begin(L"*.tmp", DDEVCF_REMOVEPARENTDIR);
    MakeDir(L"one");
    MakePath(Path, L"one");
    SetString(L"Folder", REG_SZ, Path);
    MakeFile(L"one\\a.tmp", 100, 0, 0);
    Clean(0, 0, 100);
    ok(!Exists(L"one"), "the parent directory is still there\n");

    Begin(L"*.tmp", DDEVCF_REMOVEPARENTDIR);
    MakeDir(L"one");
    SetString(L"Folder", REG_SZ, Path);
    MakeFile(L"one\\a.tmp", 100, 0, 0);
    MakeFile(L"one\\b.txt", 20, 0, 0);
    Clean(0, 0, 100);
    ok(Exists(L"one\\b.txt"), "one\\b.txt is gone\n");

    Begin(L"*.tmp", 0);
    MakeDir(L"one");
    MakeDir(L"two");
    StringCchPrintfW(Path, _countof(Path), L"%s\\one|%s\\two\\", Root, Root);
    SetString(L"Folder", REG_SZ, Path);
    MakeFile(L"one\\a.tmp", 100, 0, 0);
    MakeFile(L"two\\b.tmp", 20, 0, 0);
    Clean(0, 0, 120);

    Begin(L"*.tmp", 0);
    MakeDir(L"one1");
    MakePath(Path, L"one?");
    SetString(L"Folder", REG_SZ, Path);
    MakeFile(L"one1\\a.tmp", 100, 0, 0);
    Clean(0, 0, 0);

    Begin(L"*.tmp", 0);
    StringCchPrintfW(Path, _countof(Path), L"?:%s", Root + 2);
    SetString(L"Folder", REG_SZ, Path);
    MakeFile(L"a.tmp", 100, 0, 0);
    Clean(0, 0, 100);

    Begin(L"*.tmp", 0);
    SetEnvironmentVariableW(L"LIBERNT_DATACLEN", Root);
    SetString(L"Folder", REG_EXPAND_SZ, L"%LIBERNT_DATACLEN%");
    MakeFile(L"a.tmp", 100, 0, 0);
    Clean(0, 0, 100);

    Begin(L"*.tmp", 0);
    SetString(L"Folder", REG_SZ, L"%LIBERNT_DATACLEN%");
    MakeFile(L"a.tmp", 100, 0, 0);
    Clean(0, 0, 100);
    SetEnvironmentVariableW(L"LIBERNT_DATACLEN", NULL);
}

static BOOL IsElevated(void)
{
    TOKEN_ELEVATION Elevation = { 0 };
    HANDLE Token;
    DWORD Size;

    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &Token))
        return FALSE;
    GetTokenInformation(Token, TokenElevation, &Elevation, sizeof(Elevation), &Size);
    CloseHandle(Token);
    return Elevation.TokenIsElevated != 0;
}

static void Test_More(void)
{
    static const DWORD Bits[] = { 0x200, 0x400, 0x800, 0x1000 };
    IEmptyVolumeCache *Cache;
    DWORDLONG Used;
    WCHAR Path[MAX_PATH];
    HRESULT hr;
    DWORD Out;
    ULONG i;

    Begin(L"*.tmp", DDEVCF_REMOVEAFTERCLEAN);
    MakeFile(L"a.tmp", 100, 0, 0);
    Cache = Create();
    Start(Cache, 0, &Out);
    Out = 0xDEAD;
    hr = IEmptyVolumeCache_Deactivate(Cache, &Out);
    ok(hr == S_OK && !Out, "without a purge Deactivate returned 0x%08lx, flags 0x%lx\n", hr, Out);
    IEmptyVolumeCache_GetSpaceUsed(Cache, &Used, &Callback);
    IEmptyVolumeCache_Purge(Cache, Used, &Callback);
    hr = IEmptyVolumeCache_Deactivate(Cache, &Out);
    ok(hr == S_OK && Out == EVCF_REMOVEFROMLIST, "Deactivate returned 0x%08lx, flags 0x%lx\n", hr, Out);
    IEmptyVolumeCache_Release(Cache);

    Begin(L"*.tmp", 0);
    MakePath(Path, L"missing");
    SetString(L"Folder", REG_SZ, Path);
    Cache = Create();
    hr = Start(Cache, 0, &Out);
    Used = 0xDEAD;
    ok(hr == S_OK, "missing folder: Initialize returned 0x%08lx\n", hr);
    hr = IEmptyVolumeCache_GetSpaceUsed(Cache, &Used, &Callback);
    ok(hr == S_OK && !Used, "missing folder: GetSpaceUsed returned 0x%08lx, %I64u bytes\n", hr, Used);
    IEmptyVolumeCache_Release(Cache);

    for (i = 0; i < _countof(Bits); i++)
    {
        Begin(L"*.tmp", Bits[i]);
        MakeFile(L"a.tmp", 100, 0, 0);
        Cache = Create();
        hr = Start(Cache, 0, &Out);
        ok(hr == (Bits[i] == 0x200 && !IsElevated() ? S_FALSE : S_OK) && !Out,
           "bit 0x%lx: Initialize returned 0x%08lx, flags 0x%lx\n", Bits[i], hr, Out);
        IEmptyVolumeCache_Release(Cache);
    }

    Begin(L"*.tmp", 0);
    MakeDir(L"one");
    MakeDir(L"two");
    MakeFile(L"one\\a.tmp", 100, 0, 0);
    MakeFile(L"two\\b.tmp", 20, 0, 0);
    StringCchPrintfW(Path, _countof(Path), L"%s\\one", Root);
    i = wcslen(Path) + 1;
    StringCchPrintfW(Path + i, _countof(Path) - i, L"%s\\two", Root);
    i += wcslen(Path + i) + 1;
    Path[i++] = UNICODE_NULL;
    RegSetValueExW(Key, L"Folder", 0, REG_MULTI_SZ, (const BYTE *)Path, i * sizeof(WCHAR));
    Cache = Create();
    hr = Start(Cache, 0, &Out);
    Used = 0xDEAD;
    IEmptyVolumeCache_GetSpaceUsed(Cache, &Used, &Callback);
    ok(hr == S_OK && Used == 120, "multi-string folders: Initialize returned 0x%08lx, %I64u bytes\n", hr, Used);
    IEmptyVolumeCache_Release(Cache);

    Begin(L"*.tmp", 0);
    RegDeleteValueW(Key, L"Flags");
    MakeFile(L"a.tmp", 100, 0, 0);
    Clean(0, 0, 100);

    Begin(L"*.tmp", 0);
    RegSetValueExW(Key, L"Flags", 0, REG_BINARY, (const BYTE *)"\x20\0\0", 4);
    MakeFile(L"a.tmp", 100, 0, 0);
    Clean(0, EVCF_DONTSHOWIFZERO, 100);
}

static const CLSID CLSID_TemporaryFiles = {0x0B2C35D2, 0xC8BC, 0x4470, {0xBF, 0xC0, 0xD6, 0xBB, 0x12, 0x35, 0xE5, 0xCE}};
static const CLSID CLSID_ChkdskBag = {0x60F6E464, 0x4DEF, 0x11D2, {0xB2, 0xD9, 0x00, 0xC0, 0x4F, 0x8E, 0xEC, 0x8C}};
static const CLSID CLSID_TemporaryBag = {0x60F6E465, 0x4DEF, 0x11D2, {0xB2, 0xD9, 0x00, 0xC0, 0x4F, 0x8E, 0xEC, 0x8C}};

static void Test_Bags(void)
{
    static const CLSID *Bags[] = { &CLSID_ChkdskBag, &CLSID_TemporaryBag };
    static const PCWSTR Names[] = { L"Display", L"Description", L"display", L"AdvancedButtonText", L"Other" };
    IPropertyBag *Bag;
    VARIANT Value;
    HRESULT hr;
    ULONG i, j;

    for (i = 0; i < _countof(Bags); i++)
    {
        Bag = NULL;
        hr = CoCreateInstance(Bags[i], NULL, CLSCTX_INPROC_SERVER, &IID_IPropertyBag, (void **)&Bag);
        ok(hr == S_OK, "%lu: CoCreateInstance returned 0x%08lx\n", i, hr);
        if (!Bag)
            continue;
        for (j = 0; j < _countof(Names); j++)
        {
            memset(&Value, 0, sizeof(Value));
            V_VT(&Value) = VT_BSTR;
            hr = IPropertyBag_Read(Bag, Names[j], &Value, NULL);
            ok(hr == (j < 3 ? S_OK : E_INVALIDARG), "bag %lu %ls: 0x%08lx\n", i, Names[j], hr);
            ok(j >= 3 || (V_VT(&Value) == VT_BSTR && V_BSTR(&Value) && *V_BSTR(&Value)), "bag %lu %ls: no text\n",
               i, Names[j]);
            if (hr == S_OK)
                VariantClear(&Value);
        }
        IPropertyBag_Release(Bag);
    }
}

/* It is not run: it would clean the temporary files of the machine */
static void Test_TemporaryFiles(void)
{
    LPWSTR Name = (LPWSTR)1, Text = (LPWSTR)1;
    IEmptyVolumeCache *Cache = NULL;
    IUnknown *Unknown = NULL;
    HRESULT hr;
    DWORD Out = 0;

    hr = CoCreateInstance(&CLSID_TemporaryFiles, NULL, CLSCTX_INPROC_SERVER, &IID_Cache, (void **)&Cache);
    ok(hr == S_OK, "CoCreateInstance returned 0x%08lx\n", hr);
    if (!Cache)
        return;
    hr = IEmptyVolumeCache_QueryInterface(Cache, &IID_Cache2, (void **)&Unknown);
    ok(hr == E_NOINTERFACE, "IEmptyVolumeCache2 returned 0x%08lx\n", hr);
    Begin(L"*.*", DDEVCF_REMOVEDIRS | DDEVCF_DOSUBDIRS);
    hr = IEmptyVolumeCache_Initialize(Cache, Key, Volume, &Name, &Text, &Out);
    ok(hr == S_OK && !Out && !Name && !Text, "Initialize returned 0x%08lx, flags 0x%lx\n", hr, Out);
    IEmptyVolumeCache_Release(Cache);
}

static void Test_Abort(void)
{
    IEmptyVolumeCache *Cache = Create();
    DWORDLONG Used = 0xDEAD;
    HRESULT hr;
    DWORD Out;

    if (!Cache)
        return;
    Begin(L"*.tmp", 0);
    MakeFile(L"a.tmp", 100, 0, 0);
    MakeFile(L"b.tmp", 100, 0, 0);
    Start(Cache, 0, &Out);
    CallbackResult = E_ABORT;
    hr = IEmptyVolumeCache_GetSpaceUsed(Cache, &Used, &Callback);
    ok(hr == S_OK, "aborted scan returned 0x%08lx\n", hr);
    CallbackResult = S_OK;
    hr = IEmptyVolumeCache_GetSpaceUsed(Cache, &Used, &Callback);
    ok(hr == S_OK, "GetSpaceUsed returned 0x%08lx\n", hr);
    CallbackResult = E_ABORT;
    hr = IEmptyVolumeCache_Purge(Cache, Used, &Callback);
    ok(hr == S_OK, "aborted purge returned 0x%08lx\n", hr);
    ok(Exists(L"a.tmp") + Exists(L"b.tmp") == 1, "a.tmp is %d, b.tmp is %d\n", Exists(L"a.tmp"), Exists(L"b.tmp"));
    IEmptyVolumeCache_Release(Cache);
}

static void Test_CleanupString(void)
{
    WCHAR Command[2 * MAX_PATH];

    Begin(L"*.tmp", 0);
    StringCchPrintfW(Command, _countof(Command), L"cmd.exe /c mkdir \"%s\\ran\"", Root);
    SetString(L"CleanupString", REG_SZ, Command);
    MakeFile(L"a.tmp", 100, 0, 0);
    Clean(0, 0, 100);
    ok(!Exists(L"ran"), "the handler ran the command, that is up to its caller\n");
}

START_TEST(cleaner)
{
    HRESULT hr = CoInitialize(NULL);
    IEmptyVolumeCache *Cache;

    ok(hr == S_OK, "CoInitialize returned 0x%08lx\n", hr);
    GetTempPathW(_countof(Root), Root);
    GetLongPathNameW(Root, Root, _countof(Root));
    wcscat(Root, L"LiberNT_dataclen");
    StringCchPrintfW(Volume, _countof(Volume), L"%c:\\", Root[0]);

    Cache = Create();
    if (!Cache)
    {
        skip("There is no data driven cleaner\n");
        CoUninitialize();
        return;
    }
    IEmptyVolumeCache_Release(Cache);

    Test_Identity();
    Test_Initialize();
    Test_Files();
    Test_Attributes();
    Test_LastAccess();
    Test_Directories();
    Test_More();
    Test_Bags();
    Test_TemporaryFiles();
    Test_Abort();
    Test_CleanupString();

    RemoveTree(Root);
    RegCloseKey(Key);
    RegDeleteKeyW(HKEY_CURRENT_USER, TEST_KEY);
    CoUninitialize();
}
