/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Black-box tests of nslookup.exe with a name server on the loopback address
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>

#include <stdio.h>
#include <string.h>
#include <winsock2.h>

#define TYPE_PTR 12
#define TIMEOUT_MS 60000

typedef enum _ANSWER
{
    AnswerValid,
    AnswerNoName,
    AnswerLongLabels,
    AnswerPointerLoop,
    AnswerCutShort,
} ANSWER;

typedef struct _SERVER
{
    SOCKET Socket;
    ANSWER ServerName;
    ANSWER Lookup;
} SERVER;

static INT PutName(PUCHAR Out, PCSTR Name)
{
    INT Length = 0;

    while (*Name)
    {
        UCHAR Label = (UCHAR)strcspn(Name, ".");

        Out[Length++] = Label;
        memcpy(Out + Length, Name, Label);
        Length += Label;
        Name += Label;
        if (*Name)
            Name++;
    }
    Out[Length++] = 0;
    return Length;
}

static INT BuildReply(PUCHAR Reply, INT Length, ANSWER Answer, PCSTR Name)
{
    static const UCHAR Record[] = { 0xc0, 12, 0, TYPE_PTR, 0, 1, 0, 0, 1, 44 };
    INT End = 12, DataLength, Data;

    while (End < Length && Reply[End])
        End += Reply[End] + 1;
    End += 5;
    if (End > Length)
        return 0;

    Reply[2] = 0x85;
    Reply[3] = 0x80;
    memset(Reply + 6, 0, 6);
    if (Answer == AnswerNoName || Reply[End - 3] != TYPE_PTR)
    {
        Reply[3] |= 3;
        return End;
    }

    Reply[7] = 1;
    memcpy(Reply + End, Record, sizeof(Record));
    Data = End + sizeof(Record) + 2;
    switch (Answer)
    {
        case AnswerLongLabels:
            for (Length = 0; Length < 2; Length++)
            {
                Reply[Data + Length * 192] = 191;
                memset(Reply + Data + Length * 192 + 1, 'A', 191);
            }
            Reply[Data + 384] = 0;
            DataLength = 256;
            Length = Data + 385;
            break;
        case AnswerPointerLoop:
            Reply[Data] = 4;
            memcpy(Reply + Data + 1, "loop", 4);
            Reply[Data + 5] = 0xc0 | (Data >> 8);
            Reply[Data + 6] = (UCHAR)Data;
            DataLength = 7;
            Length = Data + DataLength;
            break;
        default:
            DataLength = PutName(Reply + Data, Name);
            Length = Data + DataLength;
            if (Answer == AnswerCutShort)
                Length -= 6;
            break;
    }
    Reply[Data - 2] = (UCHAR)(DataLength >> 8);
    Reply[Data - 1] = (UCHAR)DataLength;
    return Length;
}

static DWORD WINAPI ServerThread(PVOID Context)
{
    SERVER *Server = Context;
    struct sockaddr_in From;
    UCHAR Packet[1024];

    for (;;)
    {
        INT FromLength = sizeof(From);
        INT Length = recvfrom(Server->Socket, (char *)Packet, 512, 0, (struct sockaddr *)&From, &FromLength);

        if (Length < 0)
            return 0;
        if (Length < 17)
            continue;
        if (Packet[12] == 1 && Packet[13] == '1')
            Length = BuildReply(Packet, Length, Server->ServerName, "dns.example");
        else
            Length = BuildReply(Packet, Length, Server->Lookup, "host.example");
        if (Length)
            sendto(Server->Socket, (char *)Packet, Length, 0, (struct sockaddr *)&From, FromLength);
    }
}

