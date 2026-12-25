/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for wofutil.dll
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <winioctl.h>
#include <strsafe.h>
#include <wofapi.h>

static BOOL (WINAPI *pWofShouldCompressBinaries)(LPCWSTR, PULONG);
static HRESULT (WINAPI *pWofGetDriverVersion)(HANDLE, ULONG, PULONG);
static HRESULT (WINAPI *pWofSetFileDataLocation)(HANDLE, ULONG, PVOID, ULONG);
static HRESULT (WINAPI *pWofIsExternalFile)(LPCWSTR, PBOOL, PULONG, PVOID, PULONG);
static HRESULT (WINAPI *pWofEnumEntries)(PCWSTR, ULONG, WofEnumEntryProc, PVOID);

static ULONG EntryCalls;

static
BOOL
CALLBACK
CountEntry(
    _In_ const PVOID EntryInfo,
    _In_opt_ PVOID UserData)
{
    EntryCalls++;
    return TRUE;
}

static
void
TestExports(
    _In_ HMODULE Module)
{
    static const char *Names[] =
    {
        "WofEnumEntries", "WofFileEnumFiles", "WofGetDriverVersion", "WofIsExternalFile",
        "WofSetFileDataLocation", "WofShouldCompressBinaries", "WofWimAddEntry",
        "WofWimEnumFiles", "WofWimRemoveEntry", "WofWimSuspendEntry", "WofWimUpdateEntry",
    };
    ULONG Index;

    for (Index = 0; Index < ARRAYSIZE(Names); Index++)
        ok(GetProcAddress(Module, Names[Index]) != NULL, "%s is not exported\n", Names[Index]);
}

static
void
TestShouldCompressBinaries(void)
{
    ULONG Algorithm;

    Algorithm = 0xdead;
    ok(!pWofShouldCompressBinaries(L"\\\\.\\C:", &Algorithm), "a device path is a volume to compress\n");
    ok(Algorithm == 0, "Algorithm %lu\n", Algorithm);

    Algorithm = 0xdead;
    ok(!pWofShouldCompressBinaries(L"C:\\Windows", &Algorithm), "a directory is a volume to compress\n");
    ok(Algorithm == 0, "Algorithm %lu\n", Algorithm);
}

