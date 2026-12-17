/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Setup installs one .NET runtime at most: choosing, replacing and falling back between the two it offers
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "setuphost.h"
#include "base/setup/libernt/apps.c"
#include "base/setup/libernt/applang.c"
#include "componentlist.h"

#define CHECK(e) do { Checks++; if (!(e)) { Failures++; printf("line %d: check failed: %s\n", __LINE__, #e); } } while (0)
#define PAGE ((HWND)0x1234)
#define LIST ((HWND)0x5678)
#define MONO_FILE L"C:\\Windows\\mono.dll"
#define NET_FILE L"C:\\Windows\\clr.dll"

static const COMPONENT_LINE Inf[] =
{
    { L"Apps.amd64", L"Other", { L"Other" } },
    { L"Apps.amd64", L"Mono", { L"Mono" } },
    { L"Apps.amd64", L"Net", { L"Net" } },
    { L"Other", L"Name", { L"Other" } }, { L"Other", L"Url", { L"u" } }, { L"Other", L"File", { L"other.msi" } },
    { L"Other", L"Type", { L"msi" } }, { L"Other", L"Sha256", { ZEROS } },
    { L"Mono", L"Name", { L"Mono" } }, { L"Mono", L"Url", { L"u" } }, { L"Mono", L"File", { L"mono.msi" } },
    { L"Mono", L"Type", { L"msi" } }, { L"Mono", L"Sha256", { ZEROS } }, { L"Mono", L"ReplacedBy", { L"Net" } },
    { L"Mono", L"Detect", { MONO_FILE } },
    { L"Net", L"Name", { L"Net" } }, { L"Net", L"Url", { L"u" } }, { L"Net", L"File", { L"net.exe" } },
    { L"Net", L"Type", { L"msi" } }, { L"Net", L"Sha256", { ZEROS } }, { L"Net", L"Extract", { L"/x:" } },
    { L"Net", L"Package", { L"net.msi" } }, { L"Net", L"WindowsLicense", { L"eula.rtf" } },
    { L"Net", L"Preselected", { L"no" } }, { L"Net", L"Removes", { L"{support}", L"{runtime}" } },
    { L"Net", L"Detect", { NET_FILE } },
};
static const ULONG InfLines = ARRAYSIZE(Inf);

static unsigned Checks, Failures;
static BOOL Accept, Related, Checked[8];
static DWORD NetResult, RemoveResult;
static char Log[512];
static PCWSTR RenamedTo;
static PKGQ_CALLBACKS Queue;
static ULONG QueueCount;
static DWORD QueueResult;

static VOID Note(const char *Format, PCWSTR Text)
{
    char Narrow[64];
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

    if (Window == PAGE)
    {
        CHECK(Message == PM_COMPONENT_LICENSE);
        Note("ask ", NULL);
        ((POOBE_LICENSE)lParam)->Accepted = Accept;
        return 0;
    }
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
BOOL WINAPI PostMessageW(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam)
{
    CHECK(Window == PAGE && wParam == 0);
    if (Message == PM_COMPONENT_RENAMED)
        RenamedTo = (PCWSTR)lParam;
    return TRUE;
}

BOOL WINAPI CreateProcessW(LPCWSTR Name, LPWSTR Line, LPSECURITY_ATTRIBUTES Pa, LPSECURITY_ATTRIBUTES Ta, BOOL Inherit,
                           DWORD Flags, LPVOID Environment, LPCWSTR Directory, LPSTARTUPINFOW Startup,
                           LPPROCESS_INFORMATION Process)
{
    Process->hProcess = Process->hThread = (HANDLE)1;
    return TRUE;
}
DWORD WINAPI WaitForSingleObject(HANDLE Handle, DWORD Timeout) { return WAIT_OBJECT_0; }
BOOL WINAPI GetExitCodeProcess(HANDLE Process, LPDWORD Code) { *Code = 0; return TRUE; }
BOOL WINAPI CloseHandle(HANDLE Handle) { return TRUE; }
HANDLE WINAPI CreateFileW(LPCWSTR Name, DWORD Access, DWORD Share, LPSECURITY_ATTRIBUTES Security, DWORD Disposition,
                          DWORD Attributes, HANDLE Template) { return (HANDLE)1; }
BOOL WINAPI ReadFile(HANDLE File, LPVOID Buffer, DWORD Size, LPDWORD Read, LPOVERLAPPED Overlapped)
{
    *Read = 0;
    return TRUE;
}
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
    Note("install:%s ", wcsrchr(Path, L'\\') + 1);
    CHECK(!wcsstr(Line, L"REINSTALL"));
    return wcsstr(Path, L"net.msi") ? NetResult : ERROR_SUCCESS;
}
UINT WINAPI MsiEnumRelatedProductsW(LPCWSTR Upgrade, DWORD Reserved, DWORD Index, LPWSTR Product)
{
    wcscpy(Product, Upgrade);
    return Related ? ERROR_SUCCESS : ERROR_NO_MORE_ITEMS;
}
UINT WINAPI MsiConfigureProductExW(LPCWSTR Product, INT Level, INSTALLSTATE State, LPCWSTR Line)
{
    CHECK(State == INSTALLSTATE_ABSENT);
    Note("remove:%s ", Product);
    return RemoveResult;
}

