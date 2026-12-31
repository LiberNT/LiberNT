/*
 * PROJECT:     shell32
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     IEnumFORMATETC, IDataObject implementation
 * COPYRIGHT:   Copyright 1998, 1999 <juergen.schmied@metronet.de>
 *              Copyright 2019 Mark Jansen (mark.jansen@reactos.org)
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define MAX_FORMATS 36
/* A block of this size is not copied for every caller */
#define SHARED_BLOCK_SIZE 0x400
#define DVASPECT_SHORTNAME 2

static CLIPFORMAT s_ListFormat, s_NameFormatA, s_NameFormatW, s_ContentsFormat, s_DescriptorFormat;

static HGLOBAL CreateBlock(const void *Data, SIZE_T Size)
{
    /* The handle of a fixed block is its address, and extensions of the shell use it as that */
    HGLOBAL Block = GlobalAlloc(GPTR, Size);

    if (Block)
        CopyMemory(Block, Data, Size);
    return Block;
}

static HGLOBAL CopyBlock(HGLOBAL Source)
{
    HGLOBAL Block = NULL;
    const void *Data = GlobalLock(Source);

    if (Data)
    {
        Block = CreateBlock(Data, GlobalSize(Source));
        GlobalUnlock(Source);
    }
    return Block;
}

static HGLOBAL CreateItemListArray(PCIDLIST_ABSOLUTE Folder, UINT Count, PCUIDLIST_RELATIVE_ARRAY Items)
{
    const SIZE_T Header = FIELD_OFFSET(CIDA, aoffset) + (Count + (SIZE_T)1) * sizeof(UINT);
    SIZE_T Size = Header + ILGetSize(Folder), Offset = Header;
    CIDA *Array;

    for (UINT i = 0; i < Count; i++)
        Size += ILGetSize(Items[i]);
    if (Size > MAXDWORD)
        return NULL;
    Array = (CIDA *)GlobalAlloc(GPTR, Size);
    if (!Array)
        return NULL;
    Array->cidl = Count;
    /* The folder is only named together with items */
    for (UINT i = 0; i <= Count && Count; i++)
    {
        PCUIDLIST_RELATIVE List = i ? Items[i - 1] : Folder;

        Array->aoffset[i] = (UINT)Offset;
        CopyMemory((BYTE *)Array + Offset, List, ILGetSize(List));
        Offset += ILGetSize(List);
    }
    return Array;
}

static HRESULT GetItemAttributes(PCIDLIST_ABSOLUTE Folder, PCUIDLIST_RELATIVE Item, SFGAOF *Attributes)
{
    CComHeapPtr<ITEMIDLIST> List(ILCombine(Folder, Item));
    CComPtr<IShellFolder> Parent;
    PCUITEMID_CHILD Child;
    HRESULT hr;

    if (!List)
        return E_OUTOFMEMORY;
    if (ILIsEmpty(List))
    {
        *Attributes &= SFGAO_FOLDER | SFGAO_FILESYSTEM;
        return S_OK;
    }
    hr = SHBindToParent(List, IID_PPV_ARG(IShellFolder, &Parent), &Child);
    return SUCCEEDED(hr) ? Parent->GetAttributesOf(1, &Child, Attributes) : hr;
}

static HRESULT AreItemsFiles(PCIDLIST_ABSOLUTE Folder, UINT Count, PCUIDLIST_RELATIVE_ARRAY Items, BOOL *Files)
{
    *Files = Count != 0;
    for (UINT i = 0; i < Count && *Files; i++)
    {
        SFGAOF Attributes = SFGAO_FILESYSTEM;
        HRESULT hr = GetItemAttributes(Folder, Items[i], &Attributes);

        if (FAILED(hr))
        {
            *Files = FALSE;
            return hr;
        }
        *Files = (Attributes & SFGAO_FILESYSTEM) != 0;
    }
    return S_OK;
}