static
void
TestCompressedFile(
    _In_ PCWSTR Path)
{
    WOF_FILE_COMPRESSION_INFO_V0 Compression;
    WOF_FILE_COMPRESSION_INFO_V1 Info;
    ULONG Backing[8];
    ULONG Provider;
    ULONG Length;
    BOOL External;
    HANDLE File;
    DWORD Bytes;
    HRESULT hr;
    BOOL Result;

    File = CreateFileW(Path, GENERIC_READ, 0, NULL, OPEN_EXISTING, 0, NULL);
    ok(File != INVALID_HANDLE_VALUE, "open failed, error %lu\n", GetLastError());
    Compression.Algorithm = FILE_PROVIDER_COMPRESSION_XPRESS4K;
    hr = pWofSetFileDataLocation(File, WOF_PROVIDER_FILE, &Compression, sizeof(Compression));
    CloseHandle(File);
    if (hr == HRESULT_FROM_WIN32(ERROR_INVALID_FUNCTION))
    {
        /* TODO: drop this skip once LiberNT has a WOF file provider */
        skip("The volume has no WOF file provider\n");
        return;
    }
    ok(hr == S_OK, "WofSetFileDataLocation returned 0x%08lx\n", hr);

    External = FALSE;
    Provider = 0xdead;
    Length = sizeof(Info);
    FillMemory(&Info, sizeof(Info), 0xcc);
    hr = pWofIsExternalFile(Path, &External, &Provider, &Info, &Length);
    ok(hr == S_OK, "WofIsExternalFile returned 0x%08lx\n", hr);
    ok(External == TRUE, "External %d\n", External);
    ok(Provider == WOF_PROVIDER_FILE, "Provider %lu\n", Provider);
    ok(Length == sizeof(Info), "Length %lu\n", Length);
    ok(Info.Algorithm == FILE_PROVIDER_COMPRESSION_XPRESS4K, "Algorithm %lu\n", Info.Algorithm);
    ok(Info.Flags == 0, "Flags 0x%lx\n", Info.Flags);

    Length = 2;
    hr = pWofIsExternalFile(Path, &External, &Provider, &Info, &Length);
    ok(hr == S_OK, "WofIsExternalFile returned 0x%08lx\n", hr);
    ok(Length == sizeof(Info), "Length %lu\n", Length);

    Length = 0;
    hr = pWofIsExternalFile(Path, &External, &Provider, NULL, &Length);
    ok(hr == S_OK, "WofIsExternalFile returned 0x%08lx\n", hr);
    ok(Length == sizeof(Info), "Length %lu\n", Length);

    File = CreateFileW(Path, GENERIC_READ, 0, NULL, OPEN_EXISTING, 0, NULL);
    ok(File != INVALID_HANDLE_VALUE, "open failed, error %lu\n", GetLastError());
    FillMemory(Backing, sizeof(Backing), 0xcc);
    Result = DeviceIoControl(File, FSCTL_GET_EXTERNAL_BACKING, NULL, 0, Backing, sizeof(Backing), &Bytes, NULL);
    ok(Result, "FSCTL_GET_EXTERNAL_BACKING failed, error %lu\n", GetLastError());
    ok(Bytes == 5 * sizeof(ULONG), "Bytes %lu\n", Bytes);
    ok(Backing[0] == 1, "WOF version %lu\n", Backing[0]);
    ok(Backing[1] == WOF_PROVIDER_FILE, "Provider %lu\n", Backing[1]);
    ok(Backing[2] == 1, "file provider version %lu\n", Backing[2]);
    ok(Backing[3] == FILE_PROVIDER_COMPRESSION_XPRESS4K, "Algorithm %lu\n", Backing[3]);
    ok(Backing[4] == 0, "Flags 0x%lx\n", Backing[4]);
    Result = DeviceIoControl(File, FSCTL_DELETE_EXTERNAL_BACKING, NULL, 0, NULL, 0, &Bytes, NULL);
    ok(Result, "FSCTL_DELETE_EXTERNAL_BACKING failed, error %lu\n", GetLastError());
    SetLastError(0xdeadbeef);
    Result = DeviceIoControl(File, FSCTL_GET_EXTERNAL_BACKING, NULL, 0, Backing, sizeof(Backing), &Bytes, NULL);
    ok(!Result, "FSCTL_GET_EXTERNAL_BACKING succeeded after the delete\n");
    ok(GetLastError() == ERROR_OBJECT_NOT_EXTERNALLY_BACKED, "error %lu\n", GetLastError());
    CloseHandle(File);
}