static BOOL RunLookup(PCSTR Name, PCSTR Arguments, ANSWER ServerName, ANSWER Lookup, PSTR Output, DWORD OutputSize)
{
    SECURITY_ATTRIBUTES Security = { sizeof(Security), NULL, TRUE };
    PROCESS_INFORMATION Process;
    STARTUPINFOA Startup;
    struct sockaddr_in Address;
    CHAR Command[MAX_PATH + 128], Directory[MAX_PATH], Path[MAX_PATH];
    DWORD ExitCode = 0, Length = 0, Wait;
    SERVER Server;
    HANDLE File, Thread;
    BOOL Started;

    Output[0] = 0;
    Server.ServerName = ServerName;
    Server.Lookup = Lookup;
    Server.Socket = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    ZeroMemory(&Address, sizeof(Address));
    Address.sin_family = AF_INET;
    Address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    Address.sin_port = htons(53);
    if (bind(Server.Socket, (struct sockaddr *)&Address, sizeof(Address)))
    {
        skip("%s: port 53 is in use, error %d\n", Name, WSAGetLastError());
        closesocket(Server.Socket);
        return FALSE;
    }

    GetTempPathA(sizeof(Directory), Directory);
    GetTempFileNameA(Directory, "nsl", 0, Path);
    File = CreateFileA(Path, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, &Security,
                       CREATE_ALWAYS, FILE_ATTRIBUTE_TEMPORARY | FILE_FLAG_DELETE_ON_CLOSE, NULL);
    ok(File != INVALID_HANDLE_VALUE, "%s: no output file, error %lu\n", Name, GetLastError());
    Thread = CreateThread(NULL, 0, ServerThread, &Server, 0, NULL);
    ok(Thread != NULL, "%s: no server thread\n", Name);

    ZeroMemory(&Startup, sizeof(Startup));
    Startup.cb = sizeof(Startup);
    Startup.dwFlags = STARTF_USESTDHANDLES;
    Startup.hStdOutput = File;
    Startup.hStdError = File;
    sprintf(Command, "nslookup.exe %s", Arguments);
    Started = CreateProcessA(NULL, Command, NULL, NULL, TRUE, CREATE_NO_WINDOW, NULL, NULL, &Startup, &Process);
    ok(Started, "%s: nslookup.exe did not start, error %lu\n", Name, GetLastError());
    if (Started)
    {
        Wait = WaitForSingleObject(Process.hProcess, TIMEOUT_MS);
        ok(Wait == WAIT_OBJECT_0, "%s: nslookup.exe did not end\n", Name);
        if (Wait != WAIT_OBJECT_0)
        {
            TerminateProcess(Process.hProcess, 1);
            WaitForSingleObject(Process.hProcess, INFINITE);
        }
        GetExitCodeProcess(Process.hProcess, &ExitCode);
        ok(!(ExitCode & 0x80000000), "%s: exit code 0x%lx\n", Name, ExitCode);
        CloseHandle(Process.hThread);
        CloseHandle(Process.hProcess);
    }

    closesocket(Server.Socket);
    if (Thread)
    {
        WaitForSingleObject(Thread, INFINITE);
        CloseHandle(Thread);
    }
    SetFilePointer(File, 0, NULL, FILE_BEGIN);
    ReadFile(File, Output, OutputSize - 1, &Length, NULL);
    Output[Length] = 0;
    CloseHandle(File);
    return Started;
}

START_TEST(Reply)
{
    static CHAR Output[65536];
    WSADATA WsaData;

    if (WSAStartup(MAKEWORD(2, 2), &WsaData))
    {
        skip("WSAStartup failed\n");
        return;
    }

    if (RunLookup("valid", "-type=PTR 1.2.3.4 127.0.0.1", AnswerValid, AnswerValid, Output, sizeof(Output)))
    {
        ok(strstr(Output, "Server:  dns.example") != NULL, "output %s\n", Output);
        ok(strstr(Output, "Address:  127.0.0.1") != NULL, "output %s\n", Output);
        ok(strstr(Output, "name = host.example") != NULL, "output %s\n", Output);
    }
    if (RunLookup("no server name", "-type=PTR 1.2.3.4 127.0.0.1", AnswerNoName, AnswerValid, Output, sizeof(Output)))
    {
        ok(strstr(Output, "Server:  UnKnown") != NULL, "output %s\n", Output);
        ok(strstr(Output, "name = host.example") != NULL, "output %s\n", Output);
    }
    if (RunLookup("long labels in the server name", "-type=PTR 1.2.3.4 127.0.0.1", AnswerLongLabels, AnswerValid,
                  Output, sizeof(Output)))
    {
        ok(strstr(Output, "Address:  127.0.0.1") != NULL, "output %s\n", Output);
        ok(strstr(Output, "AAAAAAAA") == NULL, "output %s\n", Output);
    }
    if (RunLookup("long labels", "-type=PTR 1.2.3.4 127.0.0.1", AnswerValid, AnswerLongLabels, Output, sizeof(Output)))
        ok(strstr(Output, "AAAAAAAA") == NULL, "output %s\n", Output);
    RunLookup("long labels in debug output", "-debug -type=PTR 1.2.3.4 127.0.0.1", AnswerValid, AnswerLongLabels,
              Output, sizeof(Output));
    RunLookup("pointer loop", "-type=PTR 1.2.3.4 127.0.0.1", AnswerValid, AnswerPointerLoop, Output, sizeof(Output));
    RunLookup("pointer loop in debug output", "-debug -type=PTR 1.2.3.4 127.0.0.1", AnswerValid, AnswerPointerLoop,
              Output, sizeof(Output));
    if (RunLookup("reply cut short", "-type=PTR 1.2.3.4 127.0.0.1", AnswerValid, AnswerCutShort, Output, sizeof(Output)))
        ok(strstr(Output, "name = host.example") == NULL, "output %s\n", Output);

    WSACleanup();
}