class CFormatEnumerator :
    public CComObjectRootEx<CComMultiThreadModelNoCS>,
    public IEnumFORMATETC
{
    CComHeapPtr<FORMATETC> m_Formats;
    UINT m_Count = 0, m_Next = 0;

public:
    HRESULT Initialize(UINT Count, const FORMATETC *Formats)
    {
        if (!m_Formats.Allocate(Count))
            return E_OUTOFMEMORY;
        if (Count)
            CopyMemory(m_Formats, Formats, Count * sizeof(*Formats));
        m_Count = Count;
        return S_OK;
    }

    STDMETHODIMP Next(ULONG Count, FORMATETC *Formats, ULONG *Fetched) override
    {
        const ULONG Found = min(Count, m_Count - m_Next);

        if (!Formats)
            return E_INVALIDARG;
        CopyMemory(Formats, m_Formats + m_Next, Found * sizeof(*Formats));
        m_Next += Found;
        if (Fetched)
            *Fetched = Found;
        return Found == Count ? S_OK : S_FALSE;
    }

    STDMETHODIMP Skip(ULONG Count) override
    {
        const ULONG Left = m_Count - m_Next;

        m_Next += min(Count, Left);
        return Count <= Left ? S_OK : S_FALSE;
    }

    STDMETHODIMP Reset() override
    {
        m_Next = 0;
        return S_OK;
    }

    /* The copy starts at the first format */
    STDMETHODIMP Clone(IEnumFORMATETC **Copy) override
    {
        return Copy ? SHCreateStdEnumFmtEtc(m_Count, m_Formats, Copy) : E_INVALIDARG;
    }

    BEGIN_COM_MAP(CFormatEnumerator)
        COM_INTERFACE_ENTRY_IID(IID_IEnumFORMATETC, IEnumFORMATETC)
    END_COM_MAP()
};

/* Data that the object and those who got it use together */
class CSharedMedium :
    public CComObjectRootEx<CComMultiThreadModelNoCS>,
    public IUnknown
{
    STGMEDIUM m_Medium = {};

public:
    ~CSharedMedium()
    {
        ReleaseStgMedium(&m_Medium);
    }

    HRESULT Initialize(const STGMEDIUM *Medium)
    {
        m_Medium = *Medium;
        return S_OK;
    }

    BEGIN_COM_MAP(CSharedMedium)
        COM_INTERFACE_ENTRY_IID(IID_IUnknown, IUnknown)
    END_COM_MAP()
};

