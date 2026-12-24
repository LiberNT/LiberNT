/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The components page asks for the publisher's terms before it downloads and installs a component
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "setuphost.h"
#include "base/setup/libernt/apps.c"
#include "base/setup/libernt/applang.c"
#include "base/setup/libernt/license.c"
#define GetFileAttributesW ListGetFileAttributesW
#include "componentlist.h"
#undef GetFileAttributesW

#define CHECK(e) do { Checks++; if (!(e)) { Failures++; printf("line %d: check failed: %s\n", __LINE__, #e); } } while (0)
#define PAGE ((HWND)0x1234)
#define LIST ((HWND)0x5678)
#define DIALOG ((HWND)0x4321)
#define TERMS_FILE L"C:\\oobe\\terms\\1033\\runtime.rtf"

static const COMPONENT_LINE Inf[] =
{
    { L"Apps.amd64", L"First", { L"First" } },
    { L"Apps.amd64", L"Plain", { L"Plain" } },
    { L"Apps.amd64", L"Second", { L"Second" } },
    { L"Apps.amd64", L"Silent", { L"Silent" } },
    { L"First", L"Name", { L"Runtime (x64)" } }, { L"First", L"Url", { L"u" } }, { L"First", L"File", { L"first.exe" } },
    { L"First", L"Type", { L"exe" } }, { L"First", L"Sha256", { ZEROS } }, { L"First", L"Terms", { L"runtime.rtf" } },
    { L"Plain", L"Name", { L"Plain" } }, { L"Plain", L"Url", { L"u" } }, { L"Plain", L"File", { L"plain.exe" } },
    { L"Plain", L"Type", { L"exe" } }, { L"Plain", L"Sha256", { ZEROS } },
    { L"Second", L"Name", { L"Runtime (x86)" } }, { L"Second", L"Url", { L"u" } }, { L"Second", L"File", { L"second.exe" } },
    { L"Second", L"Type", { L"exe" } }, { L"Second", L"Sha256", { ZEROS } }, { L"Second", L"Terms", { L"runtime.rtf" } },
    { L"Silent", L"Name", { L"Silent" } }, { L"Silent", L"Url", { L"u" } }, { L"Silent", L"File", { L"silent.exe" } },
    { L"Silent", L"Type", { L"exe" } }, { L"Silent", L"Sha256", { ZEROS } }, { L"Silent", L"Terms", { L"silent.rtf" } },
    { L"Silent", L"Unattended", { L"yes" } }, { L"Silent", L"Preselected", { L"no" } },
};
static const ULONG InfLines = ARRAYSIZE(Inf);

static unsigned Checks, Failures;
static BOOL Accept, TermsShipped = TRUE, Confirmed, AcceptEnabled, Checked[8];
static ULONG Asked, Downloads;
static LONG_PTR PageResult;
static INT_PTR DialogEnd;
static HWND Focus;
static WCHAR AskedNames[256];
static UINT IntroText, ConfirmText;
static char Log[256];
static PKGQ_CALLBACKS Queue;
static ULONG QueueCount;

