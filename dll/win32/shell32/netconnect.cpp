/*
 * PROJECT:     LiberNT shell
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Connections to the servers and shares that the shell opens
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "precomp.h"
#include "netconnect.h"
#define SECURITY_WIN32
#include <security.h>
#include <libernt/logonprompt.h>
#include <libernt/netfolder.h>

static BOOL
NetIsLogonError(DWORD Error)
{
    switch (Error)
    {
        case ERROR_ACCESS_DENIED:
        case ERROR_NETWORK_ACCESS_DENIED:
        case ERROR_INVALID_PASSWORD:
        case ERROR_LOGON_FAILURE:
        case ERROR_ACCOUNT_RESTRICTION:
        case ERROR_INVALID_LOGON_HOURS:
        case ERROR_INVALID_WORKSTATION:
        case ERROR_PASSWORD_EXPIRED:
        case ERROR_ACCOUNT_DISABLED:
        case ERROR_LOGON_TYPE_NOT_GRANTED:
        case ERROR_NO_SUCH_USER:
        case ERROR_ACCOUNT_EXPIRED:
        case ERROR_PASSWORD_MUST_CHANGE:
        case ERROR_ACCOUNT_LOCKED_OUT:
        case ERROR_BAD_USERNAME:
        case ERROR_SMB_GUEST_LOGON_BLOCKED:
            return TRUE;
        default:
            return FALSE;
    }
}

static HRESULT CALLBACK
NetErrorDialogProc(HWND Window, UINT Message, WPARAM, LPARAM, LONG_PTR)
{
    if (Message == TDN_CREATED)
        SetForegroundWindow(Window);
    return S_OK;
}

void
NetErrorText(DWORD Error, PWSTR Text, DWORD Chars)
{
    HMODULE CredUi = LoadLibraryW(L"credui.dll");
    PLNT_NETWORK_ERROR Explain = CredUi ? (PLNT_NETWORK_ERROR)GetProcAddress(CredUi, LNT_NETWORK_ERROR_ENTRY) : NULL;

    if (!Explain || !Explain(Error, Text, Chars))
        Text[0] = 0;
    if (CredUi)
        FreeLibrary(CredUi);
}

void
NetShowError(HWND Owner, PCWSTR Name, DWORD Error)
{
    typedef HRESULT (WINAPI *TASK_DIALOG)(const TASKDIALOGCONFIG *, int *, int *, BOOL *);
    WCHAR Title[128], Format[256], Instruction[MAX_PATH + 256], Reason[512], Hint[512], Content[1200];
    ACTCTXW Activation = { sizeof(Activation) };
    TASKDIALOGCONFIG Config = { sizeof(Config) };
    HRESULT hr = E_FAIL;

    LoadStringW(shell32_hInstance, IDS_NETWORK_ERROR, Title, _countof(Title));
    LoadStringW(shell32_hInstance, IDS_NETWORK_CANNOT_ACCESS, Format, _countof(Format));
    StringCchPrintfW(Instruction, _countof(Instruction), Format, Name);
    NetErrorText(Error, Reason, _countof(Reason));
    Hint[0] = 0;
    if (Error == ERROR_BAD_NET_NAME)
        LoadStringW(shell32_hInstance, IDS_NETWORK_CHECK_NAME, Hint, _countof(Hint));
    LoadStringW(shell32_hInstance, IDS_NETWORK_ERROR_CODE, Format, _countof(Format));
    StringCchPrintfW(Content, _countof(Content), L"%s%s%s\n\n", Reason, Hint[0] ? L"\n\n" : L"", Hint);
    StringCchPrintfW(Content + wcslen(Content), _countof(Content) - wcslen(Content), Format, HRESULT_FROM_WIN32(Error));

    Activation.dwFlags = ACTCTX_FLAG_RESOURCE_NAME_VALID | ACTCTX_FLAG_HMODULE_VALID;
    Activation.hModule = shell32_hInstance;
    Activation.lpResourceName = MAKEINTRESOURCEW(ISOLATIONAWARE_MANIFEST_RESOURCE_ID);
    HANDLE Context = CreateActCtxW(&Activation);
    ULONG_PTR Cookie = 0;
    BOOL Activated = Context != INVALID_HANDLE_VALUE && ActivateActCtx(Context, &Cookie);
    HMODULE Controls = LoadLibraryW(L"comctl32.dll");
    TASK_DIALOG TaskDialog = Controls ? (TASK_DIALOG)GetProcAddress(Controls, "TaskDialogIndirect") : NULL;
    if (TaskDialog)
    {
        Config.hwndParent = Owner;
        Config.dwFlags = TDF_ALLOW_DIALOG_CANCELLATION | TDF_POSITION_RELATIVE_TO_WINDOW;
        if (GetWindowLongPtrW(Owner, GWL_EXSTYLE) & WS_EX_LAYOUTRTL)
            Config.dwFlags |= TDF_RTL_LAYOUT;
        Config.dwCommonButtons = TDCBF_OK_BUTTON;
        Config.pszWindowTitle = Title;
        Config.pszMainIcon = TD_ERROR_ICON;
        Config.pszMainInstruction = Instruction;
        Config.pszContent = Content;
        Config.pfCallback = NetErrorDialogProc;
        hr = TaskDialog(&Config, NULL, NULL, NULL);
    }
    if (Controls)
        FreeLibrary(Controls);
    if (Activated)
        DeactivateActCtx(0, Cookie);
    if (Context != INVALID_HANDLE_VALUE)
        ReleaseActCtx(Context);
    if (FAILED(hr))
    {
        StringCchCatW(Instruction, _countof(Instruction), L"\n\n");
        CStringW Text(Instruction);
        Text += Content;
        MessageBoxW(Owner, Text, Title, MB_OK | MB_ICONERROR);
    }
}

BOOL
NetSplitName(PCWSTR Name, PWSTR Root, UINT RootChars, PCWSTR *Rest)
{
    PCWSTR Server, Share, End;

    if (Name[0] != L'\\' || Name[1] != L'\\' || Name[2] == 0 || Name[2] == L'\\' || Name[2] == L'?' || Name[2] == L'.')
        return FALSE;
    Server = Name + 2;
    End = Server + wcscspn(Server, L"\\");
    Share = End + wcsspn(End, L"\\");
    if (*Share)
    {
        End = Share + wcscspn(Share, L"\\");
        if (FAILED(StringCchCopyNW(Root, RootChars, Name, Server + wcscspn(Server, L"\\") - Name)) ||
            FAILED(StringCchCatW(Root, RootChars, L"\\")) ||
            FAILED(StringCchCatNW(Root, RootChars, Share, End - Share)))
        {
            return FALSE;
        }
    }
    else if (FAILED(StringCchCopyNW(Root, RootChars, Name, End - Name)))
    {
        return FALSE;
    }
    *Rest = End + wcsspn(End, L"\\");
    return TRUE;
}

BOOL
NetIsServerName(PCWSTR Root)
{
    return wcschr(Root + 2, L'\\') == NULL;
}

static DWORD
NetConnect(HWND Owner, PCWSTR Root, PCWSTR User, DWORD Type, DWORD Flags)
{
    WCHAR Remote[MAX_PATH];
    NETRESOURCEW Resource = { 0 };

    StringCchCopyW(Remote, _countof(Remote), Root);
    Resource.dwType = Type;
    Resource.lpRemoteName = Remote;
    return WNetAddConnection3W(Owner, &Resource, NULL, User, Flags);
}

DWORD
NetListShares(HWND Owner, PCWSTR Server, PSHARE_INFO_1 *Shares, PDWORD Count)
{
    WCHAR Remote[MAX_PATH];
    DWORD Error, Total, Resume = 0;

    *Shares = NULL;
    *Count = 0;
    Error = NetShareEnum((LMSTR)Server, 1, (LPBYTE *)Shares, MAX_PREFERRED_LENGTH, Count, &Total, &Resume);
    if (Owner && Error != NO_ERROR && Error != ERROR_MORE_DATA)
    {
        /* the reason that the list keeps to itself, or the account it wants */
        StringCchPrintfW(Remote, _countof(Remote), L"%s\\IPC$", Server);
        Error = NetConnect(Owner, Remote, NULL, RESOURCETYPE_ANY, CONNECT_INTERACTIVE | CONNECT_TEMPORARY);
        if (Error == NO_ERROR)
            Error = NetShareEnum((LMSTR)Server, 1, (LPBYTE *)Shares, MAX_PREFERRED_LENGTH, Count, &Total, &Resume);
    }
    return Error;
}

