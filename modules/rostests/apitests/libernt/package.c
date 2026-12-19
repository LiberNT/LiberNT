/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests that a downloaded update is accepted as a zipped or a plain installation image
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define WIN32_NO_STATUS
#include <apitest.h>
#include <windows.h>
#include <strsafe.h>
#include "../../../../base/setup/libernt/update.h"

#define IMAGE_SIZE          (18 * 2048)
#define IMAGE_DESCRIPTOR    (16 * 2048)
#define FREE_SPACE_NEEDED   (65 * 1024 * 1024)
#define LOCAL_SIZE          30
#define CENTRAL_SIZE        46
#define END_SIZE            22
#define ENTRY_NAME          "LiberNT.iso"
#define ENTRY_NAME_SIZE     (sizeof(ENTRY_NAME) - 1)
#define PACKAGE_SIZE        (LOCAL_SIZE + ENTRY_NAME_SIZE + IMAGE_SIZE + CENTRAL_SIZE + ENTRY_NAME_SIZE + END_SIZE)

HANDLE ProcessHeap;

static BYTE Image[IMAGE_SIZE], Package[PACKAGE_SIZE], Content[PACKAGE_SIZE + 1];
static WCHAR PackagePath[MAX_PATH], ImagePath[MAX_PATH];

static VOID
Put16(PBYTE Data, USHORT Value)
{
    Data[0] = (BYTE)Value;
    Data[1] = (BYTE)(Value >> 8);
}

static VOID
Put32(PBYTE Data, ULONG Value)
{
    Put16(Data, (USHORT)Value);
    Put16(Data + 2, (USHORT)(Value >> 16));
}

static ULONG
Crc32(const BYTE* Data, ULONG Size)
{
    ULONG Crc = 0xFFFFFFFF, Index, Bit;

    for (Index = 0; Index < Size; Index++)
    {
        Crc ^= Data[Index];
        for (Bit = 0; Bit < 8; Bit++)
            Crc = (Crc >> 1) ^ ((Crc & 1) ? 0xEDB88320 : 0);
    }
    return ~Crc;
}

static VOID
BuildImage(VOID)
{
    ULONG Index;

    for (Index = 0; Index < IMAGE_SIZE; Index++)
        Image[Index] = (BYTE)(Index * 7 + (Index >> 8));
    Image[IMAGE_DESCRIPTOR] = 1;
    CopyMemory(Image + IMAGE_DESCRIPTOR + 1, "CD001\1", 6);
}

static VOID
BuildPackage(VOID)
{
    PBYTE Central = Package + LOCAL_SIZE + ENTRY_NAME_SIZE + IMAGE_SIZE;
    PBYTE End = Central + CENTRAL_SIZE + ENTRY_NAME_SIZE;
    ULONG Crc = Crc32(Image, IMAGE_SIZE);

    ZeroMemory(Package, sizeof(Package));
    Put32(Package, 0x04034b50);
    Put32(Package + 14, Crc);
    Put32(Package + 18, IMAGE_SIZE);
    Put32(Package + 22, IMAGE_SIZE);
    Put16(Package + 26, ENTRY_NAME_SIZE);
    CopyMemory(Package + LOCAL_SIZE, ENTRY_NAME, ENTRY_NAME_SIZE);
    CopyMemory(Package + LOCAL_SIZE + ENTRY_NAME_SIZE, Image, IMAGE_SIZE);
    Put32(Central, 0x02014b50);
    Put32(Central + 16, Crc);
    Put32(Central + 20, IMAGE_SIZE);
    Put32(Central + 24, IMAGE_SIZE);
    Put16(Central + 28, ENTRY_NAME_SIZE);
    CopyMemory(Central + CENTRAL_SIZE, ENTRY_NAME, ENTRY_NAME_SIZE);
    Put32(End, 0x06054b50);
    Put16(End + 8, 1);
    Put16(End + 10, 1);
    Put32(End + 12, CENTRAL_SIZE + ENTRY_NAME_SIZE);
    Put32(End + 16, (ULONG)(Central - Package));
}

static BOOL
WritePackage(const BYTE* Data, DWORD Size)
{
    HANDLE File;
    DWORD Written = 0;
    BOOL Success;

    File = CreateFileW(PackagePath, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (File == INVALID_HANDLE_VALUE)
        return FALSE;
    Success = WriteFile(File, Data, Size, &Written, NULL) && Written == Size;
    CloseHandle(File);
    return Success;
}

static VOID
CheckAccepted(PCSTR Name, const BYTE* Data, DWORD Size)
{
    HANDLE File;
    DWORD Error, Read = 0;

    DeleteFileW(ImagePath);
    ok(WritePackage(Data, Size), "%s: the package was not written, error %lu\n", Name, GetLastError());
    Error = ExtractZipImage(PackagePath, ImagePath, NULL, NULL);
    ok(Error == ERROR_SUCCESS, "%s: got error %lu\n", Name, Error);

    File = CreateFileW(ImagePath, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    ok(File != INVALID_HANDLE_VALUE, "%s: no image, error %lu\n", Name, GetLastError());
    if (File != INVALID_HANDLE_VALUE)
    {
        ok(ReadFile(File, Content, sizeof(Content), &Read, NULL), "%s: read error %lu\n", Name, GetLastError());
        CloseHandle(File);
    }
    ok(Read == IMAGE_SIZE, "%s: the image has %lu bytes\n", Name, Read);
    ok(Read == IMAGE_SIZE && memcmp(Content, Image, IMAGE_SIZE) == 0, "%s: the image differs\n", Name);
}

static VOID
CheckRefused(PCSTR Name, const BYTE* Data, DWORD Size)
{
    DWORD Error;

    DeleteFileW(ImagePath);
    ok(WritePackage(Data, Size), "%s: the package was not written, error %lu\n", Name, GetLastError());
    Error = ExtractZipImage(PackagePath, ImagePath, NULL, NULL);
    ok(Error == ERROR_INVALID_DATA, "%s: got error %lu\n", Name, Error);
    ok(GetFileAttributesW(ImagePath) == INVALID_FILE_ATTRIBUTES, "%s: an image was left\n", Name);
}

START_TEST(package)
{
    WCHAR Directory[MAX_PATH];
    ULARGE_INTEGER FreeBytes;

    ProcessHeap = GetProcessHeap();
    if (!GetTempPathW(ARRAYSIZE(Directory), Directory) ||
        !GetTempFileNameW(Directory, L"pkg", 0, PackagePath) ||
        FAILED(StringCchPrintfW(ImagePath, ARRAYSIZE(ImagePath), L"%s.iso", PackagePath)))
    {
        skip("No temporary file\n");
        return;
    }

    if (!GetDiskFreeSpaceExW(Directory, &FreeBytes, NULL, NULL) || FreeBytes.QuadPart < FREE_SPACE_NEEDED)
    {
        skip("%S has too little free space for an update\n", Directory);
        DeleteFileW(PackagePath);
        return;
    }

    BuildImage();
    BuildPackage();
    CheckAccepted("zip", Package, PACKAGE_SIZE);
    CheckAccepted("iso", Image, IMAGE_SIZE);
    CheckRefused("truncated zip", Package, PACKAGE_SIZE - END_SIZE);
    CheckRefused("truncated iso", Image, IMAGE_DESCRIPTOR + 4);
    Image[IMAGE_DESCRIPTOR] = 2;
    CheckRefused("no primary descriptor", Image, IMAGE_SIZE);
    CheckRefused("empty", Image, 0);

    DeleteFileW(PackagePath);
    DeleteFileW(ImagePath);
}
