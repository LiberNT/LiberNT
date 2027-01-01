/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The year of a file whose line in an FTP listing has a time instead, all around the year
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define fd_set HostFdSet
#define select HostSelect
#define timeval host_timeval
#define u_long HostUlong
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>
#undef fd_set
#undef select
#undef timeval
#undef u_long
#undef FD_ZERO
#undef FD_SET
#undef FD_CLR
#undef FD_ISSET
#undef FD_SETSIZE

#define WINE_NO_TRACE_MSGS
#define ARRAY_SIZE ARRAYSIZE
#define stricmp strcasecmp
#define _atoi64 atoll
#include "dll/win32/wininet/ftp.c"
#include <hostcheck.h>

#define HOUR 36000000000LL
#define DAY (24 * HOUR)
#define EPOCH 134774

static LONGLONG Now;
static const char *Unread;
static char Line[MAX_REPLY_LEN];
static DWORD LastError;

static LONGLONG Time(int Year, int Month, int Day, int Hour, int Minute)
{
    struct tm Fields = { .tm_year = Year - 1900, .tm_mon = Month - 1, .tm_mday = Day, .tm_hour = Hour, .tm_min = Minute };

    return (timegm(&Fields) + EPOCH * 86400LL) * 10000000LL;
}

VOID WINAPI GetSystemTimeAsFileTime(LPFILETIME FileTime)
{
    FileTime->dwLowDateTime = (DWORD)Now;
    FileTime->dwHighDateTime = (DWORD)(Now >> 32);
}

BOOL WINAPI FileTimeToSystemTime(const FILETIME *FileTime, LPSYSTEMTIME SystemTime)
{
    const LONGLONG Value = ((LONGLONG)FileTime->dwHighDateTime << 32) | FileTime->dwLowDateTime;
    const time_t Seconds = Value / 10000000 - EPOCH * 86400LL;
    struct tm Fields;

    gmtime_r(&Seconds, &Fields);
    *SystemTime = (SYSTEMTIME){ Fields.tm_year + 1900, Fields.tm_mon + 1, Fields.tm_wday, Fields.tm_mday,
                                Fields.tm_hour, Fields.tm_min, Fields.tm_sec, Value / 10000 % 1000 };
    return TRUE;
}

/* A day that the month does not have is refused */
BOOL WINAPI SystemTimeToFileTime(const SYSTEMTIME *SystemTime, LPFILETIME FileTime)
{
    const LONGLONG Value = Time(SystemTime->wYear, SystemTime->wMonth, SystemTime->wDay, SystemTime->wHour, SystemTime->wMinute);
    SYSTEMTIME Back;

    FileTime->dwLowDateTime = (DWORD)Value;
    FileTime->dwHighDateTime = (DWORD)(Value >> 32);
    FileTimeToSystemTime(FileTime, &Back);
    if (Back.wMonth == SystemTime->wMonth && Back.wDay == SystemTime->wDay && Back.wHour == SystemTime->wHour)
        return TRUE;
    FileTime->dwLowDateTime = FileTime->dwHighDateTime = 0;
    return FALSE;
}

int WSAAPI select(int Count, fd_set *Read, fd_set *Write, fd_set *Except, const struct timeval *Timeout) { return 1; }
LPSTR INTERNET_GetResponseBuffer(void) { return Line; }
void INTERNET_SetLastError(DWORD Error) { LastError = Error; }
DWORD INTERNET_GetLastError(void) { return LastError; }

int sock_recv(int Socket, void *Buffer, size_t Length, int Flags)
{
    if (!*Unread)
        return 0;
    *(char *)Buffer = *Unread++;
    return 1;
}

LPSTR WINAPI StrStrIA(LPCSTR Text, LPCSTR Part) { return strcasestr(Text, Part); }

int WINAPI MultiByteToWideChar(UINT CodePage, DWORD Flags, LPCSTR From, int FromLength, LPWSTR To, int ToLength)
{
    const int Length = (int)strlen(From) + 1;
    int i;

    for (i = 0; To && i < Length; i++)
        To[i] = (UCHAR)From[i];
    return Length;
}