/* TODO: IDataObjectWithSelection and IDataObjectWithSafeFlush */
class CItemData :
    public CComObjectRootEx<CComMultiThreadModelNoCS>,
    public IDataObject,
    public IAsyncOperation
{
    struct
    {
        FORMATETC Format;
        STGMEDIUM Medium;
    }
    m_Data[MAX_FORMATS];
    UINT m_Count = 0;
    CComPtr<IDataObject> m_Inner;
    CComPtr<IUnknown> m_Thread;
    BOOL m_Async = FALSE, m_Busy = FALSE, m_Announced = FALSE;

    static HRESULT CopyStream(IStream *Source, IStream **Copy)
    {
        const LARGE_INTEGER Start = {};
        CComPtr<IStream> Stream;
        STATSTG Info;
        HRESULT hr = CreateStreamOnHGlobal(NULL, TRUE, &Stream);

        if (FAILED(hr))
            return hr;
        if (FAILED(Source->Stat(&Info, STATFLAG_NONAME)))
            return E_OUTOFMEMORY;
        Source->Seek(Start, STREAM_SEEK_SET, NULL);
        hr = Source->CopyTo(Stream, Info.cbSize, NULL, NULL);
        Stream->Seek(Start, STREAM_SEEK_SET, NULL);
        if (SUCCEEDED(hr))
            *Copy = Stream.Detach();
        return hr;
    }

    static HRESULT GetMedium(STGMEDIUM *Stored, STGMEDIUM *Medium)
    {
        Medium->tymed = Stored->tymed;
        if (Stored->tymed == TYMED_ISTREAM)
        {
            HRESULT hr = CopyStream(Stored->pstm, &Medium->pstm);

            if (SUCCEEDED(hr) && Stored->pUnkForRelease)
            {
                Medium->pUnkForRelease = Stored->pUnkForRelease;
                Medium->pUnkForRelease->AddRef();
            }
            return hr;
        }
        if (Stored->tymed == TYMED_HGLOBAL && !Stored->pUnkForRelease && GlobalSize(Stored->hGlobal) < SHARED_BLOCK_SIZE)
        {
            Medium->hGlobal = CopyBlock(Stored->hGlobal);
            return Medium->hGlobal ? S_OK : E_OUTOFMEMORY;
        }
        if (!Stored->pUnkForRelease)
        {
            HRESULT hr = ShellObjectCreatorInit<CSharedMedium>(Stored, IID_PPV_ARG(IUnknown, &Stored->pUnkForRelease));

            if (FAILED(hr))
                return hr;
        }
        *Medium = *Stored;
        Medium->pUnkForRelease->AddRef();
        return S_OK;
    }

protected:
    /* Puts the formats that the object makes on request into the list of its formats */
    virtual void AnnounceFormats()
    {
    }

public:
    ~CItemData()
    {
        for (UINT i = 0; i < m_Count; i++)
            ReleaseStgMedium(&m_Data[i].Medium);
    }

    HRESULT Initialize(PCIDLIST_ABSOLUTE Folder, UINT Count, PCUIDLIST_RELATIVE_ARRAY Items, IDataObject *Inner)
    {
        FORMATETC Format = { 0, NULL, DVASPECT_CONTENT, -1, TYMED_HGLOBAL };
        STGMEDIUM Medium = { TYMED_HGLOBAL };
        HRESULT hr;

        if (!s_DescriptorFormat)
        {
            s_ListFormat = (CLIPFORMAT)RegisterClipboardFormatW(CFSTR_SHELLIDLISTW);
            s_NameFormatA = (CLIPFORMAT)RegisterClipboardFormatA(CFSTR_FILENAMEA);
            s_NameFormatW = (CLIPFORMAT)RegisterClipboardFormatW(CFSTR_FILENAMEW);
            s_ContentsFormat = (CLIPFORMAT)RegisterClipboardFormatW(CFSTR_FILECONTENTSW);
            s_DescriptorFormat = (CLIPFORMAT)RegisterClipboardFormatW(CFSTR_FILEDESCRIPTORW);
        }
        m_Inner = Inner;
        SHGetThreadRef(&m_Thread);
        m_Async = m_Thread != NULL;
        if (!Folder)
            return S_OK;
        Format.cfFormat = s_ListFormat;
        Medium.hGlobal = CreateItemListArray(Folder, Count, Items);
        if (!Medium.hGlobal)
            return E_OUTOFMEMORY;
        hr = CItemData::SetData(&Format, &Medium, TRUE);
        if (FAILED(hr))
            ReleaseStgMedium(&Medium);
        return hr;
    }

    STDMETHODIMP GetData(FORMATETC *Format, STGMEDIUM *Medium) override
    {
        Medium->hGlobal = NULL;
        Medium->pUnkForRelease = NULL;
        for (UINT i = 0; i < m_Count; i++)
        {
            const FORMATETC &Stored = m_Data[i].Format;

            if (Stored.cfFormat == Format->cfFormat && Stored.dwAspect == Format->dwAspect && (Stored.tymed & Format->tymed) &&
                m_Data[i].Medium.hGlobal)
            {
                return GetMedium(&m_Data[i].Medium, Medium);
            }
        }
        return m_Inner ? m_Inner->GetData(Format, Medium) : DV_E_FORMATETC;
    }

    STDMETHODIMP GetDataHere(FORMATETC *Format, STGMEDIUM *Medium) override
    {
        return m_Inner ? m_Inner->GetDataHere(Format, Medium) : E_NOTIMPL;
    }

    STDMETHODIMP QueryGetData(FORMATETC *Format) override
    {
        for (UINT i = 0; i < m_Count; i++)
        {
            const FORMATETC &Stored = m_Data[i].Format;

            if (Stored.cfFormat == Format->cfFormat && Stored.dwAspect == Format->dwAspect && (Stored.tymed & Format->tymed))
                return S_OK;
        }
        return m_Inner ? m_Inner->QueryGetData(Format) : S_FALSE;
    }

    STDMETHODIMP GetCanonicalFormatEtc(FORMATETC *Format, FORMATETC *Canonical) override
    {
        *Canonical = *Format;
        Canonical->ptd = NULL;
        return DATA_S_SAMEFORMATETC;
    }

    STDMETHODIMP SetData(FORMATETC *Format, STGMEDIUM *Medium, BOOL Release) override
    {
        const BOOL Kept = Medium->tymed == TYMED_HGLOBAL || Medium->tymed == TYMED_ISTREAM ||
                          (Medium->tymed == TYMED_GDI && Format->cfFormat == CF_BITMAP);

        if (!Release)
            return m_Inner ? m_Inner->SetData(Format, Medium, FALSE) : E_NOTIMPL;
        for (UINT i = 0; i < m_Count; i++)
        {
            const FORMATETC &Stored = m_Data[i].Format;

            if (Stored.cfFormat != Format->cfFormat || Stored.dwAspect != Format->dwAspect || Stored.tymed != Format->tymed)
                continue;
            if (Medium->hGlobal && Medium->hGlobal != m_Data[i].Medium.hGlobal)
            {
                ReleaseStgMedium(&m_Data[i].Medium);
                m_Data[i].Medium = *Medium;
            }
            return S_OK;
        }
        if (m_Inner && SUCCEEDED(m_Inner->SetData(Format, Medium, TRUE)))
            return S_OK;
        if (!Kept || m_Count == MAX_FORMATS)
            return E_OUTOFMEMORY;
        m_Data[m_Count].Format = *Format;
        m_Data[m_Count++].Medium = *Medium;
        return S_OK;
    }

    /* The direction does not matter */
    STDMETHODIMP EnumFormatEtc(DWORD, IEnumFORMATETC **Enumerator) override
    {
        CSimpleArray<FORMATETC> Formats;
        CComPtr<IEnumFORMATETC> Inner;
        FORMATETC Format;
        int InnerCount;

        *Enumerator = NULL;
        if (!m_Announced)
        {
            m_Announced = TRUE;
            AnnounceFormats();
        }
        if (m_Inner && SUCCEEDED(m_Inner->EnumFormatEtc(DATADIR_GET, &Inner)))
        {
            while (Inner->Next(1, &Format, NULL) == S_OK)
            {
                CoTaskMemFree(Format.ptd);
                Format.ptd = NULL;
                if (!Formats.Add(Format))
                    return E_OUTOFMEMORY;
            }
        }
        InnerCount = Formats.GetSize();
        for (UINT i = 0; i < m_Count; i++)
        {
            int Same = 0;

            while (Same < InnerCount && Formats[Same].cfFormat != m_Data[i].Format.cfFormat)
                Same++;
            if (Same == InnerCount && !Formats.Add(m_Data[i].Format))
                return E_OUTOFMEMORY;
        }
        return SHCreateStdEnumFmtEtc(Formats.GetSize(), Formats.GetData(), Enumerator);
    }

    STDMETHODIMP DAdvise(FORMATETC *, DWORD, IAdviseSink *, DWORD *) override
    {
        return OLE_E_ADVISENOTSUPPORTED;
    }

    STDMETHODIMP DUnadvise(DWORD) override
    {
        return OLE_E_ADVISENOTSUPPORTED;
    }

    STDMETHODIMP EnumDAdvise(IEnumSTATDATA **) override
    {
        return OLE_E_ADVISENOTSUPPORTED;
    }

    STDMETHODIMP SetAsyncMode(BOOL Async) override
    {
        m_Async = Async;
        return S_OK;
    }

    STDMETHODIMP GetAsyncMode(BOOL *Async) override
    {
        /* FIXME: TRUE without a reference to the thread, as the folder view asks for it and has none */
        *Async = m_Async;
        return S_OK;
    }

    STDMETHODIMP StartOperation(IBindCtx *) override
    {
        m_Busy = TRUE;
        return S_OK;
    }

    STDMETHODIMP InOperation(BOOL *Busy) override
    {
        *Busy = m_Busy;
        return S_OK;
    }

    STDMETHODIMP EndOperation(HRESULT, IBindCtx *, DWORD) override
    {
        m_Busy = FALSE;
        return S_OK;
    }

    BEGIN_COM_MAP(CItemData)
        COM_INTERFACE_ENTRY_IID(IID_IDataObject, IDataObject)
        COM_INTERFACE_ENTRY_IID(IID_IAsyncOperation, IAsyncOperation)
    END_COM_MAP()
};

