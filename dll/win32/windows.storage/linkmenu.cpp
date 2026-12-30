/*
 * PROJECT:     LiberNT shell
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The commands of a shell link
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

static const struct
{
    PCWSTR Verb;
    UINT Text;
} Commands[] =
{
    { L"open", IDS_OPEN_VERB },
    { L"opencontaining", IDS_OPENFILELOCATION },
    { L"runas", IDS_RUNAS_VERB },
};

static BOOL InsertCommand(HMENU Menu, UINT Position, UINT Id, UINT Command, UINT State)
{
    CStringW Text(MAKEINTRESOURCEW(Commands[Command].Text));
    MENUITEMINFOW Item = { sizeof(Item) };

    Item.fMask = MIIM_FTYPE | MIIM_STRING | MIIM_ID | MIIM_STATE;
    Item.fType = MFT_STRING;
    Item.fState = State;
    Item.wID = Id;
    Item.dwTypeData = const_cast<PWSTR>((PCWSTR)Text);
    return InsertMenuItemW(Menu, Position, TRUE, &Item);
}

/* The identifier of a command is its place in the list, whichever of them the menu shows */
HRESULT STDMETHODCALLTYPE CShellLink::QueryContextMenu(HMENU Menu, UINT Position, UINT First, UINT Last, UINT Flags)
{
    static_assert(_countof(Commands) == CommandCount, "every command has a verb");
    WCHAR Target[MAX_PATH];
    BOOL Shown[CommandCount] = {};
    UINT Used = 0;

    if (!Menu || First > Last)
        return E_INVALIDARG;
    if (Flags & CMF_NOVERBS)
        return MAKE_HRESULT(SEVERITY_SUCCESS, FACILITY_NULL, 0);

    /* TODO: the menu of the target is not part of this one */
    Shown[CommandOpen] = TRUE;
    Shown[CommandOpenFileLocation] = !(Flags & CMF_DEFAULTONLY);
    Shown[CommandRunAs] = GetTargetPath(Target) && !lstrcmpiW(PathFindExtensionW(Target), L".exe");
    for (UINT i = 0; i < CommandCount && i <= Last - First; i++)
    {
        if (!Shown[i])
            continue;
        if (!InsertCommand(Menu, Position++, First + i, i, i == CommandOpen ? MFS_ENABLED | MFS_DEFAULT : MFS_ENABLED))
            return E_FAIL;
        Used = i + 1;
    }
    return MAKE_HRESULT(SEVERITY_SUCCESS, FACILITY_NULL, Used);
}

/* The number of the command, or CommandCount */
static UINT FindCommand(LPCMINVOKECOMMANDINFO Info, UINT Count)
{
    const CMINVOKECOMMANDINFOEX *Extended = (const CMINVOKECOMMANDINFOEX *)Info;
    CStringW Verb;
    UINT Command;

    if (IsUnicode(*Info) && !IS_INTRESOURCE(Extended->lpVerbW))
        Verb = Extended->lpVerbW;
    else if (!IS_INTRESOURCE(Info->lpVerb))
        Verb = Info->lpVerb;
    else
        return min((UINT)LOWORD(Info->lpVerb), Count);

    for (Command = 0; Command < Count && Verb.CompareNoCase(Commands[Command].Verb); Command++)
        ;
    return Command;
}

HRESULT STDMETHODCALLTYPE CShellLink::InvokeCommand(LPCMINVOKECOMMANDINFO Info)
{
    UINT Command;
    HRESULT hr;

    if (!Info || Info->cbSize < sizeof(*Info))
        return E_INVALIDARG;
    Command = FindCommand(Info, CommandCount);
    if (Command == CommandCount)
        return E_INVALIDARG;

    if (Command == CommandOpenFileLocation)
    {
        /* The folder can be shown without the file, and without a right to it */
        hr = Resolve(Info->hwnd, (DWORD)SLR_NO_UI);
        return FAILED(hr) && hr != E_ACCESSDENIED ? hr : OpenFileLocation();
    }
    hr = Resolve(Info->hwnd, (DWORD)((Info->fMask & CMIC_MASK_FLAG_NO_UI) ? SLR_NO_UI : 0));
    if (hr == S_FALSE)
        return HRESULT_FROM_WIN32(ERROR_CANCELLED);
    /* TODO: SLDF_RUNAS_USER does not turn open into runas */
    return FAILED(hr) ? hr : Open(Info, Command == CommandRunAs ? Commands[Command].Verb : NULL);
}

/* The text as it is if there is no memory for the longer one */
static CStringW ExpandText(PCWSTR Text)
{
    const DWORD Size = ExpandEnvironmentStringsW(Text, NULL, 0);
    CStringW Expanded;
    DWORD Length;

    if (!Size)
        return Text;
    Length = ExpandEnvironmentStringsW(Text, Expanded.GetBuffer(Size), Size);
    Expanded.ReleaseBufferSetLength(Length && Length <= Size ? Length - 1 : 0);
    return Length && Length <= Size ? Expanded : CStringW(Text);
}

