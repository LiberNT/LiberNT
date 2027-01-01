/*
 * PROJECT:     LiberNT shell
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The icon and the image of a shell link, its own or those of its target
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

HRESULT STDMETHODCALLTYPE CShellLink::GetIconLocation(LPWSTR Path, INT Count, INT *Index)
{
    WCHAR Expanded[MAX_PATH];

    /* The variables are looked at once, and a path that leads nowhere does not replace the stored one */
    if (!m_IconExpanded)
    {
        m_IconExpanded = TRUE;
        if (GetPathBlock(EXP_SZ_ICON_SIG, SLDF_HAS_EXP_ICON_SZ, TRUE, Expanded) && PathFileExistsW(Expanded) &&
            (!m_IconPath || lstrcmpiW(m_IconPath, Expanded)))
        {
            SetField(m_IconPath, Expanded);
        }
    }
    if (Count > 0)
        StringCchCopyW(Path, Count, m_IconPath ? (PCWSTR)m_IconPath : L"");
    *Index = m_Header.nIconIndex;
    return S_OK;
}

HRESULT STDMETHODCALLTYPE CShellLink::GetIconLocation(LPSTR Path, INT Count, INT *Index)
{
    WCHAR WidePath[MAX_PATH];
    HRESULT hr = GetIconLocation(WidePath, _countof(WidePath), Index);

    if (SUCCEEDED(hr) && Count > 0)
        SHUnicodeToAnsi(WidePath, Path, Count);
    return hr;
}

/* The path is kept as it was given, a block has the form with variables next to it */
HRESULT STDMETHODCALLTYPE CShellLink::SetIconLocation(LPCWSTR Path, INT Index)
{
    WCHAR Variables[MAX_PATH];
    HRESULT hr = S_OK;

    if (Path)
    {
        const BOOL HasVariables = PathUnExpandEnvStringsW(Path, Variables, _countof(Variables));

        hr = SetPathBlock(EXP_SZ_ICON_SIG, SLDF_HAS_EXP_ICON_SZ, HasVariables ? Variables : NULL);
    }
    if (SUCCEEDED(hr))
        hr = SetField(m_IconPath, Path);
    if (FAILED(hr))
        return hr;
    if (m_Header.nIconIndex != Index)
    {
        m_Header.nIconIndex = Index;
        m_Dirty = TRUE;
    }
    return S_OK;
}

HRESULT STDMETHODCALLTYPE CShellLink::SetIconLocation(LPCSTR Path, INT Index)
{
    CComHeapPtr<WCHAR> WidePath;
    HRESULT hr;

    if (Path)
    {
        hr = SHStrDupA(Path, &WidePath);
        if (FAILED(hr))
            return hr;
    }
    return SetIconLocation((PCWSTR)WidePath, Index);
}

/* Decides once whether the icon is the one of the link or the one of its target */
HRESULT CShellLink::ChooseIcon()
{
    WCHAR Path[MAX_PATH], Expanded[MAX_PATH];
    DWORD Length;
    HRESULT hr;

    if (m_IconChosen)
        return S_OK;
    GetIconLocation(Path, _countof(Path), &m_ChosenIconIndex);
    if (Path[0])
    {
        Length = ExpandEnvironmentStringsW(Path, Expanded, _countof(Expanded));
        hr = SHStrDupW(Length && Length <= _countof(Expanded) ? Expanded : Path, &m_ChosenIconPath);
    }
    else
    {
        hr = SHELL_GetUIObjectOfAbsoluteItem(NULL, m_Target, IID_PPV_ARG(IExtractIconW, &m_TargetIcon));
    }
    if (SUCCEEDED(hr))
        m_IconChosen = TRUE;
    return hr;
}

HRESULT STDMETHODCALLTYPE CShellLink::GetIconLocation(UINT Flags, PWSTR File, UINT Count, int *Index, UINT *Result)
{
    HRESULT hr;

    if (Count)
        File[0] = UNICODE_NULL;
    *Result = 0;
    /* The target is asked with this flag. A link that leads to itself ends here */
    if (Flags & GIL_FORSHORTCUT)
        return E_INVALIDARG;
    if (Flags & GIL_DEFAULTICON)
        return S_FALSE;
    hr = ChooseIcon();
    if (FAILED(hr))
        return hr;

    if (m_TargetIcon)
    {
        hr = m_TargetIcon->GetIconLocation(Flags | GIL_FORSHORTCUT, File, Count, Index, Result);
        return FAILED(hr) ? hr : S_OK;
    }
    hr = StringCchCopyW(File, Count, m_ChosenIconPath);
    if (FAILED(hr))
        return hr;
    *Index = m_ChosenIconIndex;
    *Result = GIL_PERINSTANCE;
    return S_OK;
}

