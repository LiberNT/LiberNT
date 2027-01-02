/*
 * PROJECT:     LiberNT shell
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Command lines as a user types them, taken apart into a file and its parameters
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "execute.h"

/* A line that names no program is a document, alone or with parameters behind it */
static void SplitDocument(PCWSTR Line, PCWSTR Folder, CStringW &File, CStringW &Parameters)
{
    PCWSTR Blank = wcschr(Line, L' ');
    CStringW Path, Directory;
    DWORD Attributes;

    File = Line;
    if (*Line == L'"' || !Blank || Blank == Line)
        return;
    Directory = GetFullPath(StrIsNullOrEmpty(Folder) ? L"." : Folder);
    if (PathIsRelativeW(Line))
        Path = Directory + L"\\" + Line;
    else
        Path = Line;
    Attributes = GetFileAttributesW(GetFullPath(Path));
    if (Attributes != INVALID_FILE_ATTRIBUTES)
        return;
    File = File.Left((INT)(Blank - Line));
    Parameters = Blank + 1;
}

static BOOL IsExplicitProgramPath(PCWSTR Command)
{
    if (*Command == L'"')
        Command++;
    return PathIsUNCW(Command) ||
           (Command[0] && Command[1] == L':' && (Command[2] == L'\\' || Command[2] == L'/') &&
            PathGetDriveNumberW(Command) >= 0);
}

static void AppendFolderPrefix(CStringW &Command, PCWSTR Folder)
{
    size_t Length = wcslen(Folder);
    Command += Folder;
    if (Length && Folder[Length - 1] != L'\\' && Folder[Length - 1] != L'/')
        Command += L'\\';
}

static BOOL RootRelativeCommand(PCWSTR Command, PCWSTR Folder, CStringW &Rooted)
{
    if (StrIsNullOrEmpty(Folder))
        return FALSE;
    if (*Command != L'"')
    {
        if (!PathIsRelativeW(Command))
            return FALSE;
        AppendFolderPrefix(Rooted, Folder);
        Rooted += Command;
        return TRUE;
    }

    PCWSTR End = wcschr(Command + 1, L'"');
    CStringW Program;
    if (!End || End == Command + 1)
        return FALSE;
    Program.SetString(Command + 1, (INT)(End - Command - 1));
    if (!PathIsRelativeW(Program))
        return FALSE;
    Rooted = L"\"";
    AppendFolderPrefix(Rooted, Folder);
    Rooted += Program;
    Rooted += End;
    return TRUE;
}

static HRESULT ExecCmdLine(HWND Window, LPCWSTR Command, LPCWSTR Folder, int Show, DWORD Flags, BOOL UseExecutableDirectory)
{
    CComHeapPtr<WCHAR> Program, Rest;
    SHELLEXECUTEINFOW Info = { sizeof(Info) };
    CStringW Line, File, Parameters;
    WCHAR ExecutableDirectory[MAX_PATH];
    BOOL UseResolvedDirectory;
    DWORD Size = 0;
    HRESULT hr;

    /* No command at all is a fault of the caller, which it learns by an exception. Blanks around the command stay */
    Line.SetString(Command, (INT)wcslen(Command));
    UseResolvedDirectory = UseExecutableDirectory && IsExplicitProgramPath(Line);

    if (PathIsURLW(Line) || UrlIsW(Line, URLIS_APPLIABLE))
    {
        File = Line;
    }
    else
    {
        CStringW Rooted;
        hr = E_FAIL;
        if (UseExecutableDirectory && RootRelativeCommand(Line, Folder, Rooted))
            hr = SHEvaluateSystemCommandTemplate(Rooted, &Program, NULL, &Rest);
        if (FAILED(hr))
            hr = SHEvaluateSystemCommandTemplate(Line, &Program, NULL, &Rest);
        if (SUCCEEDED(hr))
        {
            File = Program;
            Parameters = Rest;
        }
        else if (Flags & SECL_ALLOW_NONEXE)
        {
            SplitDocument(Line, Folder, File, Parameters);
        }
        else
        {
            return hr;
        }
    }

    /* TODO: the flag 4 asks for SEE_MASK_FLAG_SEPVDM */
    Info.fMask = SEE_MASK_DOENVSUBST | SEE_MASK_NOASYNC;
    if (Flags & SECL_NO_UI)
        Info.fMask |= SEE_MASK_FLAG_NO_UI;
    if (Flags & SECL_LOG_USAGE)
        Info.fMask |= SEE_MASK_FLAG_LOG_USAGE;
    if (Flags & SECL_USE_IDLIST)
        Info.fMask |= SEE_MASK_INVOKEIDLIST;
    if ((Flags & SECL_RUNAS) && SUCCEEDED(AssocQueryStringW(ASSOCF_NONE, ASSOCSTR_COMMAND, File, L"runas", NULL, &Size)) && Size)
        Info.lpVerb = L"runas";
    Info.hwnd = Window;
    Info.lpFile = File;
    if (!Parameters.IsEmpty())
        Info.lpParameters = Parameters;
    Info.lpDirectory = Folder;
    if (UseResolvedDirectory && !PathIsRelativeW(File) && !lstrcmpiW(PathFindExtensionW(File), L".exe") &&
        SUCCEEDED(StringCchCopyW(ExecutableDirectory, _countof(ExecutableDirectory), File)) &&
        PathRemoveFileSpecW(ExecutableDirectory))
    {
        Info.lpDirectory = ExecutableDirectory;
    }
    Info.nShow = Show;
    return ShellExecuteExW(&Info) ? S_OK : HRESULT_FROM_WIN32(GetLastError());
}

