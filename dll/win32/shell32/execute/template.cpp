/*
 * PROJECT:     LiberNT shell
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The program that a command names, and what is left of the command
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "execute.h"
#include <pathcch.h>
#include <shlguid_undoc.h>
#include <shlwapi_undoc.h>
#include <evalcmd.h>

/* The kinds of file that a name without an extension can mean */
#define PROGRAM_KINDS (WHICH_PIF | WHICH_COM | WHICH_EXE | WHICH_BAT | WHICH_CMD)

/* What the name of a program has besides letters and backslashes */
#define NAME_CHARACTERS (PATH_CHAR_CLASS_DOT | PATH_CHAR_CLASS_SEMICOLON | PATH_CHAR_CLASS_COMMA | PATH_CHAR_CLASS_SPACE | \
                         PATH_CHAR_CLASS_OTHER_VALID)

EXTERN_C HRESULT _PathCopyExeAndTrimWhiteSpaces(PWSTR Target, size_t Room, PCWSTR Source, size_t Length)
{
    HRESULT hr = StringCchCopyNW(Target, Room, Source, Length);

    if (SUCCEEDED(hr))
        StrTrimW(Target, L" \t");
    return hr;
}

/* Adds the extension of the file that is there. Path has room for MAX_PATH characters */
static HRESULT CompleteProgram(PWSTR Path)
{
    DWORD Attributes = 0;

    if (PathIsUNCServerShareW(Path) || !PathFileExistsDefExtAndAttributesW(Path, PROGRAM_KINDS | WHICH_OPTIONAL, &Attributes))
        return CO_E_APPNOTFOUND;
    return Attributes & FILE_ATTRIBUTE_DIRECTORY ? CO_E_APPNOTFOUND : S_OK;
}

EXTERN_C HRESULT _PathFindInFolder(INT Folder, PCWSTR Name, PWSTR Path, UINT Room)
{
    WCHAR Start[MAX_PATH], Full[MAX_PATH];
    HRESULT hr = SHGetFolderPathW(NULL, Folder, NULL, SHGFP_TYPE_CURRENT, Start);

    if (SUCCEEDED(hr))
        hr = PathCchCombineEx(Full, _countof(Full), Start, Name, PATHCCH_NONE);
    if (SUCCEEDED(hr))
        hr = CompleteProgram(Full);
    return SUCCEEDED(hr) ? StringCchCopyW(Path, Room, Full) : hr;
}

EXTERN_C HRESULT _PathFindInSystem(PWSTR Path, UINT Room)
{
    HRESULT hr = _PathFindInFolder(CSIDL_SYSTEM, Path, Path, Room);

    return FAILED(hr) ? _PathFindInFolder(CSIDL_WINDOWS, Path, Path, Room) : hr;
}

/* A name alone means the program that is registered for it, or else one along the PATH if the policy says so, or else one of
   the system */
static HRESULT FindNamedProgram(PWSTR Path)
{
    CStringW Program;

    /* A text that is too long for a path does not count, but an empty one does */
    if (ReadAppPath(Path, NULL, Program) == ERROR_SUCCESS && Program.GetLength() < MAX_PATH)
    {
        StringCchCopyW(Path, MAX_PATH, Program);
        StrTrimW(Path, L" ");
        PathUnquoteSpacesW(Path);
        return CompleteProgram(Path);
    }
    if (SHWindowsPolicyEx(POLID_UsePathEnvVarForCommandTemplates, FALSE))
        return PathFindOnPathExW(Path, NULL, WHICH_DEFAULT) ? S_OK : CO_E_APPNOTFOUND;
    return _PathFindInSystem(Path, MAX_PATH);
}

/* C:\Program is what a blank leaves of a program in C:\Program Files. No file of such a name may take its place */
static BOOL IsPartOfProgramFiles(PCWSTR Path)
{
    WCHAR Folder[MAX_PATH] = L"";

    SHGetFolderPathW(NULL, CSIDL_PROGRAM_FILES, NULL, SHGFP_TYPE_CURRENT, Folder);
    return !StrCmpNIW(Path, Folder, (int)wcslen(Path));
}