static
void
TestFiles(void)
{
    WCHAR Directory[MAX_PATH];
    WCHAR Path[MAX_PATH];
    WCHAR FileSystem[16];
    ULONG Info[8];
    ULONG Provider;
    ULONG Version;
    ULONG Length;
    BOOL External;
    HANDLE File;
    DWORD Bytes;
    HRESULT hr;
    BOOL Result;
    ULONG Index;

    ok(GetTempPathW(ARRAYSIZE(Directory), Directory) != 0, "GetTempPathW failed\n");
    ok(GetTempFileNameW(Directory, L"wof", 0, Path) != 0, "GetTempFileNameW failed\n");
    ok(GetVolumeInformationW(L"C:\\", NULL, 0, NULL, NULL, NULL, FileSystem, ARRAYSIZE(FileSystem)),
       "GetVolumeInformationW failed, error %lu\n", GetLastError());
    ok(Path[0] == L'C', "%ls is not on C:\n", Path);
    ok(!wcscmp(FileSystem, L"NTFS"), "C: is %ls\n", FileSystem);

    File = CreateFileW(Path, GENERIC_READ | GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    ok(File != INVALID_HANDLE_VALUE, "create failed, error %lu\n", GetLastError());
    for (Index = 0; Index < 4096; Index++)
        WriteFile(File, "abcdefghabcdefgh", 16, &Bytes, NULL);

    Version = 0xdead;
    hr = pWofGetDriverVersion(File, 9, &Version);
    ok(hr == HRESULT_FROM_WIN32(ERROR_INVALID_FUNCTION), "WofGetDriverVersion returned 0x%08lx\n", hr);
    ok(Version == 0xdead, "Version 0x%lx\n", Version);

    SetLastError(0xdeadbeef);
    Result = DeviceIoControl(File, FSCTL_GET_EXTERNAL_BACKING, NULL, 0, Info, sizeof(Info), &Bytes, NULL);
    ok(!Result, "FSCTL_GET_EXTERNAL_BACKING succeeded on a plain file\n");
    ok(GetLastError() == ERROR_OBJECT_NOT_EXTERNALLY_BACKED, "error %lu\n", GetLastError());
    CloseHandle(File);

    External = 77;
    Provider = 77;
    Length = sizeof(Info);
    hr = pWofIsExternalFile(Path, &External, &Provider, Info, &Length);
    ok(hr == S_OK, "WofIsExternalFile returned 0x%08lx\n", hr);
    ok(External == FALSE, "External %d\n", External);
    ok(Provider == 0, "Provider %lu\n", Provider);
    ok(Length == sizeof(Info), "Length %lu\n", Length);

    hr = pWofIsExternalFile(Path, NULL, NULL, NULL, NULL);
    ok(hr == S_OK, "WofIsExternalFile returned 0x%08lx\n", hr);

    TestCompressedFile(Path);
    ok(DeleteFileW(Path), "DeleteFileW failed, error %lu\n", GetLastError());

    StringCbPrintfW(Path, sizeof(Path), L"%swofutil_missing\\file.txt", Directory);
    hr = pWofIsExternalFile(Path, &External, &Provider, NULL, NULL);
    ok(hr == HRESULT_FROM_WIN32(ERROR_PATH_NOT_FOUND), "WofIsExternalFile returned 0x%08lx\n", hr);
}

static
void
TestDriverVersion(void)
{
    ULONG Version;
    HRESULT hr;

    Version = 0xdead;
    hr = pWofGetDriverVersion(INVALID_HANDLE_VALUE, WOF_PROVIDER_FILE, &Version);
    ok(hr == HRESULT_FROM_WIN32(ERROR_INVALID_HANDLE), "WofGetDriverVersion returned 0x%08lx\n", hr);
    ok(Version == 0xdead, "Version 0x%lx\n", Version);
}

static
void
TestEnumEntries(void)
{
    HRESULT hr;

    EntryCalls = 0;
    hr = pWofEnumEntries(L"C:\\", WOF_PROVIDER_FILE, CountEntry, NULL);
    ok(hr == E_INVALIDARG, "WofEnumEntries returned 0x%08lx\n", hr);
    ok(EntryCalls == 0, "%lu entries\n", EntryCalls);
}

START_TEST(wofutil)
{
    HMODULE Module = LoadLibraryExW(L"wofutil.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);

    ok(Module != NULL, "wofutil.dll is missing, error %lu\n", GetLastError());
    if (!Module)
        return;

    pWofShouldCompressBinaries = (void *)GetProcAddress(Module, "WofShouldCompressBinaries");
    pWofGetDriverVersion = (void *)GetProcAddress(Module, "WofGetDriverVersion");
    pWofSetFileDataLocation = (void *)GetProcAddress(Module, "WofSetFileDataLocation");
    pWofIsExternalFile = (void *)GetProcAddress(Module, "WofIsExternalFile");
    pWofEnumEntries = (void *)GetProcAddress(Module, "WofEnumEntries");

    TestExports(Module);
    TestShouldCompressBinaries();
    TestDriverVersion();
    TestEnumEntries();
    TestFiles();
    FreeLibrary(Module);
}