/* TODO: the formats Net Resource and File Attributes Array */
/* TODO: delete the items when Paste Succeeded says that they were moved */
class CFileData : public CItemData
{
    enum { UNKNOWN, FILES, FOLDERS } m_Kind = UNKNOWN;

    HRESULT HasFolder(BOOL *Folder)
    {
        if (m_Kind == UNKNOWN)
        {
            CDataObjectHIDA List(this);
            SFGAOF All = 0;

            if (FAILED(List.hr()))
                return List.hr();
            if (!List->cidl)
                return E_INVALIDARG;
            for (UINT i = 0; i < List->cidl; i++)
            {
                SFGAOF Attributes = SFGAO_FOLDER;
                HRESULT hr = GetItemAttributes(HIDA_GetPIDLFolder(List), HIDA_GetPIDLItem(List, i), &Attributes);

                if (FAILED(hr))
                    return hr;
                All |= Attributes;
            }
            m_Kind = All & SFGAO_FOLDER ? FOLDERS : FILES;
        }
        *Folder = m_Kind == FOLDERS;
        return S_OK;
    }

    HRESULT CreateDrop(BOOL Short, HGLOBAL *Block)
    {
        CDataObjectHIDA List(this);
        CComHeapPtr<WCHAR> Paths;
        SIZE_T Length = 0;
        DROPFILES *Drop;

        if (FAILED(List.hr()))
            return List.hr();
        if (!Paths.Allocate((SIZE_T)List->cidl * MAX_PATH + 1))
            return E_OUTOFMEMORY;
        for (UINT i = 0; i < List->cidl; i++)
        {
            CComHeapPtr<ITEMIDLIST> Item(ILCombine(HIDA_GetPIDLFolder(List), HIDA_GetPIDLItem(List, i)));

            if (!Item)
                return E_OUTOFMEMORY;
            /* The desktop itself has no name here */
            if (ILIsEmpty(Item))
                return DV_E_CLIPFORMAT;
            if (!SHGetPathFromIDListW(Item, Paths + Length))
                return E_FAIL;
            if (Short)
                GetShortPathNameW(Paths + Length, Paths + Length, MAX_PATH);
            Length += wcslen(Paths + Length) + 1;
        }
        Paths[Length++] = UNICODE_NULL;
        Drop = (DROPFILES *)GlobalAlloc(GPTR, sizeof(*Drop) + Length * sizeof(WCHAR));
        if (!Drop)
            return E_OUTOFMEMORY;
        Drop->pFiles = sizeof(*Drop);
        Drop->fWide = TRUE;
        CopyMemory(Drop + 1, Paths, Length * sizeof(WCHAR));
        *Block = Drop;
        return S_OK;
    }

