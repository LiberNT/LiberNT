/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests print-job ownership and cross-user job control permissions
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>

#define WIN32_NO_STATUS
#include <windef.h>
#include <winbase.h>
#include <wingdi.h>
#include <winspool.h>
#include <lm.h>
#include <strsafe.h>

#define JOBSEC_PASSWORD L"JobSec!2026x"

typedef struct _JOBSEC_TEST_USERS
{
    WCHAR Owner[16];
    WCHAR Other[16];
    WCHAR Password[24];
    HANDLE OwnerToken;
    HANDLE OtherToken;
    BOOL OwnerCreated;
    BOOL OtherCreated;
} JOBSEC_TEST_USERS, *PJOBSEC_TEST_USERS;

static BOOL
JobSecJobIsGone(HANDLE hPrinter, DWORD dwJobId)
{
    BYTE abJob[2048];
    DWORD cbNeeded = 0;

    return !GetJobW(hPrinter, dwJobId, 1, abJob, sizeof(abJob), &cbNeeded);
}

static VOID
JobSecPurgeJobs(HANDLE hPrinter)
{
    DWORD cbNeeded = 0;
    DWORD cReturned = 0;
    DWORD i;
    PJOB_INFO_1W pJobs;

    EnumJobsW(hPrinter, 0, 256, 1, NULL, 0, &cbNeeded, &cReturned);
    if (!cbNeeded)
        return;

    pJobs = HeapAlloc(GetProcessHeap(), 0, cbNeeded);
    if (!pJobs)
        return;
    if (EnumJobsW(hPrinter, 0, 256, 1, (PBYTE)pJobs, cbNeeded, &cbNeeded, &cReturned))
    {
        for (i = 0; i < cReturned; i++)
            SetJobW(hPrinter, pJobs[i].JobId, 0, NULL, JOB_CONTROL_DELETE);
    }
    HeapFree(GetProcessHeap(), 0, pJobs);
}

static BOOL
JobSecDeleteTestPrinter(PCWSTR pwszPrinter)
{
    HANDLE hPrinter;
    PRINTER_DEFAULTSW Defaults;

    ZeroMemory(&Defaults, sizeof(Defaults));
    Defaults.DesiredAccess = PRINTER_ALL_ACCESS;
    if (!OpenPrinterW((PWSTR)pwszPrinter, &hPrinter, &Defaults))
    {
        trace("OpenPrinterW(%ls) for deletion failed with %lu\n", pwszPrinter, GetLastError());
        return FALSE;
    }

    JobSecPurgeJobs(hPrinter);
    if (!DeletePrinter(hPrinter))
    {
        trace("DeletePrinter(%ls) failed with %lu\n", pwszPrinter, GetLastError());
        ClosePrinter(hPrinter);
        return FALSE;
    }
    return ClosePrinter(hPrinter);
}

static BOOL
JobSecCreateTestPrinter(PCWSTR pwszDriverName, PCWSTR pwszPrinterName)
{
    PRINTER_INFO_2W Info2;
    HANDLE hPrinter;

    ZeroMemory(&Info2, sizeof(Info2));
    Info2.pPrinterName = (PWSTR)pwszPrinterName;
    Info2.pPortName = (PWSTR)L"LPT1:";
    Info2.pDriverName = (PWSTR)pwszDriverName;
    Info2.pPrintProcessor = (PWSTR)L"winprint";
    Info2.pDatatype = (PWSTR)L"RAW";

    hPrinter = AddPrinterW(NULL, 2, (PBYTE)&Info2);
    if (!hPrinter)
        return FALSE;
    ClosePrinter(hPrinter);
    return TRUE;
}

static BOOL
JobSecChoosePrinter(PWSTR pwszPrinterName, DWORD cchPrinterName, PBOOL pbCreated)
{
    static PCWSTR CandidateDrivers[] =
    {
        L"Microsoft Print to PDF",
        L"Microsoft XPS Document Writer",
        L"LiberNT Print to File"
    };
    DWORD i;

    *pbCreated = FALSE;
    StringCchPrintfW(pwszPrinterName, cchPrinterName, L"P4JS%08lx%08lx", GetTickCount(), GetCurrentProcessId());
    for (i = 0; i < ARRAYSIZE(CandidateDrivers); i++)
    {
        if (JobSecCreateTestPrinter(CandidateDrivers[i], pwszPrinterName))
        {
            *pbCreated = TRUE;
            return TRUE;
        }
    }

    return FALSE;
}

