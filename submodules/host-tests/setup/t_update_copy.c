/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     A staged update image that differs from the published one is copied again and never handed to the boot loader
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <wchar.h>
#include <wctype.h>

typedef int BOOL, HRESULT;
typedef uint32_t ULONG, DWORD;
typedef uint64_t ULONGLONG;
typedef wchar_t WCHAR, *PWSTR;
typedef const wchar_t *PCWSTR;
typedef void *HKEY;
typedef union { ULONGLONG QuadPart; } ULARGE_INTEGER;
typedef struct { DWORD nFileSizeHigh, nFileSizeLow; } WIN32_FILE_ATTRIBUTE_DATA;
typedef enum { StageDownload, StageVerify, StageExtract, StagePrepare } STAGE_STEP;
typedef struct { STAGE_STEP Step; } STAGE_CONTEXT, *PSTAGE_CONTEXT;

#define _In_
#define _Inout_
#define _Out_writes_(size)
#define TRUE 1
#define FALSE 0
#define UNICODE_NULL 0
#define MAX_PATH 260
#define SHA256_CHARS 65
#define UPDATE_ID_CHARS 39
#define STAGE_SPACE_MARGIN 0
#define STAGE_COPY_ATTEMPTS 3
#define ERROR_SUCCESS 0
#define ERROR_INVALID_DATA 13
#define ERROR_CRC 23
#define ERROR_READ_FAULT 30
#define ERROR_DISK_FULL 112
#define ERROR_CANCELLED 1223
#define FILE_ATTRIBUTE_HIDDEN 2
#define FILE_ATTRIBUTE_SYSTEM 4
#define UPDATE_STAGE_IMAGE L"LiberNT.iso"
#define UPDATE_STAGE_LOADER L"winload.efi"
#define UPDATE_IMAGE_LOADER L"loader"
#define UPDATE_DESCRIPTION L"LiberNT Setup"
#define STAGE_LOADER_PATH L"loader"
#define STAGE_IMAGE_PATH L"image"
#define FAILED(hr) ((hr) < 0)
#define HRESULT_CODE(hr) (hr)
#define DPRINT1(...) ((void)0)
#define _wcsicmp wcscasecmp
#define PUBLISHED L"aa"
#define DAMAGED L"bb"

static struct { ULONGLONG Size; PCWSTR Url, Sha256; } Update = { 100, L"url", PUBLISHED };
static int BadCopies, Copies, Handed, Checks, Failures;
static BOOL PlainPackage;
static WCHAR HandedHash[SHA256_CHARS];

#define IsSha256(text) 1
#define StagePath(name, path) ((void)(name), wcscpy(path, L"stage"))
#define DiscardUntrustedStage(path) ERROR_SUCCESS
#define RemoveStage() ERROR_SUCCESS
#define CreateStageDirectory(path) ERROR_SUCCESS
#define SetFileAttributesW(path, attributes) ((void)0)
#define GetDiskFreeSpaceExW(path, free, total, all) ((free)->QuadPart = 1000, 1)
#define DownloadFile(url, path, progress, context) 0
#define StageProgress(context, done, total) ((void)0)
#define GetFileAttributesExW(path, level, data) ((data)->nFileSizeHigh = 0, (data)->nFileSizeLow = 100, 1)
#define HashMatches(path, hash) 1
#define DeleteFileW(path) ((void)0)
#define IsPlainImageFile(path) PlainPackage
#define ExtractZipImage(zip, image, progress, context) (Copies++, ERROR_SUCCESS)
#define HashFile(path, text) (wcscpy(text, Copies <= BadCopies ? DAMAGED : PUBLISHED), 1)
#define ExtractImageFile(image, name, path) ERROR_SUCCESS
#define WriteStagedRequest(hash, entry, previous) ERROR_SUCCESS
#define OpenBcdStore(store) (*(store) = NULL, ERROR_SUCCESS)
#define AddBcdUpgradeEntry(store, text, loader, image, hash, volume, entry, previous) \
    (Handed++, wcscpy(HandedHash, hash), wcscpy(entry, L"id"), wcscpy(previous, L"old"), ERROR_SUCCESS)
#define RegCloseKey(store) ((void)(store))
#define SetCompletionCommand(enable) ((void)0)

#include "update_copy.h"

static void
Check(const char* Name, BOOL Plain, int Bad, DWORD Expected, int ExpectedCopies)
{
    STAGE_CONTEXT Context = { StageDownload };
    DWORD Error;

    PlainPackage = Plain;
    BadCopies = Bad;
    Copies = Handed = 0;
    HandedHash[0] = 0;
    Error = StageUpdate(&Context);
    Checks++;
    if (Error != Expected || Copies != ExpectedCopies || Handed != (Expected == ERROR_SUCCESS) ||
        (Plain && Handed && wcscmp(HandedHash, PUBLISHED) != 0))
    {
        printf("FAIL %s: error %u, %d copies, handed over %d times with %ls\n", Name, Error, Copies, Handed, HandedHash);
        Failures++;
    }
}

int main(void)
{
    Check("good copy", TRUE, 0, ERROR_SUCCESS, 1);
    Check("first copy bad", TRUE, 1, ERROR_SUCCESS, 2);
    Check("two copies bad", TRUE, 2, ERROR_SUCCESS, 3);
    Check("every copy bad", TRUE, 99, ERROR_CRC, 3);
    Check("zipped package", FALSE, 99, ERROR_SUCCESS, 1);
    printf("%d checks, %d failures\n", Checks, Failures);
    return Failures != 0;
}
