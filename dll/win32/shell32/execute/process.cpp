/*
 * PROJECT:     LiberNT shell
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The new process of a request, and the account that it runs in
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "execute.h"
#include <winbase_undoc.h>

/* The longest command line of a process, with its end */
#define COMMAND_LINE_LIMIT 32767

/* How long a program has to take its first input before it gets a message */
#define MESSAGE_WAIT 30000
#define INPUT_WAIT 60000

/* What the user typed about the other account */
struct LOGON_REQUEST
{
    BOOL OtherUser;
    BOOL NetworkOnly;
    WCHAR Name[MAX_PATH];
    WCHAR Password[MAX_PATH];
};

/* The program of a process, its command line, and what CreateProcess wants besides */
struct PROCESS_REQUEST
{
    PCWSTR Program;
    PWSTR CommandLine;
    DWORD Flags;
    PWSTR Environment;
    PCWSTR Directory;
    STARTUPINFOW Startup;
    PROCESS_INFORMATION Process;
};

static class CReceiverSlot
{
public:
    const DWORD Index;

    CReceiverSlot() : Index(TlsAlloc()) {}
    ~CReceiverSlot() { TlsFree(Index); }
} ReceiverSlot;

CProcessReceiver::CProcessReceiver(HANDLE *Process) : m_Previous((HANDLE *)TlsGetValue(ReceiverSlot.Index))
{
    if (Process)
        TlsSetValue(ReceiverSlot.Index, Process);
}

CProcessReceiver::~CProcessReceiver()
{
    TlsSetValue(ReceiverSlot.Index, m_Previous);
}

/* The first process counts. TRUE means that the handle has a new owner */
BOOL CProcessReceiver::Accept(HANDLE Process)
{
    HANDLE *Receiver = (HANDLE *)TlsGetValue(ReceiverSlot.Index);

    if (!Receiver || *Receiver)
        return FALSE;
    *Receiver = Process;
    return TRUE;
}

BOOL IsElevated(void)
{
    TOKEN_ELEVATION Elevation = {};
    HANDLE Token;
    DWORD Size;
    BOOL Known;

    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &Token))
        return FALSE;
    Known = GetTokenInformation(Token, TokenElevation, &Elevation, sizeof(Elevation), &Size);
    CloseHandle(Token);
    return Known && Elevation.TokenIsElevated;
}

/* The desktop with its icons is no owner for a dialog */
static HWND GetDialogOwner(HWND Window)
{
    const HWND Shell = GetShellWindow();

    if (!Window || !IsWindowVisible(Window) || Window == GetDesktopWindow() || Window == Shell || IsChild(Shell, Window))
        return NULL;
    return Window;
}

static void InitializeLogon(HWND Dialog)
{
    const HWND Current = GetDlgItem(Dialog, IDC_RUNAS_CURRENT);
    WCHAR Name[MAX_PATH], Format[200];
    DWORD Size = _countof(Name);
    CStringW Text;

    SendDlgItemMessageW(Dialog, IDC_RUNAS_NAME, CB_LIMITTEXT, _countof(LOGON_REQUEST::Name) - 1, 0);
    SendDlgItemMessageW(Dialog, IDC_RUNAS_PWD, EM_LIMITTEXT, _countof(LOGON_REQUEST::Password) - 1, 0);
    SendDlgItemMessageW(Dialog, IDC_RUNAS_OTHER, BM_CLICK, 0, 0);
    if (GetUserNameW(Name, &Size) && GetWindowTextW(Current, Format, _countof(Format)))
    {
        Text = Format;
        Text.Replace(L"%s", L"(" + CStringW(Name) + L")");
        SetWindowTextW(Current, Text);
        SendDlgItemMessageW(Dialog, IDC_RUNAS_NAME, CB_ADDSTRING, 0, (LPARAM)Name);
    }
    SendDlgItemMessageW(Dialog, IDC_RUNAS_NAME, CB_SETCURSEL, 0, 0);
}

