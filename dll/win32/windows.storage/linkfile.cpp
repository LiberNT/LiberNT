/*
 * PROJECT:     LiberNT shell
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Create a shell link, load it from a file or a property bag, save it and pass it to other processes
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define ACCESS_MODES (STGM_READ | STGM_WRITE | STGM_READWRITE)

CShellLink::CShellLink() : m_Blocks(NULL)
{
    Reset();
}

CShellLink::~CShellLink()
{
    SHFreeDataBlockList(m_Blocks);
}

/* Forgets everything a link file holds, but not which file that was */
void CShellLink::Reset()
{
    ZeroMemory(&m_Header, sizeof(m_Header));
    m_Header.dwSize = sizeof(m_Header);
    m_Header.clsid = CLSID_ShellLink;
    m_Header.nShowCommand = SW_SHOWNORMAL;
    m_Target.Free();
    m_Location.Clear();
    m_Description.Free();
    m_RelativePath.Free();
    m_WorkingDirectory.Free();
    m_Arguments.Free();
    m_IconPath.Free();
    SHFreeDataBlockList(m_Blocks);
    m_Blocks = NULL;
    m_Mode = STGM_READWRITE;
    m_Dirty = FALSE;
    m_IconExpanded = FALSE;

    m_Properties.Release();
    m_HiddenStorages.Free();
    m_HiddenSize = 0;
    m_PropertiesChanged = FALSE;
    ResetTargetObjects();
}

HRESULT STDMETHODCALLTYPE CShellLink::GetClassID(CLSID *ClassId)
{
    if (!ClassId)
        return E_POINTER;
    *ClassId = CLSID_ShellLink;
    return S_OK;
}

HRESULT STDMETHODCALLTYPE CShellLink::IsDirty()
{
    return m_Dirty ? S_OK : S_FALSE;
}

HRESULT STDMETHODCALLTYPE CShellLink::Load(LPCOLESTR FileName, DWORD Mode)
{
    CComHeapPtr<WCHAR> Name, Previous;
    CComPtr<IStream> Stream;
    HRESULT hr;

    if (!FileName)
        return E_INVALIDARG;
    /* The file has to be read in any case */
    if ((Mode & ACCESS_MODES) == STGM_WRITE)
        Mode = (Mode & ~ACCESS_MODES) | STGM_READWRITE;
    hr = SHStrDupW(FileName, &Name);
    if (FAILED(hr))
        return hr;

    Reset();
    hr = SHCreateStreamOnFileW(FileName, Mode, &Stream);
    if (FAILED(hr))
        return hr;
    /* A relative path does not start at the file that was loaded before */
    Previous.Attach(m_FileName.Detach());
    hr = Load(Stream);
    if (SUCCEEDED(hr) && RefuseOtherLink())
        hr = E_FAIL;
    m_FileName.Attach(SUCCEEDED(hr) ? Name.Detach() : Previous.Detach());
    if (FAILED(hr))
        return hr;
    m_Mode = Mode & ACCESS_MODES;
    return S_OK;
}

/* The file loses what it holds when it is opened, so the new contents are complete before that */
HRESULT CShellLink::WriteFileContents(PCWSTR Name)
{
    const LARGE_INTEGER Start = {};
    const BOOL Existed = PathFileExistsW(Name);
    CComPtr<IStream> Contents, Stream;
    ULARGE_INTEGER Size, Written;
    HRESULT hr;

    UpdateRelativePath(m_RelativeSource ? m_RelativeSource : Name);
    Contents.Attach(SHCreateMemStream(NULL, 0));
    if (!Contents)
        return E_OUTOFMEMORY;
    hr = WriteContents(Contents);
    if (SUCCEEDED(hr))
        hr = Contents->Seek(Start, STREAM_SEEK_CUR, &Size);
    if (SUCCEEDED(hr))
        hr = Contents->Seek(Start, STREAM_SEEK_SET, NULL);
    if (SUCCEEDED(hr))
        hr = SHCreateStreamOnFileW(Name, STGM_CREATE | STGM_WRITE | STGM_SHARE_DENY_WRITE, &Stream);
    if (FAILED(hr))
        return hr;

    hr = Contents->CopyTo(Stream, Size, NULL, &Written);
    if (SUCCEEDED(hr))
        hr = Written.QuadPart == Size.QuadPart ? Stream->Commit(STGC_DEFAULT) : STG_E_MEDIUMFULL;
    Stream.Release();
    m_Dirty = FAILED(hr);
    if (FAILED(hr) && !Existed)
        DeleteFileW(Name);
    return hr;
}

