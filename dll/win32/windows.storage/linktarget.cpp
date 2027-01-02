/*
 * PROJECT:     LiberNT shell
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The target of a shell link: its item list, its path, its variables and its relative path
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include <errhandlingapi.h>

static_assert(sizeof(EXP_SZ_LINK) == sizeof(EXP_DARWIN_LINK) &&
              FIELD_OFFSET(EXP_SZ_LINK, szwTarget) == FIELD_OFFSET(EXP_DARWIN_LINK, szwDarwinID),
              "the blocks that hold a string have one layout");

void CShellLink::ResetTargetObjects()
{
    m_TargetIcon.Release();
    m_ChosenIconPath.Free();
    m_ChosenIconIndex = 0;
    m_IconChosen = FALSE;
    m_DropTarget.Release();
    m_TargetImage.Release();
}

/* Notes what is known about the target now, for the time when it can no longer be found */
void CShellLink::UpdateLocation()
{
    WIN32_FILE_ATTRIBUTE_DATA Data = {};
    WCHAR Path[MAX_PATH], Root[] = L"A:\\";
    DWORD OldMode;
    INT Drive;

    m_Location.Clear();
    if (m_Target && SHGetPathFromIDListW(m_Target, Path) && *Path && SUCCEEDED(SHStrDupW(Path, &m_Location.Path)))
    {
        SetThreadErrorMode(GetThreadErrorMode() | SEM_FAILCRITICALERRORS, &OldMode);
        if (!GetFileAttributesExW(Path, GetFileExInfoStandard, &Data))
            ZeroMemory(&Data, sizeof(Data));
        Drive = PathGetDriveNumberW(Path);
        if (Drive >= 0)
        {
            Root[0] = (WCHAR)(L'A' + Drive);
            m_Location.DriveType = GetDriveTypeW(Root);
            if (!GetVolumeInformationW(Root, m_Location.Label, _countof(m_Location.Label), &m_Location.SerialNumber,
                                       NULL, NULL, NULL, 0))
            {
                m_Location.SerialNumber = 0;
                m_Location.Label[0] = UNICODE_NULL;
            }
        }
        SetThreadErrorMode(OldMode, NULL);
    }
    m_Header.dwFileAttributes = Data.dwFileAttributes;
    m_Header.ftCreationTime = Data.ftCreationTime;
    m_Header.ftLastAccessTime = Data.ftLastAccessTime;
    m_Header.ftLastWriteTime = Data.ftLastWriteTime;
    m_Header.nFileSizeLow = Data.nFileSizeLow;
}

/* Takes the list over */
HRESULT CShellLink::SetTarget(PIDLIST_ABSOLUTE List)
{
    if (List && m_Target && ILIsEqual(m_Target, List))
    {
        ILFree(List);
        return S_OK;
    }
    m_Target.Free();
    m_Target.Attach(List);
    ResetTargetObjects();
    /* They belong to the list that is gone */
    SHRemoveDataBlock(&m_Blocks, EXP_SPECIAL_FOLDER_SIG);
    SHRemoveDataBlock(&m_Blocks, EXP_KNOWN_FOLDER_SIG);
    /* TODO: a working directory next to the old target does not follow to the new one */
    UpdateLocation();
    m_Dirty = TRUE;
    return S_OK;
}

/* Fails for a path that does not exist */
HRESULT CShellLink::SetTargetPath(PCWSTR Path)
{
    PIDLIST_ABSOLUTE List = NULL;
    HRESULT hr = SHILCreateFromPathW(Path, &List, NULL);

    return FAILED(hr) ? hr : SetTarget(List);
}

/* Looks a name up as a program, and takes the desktop for the folder of any other bare name */
HRESULT CShellLink::SetMissingTarget(PCWSTR Name)
{
    WCHAR Path[MAX_PATH], File[MAX_PATH];
    PIDLIST_ABSOLUTE List;
    PCWSTR Rest;
    HRESULT hr;

    hr = StringCchCopyW(Path, _countof(Path), Name);
    if (FAILED(hr))
        return hr;
    PathUnquoteSpacesW(Path);
    PathResolveW(Path, NULL, PRF_TRYPROGRAMEXTENSIONS);
    Rest = PathSkipRootW(Path);
    if (wcspbrk(Rest ? Rest : Path, L":\""))
    {
        hr = E_INVALIDARG;
    }
    else if (PathIsFileSpecW(Path))
    {
        StringCchCopyW(File, _countof(File), Path);
        hr = SHGetFolderPathW(NULL, CSIDL_DESKTOPDIRECTORY, NULL, SHGFP_TYPE_CURRENT, Path);
        if (FAILED(hr) || !PathAppendW(Path, File))
            hr = E_INVALIDARG;
    }

    List = SUCCEEDED(hr) ? SHSimpleIDListFromPathW(Path) : NULL;
    SetTarget(List);
    if (FAILED(hr))
        return hr;
    return List ? S_OK : E_INVALIDARG;
}