DWORD WINAPI GetFileAttributesW(LPCWSTR Path)
{
    return TermsShipped && !wcscmp(Path, TERMS_FILE) ? FILE_ATTRIBUTE_NORMAL : INVALID_FILE_ATTRIBUTES;
}
LANGID WINAPI GetThreadUILanguage(VOID) { return 0x0421; }
HWND WINAPI GetDlgItem(HWND Dialog, INT Id) { return Dialog == DIALOG ? (HWND)(ULONG_PTR)Id : LIST; }
HWND WINAPI GetParent(HWND Window) { return PAGE; }
BOOL WINAPI SetDlgItemTextW(HWND Dialog, INT Id, LPCWSTR Text) { return TRUE; }
UINT WINAPI GetWindowsDirectoryW(LPWSTR Path, UINT Count) { return 0; }
LONG_PTR WINAPI SetWindowLongPtrW(HWND Window, INT Index, LONG_PTR Value)
{
    CHECK(Window == PAGE && Index == DWLP_MSGRESULT);
    return PageResult = Value;
}
VOID SetResText(HWND Window, UINT Id)
{
    if (Window == (HWND)IDC_LICENSE_CONFIRM)
        ConfirmText = Id;
}
VOID LoadPrintfW(PWSTR Buffer, SIZE_T Count, UINT Id, ...)
{
    va_list Arguments;

    va_start(Arguments, Id);
    wcscpy(AskedNames, va_arg(Arguments, PCWSTR));
    va_end(Arguments);
    IntroText = Id;
    Buffer[0] = 0;
}
VOID SetupApplyDialogFont(HWND Dialog) { }
HWND WINAPI SetFocus(HWND Window) { Focus = Window; return NULL; }
INT WINAPI GetWindowTextLengthW(HWND Window) { return 1; }
BOOL WINAPI EnableWindow(HWND Window, BOOL Enable)
{
    if (Window == (HWND)IDOK)
        AcceptEnabled = Enable;
    return TRUE;
}
UINT WINAPI IsDlgButtonChecked(HWND Dialog, INT Id) { return Confirmed ? BST_CHECKED : BST_UNCHECKED; }
BOOL WINAPI EndDialog(HWND Dialog, INT_PTR Result) { DialogEnd = Result; return TRUE; }
HMODULE WINAPI LoadLibraryExW(LPCWSTR Name, HANDLE File, DWORD Flags) { return (HMODULE)1; }
BOOL WINAPI FreeLibrary(HMODULE Module) { return TRUE; }
HMODULE WINAPI GetModuleHandleW(LPCWSTR Name) { return (HMODULE)1; }

/* The user presses Accept at once, then again after ticking the box, or declines */
INT_PTR WINAPI DialogBoxParamW(HINSTANCE Instance, LPCWSTR Template, HWND Owner, DLGPROC Proc, LPARAM Param)
{
    BOOL DefaultFocus;

    CHECK(Template == MAKEINTRESOURCEW(IDD_LICENSE) && Owner == PAGE);
    Asked++;
    DialogEnd = -1;
    Confirmed = FALSE;
    AcceptEnabled = TRUE;
    Focus = NULL;
    DefaultFocus = Proc(DIALOG, WM_INITDIALOG, 0, Param) != FALSE;
    if (DialogEnd != -1)
        return DialogEnd;
    /* The default focus would select the whole text */
    CHECK(!DefaultFocus && Focus == (HWND)IDC_LICENSE_TERMS);
    CHECK(!AcceptEnabled);
    Proc(DIALOG, WM_COMMAND, IDOK, 0);
    CHECK(DialogEnd == -1);
    if (Accept)
    {
        Confirmed = TRUE;
        Proc(DIALOG, WM_COMMAND, IDC_LICENSE_CONFIRM, 0);
        CHECK(AcceptEnabled);
    }
    Proc(DIALOG, WM_COMMAND, Accept ? IDOK : IDCANCEL, 0);
    return DialogEnd;
}

LRESULT WINAPI SendMessageW(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam)
{
    LPLVITEMW Item = (LPLVITEMW)lParam;

    if (Window == (HWND)IDC_LICENSE_TERMS)
    {
        CHECK(Message == EM_STREAMIN && wParam == SF_RTF);
        return 1;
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
            Checked[wParam] = Item->state == INDEXTOSTATEIMAGEMASK(2);
            return TRUE;
    }
    CHECK(!"unexpected message");
    return 0;
}
BOOL WINAPI PostMessageW(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam) { return TRUE; }