static INT_PTR CALLBACK LogonProc(HWND Dialog, UINT Message, WPARAM wParam, LPARAM lParam)
{
    LOGON_REQUEST *Request = (LOGON_REQUEST *)GetWindowLongPtrW(Dialog, DWLP_USER);

    if (Message == WM_INITDIALOG)
    {
        SetWindowLongPtrW(Dialog, DWLP_USER, lParam);
        InitializeLogon(Dialog);
        return TRUE;
    }
    if (Message != WM_COMMAND)
        return FALSE;
    switch (LOWORD(wParam))
    {
        case IDOK:
            GetDlgItemTextW(Dialog, IDC_RUNAS_NAME, Request->Name, _countof(Request->Name));
            GetDlgItemTextW(Dialog, IDC_RUNAS_PWD, Request->Password, _countof(Request->Password));
            Request->OtherUser = IsDlgButtonChecked(Dialog, IDC_RUNAS_OTHER) == BST_CHECKED;
            Request->NetworkOnly = GetKeyState(VK_SHIFT) < 0;
            /* TODO: a program is not kept from damage when IDC_RUNAS_SAFER asks for it */
            EndDialog(Dialog, IDOK);
            return TRUE;
        case IDCANCEL:
            EndDialog(Dialog, IDCANCEL);
            return TRUE;
        case IDC_RUNAS_BROWSE:
            /* TODO: users cannot be browsed */
            SHELL_ErrorBox(Dialog, ERROR_NOT_SUPPORTED);
            return TRUE;
    }
    return FALSE;
}

static DWORD CreateOwnProcess(PROCESS_REQUEST &Request)
{
    if (CreateProcessW(Request.Program, Request.CommandLine, NULL, NULL, FALSE, Request.Flags, Request.Environment, Request.Directory,
                       &Request.Startup, &Request.Process))
    {
        return ERROR_SUCCESS;
    }
    return GetLastError();
}

static DWORD CreateProcessOf(LOGON_REQUEST &Logon, PROCESS_REQUEST &Request)
{
    PWSTR Name = wcschr(Logon.Name, L'\\');
    PCWSTR Domain = NULL;

    if (Name)
    {
        *Name++ = UNICODE_NULL;
        Domain = Logon.Name;
    }
    if (CreateProcessWithLogonW(Name ? Name : Logon.Name, Domain, Logon.Password,
                                Logon.NetworkOnly ? LOGON_NETCREDENTIALS_ONLY : LOGON_WITH_PROFILE, Request.Program,
                                Request.CommandLine, Request.Flags, Request.Environment, Request.Directory, &Request.Startup,
                                &Request.Process))
    {
        return ERROR_SUCCESS;
    }
    return GetLastError();
}

static BOOL IsLogonError(DWORD Error)
{
    switch (Error)
    {
        case ERROR_LOGON_FAILURE:
        case ERROR_NO_SUCH_USER:
        case ERROR_INVALID_ACCOUNT_NAME:
        case ERROR_ACCOUNT_DISABLED:
        case ERROR_ACCOUNT_RESTRICTION:
        case ERROR_INVALID_LOGON_HOURS:
        case ERROR_PASSWORD_EXPIRED:
            return TRUE;
    }
    return FALSE;
}

/* Asks for an account until the user names one that can log on, or gives up */
static DWORD CreateElevatedProcess(HWND Window, PROCESS_REQUEST &Request)
{
    const HWND Owner = GetDialogOwner(Window);
    LOGON_REQUEST Logon;
    INT_PTR Answer;
    DWORD Error;

    do
    {
        ZeroMemory(&Logon, sizeof(Logon));
        Answer = DialogBoxParamW(shell32_hInstance, MAKEINTRESOURCEW(IDD_RUN_AS), Owner, LogonProc, (LPARAM)&Logon);
        if (Answer == IDCANCEL)
            Error = ERROR_CANCELLED;
        else if (Answer != IDOK)
            Error = ERROR_ACCESS_DENIED;
        else if (Logon.OtherUser)
            Error = CreateProcessOf(Logon, Request);
        else
            Error = CreateOwnProcess(Request);
        SecureZeroMemory(&Logon, sizeof(Logon));
        if (IsLogonError(Error))
            SHELL_ErrorBox(Owner, Error);
    } while (IsLogonError(Error));
    return Error;
}

static PWSTR Append(PWSTR Target, PCWSTR Text, SIZE_T Length)
{
    CopyMemory(Target, Text, Length * sizeof(WCHAR));
    return Target + Length;
}

