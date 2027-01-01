/*
 * PROJECT:     LiberNT shell
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The functions that programs call to start something
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "execute.h"

/* The ANSI functions keep the text as long as the request runs */
class CWideText
{
public:
    CWideText(PCSTR Text) : m_Text(Text), m_Given(Text != NULL) {}
    operator PCWSTR() const { return m_Given ? (PCWSTR)m_Text : NULL; }

private:
    CStringW m_Text;
    BOOL m_Given;
};

BOOL IsRunDll(void)
{
    WCHAR Module[MAX_PATH];

    return GetModuleFileNameW(NULL, Module, _countof(Module)) && StrStrIW(PathFindFileNameW(Module), L"rundll");
}

BOOL WINAPI DECLSPEC_HOTPATCH ShellExecuteExW(LPSHELLEXECUTEINFOW Info)
{
    const ULONG Mask = Info->fMask;
    HRESULT hrInitialize;
    DWORD Error;

    if (Info->cbSize != sizeof(*Info))
    {
        Info->hInstApp = (HINSTANCE)SE_ERR_ACCESSDENIED;
        SetLastError(ERROR_ACCESS_DENIED);
        return FALSE;
    }

    hrInitialize = SHCoInitializeAnyApartment();
    if ((Info->nShow == SW_SHOW || Info->nShow == SW_SHOWDEFAULT || Info->nShow == SW_SHOWNORMAL || Info->nShow == SW_RESTORE) &&
        SHRegGetBoolUSValueW(REGSTR_PATH_EXPLORER, L"MaximizeApps", FALSE, FALSE))
    {
        Info->nShow = SW_SHOWMAXIMIZED;
    }
    /* This process ends when the call returns, so nothing may be left to do */
    if (!(Mask & SEE_MASK_NOASYNC) && IsRunDll())
        Info->fMask |= SEE_MASK_WAITFORINPUTIDLE | SEE_MASK_NOASYNC;
    Error = ExecuteRequest(Info, NULL);
    Info->fMask = Mask;
    if (SUCCEEDED(hrInitialize))
        CoUninitialize();
    SetLastError(Error);
    return Error == ERROR_SUCCESS;
}

BOOL WINAPI DECLSPEC_HOTPATCH ShellExecuteExA(LPSHELLEXECUTEINFOA Info)
{
    SHELLEXECUTEINFOW Wide;
    BOOL Started;

    if (Info->cbSize != sizeof(*Info))
    {
        Info->hInstApp = (HINSTANCE)SE_ERR_ACCESSDENIED;
        SetLastError(ERROR_ACCESS_DENIED);
        return FALSE;
    }

    /* Without one of these flags the pointer to the class can be anything */
    const BOOL HasClass = (Info->fMask & SEE_MASK_CLASSKEY) == SEE_MASK_CLASSNAME ||
                          (Info->fMask & (SEE_MASK_HASLINKNAME | SEE_MASK_HASTITLE));
    const CWideText Verb(Info->lpVerb), File(Info->lpFile), Parameters(Info->lpParameters), Directory(Info->lpDirectory);
    const CWideText Class(HasClass ? Info->lpClass : NULL);

    C_ASSERT(sizeof(Wide) == sizeof(*Info));
    CopyMemory(&Wide, Info, sizeof(Wide));
    Wide.lpVerb = Verb;
    Wide.lpFile = File;
    Wide.lpParameters = Parameters;
    Wide.lpDirectory = Directory;
    Wide.lpClass = Class;
    Started = ShellExecuteExW(&Wide);
    Info->hInstApp = Wide.hInstApp;
    if (Info->fMask & SEE_MASK_NOCLOSEPROCESS)
        Info->hProcess = Wide.hProcess;
    return Started;
}

/* The mask of the functions that take no mask */
static ULONG GetPlainMask(void)
{
    ULONG Mask = SEE_MASK_FLAG_NO_UI | SEE_MASK_UNKNOWN_0x1000;

    if (!(SHGetAppCompatFlags(SHACF_WIN95SHLEXEC) & SHACF_WIN95SHLEXEC))
        Mask |= SEE_MASK_NOASYNC;
    return Mask;
}

HINSTANCE WINAPI ShellExecuteW(HWND Window, LPCWSTR Verb, LPCWSTR File, LPCWSTR Parameters, LPCWSTR Directory, INT Show)
{
    SHELLEXECUTEINFOW Info = { sizeof(Info), GetPlainMask(), Window, Verb, File, Parameters, Directory, Show };

    ShellExecuteExW(&Info);
    return Info.hInstApp;
}

HINSTANCE WINAPI ShellExecuteA(HWND Window, LPCSTR Verb, LPCSTR File, LPCSTR Parameters, LPCSTR Directory, INT Show)
{
    SHELLEXECUTEINFOA Info = { sizeof(Info), GetPlainMask(), Window, Verb, File, Parameters, Directory, Show };

    ShellExecuteExA(&Info);
    return Info.hInstApp;
}

