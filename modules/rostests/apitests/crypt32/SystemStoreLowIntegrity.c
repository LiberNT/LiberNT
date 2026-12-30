/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests opening the system stores from a low integrity process
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <windows.h>
#include <wincrypt.h>
#include <sddl.h>
#include <stdio.h>

static const struct
{
    DWORD Location;
    PCWSTR Name;
} Stores[] =
{
    { CERT_SYSTEM_STORE_CURRENT_USER, L"Root" },
    { CERT_SYSTEM_STORE_CURRENT_USER, L"CA" },
    { CERT_SYSTEM_STORE_CURRENT_USER, L"My" },
    { CERT_SYSTEM_STORE_CURRENT_USER, L"Disallowed" },
    { CERT_SYSTEM_STORE_LOCAL_MACHINE, L"Root" },
    { CERT_SYSTEM_STORE_LOCAL_MACHINE, L"CA" },
    { CERT_SYSTEM_STORE_LOCAL_MACHINE, L"TrustedPublisher" },
};

static const DWORD OpenFlags[] = { 0, CERT_STORE_OPEN_EXISTING_FLAG, CERT_STORE_READONLY_FLAG };

static LONG CountStore(DWORD Location, DWORD Flags, PCWSTR Name)
{
    HCERTSTORE Store = CertOpenStore(CERT_STORE_PROV_SYSTEM_W, 0, 0, Location | Flags, Name);
    PCCERT_CONTEXT Context = NULL;
    LONG Count = 0;

    if (!Store)
        return -(LONG)GetLastError();
    while ((Context = CertEnumCertificatesInStore(Store, Context)))
        Count++;
    CertCloseStore(Store, 0);
    return Count;
}

START_TEST(SystemStoreLowIntegrityChild)
{
    WCHAR Counts[256];
    PWSTR Next = Counts;
    HCERTSTORE Root;
    UINT i, j;

    if (!GetEnvironmentVariableW(L"LNT_STORE_COUNTS", Counts, ARRAYSIZE(Counts)))
    {
        skip("Run only by SystemStoreLowIntegrity\n");
        return;
    }
    for (i = 0; i < ARRAYSIZE(Stores); i++)
    {
        LONG Expected = wcstol(Next, &Next, 10);

        if (*Next == L',')
            Next++;
        for (j = 0; j < ARRAYSIZE(OpenFlags); j++)
        {
            LONG Count = CountStore(Stores[i].Location, OpenFlags[j], Stores[i].Name);
            LONG Wanted = OpenFlags[j] ? Expected : -ERROR_ACCESS_DENIED;

            ok(Count == Wanted, "Low integrity %ls store %lx with flags %lx: got %ld, expected %ld\n",
               Stores[i].Name, Stores[i].Location >> CERT_SYSTEM_STORE_LOCATION_SHIFT, OpenFlags[j], Count, Wanted);
        }
    }
    SetLastError(0xdeadbeef);
    Root = CertOpenSystemStoreW(0, L"ROOT");
    ok(Root == NULL, "Low integrity CertOpenSystemStore(ROOT) opened the store for writing\n");
    ok_dec(GetLastError(), ERROR_ACCESS_DENIED);
    if (Root)
        CertCloseStore(Root, 0);
}

START_TEST(SystemStoreLowIntegrity)
{
    WCHAR Counts[256] = L"", Command[MAX_PATH + 64], Path[MAX_PATH];
    TOKEN_MANDATORY_LABEL Label = { { 0 } };
    TOKEN_MANDATORY_POLICY Policy = { TOKEN_MANDATORY_POLICY_NO_WRITE_UP };
    TOKEN_MANDATORY_POLICY Current = { 0 };
    DWORD Length;
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Process;
    HANDLE Token, LowToken;
    PSID LowSid = NULL;
    DWORD ExitCode = 1;
    BOOL Ok;
    UINT i;

    for (i = 0; i < ARRAYSIZE(Stores); i++)
    {
        LONG Count = CountStore(Stores[i].Location, 0, Stores[i].Name);
        WCHAR Item[16];

        ok(Count >= 0, "%ls store %lx failed to open with %ld\n", Stores[i].Name,
           Stores[i].Location >> CERT_SYSTEM_STORE_LOCATION_SHIFT, -Count);
        _snwprintf(Item, ARRAYSIZE(Item), L"%s%ld", i ? L"," : L"", Count);
        wcscat(Counts, Item);
    }
    ok(SetEnvironmentVariableW(L"LNT_STORE_COUNTS", Counts), "SetEnvironmentVariable failed with %lu\n", GetLastError());

    Ok = OpenProcessToken(GetCurrentProcess(), TOKEN_DUPLICATE | TOKEN_QUERY | TOKEN_ADJUST_DEFAULT | TOKEN_ASSIGN_PRIMARY, &Token);
    ok(Ok, "OpenProcessToken failed with %lu\n", GetLastError());
    if (!Ok)
        return;
    Ok = DuplicateTokenEx(Token, MAXIMUM_ALLOWED, NULL, SecurityImpersonation, TokenPrimary, &LowToken);
    CloseHandle(Token);
    ok(Ok, "DuplicateTokenEx failed with %lu\n", GetLastError());
    if (!Ok)
        return;
    Ok = ConvertStringSidToSidW(L"S-1-16-4096", &LowSid);
    ok(Ok, "ConvertStringSidToSid failed with %lu\n", GetLastError());
    if (Ok)
    {
        Label.Label.Attributes = SE_GROUP_INTEGRITY;
        Label.Label.Sid = LowSid;
        Ok = SetTokenInformation(LowToken, TokenIntegrityLevel, &Label, sizeof(Label) + GetLengthSid(LowSid));
        ok(Ok, "Setting the low integrity level failed with %lu\n", GetLastError());
        LocalFree(LowSid);
    }
    if (Ok)
    {
        Ok = GetTokenInformation(LowToken, TokenMandatoryPolicy, &Current, sizeof(Current), &Length);
        ok(Ok, "Reading the mandatory policy failed with %lu\n", GetLastError());
    }
    /* Changing the policy needs SeTcbPrivilege, which an administrator does not hold. */
    if (Ok && !(Current.Policy & TOKEN_MANDATORY_POLICY_NO_WRITE_UP))
    {
        Ok = SetTokenInformation(LowToken, TokenMandatoryPolicy, &Policy, sizeof(Policy));
        ok(Ok, "Setting the no-write-up policy failed with %lu\n", GetLastError());
    }

    GetModuleFileNameW(NULL, Path, ARRAYSIZE(Path));
    _snwprintf(Command, ARRAYSIZE(Command), L"\"%s\" SystemStoreLowIntegrityChild", Path);
    Startup.dwFlags = STARTF_USESTDHANDLES;
    Startup.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
    Startup.hStdOutput = GetStdHandle(STD_OUTPUT_HANDLE);
    Startup.hStdError = GetStdHandle(STD_ERROR_HANDLE);
    fflush(stdout);
    Ok = Ok && CreateProcessAsUserW(LowToken, NULL, Command, NULL, NULL, TRUE, 0, NULL, NULL, &Startup, &Process);
    ok(Ok, "Starting the low integrity child failed with %lu\n", GetLastError());
    CloseHandle(LowToken);
    if (!Ok)
        return;
    ok(WaitForSingleObject(Process.hProcess, 30000) == WAIT_OBJECT_0, "The low integrity child did not finish\n");
    GetExitCodeProcess(Process.hProcess, &ExitCode);
    ok(ExitCode == 0, "The low integrity child reported %lu failures\n", ExitCode);
    CloseHandle(Process.hThread);
    CloseHandle(Process.hProcess);
}
