/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A component that requires another gets it chosen, installed first and checked before its own install
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "setuphost.h"
#include "base/setup/libernt/apps.c"
#include "base/setup/libernt/applang.c"
#include "componentlist.h"

#define CHECK(e) do { Checks++; if (!(e)) { Failures++; printf("line %d: check failed: %s\n", __LINE__, #e); } } while (0)
#define PAGE ((HWND)0x1234)
#define LIST ((HWND)0x5678)
#define ICU_FILE L"C:\\Windows\\3rdParty\\ICU-LICENSE"
#define SHELL_FILE L"C:\\Program Files\\Shell\\shell.exe"

static const COMPONENT_LINE Inf[] =
{
    { L"Apps.amd64", L"Shell", { L"Shell" } },
    { L"Apps.amd64", L"Lone", { L"Lone" } },
    { L"Apps.amd64", L"ICU", { L"ICU" } },
    { L"Apps.amd64", L"Other", { L"Other" } },
    { L"Shell", L"Name", { L"Shell" } }, { L"Shell", L"Url", { L"u" } }, { L"Shell", L"File", { L"shell.msi" } },
    { L"Shell", L"Type", { L"msi" } }, { L"Shell", L"Sha256", { ZEROS } },
    { L"Shell", L"Arguments", { L"PLUGIN=6.3 USE_MU=0" } }, { L"Shell", L"Requires", { L"ICU" } },
    { L"Shell", L"Detect", { SHELL_FILE } },
    { L"Lone", L"Name", { L"Lone" } }, { L"Lone", L"Url", { L"u" } }, { L"Lone", L"File", { L"lone.msi" } },
    { L"Lone", L"Type", { L"msi" } }, { L"Lone", L"Sha256", { ZEROS } }, { L"Lone", L"Requires", { L"Missing" } },
    { L"ICU", L"Name", { L"ICU" } }, { L"ICU", L"Url", { L"u" } }, { L"ICU", L"File", { L"icu.msi" } },
    { L"ICU", L"Type", { L"msi" } }, { L"ICU", L"Sha256", { ZEROS } }, { L"ICU", L"Preselected", { L"no" } },
    { L"ICU", L"Detect", { ICU_FILE } },
    { L"Other", L"Name", { L"Other" } }, { L"Other", L"Url", { L"u" } }, { L"Other", L"File", { L"other.msi" } },
    { L"Other", L"Type", { L"msi" } }, { L"Other", L"Sha256", { ZEROS } }, { L"Other", L"Preselected", { L"no" } },
};
static const ULONG InfLines = ARRAYSIZE(Inf);

static unsigned Checks, Failures;
static BOOL Checked[8];
static char Log[512];
static DWORD IcuResult, IcuDownload;
static PKGQ_CALLBACKS Queue;
static ULONG QueueCount, Requires[8], RequireCalls;
static DWORD Results[8];

static VOID Note(const char *Format, PCWSTR Text)
{
    char Narrow[96];
    ULONG Index = 0;

    for (; Text && Text[Index] && Index < sizeof(Narrow) - 1; Index++)
        Narrow[Index] = (char)Text[Index];
    Narrow[Index] = 0;
    snprintf(Log + strlen(Log), sizeof(Log) - strlen(Log), Format, Narrow);
}

HWND WINAPI GetDlgItem(HWND Dialog, INT Id) { return LIST; }
BOOL WINAPI SetDlgItemTextW(HWND Dialog, INT Id, LPCWSTR Text) { return TRUE; }
UINT WINAPI GetWindowsDirectoryW(LPWSTR Path, UINT Count) { return 0; }
LRESULT WINAPI SendMessageW(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam)
{
    LPLVITEMW Item = (LPLVITEMW)lParam;

    CHECK(Window == LIST);
    switch (Message)
    {
        case LVM_GETITEMCOUNT:
            return OobeAppCount;
        case LVM_GETITEMW:
            Item->lParam = Item->iItem;
            return TRUE;
        case LVM_GETITEMSTATE:
            return INDEXTOSTATEIMAGEMASK(Checked[wParam] ? 2 : 1);
        case LVM_SETITEMSTATE:
        {
            NMLISTVIEW Change = { { LIST, IDC_APPLIST, LVN_ITEMCHANGED }, (INT)wParam };

            if (Checked[wParam] == (Item->state == INDEXTOSTATEIMAGEMASK(2)))
                return TRUE;
            Change.uOldState = INDEXTOSTATEIMAGEMASK(Checked[wParam] ? 2 : 1);
            Change.uNewState = Item->state;
            Change.uChanged = LVIF_STATE;
            Change.lParam = (LPARAM)wParam;
            Checked[wParam] = Item->state == INDEXTOSTATEIMAGEMASK(2);
            AppsPageProc(PAGE, WM_NOTIFY, IDC_APPLIST, (LPARAM)&Change);
            return TRUE;
        }
    }
    CHECK(!"unexpected message");
    return 0;
}