    HRESULT GetDrop(DWORD Aspect, STGMEDIUM *Medium)
    {
        FORMATETC Format = { CF_HDROP, NULL, Aspect, -1, TYMED_HGLOBAL };
        STGMEDIUM Drop = {};
        HRESULT hr = CItemData::GetData(&Format, &Drop);
        const BOOL Created = FAILED(hr);

        if (Created)
        {
            Drop.tymed = TYMED_HGLOBAL;
            Drop.pUnkForRelease = NULL;
            hr = CreateDrop(Aspect == DVASPECT_SHORTNAME, &Drop.hGlobal);
            if (FAILED(hr))
                return hr;
        }
        Medium->tymed = TYMED_HGLOBAL;
        Medium->hGlobal = CopyBlock(Drop.hGlobal);
        if (!Created || FAILED(CItemData::SetData(&Format, &Drop, TRUE)))
            ReleaseStgMedium(&Drop);
        return Medium->hGlobal ? S_OK : E_OUTOFMEMORY;
    }

    HRESULT GetFirstName(BOOL Ansi, DWORD Aspect, STGMEDIUM *Medium)
    {
        STGMEDIUM Drop = {};
        WCHAR Path[MAX_PATH];
        CHAR Narrow[2 * MAX_PATH];
        UINT Length;
        HRESULT hr = GetDrop(Ansi ? DVASPECT_SHORTNAME : Aspect, &Drop);

        if (FAILED(hr))
            return hr;
        Length = DragQueryFileW((HDROP)Drop.hGlobal, 0, Path, _countof(Path));
        ReleaseStgMedium(&Drop);
        if (!Length)
            return E_UNEXPECTED;
        Medium->tymed = TYMED_HGLOBAL;
        if (Ansi)
        {
            Length = WideCharToMultiByte(CP_ACP, 0, Path, -1, Narrow, _countof(Narrow), NULL, NULL);
            Medium->hGlobal = CreateBlock(Narrow, Length);
        }
        else
        {
            Medium->hGlobal = CreateBlock(Path, (Length + 1) * sizeof(WCHAR));
        }
        return Medium->hGlobal ? S_OK : E_OUTOFMEMORY;
    }