static NET_API_STATUS
JobSecAddUser(PCWSTR pwszUser, PCWSTR pwszPassword)
{
    USER_INFO_1 Info;

    ZeroMemory(&Info, sizeof(Info));
    Info.usri1_name = (PWSTR)pwszUser;
    Info.usri1_password = (PWSTR)pwszPassword;
    Info.usri1_priv = USER_PRIV_USER;
    Info.usri1_flags = UF_SCRIPT | UF_DONT_EXPIRE_PASSWD;
    return NetUserAdd(NULL, 1, (LPBYTE)&Info, NULL);
}

static VOID
JobSecCleanupUsers(PJOBSEC_TEST_USERS Users)
{
    if (Users->OwnerToken)
    {
        CloseHandle(Users->OwnerToken);
        Users->OwnerToken = NULL;
    }
    if (Users->OtherToken)
    {
        CloseHandle(Users->OtherToken);
        Users->OtherToken = NULL;
    }
    if (Users->OwnerCreated)
    {
        NetUserDel(NULL, Users->Owner);
        Users->OwnerCreated = FALSE;
    }
    if (Users->OtherCreated)
    {
        NetUserDel(NULL, Users->Other);
        Users->OtherCreated = FALSE;
    }
}

static BOOL
JobSecAddToUsersGroup(PCWSTR pwszUser)
{
    SID_IDENTIFIER_AUTHORITY NtAuthority = { SECURITY_NT_AUTHORITY };
    WCHAR wszGroup[GNLEN + 1];
    WCHAR wszDomain[DNLEN + 1];
    DWORD cchGroup = ARRAYSIZE(wszGroup);
    DWORD cchDomain = ARRAYSIZE(wszDomain);
    LOCALGROUP_MEMBERS_INFO_3 Member;
    NET_API_STATUS Status;
    SID_NAME_USE Use;
    PSID pUsersSid;

    if (!AllocateAndInitializeSid(&NtAuthority, 2, SECURITY_BUILTIN_DOMAIN_RID, DOMAIN_ALIAS_RID_USERS,
                                  0, 0, 0, 0, 0, 0, &pUsersSid))
    {
        ok(0, "AllocateAndInitializeSid(Users) failed with %lu\n", GetLastError());
        return FALSE;
    }

    if (!LookupAccountSidW(NULL, pUsersSid, wszGroup, &cchGroup, wszDomain, &cchDomain, &Use))
    {
        ok(0, "LookupAccountSidW(Users) failed with %lu\n", GetLastError());
        FreeSid(pUsersSid);
        return FALSE;
    }
    FreeSid(pUsersSid);

    Member.lgrmi3_domainandname = (PWSTR)pwszUser;
    Status = NetLocalGroupAddMembers(NULL, wszGroup, 3, (PBYTE)&Member, 1);
    ok(Status == NERR_Success, "Adding %ls to %ls failed with %lu\n", pwszUser, wszGroup, Status);
    return Status == NERR_Success;
}


static BOOL
JobSecCreateUsers(PJOBSEC_TEST_USERS Users, DWORD dwNonce)
{
    NET_API_STATUS Status;

    ZeroMemory(Users, sizeof(*Users));
    StringCchPrintfW(Users->Owner, ARRAYSIZE(Users->Owner), L"jsa%06lx", dwNonce & 0xFFFFFF);
    StringCchPrintfW(Users->Other, ARRAYSIZE(Users->Other), L"jsb%06lx", dwNonce & 0xFFFFFF);
    StringCchCopyW(Users->Password, ARRAYSIZE(Users->Password), JOBSEC_PASSWORD);

    Status = JobSecAddUser(Users->Owner, Users->Password);
    if (Status != NERR_Success)
    {
        if (Status == ERROR_ACCESS_DENIED)
            skip("Creating the owner user needs administrator rights\n");
        else
            ok(0, "NetUserAdd(%ls) failed with %lu\n", Users->Owner, Status);
        return FALSE;
    }
    Users->OwnerCreated = TRUE;

    Status = JobSecAddUser(Users->Other, Users->Password);
    if (Status != NERR_Success)
    {
        ok(0, "NetUserAdd(%ls) failed with %lu\n", Users->Other, Status);
        return FALSE;
    }
    Users->OtherCreated = TRUE;

    if (!JobSecAddToUsersGroup(Users->Owner) ||
        !JobSecAddToUsersGroup(Users->Other))
    {
        return FALSE;
    }

    if (!LogonUserW(Users->Owner, L".", Users->Password, LOGON32_LOGON_INTERACTIVE,
                    LOGON32_PROVIDER_DEFAULT, &Users->OwnerToken))
    {
        ok(0, "LogonUserW(%ls) failed with %lu\n", Users->Owner, GetLastError());
        return FALSE;
    }

    if (!LogonUserW(Users->Other, L".", Users->Password, LOGON32_LOGON_INTERACTIVE,
                    LOGON32_PROVIDER_DEFAULT, &Users->OtherToken))
    {
        ok(0, "LogonUserW(%ls) failed with %lu\n", Users->Other, GetLastError());
        return FALSE;
    }

    return TRUE;
}