HRESULT STDMETHODCALLTYPE CShellLink::GetIconLocation(UINT Flags, PSTR File, UINT Count, int *Index, UINT *Result)
{
    WCHAR WideFile[MAX_PATH];
    HRESULT hr;

    if (Count)
        File[0] = ANSI_NULL;
    hr = GetIconLocation(Flags, WideFile, _countof(WideFile), Index, Result);
    if (SUCCEEDED(hr) && Count)
        SHUnicodeToAnsi(WideFile, File, Count);
    return hr;
}

static HICON ExtractIconOfSize(PCWSTR File, UINT Index, UINT Size)
{
    HICON Icon = NULL;

    if (PrivateExtractIconsW(File, Index, Size, Size, &Icon, NULL, 1, 0) != 1)
        return NULL;
    return Icon;
}

HRESULT STDMETHODCALLTYPE CShellLink::Extract(PCWSTR File, UINT Index, HICON *Large, HICON *Small, UINT Sizes)
{
    HRESULT hr;

    if (Large)
        *Large = NULL;
    if (Small)
        *Small = NULL;
    hr = ChooseIcon();
    if (FAILED(hr))
        return hr;
    if (m_TargetIcon)
        return m_TargetIcon->Extract(File, Index, Large, Small, Sizes);

    if (Large)
        *Large = ExtractIconOfSize(File, Index, LOWORD(Sizes));
    if (Small)
        *Small = ExtractIconOfSize(File, Index, HIWORD(Sizes));
    if ((!Large || *Large) && (!Small || *Small))
        return S_OK;

    /* One of two is none */
    if (Large && *Large)
    {
        DestroyIcon(*Large);
        *Large = NULL;
    }
    if (Small && *Small)
    {
        DestroyIcon(*Small);
        *Small = NULL;
    }
    return S_FALSE;
}

HRESULT STDMETHODCALLTYPE CShellLink::Extract(PCSTR File, UINT Index, HICON *Large, HICON *Small, UINT Sizes)
{
    CComHeapPtr<WCHAR> WideFile;
    HRESULT hr;

    if (File)
    {
        hr = SHStrDupA(File, &WideFile);
        if (FAILED(hr))
            return hr;
    }
    return Extract((PCWSTR)WideFile, Index, Large, Small, Sizes);
}

HRESULT STDMETHODCALLTYPE
CShellLink::GetLocation(LPWSTR Path, DWORD Count, DWORD *Priority, const SIZE *Size, DWORD ColorDepth, DWORD *Flags)
{
    HRESULT hr = E_FAIL;

    m_TargetImage.Release();
    if (m_Target)
        hr = SHELL_GetUIObjectOfAbsoluteItem(NULL, m_Target, IID_PPV_ARG(IExtractImage, &m_TargetImage));
    if (SUCCEEDED(hr))
        return m_TargetImage->GetLocation(Path, Count, Priority, Size, ColorDepth, Flags);

    if (Path && Count)
        *Path = UNICODE_NULL;
    if (Priority)
        *Priority = 0;
    return hr;
}

HRESULT STDMETHODCALLTYPE CShellLink::Extract(HBITMAP *Bitmap)
{
    return m_TargetImage ? m_TargetImage->Extract(Bitmap) : E_FAIL;
}

HRESULT STDMETHODCALLTYPE CShellLink::GetDateStamp(FILETIME *DateStamp)
{
    CComPtr<IExtractImage2> Image;
    HRESULT hr;

    if (!m_TargetImage)
        return E_FAIL;
    hr = m_TargetImage->QueryInterface(IID_PPV_ARG(IExtractImage2, &Image));
    return FAILED(hr) ? hr : Image->GetDateStamp(DateStamp);
}