VOID PkgqCacheCleanup(ULONG Days) { }
DWORD PkgqCachePath(PCWSTR Url, PCWSTR File, PWSTR Path, SIZE_T Count)
{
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
    Queue = *Callbacks;
    QueueCount = Count;
    return (PPKGQ_QUEUE)1;
}
DWORD PkgqRun(PPKGQ_QUEUE Package)
{
    CHECK(QueueCount == 1);
    QueueResult = Queue.Download(Queue.Context, Package, 0);
    if (QueueResult == ERROR_SUCCESS)
        QueueResult = Queue.Install(Queue.Context, Package, 0);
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

static VOID Load(PCWSTR First, PCWSTR Second, BOOL IncludePresent)
{
    free(OobeApps);
    Files[0] = First;
    Files[1] = Second;
    OobeAppCount = LoadOobeApps(&OobeApps, IncludePresent);
}

static VOID Tick(PCWSTR Section, BOOL State)
{
    ListView_SetCheckState(LIST, (INT)(Find(Section) - OobeApps), State);
}

static BOOL IsTicked(PCWSTR Section) { return Checked[Find(Section) - OobeApps]; }

static VOID InstallNet(BOOL Answer, DWORD Result, DWORD Removal)
{
    ULONG Index;

    Accept = Answer;
    NetResult = Result;
    RemoveResult = Removal;
    Log[0] = 0;
    RenamedTo = NULL;
    for (Index = 0; Index < OobeAppCount; Index++)
        OobeApps[Index].Selected = !wcscmp(OobeApps[Index].Section, L"Net");
    CHECK(InstallOobeApps(OobeApps, OobeAppCount, FALSE, PAGE) == ERROR_SUCCESS);
}

static VOID TestList(VOID)
{
    Load(NULL, NULL, FALSE);
    CHECK(OobeAppCount == 3);
    CHECK(Find(L"Mono")->Selected && !Find(L"Net")->Selected);
    CHECK(Find(L"Net")->RemoveCount == 2 && !wcscmp(Find(L"Net")->Removes[1], L"{runtime}"));

    Load(NET_FILE, NULL, TRUE);
    CHECK(!Find(L"Mono") && Find(L"Net") && Find(L"Net")->Present);
    Load(NET_FILE, NULL, FALSE);
    CHECK(!Find(L"Mono") && !Find(L"Net"));
    Load(MONO_FILE, NULL, TRUE);
    CHECK(Find(L"Mono")->Present && !Find(L"Mono")->Selected && !Find(L"Net")->Present);
}

static VOID TestTicks(VOID)
{
    Load(NULL, NULL, FALSE);
    memset(Checked, 0, sizeof(Checked));
    Tick(L"Other", TRUE);
    Tick(L"Mono", TRUE);
    Tick(L"Net", TRUE);
    CHECK(IsTicked(L"Net") && !IsTicked(L"Mono") && IsTicked(L"Other"));
    Tick(L"Mono", TRUE);
    CHECK(!IsTicked(L"Net") && IsTicked(L"Mono") && IsTicked(L"Other"));
    Tick(L"Mono", FALSE);
    CHECK(!IsTicked(L"Net") && !IsTicked(L"Mono") && IsTicked(L"Other"));
}

static VOID TestInstall(VOID)
{
    Load(NULL, NULL, TRUE);
    Related = FALSE;
    InstallNet(TRUE, ERROR_SUCCESS, 0);
    CHECK(!strcmp(Log, "ask install:net.msi ") && QueueResult == ERROR_SUCCESS && !RenamedTo);
    CHECK(Find(L"Net")->Result == ERROR_SUCCESS && !Find(L"Net")->Substitute);

    Load(NULL, NULL, TRUE);
    InstallNet(FALSE, ERROR_SUCCESS, 0);
    CHECK(!strcmp(Log, "ask install:mono.msi ") && QueueResult == ERROR_SUCCESS);
    CHECK(RenamedTo && !wcscmp(RenamedTo, L"Mono"));
    CHECK(Find(L"Net")->Result == ERROR_INSTALL_USEREXIT && Find(L"Net")->Substitute == Find(L"Mono"));
    CHECK(Find(L"Mono")->Result == ERROR_SUCCESS);

    /* Mono is installed: it goes only once the terms are accepted, and comes back if the other cannot be installed */
    Related = TRUE;
    Load(MONO_FILE, NULL, TRUE);
    InstallNet(TRUE, ERROR_SUCCESS, 0);
    CHECK(!strcmp(Log, "ask remove:{support} remove:{runtime} install:net.msi ") && QueueResult == ERROR_SUCCESS);

    Load(MONO_FILE, NULL, TRUE);
    InstallNet(FALSE, ERROR_SUCCESS, 0);
    CHECK(!strcmp(Log, "ask ") && QueueResult == ERROR_INSTALL_USEREXIT && !RenamedTo);
    CHECK(!Find(L"Net")->Substitute);

    Load(MONO_FILE, NULL, TRUE);
    InstallNet(TRUE, ERROR_INSTALL_FAILURE, 0);
    CHECK(!strcmp(Log, "ask remove:{support} remove:{runtime} install:net.msi install:mono.msi "));
    CHECK(QueueResult == ERROR_SUCCESS && Find(L"Net")->Substitute == Find(L"Mono"));

    Load(MONO_FILE, NULL, TRUE);
    InstallNet(TRUE, ERROR_SUCCESS, ERROR_INSTALL_FAILURE);
    CHECK(!strcmp(Log, "ask remove:{support} ") && QueueResult == ERROR_INSTALL_FAILURE);
}

int main(void)
{
    TestList();
    TestTicks();
    TestInstall();
    return (printf("%u checks, %u failures\n", Checks, Failures), Failures != 0);
}