HRESULT WINAPI ShellExecCmdLine(HWND Window, LPCWSTR Command, LPCWSTR Folder, int Show, LPVOID Unused, DWORD Flags)
{
    return ExecCmdLine(Window, Command, Folder, Show, Flags, FALSE);
}

HRESULT SHELL_ExecuteRunCommand(HWND Window, LPCWSTR Command, LPCWSTR Directory)
{
    return ExecCmdLine(Window, Command, Directory, SW_SHOWNORMAL, SECL_ALLOW_NONEXE | SECL_NO_UI, TRUE);
}

static BOOL QualifyPath(CStringW &Path, DWORD Flags)
{
    WCHAR Full[MAX_PATH];

    if (!(Flags & PPCF_FORCEQUALIFY) && !PathIsRelativeW(Path))
        return TRUE;
    if (FAILED(StringCchCopyW(Full, _countof(Full), Path)) || !PathResolveW(Full, NULL, PRF_TRYPROGRAMEXTENSIONS))
        return FALSE;
    Path = Full;
    return TRUE;
}

/* Tries the text up to each blank, because a path without quotes can have some. Returns what comes behind the path */
static PCWSTR FindPath(PCWSTR Command, DWORD Flags, CStringW &Path)
{
    PCWSTR End = Command, Rest = NULL;

    for (;; End++)
    {
        CStringW Candidate;
        DWORD Attributes;

        End += wcscspn(End, L" ");
        Candidate.SetString(Command, (INT)(End - Command));
        if (End > Command && End[-1] != L' ' && QualifyPath(Candidate, Flags))
        {
            Attributes = GetFileAttributesW(Candidate);
            if (Attributes != INVALID_FILE_ATTRIBUTES &&
                !((Attributes & FILE_ATTRIBUTE_DIRECTORY) && (Flags & PPCF_NODIRECTORIES)))
            {
                Path = Candidate;
                Rest = End;
                if (!(Flags & PPCF_LONGESTPOSSIBLE))
                    return Rest;
            }
        }
        if (!*End)
            return Rest;
    }
}

/* Returns the length of the result with its end, or -1. https://learn.microsoft.com/windows/win32/api/shlobj/nf-shlobj-pathprocesscommand */
EXTERN_C LONG PathProcessCommandW(PCWSTR Command, PWSTR Buffer, INT Size, DWORD Flags)
{
    CStringW Path;
    PCWSTR Rest;

    if (!Command)
        return -1;
    if (*Command == L'"')
    {
        Command++;
        Rest = Command + wcscspn(Command, L"\"");
        Path.SetString(Command, (INT)(Rest - Command));
        Rest += *Rest == L'"';
        if (!QualifyPath(Path, Flags))
            return -1;
    }
    else
    {
        Rest = FindPath(Command, Flags, Path);
        if (!Rest)
            return -1;
    }

    if ((Flags & PPCF_ADDQUOTES) && Path.Find(L' ') >= 0)
        Path = L"\"" + Path + L"\"";
    if (Flags & PPCF_ADDARGUMENTS)
        Path += Rest;
    if (Buffer && FAILED(Path.GetLength() < Size ? StringCchCopyW(Buffer, Size, Path) : E_INVALIDARG))
        return -1;
    return Path.GetLength() + 1;
}

/* The text between two question marks at the start adds flags to the request */
static PCWSTR TakeMask(PCWSTR Command, ULONG &Mask)
{
    PCWSTR End;
    INT Value;

    if (*Command != L'?')
        return Command;
    if (StrToIntExW(Command + 1, STIF_SUPPORT_HEX, &Value))
        Mask |= Value;
    End = wcschr(Command + 1, L'?');
    return End ? End + 1 : Command;
}

/* FIXME: a line that names no program has to be ignored; the taskbar passes the names of folders */
EXTERN_C VOID WINAPI ShellExec_RunDLLW(HWND Window, HINSTANCE Instance, PCWSTR Command, INT Show)
{
    const DWORD Flags = PPCF_FORCEQUALIFY | PPCF_INCLUDEARGS | PPCF_ADDQUOTES;
    SHELLEXECUTEINFOW Info = { sizeof(Info), SEE_MASK_NOASYNC, Window };
    CStringW File, Parameters;
    PWSTR Line;
    LONG Size;

    if (StrIsNullOrEmpty(Command))
        return;
    Command = TakeMask(Command, Info.fMask);
    Size = PathProcessCommandW(Command, NULL, 0, Flags);
    if (Size == -1 || PathProcessCommandW(Command, File.GetBuffer(Size), Size, Flags) == -1)
        File = Command;
    else
        File.ReleaseBuffer();

    Line = File.GetBuffer();
    Parameters = PathGetArgsW(Line);
    PathRemoveArgsW(Line);
    PathUnquoteSpacesW(Line);
    File.ReleaseBuffer();

    Info.lpFile = File;
    Info.lpParameters = Parameters;
    Info.nShow = Show;
    if (!ShellExecuteExW(&Info) && IsRunDll())
        ExitProcess(GetLastError());
}

EXTERN_C VOID WINAPI ShellExec_RunDLLA(HWND Window, HINSTANCE Instance, PCSTR Command, INT Show)
{
    ShellExec_RunDLLW(Window, Instance, CStringW(Command), Show);
}
