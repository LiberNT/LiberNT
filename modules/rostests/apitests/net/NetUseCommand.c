/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the output and the exit codes of NET USE and NET VIEW
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 *
 * LNT_SMB_SERVER, LNT_SMB_USER and LNT_SMB_PASSWORD name a server with the shares "data" and "ro" and an account of it.
 */

#include <apitest.h>
#include <winreg.h>
#include <strsafe.h>
#include <stdlib.h>
#include "../include/waitlimit.h"

#define DASHES "-------------------------------------------------------------------------------\r\n"

static HMODULE NetMsg;
static char Output[16384], Expected[16384];

/* message Id of netmsg.dll or of the system with one insert; valid for the next 15 calls */
static const char *Text(HMODULE Module, DWORD Id, const char *Insert)
{
    static char Buffers[16][1024];
    static ULONG Next;
    char *Buffer = Buffers[Next++ % 16];
    const char *Inserts[2] = { Insert, "" };

    Buffer[0] = 0;
    FormatMessageA((Module ? FORMAT_MESSAGE_FROM_HMODULE : FORMAT_MESSAGE_FROM_SYSTEM) |
                   (Insert ? FORMAT_MESSAGE_ARGUMENT_ARRAY : FORMAT_MESSAGE_IGNORE_INSERTS),
                   Module, Id, 0, Buffer, sizeof(Buffers[0]), (va_list *)Inserts);
    ok(Buffer[0] != 0, "message %lu is missing\n", Id);
    return Buffer;
}

#define NET(Id) Text(NetMsg, Id, NULL)
#define NET1(Id, Insert) Text(NetMsg, Id, Insert)

static const char *SystemError(DWORD Error)
{
    static char Buffer[2048];
    char Number[16];

    StringCchPrintfA(Number, sizeof(Number), "%lu", Error);
    StringCchPrintfA(Buffer, sizeof(Buffer), "%s\r\n%s\r\n", NET1(3502, Number), Text(NULL, Error, NULL));
    return Buffer;
}