HANDLE WINAPI CreateFileW(LPCWSTR Name, DWORD Access, DWORD Share, LPSECURITY_ATTRIBUTES Security, DWORD Disposition,
                          DWORD Attributes, HANDLE Template) { return (HANDLE)1; }
BOOL WINAPI ReadFile(HANDLE File, LPVOID Buffer, DWORD Size, LPDWORD Read, LPOVERLAPPED Overlapped)
{
    *Read = 0;
    return TRUE;
}
BOOL WINAPI CloseHandle(HANDLE Handle) { return TRUE; }
NTSTATUS WINAPI BCryptOpenAlgorithmProvider(BCRYPT_ALG_HANDLE *Algorithm, LPCWSTR Id, LPCWSTR Provider, ULONG Flags)
{
    *Algorithm = (HANDLE)1;
    return 0;
}
NTSTATUS WINAPI BCryptCreateHash(BCRYPT_ALG_HANDLE Algorithm, BCRYPT_HASH_HANDLE *Hash, PUCHAR Object, ULONG Size,
                                 PUCHAR Secret, ULONG SecretSize, ULONG Flags)
{
    *Hash = (HANDLE)1;
    return 0;
}
NTSTATUS WINAPI BCryptFinishHash(BCRYPT_HASH_HANDLE Hash, PUCHAR Output, ULONG Size, ULONG Flags)
{
    memset(Output, 0, Size);
    return 0;
}
NTSTATUS WINAPI BCryptDestroyHash(BCRYPT_HASH_HANDLE Hash) { return 0; }
NTSTATUS WINAPI BCryptCloseAlgorithmProvider(BCRYPT_ALG_HANDLE Algorithm, ULONG Flags) { return 0; }
DWORD WINAPI FormatMessageW(DWORD Flags, LPCVOID Source, DWORD Id, DWORD Language, LPWSTR Buffer, DWORD Size,
                            va_list *Arguments) { Buffer[0] = 0; return 1; }

INSTALLUILEVEL WINAPI MsiSetInternalUI(INSTALLUILEVEL Level, HWND *Window) { return Level; }
UINT WINAPI MsiInstallProductW(LPCWSTR Path, LPCWSTR Line)
{
    Note("install:%s", wcsrchr(Path, L'\\') + 1);
    Note("[%s] ", Line);
    return wcsstr(Path, L"icu.msi") ? IcuResult : ERROR_SUCCESS;
}

