/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     A staged update image that differs from the published one is copied again and never handed to the boot loader
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "updagent.h"

#define PUBLISHED 0xaa
#define DAMAGED 0xbb

static int BadCopies, Copies, Handed, Requested;
static BOOL PlainPackage;
static WCHAR HandedHash[SHA256_CHARS];

BOOL IsPlainImageFile(PCWSTR Path) { return PlainPackage; }
DWORD DiscardUntrustedStage(PCWSTR Path) { return ERROR_SUCCESS; }
DWORD CreateStageDirectory(PCWSTR Path) { return ERROR_SUCCESS; }
DWORD ExtractImageFile(PCWSTR Image, PCWSTR Name, PCWSTR Path) { return ERROR_SUCCESS; }
DWORD OpenBcdStore(PHKEY Store) { *Store = NULL; return ERROR_SUCCESS; }

DWORD
ExtractZipImage(PCWSTR Zip, PCWSTR Path, PUPDATE_PROGRESS Progress, PVOID Context)
{
    ImageContent = ++Copies <= BadCopies ? DAMAGED : PUBLISHED;
    return ERROR_SUCCESS;
}

DWORD
AddBcdUpgradeEntry(HKEY Store, PCWSTR Description, PCWSTR Loader, PCWSTR Image, PCWSTR Hash, PCWSTR Volume, PWSTR Entry, PWSTR Previous)
{
    ++Handed;
    wcscpy(HandedHash, Hash);
    wcscpy(Entry, L"id");
    wcscpy(Previous, L"old");
    return ERROR_SUCCESS;
}

BOOL WINAPI RemoveDirectoryW(LPCWSTR Path) { return TRUE; }
BOOL WINAPI SetFileAttributesW(LPCWSTR Path, DWORD Attributes) { return TRUE; }

BOOL WINAPI
GetDiskFreeSpaceExW(LPCWSTR Path, PULARGE_INTEGER Free, PULARGE_INTEGER Total, PULARGE_INTEGER All)
{
    Free->QuadPart = MAXLONGLONG;
    return TRUE;
}

BOOL WINAPI
GetFileAttributesExW(LPCWSTR Path, GET_FILEEX_INFO_LEVELS Level, LPVOID Information)
{
    ZeroMemory(Information, sizeof(WIN32_FILE_ATTRIBUTE_DATA));
    ((LPWIN32_FILE_ATTRIBUTE_DATA)Information)->nFileSizeLow = 100;
    return TRUE;
}

BOOL WINAPI
WritePrivateProfileStringW(LPCWSTR Section, LPCWSTR Key, LPCWSTR Value, LPCWSTR File)
{
    if (Value && !wcscmp(Key, L"ImageSha256"))
        ++Requested;
    return TRUE;
}

LPVOID WINAPI VirtualAlloc(LPVOID Address, SIZE_T Size, DWORD Type, DWORD Protect) { return calloc(1, Size); }
BOOL WINAPI VirtualFree(LPVOID Address, SIZE_T Size, DWORD Type) { free(Address); return TRUE; }

NTSTATUS WINAPI BCryptOpenAlgorithmProvider(BCRYPT_ALG_HANDLE *Algorithm, LPCWSTR Name, LPCWSTR Provider, DWORD Flags) { *Algorithm = (PVOID)1; return STATUS_SUCCESS; }
NTSTATUS WINAPI BCryptCloseAlgorithmProvider(BCRYPT_ALG_HANDLE Algorithm, ULONG Flags) { return STATUS_SUCCESS; }
NTSTATUS WINAPI BCryptCreateHash(BCRYPT_ALG_HANDLE Algorithm, BCRYPT_HASH_HANDLE *Hash, PUCHAR Object, ULONG Size, PUCHAR Secret, ULONG Length, ULONG Flags) { *Hash = (PVOID)1; return STATUS_SUCCESS; }
NTSTATUS WINAPI BCryptHashData(BCRYPT_HASH_HANDLE Hash, PUCHAR Data, ULONG Size, ULONG Flags) { Hashed = *Data; return STATUS_SUCCESS; }
NTSTATUS WINAPI BCryptFinishHash(BCRYPT_HASH_HANDLE Hash, PUCHAR Output, ULONG Size, ULONG Flags) { memset(Output, Hashed, Size); return STATUS_SUCCESS; }
NTSTATUS WINAPI BCryptDestroyHash(BCRYPT_HASH_HANDLE Hash) { return STATUS_SUCCESS; }

static void
Check(const char *Name, BOOL Plain, int Bad, DWORD Expected, int ExpectedCopies)
{
    STAGE_CONTEXT Context = { NULL, StageDownload };
    DWORD Error;

    PlainPackage = Plain;
    PackageHash = PUBLISHED;
    BadCopies = Bad;
    Copies = Handed = Requested = 0;
    HandedHash[0] = 0;
    Error = StageUpdate(&Context);
    HOST_CHECK_MSG(Error == Expected, "%s: error %u", Name, (unsigned)Error);
    HOST_CHECK_MSG(Copies == ExpectedCopies, "%s: %d copies", Name, Copies);
    HOST_CHECK_MSG(Handed == (Expected == ERROR_SUCCESS), "%s: handed over %d times", Name, Handed);
    HOST_CHECK_MSG(Requested == 2 * (Expected == ERROR_SUCCESS), "%s: request written %d times", Name, Requested);
    if (Plain && Handed)
        HOST_CHECK_MSG(!wcscmp(HandedHash, Update.Sha256), "%s: another hash was handed over", Name);
}

int main(void)
{
    ULONG Index;

    Update.Size = 100;
    wcscpy(Update.Url, L"url");
    for (Index = 0; Index < SHA256_CHARS - 1; Index++)
        Update.Sha256[Index] = L'a';
    Check("good copy", TRUE, 0, ERROR_SUCCESS, 1);
    Check("first copy bad", TRUE, 1, ERROR_SUCCESS, 2);
    Check("two copies bad", TRUE, 2, ERROR_SUCCESS, 3);
    Check("every copy bad", TRUE, 99, ERROR_CRC, 3);
    Check("zipped package", FALSE, 99, ERROR_SUCCESS, 1);
    return HOST_CHECK_DONE();
}
