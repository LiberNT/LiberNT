/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Test how the OpenH264 binary is chosen, unpacked and checked before use
 * COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>
 */

#include <apitest.h>
#include <stdlib.h>
#include <stdio.h>
#include <bzlib.h>
#include "openh264.h"

#define DATA_SIZE 100000

static BYTE Data[DATA_SIZE];
static BYTE Packed[DATA_SIZE * 2];

static void TestBinaries(void)
{
    static const USHORT architectures[] =
        { PROCESSOR_ARCHITECTURE_INTEL, PROCESSOR_ARCHITECTURE_AMD64, PROCESSOR_ARCHITECTURE_ARM64 };
    static const WCHAR *names[] =
        { L"openh264-2.6.0-win32.dll.bz2", L"openh264-2.6.0-win64.dll.bz2", L"openh264-2.6.0-win-arm64.dll.bz2" };
    static const BYTE zero[32] = {0};
    SYSTEM_INFO system;
    UINT i;
    for (i = 0; i < ARRAYSIZE(architectures); ++i)
    {
        const OPENH264_BINARY *binary = OpenH264Binary(architectures[i]);
        ok(binary != NULL, "no binary for architecture %u\n", architectures[i]);
        if (!binary) continue;
        ok(!lstrcmpW(binary->Name, names[i]), "architecture %u downloads %ls\n", architectures[i], binary->Name);
        ok(memcmp(binary->Sha256, zero, sizeof(zero)) != 0, "architecture %u has no hash\n", architectures[i]);
    }
    ok(OpenH264Binary(PROCESSOR_ARCHITECTURE_IA64) == NULL, "a binary was offered for IA64\n");
    GetNativeSystemInfo(&system);
    ok(OpenH264Binary(system.wProcessorArchitecture) != NULL, "no binary for this machine (%u)\n",
       system.wProcessorArchitecture);
}

static void TestSha256(void)
{
    static const BYTE abc[32] =
    {
        0xba, 0x78, 0x16, 0xbf, 0x8f, 0x01, 0xcf, 0xea, 0x41, 0x41, 0x40, 0xde, 0x5d, 0xae, 0x22, 0x23,
        0xb0, 0x03, 0x61, 0xa3, 0x96, 0x17, 0x7a, 0x9c, 0xb4, 0x10, 0xff, 0x61, 0xf2, 0x00, 0x15, 0xad
    };
    BYTE hash[32];
    ok(OpenH264Sha256((const BYTE *)"abc", 3, hash), "OpenH264Sha256 failed\n");
    ok(!memcmp(hash, abc, sizeof(hash)), "the SHA-256 of \"abc\" is wrong\n");
}

static void TestUnpack(void)
{
    unsigned int packedSize = sizeof(Packed);
    static BYTE sentinel;
    BYTE hash[32], wrong[32], *unpacked = &sentinel;
    DWORD unpackedSize = 1, error;
    UINT32 i, random = 0x2468ACE1;
    for (i = 0; i < DATA_SIZE; ++i)
    {
        random = random * 1103515245u + 12345u;
        Data[i] = (i % 7) ? (BYTE)(random >> 24) : (BYTE)i;
    }
    ok(BZ2_bzBuffToBuffCompress((char *)Packed, &packedSize, (char *)Data, DATA_SIZE, 9, 0, 0) == BZ_OK,
       "BZ2_bzBuffToBuffCompress failed\n");
    ok(OpenH264Sha256(Data, DATA_SIZE, hash), "OpenH264Sha256 failed\n");

    error = OpenH264Unpack(Packed, packedSize, hash, &unpacked, &unpackedSize);
    ok(error == ERROR_SUCCESS, "unpacking with the right hash failed with %lu\n", error);
    ok(unpacked && unpackedSize == DATA_SIZE && !memcmp(unpacked, Data, DATA_SIZE), "the unpacked data differ\n");
    free(unpacked);

    memcpy(wrong, hash, sizeof(wrong));
    wrong[31] ^= 1;
    unpacked = &sentinel;
    error = OpenH264Unpack(Packed, packedSize, wrong, &unpacked, &unpackedSize);
    ok(error == ERROR_INVALID_DATA, "unpacking with a wrong hash returned %lu\n", error);
    ok(unpacked == NULL && unpackedSize == 0, "a rejected binary was returned\n");

    Packed[packedSize / 2] ^= 0x55;
    error = OpenH264Unpack(Packed, packedSize, hash, &unpacked, &unpackedSize);
    ok(error == ERROR_INVALID_DATA, "unpacking damaged data returned %lu\n", error);
    ok(unpacked == NULL, "damaged data were returned\n");

    error = OpenH264Unpack(Packed, 0, hash, &unpacked, &unpackedSize);
    ok(error == ERROR_INVALID_DATA, "unpacking nothing returned %lu\n", error);
    error = OpenH264Unpack(Packed, OPENH264_MAX_PACKED + 1, hash, &unpacked, &unpackedSize);
    ok(error == ERROR_INVALID_DATA, "unpacking too much data returned %lu\n", error);
}

