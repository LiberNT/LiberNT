/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     What FtpFindFirstFile makes of the lines a server sends for a directory
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <winsock2.h>
#include <wininet.h>
#include <stdio.h>

typedef struct _LISTED_FILE
{
    PCSTR Line;
    PCSTR Name;
    WORD Year, Month, Day, Hour, Minute;
    DWORD Attributes;
    ULONGLONG Size;
} LISTED_FILE;

static const LISTED_FILE g_Dos[] =
{
    { "07-13-03  12:00AM                    1 midnight", "midnight", 2003, 7, 13, 0, 0, FILE_ATTRIBUTE_NORMAL, 1 },
    { "07-13-03  12:55AM                    2 aftermidnight", "aftermidnight", 2003, 7, 13, 0, 55, FILE_ATTRIBUTE_NORMAL, 2 },
    { "07-13-03  01:05AM                    3 morning", "morning", 2003, 7, 13, 1, 5, FILE_ATTRIBUTE_NORMAL, 3 },
    { "07-13-03  11:59AM                    4 beforenoon", "beforenoon", 2003, 7, 13, 11, 59, FILE_ATTRIBUTE_NORMAL, 4 },
    { "07-13-03  12:00PM                    5 noon", "noon", 2003, 7, 13, 12, 0, FILE_ATTRIBUTE_NORMAL, 5 },
    { "07-13-03  12:55PM                    6 afternoon", "afternoon", 2003, 7, 13, 12, 55, FILE_ATTRIBUTE_NORMAL, 6 },
    { "07-13-03  01:05PM                    7 day", "day", 2003, 7, 13, 13, 5, FILE_ATTRIBUTE_NORMAL, 7 },
    { "07-13-03  11:59PM       <DIR>          late", "late", 2003, 7, 13, 23, 59, FILE_ATTRIBUTE_DIRECTORY, 0 },
    { "02-29-96  08:30AM             12656686 leapday", "leapday", 1996, 2, 29, 8, 30, FILE_ATTRIBUTE_NORMAL, 12656686 },
    { "12-31-99  11:59PM           5000000000 large", "large", 1999, 12, 31, 23, 59, FILE_ATTRIBUTE_NORMAL, 5000000000ULL },
    { "01-01-00  12:00AM                    8 two words.txt", "two words.txt", 2000, 1, 1, 0, 0, FILE_ATTRIBUTE_NORMAL, 8 },
    { "01-01-00  12:00AM       <DIR>          a  b   c", "a  b   c", 2000, 1, 1, 0, 0, FILE_ATTRIBUTE_DIRECTORY, 0 },
    { "07-13-49  01:05AM                    3 year49", "year49", 2049, 7, 13, 1, 5, FILE_ATTRIBUTE_NORMAL, 3 },
    { "07-13-50  01:05AM                    3 year50", "year50", 2050, 7, 13, 1, 5, FILE_ATTRIBUTE_NORMAL, 3 },
    { "07-13-69  01:05AM                    3 year69", "year69", 2069, 7, 13, 1, 5, FILE_ATTRIBUTE_NORMAL, 3 },
    { "07-13-70  01:05AM                    3 year70", "year70", 2070, 7, 13, 1, 5, FILE_ATTRIBUTE_NORMAL, 3 },
    { "07-13-79  01:05AM                    3 year79", "year79", 2079, 7, 13, 1, 5, FILE_ATTRIBUTE_NORMAL, 3 },
    { "07-13-80  01:05AM                    3 year80", "year80", 1980, 7, 13, 1, 5, FILE_ATTRIBUTE_NORMAL, 3 },
    { "07-13-2003  01:05AM                    3 year2003", "year2003", 2003, 7, 13, 1, 5, FILE_ATTRIBUTE_NORMAL, 3 },
    { "07-13-03  13:05                      3 hours24", "hours24", 2003, 7, 13, 13, 5, FILE_ATTRIBUTE_NORMAL, 3 },
    { "07-13-03  01:05AM                    3 trailing  ", "trailing  ", 2003, 7, 13, 1, 5, FILE_ATTRIBUTE_NORMAL, 3 },
};