    HRESULT GetDescriptors(FORMATETC *Format, STGMEDIUM *Medium)
    {
        FORMATETC Own = { s_DescriptorFormat, NULL, DVASPECT_CONTENT, -1, TYMED_HGLOBAL };
        FILEGROUPDESCRIPTORW *Group;
        STGMEDIUM Drop = {};
        BOOL Folder;
        UINT Count;
        HRESULT hr = CItemData::GetData(Format, Medium);

        if (SUCCEEDED(hr))
            return hr;
        hr = HasFolder(&Folder);
        if (SUCCEEDED(hr) && Folder)
            hr = HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
        if (SUCCEEDED(hr))
            hr = GetDrop(DVASPECT_CONTENT, &Drop);
        if (FAILED(hr))
            return hr;
        Count = DragQueryFileW((HDROP)Drop.hGlobal, MAXDWORD, NULL, 0);
        Group = (FILEGROUPDESCRIPTORW *)GlobalAlloc(GPTR, FIELD_OFFSET(FILEGROUPDESCRIPTORW, fgd) + (SIZE_T)Count * sizeof(FILEDESCRIPTORW));
        if (Group)
            Group->cItems = Count;
        for (UINT i = 0; i < Count && Group; i++)
        {
            FILEDESCRIPTORW &File = Group->fgd[i];
            WIN32_FILE_ATTRIBUTE_DATA Data = {};
            WCHAR Path[MAX_PATH] = L"";

            DragQueryFileW((HDROP)Drop.hGlobal, i, Path, _countof(Path));
            if (!GetFileAttributesExW(Path, GetFileExInfoStandard, &Data))
                ZeroMemory(&Data, sizeof(Data));
            File.dwFlags = FD_ATTRIBUTES | FD_CREATETIME | FD_WRITESTIME | FD_FILESIZE | FD_UNICODE;
            File.dwFileAttributes = Data.dwFileAttributes;
            File.ftCreationTime = Data.ftCreationTime;
            File.ftLastWriteTime = Data.ftLastWriteTime;
            File.nFileSizeHigh = Data.nFileSizeHigh;
            File.nFileSizeLow = Data.nFileSizeLow;
            StringCchCopyW(File.cFileName, _countof(File.cFileName), PathFindFileNameW(Path));
        }
        ReleaseStgMedium(&Drop);
        if (!Group)
            return E_OUTOFMEMORY;
        Medium->tymed = TYMED_HGLOBAL;
        Medium->hGlobal = Group;
        Medium->pUnkForRelease = NULL;
        return SUCCEEDED(CItemData::SetData(&Own, Medium, TRUE)) ? CItemData::GetData(&Own, Medium) : S_OK;
    }