/* Keeps a string with variables, or an installer description, in its own block. Without a string the block goes */
HRESULT CShellLink::SetPathBlock(DWORD Signature, DWORD Flag, PCWSTR Path)
{
    EXP_SZ_LINK Block = {};
    WCHAR Current[MAX_PATH];

    if (Path && GetPathBlock(Signature, Flag, FALSE, Current) && !wcscmp(Current, Path))
        return S_OK;
    if (SHRemoveDataBlock(&m_Blocks, Signature))
        m_Dirty = TRUE;
    m_Header.dwFlags &= ~Flag;
    if (!Path)
        return S_OK;

    Block.cbSize = sizeof(Block);
    Block.dwSignature = Signature;
    if (FAILED(StringCchCopyW(Block.szwTarget, _countof(Block.szwTarget), Path)))
        return E_INVALIDARG;
    SHUnicodeToAnsi(Path, Block.szTarget, _countof(Block.szTarget));
    if (!SHAddDataBlock(&m_Blocks, (DATABLOCK_HEADER *)&Block))
        return E_OUTOFMEMORY;
    m_Dirty = TRUE;
    m_Header.dwFlags |= Flag;
    return S_OK;
}

/* The buffer has room for MAX_PATH characters. Nothing says that a string in a file is terminated */
BOOL CShellLink::GetPathBlock(DWORD Signature, DWORD Flag, BOOL Expand, PWSTR Path)
{
    const EXP_SZ_LINK *Block;
    WCHAR Text[MAX_PATH];
    CHAR AnsiText[MAX_PATH];
    DWORD Length;

    if (!(m_Header.dwFlags & Flag))
        return FALSE;
    Block = (const EXP_SZ_LINK *)SHFindDataBlock(m_Blocks, Signature);
    if (!Block || Block->cbSize < sizeof(*Block))
        return FALSE;
    CopyMemory(Text, Block->szwTarget, sizeof(Text));
    Text[_countof(Text) - 1] = UNICODE_NULL;
    if (!Text[0])
    {
        CopyMemory(AnsiText, Block->szTarget, sizeof(AnsiText));
        AnsiText[_countof(AnsiText) - 1] = ANSI_NULL;
        SHAnsiToUnicode(AnsiText, Text, _countof(Text));
    }
    if (!Text[0])
        return FALSE;
    if (!Expand)
        return SUCCEEDED(StringCchCopyW(Path, MAX_PATH, Text));
    Length = ExpandEnvironmentStringsW(Text, Path, MAX_PATH);
    return Length > 1 && Length <= MAX_PATH;
}

/* The path a link leads to as far as it can be told without looking for it. The buffer has room for MAX_PATH characters */
BOOL CShellLink::GetTargetPath(PWSTR Path)
{
    if (GetPathBlock(EXP_SZ_LINK_SIG, SLDF_HAS_EXP_SZ, TRUE, Path))
        return TRUE;
    if (m_Target)
        return SHGetPathFromIDListW(m_Target, Path) && *Path;
    if (m_Location.Path && SUCCEEDED(StringCchCopyW(Path, MAX_PATH, m_Location.Path)))
        return TRUE;
    return GetRelativeTarget(Path);
}

/* The path of the target if that is a link file. A folder can have such a name too */
BOOL CShellLink::GetOtherLink(PWSTR Path)
{
    return !(m_Header.dwFlags & SLDF_HAS_DARWINID) && !(m_Header.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) &&
           GetPath(Path, MAX_PATH, NULL, 0) == S_OK && !lstrcmpiW(PathFindExtensionW(Path), L".lnk");
}

/* Links could lead to each other without an end, so a target that is one goes, unless the link says that it wants it */
/* FIXME: links that all say so, and lead to each other, are started without an end */
BOOL CShellLink::RefuseOtherLink()
{
    const DWORD LinkFile = SFGAO_LINK | SFGAO_STREAM;
    WCHAR Path[MAX_PATH];

    if (!m_Target || (m_Header.dwFlags & SLDF_ALLOW_LINK_TO_LINK) || !SHGetPathFromIDListW(m_Target, Path) ||
        lstrcmpiW(PathFindExtensionW(Path), L".lnk") || SHGetAttributes(NULL, m_Target, LinkFile) != LinkFile)
    {
        return FALSE;
    }
    m_Target.Free();
    return TRUE;
}