static const LISTED_FILE g_Unix[] =
{
    { "-rw-r--r--   1 owner    group         512 Sep 28  1995 plain", "plain", 1995, 9, 28, 0, 0, FILE_ATTRIBUTE_NORMAL, 512 },
    { "drwxr-xr-x   2 owner    group        4096 Jan  1  2001 folder", "folder", 2001, 1, 1, 0, 0, FILE_ATTRIBUTE_DIRECTORY, 4096 },
    { "-rw-r--r--   1 owner    group           9 Feb 29  2004 two words.txt", "two words.txt", 2004, 2, 29, 0, 0, FILE_ATTRIBUTE_NORMAL, 9 },
    { "-rw-r--r--   1 owner    group  5000000000 Dec 31  1999 large", "large", 1999, 12, 31, 0, 0, FILE_ATTRIBUTE_NORMAL, 5000000000ULL },
    { "lrwxrwxrwx   1 owner    group           7 Sep 28  1995 link -> plain", "link", 1995, 9, 28, 0, 0, 0, 7 },
    { "-rw-r--r--   1 owner    group           7 Sep 28  1995 arrow -> plain", "arrow -> plain", 1995, 9, 28, 0, 0, FILE_ATTRIBUTE_NORMAL, 7 },
    { "-rw-r--r--   1 owner    group           7 Sep 28  1995   leading", "leading", 1995, 9, 28, 0, 0, FILE_ATTRIBUTE_NORMAL, 7 },
    { "-rw-r--r--   1 owner    group           7 Sep 28  1995 trailing  ", "trailing  ", 1995, 9, 28, 0, 0, FILE_ATTRIBUTE_NORMAL, 7 },
    { "-r--r--r--   1 owner    group           7 Sep 28  1995 readonly", "readonly", 1995, 9, 28, 0, 0, FILE_ATTRIBUTE_NORMAL, 7 },
    { "-rw-r--r--   1 owner    group           7 Feb 30  2004 nosuchday", "nosuchday", 1980, 1, 1, 12, 0, FILE_ATTRIBUTE_NORMAL, 7 },
};

static SOCKET g_Listener, g_Data;
static const LISTED_FILE *g_Files;
static ULONG g_Count;

static SOCKET ListenOnLoopback(USHORT *Port)
{
    struct sockaddr_in Address = { 0 };
    int Length = sizeof(Address);
    SOCKET Listener = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);

    Address.sin_family = AF_INET;
    Address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (Listener == INVALID_SOCKET || bind(Listener, (struct sockaddr *)&Address, sizeof(Address)) ||
        listen(Listener, 5) || getsockname(Listener, (struct sockaddr *)&Address, &Length))
    {
        if (Listener != INVALID_SOCKET)
            closesocket(Listener);
        return INVALID_SOCKET;
    }
    *Port = ntohs(Address.sin_port);
    return Listener;
}

static VOID Reply(SOCKET Client, PCSTR Text)
{
    send(Client, Text, (int)strlen(Text), 0);
}

static VOID SendListing(SOCKET Client)
{
    SOCKET Data = accept(g_Data, NULL, NULL);
    ULONG i;

    Reply(Client, "150 Opening data connection.\r\n");
    for (i = 0; i < g_Count; i++)
    {
        Reply(Data, g_Files[i].Line);
        Reply(Data, "\r\n");
    }
    shutdown(Data, SD_SEND);
    closesocket(Data);
    Reply(Client, "226 Transfer complete.\r\n");
}

static VOID Answer(SOCKET Client, PCSTR Command)
{
    CHAR Text[128];
    USHORT Port;

    if (!_strnicmp(Command, "USER", 4))
        Reply(Client, "331 Password required.\r\n");
    else if (!_strnicmp(Command, "PASS", 4))
        Reply(Client, "230 Logged in.\r\n");
    else if (!_strnicmp(Command, "PASV", 4))
    {
        g_Data = ListenOnLoopback(&Port);
        ok(g_Data != INVALID_SOCKET, "no socket for the data, error %d\n", WSAGetLastError());
        if (g_Data == INVALID_SOCKET)
        {
            Reply(Client, "425 No data connection.\r\n");
            return;
        }
        sprintf(Text, "227 Entering Passive Mode (127,0,0,1,%u,%u).\r\n", Port >> 8, Port & 0xFF);
        Reply(Client, Text);
    }
    else if (!_strnicmp(Command, "LIST", 4))
    {
        SendListing(Client);
        closesocket(g_Data);
    }
    else if (!_strnicmp(Command, "PWD", 3))
        Reply(Client, "257 \"/\" is the current directory.\r\n");
    else if (!_strnicmp(Command, "TYPE", 4) || !_strnicmp(Command, "CWD", 3) || !_strnicmp(Command, "NOOP", 4))
        Reply(Client, "200 Command successful.\r\n");
    else if (!_strnicmp(Command, "QUIT", 4))
        Reply(Client, "221 Goodbye.\r\n");
    else
        Reply(Client, "502 Command not implemented.\r\n");
}

static DWORD WINAPI ServerThread(LPVOID Parameter)
{
    CHAR Command[512];
    SOCKET Client;
    int Length;

    while ((Client = accept(g_Listener, NULL, NULL)) != INVALID_SOCKET)
    {
        Reply(Client, "220 Ready.\r\n");
        Length = 0;
        while (recv(Client, Command + Length, 1, 0) == 1)
        {
            if (Command[Length] == '\n')
            {
                Command[Length] = 0;
                Answer(Client, Command);
                Length = 0;
            }
            else if (Length < (int)sizeof(Command) - 1)
            {
                Length++;
            }
        }
        closesocket(Client);
    }
    return 0;
}