BOOL WINAPI CreateProcessW(LPCWSTR Name, LPWSTR Line, LPSECURITY_ATTRIBUTES Pa, LPSECURITY_ATTRIBUTES Ta, BOOL Inherit,
                           DWORD Flags, LPVOID Environment, LPCWSTR Directory, LPSTARTUPINFOW Startup,
                           LPPROCESS_INFORMATION Process)
{
    strcat(Log, wcsstr(Line, L"first.exe") ? "first " : wcsstr(Line, L"second.exe") ? "second " :
                wcsstr(Line, L"plain.exe") ? "plain " : "silent ");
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

VOID PkgqCacheCleanup(ULONG Days) { }
DWORD PkgqCachePath(PCWSTR Url, PCWSTR File, PWSTR Path, SIZE_T Count)
{
    wcscpy(Path, L"C:\\cache\\");
    wcscat(Path, File);
    return ERROR_SUCCESS;
}
BOOLEAN PkgqCacheReady(PCWSTR Path) { Downloads++; return TRUE; }
VOID PkgqCacheDiscard(PCWSTR Path) { }
VOID PkgqReportProgress(PPKGQ_QUEUE Package, ULONG Index, ULONG Percent) { }
PPKGQ_QUEUE PkgqCreate(ULONG Count, const ULONG *Flags, const PKGQ_CALLBACKS *Callbacks)
{
    Queue = *Callbacks;
    QueueCount = Count;
    return (PPKGQ_QUEUE)1;
}
DWORD PkgqRun(PPKGQ_QUEUE Package)
{
    ULONG Index;

    for (Index = 0; Index < QueueCount; Index++)
        if (Queue.Download(Queue.Context, Package, Index) == ERROR_SUCCESS)
            Queue.Install(Queue.Context, Package, Index);
    return ERROR_SUCCESS;
}
PKGQ_STATE PkgqGetState(PPKGQ_QUEUE Package, ULONG Index) { return PkgqInstalled; }
VOID PkgqDestroy(PPKGQ_QUEUE Package) { }

static VOID Load(BOOL First, BOOL Plain, BOOL Second)
{
    free(OobeApps);
    OobeAppCount = LoadOobeApps(&OobeApps, FALSE);
    CHECK(OobeAppCount == 4);
    CHECK(OobeApps[0].Selected && OobeApps[1].Selected && OobeApps[2].Selected && !OobeApps[3].Selected);
    Checked[0] = First;
    Checked[1] = Plain;
    Checked[2] = Second;
    Checked[3] = FALSE;
}

static BOOL Press(BOOL Answer)
{
    Accept = Answer;
    Asked = 0;
    AskedNames[0] = 0;
    PageResult = 1;
    CHECK(AppsPageProc(PAGE, SPN_WIZNEXT, 0, 0) == TRUE);
    CHECK(PageResult == 0 || PageResult == -1);
    return PageResult == 0;
}

static VOID Install(BOOL Unattended, const char *Expected, ULONG Packages)
{
    Log[0] = 0;
    Downloads = 0;
    CHECK(InstallOobeApps(OobeApps, OobeAppCount, Unattended, Unattended ? NULL : PAGE) == ERROR_SUCCESS);
    CHECK(!strcmp(Log, Expected));
    CHECK(Downloads == Packages);
}

int main(void)
{
    /* Two packages under the same terms ask once, and going back does not ask again */
    Load(TRUE, TRUE, TRUE);
    CHECK(Press(TRUE) && Asked == 1);
    CHECK(!wcscmp(AskedNames, L"Runtime (x64), Runtime (x86)"));
    CHECK(IntroText == 5647 && ConfirmText == 5648);
    CHECK(Press(TRUE) && Asked == 0);
    Install(FALSE, "first plain second ", 3);

    /* Declining keeps the page open with the two packages cleared; the next press goes on without them */
    Load(TRUE, TRUE, TRUE);
    CHECK(!Press(FALSE) && Asked == 1);
    CHECK(!Checked[0] && Checked[1] && !Checked[2]);
    CHECK(Press(FALSE) && Asked == 0);
    Install(FALSE, "plain ", 1);

    /* Declined terms are asked for again once the package is ticked again */
    Checked[2] = TRUE;
    CHECK(Press(TRUE) && Asked == 1 && !wcscmp(AskedNames, L"Runtime (x86)"));
    Install(FALSE, "plain second ", 2);

    Load(FALSE, TRUE, FALSE);
    CHECK(Press(FALSE) && Asked == 0);
    Install(FALSE, "plain ", 1);

    /* Terms that cannot be shown are not accepted */
    TermsShipped = FALSE;
    Load(TRUE, TRUE, FALSE);
    CHECK(!Press(TRUE) && Asked == 1 && !Checked[0] && Checked[1]);
    TermsShipped = TRUE;

    /* Nobody can accept terms in an unattended install */
    Load(FALSE, FALSE, FALSE);
    Install(TRUE, "", 0);
    CHECK(OobeApps[3].Result == ERROR_INSTALL_USEREXIT);

    free(OobeApps);
    return (printf("%u checks, %u failures\n", Checks, Failures), Failures != 0);
}
