/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for the buffers and handles that a client exchanges with the LSA
 * COPYRIGHT:   Copyright 2026 Rivaldo Freitas de Carvalho
 */

#include <apitest.h>
#include <ntstatus.h>
#define WIN32_NO_STATUS
#include <windows.h>
#include <ntsecapi.h>
#include <lm.h>
#include <stdio.h>

#define PASSWORD L"Logon-Buffers!2026"
#define NEW_PASSWORD L"Logon-Buffers!2027"
#define FULL_NAME L"Logon Buffers Test"
#define NT_SUCCESS(Status) ((NTSTATUS)(Status) >= 0)

static
VOID
AddString(PUNICODE_STRING String, PWCHAR *Next, PCWSTR Value)
{
    String->Length = (USHORT)(wcslen(Value) * sizeof(WCHAR));
    String->MaximumLength = String->Length + sizeof(WCHAR);
    String->Buffer = *Next;
    lstrcpyW(*Next, Value);
    *Next += wcslen(Value) + 1;
}

static
NTSTATUS
LogOn(HANDLE Lsa, ULONG Package, PCWSTR User, PCWSTR Password, INT Move, PMSV1_0_INTERACTIVE_PROFILE *Profile,
      PULONG ProfileLength, PHANDLE Token)
{
    BYTE Buffer[sizeof(MSV1_0_INTERACTIVE_LOGON) + 3 * 64 * sizeof(WCHAR)];
    PMSV1_0_INTERACTIVE_LOGON Logon = (PMSV1_0_INTERACTIVE_LOGON)Buffer;
    PWCHAR Next = (PWCHAR)(Logon + 1);
    LSA_STRING Origin = { 12, 13, "LogonBuffers" };
    TOKEN_SOURCE Source = { "Test", { 0, 0 } };
    QUOTA_LIMITS Quota;
    LUID LogonId;
    NTSTATUS SubStatus = 0;

    *Profile = NULL;
    *ProfileLength = 0;
    *Token = NULL;
    ZeroMemory(Buffer, sizeof(Buffer));
    Logon->MessageType = MsV1_0InteractiveLogon;
    AddString(&Logon->LogonDomainName, &Next, L".");
    AddString(&Logon->UserName, &Next, User);
    AddString(&Logon->Password, &Next, Password);
    Logon->UserName.Buffer = (PWSTR)((PBYTE)Logon->UserName.Buffer + Move);
    AllocateLocallyUniqueId(&Source.SourceIdentifier);
    return LsaLogonUser(Lsa, &Origin, Interactive, Package, Logon, (ULONG)((PBYTE)Next - Buffer), NULL, &Source,
                        (PVOID *)Profile, ProfileLength, &LogonId, Token, &Quota, &SubStatus);
}

static
VOID
CheckString(PMSV1_0_INTERACTIVE_PROFILE Profile, ULONG Length, PUNICODE_STRING String, PCSTR Name)
{
    ULONG_PTR Offset = (ULONG_PTR)String->Buffer - (ULONG_PTR)Profile;

    ok(String->Length == 0 || (Offset >= sizeof(*Profile) && Offset <= Length && String->Length <= Length - Offset),
       "%s: %u bytes at %p are outside of the %lu bytes at %p\n", Name, String->Length, String->Buffer, Length, Profile);
}

static
VOID
TestProfile(HANDLE Lsa, ULONG Package, PCWSTR User)
{
    PMSV1_0_INTERACTIVE_PROFILE Profile;
    TOKEN_STATISTICS Statistics;
    ULONG Length, Returned;
    HANDLE Token;
    NTSTATUS Status;

    Status = LogOn(Lsa, Package, User, PASSWORD, 0, &Profile, &Length, &Token);
    ok(Status == STATUS_SUCCESS, "LsaLogonUser returned 0x%08lx\n", Status);
    if (!NT_SUCCESS(Status))
        return;

    ok(GetTokenInformation(Token, TokenStatistics, &Statistics, sizeof(Statistics), &Returned),
       "The token does not work: %lu\n", GetLastError());
    CloseHandle(Token);

    ok(Profile != NULL && Length >= sizeof(*Profile), "The profile %p has %lu bytes\n", Profile, Length);
    if (Profile == NULL)
        return;
    ok(Profile->MessageType == MsV1_0InteractiveProfile, "The profile has type %d\n", Profile->MessageType);
    CheckString(Profile, Length, &Profile->LogonScript, "LogonScript");
    CheckString(Profile, Length, &Profile->HomeDirectory, "HomeDirectory");
    CheckString(Profile, Length, &Profile->FullName, "FullName");
    CheckString(Profile, Length, &Profile->ProfilePath, "ProfilePath");
    CheckString(Profile, Length, &Profile->HomeDirectoryDrive, "HomeDirectoryDrive");
    CheckString(Profile, Length, &Profile->LogonServer, "LogonServer");
    ok(Profile->FullName.Length == sizeof(FULL_NAME) - sizeof(WCHAR) &&
       !memcmp(Profile->FullName.Buffer, FULL_NAME, Profile->FullName.Length),
       "The profile has another full name of %u bytes\n", Profile->FullName.Length);
    ok(Profile->LogonServer.Length != 0, "The profile has no logon server\n");
    LsaFreeReturnBuffer(Profile);
}