static DWORD
JobSecSubmitPausedJobAs(HANDLE hToken, PCWSTR pwszPrinterName, PCWSTR pwszDocumentName)
{
    static const BYTE abData[] = "%PDF-1.4\n% job-security probe\n";
    DOC_INFO_1W DocInfo;
    DWORD cbWritten = 0;
    DWORD dwJobId = 0;
    DWORD dwResult = 0;
    HANDLE hPrinter = NULL;

    if (!ImpersonateLoggedOnUser(hToken))
    {
        ok(0, "ImpersonateLoggedOnUser failed with %lu\n", GetLastError());
        return 0;
    }

    if (!OpenPrinterW((PWSTR)pwszPrinterName, &hPrinter, NULL))
    {
        ok(0, "OpenPrinterW(%ls) while impersonating failed with %lu\n", pwszPrinterName, GetLastError());
        goto Cleanup;
    }

    ZeroMemory(&DocInfo, sizeof(DocInfo));
    DocInfo.pDocName = (PWSTR)pwszDocumentName;
    dwJobId = StartDocPrinterW(hPrinter, 1, (PBYTE)&DocInfo);
    ok(dwJobId != 0, "StartDocPrinterW(%ls) while impersonating failed with %lu\n", pwszDocumentName, GetLastError());
    if (!dwJobId)
        goto Cleanup;

    ok(WritePrinter(hPrinter, (PBYTE)abData, sizeof(abData) - 1, &cbWritten),
       "WritePrinter failed with %lu\n", GetLastError());
    ok(SetJobW(hPrinter, dwJobId, 0, NULL, JOB_CONTROL_PAUSE),
       "Owner could not pause its own job, error %lu\n", GetLastError());
    ok(EndDocPrinter(hPrinter), "EndDocPrinter failed with %lu\n", GetLastError());
    dwResult = dwJobId;

Cleanup:
    if (hPrinter)
        ClosePrinter(hPrinter);
    RevertToSelf();
    return dwResult;
}

static BOOL
JobSecTryCommandAs(HANDLE hToken, PCWSTR pwszPrinterName, DWORD dwJobId,
                   DWORD dwCommand, PDWORD pdwError, PBOOL pbOpened)
{
    BOOL bResult = FALSE;
    HANDLE hPrinter = NULL;

    *pdwError = ERROR_SUCCESS;
    *pbOpened = FALSE;
    if (!ImpersonateLoggedOnUser(hToken))
    {
        *pdwError = GetLastError();
        return FALSE;
    }

    if (OpenPrinterW((PWSTR)pwszPrinterName, &hPrinter, NULL))
    {
        *pbOpened = TRUE;
        SetLastError(ERROR_SUCCESS);
        bResult = SetJobW(hPrinter, dwJobId, 0, NULL, dwCommand);
        *pdwError = GetLastError();
        ClosePrinter(hPrinter);
    }
    else
    {
        *pdwError = GetLastError();
    }

    RevertToSelf();
    return bResult;
}