static void TestLoad(void)
{
    WCHAR system[MAX_PATH], library[MAX_PATH], saved[MAX_PATH], planted[MAX_PATH], other[MAX_PATH];
    BOOL moved;
    HMODULE module;
    GetSystemDirectoryW(system, ARRAYSIZE(system));
    _snwprintf(library, ARRAYSIZE(library), L"%ls\\rdpserver\\openh264.dll", system);
    _snwprintf(saved, ARRAYSIZE(saved), L"%ls.test-saved", library);
    _snwprintf(other, ARRAYSIZE(other), L"%ls\\version.dll", system);
    GetModuleFileNameW(NULL, planted, ARRAYSIZE(planted));
    lstrcpyW(wcsrchr(planted, L'\\') + 1, L"openh264.dll");
    moved = MoveFileExW(library, saved, MOVEFILE_REPLACE_EXISTING);
    if (!moved && GetLastError() != ERROR_FILE_NOT_FOUND)
    {
        skip("Cannot move %ls aside: %lu\n", library, GetLastError());
        return;
    }

    ok(CopyFileW(other, planted, FALSE), "Cannot plant openh264.dll next to the test: %lu\n", GetLastError());
    module = OpenH264Load();
    ok(module == NULL, "With no library in rdpserver, OpenH264Load loaded %p\n", module);
    ok(GetModuleHandleW(L"openh264.dll") == NULL, "A planted openh264.dll was loaded\n");
    DeleteFileW(planted);

    if (CopyFileW(other, library, FALSE))
    {
        module = OpenH264Load();
        ok(module == NULL, "OpenH264Load loaded a library that is not Cisco's: %p\n", module);
        ok(GetModuleHandleW(L"openh264.dll") == NULL, "A library that is not Cisco's was loaded\n");
        DeleteFileW(library);
    }
    else
    {
        skip("Cannot write %ls: %lu\n", library, GetLastError());
    }

    if (moved)
    {
        ok(MoveFileExW(saved, library, 0), "Cannot put %ls back: %lu\n", library, GetLastError());
        module = OpenH264Load();
        ok(module != NULL, "Cisco's library was not loaded\n");
        if (module) FreeLibrary(module);
    }
}