/* Where the name of a program can end behind Text: at the next blanks that are not in the name of a folder, or at the end.
   NULL if there is a character before it that no name has */
static PCWSTR FindNextEnd(PCWSTR Text)
{
    PCWSTR Blank = NULL;

    for (; *Text; Text++)
    {
        if (*Text == L' ')
        {
            if (!Blank)
                Blank = Text;
        }
        else if (*Text == L'\\' && !PathIsUNCW(Text))
            Blank = NULL;
        else if (*Text == L'\\' || *Text == L'%' || !PathIsValidCharW(*Text, NAME_CHARACTERS))
            break;
    }
    if (!Blank)
        return *Text ? NULL : Text;
    while (*Blank == L' ')
        Blank++;
    return Blank;
}

/* Name is how the command line has to name the program */
static HRESULT FindProgram(PCWSTR Template, PWSTR Program, PCWSTR &Name, PCWSTR &Rest)
{
    const BOOL Quoted = *Template == L'"';
    PCWSTR End = Quoted ? StrChrW(Template + 1, L'"') : StrChrW(Template, L' ');
    HRESULT hr;

    Name = Program;
    Rest = End ? End + 1 : Template + wcslen(Template);
    if (Quoted && *Rest == L' ')
        Rest++;
    hr = _PathCopyExeAndTrimWhiteSpaces(Program, MAX_PATH, Template, Rest - Template);
    if (FAILED(hr))
        return hr;
    if (*Program == L'"')
    {
        PathUnquoteSpacesW(Program);
        if (PathIsAbsolute(Program))
            return CompleteProgram(Program);
    }
    if (!PathIsAbsolute(Program))
    {
        if (!PathIsFileSpecW(Program))
            return E_ACCESSDENIED;
        hr = FindNamedProgram(Program);
        Name = PathFindFileNameW(Program);
        return hr;
    }

    /* Without quotes the name may go on after a blank */
    hr = IsPartOfProgramFiles(Program) ? HRESULT_FROM_WIN32(ERROR_PATH_NOT_FOUND) : CompleteProgram(Program);
    while (FAILED(hr) && *Rest)
    {
        End = FindNextEnd(Rest);
        if (!End)
            break;
        Rest = End;
        hr = _PathCopyExeAndTrimWhiteSpaces(Program, MAX_PATH, Template, Rest - Template);
        if (SUCCEEDED(hr))
            hr = CompleteProgram(Program);
    }
    return hr;
}

/*************************************************************************
 * SHEvaluateSystemCommandTemplate [SHELL32.@]
 */
EXTERN_C HRESULT WINAPI SHEvaluateSystemCommandTemplate(PCWSTR Template, PWSTR *Application, PWSTR *CommandLine, PWSTR *Parameters)
{
    CComHeapPtr<WCHAR> Found, Line, Remainder;
    WCHAR Program[MAX_PATH];
    PCWSTR Name, Rest;
    size_t Room;
    HRESULT hr;

    *Application = NULL;
    if (CommandLine)
        *CommandLine = NULL;
    if (Parameters)
        *Parameters = NULL;
    hr = FindProgram(Template, Program, Name, Rest);
    if (SUCCEEDED(hr))
        hr = SHStrDupW(Program, &Found);
    if (SUCCEEDED(hr) && Parameters)
        hr = SHStrDupW(Rest, &Remainder);
    if (SUCCEEDED(hr) && CommandLine)
    {
        /* Two quotes, a blank and the end */
        Room = wcslen(Name) + wcslen(Rest) + 4;
        hr = Line.Allocate(Room) ? StringCchPrintfW(Line, Room, L"\"%s\" %s", Name, Rest) : E_OUTOFMEMORY;
    }
    if (FAILED(hr))
        return hr;
    *Application = Found.Detach();
    if (CommandLine)
        *CommandLine = Line.Detach();
    if (Parameters)
        *Parameters = Remainder.Detach();
    return S_OK;
}
