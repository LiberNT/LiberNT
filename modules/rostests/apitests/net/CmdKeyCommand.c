/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the output, the exit codes and the results of CMDKEY
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include <apitest.h>
#include <strsafe.h>
#include <wincred.h>
#include "../include/waitlimit.h"

#define ADDED "\nCMDKEY: Credential added successfully.\n"
#define DELETED "\nCMDKEY: Credential deleted successfully.\n"
#define STORED(Name) "\nCurrently stored credentials for " Name ":\n\n"
#define ENTRY(Name, Type, User) "    Target: " Name "\n    Type: " Type "\n    User: " User "\n"
#define END "    \n"
#define ASKED "Enter the password for 'erin' to connect to 'lnt-key2': "
#define LISTED "\nCurrently stored credentials:\n\n    Target: "
#define NONE "* NONE *\n"
#define GENERIC "Generic "
#define DOMAIN "Domain Password"

static char Output[16384];
static const char *Input = "";

static DWORD Run(const char *Arguments)
{
    SECURITY_ATTRIBUTES Inherit = { sizeof(Inherit), NULL, TRUE };
    STARTUPINFOA Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Process;
    DWORD Total = 0, Got, Code = 0xDEAD;
    HANDLE Read, Write, InputRead, InputWrite, Watch;
    char Command[1024], Rest[256];
    char *From, *To;

    Output[0] = 0;
    GetSystemDirectoryA(Command, MAX_PATH);
    StringCchCatA(Command, sizeof(Command), "\\cmdkey.exe ");
    StringCchCatA(Command, sizeof(Command), Arguments);
    if (!CreatePipe(&Read, &Write, &Inherit, 0) || !CreatePipe(&InputRead, &InputWrite, &Inherit, 0))
        return Code;
    SetHandleInformation(Read, HANDLE_FLAG_INHERIT, 0);
    SetHandleInformation(InputWrite, HANDLE_FLAG_INHERIT, 0);
    ok(WriteFile(InputWrite, Input, lstrlenA(Input), &Got, NULL), "WriteFile failed: %lu\n", GetLastError());
    CloseHandle(InputWrite);
    Startup.dwFlags = STARTF_USESTDHANDLES;
    Startup.hStdInput = InputRead;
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
    for (From = To = Output; *From; From++)
        if (*From != '\r')
            *To++ = *From;
    *To = 0;
    if (Write)
        CloseHandle(Write);
    CloseHandle(Read);
    CloseHandle(InputRead);
    return Code;
}

#define Check(Arguments, Code, Text) Check_(__LINE__, Arguments, Code, Text)
static VOID Check_(int Line, const char *Arguments, DWORD Code, const char *Text)
{
    DWORD Got = Run(Arguments);

    ok_(__FILE__, Line)(Got == Code, "\"%s\" ended with %lu\n", Arguments, Got);
    ok_(__FILE__, Line)(!strcmp(Output, Text), "\"%s\" wrote \"%s\"\n", Arguments, Output);
}

/* the wording of the help is ours, what it names is not */
#define CheckHelp(Arguments, Code, Has, HasNot) CheckHelp_(__LINE__, Arguments, Code, Has, HasNot)
static VOID CheckHelp_(int Line, const char *Arguments, DWORD Code, const char *Has, const char *HasNot)
{
    DWORD Got = Run(Arguments);

    ok_(__FILE__, Line)(Got == Code, "\"%s\" ended with %lu\n", Arguments, Got);
    ok_(__FILE__, Line)(strstr(Output, Has) != NULL, "\"%s\" wrote \"%s\"\n", Arguments, Output);
    if (HasNot)
        ok_(__FILE__, Line)(strstr(Output, HasNot) == NULL, "\"%s\" wrote \"%s\"\n", Arguments, Output);
}

#define CheckSaved(Name, Type, User, Password) CheckSaved_(__LINE__, Name, Type, User, Password)
static VOID CheckSaved_(int Line, PCWSTR Name, DWORD Type, PCWSTR User, PCWSTR Password)
{
    DWORD Size = Type == CRED_TYPE_GENERIC ? lstrlenW(Password) * sizeof(WCHAR) : 0;
    PCREDENTIALW Credential;

    if (!CredReadW(Name, Type, 0, &Credential))
    {
        ok_(__FILE__, Line)(FALSE, "\"%ls\" is not saved: %lu\n", Name, GetLastError());
        return;
    }
    ok_(__FILE__, Line)(!lstrcmpW(Credential->UserName, User), "The user is \"%ls\"\n", Credential->UserName);
    ok_(__FILE__, Line)(Credential->Persist == CRED_PERSIST_ENTERPRISE, "Kept for %lu\n", Credential->Persist);
    ok_(__FILE__, Line)(Credential->CredentialBlobSize == Size && !memcmp(Credential->CredentialBlob, Password, Size),
                        "The password has %lu bytes\n", Credential->CredentialBlobSize);
    CredFree(Credential);
}