    HRESULT GetContents(LONG Index, STGMEDIUM *Medium)
    {
        CDataObjectHIDA List(this);
        CComHeapPtr<ITEMIDLIST> Item;
        WCHAR Path[MAX_PATH];
        HRESULT hr;

        if (FAILED(List.hr()))
            return List.hr();
        if ((UINT)Index >= List->cidl)
            return DV_E_LINDEX;
        if (ILIsEmpty(HIDA_GetPIDLItem(List, Index)))
            return E_INVALIDARG;
        Item.Attach(ILCombine(HIDA_GetPIDLFolder(List), HIDA_GetPIDLItem(List, Index)));
        if (!Item)
            return E_OUTOFMEMORY;
        if (!SHGetPathFromIDListW(Item, Path))
            return E_NOINTERFACE;
        if (PathIsDirectoryW(Path))
            return E_FAIL;
        hr = SHCreateStreamOnFileEx(Path, STGM_READ | STGM_SHARE_DENY_NONE, 0, FALSE, NULL, &Medium->pstm);
        if (SUCCEEDED(hr))
            Medium->tymed = TYMED_ISTREAM;
        return hr;
    }

protected:
    void AnnounceFormats() override
    {
        const CLIPFORMAT Names[] = { CF_HDROP, s_NameFormatA, s_ContentsFormat, s_NameFormatW, s_DescriptorFormat };

        for (UINT i = 0; i < _countof(Names); i++)
        {
            const DWORD Kind = Names[i] == s_ContentsFormat ? TYMED_ISTREAM : TYMED_HGLOBAL;
            FORMATETC Format = { Names[i], NULL, DVASPECT_CONTENT, -1, Kind };
            STGMEDIUM Nothing = { Kind };

            if (QueryGetData(&Format) == S_OK)
                CItemData::SetData(&Format, &Nothing, TRUE);
        }
    }

public:
    STDMETHODIMP GetData(FORMATETC *Format, STGMEDIUM *Medium) override
    {
        ZeroMemory(Medium, sizeof(*Medium));
        if (Format->tymed & TYMED_HGLOBAL)
        {
            if (Format->cfFormat == CF_HDROP)
                return GetDrop(Format->dwAspect, Medium);
            if (Format->cfFormat == s_NameFormatA || Format->cfFormat == s_NameFormatW)
                return GetFirstName(Format->cfFormat == s_NameFormatA, Format->dwAspect, Medium);
            if (Format->cfFormat == s_DescriptorFormat)
                return GetDescriptors(Format, Medium);
        }
        if ((Format->tymed & TYMED_ISTREAM) && Format->cfFormat == s_ContentsFormat)
            return GetContents(Format->lindex, Medium);
        return CItemData::GetData(Format, Medium);
    }

    STDMETHODIMP QueryGetData(FORMATETC *Format) override
    {
        const CLIPFORMAT Name = Format->cfFormat;

        if ((Format->tymed & TYMED_HGLOBAL) && (Name == CF_HDROP || Name == s_NameFormatA || Name == s_NameFormatW))
            return S_OK;
        if (((Format->tymed & TYMED_HGLOBAL) && Name == s_DescriptorFormat) ||
            ((Format->tymed & TYMED_ISTREAM) && Name == s_ContentsFormat))
        {
            BOOL Folder;
            HRESULT hr = HasFolder(&Folder);

            if (FAILED(hr) || !Folder)
                return hr;
        }
        return CItemData::QueryGetData(Format);
    }
};