/* a server that wants another account is there */
DWORD
NetFindServer(PCWSTR Server)
{
    WCHAR Remote[MAX_PATH];
    DWORD Error;

    if (FAILED(StringCchPrintfW(Remote, _countof(Remote), L"%s\\IPC$", Server)))
        return ERROR_BAD_NET_NAME;
    Error = NetConnect(NULL, Remote, NULL, RESOURCETYPE_ANY, CONNECT_TEMPORARY);
    return NetIsLogonError(Error) || Error == ERROR_SESSION_CREDENTIAL_CONFLICT ? NO_ERROR : Error;
}

/* the account that a drive was connected with, unless it is the user's own */
static BOOL
NetDriveUser(PCWSTR Local, PWSTR User, DWORD Chars)
{
    WCHAR Own[UNLEN + DNLEN + 2];
    ULONG OwnChars = _countof(Own);

    return WNetGetUserW(Local, User, &Chars) == NO_ERROR && User[0] &&
           !(GetUserNameExW(NameSamCompatible, Own, &OwnChars) && !lstrcmpiW(Own, User));
}

static HWND WINAPI
NetGivenOwner(PVOID Context)
{
    return (HWND)Context;
}

static DWORD
NetReachServer(PCWSTR Server, PLNT_NETWORK_OWNER GetOwner, PVOID Context)
{
    PSHARE_INFO_1 Shares;
    DWORD Count, Error = NetListShares(NULL, Server, &Shares, &Count);
    HWND Owner;

    if (Error != NO_ERROR && Error != ERROR_MORE_DATA)
    {
        /* the reason that the list keeps to itself */
        Error = NetFindServer(Server);
        if (Error == NO_ERROR)
        {
            Owner = GetOwner(Context);
            Error = Owner ? NetListShares(Owner, Server, &Shares, &Count) : ERROR_CANCELLED;
        }
    }
    if (Shares)
        NetApiBufferFree(Shares);
    return Error == ERROR_MORE_DATA ? NO_ERROR : Error;
}