/* No link leads to another one: the file becomes a copy of that, and gets the extension of a link */
HRESULT CShellLink::CopyOtherLink(PCWSTR Other, CComHeapPtr<WCHAR> &Name)
{
    const size_t Stem = PathFindExtensionW(Name) - Name;
    const size_t Size = Stem + _countof(L".lnk");

    if (!Name.Reallocate(Size))
        return E_OUTOFMEMORY;
    StringCchCopyW(Name + Stem, Size - Stem, L".lnk");
    return CopyFileW(Other, Name, FALSE) ? S_OK : E_FAIL;
}

HRESULT STDMETHODCALLTYPE CShellLink::Save(LPCOLESTR FileName, BOOL Remember)
{
    WCHAR Other[MAX_PATH];
    CComHeapPtr<WCHAR> Name;
    BOOL Existed;
    HRESULT hr;

    if (!FileName)
    {
        if (!m_FileName)
            return S_OK;
        FileName = m_FileName;
    }
    if (PathIsRelativeW(FileName))
        return E_INVALIDARG;
    hr = SHStrDupW(FileName, &Name);
    if (FAILED(hr))
        return hr;

    Existed = PathFileExistsW(Name);
    hr = GetOtherLink(Other) ? CopyOtherLink(Other, Name) : WriteFileContents(Name);
    if (FAILED(hr))
        return hr;

    SHChangeNotify(Existed ? SHCNE_UPDATEITEM : SHCNE_CREATE, SHCNF_PATHW, Name, NULL);
    if (Remember)
    {
        m_FileName.Free();
        m_FileName.Attach(Name.Detach());
    }
    return S_OK;
}

HRESULT STDMETHODCALLTYPE CShellLink::SaveCompleted(LPCOLESTR FileName)
{
    return S_OK;
}

HRESULT STDMETHODCALLTYPE CShellLink::GetCurFile(LPOLESTR *FileName)
{
    *FileName = NULL;
    if (!m_FileName)
        return S_FALSE;
    return SHStrDupW(m_FileName, FileName);
}

/* Starts from the one file of a data object */
HRESULT STDMETHODCALLTYPE CShellLink::Initialize(PCIDLIST_ABSOLUTE Folder, IDataObject *Object, HKEY ProgId)
{
    FORMATETC Format = { CF_HDROP, NULL, DVASPECT_CONTENT, -1, TYMED_HGLOBAL };
    CComHeapPtr<WCHAR> Name;
    STGMEDIUM Medium;
    UINT Length;
    HRESULT hr;

    if (m_Target)
        return S_OK;
    if (!Object)
        return E_FAIL;
    hr = Object->GetData(&Format, &Medium);
    if (FAILED(hr))
        return hr;

    hr = E_FAIL;
    Length = DragQueryFileW((HDROP)Medium.hGlobal, 0, NULL, 0);
    if (DragQueryFileW((HDROP)Medium.hGlobal, ~0U, NULL, 0) == 1 && Length)
    {
        if (!Name.Allocate(Length + 1))
            hr = E_OUTOFMEMORY;
        else if (DragQueryFileW((HDROP)Medium.hGlobal, 0, Name, Length + 1))
            hr = Load(Name, STGM_READ);
    }
    ReleaseStgMedium(&Medium);
    return hr;
}

HRESULT STDMETHODCALLTYPE CShellLink::InitNew()
{
    Reset();
    return S_OK;
}

static HRESULT ReadBagFolder(IPropertyBag *Bag, PWSTR Folder)
{
    CComHeapPtr<WCHAR> Path;
    WCHAR Name[MAX_PATH];
    GUID FolderId;
    INT Special;
    HRESULT hr;

    Folder[0] = UNICODE_NULL;
    if (SUCCEEDED(SHPropertyBag_ReadInt(Bag, L"TargetSpecialFolder", &Special)))
        return SHGetFolderPathW(NULL, Special, NULL, SHGFP_TYPE_CURRENT, Folder);
    if (FAILED(SHPropertyBag_ReadStr(Bag, L"TargetKnownFolder", Name, _countof(Name))))
        return S_OK;
    hr = CLSIDFromString(Name, &FolderId);
    if (SUCCEEDED(hr))
        hr = SHGetKnownFolderPath(FolderId, KF_FLAG_DEFAULT, NULL, &Path);
    if (SUCCEEDED(hr))
        hr = StringCchCopyW(Folder, MAX_PATH, Path);
    return hr;
}