static
VOID
TestStringOutside(HANDLE Lsa, ULONG Package, PCWSTR User, INT Move)
{
    PMSV1_0_INTERACTIVE_PROFILE Profile;
    ULONG Length;
    HANDLE Token;
    NTSTATUS Status = LogOn(Lsa, Package, User, PASSWORD, Move, &Profile, &Length, &Token);

    ok(!NT_SUCCESS(Status), "A user name moved by %d bytes logged on\n", Move);
    if (NT_SUCCESS(Status))
    {
        CloseHandle(Token);
        LsaFreeReturnBuffer(Profile);
    }
}

static
VOID
TestChangePassword(HANDLE Lsa, ULONG Package, PCWSTR User)
{
    BYTE Buffer[sizeof(MSV1_0_CHANGEPASSWORD_REQUEST) + 4 * 64 * sizeof(WCHAR)];
    PMSV1_0_CHANGEPASSWORD_REQUEST Request = (PMSV1_0_CHANGEPASSWORD_REQUEST)Buffer;
    PWCHAR Next = (PWCHAR)(Request + 1);
    WCHAR Computer[MAX_COMPUTERNAME_LENGTH + 1];
    DWORD ComputerLength = ARRAYSIZE(Computer);
    PMSV1_0_INTERACTIVE_PROFILE Profile;
    PVOID Response = NULL;
    ULONG Length = 0;
    HANDLE Token;
    NTSTATUS Status, ProtocolStatus = 0x0BADF00D;

    GetComputerNameW(Computer, &ComputerLength);
    ZeroMemory(Buffer, sizeof(Buffer));
    Request->MessageType = MsV1_0ChangePassword;
    AddString(&Request->DomainName, &Next, Computer);
    AddString(&Request->AccountName, &Next, User);
    AddString(&Request->OldPassword, &Next, PASSWORD);
    AddString(&Request->NewPassword, &Next, NEW_PASSWORD);
    Status = LsaCallAuthenticationPackage(Lsa, Package, Request, (ULONG)((PBYTE)Next - Buffer), &Response, &Length,
                                          &ProtocolStatus);
    ok(Status == STATUS_SUCCESS, "LsaCallAuthenticationPackage returned 0x%08lx\n", Status);
    ok(ProtocolStatus == STATUS_SUCCESS, "The password change returned 0x%08lx\n", ProtocolStatus);
    if (NT_SUCCESS(Status) && Response)
        LsaFreeReturnBuffer(Response);

    Status = LogOn(Lsa, Package, User, NEW_PASSWORD, 0, &Profile, &Length, &Token);
    ok(Status == STATUS_SUCCESS, "The new password returned 0x%08lx\n", Status);
    if (NT_SUCCESS(Status))
    {
        CloseHandle(Token);
        LsaFreeReturnBuffer(Profile);
    }
}

static
VOID
TestNotification(VOID)
{
    HANDLE Event = CreateEventW(NULL, FALSE, FALSE, NULL);
    NTSTATUS Status;

    Status = LsaRegisterPolicyChangeNotification(PolicyNotifyAuditEventsInformation, Event);
    ok(Status == STATUS_SUCCESS, "LsaRegisterPolicyChangeNotification returned 0x%08lx\n", Status);
    if (NT_SUCCESS(Status))
    {
        Status = LsaUnregisterPolicyChangeNotification(PolicyNotifyAuditEventsInformation, Event);
        ok(Status == STATUS_SUCCESS, "LsaUnregisterPolicyChangeNotification returned 0x%08lx\n", Status);
    }
    CloseHandle(Event);
}

START_TEST(LogonBuffers)
{
    static WCHAR Password[] = PASSWORD, FullName[] = FULL_NAME;
    LSA_STRING PackageName = { sizeof(MSV1_0_PACKAGE_NAME) - 1, sizeof(MSV1_0_PACKAGE_NAME), MSV1_0_PACKAGE_NAME };
    USER_INFO_2 Info = { 0 };
    WCHAR User[16];
    HANDLE Lsa = NULL;
    ULONG Package = 0;
    NET_API_STATUS Error;
    NTSTATUS Status;

    TestNotification();

    _snwprintf(User, ARRAYSIZE(User), L"lb%06lx", GetTickCount() & 0xffffff);
    Info.usri2_name = User;
    Info.usri2_password = Password;
    Info.usri2_full_name = FullName;
    Info.usri2_priv = USER_PRIV_USER;
    Info.usri2_flags = UF_SCRIPT | UF_DONT_EXPIRE_PASSWD;
    Info.usri2_acct_expires = TIMEQ_FOREVER;
    Info.usri2_max_storage = USER_MAXSTORAGE_UNLIMITED;
    Error = NetUserAdd(NULL, 2, (LPBYTE)&Info, NULL);
    if (Error != NERR_Success)
    {
        skip("NetUserAdd failed with %lu\n", Error);
        return;
    }

    Status = LsaConnectUntrusted(&Lsa);
    ok(Status == STATUS_SUCCESS, "LsaConnectUntrusted returned 0x%08lx\n", Status);
    if (NT_SUCCESS(Status))
    {
        Status = LsaLookupAuthenticationPackage(Lsa, &PackageName, &Package);
        ok(Status == STATUS_SUCCESS, "LsaLookupAuthenticationPackage returned 0x%08lx\n", Status);
        if (NT_SUCCESS(Status))
        {
            TestProfile(Lsa, Package, User);
            TestStringOutside(Lsa, Package, User, 0x10000);
            TestStringOutside(Lsa, Package, User, -0x10000);
            TestChangePassword(Lsa, Package, User);
        }
        LsaDeregisterLogonProcess(Lsa);
    }

    Error = NetUserDel(NULL, User);
    ok(Error == NERR_Success, "NetUserDel failed with %lu\n", Error);
}