/* The environment of this process with more folders at the start of the search path */
static BOOL AddFolders(const CStringW &Folders, CHeapPtr<WCHAR> &Environment)
{
    static const WCHAR Name[] = L"PATH=";
    const SIZE_T NameLength = _countof(Name) - 1;
    PWSTR Own = GetEnvironmentStringsW(), Target;
    PCWSTR Entry;
    SIZE_T Length;
    BOOL Found = FALSE;

    if (!Own)
        return FALSE;
    for (Entry = Own; *Entry; Entry += wcslen(Entry) + 1)
        ;
    /* The ends of the folders and of the block, and the name if there was none */
    if (!Environment.Allocate(Entry - Own + NameLength + Folders.GetLength() + 2))
    {
        FreeEnvironmentStringsW(Own);
        return FALSE;
    }

    Target = Environment;
    for (Entry = Own; *Entry; Entry += Length + 1)
    {
        Length = wcslen(Entry);
        if (Found || _wcsnicmp(Entry, Name, NameLength))
        {
            Target = Append(Target, Entry, Length + 1);
            continue;
        }
        Found = TRUE;
        Target = Append(Target, Entry, NameLength);
        Target = Append(Target, Folders, Folders.GetLength());
        *Target++ = L';';
        Target = Append(Target, Entry + NameLength, Length + 1 - NameLength);
    }
    if (!Found)
    {
        Target = Append(Target, Name, NameLength);
        Target = Append(Target, Folders, Folders.GetLength() + 1);
    }
    *Target = UNICODE_NULL;
    FreeEnvironmentStringsW(Own);
    return TRUE;
}

/* What the new process is told about its window */
static void FillStartup(const SHELLEXECUTEINFOW &Info, STARTUPINFOW &Startup)
{
    Startup.cb = sizeof(Startup);
    Startup.dwFlags = STARTF_USESHOWWINDOW;
    Startup.wShowWindow = (WORD)Info.nShow;
    if (Info.fMask & (SEE_MASK_HASLINKNAME | SEE_MASK_HASTITLE))
        Startup.lpTitle = const_cast<PWSTR>(Info.lpClass);
    if (Info.fMask & SEE_MASK_HASLINKNAME)
        Startup.dwFlags |= STARTF_TITLEISLINKNAME;
    if (Info.fMask & SEE_MASK_HOTKEY)
    {
        Startup.dwFlags |= STARTF_USEHOTKEY;
        Startup.hStdInput = UlongToHandle(Info.dwHotKey);
    }

    /* There is one place for an icon and a monitor, and the icon comes first */
    if (Info.fMask & SEE_MASK_ICON)
        Startup.hStdOutput = Info.hIcon;
    else if (Info.fMask & SEE_MASK_HMONITOR)
        Startup.hStdOutput = Info.hMonitor;
    else if (Info.hwnd)
        Startup.hStdOutput = MonitorFromWindow(Info.hwnd, MONITOR_DEFAULTTONEAREST);
    if (Startup.hStdOutput || (Info.fMask & SEE_MASK_ICON))
        Startup.dwFlags |= STARTF_SHELLPRIVATE;
}

/* The system finds the interpreter of a batch file only through the command line */
static BOOL IsBatchFile(PCWSTR Program)
{
    PCWSTR Extension = PathFindExtensionW(Program);

    return !lstrcmpiW(Extension, L".bat") || !lstrcmpiW(Extension, L".cmd");
}

