/*
 * PROJECT:     LiberNT Linux subsystem tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Compare native NTFS access with an explicit drive mount in a disposable guest
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <windows.h>
#include <sddl.h>
#include <stdio.h>

static int Checks, Failures;

static void Check(BOOL Result, const char *Name)
{
    DWORD Error = GetLastError();

    Checks++;
    if (!Result)
    {
        printf("FAIL %s error %lu\n", Name, Error);
        Failures++;
    }
}

static void Make(const char *Name, const char *Sddl, DWORD Attributes)
{
    SECURITY_ATTRIBUTES Security = {sizeof(Security), NULL, FALSE};
    HANDLE File;

    if (!ConvertStringSecurityDescriptorToSecurityDescriptorA(Sddl, SDDL_REVISION_1, &Security.lpSecurityDescriptor, NULL))
    {
        Check(FALSE, Name);
        return;
    }
    if (Attributes == FILE_ATTRIBUTE_DIRECTORY)
        Check(CreateDirectoryA(Name, &Security), Name);
    else
    {
        File = CreateFileA(Name, GENERIC_WRITE, 0, &Security, CREATE_NEW, Attributes, NULL);
        Check(File != INVALID_HANDLE_VALUE, Name);
        if (File != INVALID_HANDLE_VALUE)
            CloseHandle(File);
    }
    LocalFree(Security.lpSecurityDescriptor);
}

static void Open(const char *Name, DWORD Mask, BOOL Allow)
{
    HANDLE File = CreateFileA(Name, Mask, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                              NULL, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, NULL);

    Check(Allow ? File != INVALID_HANDLE_VALUE : File == INVALID_HANDLE_VALUE && GetLastError() == ERROR_ACCESS_DENIED, Name);
    if (File != INVALID_HANDLE_VALUE)
        CloseHandle(File);
}

static void HighLabel(void)
{
    PSECURITY_DESCRIPTOR Descriptor;
    BYTE Buffer[512];
    DWORD Size;
    BOOL Present, Defaulted;
    PACL Sacl;
    PSYSTEM_MANDATORY_LABEL_ACE Ace;

    if (!ConvertStringSecurityDescriptorToSecurityDescriptorA("S:(ML;;NW;;;HI)", SDDL_REVISION_1, &Descriptor, NULL))
    {
        Check(FALSE, "high descriptor");
        return;
    }
    Check(SetFileSecurityA("high", LABEL_SECURITY_INFORMATION, Descriptor), "set high");
    LocalFree(Descriptor);
    HANDLE File = CreateFileA("high", READ_CONTROL, 7, NULL, OPEN_EXISTING, 0, NULL);
    Check(File != INVALID_HANDLE_VALUE &&
          GetKernelObjectSecurity(File, LABEL_SECURITY_INFORMATION, Buffer, sizeof(Buffer), &Size) &&
          GetSecurityDescriptorSacl(Buffer, &Present, &Sacl, &Defaulted) && Present && Sacl &&
          GetAce(Sacl, 0, (void **)&Ace) && Ace->Header.AceType == SYSTEM_MANDATORY_LABEL_ACE_TYPE &&
          Ace->Mask == SYSTEM_MANDATORY_LABEL_NO_WRITE_UP && *GetSidSubAuthority(&Ace->SidStart, 0) == SECURITY_MANDATORY_HIGH_RID, "verify high");
    if (File != INVALID_HANDLE_VALUE)
        CloseHandle(File);
}

static void Compare(BOOL Admin)
{
    Open("permit", GENERIC_READ, TRUE);
    Open("deny", GENERIC_READ, FALSE);
    Open("deny", FILE_READ_ATTRIBUTES, TRUE);
    Open("admin", GENERIC_READ, Admin);
    Open("admin", FILE_READ_EA | FILE_READ_ATTRIBUTES, Admin);
    Open("fixed\\file", DELETE, FALSE);
    Open("permit", FILE_EXECUTE, TRUE);
    Open("write", GENERIC_WRITE, FALSE);
    Open("readonly", FILE_WRITE_DATA, FALSE);
    Open("readonly", GENERIC_READ, TRUE);
    Open("hidden", FILE_LIST_DIRECTORY, FALSE);
    Open("hidden\\child", GENERIC_READ, TRUE);
    Open("blocked", FILE_ADD_FILE, FALSE);
    Open("parent\\child", DELETE, TRUE);
    Open("owner", WRITE_DAC, FALSE);
    Open("metadata", FILE_WRITE_EA, FALSE);
    Open("metadata", FILE_WRITE_ATTRIBUTES, FALSE);
    Open("noexec", FILE_EXECUTE, FALSE);
    Open("high", FILE_WRITE_DATA, Admin);
    Open("high", GENERIC_READ, TRUE);
}

static void Launch(HANDLE Token, BOOL Join)
{
    STARTUPINFOA Startup = {0};
    PROCESS_INFORMATION Process;
    DWORD Code;
    char Command[] = "lxrun.exe -n -r C:\\access\\root /drvfs_access restricted";

    if (Join)
        strstr(Command, "-n")[1] = 'j';
    Startup.cb = sizeof(Startup);
    Startup.dwFlags = STARTF_USESTDHANDLES;
    Startup.hStdOutput = GetStdHandle(STD_OUTPUT_HANDLE);
    Startup.hStdError = GetStdHandle(STD_ERROR_HANDLE);
    Startup.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
    if (!CreateProcessAsUserA(Token, NULL, Command, NULL, NULL, TRUE, 0, NULL, NULL, &Startup, &Process))
    {
        Check(FALSE, "restricted launch");
        return;
    }
    Check(WaitForSingleObject(Process.hProcess, INFINITE) == WAIT_OBJECT_0, "wait");
    Check(GetExitCodeProcess(Process.hProcess, &Code) && Code == 0, "restricted exit");
    CloseHandle(Process.hThread);
    CloseHandle(Process.hProcess);
}

static void Shared(HANDLE Token)
{
    SECURITY_ATTRIBUTES Security = {sizeof(Security), NULL, TRUE};
    STARTUPINFOA Startup = {0};
    PROCESS_INFORMATION Process;
    HANDLE Ready, Release;
    DWORD Bytes, Code;
    char Signal;
    char Command[] = "lxrun.exe -n -r C:\\access\\root /drvfs_access hold";
    BOOL Started;

    Startup.cb = sizeof(Startup);
    Startup.dwFlags = STARTF_USESTDHANDLES;
    Startup.hStdError = GetStdHandle(STD_ERROR_HANDLE);
    if (!CreatePipe(&Ready, &Startup.hStdOutput, &Security, 0))
    {
        Check(FALSE, "ready pipe");
        return;
    }
    if (!CreatePipe(&Startup.hStdInput, &Release, &Security, 0))
    {
        Check(FALSE, "release pipe");
        CloseHandle(Ready);
        CloseHandle(Startup.hStdOutput);
        return;
    }
    Started = SetHandleInformation(Ready, HANDLE_FLAG_INHERIT, 0) &&
              SetHandleInformation(Release, HANDLE_FLAG_INHERIT, 0) &&
              CreateProcessA(NULL, Command, NULL, NULL, TRUE, 0, NULL, NULL, &Startup, &Process);
    Check(Started, "owner launch");
    CloseHandle(Startup.hStdInput);
    CloseHandle(Startup.hStdOutput);
    if (Started)
    {
        BOOL Mounted = ReadFile(Ready, &Signal, 1, &Bytes, NULL) && Bytes == 1 && Signal == 'R';

        Check(Mounted, "shared mount");
        if (Mounted)
            Launch(Token, TRUE);
        Check(WriteFile(Release, "X", 1, &Bytes, NULL) && Bytes == 1, "release owner");
        Check(WaitForSingleObject(Process.hProcess, INFINITE) == WAIT_OBJECT_0, "wait owner");
        Check(GetExitCodeProcess(Process.hProcess, &Code) && Code == 0, "owner retained access");
        CloseHandle(Process.hThread);
        CloseHandle(Process.hProcess);
    }
    CloseHandle(Ready);
    CloseHandle(Release);
}

int main(int argc, char **argv)
{
    HANDLE Token = NULL, Restricted = NULL;
    BYTE Sid[SECURITY_MAX_SID_SIZE], Medium[SECURITY_MAX_SID_SIZE];
    DWORD Size = sizeof(Sid);
    SID_AND_ATTRIBUTES Disable = {Sid, 0};
    TOKEN_MANDATORY_POLICY Policy;
    DWORD Length;
    BYTE Info[sizeof(TOKEN_MANDATORY_LABEL) + SECURITY_MAX_SID_SIZE];
    TOKEN_MANDATORY_LABEL Label = {{Medium, SE_GROUP_INTEGRITY}};
    BOOL Run = argc == 3 && !strcmp(argv[2], "launch");

    if (argc < 2 || (!Run && !CreateDirectoryA(argv[1], NULL)) || !SetCurrentDirectoryA(argv[1]))
        return 2;
    if (!Run)
    {
        Make("permit", "D:P(A;;GA;;;WD)", 0);
        Make("deny", "D:P(D;;0x1;;;WD)(A;;GA;;;WD)", 0);
        Make("fixed", "D:P(D;;0x40;;;WD)(A;;GA;;;WD)", FILE_ATTRIBUTE_DIRECTORY);
        Make("fixed\\file", "D:P(D;;SD;;;WD)(A;;GA;;;WD)", 0);
        Make("admin", "D:P(A;;GA;;;BA)(A;;0x100080;;;WD)", 0);
        Make("write", "D:P(D;;0x2;;;WD)(A;;GA;;;WD)", 0);
        Make("readonly", "D:P(A;;GA;;;WD)", FILE_ATTRIBUTE_READONLY);
        Make("hidden", "D:P(D;;0x21;;;WD)(A;;GA;;;WD)", FILE_ATTRIBUTE_DIRECTORY);
        Make("hidden\\child", "D:P(A;;GA;;;WD)", 0);
        Make("blocked", "D:P(D;;0x6;;;WD)(A;;GA;;;WD)", FILE_ATTRIBUTE_DIRECTORY);
        Make("parent", "D:P(A;;GA;;;WD)", FILE_ATTRIBUTE_DIRECTORY);
        Make("parent\\child", "D:P(D;;SD;;;WD)(A;;GA;;;WD)", 0);
        Make("owner", "D:P(A;;RC;;;S-1-3-4)(A;;GRGW;;;WD)", 0);
        Make("metadata", "D:P(D;;0x110;;;WD)(A;;GA;;;WD)", 0);
        Make("noexec", "D:P(D;;0x20;;;WD)(A;;GA;;;WD)", 0);
        Make("high", "D:P(A;;GA;;;WD)", 0);
        HighLabel();
        Compare(TRUE);
    }
    Check(CreateWellKnownSid(WinBuiltinAdministratorsSid, NULL, Sid, &Size), "admin sid");
    Size = sizeof(Medium);
    Check(CreateWellKnownSid(WinMediumLabelSid, NULL, Medium, &Size), "medium sid");
    Check(OpenProcessToken(GetCurrentProcess(), TOKEN_DUPLICATE | TOKEN_QUERY | TOKEN_ASSIGN_PRIMARY | TOKEN_ADJUST_DEFAULT, &Token), "token");
    if (Token)
    {
        Check(CreateRestrictedToken(Token, DISABLE_MAX_PRIVILEGE, 1, &Disable, 0, NULL, 0, NULL, &Restricted), "restrict");
        CloseHandle(Token);
    }
    if (Restricted)
    {
        Check(SetTokenInformation(Restricted, TokenIntegrityLevel, &Label, sizeof(Label) + Size), "medium label");
        Check(GetTokenInformation(Restricted, TokenIntegrityLevel, Info, sizeof(Info), &Length) &&
              EqualSid(((TOKEN_MANDATORY_LABEL *)Info)->Label.Sid, Medium), "verify medium");
        if (GetTokenInformation(Restricted, TokenMandatoryPolicy, &Policy, sizeof(Policy), &Length) &&
            !(Policy.Policy & TOKEN_MANDATORY_POLICY_NO_WRITE_UP))
        {
            Policy.Policy |= TOKEN_MANDATORY_POLICY_NO_WRITE_UP;
            Check(SetTokenInformation(Restricted, TokenMandatoryPolicy, &Policy, sizeof(Policy)), "enable no write up");
        }
        Check(GetTokenInformation(Restricted, TokenMandatoryPolicy, &Policy, sizeof(Policy), &Length) &&
              (Policy.Policy & TOKEN_MANDATORY_POLICY_NO_WRITE_UP), "verify no write up");
        if (Run)
        {
            Launch(Restricted, FALSE);
            Shared(Restricted);
        }
        else if (ImpersonateLoggedOnUser(Restricted))
        {
            Compare(FALSE);
            Check(RevertToSelf(), "revert");
        }
        else
            Check(FALSE, "impersonate");
        CloseHandle(Restricted);
    }
    printf("native %s %d checks, %d failures\n", Run ? "launch" : "access", Checks, Failures);
    return Failures != 0;
}
