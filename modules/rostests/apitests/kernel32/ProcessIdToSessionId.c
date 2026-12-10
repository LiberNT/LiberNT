/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests ProcessIdToSessionId on a process the caller may only query in a limited way
 * COPYRIGHT:   Copyright 2026 Anton Gerber <cagerber@gmail.com>
 */

#include "precomp.h"

static PSID
GetUserSid(VOID)
{
    static UCHAR Buffer[sizeof(TOKEN_USER) + SECURITY_MAX_SID_SIZE];
    PTOKEN_USER User = (PTOKEN_USER)Buffer;
    HANDLE Token;
    DWORD Size;

    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &Token))
        return NULL;
    if (!GetTokenInformation(Token, TokenUser, Buffer, sizeof(Buffer), &Size))
    {
        CloseHandle(Token);
        return NULL;
    }
    CloseHandle(Token);
    return User->User.Sid;
}

START_TEST(ProcessIdToSessionId)
{
    UCHAR AclBuffer[256];
    PACL Acl = (PACL)AclBuffer;
    SECURITY_DESCRIPTOR Descriptor;
    SECURITY_ATTRIBUTES Attributes;
    STARTUPINFOW StartupInfo = { sizeof(StartupInfo) };
    PROCESS_INFORMATION ProcessInfo;
    WCHAR CommandLine[MAX_PATH + 32];
    DWORD OwnSession, Session;
    HANDLE Process;
    PSID UserSid;
    BOOL Ret;

    ok(ProcessIdToSessionId(GetCurrentProcessId(), &OwnSession),
       "ProcessIdToSessionId failed for the current process with %lu\n", GetLastError());

    UserSid = GetUserSid();
    ok(UserSid != NULL, "Cannot get the user SID: %lu\n", GetLastError());
    if (!UserSid)
        return;

    ok(InitializeAcl(Acl, sizeof(AclBuffer), ACL_REVISION), "InitializeAcl failed with %lu\n", GetLastError());
    ok(AddAccessAllowedAce(Acl, ACL_REVISION,
                           PROCESS_QUERY_LIMITED_INFORMATION | PROCESS_TERMINATE | SYNCHRONIZE, UserSid),
       "AddAccessAllowedAce failed with %lu\n", GetLastError());
    ok(InitializeSecurityDescriptor(&Descriptor, SECURITY_DESCRIPTOR_REVISION),
       "InitializeSecurityDescriptor failed with %lu\n", GetLastError());
    ok(SetSecurityDescriptorDacl(&Descriptor, TRUE, Acl, FALSE),
       "SetSecurityDescriptorDacl failed with %lu\n", GetLastError());

    Attributes.nLength = sizeof(Attributes);
    Attributes.lpSecurityDescriptor = &Descriptor;
    Attributes.bInheritHandle = FALSE;

    GetSystemDirectoryW(CommandLine, MAX_PATH);
    StringCchCatW(CommandLine, ARRAYSIZE(CommandLine), L"\\cmd.exe /c exit");
    Ret = CreateProcessW(NULL, CommandLine, &Attributes, NULL, FALSE, CREATE_SUSPENDED | CREATE_NO_WINDOW,
                         NULL, NULL, &StartupInfo, &ProcessInfo);
    ok(Ret, "CreateProcessW failed with %lu\n", GetLastError());
    if (!Ret)
        return;

    SetLastError(0xdeadbeef);
    Process = OpenProcess(PROCESS_QUERY_INFORMATION, FALSE, ProcessInfo.dwProcessId);
    ok(Process == NULL, "OpenProcess with PROCESS_QUERY_INFORMATION succeeded\n");
    ok(GetLastError() == ERROR_ACCESS_DENIED, "OpenProcess: GetLastError() = %lu\n", GetLastError());
    if (Process)
        CloseHandle(Process);

    Process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, ProcessInfo.dwProcessId);
    ok(Process != NULL, "OpenProcess with PROCESS_QUERY_LIMITED_INFORMATION failed with %lu\n", GetLastError());
    if (Process)
        CloseHandle(Process);

    Session = 0xdeadbeef;
    SetLastError(0xdeadbeef);
    Ret = ProcessIdToSessionId(ProcessInfo.dwProcessId, &Session);
    ok(Ret, "ProcessIdToSessionId failed with %lu\n", GetLastError());
    ok(Session == OwnSession, "Session = %lu, expected %lu\n", Session, OwnSession);

    TerminateProcess(ProcessInfo.hProcess, 0);
    WaitForSingleObject(ProcessInfo.hProcess, INFINITE);
    CloseHandle(ProcessInfo.hThread);
    CloseHandle(ProcessInfo.hProcess);
}
