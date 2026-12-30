/*
 * PROJECT:     LiberNT shell
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A link whose caller wants the process of the program behind it
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "execute.h"
#include <propkey.h>

/* The arguments as the link has them. IShellLinkW::GetArguments loads the text that "@" stands for */
static CStringW ReadArguments(IShellLinkW *Link)
{
    CComPtr<IPropertyStore> Store;
    PROPVARIANT Value;
    CStringW Arguments;

    PropVariantInit(&Value);
    if (SUCCEEDED(Link->QueryInterface(IID_PPV_ARG(IPropertyStore, &Store))) &&
        SUCCEEDED(Store->GetValue(PKEY_Link_Arguments, &Value)) && Value.vt == VT_LPWSTR)
    {
        Arguments = Value.pwszVal;
    }
    PropVariantClear(&Value);
    return Arguments;
}

/*
 * The menu of a link has no way to hand a process back, so its target is started here, in the same way.
 * A link that does not lead to its target is left to the menu, which tells the user.
 */
BOOL CExecution::RunLink(PCWSTR File, DWORD &Error)
{
    CComPtr<IShellLinkW> Link;
    CComPtr<IPersistFile> Persist;
    CComHeapPtr<ITEMIDLIST> Items;
    WCHAR Target[MAX_PATH] = L"", Folder[MAX_PATH] = L"";
    SHELLEXECUTEINFOW Info = { sizeof(Info) };
    CStringW Arguments, Directory;
    INT Show = SW_SHOWNORMAL;
    WORD Hotkey = 0;

    if (!Has(SEE_MASK_NOCLOSEPROCESS) || lstrcmpiW(PathFindExtensionW(File), L".lnk") ||
        (!IsDefaultVerb() && m_Verb.CompareNoCase(L"open")))
    {
        return FALSE;
    }
    if (FAILED(CoCreateInstance(CLSID_ShellLink, NULL, CLSCTX_INPROC_SERVER, IID_PPV_ARG(IShellLinkW, &Link))) ||
        FAILED(Link->QueryInterface(IID_PPV_ARG(IPersistFile, &Persist))) || FAILED(Persist->Load(File, STGM_READ)) ||
        Link->Resolve(m_Info->hwnd, SLR_NO_UI) != S_OK)
    {
        return FALSE;
    }
    Link->GetPath(Target, _countof(Target), NULL, 0);
    if ((!*Target || !lstrcmpiW(PathFindExtensionW(Target), L".lnk")) && Link->GetIDList(&Items) != S_OK)
        return FALSE;

    Arguments = ReadArguments(Link);
    if (!m_Parameters.IsEmpty())
        Arguments += L" " + m_Parameters;
    Arguments = ExpandVariables(Arguments);
    Link->GetWorkingDirectory(Folder, _countof(Folder));
    Directory = ExpandVariables(Folder);
    if (Directory.IsEmpty() || !PathIsDirectoryW(Directory))
        Directory = m_CallerDirectory;
    Link->GetShowCmd(&Show);
    Link->GetHotkey(&Hotkey);

    Info.fMask = SEE_MASK_NOCLOSEPROCESS | SEE_MASK_HASLINKNAME |
                 (m_Info->fMask & (SEE_CMIC_COMMON_BASICFLAGS | SEE_MASK_HOTKEY | SEE_MASK_WAITFORINPUTIDLE));
    Info.hwnd = m_Info->hwnd;
    if (*Target)
    {
        Info.lpFile = Target;
    }
    else
    {
        Info.fMask |= SEE_MASK_IDLIST;
        Info.lpIDList = Items;
    }
    Info.lpParameters = Arguments;
    Info.lpDirectory = Directory;
    Info.lpClass = File;
    /* A caller that asks for a special state gets it */
    Info.nShow = m_Info->nShow == SW_SHOWNORMAL || m_Info->nShow == SW_SHOW ? Show : m_Info->nShow;
    Info.dwHotKey = m_Info->dwHotKey;
    if (Hotkey)
    {
        Info.fMask |= SEE_MASK_HOTKEY;
        Info.dwHotKey = Hotkey;
    }
    if ((m_Info->fMask & (SEE_MASK_HMONITOR | SEE_MASK_ICON)) == SEE_MASK_HMONITOR)
    {
        Info.fMask |= SEE_MASK_HMONITOR;
        Info.hMonitor = m_Info->hMonitor;
    }

    Error = ShellExecuteExW(&Info) ? ERROR_SUCCESS : GetLastError();
    m_Info->hProcess = Info.hProcess;
    m_Reported = TRUE;
    return TRUE;
}