DWORD CExecution::StartProcess(PCWSTR Program, CStringW &CommandLine, DWORD InputWait)
{
    CHeapPtr<WCHAR> Environment;
    PROCESS_REQUEST Request = {};
    CStringW Folders;
    DWORD Error;

    if (CommandLine.GetLength() >= COMMAND_LINE_LIMIT)
        return ERROR_FILENAME_EXCED_RANGE;
    if (m_Starter)
    {
        const DWORD Result = m_Starter(CStringA(CommandLine), (WORD)m_Info->nShow, CStringA(m_Directory));

        if (Result > 32)
            return ERROR_SUCCESS;
        Error = ErrorOfInstance((HINSTANCE)(UINT_PTR)Result);
        /* The others are errors themselves, and nothing at all means that memory was short */
        return Error ? Error : Result ? Result : ERROR_NOT_ENOUGH_MEMORY;
    }

    Folders = GetAppFolders(Program);
    if (!Folders.IsEmpty() && !AddFolders(Folders, Environment))
        return ERROR_OUTOFMEMORY;
    Request.Program = IsBatchFile(Program) ? NULL : Program;
    Request.CommandLine = CommandLine.GetBuffer();
    Request.Environment = Environment;
    Request.Directory = PathIsDirectoryW(m_Directory) ? (PCWSTR)m_Directory : NULL;
    Request.Flags = CREATE_UNICODE_ENVIRONMENT;
    if (!Has(SEE_MASK_NO_CONSOLE))
        Request.Flags |= CREATE_NEW_CONSOLE;
    if (Has(SEE_MASK_FLAG_SEPVDM))
        Request.Flags |= CREATE_SEPARATE_WOW_VDM;
    FillStartup(*m_Info, Request.Startup);

    /* A caller with all rights already has what "runas" asks for */
    if (!m_Verb.CompareNoCase(L"runas") && !IsElevated())
        Error = CreateElevatedProcess(m_Info->hwnd, Request);
    else
        Error = CreateOwnProcess(Request);
    CommandLine.ReleaseBuffer();
    if (Error != ERROR_SUCCESS)
        return Error;

    if (Has(SEE_MASK_WAITFORINPUTIDLE))
        InputWait = max(InputWait, INPUT_WAIT);
    if (InputWait)
        WaitForInputIdle(Request.Process.hProcess, InputWait);
    CloseHandle(Request.Process.hThread);
    if (Has(SEE_MASK_NOCLOSEPROCESS))
        m_Info->hProcess = Request.Process.hProcess;
    else if (!CProcessReceiver::Accept(Request.Process.hProcess))
        CloseHandle(Request.Process.hProcess);
    return ERROR_SUCCESS;
}

DWORD CExecution::RunProgram(PCWSTR Program, PCWSTR Parameters)
{
    CStringW CommandLine;

    CommandLine = L"\"" + CStringW(Program) + L"\" ";
    CommandLine += Parameters;
    return StartProcess(Program, CommandLine, 0);
}

/* Finds the program of a command. In the command line it has its path only if the command gives one */
static DWORD SplitCommand(PCWSTR Command, CStringW &Program, CStringW &CommandLine)
{
    const BOOL HasPath = !PathIsRelativeW(*Command == L'"' ? Command + 1 : Command);
    CComHeapPtr<WCHAR> Found, Parameters;
    WCHAR Path[MAX_PATH];
    HRESULT hr;

    hr = SHEvaluateSystemCommandTemplate(Command, &Found, NULL, &Parameters);
    if (SUCCEEDED(hr))
        hr = StringCchCopyW(Path, _countof(Path), Found);
    if (FAILED(hr))
        return ErrorOfResult(hr);

    /* A registered path can be in quotes, and a name can be without its extension */
    PathUnquoteSpacesW(Path);
    if (!*PathFindExtensionW(Path))
        PathFileExistsDefExtW(Path, WHICH_DEFAULT & ~WHICH_LNK);
    Program = Path;
    CommandLine = L"\"" + CStringW(HasPath || IsBatchFile(Path) ? Path : PathFindFileNameW(Path)) + L"\" ";
    CommandLine += Parameters;
    return ERROR_SUCCESS;
}

DWORD CExecution::RunVerb(CLASS_VERB &Verb, PCWSTR File)
{
    const BOOL HasMessage = !Verb.Message.IsEmpty();
    COMMAND_VALUES Values = GetValues(File);
    CStringW Program, CommandLine;
    DWORD Error;

    if (Verb.HasDelegate)
        return RunDelegate(Verb, File);
    if (Verb.Command.IsEmpty())
        return Converse(Verb, NULL, File, FALSE) ? ERROR_SUCCESS : ERROR_NO_ASSOCIATION;
    /* This is how the class of the programs starts a program, whose path may be longer than a registered one */
    if (!HasMessage && Verb.Command == L"\"%1\" %*")
        return RunProgram(File, m_Parameters);

    Error = SplitCommand(ExpandCommand(Verb.Command, Values), Program, CommandLine);
    if (Error == ERROR_SUCCESS)
    {
        if (HasMessage && Converse(Verb, Program, File, FALSE))
            return ERROR_SUCCESS;
        Error = StartProcess(Program, CommandLine, HasMessage ? MESSAGE_WAIT : 0);
        /* The program is there, whether it understands the message or not */
        if (Error == ERROR_SUCCESS && HasMessage)
            Converse(Verb, Program, File, TRUE);
    }
    if (Error != ERROR_SUCCESS && Values.SharedItems)
        SHFreeShared(Values.SharedItems, GetCurrentProcessId());
    return Error;
}