VOID PkgqCacheCleanup(ULONG Days) { }
DWORD PkgqCachePath(PCWSTR Url, PCWSTR File, PWSTR Path, SIZE_T Count)
{
    if (IcuDownload && !wcscmp(File, L"icu.msi"))
        return IcuDownload;
    wcscpy(Path, L"C:\\cache\\");
    wcscat(Path, File);
    return ERROR_SUCCESS;
}
BOOLEAN PkgqCacheReady(PCWSTR Path) { return TRUE; }
VOID PkgqCacheDiscard(PCWSTR Path) { }
VOID PkgqCacheDiscardFolder(PCWSTR Folder) { }
VOID PkgqReportProgress(PPKGQ_QUEUE Package, ULONG Index, ULONG Percent) { }
PPKGQ_QUEUE PkgqCreate(ULONG Count, const ULONG *Flags, const PKGQ_CALLBACKS *Callbacks)
{
    ULONG Index;

    Queue = *Callbacks;
    QueueCount = Count;
    RequireCalls = 0;
    for (Index = 0; Index < ARRAYSIZE(Requires); Index++)
        Requires[Index] = PKGQ_NO_REQUIREMENT;
    return (PPKGQ_QUEUE)1;
}
BOOLEAN PkgqRequire(PPKGQ_QUEUE Package, ULONG Index, ULONG Required)
{
    CHECK(Index < QueueCount && Required < QueueCount && Index != Required);
    RequireCalls++;
    Requires[Index] = Required;
    return TRUE;
}
/* Downloads every item, then installs the items no other one requires last, as the scheduler orders them */
DWORD PkgqRun(PPKGQ_QUEUE Package)
{
    ULONG Index, Pass;

    for (Index = 0; Index < QueueCount; Index++)
        Results[Index] = Queue.Download(Queue.Context, Package, Index);
    for (Pass = 0; Pass < 2; Pass++)
    {
        for (Index = 0; Index < QueueCount; Index++)
        {
            if ((Requires[Index] == PKGQ_NO_REQUIREMENT) != (Pass == 0) || Results[Index] != ERROR_SUCCESS)
                continue;
            Results[Index] = Queue.Install(Queue.Context, Package, Index);
        }
    }
    return ERROR_SUCCESS;
}
PKGQ_STATE PkgqGetState(PPKGQ_QUEUE Package, ULONG Index) { return PkgqInstalled; }
VOID PkgqDestroy(PPKGQ_QUEUE Package) { }

static POOBE_APP Find(PCWSTR Section)
{
    ULONG Index;

    for (Index = 0; Index < OobeAppCount; Index++)
        if (!wcscmp(OobeApps[Index].Section, Section))
            return &OobeApps[Index];
    return NULL;
}

static VOID Load(PCWSTR First, BOOL IncludePresent)
{
    free(OobeApps);
    Files[0] = First;
    Files[1] = NULL;
    OobeAppCount = LoadOobeApps(&OobeApps, IncludePresent);
    memset(Checked, 0, sizeof(Checked));
}

static VOID Tick(PCWSTR Section, BOOL State)
{
    ListView_SetCheckState(LIST, (INT)(Find(Section) - OobeApps), State);
}

static BOOL IsTicked(PCWSTR Section) { return Checked[Find(Section) - OobeApps]; }

static VOID TestList(VOID)
{
    Load(NULL, FALSE);
    CHECK(OobeAppCount == 3 && !Find(L"Lone"));
    CHECK(Find(L"Shell") && !wcscmp(Find(L"Shell")->Requires, L"ICU"));
    CHECK(Find(L"Shell") && Find(L"Shell")->Selected);
    CHECK(Find(L"ICU") && Find(L"ICU")->Selected);
    CHECK(Find(L"Other") && !Find(L"Other")->Selected);

    Load(ICU_FILE, FALSE);
    CHECK(OobeAppCount == 2 && !Find(L"ICU"));
    CHECK(Find(L"Shell") && !Find(L"Shell")->Requires[0] && Find(L"Shell")->Selected);

    Load(ICU_FILE, TRUE);
    CHECK(OobeAppCount == 3 && Find(L"ICU") && Find(L"ICU")->Present && !Find(L"ICU")->Selected);
    CHECK(Find(L"Shell") && !Find(L"Shell")->Requires[0]);

    Load(SHELL_FILE, TRUE);
    CHECK(Find(L"Shell") && Find(L"Shell")->Present && !Find(L"Shell")->Selected);
    CHECK(Find(L"ICU") && !Find(L"ICU")->Selected);
}

static VOID TestTicks(VOID)
{
    Load(NULL, FALSE);
    Tick(L"Other", TRUE);
    Tick(L"Shell", TRUE);
    CHECK(IsTicked(L"Shell") && IsTicked(L"ICU") && IsTicked(L"Other"));
    Tick(L"ICU", FALSE);
    CHECK(!IsTicked(L"Shell") && !IsTicked(L"ICU") && IsTicked(L"Other"));
    Tick(L"ICU", TRUE);
    CHECK(!IsTicked(L"Shell") && IsTicked(L"ICU"));
    Tick(L"Shell", TRUE);
    Tick(L"Shell", FALSE);
    CHECK(!IsTicked(L"Shell") && IsTicked(L"ICU"));
    Tick(L"Other", FALSE);
    CHECK(!IsTicked(L"Shell") && IsTicked(L"ICU") && !IsTicked(L"Other"));

    Load(ICU_FILE, TRUE);
    wcscpy(Find(L"Shell")->Requires, L"ICU");
    Tick(L"Shell", TRUE);
    CHECK(IsTicked(L"Shell") && !IsTicked(L"ICU"));
    Tick(L"ICU", TRUE);
    Tick(L"ICU", FALSE);
    CHECK(IsTicked(L"Shell") && !IsTicked(L"ICU"));
}

