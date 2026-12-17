/*
 * PROJECT:     LiberNT FS utility tool
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     FSutil file handling
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "fsutil.h"
#include <errno.h>

/* TODO: the other FILE subcommands (findBySID, layout, queryAllocRanges, setEOF, setValidData, ...) */
static HandlerProc CreateNewMain;
static HandlerItem HandlersList[] =
{
    { CreateNewMain, _T("createNew"), _T("Creates a new file of a specified size") },
};

static void
PrintCreateNewUsage(void)
{
    _ftprintf(stdout, _T("Usage: fsutil file createNew <filename> <length>\n"));
    _ftprintf(stdout, _T("   Eg: fsutil file createNew C:\\testfile.txt 1000\n"));
}

static int
PrintFileError(DWORD Error)
{
    TCHAR *String;

    if (FormatMessage(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS,
                      NULL, Error, 0, (TCHAR *)&String, 0, NULL) != 0)
    {
        _ftprintf(stdout, _T("Error %lu: %s"), Error, String);
        LocalFree(String);
    }
    else
    {
        _ftprintf(stdout, _T("Error %lu\n"), Error);
    }
    return 1;
}

static BOOL
ParseLength(const TCHAR *String, PLARGE_INTEGER Length)
{
    TCHAR *End;
    unsigned __int64 Value;

    if (*String == _T('-'))
        return FALSE;
    errno = 0;
    Value = _tcstoui64(String, &End, 0);
    if (End == String || *End != _T('\0') || errno == ERANGE || Value > MAXLONGLONG)
        return FALSE;
    Length->QuadPart = (LONGLONG)Value;
    return TRUE;
}

static int
CreateNewMain(int argc, const TCHAR *argv[])
{
    TCHAR FullName[MAX_PATH];
    FILE_END_OF_FILE_INFO EndOfFile;
    HANDLE File;
    DWORD Error;

    if (argc == 1)
    {
        PrintCreateNewUsage();
        return 0;
    }
    if (argc != 3 || !ParseLength(argv[2], &EndOfFile.EndOfFile))
    {
        PrintCreateNewUsage();
        return 1;
    }

    if (GetFullPathName(argv[1], ARRAYSIZE(FullName), FullName, NULL) == 0)
        return PrintFileError(GetLastError());

    File = CreateFile(FullName, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
    if (File == INVALID_HANDLE_VALUE)
        return PrintFileError(GetLastError());

    if (!SetFileInformationByHandle(File, FileEndOfFileInfo, &EndOfFile, sizeof(EndOfFile)))
    {
        Error = GetLastError();
        CloseHandle(File);
        DeleteFile(FullName);
        return PrintFileError(Error);
    }

    CloseHandle(File);
    _ftprintf(stdout, _T("File %s is created\n"), FullName);
    return 0;
}

static void
PrintUsage(const TCHAR *Command)
{
    PrintDefaultUsage(_T(" FILE "), Command, (HandlerItem *)&HandlersList,
                      (sizeof(HandlersList) / sizeof(HandlersList[0])));
}

int
FileMain(int argc, const TCHAR *argv[])
{
    return FindHandler(argc, argv, (HandlerItem *)&HandlersList,
                       (sizeof(HandlersList) / sizeof(HandlersList[0])),
                       PrintUsage);
}