EXTERN_C DWORD WINAPI
LntReachNetworkFolder(PCWSTR Path, PLNT_NETWORK_OWNER GetOwner, PVOID Context)
{
    WCHAR Remote[MAX_PATH], Root[MAX_PATH], User[UNLEN + DNLEN + 2];
    BOOL HaveUser = FALSE, HaveRoot;
    PCWSTR Rest;
    DWORD Error, Chars = _countof(Remote);
    HWND Owner;

    if (PathIsUNCW(Path))
    {
        if (FAILED(StringCchCopyW(Remote, _countof(Remote), Path)))
            return NO_ERROR;
    }
    else
    {
        WCHAR Local[] = { Path[0], L':', 0 }, Drive[] = { Path[0], L':', L'\\', 0 };

        /* the type of a drive whose server is gone is not DRIVE_REMOTE */
        if (!Path[0] || Path[1] != L':' || (!LntIsSlowPath(Path) && GetDriveTypeW(Drive) != DRIVE_REMOTE))
            return NO_ERROR;
        if (WNetGetConnectionW(Local, Remote, &Chars) == NO_ERROR)
            HaveUser = NetDriveUser(Local, User, _countof(User));
        else
            Remote[0] = UNICODE_NULL;
    }
    HaveRoot = NetSplitName(Remote, Root, _countof(Root), &Rest);
    if (HaveRoot && NetIsServerName(Root))
        return NetReachServer(Root, GetOwner, Context);
    if (GetFileAttributesW(Path) != INVALID_FILE_ATTRIBUTES)
        return NO_ERROR;
    Error = GetLastError();
    if (!NetIsLogonError(Error) || !HaveRoot)
        return Error;
    Owner = GetOwner(Context);
    if (!Owner)
        return ERROR_CANCELLED;
    Error = NetConnect(Owner, Root, HaveUser ? User : NULL, RESOURCETYPE_DISK, CONNECT_INTERACTIVE | CONNECT_TEMPORARY);
    /* the share can be open to an account that the folder is not */
    if (Error == NO_ERROR && GetFileAttributesW(Path) == INVALID_FILE_ATTRIBUTES)
        Error = GetLastError();
    return Error;
}

