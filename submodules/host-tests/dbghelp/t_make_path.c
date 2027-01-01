/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The directories MakeSureDirectoryPathExists makes, and the paths it refuses
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <wctype.h>
#include "dll/win32/dbghelp/path.c"
#include <hostcheck.h>

#define UNTOUCHED 0xdead

DWORD dbghelp_options;

static DWORD LastError;
static char Made[256];
static ULONG Allocations;
static BOOL LateDirectory;

HANDLE WINAPI GetProcessHeap(VOID)
{
    return (HANDLE)(ULONG_PTR)0x1000;
}

LPVOID WINAPI HeapAlloc(HANDLE Heap, DWORD Flags, SIZE_T Bytes)
{
    (void)Heap; (void)Flags;
    Allocations++;
    return malloc(Bytes);
}

BOOL WINAPI HeapFree(HANDLE Heap, DWORD Flags, LPVOID Block)
{
    (void)Heap; (void)Flags;
    Allocations--;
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

/* Code page 932 */
BOOL WINAPI IsDBCSLeadByte(BYTE Char)
{
    return (Char >= 0x81 && Char <= 0x9f) || (Char >= 0xe0 && Char <= 0xfc);
}

/* C:, C:\ and C:\dir are directories, C:\file is a file, and Q: does not exist */
static DWORD Lookup(LPCSTR Path)
{
    char Name[256];
    size_t Length;

    strcpy(Name, Path);
    for (Length = strlen(Name); Length && Name[Length - 1] == '\\'; Length--)
        Name[Length - 1] = 0;
    if (!strcmp(Name, "C:") || !strcmp(Name, "C:\\dir") || !strcmp(Name, "\\\\server\\share\\dir") || !strcmp(Name, "dir"))
        return FILE_ATTRIBUTE_DIRECTORY;
    if (!strcmp(Name, "C:\\file"))
        return FILE_ATTRIBUTE_ARCHIVE;
    return INVALID_FILE_ATTRIBUTES;
}

DWORD WINAPI GetFileAttributesA(LPCSTR Path)
{
    DWORD Attributes = Lookup(Path);

    if (Attributes == INVALID_FILE_ATTRIBUTES)
        SetLastError(*Path ? ERROR_FILE_NOT_FOUND : ERROR_PATH_NOT_FOUND);
    return Attributes;
}

BOOL WINAPI CreateDirectoryA(LPCSTR Path, LPSECURITY_ATTRIBUTES Security)
{
    size_t Length = strlen(Path);

    (void)Security;
    if (!*Path || !strncmp(Path, "Q:", 2))
    {
        SetLastError(ERROR_PATH_NOT_FOUND);
        return FALSE;
    }
    if (LateDirectory || Lookup(Path) != INVALID_FILE_ATTRIBUTES)
    {
        SetLastError(ERROR_ALREADY_EXISTS);
        return FALSE;
    }
    strcat(Made, Path);
    if (Path[Length - 1] == '\\')
        Made[strlen(Made) - 1] = 0;
    strcat(Made, "|");
    return TRUE;
}

static VOID Check(const char *Path, BOOL Expected, DWORD Error, const char *Directories)
{
    BOOL Result;

    Made[0] = 0;
    LastError = UNTOUCHED;
    Result = MakeSureDirectoryPathExists(Path);
    HOST_CHECK_MSG(!Result == !Expected, "%s: result %d", Path ? Path : "NULL", Result);
    if (!Expected || Error == UNTOUCHED)
        HOST_CHECK_MSG(LastError == Error, "%s: error %#x", Path ? Path : "NULL", LastError);
    HOST_CHECK_MSG(!strcmp(Made, Directories), "%s: made %s", Path ? Path : "NULL", Made);
    HOST_CHECK_MSG(!Allocations, "%s: %u blocks left", Path ? Path : "NULL", Allocations);
}

int main(void)
{
    Check("", FALSE, ERROR_INVALID_PARAMETER, "");

    Check("C:\\", TRUE, UNTOUCHED, "");
    Check("C:", TRUE, UNTOUCHED, "");
    Check("C:\\dir\\", TRUE, UNTOUCHED, "");
    Check("C:\\dir\\name", TRUE, UNTOUCHED, "");
    Check("name", TRUE, UNTOUCHED, "");
    Check("C:/a/b", TRUE, UNTOUCHED, "");
    Check("Q:\\a", TRUE, UNTOUCHED, "");

    Check("C:\\a\\b\\", TRUE, 0, "C:\\a|C:\\a\\b|");
    Check("C:\\dir\\b\\name", TRUE, 0, "C:\\dir\\b|");
    Check("C:a\\", TRUE, 0, "C:a|");
    Check("a\\b\\", TRUE, 0, "a|a\\b|");
    Check("dir\\b\\", TRUE, 0, "dir\\b|");

    Check("C:\\file\\", FALSE, UNTOUCHED, "");
    Check("C:\\file\\a\\", FALSE, UNTOUCHED, "");
    Check("C:\\file", TRUE, UNTOUCHED, "");

    Check("Q:\\a\\", FALSE, ERROR_PATH_NOT_FOUND, "");
    Check("\\", FALSE, ERROR_PATH_NOT_FOUND, "");
    Check("\\a\\", FALSE, ERROR_PATH_NOT_FOUND, "");

    Check("\\\\", TRUE, UNTOUCHED, "");
    Check("\\\\server", TRUE, UNTOUCHED, "");
    Check("\\\\server\\", TRUE, UNTOUCHED, "");
    Check("\\\\server\\share\\", TRUE, UNTOUCHED, "");
    Check("\\\\server\\share\\dir\\", TRUE, UNTOUCHED, "");
    Check("\\\\server\\share\\a\\", TRUE, 0, "\\\\server\\share\\a|");
    Check("\\\\?\\C:\\", TRUE, UNTOUCHED, "");
    Check("\\\\?\\C:\\a\\", TRUE, 0, "\\\\?\\C:\\a|");

    /* The second byte of a character is no separator */
    Check("C:\\\x83\\a\\", TRUE, 0, "C:\\\x83\\a|");

    LateDirectory = TRUE;
    Check("C:\\a\\b\\", TRUE, 0, "");
    LateDirectory = FALSE;

    Check(NULL, FALSE, ERROR_INVALID_PARAMETER, "");

    return HOST_CHECK_DONE();
}