static VOID CheckFile(const LISTED_FILE *Expected, const WIN32_FIND_DATAA *Found)
{
    ULONGLONG Size = ((ULONGLONG)Found->nFileSizeHigh << 32) | Found->nFileSizeLow;
    SYSTEMTIME Time = { 0 };

    ok(!strcmp(Found->cFileName, Expected->Name), "%s: the name is '%s'\n", Expected->Line, Found->cFileName);
    ok(Found->dwFileAttributes == Expected->Attributes, "%s: the attributes are %#lx\n", Expected->Line, Found->dwFileAttributes);
    ok(Size == Expected->Size, "%s: the size is %I64u\n", Expected->Line, Size);
    ok(FileTimeToSystemTime(&Found->ftLastWriteTime, &Time), "%s: no time\n", Expected->Line);
    ok(Time.wYear == Expected->Year && Time.wMonth == Expected->Month && Time.wDay == Expected->Day &&
       Time.wHour == Expected->Hour && Time.wMinute == Expected->Minute && Time.wSecond == 0,
       "%s: the time is %u-%u-%u %u:%u:%u\n", Expected->Line, Time.wYear, Time.wMonth, Time.wDay, Time.wHour, Time.wMinute, Time.wSecond);
}

static VOID TestListing(HINTERNET Internet, USHORT Port, const LISTED_FILE *Files, ULONG Count)
{
    WIN32_FIND_DATAA Found;
    HINTERNET Connect, Find;
    ULONG i;

    g_Files = Files;
    g_Count = Count;
    Connect = InternetConnectA(Internet, "127.0.0.1", Port, "user", "password", INTERNET_SERVICE_FTP, INTERNET_FLAG_PASSIVE, 0);
    ok(Connect != NULL, "InternetConnect failed, error %lu\n", GetLastError());
    if (!Connect)
        return;
    Find = FtpFindFirstFileA(Connect, NULL, &Found, INTERNET_FLAG_RELOAD | INTERNET_FLAG_NO_CACHE_WRITE, 0);
    ok(Find != NULL, "FtpFindFirstFile failed, error %lu\n", GetLastError());
    if (Find)
    {
        for (i = 0; i < Count; i++)
        {
            CheckFile(&Files[i], &Found);
            if (!InternetFindNextFileA(Find, &Found))
                break;
        }
        ok(i == Count - 1, "the listing ended behind file %lu of %lu\n", i + 1, Count);
        ok(GetLastError() == ERROR_NO_MORE_FILES, "error %lu\n", GetLastError());
        InternetCloseHandle(Find);
    }
    InternetCloseHandle(Connect);
}

/* A date without a year is the last one that is not more than twelve hours ahead */
static VOID TestRecent(HINTERNET Internet, USHORT Port, INT Hours)
{
    static const PCSTR Months[] = { "Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec" };
    LISTED_FILE File = { 0 };
    ULARGE_INTEGER Value;
    SYSTEMTIME Time;
    FILETIME FileTime;
    CHAR Line[128];

    GetSystemTimeAsFileTime(&FileTime);
    Value.LowPart = FileTime.dwLowDateTime;
    Value.HighPart = FileTime.dwHighDateTime;
    Value.QuadPart += Hours * 36000000000LL;
    FileTime.dwLowDateTime = Value.LowPart;
    FileTime.dwHighDateTime = Value.HighPart;
    FileTimeToSystemTime(&FileTime, &Time);
    sprintf(Line, "-rw-r--r--   1 owner    group           7 %s %2u %02u:%02u %dhours", Months[Time.wMonth - 1], Time.wDay, Time.wHour, Time.wMinute, Hours);
    File.Line = Line;
    File.Name = strrchr(Line, ' ') + 1;
    File.Year = Time.wYear - (Hours > 12);
    File.Month = Time.wMonth;
    File.Day = Time.wDay;
    File.Hour = Time.wHour;
    File.Minute = Time.wMinute;
    File.Attributes = FILE_ATTRIBUTE_NORMAL;
    File.Size = 7;
    TestListing(Internet, Port, &File, 1);
}

START_TEST(FtpListing)
{
    HINTERNET Internet;
    HANDLE Server;
    USHORT Port;
    WSADATA Data;

    ok(WSAStartup(MAKEWORD(2, 2), &Data) == 0, "WSAStartup failed\n");
    g_Listener = ListenOnLoopback(&Port);
    if (g_Listener == INVALID_SOCKET)
    {
        skip("no listener\n");
        return;
    }
    Server = CreateThread(NULL, 0, ServerThread, NULL, 0, NULL);
    Internet = InternetOpenA("test", INTERNET_OPEN_TYPE_DIRECT, NULL, NULL, 0);
    ok(Internet != NULL, "InternetOpen failed, error %lu\n", GetLastError());
    TestListing(Internet, Port, g_Dos, RTL_NUMBER_OF(g_Dos));
    TestListing(Internet, Port, g_Unix, RTL_NUMBER_OF(g_Unix));
    TestRecent(Internet, Port, -4800);
    TestRecent(Internet, Port, -24);
    TestRecent(Internet, Port, 0);
    TestRecent(Internet, Port, 11);
    TestRecent(Internet, Port, 13);
    TestRecent(Internet, Port, 24);
    TestRecent(Internet, Port, 720);
    InternetCloseHandle(Internet);
    closesocket(g_Listener);
    WaitForSingleObject(Server, 5000);
    CloseHandle(Server);
    WSACleanup();
}