/* The relative path starts in the folder of the link. The buffer has room for MAX_PATH characters */
BOOL CShellLink::GetRelativeTarget(PWSTR Path)
{
    const PCWSTR Source = m_RelativeSource ? m_RelativeSource : m_FileName;
    WCHAR Folder[MAX_PATH];

    if (!Source || StrIsNullOrEmpty(m_RelativePath) || FAILED(StringCchCopyW(Folder, _countof(Folder), Source)))
        return FALSE;
    PathRemoveFileSpecW(Folder);
    if (wcslen(Folder) + 1 + wcslen(m_RelativePath) >= MAX_PATH)
        return FALSE;
    return PathCombineW(Path, Folder, m_RelativePath) != NULL;
}

/* Works out how the target is reached from a file. The path that was read stays as long as no other one is known */
void CShellLink::UpdateRelativePath(PCWSTR Source)
{
    WCHAR Target[MAX_PATH], Relative[MAX_PATH];

    if (!m_Target || !SHGetPathFromIDListW(m_Target, Target) || !*Target)
        return;
    m_RelativePath.Free();
    if (wcslen(Source) < MAX_PATH && PathRelativePathToW(Relative, Source, 0, Target, m_Header.dwFileAttributes))
        SHStrDupW(Relative, &m_RelativePath);
}

/* Takes "::{component}:descriptor::" apart, a product may follow. S_FALSE means that it is no such string */
HRESULT CShellLink::SetInstallerTarget(PCWSTR Path)
{
    WCHAR Component[MAX_PATH] = L"", Id[39];
    PCWSTR Data, End;
    GUID Guid;
    HRESULT hr;

    while (Path[0] == L':' && Path[1] == L':' && Path[2])
    {
        Path += 2;
        Data = wcschr(Path, L':');
        if (!Data || FAILED(StringCchCopyNW(Id, _countof(Id), Path, Data - Path)) || FAILED(CLSIDFromString(Id, &Guid)))
            return S_FALSE;
        Data++;
        End = wcschr(Data, L':');
        if (!End)
            return S_FALSE;
        if (IsEqualGUID(Guid, SHELL32_AdvtShortcutComponent))
        {
            if (End == Data || FAILED(StringCchCopyNW(Component, _countof(Component), Data, End - Data)))
                return S_FALSE;
        }
        else if (!IsEqualGUID(Guid, SHELL32_AdvtShortcutProduct))
        {
            return S_FALSE;
        }
        Path = End;
    }
    if (*Path && (Path[0] != L':' || Path[1] != L':'))
        return S_FALSE;
    if (!Component[0])
        return S_FALSE;
    hr = SetPathBlock(EXP_DARWIN_ID_SIG, SLDF_HAS_DARWINID, Component);
    return FAILED(hr) ? hr : S_OK;
}

HRESULT STDMETHODCALLTYPE CShellLink::SetPath(LPCWSTR Path)
{
    WCHAR Expanded[MAX_PATH];
    DWORD Length;
    HRESULT hr;

    if (!Path)
        return E_INVALIDARG;
    if (m_Header.dwFlags & (SLDF_HAS_DARWINID | SLDF_DISABLE_LINK_PATH_TRACKING))
        return S_FALSE;
    if (Path[0] == L':')
    {
        hr = SetInstallerTarget(Path);
        if (hr != S_FALSE)
            return hr;
    }

    /* A path that does not fit is refused before anything changes, a shorter one would lead somewhere else */
    Length = ExpandEnvironmentStringsW(Path, Expanded, _countof(Expanded));
    if (!Length || Length > _countof(Expanded) || wcslen(Path) >= MAX_PATH)
        return E_FAIL;
    m_Header.dwFlags &= ~SLDF_PREFER_ENVIRONMENT_PATH;
    hr = SetPathBlock(EXP_SZ_LINK_SIG, SLDF_HAS_EXP_SZ, wcscmp(Path, Expanded) ? Path : NULL);
    if (FAILED(hr))
        return hr;

    hr = SetTargetPath(Expanded);
    return FAILED(hr) ? SetMissingTarget(Expanded) : hr;
}

HRESULT STDMETHODCALLTYPE CShellLink::SetPath(LPCSTR Path)
{
    CComHeapPtr<WCHAR> WidePath;
    HRESULT hr;

    if (!Path)
        return E_INVALIDARG;
    hr = SHStrDupA(Path, &WidePath);
    return FAILED(hr) ? hr : SetPath((PCWSTR)WidePath);
}

