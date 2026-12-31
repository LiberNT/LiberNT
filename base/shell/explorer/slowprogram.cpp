/*
 * PROJECT:     LiberNT Explorer
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Programs of another computer, which may not answer, on the taskbar and in Start
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include "slowprogram.h"

BOOL
IsSlowProgram(PCWSTR Path)
{
    WCHAR Named[MAX_PATH] = L"", Expanded[MAX_PATH];
    CComPtr<IShellLinkW> Link;
    CComPtr<IPersistFile> File;
    INT Index;

    if (LntIsSlowPath(Path))
        return TRUE;
    if (lstrcmpiW(PathFindExtensionW(Path), L".lnk") ||
        FAILED(Link.CoCreateInstance(CLSID_ShellLink, IID_IShellLinkW)) ||
        FAILED(Link->QueryInterface(IID_PPV_ARG(IPersistFile, &File))) ||
        FAILED(File->Load(Path, STGM_READ)))
    {
        return FALSE;
    }
    if (SUCCEEDED(Link->GetPath(Named, _countof(Named), NULL, 0)) && LntIsSlowPath(Named))
        return TRUE;
    Named[0] = UNICODE_NULL;
    return SUCCEEDED(Link->GetIconLocation(Named, _countof(Named), &Index)) &&
           SHExpandEnvironmentStringsW(Named, Expanded, _countof(Expanded)) && LntIsSlowPath(Expanded);
}

HICON
LoadProgramIcon(BOOL Large)
{
    SHFILEINFOW Info = {};

    SHGetFileInfoW(L"program.exe", FILE_ATTRIBUTE_NORMAL, &Info, sizeof(Info),
                   SHGFI_USEFILEATTRIBUTES | SHGFI_ICON | (Large ? SHGFI_LARGEICON : SHGFI_SMALLICON));
    return Info.hIcon;
}

/* The icon cache of the shell reads a file with its lock held, and every window needs that lock for its icons */
static HICON
ExtractProgramIcon(PCWSTR Source, INT Size)
{
    WCHAR Named[MAX_PATH] = L"", File[MAX_PATH];
    CComPtr<IShellLinkW> Link;
    CComPtr<IPersistFile> Persist;
    HICON Icon = NULL;
    INT Index = 0;
    UINT Id;

    StringCchCopyW(File, _countof(File), Source);
    if (!lstrcmpiW(PathFindExtensionW(Source), L".lnk"))
    {
        if (FAILED(Link.CoCreateInstance(CLSID_ShellLink, IID_IShellLinkW)) ||
            FAILED(Link->QueryInterface(IID_PPV_ARG(IPersistFile, &Persist))) ||
            FAILED(Persist->Load(Source, STGM_READ)))
        {
            return NULL;
        }
        if (FAILED(Link->GetIconLocation(Named, _countof(Named), &Index)) || !Named[0])
        {
            Index = 0;
            if (FAILED(Link->GetPath(Named, _countof(Named), NULL, 0)))
                return NULL;
        }
        if (!SHExpandEnvironmentStringsW(Named, File, _countof(File)))
            return NULL;
    }
    return PrivateExtractIconsW(File, Index, Size, Size, &Icon, &Id, 1, LR_DEFAULTCOLOR) == 1 ? Icon : NULL;
}

static DWORD WINAPI
LateIconThread(PVOID Parameter)
{
    LATE_ICON *Late = (LATE_ICON *)Parameter;
    HRESULT hrInit = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);

    Late->Icon = ExtractProgramIcon(Late->Source, Late->Size);
    if (!PostMessageW(Late->Window, Late->Message, 0, (LPARAM)Late))
    {
        if (Late->Icon)
            DestroyIcon(Late->Icon);
        delete Late;
    }
    if (SUCCEEDED(hrInit))
        CoUninitialize();
    return 0;
}

BOOL
LoadIconLate(HWND Window, UINT Message, PCWSTR Item, PCWSTR Source, INT Kind, INT Size)
{
    LATE_ICON *Late = new LATE_ICON;
    HANDLE Thread;

    if (!Late)
        return FALSE;
    Late->Item = Item;
    Late->Source = Source;
    Late->Kind = Kind;
    Late->Size = Size;
    Late->Icon = NULL;
    Late->Window = Window;
    Late->Message = Message;
    Thread = CreateThread(NULL, 0, LateIconThread, Late, 0, NULL);
    if (!Thread)
    {
        delete Late;
        return FALSE;
    }
    CloseHandle(Thread);
    return TRUE;
}
