/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Only offer an update when the installed build is known to be older
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <wchar.h>

typedef int BOOL, HRESULT;
typedef uint32_t ULONG, DWORD;
typedef uint64_t ULONGLONG;
typedef wchar_t WCHAR, *PWSTR;
typedef char *PSTR;

#define _Out_
#define MAX_PATH 260
#define UPDATE_ID_CHARS 39
#define ERROR_SUCCESS 0
#define ERROR_INVALID_DATA 13
#define ERROR_BUFFER_OVERFLOW 111
#define FAILED(hr) ((hr) < 0)
#define ZeroMemory(ptr, size) memset(ptr, 0, size)
#define HeapFree(heap, flags, ptr) ((void)(ptr))
#define RegGetValueW(root, key, name, flags, type, data, size) ((void)(size), ERROR_SUCCESS)
#define StringCchCopyW(...) ((void)0)
#define StringCchPrintfW(dst, ...) ((void)(dst), ERROR_SUCCESS)
#define GetTempPathW(length, dst) ((void)(dst), 1)
#define DownloadFile(...) (++Requests, ERROR_SUCCESS)
#define ReadSmallFile(...) "response"
#define DeleteFileW(...) ((void)0)
#define JsonNumber(json, name) (strcmp(name, "build") == 0 ? 57 : 1)
#define CopyJsonString(json, name, dst, size) wcscpy(dst, L"test")
#define JsonString(...) NULL
#define JsonBoolean(...) Offered
#define IsSha256(...) 1
#define IsStageIntact() 1
#define ReadStagedRequest(tag, entry, previous) ((void)(entry), (void)(previous), *(tag) = 1)
#define CurrentTime() 0
#define WriteSetting(name, type, data, size) ((void)(data), ++Writes)
#define DPRINT1(...) ((void)0)

static ULONG LocalBuild;
static int Requests, Writes;
static BOOL Offered;

#include "update_check.h"

static int
Check(ULONG Installed, BOOL Published, BOOL Expected)
{
    UPDATE_INFO Info = { .Available = 1, .Staged = 1, .TagId = 42 };
    DWORD Error;

    LocalBuild = Installed;
    Offered = Published;
    Requests = Writes = 0;
    Error = CheckForUpdate(&Info);
    if (Error == (Installed ? ERROR_SUCCESS : ERROR_INVALID_DATA) &&
        Info.Available == Expected && Info.Staged == Expected &&
        Info.TagId == (Installed != 0) && Requests == (Installed != 0) && Writes == (Installed != 0) + 2 * Expected)
        return 0;

    fprintf(stderr, "installed %u, published %d: error %u, available %d, staged %d, requests %d, writes %d\n",
            Installed, Published, Error, Info.Available, Info.Staged, Requests, Writes);
    return 1;
}

int main(void)
{
    int Failures = Check(0, 1, 0);
    Failures += Check(56, 1, 1);
    Failures += Check(57, 1, 0);
    Failures += Check(58, 1, 0);
    Failures += Check(56, 0, 0);
    return Failures != 0;
}