static VOID Save(PCWSTR Name, DWORD Persist, PCWSTR User)
{
    CREDENTIALW Credential = { 0 };

    Credential.Type = CRED_TYPE_GENERIC;
    Credential.TargetName = (PWSTR)Name;
    Credential.Persist = Persist;
    Credential.UserName = (PWSTR)User;
    ok(CredWriteW(&Credential, 0), "Error %lu\n", GetLastError());
}

START_TEST(CmdKeyCommand)
{
    static char Long[300];
    static const char *const Everything[] = { "/add", "/generic", "/smartcard", "/user", "/pass", "/delete", "/ras", "/list" };
    PCREDENTIALW Credential;
    BOOL Piped = FALSE;
    DWORD Code;
    ULONG i;

    CheckHelp("", 1, "cmdkey /list", NULL);
    CheckHelp("/?", 1, "cmdkey /list", NULL);
    for (i = 0; i < ARRAYSIZE(Everything); i++)
        ok(strstr(Output, Everything[i]) != NULL, "The help does not name %s\n", Everything[i]);

    Check("/list:lnt-key", 0, STORED("lnt-key") NONE);
    Check("/add:lnt-key /user:DOM\\alice /pass:Secret1", 0, ADDED);
    CheckSaved(L"lnt-key", CRED_TYPE_DOMAIN_PASSWORD, L"DOM\\alice", L"Secret1");
    Check("/list:lnt-key", 0, STORED("lnt-key") ENTRY("lnt-key", DOMAIN, "DOM\\alice") END);
    Check("-LIST:LNT-KEY", 0, STORED("LNT-KEY") ENTRY("lnt-key", DOMAIN, "DOM\\alice") END);
    Check("/list lnt-key", 0, STORED("lnt-key") ENTRY("lnt-key", DOMAIN, "DOM\\alice") END);
    Check("/list:Domain:target=lnt-key", 0,
          STORED("Domain:target=lnt-key") ENTRY("Domain:target=lnt-key", DOMAIN, "DOM\\alice") END);
    Check("/add:lnt-key /user:bob /pass:Other", 0, ADDED);
    CheckSaved(L"lnt-key", CRED_TYPE_DOMAIN_PASSWORD, L"bob", L"Other");
    Check("/delete:lnt-key", 0, DELETED);
    Check("/list:lnt-key", 0, STORED("lnt-key") NONE);

    Check("/generic:lnt-key /user:carol /pass:Secret1", 0, ADDED);
    CheckSaved(L"lnt-key", CRED_TYPE_GENERIC, L"carol", L"Secret1");
    Check("/g:lnt-key2 /u:dave", 0, ADDED);
    CheckSaved(L"lnt-key2", CRED_TYPE_GENERIC, L"dave", L"");
    /* Windows 11 does not take the password from a pipe and saves an empty one */
    Input = "Typed1\r\n";
    Code = Run("/generic:lnt-key2 /user:erin /pass");
    Input = "";
    ok(Code == 0, "Ended with %lu\n", Code);
    ok(!strcmp(Output, ASKED ADDED "\n") || broken(!strcmp(Output, ASKED)), "Wrote \"%s\"\n", Output);
    if (CredReadW(L"lnt-key2", CRED_TYPE_GENERIC, 0, &Credential))
    {
        ok(!lstrcmpW(Credential->UserName, L"erin"), "The user is \"%ls\"\n", Credential->UserName);
        ok((Credential->CredentialBlobSize == 12 && !memcmp(Credential->CredentialBlob, L"Typed1", 12)) ||
           broken(Credential->CredentialBlobSize == 0), "The password has %lu bytes\n", Credential->CredentialBlobSize);
        Piped = Credential->CredentialBlobSize != 0;
        CredFree(Credential);
    }
    else
        ok(FALSE, "Error %lu\n", GetLastError());
    /* a password that is too long is not saved as another one */
    memset(Long, 'p', 257);
    strcpy(Long + 257, "\r\n");
    Input = Long;
    Code = Run("/generic:lnt-key2 /user:frank /pass");
    ok(Code != 0 || broken(!Piped), "Ended with %lu\n", Code);
    if (CredReadW(L"lnt-key2", CRED_TYPE_GENERIC, 0, &Credential))
    {
        ok(!lstrcmpW(Credential->UserName, L"erin") || broken(!Piped),
           "\"%ls\" is saved with %lu bytes\n", Credential->UserName, Credential->CredentialBlobSize);
        CredFree(Credential);
    }
    else
        ok(FALSE, "Error %lu\n", GetLastError());
    strcpy(Long + 256, "\r\n");
    Code = Run("/generic:lnt-key2 /user:frank /pass");
    Input = "";
    ok(Code == 0, "Ended with %lu\n", Code);
    if (CredReadW(L"lnt-key2", CRED_TYPE_GENERIC, 0, &Credential))
    {
        ok(!lstrcmpW(Credential->UserName, L"frank"), "The user is \"%ls\"\n", Credential->UserName);
        ok(Credential->CredentialBlobSize == 512 || broken(!Piped),
           "The password has %lu bytes\n", Credential->CredentialBlobSize);
        CredFree(Credential);
    }
    else
        ok(FALSE, "Error %lu\n", GetLastError());
    Check("/list:lnt-key", 0, STORED("lnt-key") ENTRY("lnt-key", GENERIC, "carol") END);
    Check("/add:lnt-key /user:DOM\\alice", 0, ADDED);
    Run("/list");
    ok(!strncmp(Output, LISTED, sizeof(LISTED) - 1), "Listed: \"%s\"\n", Output);
    ok(strstr(Output, ENTRY("LegacyGeneric:target=lnt-key", GENERIC, "carol") END) != NULL, "Listed: \"%s\"\n", Output);
    ok(strstr(Output, ENTRY("Domain:target=lnt-key", DOMAIN, "DOM\\alice") END) != NULL, "Listed: \"%s\"\n", Output);
    Check("/delete:lnt-key", 0, DELETED);
    Check("/list:lnt-key", 0, STORED("lnt-key") NONE);
    Check("/delete:lnt-*", 1, "\nCMDKEY: Element not found.\n");
    Check("/delete:LegacyGeneric:target=lnt-key2", 0, DELETED);
    Check("/delete:lnt-key2", 1, "\nCMDKEY: Element not found.\n");

    Save(L"lnt-key", CRED_PERSIST_SESSION, L"frank");
    Check("/list:lnt-key", 0, STORED("lnt-key") ENTRY("lnt-key", GENERIC, "frank") "    Saved for this logon only\n" END);
    Check("/delete:lnt-key", 0, DELETED);
    Save(L"lnt-key", CRED_PERSIST_LOCAL_MACHINE, NULL);
    Check("/list:lnt-key", 0, STORED("lnt-key") "    Target: lnt-key\n    Type: " GENERIC
          "\n    Local machine persistence\n" END);
    Check("/delete:lnt-key", 0, DELETED);

    CheckHelp("/add:lnt-key", 1, "\nCMDKEY: ", "cmdkey /list");
    CheckHelp("/add:lnt-key /user:", 1, "\nCMDKEY: ", "cmdkey /list");
    CheckHelp("/add:lnt-key /pass:x", 1, "\nCMDKEY: ", "cmdkey /list");
    CheckHelp("/add /user:x /pass:y", 0, "cmdkey /add:", "cmdkey /list");
    CheckHelp("/add:lnt-key /generic:lnt-key /user:x", 0, "cmdkey /add:", "cmdkey /list");
    CheckHelp("/generic /user:x", 0, "cmdkey /generic:", "cmdkey /add");
    CheckHelp("/list /delete:lnt-key", 0, "cmdkey /list:", "cmdkey /delete");
    CheckHelp("/delete", 0, "cmdkey /delete:", "cmdkey /list");
    CheckHelp("/delete:", 0, "cmdkey /delete:", "cmdkey /list");
    CheckHelp("/user:x /pass:y", 0, "cmdkey /list", NULL);
    CheckHelp("/smartcard", 0, "cmdkey /list", NULL);
    CheckHelp("bogus", 0, "cmdkey /list", NULL);
    CheckHelp("/bogus", 1, "cmdkey /list", NULL);
    CheckHelp("/list /bogus", 1, "cmdkey /list", NULL);
    CheckHelp("/add:lnt-key /user:x /bogus", 1, "cmdkey /list", NULL);
    Check("/list:lnt-key", 0, STORED("lnt-key") NONE);
}