static HRESULT CreateItemData(BOOL Files, PCIDLIST_ABSOLUTE Folder, UINT Count, PCUIDLIST_RELATIVE_ARRAY Items, IDataObject *Inner,
                              REFIID Id, void **Object)
{
    return Files ? ShellObjectCreatorInit<CFileData>(Folder, Count, Items, Inner, Id, Object)
                 : ShellObjectCreatorInit<CItemData>(Folder, Count, Items, Inner, Id, Object);
}

/* The data object that a folder gives for its items: virtual ones can only be linked to */
HRESULT IDataObject_Constructor(HWND, PCIDLIST_ABSOLUTE Folder, PCUIDLIST_RELATIVE_ARRAY Items, UINT Count, BOOL Extended,
                                IDataObject **Object)
{
    static const ITEMIDLIST Desktop = {};
    DWORD Effect = DROPEFFECT_LINK;
    CComPtr<IDataObject> Data;
    BOOL Files = FALSE;
    HRESULT hr;

    if (!Object)
        return E_INVALIDARG;
    if (!Folder)
        Folder = &Desktop;
    if (Extended)
        AreItemsFiles(Folder, Count, Items, &Files);
    hr = CreateItemData(Files, Folder, Count, Items, NULL, IID_PPV_ARG(IDataObject, &Data));
    if (SUCCEEDED(hr) && Extended && Count && !Files)
        hr = DataObject_SetData(Data, (CLIPFORMAT)RegisterClipboardFormatW(CFSTR_PREFERREDDROPEFFECTW), &Effect, sizeof(Effect));
    if (SUCCEEDED(hr))
        *Object = Data.Detach();
    return hr;
}

EXTERN_C HRESULT WINAPI SHCreateStdEnumFmtEtc(UINT Count, const FORMATETC *Formats, IEnumFORMATETC **Enumerator)
{
    return ShellObjectCreatorInit<CFormatEnumerator>(Count, Formats, IID_PPV_ARG(IEnumFORMATETC, Enumerator));
}

EXTERN_C HRESULT WINAPI SHCreateDataObject(PCIDLIST_ABSOLUTE Folder, UINT Count, PCUITEMID_CHILD_ARRAY Items, IDataObject *Inner,
                                           REFIID Id, void **Object)
{
    CComPtr<IShellFolder> Parent;
    BOOL Files = FALSE;
    HRESULT hr;

    *Object = NULL;
    if (Folder && Count)
    {
        hr = SHBindToObject(NULL, Folder, NULL, IID_PPV_ARG(IShellFolder, &Parent));
        if (SUCCEEDED(hr))
            hr = AreItemsFiles(Folder, Count, Items, &Files);
        else if (hr == E_INVALIDARG)
            hr = S_OK;
        if (FAILED(hr))
            return hr;
    }
    return CreateItemData(Files, Folder, Count, Items, Inner, Id, Object);
}

EXTERN_C HRESULT WINAPI SHCreateFileDataObject(PCIDLIST_ABSOLUTE Folder, UINT Count, PCUITEMID_CHILD_ARRAY Items, IDataObject *Inner,
                                               IDataObject **Object)
{
    return CreateItemData(TRUE, Folder, Count, Items, Inner, IID_PPV_ARG(IDataObject, Object));
}

EXTERN_C HRESULT WINAPI CIDLData_CreateFromIDArray(PCIDLIST_ABSOLUTE Folder, UINT Count, PCUIDLIST_RELATIVE_ARRAY Items,
                                                   IDataObject **Object)
{
    return SHCreateDataObject(Folder, Count, Items, NULL, IID_PPV_ARG(IDataObject, Object));
}