EXTERN_C DWORD WINAPI
LntConnectNetworkFolder(HWND Owner, PCWSTR Path)
{
    DWORD Error = LntReachNetworkFolder(Path, NetGivenOwner, Owner);

    if (Error != NO_ERROR && Error != ERROR_CANCELLED)
        NetShowError(Owner, Path, Error);
    return Error;
}

struct NET_CONNECTION_DIALOG
{
    HWND Owner;
    PWSTR Remote;
};

static DWORD CALLBACK
NetConnectionDialogThread(PVOID Parameter)
{
    NET_CONNECTION_DIALOG *Dialog = (NET_CONNECTION_DIALOG *)Parameter;
    CONNECTDLGSTRUCTW Connect = { sizeof(Connect) };
    NETRESOURCEW Resource = { };

    Resource.dwType = RESOURCETYPE_DISK;
    Resource.lpRemoteName = Dialog->Remote;
    Connect.hwndOwner = Dialog->Owner;
    Connect.lpConnRes = &Resource;
    WNetConnectionDialog1W(&Connect);
    LocalFree(Dialog->Remote);
    delete Dialog;
    return 0;
}

/************************************************************************
 *	SHStartNetConnectionDialogW		[SHELL32.14]
 *
 * Returns before the window is there, and has a window for drives only, as in Windows 11.
 */
EXTERN_C HRESULT WINAPI
SHStartNetConnectionDialogW(_In_ HWND hwnd, _In_ LPCWSTR pszRemoteName, _In_ DWORD dwType)
{
    NET_CONNECTION_DIALOG *Dialog;

    if (dwType != RESOURCETYPE_DISK)
        return S_OK;
    Dialog = new NET_CONNECTION_DIALOG;
    if (!Dialog)
        return E_OUTOFMEMORY;
    Dialog->Owner = hwnd;
    Dialog->Remote = pszRemoteName ? StrDupW(pszRemoteName) : NULL;
    if ((pszRemoteName && !Dialog->Remote) ||
        !SHCreateThread(NetConnectionDialogThread, Dialog, CTF_COINIT | CTF_PROCESS_REF | CTF_FREELIBANDEXIT, NULL))
    {
        LocalFree(Dialog->Remote);
        delete Dialog;
        return E_OUTOFMEMORY;
    }
    return S_OK;
}

/************************************************************************
 *	SHValidateUNC				[SHELL32.173]
 */
EXTERN_C BOOL WINAPI
SHValidateUNC(HWND hwndOwner, PWSTR pszFile, UINT fConnect)
{
    WCHAR Root[MAX_PATH], Access[MAX_PATH], Name[MAX_PATH];
    PCWSTR Rest;
    DWORD Error, Chars = _countof(Access), Result, Flags = 0;
    NETRESOURCEW Resource = { 0 };

    if (!pszFile || (fConnect & ~VALIDATEUNC_VALID))
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    if (!NetSplitName(pszFile, Root, _countof(Root), &Rest))
        return PathFileExistsW(pszFile);
    if (!(fConnect & VALIDATEUNC_NOUI))
        Flags |= CONNECT_INTERACTIVE;
    if (NetIsServerName(Root))
    {
        Error = NetFindServer(Root);
    }
    else if (fConnect & VALIDATEUNC_CONNECT)
    {
        if (fConnect & VALIDATEUNC_PERSIST)
            Flags |= CONNECT_UPDATE_PROFILE;
        StringCchCopyW(Name, _countof(Name), Rest);
        Resource.dwType = (fConnect & VALIDATEUNC_PRINT) ? RESOURCETYPE_PRINT : RESOURCETYPE_DISK;
        Resource.lpRemoteName = Root;
        Error = WNetUseConnectionW(hwndOwner, &Resource, NULL, NULL, Flags | CONNECT_REDIRECT, Access, &Chars, &Result);
        if (Error == NO_ERROR)
            StringCchPrintfW(pszFile, wcslen(pszFile) + 1, L"%s\\%s", Access, Name);
    }
    else
    {
        Error = NetConnect(hwndOwner, Root, NULL, (fConnect & VALIDATEUNC_PRINT) ? RESOURCETYPE_PRINT : RESOURCETYPE_ANY, Flags);
    }
    if (Error == NO_ERROR)
        return TRUE;
    if (!(fConnect & VALIDATEUNC_NOUI) && Error != ERROR_CANCELLED)
        NetShowError(hwndOwner, Root, Error);
    SetLastError(Error);
    return FALSE;
}
