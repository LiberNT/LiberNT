/*
 * PROJECT:     LiberNT host tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The log of the SMB client engine never outgrows its limit, and loses no line it has room for
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include <stdio.h>
static char Console[64];
static unsigned int ConsoleLines;
static int ToConsole(const char *Text, FILE *Stream)
{
    ConsoleLines += Stream == stderr;
    snprintf(Console, sizeof(Console), "%s", Text);
    return 0;
}
#define fputs ToConsole
#include "base/services/smbc/log.c"
#undef fputs
#include <hostcheck.h>

typedef struct _LOG_FILE {
    CHAR Data[SMBC_LOG_LIMIT + 1];
    ULONG Length;
    BOOL Open;
} LOG_FILE;

static LOG_FILE New, Old;
static ULONG Moves;
static BOOL Refuse;

DWORD WINAPI GetTickCount(VOID) { return 7; }
VOID WINAPI OutputDebugStringA(PCSTR Text) { }
VOID WINAPI AcquireSRWLockExclusive(PSRWLOCK Lock) { HOST_CHECK(Lock->Ptr == NULL); Lock->Ptr = Lock; }
VOID WINAPI ReleaseSRWLockExclusive(PSRWLOCK Lock) { HOST_CHECK(Lock->Ptr == Lock); Lock->Ptr = NULL; }

UINT WINAPI GetSystemDirectoryW(PWSTR Folder, UINT Count)
{
    lstrcpyW(Folder, L"S");
    return 1;
}

PWSTR WINAPI lstrcpyW(PWSTR Target, PCWSTR Source)
{
    PWSTR At = Target;

    while ((*At++ = *Source++) != 0) { }
    return Target;
}

PWSTR WINAPI lstrcatW(PWSTR Target, PCWSTR Source)
{
    PWSTR End = Target;

    while (*End)
        End++;
    lstrcpyW(End, Source);
    return Target;
}

static CHAR Descriptor[32];
static ULONG Descriptors;

BOOL WINAPI ConvertStringSecurityDescriptorToSecurityDescriptorW(PCWSTR Text, DWORD Revision, PSECURITY_DESCRIPTOR *Security,
                                                                 PULONG Size)
{
    ULONG i;

    HOST_CHECK(Revision == SDDL_REVISION_1);
    for (i = 0; Text[i] != 0 && i < sizeof(Descriptor) - 1; i++)
        Descriptor[i] = (CHAR)Text[i];
    Descriptor[i] = 0;
    Descriptors++;
    *Security = Descriptor;
    return TRUE;
}

HLOCAL WINAPI LocalFree(HLOCAL Memory)
{
    HOST_CHECK(Memory == Descriptor && Descriptors == 1);
    Descriptors--;
    return NULL;
}

HANDLE WINAPI CreateFileW(PCWSTR Name, DWORD Access, DWORD Share, LPSECURITY_ATTRIBUTES Security, DWORD Disposition,
                          DWORD Flags, HANDLE Template)
{
    HOST_CHECK(!New.Open && Name[2] == 's' && Name[7] == 'l');
    /* a log of what every user does is for the system and the administrators */
    HOST_CHECK(Security != NULL && Security->lpSecurityDescriptor == Descriptor &&
               strcmp(Descriptor, "D:P(A;;FA;;;SY)(A;;FA;;;BA)") == 0);
    if (Refuse)
        return INVALID_HANDLE_VALUE;
    if (Disposition == CREATE_ALWAYS)
        New.Length = 0;
    New.Open = TRUE;
    return &New;
}

BOOL WINAPI GetFileSizeEx(HANDLE File, PLARGE_INTEGER Size)
{
    Size->QuadPart = New.Length;
    return TRUE;
}

BOOL WINAPI CloseHandle(HANDLE File)
{
    HOST_CHECK(File == &New && New.Open);
    New.Open = FALSE;
    return TRUE;
}

BOOL WINAPI MoveFileExW(PCWSTR From, PCWSTR To, DWORD Flags)
{
    HOST_CHECK(!New.Open && Flags == MOVEFILE_REPLACE_EXISTING && From[7] == 'l' && To[7] == 'o');
    memcpy(&Old, &New, sizeof(Old));
    Moves++;
    return TRUE;
}

BOOL WINAPI WriteFile(HANDLE File, LPCVOID Data, DWORD Length, LPDWORD Written, LPOVERLAPPED Overlapped)
{
    HOST_CHECK(File == &New && New.Open && g_LogLock.Ptr != NULL);
    HOST_CHECK(New.Length + Length <= SMBC_LOG_LIMIT && ((PCSTR)Data)[Length - 1] == '\n');
    if (New.Length + Length > SMBC_LOG_LIMIT)
        return FALSE;
    memcpy(New.Data + New.Length, Data, Length);
    New.Length += Length;
    *Written = Length;
    return TRUE;
}

static BOOL Ends(const LOG_FILE *File, PCSTR Text)
{
    ULONG Length = (ULONG)strlen(Text);

    return File->Length >= Length && !memcmp(File->Data + File->Length - Length, Text, Length);
}

int main(void)
{
    static CHAR Long[2000];
    ULONG i, Limit;

    SmbcLog("nobody opened it\n");
    HOST_CHECK(New.Length == 0);
    SmbcLogOpen();
    SmbcLog("line %d\n", 1);
    SmbcLog("line %d\n", 2);
    HOST_CHECK(New.Length == 18 && Ends(&New, "7 line 1\n7 line 2\n"));

    /* a line that is too long is cut, not lost */
    memset(Long, 'x', sizeof(Long) - 1);
    SmbcLog("%s\n", Long);
    HOST_CHECK(New.Length == 18 + 599 && Ends(&New, "xxx\n"));

    /* what an earlier start of the service left counts too */
    SmbcLogClose();
    HOST_CHECK(!New.Open);
    SmbcLogOpen();
    HOST_CHECK(g_LogSize == New.Length && New.Length == 18 + 599);

    /* the last line that fits, and the first that does not */
    Limit = (SMBC_LOG_LIMIT - New.Length) / 9;
    for (i = 0; i < Limit; i++)
        SmbcLog("line 3\n");
    HOST_CHECK(Moves == 0 && New.Length + 9 > SMBC_LOG_LIMIT);
    SmbcLog("line 4\n");
    HOST_CHECK(Moves == 1 && New.Length == 9 && Ends(&New, "7 line 4\n") && Ends(&Old, "7 line 3\n"));
    for (i = 0; i < 3 * (SMBC_LOG_LIMIT / 9); i++)
        SmbcLog("line 5\n");
    HOST_CHECK(Moves == 4 && Ends(&New, "7 line 5\n"));

    /* a disk that takes no new file ends the log, not the engine */
    Refuse = TRUE;
    for (i = 0; i < SMBC_LOG_LIMIT / 9 + 1; i++)
        SmbcLog("line 6\n");
    HOST_CHECK(!New.Open && Moves == 5);
    SmbcLogClose();

    /* a command says it to its user as well */
    HOST_CHECK(ConsoleLines == 0);
    SmbcLogToConsole();
    SmbcLog("line %d\n", 7);
    HOST_CHECK(ConsoleLines == 1 && strcmp(Console, "line 7\n") == 0);
    return HOST_CHECK_DONE();
}