EXTERN_C HINSTANCE WINAPI WOWShellExecute(HWND Window, LPCSTR Verb, LPCSTR File, LPCSTR Parameters, LPCSTR Directory, INT Show,
                                          void *Starter)
{
    const CWideText WideVerb(Verb), WideFile(File), WideParameters(Parameters), WideDirectory(Directory);
    SHELLEXECUTEINFOW Info = { sizeof(Info), GetPlainMask(), Window, WideVerb, WideFile, WideParameters, WideDirectory, Show };

    ExecuteRequest(&Info, (PROCESS_STARTER)Starter);
    return Info.hInstApp;
}

/* Fills in what the four functions below share. The texts are left to them */
template <class INFO>
static void InitializeRequest(INFO &Info, HWND Window, LPVOID Reserved, INT Show, HANDLE *Process, DWORD Flags)
{
    ZeroMemory(&Info, sizeof(Info));
    Info.cbSize = sizeof(Info);
    Info.fMask = SEE_MASK_FLAG_NO_UI | SEE_MASK_UNKNOWN_0x1000;
    Info.hwnd = Window;
    Info.nShow = (WORD)Show;
    if (Reserved)
    {
        Info.fMask |= SEE_MASK_USE_RESERVED;
        Info.hInstApp = (HINSTANCE)Reserved;
    }
    if (Process)
        Info.fMask |= SEE_MASK_NOCLOSEPROCESS;
    if (Flags & 1)
        Info.fMask |= SEE_MASK_FLAG_SEPVDM;
    if (Flags & 2)
        Info.fMask |= SEE_MASK_NO_CONSOLE;
}

EXTERN_C HINSTANCE WINAPI RealShellExecuteExW(HWND Window, LPCWSTR Verb, LPCWSTR File, LPCWSTR Parameters, LPCWSTR Directory,
                                              LPWSTR Return, LPCWSTR Title, LPVOID Reserved, INT Show, PHANDLE Process, DWORD Flags)
{
    SHELLEXECUTEINFOW Info;

    InitializeRequest(Info, Window, Reserved, Show, Process, Flags);
    Info.lpVerb = Verb;
    Info.lpFile = File;
    Info.lpParameters = Parameters;
    Info.lpDirectory = Directory;
    Info.lpClass = Title;
    if (Title)
        Info.fMask |= SEE_MASK_HASTITLE;
    ShellExecuteExW(&Info);
    if (Process)
        *Process = Info.hProcess;
    return Info.hInstApp;
}

EXTERN_C HINSTANCE WINAPI RealShellExecuteExA(HWND Window, LPCSTR Verb, LPCSTR File, LPCSTR Parameters, LPCSTR Directory,
                                              LPSTR Return, LPCSTR Title, LPVOID Reserved, INT Show, PHANDLE Process, DWORD Flags)
{
    SHELLEXECUTEINFOA Info;

    InitializeRequest(Info, Window, Reserved, Show, Process, Flags);
    Info.lpVerb = Verb;
    Info.lpFile = File;
    Info.lpParameters = Parameters;
    Info.lpDirectory = Directory;
    Info.lpClass = Title;
    if (Title)
        Info.fMask |= SEE_MASK_HASTITLE;
    ShellExecuteExA(&Info);
    if (Process)
        *Process = Info.hProcess;
    return Info.hInstApp;
}

EXTERN_C HINSTANCE WINAPI RealShellExecuteW(HWND Window, LPCWSTR Verb, LPCWSTR File, LPCWSTR Parameters, LPCWSTR Directory,
                                            LPWSTR Return, LPCWSTR Title, LPVOID Reserved, INT Show, PHANDLE Process)
{
    return RealShellExecuteExW(Window, Verb, File, Parameters, Directory, Return, Title, Reserved, Show, Process, 0);
}

EXTERN_C HINSTANCE WINAPI RealShellExecuteA(HWND Window, LPCSTR Verb, LPCSTR File, LPCSTR Parameters, LPCSTR Directory,
                                            LPSTR Return, LPCSTR Title, LPVOID Reserved, INT Show, PHANDLE Process)
{
    return RealShellExecuteExA(Window, Verb, File, Parameters, Directory, Return, Title, Reserved, Show, Process, 0);
}

EXTERN_C void WINAPI OpenAs_RunDLLW(HWND Window, HINSTANCE Instance, LPCWSTR File, int Show)
{
    OPENASINFO Info = { File, NULL, OAIF_ALLOW_REGISTRATION | OAIF_REGISTER_EXT | OAIF_EXEC };

    SHOpenWithDialog(Window, &Info);
}

EXTERN_C void WINAPI OpenAs_RunDLLA(HWND Window, HINSTANCE Instance, LPCSTR File, int Show)
{
    OpenAs_RunDLLW(Window, Instance, CWideText(File), Show);
}