LPWSTR WINAPI lstrcpynW(LPWSTR To, LPCWSTR From, int Length)
{
    int i;

    for (i = 0; i < Length - 1 && From[i]; i++)
        To[i] = From[i];
    To[i] = 0;
    return To;
}

static VOID Check(const char *Date, LONGLONG Expected)
{
    FILEPROPERTIESW File = { 0 };
    WIN32_FIND_DATAW Found;
    SYSTEMTIME Clock, Seen;
    FILETIME FileTime;
    char Text[128];
    LONGLONG Value;

    snprintf(Text, sizeof(Text), "-rw-r--r--   1 owner    group           7 %s name\r\n", Date);
    Unread = Text;
    HOST_CHECK(FTP_ParseNextFile(1, NULL, &File) == ERROR_SUCCESS && File.lpszName);
    HOST_CHECK(FTP_ConvertFileProp(&File, &Found));
    free(File.lpszName);
    Value = ((LONGLONG)Found.ftLastWriteTime.dwHighDateTime << 32) | Found.ftLastWriteTime.dwLowDateTime;
    GetSystemTimeAsFileTime(&FileTime);
    FileTimeToSystemTime(&FileTime, &Clock);
    FileTimeToSystemTime(&Found.ftLastWriteTime, &Seen);
    HOST_CHECK_MSG(Value == Expected, "%s on %u-%u-%u %u:%02u is %u-%u-%u %u:%02u", Date, Clock.wYear, Clock.wMonth, Clock.wDay,
                   Clock.wHour, Clock.wMinute, Seen.wYear, Seen.wMonth, Seen.wDay, Seen.wHour, Seen.wMinute);
}

/* A server gives this line for a file of that time */
static VOID CheckHours(int Hours)
{
    static const char *Months[] = { "Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec" };
    const LONGLONG Value = Now + Hours * HOUR;
    FILETIME FileTime = { (DWORD)Value, (DWORD)(Value >> 32) };
    SYSTEMTIME Fields;
    char Date[32];

    FileTimeToSystemTime(&FileTime, &Fields);
    snprintf(Date, sizeof(Date), "%s %2u %02u:%02u", Months[Fields.wMonth - 1], Fields.wDay, Fields.wHour, Fields.wMinute);
    Check(Date, Time(Fields.wYear - (Hours > 12), Fields.wMonth, Fields.wDay, Fields.wHour, Fields.wMinute));
}

int main(void)
{
    static const int Hours[] = { -4800, -720, -24, -1, 0, 9, 10, 11, 12, 13, 14, 24, 720 };
    unsigned i;

    /* No leap day comes near */
    for (Now = Time(2025, 4, 1, 0, 30); Now < Time(2027, 1, 20, 0, 0); Now += 3 * HOUR)
        for (i = 0; i < ARRAYSIZE(Hours); i++)
            CheckHours(Hours[i]);

    Now = Time(2026, 12, 31, 20, 0);
    Check("Jan  1 07:00", Time(2027, 1, 1, 7, 0));
    Check("Jan  1 08:00", Time(2027, 1, 1, 8, 0));
    Check("Jan  1 08:01", Time(2026, 1, 1, 8, 1));
    Check("Dec 31 19:00", Time(2026, 12, 31, 19, 0));
    Check("Dec 31  2025", Time(2025, 12, 31, 0, 0));

    /* A leap day is in the year of the clock or it is no date */
    Now = Time(2028, 2, 28, 20, 30);
    Check("Feb 29 07:00", Time(2028, 2, 29, 7, 0));
    Check("Feb 29 10:30", Time(2028, 2, 29, 10, 30));
    Now = Time(2028, 12, 31, 8, 0);
    Check("Feb 29 07:00", Time(2028, 2, 29, 7, 0));
    Now = Time(2029, 4, 1, 3, 30);
    Check("Feb 29 07:00", Time(1980, 1, 1, 12, 0));
    Check("Feb 29  2028", Time(2028, 2, 29, 0, 0));
    Check("Feb 30  2004", Time(1980, 1, 1, 12, 0));
    return HOST_CHECK_DONE();
}