HRESULT STDMETHODCALLTYPE CShellLink::GetPath(LPWSTR Path, INT Count, WIN32_FIND_DATAW *FindData, DWORD Flags)
{
    WCHAR Target[MAX_PATH], Short[MAX_PATH];
    DWORD Length;
    HRESULT hr = S_OK;

    if (Path && Count > 0)
        *Path = UNICODE_NULL;
    if (FindData)
        ZeroMemory(FindData, sizeof(*FindData));
    if (!m_Target || !SHGetPathFromIDListW(m_Target, Target))
        Target[0] = UNICODE_NULL;

    if (Target[0] && (FindData || (Flags & SLGP_SHORTPATH)))
    {
        Length = GetShortPathNameW(Target, Short, _countof(Short));
        if (!Length || Length >= _countof(Short))
            Short[0] = UNICODE_NULL;
        if (FindData)
        {
            FindData->dwFileAttributes = m_Header.dwFileAttributes;
            FindData->ftCreationTime = m_Header.ftCreationTime;
            FindData->ftLastAccessTime = m_Header.ftLastAccessTime;
            FindData->ftLastWriteTime = m_Header.ftLastWriteTime;
            FindData->nFileSizeLow = m_Header.nFileSizeLow;
            StringCchCopyW(FindData->cFileName, _countof(FindData->cFileName), PathFindFileNameW(Target));
            if (FAILED(StringCchCopyW(FindData->cAlternateFileName, _countof(FindData->cAlternateFileName),
                                      PathFindFileNameW(Short))))
            {
                FindData->cAlternateFileName[0] = UNICODE_NULL;
            }
        }
        if ((Flags & SLGP_SHORTPATH) && Short[0])
            StringCchCopyW(Target, _countof(Target), Short);
    }
    /* TODO: SLGP_RELATIVEPRIORITY gives the same path as without it */
    if (Flags & SLGP_RAWPATH)
        GetPathBlock(EXP_SZ_LINK_SIG, SLDF_HAS_EXP_SZ, FALSE, Target);

    if (Path && Target[0])
        hr = StringCchCopyW(Path, Count, Target);
    if (FAILED(hr))
        return hr;
    return Target[0] ? S_OK : S_FALSE;
}

HRESULT STDMETHODCALLTYPE CShellLink::GetPath(LPSTR Path, INT Count, WIN32_FIND_DATAA *FindData, DWORD Flags)
{
    WIN32_FIND_DATAW WideData;
    WCHAR WidePath[MAX_PATH];
    HRESULT hr;

    if (Path && Count > 0)
        *Path = ANSI_NULL;
    hr = GetPath(WidePath, _countof(WidePath), FindData ? &WideData : NULL, Flags);
    if (FAILED(hr))
        return hr;
    if (Path && Count > 0)
        SHUnicodeToAnsi(WidePath, Path, Count);
    if (FindData)
    {
        CopyMemory(FindData, &WideData, FIELD_OFFSET(WIN32_FIND_DATAA, cFileName));
        SHUnicodeToAnsi(WideData.cFileName, FindData->cFileName, _countof(FindData->cFileName));
        SHUnicodeToAnsi(WideData.cAlternateFileName, FindData->cAlternateFileName, _countof(FindData->cAlternateFileName));
    }
    return hr;
}

HRESULT STDMETHODCALLTYPE CShellLink::GetIDList(PIDLIST_ABSOLUTE *List)
{
    *List = NULL;
    if (!m_Target)
        return S_FALSE;
    *List = ILClone(m_Target);
    return *List ? S_OK : E_OUTOFMEMORY;
}

HRESULT STDMETHODCALLTYPE CShellLink::SetIDList(PCIDLIST_ABSOLUTE List)
{
    PIDLIST_ABSOLUTE Clone;

    /* Without a target nothing of the link is left */
    if (!List)
    {
        Reset();
        m_Dirty = TRUE;
        return S_OK;
    }
    Clone = ILClone(List);
    if (!Clone)
        return E_OUTOFMEMORY;
    m_Header.dwFlags &= ~SLDF_PREFER_ENVIRONMENT_PATH;
    return SetTarget(Clone);
}

/* The path is the file that the target is described from, by default the link itself. The target stays as it is */
HRESULT STDMETHODCALLTYPE CShellLink::SetRelativePath(LPCWSTR Path, DWORD Reserved)
{
    if (Reserved)
        return E_INVALIDARG;
    return SetField(m_RelativeSource, Path);
}

HRESULT STDMETHODCALLTYPE CShellLink::SetRelativePath(LPCSTR Path, DWORD Reserved)
{
    CComHeapPtr<WCHAR> WidePath;
    HRESULT hr;

    if (Path)
    {
        hr = SHStrDupA(Path, &WidePath);
        if (FAILED(hr))
            return hr;
    }
    return SetRelativePath((PCWSTR)WidePath, Reserved);
}