static VOID Install(BOOL Unattended, DWORD Icu, DWORD IcuFetch)
{
    IcuResult = Icu;
    IcuDownload = IcuFetch;
    Log[0] = 0;
    CHECK(InstallOobeApps(OobeApps, OobeAppCount, Unattended, NULL) == ERROR_SUCCESS);
}

static VOID TestInstall(VOID)
{
    Load(NULL, FALSE);
    Find(L"ICU")->Selected = FALSE;
    Install(FALSE, ERROR_SUCCESS, 0);
    CHECK(QueueCount == 2 && RequireCalls == 1 && Requires[0] == 1 && Requires[1] == PKGQ_NO_REQUIREMENT);
    CHECK(!strcmp(Log, "install:icu.msi[REBOOT=ReallySuppress] install:shell.msi[REBOOT=ReallySuppress PLUGIN=6.3 USE_MU=0] "));
    CHECK(Find(L"Shell")->Result == ERROR_SUCCESS && Find(L"ICU")->Result == ERROR_SUCCESS);

    Load(NULL, FALSE);
    Install(FALSE, ERROR_INSTALL_FAILURE, 0);
    CHECK(!strcmp(Log, "install:icu.msi[REBOOT=ReallySuppress] "));
    CHECK(Find(L"ICU")->Result == ERROR_INSTALL_FAILURE);
    CHECK(Find(L"Shell")->Result == ERROR_INSTALL_PREREQUISITE_FAILED && Results[0] == ERROR_INSTALL_PREREQUISITE_FAILED);

    Load(NULL, FALSE);
    Install(FALSE, ERROR_SUCCESS, ERROR_PATH_NOT_FOUND);
    CHECK(!strcmp(Log, "") && Find(L"ICU")->Result == ERROR_PATH_NOT_FOUND);
    CHECK(Find(L"Shell")->Result == ERROR_INSTALL_PREREQUISITE_FAILED);

    Load(NULL, FALSE);
    Find(L"Shell")->Selected = Find(L"ICU")->Selected = FALSE;
    Find(L"Shell")->Unattended = TRUE;
    Install(TRUE, ERROR_SUCCESS, 0);
    CHECK(QueueCount == 2 && RequireCalls == 1 && Requires[0] == 1);
    CHECK(!strcmp(Log, "install:icu.msi[REBOOT=ReallySuppress] install:shell.msi[REBOOT=ReallySuppress PLUGIN=6.3 USE_MU=0] "));

    Load(NULL, FALSE);
    Find(L"Shell")->Selected = FALSE;
    Install(FALSE, ERROR_SUCCESS, 0);
    CHECK(QueueCount == 1 && RequireCalls == 0 && !strcmp(Log, "install:icu.msi[REBOOT=ReallySuppress] "));

    Load(ICU_FILE, FALSE);
    Install(FALSE, ERROR_INSTALL_FAILURE, 0);
    CHECK(QueueCount == 1 && RequireCalls == 0);
    CHECK(!strcmp(Log, "install:shell.msi[REBOOT=ReallySuppress PLUGIN=6.3 USE_MU=0] "));
    CHECK(Find(L"Shell")->Result == ERROR_SUCCESS);

    Load(SHELL_FILE, TRUE);
    Find(L"Shell")->Selected = TRUE;
    Install(FALSE, ERROR_SUCCESS, 0);
    CHECK(strstr(Log, "install:shell.msi[REBOOT=ReallySuppress REINSTALL=ALL REINSTALLMODE=amus PLUGIN=6.3 USE_MU=0] "));
}

int main(void)
{
    TestList();
    TestTicks();
    TestInstall();
    return (printf("%u checks, %u failures\n", Checks, Failures), Failures != 0);
}