/* The target is a folder, a file below that folder, or a path with variables. A path that does not fit is no target */
HRESULT STDMETHODCALLTYPE CShellLink::Load(IPropertyBag *Bag, IErrorLog *ErrorLog)
{
    WCHAR Path[MAX_PATH], Target[MAX_PATH];
    DWORD Length;
    HRESULT hr;

    if (!Bag)
        return E_INVALIDARG;
    Reset();
    hr = ReadBagFolder(Bag, Path);
    if (FAILED(hr))
        return hr;
    if (FAILED(SHPropertyBag_ReadStr(Bag, L"Target", Target, _countof(Target))) || !Target[0])
    {
        if (!Path[0])
            return E_FAIL;
    }
    else if (Path[0])
    {
        if (!PathAppendW(Path, Target))
            return HRESULT_FROM_WIN32(ERROR_FILENAME_EXCED_RANGE);
    }
    else
    {
        Length = ExpandEnvironmentStringsW(Target, Path, _countof(Path));
        if (!Length || Length > _countof(Path))
            return E_FAIL;
    }
    return SetTargetPath(Path);
}

HRESULT STDMETHODCALLTYPE CShellLink::Save(IPropertyBag *Bag, BOOL ClearDirty, BOOL SaveAll)
{
    return E_NOTIMPL;
}

/* A link is passed on by value, as the stream it would be saved to */
HRESULT STDMETHODCALLTYPE
CShellLink::GetUnmarshalClass(REFIID Interface, void *Object, DWORD Context, void *Reserved, DWORD Flags, CLSID *ClassId)
{
    *ClassId = CLSID_ShellLink;
    return S_OK;
}

HRESULT STDMETHODCALLTYPE
CShellLink::GetMarshalSizeMax(REFIID Interface, void *Object, DWORD Context, void *Reserved, DWORD Flags, DWORD *Size)
{
    ULARGE_INTEGER StreamSize;
    HRESULT hr = GetSizeMax(&StreamSize);

    *Size = SUCCEEDED(hr) ? StreamSize.LowPart : 0;
    return hr;
}

HRESULT STDMETHODCALLTYPE
CShellLink::MarshalInterface(IStream *Stream, REFIID Interface, void *Object, DWORD Context, void *Reserved, DWORD Flags)
{
    /* TODO: the name of the link file is not passed on */
    return Save(Stream, FALSE);
}

HRESULT STDMETHODCALLTYPE CShellLink::UnmarshalInterface(IStream *Stream, REFIID Interface, void **Object)
{
    HRESULT hr;

    *Object = NULL;
    hr = Load(Stream);
    return FAILED(hr) ? hr : QueryInterface(Interface, Object);
}

HRESULT STDMETHODCALLTYPE CShellLink::ReleaseMarshalData(IStream *Stream)
{
    CComPtr<IPersistStream> Skipped;

    if (SUCCEEDED(ShellObjectCreator<CShellLink>(IID_PPV_ARG(IPersistStream, &Skipped))))
        Skipped->Load(Stream);
    return S_OK;
}

HRESULT STDMETHODCALLTYPE CShellLink::DisconnectObject(DWORD Reserved)
{
    return S_OK;
}

HRESULT WINAPI IShellLink_ConstructFromPath(WCHAR *Path, REFIID Interface, LPVOID *Object)
{
    CComPtr<IPersistFile> File;
    HRESULT hr;

    *Object = NULL;
    hr = CShellLink::_CreatorClass::CreateInstance(NULL, IID_PPV_ARG(IPersistFile, &File));
    if (SUCCEEDED(hr))
        hr = File->Load(Path, STGM_READ);
    return FAILED(hr) ? hr : File->QueryInterface(Interface, Object);
}

HRESULT WINAPI IShellLink_ConstructFromFile(IShellFolder *Folder, LPCITEMIDLIST Item, REFIID Interface, LPVOID *Object)
{
    WCHAR Path[MAX_PATH];

    *Object = NULL;
    if (!ILGetDisplayNameExW(Folder, Item, Path, ILGDN_FORPARSING))
        return E_FAIL;
    return IShellLink_ConstructFromPath(Path, Interface, Object);
}