HRESULT CShellLink::Open(LPCMINVOKECOMMANDINFO Info, PCWSTR Verb)
{
    const CMINVOKECOMMANDINFOEX *Extended = (const CMINVOKECOMMANDINFOEX *)Info;
    const BOOL Unicode = IsUnicode(*Info);
    CStringW Arguments, Parameters, Directory, InvokerDirectory;
    SHELLEXECUTEINFOW Execute = { sizeof(Execute) };
    WCHAR Path[MAX_PATH];
    DWORD Error;

    Execute.fMask = SEE_MASK_HASLINKNAME | SEE_MASK_UNICODE |
                    (Info->fMask & (SEE_MASK_NOASYNC | SEE_MASK_ASYNCOK | SEE_MASK_FLAG_NO_UI)) |
                    CmicFlagsToSeeFlags(Info->fMask & CMIC_MASK_HOTKEY);
    if (m_Target)
    {
        Execute.fMask |= SEE_MASK_INVOKEIDLIST;
        Execute.lpIDList = (PIDLIST_ABSOLUTE)m_Target;
    }
    else if (GetTargetPath(Path))
    {
        /* It would have a list if it could be started */
        if (!lstrcmpiW(PathFindExtensionW(Path), L".lnk"))
            return HRESULT_FROM_WIN32(ERROR_NO_ASSOCIATION);
        Execute.lpFile = Path;
    }
    else
    {
        return HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND);
    }

    if (Unicode)
        Parameters = Extended->lpParametersW;
    else
        Parameters = Info->lpParameters;
    if (m_Arguments)
        Arguments = ExpandText(m_Arguments);
    if (!Parameters.IsEmpty())
        Arguments += L" " + ExpandText(Parameters);

    /* A folder that is not there gives way to the one of the invoker */
    if (m_WorkingDirectory)
        Directory = ExpandText(m_WorkingDirectory);
    if (Directory.IsEmpty() || !PathIsDirectoryW(Directory))
    {
        if (Unicode && !StrIsNullOrEmpty(Extended->lpDirectoryW))
            InvokerDirectory = Extended->lpDirectoryW;
        else
            InvokerDirectory = Info->lpDirectory;
        if (!InvokerDirectory.IsEmpty())
            Directory = InvokerDirectory;
    }

    Execute.hwnd = Info->hwnd;
    Execute.lpVerb = Verb;
    Execute.lpParameters = Arguments;
    Execute.lpDirectory = Directory;
    Execute.lpClass = m_FileName;
    /* An invoker that asks for a special state gets it */
    Execute.nShow = m_Header.nShowCommand;
    if (Info->nShow != SW_SHOWNORMAL && Info->nShow != SW_SHOW)
        Execute.nShow = Info->nShow;
    Execute.dwHotKey = Info->dwHotKey;
    if (m_Header.wHotKey)
    {
        Execute.fMask |= SEE_MASK_HOTKEY;
        Execute.dwHotKey = m_Header.wHotKey;
    }
    CmicPointToSeeMonitor(Info, &Execute);
    if (ShellExecuteExW(&Execute))
        return S_OK;
    Error = (Info->fMask & CMIC_MASK_FLAG_NO_UI) ? GetLastError() : ERROR_CANCELLED;
    return Error ? HRESULT_FROM_WIN32(Error) : E_FAIL;
}

HRESULT CShellLink::OpenFileLocation()
{
    CComHeapPtr<ITEMIDLIST> List;
    WCHAR Path[MAX_PATH];

    if (m_Target)
        return SHOpenFolderAndSelectItems(m_Target, 0, NULL, 0);
    if (GetTargetPath(Path))
        List.Attach(ILCreateFromPathW(Path));
    return List ? SHOpenFolderAndSelectItems(List, 0, NULL, 0) : HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND);
}

HRESULT STDMETHODCALLTYPE
CShellLink::GetCommandString(UINT_PTR Command, UINT Type, UINT *Reserved, LPSTR Name, UINT Count)
{
    CStringW Text;

    if (Type == GCS_VALIDATEA || Type == GCS_VALIDATEW)
        return Command < CommandCount ? S_OK : S_FALSE;
    if (Command >= CommandCount || !Name || !Count)
        return E_INVALIDARG;

    if (Type == GCS_VERBA || Type == GCS_VERBW)
        Text = Commands[Command].Verb;
    else if (Type == GCS_HELPTEXTA || Type == GCS_HELPTEXTW)
        Text.LoadString(Commands[Command].Text);
    else
        return E_NOTIMPL;
    if (Type & GCS_UNICODE)
        return StringCchCopyW((PWSTR)Name, Count, Text);
    return StringCchCopyA(Name, Count, CStringA(Text));
}

HRESULT STDMETHODCALLTYPE CShellLink::HandleMenuMsg(UINT Message, WPARAM wParam, LPARAM lParam)
{
    return E_NOTIMPL;
}

HRESULT STDMETHODCALLTYPE CShellLink::HandleMenuMsg2(UINT Message, WPARAM wParam, LPARAM lParam, LRESULT *Result)
{
    return E_NOTIMPL;
}