START_TEST(JobSecurity)
{
    JOBSEC_TEST_USERS Users;
    DWORD dwError = ERROR_SUCCESS;
    DWORD dwJobOwner = 0;
    DWORD dwJobAdmin = 0;
    DWORD dwNonce = (GetTickCount() ^ (GetCurrentProcessId() << 16)) & 0xFFFFFF;
    BOOL bCreatedPrinter = FALSE;
    BOOL bOpened = FALSE;
    BOOL bResult;
    HANDLE hPrinter = NULL;
    WCHAR wszPrinterName[256] = {0};
    WCHAR wszDocument[128];

    if (!JobSecChoosePrinter(wszPrinterName, ARRAYSIZE(wszPrinterName), &bCreatedPrinter))
    {
        skip("No usable local printer or print-to-file driver is available\n");
        return;
    }
    trace("job-security printer=%ls\n", wszPrinterName);

    if (!JobSecCreateUsers(&Users, dwNonce))
    {
        JobSecCleanupUsers(&Users);
        if (bCreatedPrinter)
            JobSecDeleteTestPrinter(wszPrinterName);
        return;
    }

    StringCchPrintfW(wszDocument, ARRAYSIZE(wszDocument), L"P4 security owner %06lx", (unsigned long)dwNonce);
    dwJobOwner = JobSecSubmitPausedJobAs(Users.OwnerToken, wszPrinterName, wszDocument);
    StringCchPrintfW(wszDocument, ARRAYSIZE(wszDocument), L"P4 security admin %06lx", (unsigned long)dwNonce);
    dwJobAdmin = JobSecSubmitPausedJobAs(Users.OwnerToken, wszPrinterName, wszDocument);
    ok(dwJobOwner != 0 && dwJobAdmin != 0, "Owner job submission failed (%lu, %lu)\n", dwJobOwner, dwJobAdmin);
    if (!dwJobOwner || !dwJobAdmin)
        goto Cleanup;

    SetLastError(ERROR_SUCCESS);
    bResult = JobSecTryCommandAs(Users.OtherToken, wszPrinterName, dwJobOwner,
                                 JOB_CONTROL_DELETE, &dwError, &bOpened);
    ok(bOpened, "Another user could not open the printer for DELETE, error %lu\n", dwError);
    ok(!bResult, "Another user unexpectedly deleted the job\n");
    ok(dwError == ERROR_ACCESS_DENIED,
       "Cross-user DELETE error was %lu instead of ERROR_ACCESS_DENIED\n", dwError);

    bResult = JobSecTryCommandAs(Users.OtherToken, wszPrinterName, dwJobOwner,
                                 JOB_CONTROL_CANCEL, &dwError, &bOpened);
    ok(bOpened, "Another user could not open the printer for CANCEL, error %lu\n", dwError);
    ok(!bResult, "Another user unexpectedly cancelled the job\n");
    ok(dwError == ERROR_ACCESS_DENIED,
       "Cross-user CANCEL error was %lu instead of ERROR_ACCESS_DENIED\n", dwError);

    bResult = JobSecTryCommandAs(Users.OtherToken, wszPrinterName, dwJobOwner,
                                 JOB_CONTROL_PAUSE, &dwError, &bOpened);
    ok(bOpened, "Another user could not open the printer for PAUSE, error %lu\n", dwError);
    ok(!bResult, "Another user unexpectedly paused the job\n");
    ok(dwError == ERROR_ACCESS_DENIED,
       "Cross-user PAUSE error was %lu instead of ERROR_ACCESS_DENIED\n", dwError);

    bResult = JobSecTryCommandAs(Users.OtherToken, wszPrinterName, dwJobOwner,
                                 JOB_CONTROL_RESTART, &dwError, &bOpened);
    ok(bOpened, "Another user could not open the printer for RESTART, error %lu\n", dwError);
    ok(!bResult, "Another user unexpectedly restarted the job\n");
    ok(dwError == ERROR_ACCESS_DENIED,
       "Cross-user RESTART error was %lu instead of ERROR_ACCESS_DENIED\n", dwError);

    bResult = JobSecTryCommandAs(Users.OwnerToken, wszPrinterName, dwJobOwner,
                                 JOB_CONTROL_DELETE, &dwError, &bOpened);
    ok(bOpened, "The owner could not reopen its printer for DELETE, error %lu\n", dwError);
    ok(bResult, "The job owner could not delete its own job, error %lu\n", dwError);
    if (bResult && OpenPrinterW(wszPrinterName, &hPrinter, NULL))
    {
        ok(JobSecJobIsGone(hPrinter, dwJobOwner),
           "The owner-deleted job was not reclaimed\n");
        ClosePrinter(hPrinter);
        hPrinter = NULL;
        dwJobOwner = 0;
    }

    if (OpenPrinterW(wszPrinterName, &hPrinter, NULL))
    {
        SetLastError(ERROR_SUCCESS);
        ok(SetJobW(hPrinter, dwJobAdmin, 0, NULL, JOB_CONTROL_DELETE),
           "An administrator could not delete another user's job, error %lu\n", GetLastError());
        ok(JobSecJobIsGone(hPrinter, dwJobAdmin),
           "The administrator-deleted job was not reclaimed\n");
        ClosePrinter(hPrinter);
        hPrinter = NULL;
        dwJobAdmin = 0;
    }
    else
    {
        ok(0, "OpenPrinterW(%ls) as the test user failed with %lu\n", wszPrinterName, GetLastError());
    }

Cleanup:
    if (hPrinter)
        ClosePrinter(hPrinter);

    RevertToSelf();
    if ((dwJobOwner || dwJobAdmin) && OpenPrinterW(wszPrinterName, &hPrinter, NULL))
    {
        if (dwJobOwner)
        {
            SetJobW(hPrinter, dwJobOwner, 0, NULL, JOB_CONTROL_DELETE);
            JobSecJobIsGone(hPrinter, dwJobOwner);
        }
        if (dwJobAdmin)
        {
            SetJobW(hPrinter, dwJobAdmin, 0, NULL, JOB_CONTROL_DELETE);
            JobSecJobIsGone(hPrinter, dwJobAdmin);
        }
        ClosePrinter(hPrinter);
    }

    JobSecCleanupUsers(&Users);
    if (bCreatedPrinter)
        ok(JobSecDeleteTestPrinter(wszPrinterName), "Deleting the temporary printer failed with %lu\n", GetLastError());
}