static void TestRemoveKeepsClientLibrary(void)
{
    WCHAR system[MAX_PATH], folder[MAX_PATH], library[MAX_PATH], saved[MAX_PATH];
    DWORD one = 1, value = 0, size = sizeof(value), type = 0, disposition, written;
    BOOL moved, serverValue;
    HKEY server, client;
    HANDLE file;
    LONG error;

    GetSystemDirectoryW(system, ARRAYSIZE(system));
    _snwprintf(folder, ARRAYSIZE(folder), L"%ls\\rdpserver", system);
    _snwprintf(library, ARRAYSIZE(library), L"%ls\\openh264.dll", folder);
    _snwprintf(saved, ARRAYSIZE(saved), L"%ls.test-saved", library);
    if (GetFileAttributesW(folder) == INVALID_FILE_ATTRIBUTES)
    {
        skip("%ls does not exist\n", folder);
        return;
    }
    error = RegCreateKeyExW(HKEY_LOCAL_MACHINE, OPENH264_PARAMETERS_KEY, 0, NULL, 0, KEY_QUERY_VALUE | KEY_SET_VALUE,
                            NULL, &server, NULL);
    if (error == ERROR_ACCESS_DENIED)
    {
        skip("Cannot write %ls\n", OPENH264_PARAMETERS_KEY);
        return;
    }
    ok(error == ERROR_SUCCESS, "RegCreateKeyEx failed %ld\n", error);
    if (error)
        return;
    serverValue = !RegQueryValueExW(server, OPENH264_VALUE, NULL, &type, (BYTE *)&value, &size) && type == REG_DWORD;
    error = RegCreateKeyExW(HKEY_LOCAL_MACHINE, OPENH264_CLIENT_KEY, 0, NULL, REG_OPTION_VOLATILE, KEY_SET_VALUE, NULL,
                            &client, &disposition);
    ok(error == ERROR_SUCCESS, "RegCreateKeyEx failed %ld\n", error);
    if (error)
    {
        RegCloseKey(server);
        return;
    }
    if (disposition != REG_CREATED_NEW_KEY)
    {
        skip("%ls already exists: the client option is not changed\n", OPENH264_CLIENT_KEY);
        RegCloseKey(client);
        RegCloseKey(server);
        return;
    }
    moved = MoveFileExW(library, saved, MOVEFILE_REPLACE_EXISTING);
    ok(moved || GetLastError() == ERROR_FILE_NOT_FOUND, "Cannot move %ls aside: %lu\n", library, GetLastError());

    file = CreateFileW(library, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    ok(file != INVALID_HANDLE_VALUE, "Cannot create %ls: %lu\n", library, GetLastError());
    if (file != INVALID_HANDLE_VALUE)
    {
        ok(WriteFile(file, "x", 1, &written, NULL), "WriteFile failed %lu\n", GetLastError());
        CloseHandle(file);
        ok(RegSetValueExW(client, OPENH264_VALUE, 0, REG_DWORD, (const BYTE *)&one, sizeof(one)) == ERROR_SUCCESS,
           "RegSetValueEx failed\n");
        ok(OpenH264Remove() == ERROR_SUCCESS, "OpenH264Remove failed\n");
        ok(GetFileAttributesW(library) != INVALID_FILE_ATTRIBUTES, "The library was removed while the client uses it\n");
        ok(!OpenH264Enabled(), "The server still uses OpenH264\n");
        ok(OpenH264ClientEnabled(), "The client no longer uses OpenH264\n");
        RegDeleteValueW(client, OPENH264_VALUE);
        ok(OpenH264Remove() == ERROR_SUCCESS, "OpenH264Remove failed\n");
        ok(GetFileAttributesW(library) == INVALID_FILE_ATTRIBUTES, "The library was kept with no user\n");
        DeleteFileW(library);
    }

    RegCloseKey(client);
    RegDeleteKeyW(HKEY_LOCAL_MACHINE, OPENH264_CLIENT_KEY);
    if (serverValue)
        RegSetValueExW(server, OPENH264_VALUE, 0, REG_DWORD, (const BYTE *)&value, sizeof(value));
    else
        RegDeleteValueW(server, OPENH264_VALUE);
    RegCloseKey(server);
    if (moved)
        ok(MoveFileExW(saved, library, 0), "Cannot put %ls back: %lu\n", library, GetLastError());
}

typedef struct ONCE_CALL
{
    INIT_ONCE Once;
    OPENH264_PROBE Probe;
    BOOL Result;
} ONCE_CALL;

static LONG Probes;

static BOOL ProbeLoaded(void)
{
    InterlockedIncrement(&Probes);
    return TRUE;
}

static BOOL ProbeMissing(void)
{
    InterlockedIncrement(&Probes);
    return FALSE;
}

static DWORD WINAPI CallOnce(PVOID parameter)
{
    ONCE_CALL *call = parameter;
    call->Result = OpenH264Once(&call->Once, call->Probe);
    return 0;
}

static void TestReservedBits(void)
{
    INIT_ONCE once = INIT_ONCE_STATIC_INIT;
    BOOL pending = FALSE;
    PVOID context = NULL;
    ok(InitOnceBeginInitialize(&once, 0, &pending, NULL) && pending, "InitOnceBeginInitialize failed %lu\n", GetLastError());
    SetLastError(0xdeadbeef);
    ok(!InitOnceComplete(&once, 0, (PVOID)1), "a context with a reserved bit set completed the initialization\n");
    ok(GetLastError() == ERROR_INVALID_PARAMETER, "error %lu\n", GetLastError());
    ok(InitOnceComplete(&once, 0, &once), "an aligned context did not complete the initialization %lu\n", GetLastError());
    ok(InitOnceBeginInitialize(&once, INIT_ONCE_CHECK_ONLY, &pending, &context) && !pending && context == &once,
       "the initialization is not complete: pending %d context %p\n", pending, context);
}

static void TestOnce(ONCE_CALL *call, OPENH264_PROBE probe, BOOL expected)
{
    HANDLE thread;
    UINT i;
    InitOnceInitialize(&call->Once);
    call->Probe = probe;
    Probes = 0;
    for (i = 1; i <= 2; ++i)
    {
        call->Result = !expected;
        thread = CreateThread(NULL, 0, CallOnce, call, 0, NULL);
        ok(thread != NULL, "CreateThread failed %lu\n", GetLastError());
        if (!thread) return;
        if (WaitForSingleObject(thread, 5000) != WAIT_OBJECT_0)
        {
            ok(FALSE, "call %u with a library that is %s did not return\n", i, expected ? "loaded" : "missing");
            CloseHandle(thread);
            return;
        }
        CloseHandle(thread);
        ok(call->Result == expected, "call %u returned %d\n", i, call->Result);
    }
    ok(Probes == 1, "the library was probed %ld times\n", Probes);
}

START_TEST(OpenH264)
{
    TestBinaries();
    TestSha256();
    TestUnpack();
    TestLoad();
    TestRemoveKeepsClientLibrary();
    TestReservedBits();
    {
        static ONCE_CALL loaded, missing;
        TestOnce(&loaded, ProbeLoaded, TRUE);
        TestOnce(&missing, ProbeMissing, FALSE);
    }
}
