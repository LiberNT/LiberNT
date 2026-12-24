/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The accounts of another computer are asked from that computer
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include <apitest.h>
#define WIN32_NO_STATUS
#include <winsock2.h>
#include <windows.h>
#include <sddl.h>
#include <strsafe.h>
#include <heldserver.h>
#include "../include/waitlimit.h"

typedef struct
{
    WCHAR Server[MAX_PATH];
    BOOL BySid, Found;
    DWORD Error;
    BYTE Sid[SECURITY_MAX_SID_SIZE];
    WCHAR Name[100];
} QUESTION;

static DWORD WINAPI AskThread(PVOID Parameter)
{
    QUESTION *Question = Parameter;
    DWORD SidSize = sizeof(Question->Sid), NameLength = ARRAYSIZE(Question->Name), DomainLength = 256;
    WCHAR Domain[256];
    SID_NAME_USE Use;

    SetLastError(0xdeadbeef);
    if (Question->BySid)
        Question->Found = LookupAccountSidW(Question->Server, Question->Sid, Question->Name, &NameLength, Domain, &DomainLength, &Use);
    else
        Question->Found = LookupAccountNameW(Question->Server, Question->Name, Question->Sid, &SidSize, Domain, &DomainLength, &Use);
    Question->Error = GetLastError();
    return 0;
}

static void Prepare(QUESTION *Question, BOOL BySid)
{
    DWORD Size = sizeof(Question->Sid);

    ZeroMemory(Question, sizeof(*Question));
    Question->BySid = BySid;
    if (BySid)
        ok(CreateWellKnownSid(WinBuiltinUsersSid, NULL, Question->Sid, &Size), "CreateWellKnownSid fails with error %lu\n", GetLastError());
    else
        StringCchCopyW(Question->Name, ARRAYSIZE(Question->Name), L"Guest");
}

static void TestHeld(PCSTR What, BOOL BySid, UCHAR Number)
{
    QUESTION Question;
    HELD_SERVER Server;
    HANDLE Waits[2];
    DWORD Result;

    Prepare(&Question, BySid);
    if (!StartHeldServer(&Server))
    {
        ok(FALSE, "%s: The server did not start: error %d\n", What, WSAGetLastError());
        return;
    }
    HeldServerPath(Number, L"", Question.Server, ARRAYSIZE(Question.Server));
    Waits[0] = Server.Asked;
    Waits[1] = CreateThread(NULL, 0, AskThread, &Question, 0, NULL);
    Result = WaitForMultipleObjects(2, Waits, FALSE, WAIT_LIMIT);
    ok(Result == WAIT_OBJECT_0, "%s: The server was not asked, error %lu\n", What, Question.Error);
    EndHeldServer(&Server);
    AwaitThread(Waits[1]);
    CloseHandle(Waits[1]);
    ok(!Question.Found, "%s: A server that says nothing gave an answer\n", What);
}

static void TestAnswer(void)
{
    BYTE Sid[SECURITY_MAX_SID_SIZE];
    DWORD Size = sizeof(Sid), Length = 256;
    WCHAR Domain[256];
    QUESTION Question;
    SID_NAME_USE Use;

    ok(LookupAccountNameW(NULL, L"Guest", Sid, &Size, Domain, &Length, &Use), "LookupAccountName fails with error %lu\n", GetLastError());
    Prepare(&Question, FALSE);
    StringCchCopyW(Question.Server, ARRAYSIZE(Question.Server), L"\\\\127.0.0.1");
    AskThread(&Question);
    ok(Question.Found, "name: error %lu\n", Question.Error);
    ok(Question.Found && EqualSid(Question.Sid, Sid), "name: The account has another SID\n");
    Prepare(&Question, TRUE);
    StringCchCopyW(Question.Server, ARRAYSIZE(Question.Server), L"\\\\127.0.0.1");
    AskThread(&Question);
    ok(Question.Found, "SID: error %lu\n", Question.Error);
    ok(!wcscmp(Question.Name, L"Users"), "SID: The name is %S\n", Question.Name);
}

START_TEST(LookupAccountRemote)
{
    HELD_SERVER Server;
    WSADATA Data;

    ok(!WSAStartup(MAKEWORD(2, 2), &Data), "WSAStartup failed\n");
    if (StartHeldServer(&Server))
    {
        EndHeldServer(&Server);
        TestHeld("name", FALSE, 81);
        TestHeld("SID", TRUE, 82);
    }
    else
    {
        skip("Port 445 of this computer is taken, so no server can be held\n");
        TestAnswer();
    }
    WSACleanup();
}