static DWORD Run(const char *Arguments)
{
    SECURITY_ATTRIBUTES Inherit = { sizeof(Inherit), NULL, TRUE };
    STARTUPINFOA Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Process;
    char Command[1024], Rest[256];
    HANDLE Read, Write, Null, Watch;
    DWORD Total = 0, Got, Code = 0xDEAD;

    Output[0] = 0;
    GetSystemDirectoryA(Command, MAX_PATH);
    StringCchCatA(Command, sizeof(Command), "\\net.exe ");
    StringCchCatA(Command, sizeof(Command), Arguments);
    if (!CreatePipe(&Read, &Write, &Inherit, 0))
        return Code;
    SetHandleInformation(Read, HANDLE_FLAG_INHERIT, 0);
    Null = CreateFileA("NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, &Inherit, OPEN_EXISTING, 0, NULL);
    Startup.dwFlags = STARTF_USESTDHANDLES;
    Startup.hStdInput = Null;
    Startup.hStdOutput = Write;
    Startup.hStdError = Write;
    if (CreateProcessA(NULL, Command, NULL, NULL, TRUE, CREATE_NO_WINDOW, NULL, NULL, &Startup, &Process))
    {
        CloseHandle(Write);
        Write = NULL;
        Watch = LimitProgram(Process.hProcess);
        while (Total < sizeof(Output) - 1 && ReadFile(Read, Output + Total, sizeof(Output) - 1 - Total, &Got, NULL) && Got)
            Total += Got;
        /* the program can only end when somebody reads all it prints */
        while (Total == sizeof(Output) - 1 && ReadFile(Read, Rest, sizeof(Rest), &Got, NULL) && Got)
            ok(FALSE, "%lu bytes more than there is room for\n", Got);
        Code = AwaitProgram(Process.hProcess, Watch);
        CloseHandle(Process.hProcess);
        CloseHandle(Process.hThread);
    }
    Output[Total] = 0;
    if (Write)
        CloseHandle(Write);
    CloseHandle(Read);
    CloseHandle(Null);
    return Code;
}

/* Expected holds what the command has to print */
static void Check(int Line, const char *Arguments, DWORD Code)
{
    DWORD Got = Run(Arguments);

    ok_(__FILE__, Line)(Got == Code, "net %s returned %ld, expected %ld\n", Arguments, Got, Code);
    ok_(__FILE__, Line)(!strcmp(Output, Expected), "net %s printed\n[%s]\nexpected\n[%s]\n", Arguments, Output, Expected);
}

#define EXPECT(...) StringCchPrintfA(Expected, sizeof(Expected), __VA_ARGS__)
#define CHECK(Arguments, Code) Check(__LINE__, Arguments, Code)

static void CheckError(int Line, const char *Arguments, DWORD Error)
{
    char Number[16];

    StringCchPrintfA(Number, sizeof(Number), "%lu", Error);
    if (Error >= 2100 && Error < 6000)
        EXPECT("%s\r\n%s\r\n", NET(Error), NET1(3514, Number));
    else
        EXPECT("%s", SystemError(Error));
    Check(Line, Arguments, 2);
}

#define CHECK_ERROR(Arguments, Error) CheckError(__LINE__, Arguments, Error)

static void TestWithoutServer(void)
{
    const char *Tail;

    EXPECT("%s\r\n", NET(3500));
    CHECK("use /persistent:yes", 0);
    EXPECT("%s\r\n%s\r\n", NET(3676), NET(3683));
    CHECK("use", 0);
    EXPECT("%s\r\n", NET(3500));
    CHECK("use /persistent:no", 0);
    EXPECT("%s\r\n%s\r\n", NET(3677), NET(3683));
    CHECK("use", 0);
    Run("use /persistent:yes");

    CHECK_ERROR("use Q: /delete", 2250);
    CHECK_ERROR("use \\\\127.0.0.1\\nosuch /delete", 2250);
    CHECK_ERROR("use Q:", 2250);
    CHECK_ERROR("use Q: nonsense", ERROR_BAD_NET_NAME);
    CHECK_ERROR("use QQ: \\\\127.0.0.1\\data", ERROR_BAD_NET_NAME);
    CHECK_ERROR("use Q: \\\\127.0.0.1", ERROR_BAD_NET_NAME);
    CHECK_ERROR("use Q: \\\\127.0.0.1\\data x /user:y /savecred", 3510);
    CHECK_ERROR("use Q: /delete /y /n", 3510);
    CHECK_ERROR("use Q: /delete /n /y", 3510);

    EXPECT("%s\r\n%s\r\n", NET1(3506, "/FOO"), NET(4381));
    ok(Run("use /foo") == 1, "an unknown option\n");
    ok(!strncmp(Output, Expected, strlen(Expected)), "[%s] does not start with [%s]\n", Output, Expected);
    EXPECT("%s\r\n", NET1(3514, "3506"));
    Tail = Output + (strlen(Output) > strlen(Expected) ? strlen(Output) - strlen(Expected) : 0);
    ok(!strcmp(Tail, Expected), "[%s] does not end with [%s]\n", Output, Expected);
    EXPECT("%s\r\n", NET(4381));
    ok(Run("use /?") == 1, "the syntax\n");
    ok(!strncmp(Output, Expected, strlen(Expected)), "[%s] does not start with [%s]\n", Output, Expected);
}

/* one line of the list: a remote name of more than 25 characters puts the network on a line of its own */
static const char *ListLine(const char *Local, const char *Remote)
{
    static char Buffers[4][512];
    static ULONG Next;
    char *Line = Buffers[Next++ % 4];
    static const char Network[] = "Microsoft Windows Network";

    if (strlen(Remote) > 25)
        StringCchPrintfA(Line, 512, "%-13s%-10s%s \r\n%48s%s\r\n", NET(4715), Local, Remote, "", Network);
    else
        StringCchPrintfA(Line, 512, "%-13s%-10s%-26s%s\r\n", NET(4715), Local, Remote, Network);
    return Line;
}

static void TestServer(const char *Server, const char *User, const char *Password)
{
    char Command[512], Data[160], Ro[160], Folder[160], Column[32];
    HANDLE File;
    ULONG Length;
    char Byte;

    StringCchPrintfA(Data, sizeof(Data), "\\\\%s\\data", Server);
    StringCchPrintfA(Ro, sizeof(Ro), "\\\\%s\\ro", Server);

    /* a logon that is refused ends the one a test before this one left */
    StringCchPrintfA(Command, sizeof(Command), "use \\\\%s\\neverused wrong /user:nobody1", Server);
    CHECK_ERROR(Command, ERROR_INVALID_PASSWORD);
    StringCchPrintfA(Command, sizeof(Command), "view \\\\%s", Server);
    CHECK_ERROR(Command, ERROR_ACCESS_DENIED);
    StringCchPrintfA(Command, sizeof(Command), "use \\\\%s\\neverused wrong /user:%s", Server, User);
    CHECK_ERROR(Command, ERROR_INVALID_PASSWORD);
    StringCchPrintfA(Command, sizeof(Command), "use \\\\%s\\nosuch %s /user:%s", Server, Password, User);
    CHECK_ERROR(Command, ERROR_BAD_NET_NAME);

    StringCchPrintfA(Command, sizeof(Command), "use %s %s /user:%s", Data, Password, User);
    EXPECT("%s\r\n", NET(3500));
    CHECK(Command, 0);
    StringCchPrintfA(Command, sizeof(Command), "use %s wrong /user:%s", Ro, User);
    CHECK_ERROR(Command, ERROR_SESSION_CREDENTIAL_CONFLICT);
    StringCchPrintfA(Command, sizeof(Command), "use %s x /user:other", Ro);
    CHECK_ERROR(Command, ERROR_SESSION_CREDENTIAL_CONFLICT);
    StringCchPrintfA(Command, sizeof(Command), "use y: %s /persistent:no", Ro);
    EXPECT("%s\r\n", NET(3500));
    CHECK(Command, 0);
    CHECK_ERROR(Command, ERROR_ALREADY_ASSIGNED);

    EXPECT("%s\r\n\r\n%s\r\n" DASHES "%s%s%s\r\n", NET(3677), NET(4714), ListLine("Y:", Ro), ListLine("", Data), NET(3500));
    CHECK("use", 0);

    EXPECT("%-18sY:\r\n%-18s%s\r\n%-18s%s\r\n%-18s%s\r\n%-18s0\r\n%-18s1\r\n%s\r\n", NET(4723), NET(4724), Ro, NET(4725),
           NET(4710), NET(4722), NET(4715), NET(4726), NET(4727), NET(3500));
    CHECK("use Y:", 0);

    StringCchPrintfA(Command, sizeof(Command), "view \\\\%s", Server);
    ok(Run(Command) == 0, "net %s: [%s]\n", Command, Output);
    EXPECT("%s\r\n", NET1(4377, Data));
    if (strlen(Expected) > strlen("\\data\r\n\r\n"))
        Expected[strlen(Expected) - strlen("\\data\r\n\r\n")] = 0;
    ok(!strncmp(Output, Expected, strlen(Expected)), "[%s] does not start with [%s]\n", Output, Expected);
    ok(strstr(Output, "\r\nro") && strstr(Output, "\r\ndata") && strstr(Output, "\r\ndata") < strstr(Output, "\r\nro"),
       "the shares are not in order: [%s]\n", Output);
    ok(strstr(Output, "$") == NULL, "a hidden share: [%s]\n", Output);
    StringCchPrintfA(Column, sizeof(Column), "%-6s%-9s", NET(4710), "Y:");
    ok(strstr(Output, Column) != NULL, "no [%s] in [%s]\n", Column, Output);
    StringCchPrintfA(Column, sizeof(Column), "%-6s%-9s", NET(4710), NET(4702));
    ok(strstr(Output, Column) != NULL, "no [%s] in [%s]\n", Column, Output);
    StringCchCatA(Command, sizeof(Command), " /all");
    ok(Run(Command) == 0 && strstr(Output, "\r\nIPC$ ") != NULL, "no IPC$ in [%s]\n", Output);

    Run("use Y: /delete");
    /* a file that is opened by its UNC name counts for the share, and holds no letter. This comes before the letter that
     * is deleted with a file open, which Windows 11 goes on to count. */
    StringCchPrintfA(Command, sizeof(Command), "use Y: %s", Data);
    Run(Command);
    StringCchPrintfA(Command, sizeof(Command), "use X: %s", Data);
    Run(Command);
    StringCchPrintfA(Folder, sizeof(Folder), "%s\\lnt-net-use.tmp", Data);
    File = CreateFileA(Folder, GENERIC_READ | GENERIC_WRITE | DELETE, FILE_SHARE_READ, NULL, CREATE_ALWAYS,
                       FILE_FLAG_DELETE_ON_CLOSE, NULL);
    ok(File != INVALID_HANDLE_VALUE, "%s, error %lu\n", Folder, GetLastError());
    EXPECT("%-18sY:\r\n%-18s%s\r\n%-18s%s\r\n%-18s%s\r\n%-18s1\r\n%-18s3\r\n%s\r\n", NET(4723), NET(4724), Data, NET(4725),
           NET(4710), NET(4722), NET(4715), NET(4726), NET(4727), NET(3500));
    CHECK("use Y:", 0);
    EXPECT("%s\r\n", NET1(4650, "Y:"));
    CHECK("use Y: /delete", 0);
    ok(WriteFile(File, "a", 1, &Length, NULL) && Length == 1, "error %lu\n", GetLastError());
    CloseHandle(File);
    EXPECT("%s\r\n", NET1(4650, "X:"));
    CHECK("use X: /delete", 0);

    /* an open file keeps the session, and its account, after the connection is gone */
    File = CreateFileA(Folder, GENERIC_READ | GENERIC_WRITE | DELETE, FILE_SHARE_READ, NULL, CREATE_ALWAYS,
                       FILE_FLAG_DELETE_ON_CLOSE, NULL);
    ok(File != INVALID_HANDLE_VALUE, "%s, error %lu\n", Folder, GetLastError());
    Run("use * /delete /y");
    StringCchPrintfA(Command, sizeof(Command), "use %s wrong /user:%s", Data, User);
    CHECK_ERROR(Command, ERROR_SESSION_CREDENTIAL_CONFLICT);
    CloseHandle(File);
    CHECK_ERROR(Command, ERROR_LOGON_FAILURE);
    StringCchPrintfA(Command, sizeof(Command), "use %s %s /user:%s", Data, Password, User);
    EXPECT("%s\r\n", NET(3500));
    CHECK(Command, 0);

    StringCchPrintfA(Command, sizeof(Command), "use Y: %s", Data);
    Run(Command);
    File = CreateFileA("Y:\\lnt-net-use.tmp", GENERIC_READ | GENERIC_WRITE | DELETE, FILE_SHARE_READ, NULL, CREATE_ALWAYS,
                       FILE_FLAG_DELETE_ON_CLOSE, NULL);
    ok(File != INVALID_HANDLE_VALUE, "Y:\\lnt-net-use.tmp, error %lu\n", GetLastError());
    ok(WriteFile(File, "a", 1, &Length, NULL) && Length == 1, "error %lu\n", GetLastError());
    SetFilePointer(File, 0, NULL, FILE_BEGIN);
    EXPECT("%s\r\n%s\r\n%s", NET1(3691, "Y:"), NET1(5289, NET(4341)), NET(3757));
    CHECK("use Y: /delete", (DWORD)-1);
    EXPECT("%s\r\n", NET1(3691, "Y:"));
    CHECK("use Y: /delete /n", 2);
    CHECK("use Y: /delete /no", 2);
    EXPECT("%s\r\n%s\r\n", NET1(3691, "y:"), NET1(4650, "y:"));
    CHECK("use y: /delete /y", 0);
    SetLastError(ERROR_SUCCESS);
    ok(!ReadFile(File, &Byte, 1, &Length, NULL) && GetLastError() == ERROR_UNEXP_NET_ERR, "error %lu\n", GetLastError());
    CloseHandle(File);

    StringCchPrintfA(Command, sizeof(Command), "use Y: %s", Ro);
    Run(Command);
    EXPECT("%s\r\n    %-16s%s\r\n%20s%s\r\n%s\r\n%s\r\n%s", NET(3670), "Y:", Ro, "", Data, NET(3671), NET1(5284, NET(4341)),
           NET(3757));
    CHECK("use * /delete", (DWORD)-1);
    EXPECT("%s\r\n    %-16s%s\r\n%20s%s\r\n%s\r\n", NET(3670), "Y:", Ro, "", Data, NET(3671));
    CHECK("use * /delete /n", 2);
    EXPECT("%s\r\n", NET1(4650, "Y:"));
    CHECK("use Y: /delete", 0);
    EXPECT("%s\r\n", NET1(4650, Data));
    StringCchPrintfA(Command, sizeof(Command), "use %s /delete", Data);
    CHECK(Command, 0);

    StringCchPrintfA(Command, sizeof(Command), "use %s %s /user:%s", Data, Password, User);
    Run(Command);
    for (Length = 24; Length <= 27; Length++)
    {
        StringCchPrintfA(Folder, sizeof(Folder), "%s\\", Data);
        while (strlen(Folder) < Length)
            StringCchCatA(Folder, sizeof(Folder), "x");
        ok(CreateDirectoryA(Folder, NULL), "%s, error %lu\n", Folder, GetLastError());
        StringCchPrintfA(Command, sizeof(Command), "use Y: %s", Folder);
        EXPECT("%s\r\n", NET(3500));
        CHECK(Command, 0);
        EXPECT("%s\r\n\r\n%s\r\n" DASHES "%s%s%s\r\n", NET(3677), NET(4714), ListLine("Y:", Folder), ListLine("", Data),
               NET(3500));
        CHECK("use", 0);
        Run("use Y: /delete /y");
        ok(RemoveDirectoryA(Folder), "%s, error %lu\n", Folder, GetLastError());
    }
    EXPECT("%s\r\n%20s%s\r\n%s\r\n%s\r\n", NET(3670), "", Data, NET(3671), NET(3500));
    CHECK("use * /delete /y", 0);
}

/* the test ends every connection of this user, the remembered ones too */
static BOOL HasDrives(void)
{
    char Root[] = "A:\\";
    DWORD Keys = 0;
    HKEY Network;

    if (RegOpenKeyExA(HKEY_CURRENT_USER, "Network", 0, KEY_READ, &Network) == ERROR_SUCCESS)
    {
        RegQueryInfoKeyA(Network, NULL, NULL, NULL, &Keys, NULL, NULL, NULL, NULL, NULL, NULL, NULL);
        RegCloseKey(Network);
    }
    for (; Root[0] <= 'Z'; Root[0]++)
    {
        if (GetDriveTypeA(Root) == DRIVE_REMOTE)
            Keys++;
    }
    return Keys != 0;
}

START_TEST(NetUseCommand)
{
    char Server[64], User[64], Password[64];
    BOOL Remembers;

    NetMsg = LoadLibraryExA("netmsg.dll", NULL, LOAD_LIBRARY_AS_DATAFILE);
    ok(NetMsg != NULL, "netmsg.dll, error %lu\n", GetLastError());
    if (NetMsg == NULL)
        return;
    if (HasDrives())
    {
        skip("This user has network drives, which the test would remove\n");
        FreeLibrary(NetMsg);
        return;
    }
    Run("use * /delete /y");
    Run("use");
    Remembers = strncmp(Output, NET(3677), strlen(NET(3677))) != 0;
    TestWithoutServer();
    if (GetEnvironmentVariableA("LNT_SMB_SERVER", Server, sizeof(Server)) &&
        GetEnvironmentVariableA("LNT_SMB_USER", User, sizeof(User)) &&
        GetEnvironmentVariableA("LNT_SMB_PASSWORD", Password, sizeof(Password)))
    {
        TestServer(Server, User, Password);
    }
    else
        skip("LNT_SMB_SERVER, LNT_SMB_USER and LNT_SMB_PASSWORD name no server\n");
    Run(Remembers ? "use /persistent:yes" : "use /persistent:no");
    FreeLibrary(NetMsg);
}
