/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A shell folder that lists its items when the test says so
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include <windows.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <new>
#include "heldfolder.h"

static LONG s_Objects;

static void WaitForTest()
{
    HANDLE Go = OpenEventW(SYNCHRONIZE, FALSE, HELD_FOLDER_GO), Asked, Section;

    if (!Go)
        return;
    Section = OpenFileMappingW(FILE_MAP_WRITE, FALSE, HELD_FOLDER_SECTION);
    if (Section)
    {
        HELD_FOLDER_DATA *Data = static_cast<HELD_FOLDER_DATA *>(MapViewOfFile(Section, FILE_MAP_WRITE, 0, 0, sizeof(*Data)));

        if (Data)
        {
            Data->Thread = GetCurrentThreadId();
            UnmapViewOfFile(Data);
        }
        CloseHandle(Section);
    }
    Asked = OpenEventW(EVENT_MODIFY_STATE, FALSE, HELD_FOLDER_ASKED);
    if (Asked)
    {
        SetEvent(Asked);
        CloseHandle(Asked);
    }
    WaitForSingleObject(Go, INFINITE);
    CloseHandle(Go);
}

class CHeldFolder final : public IShellFolder2, public IPersistFolder2
{
public:
    CHeldFolder() : m_Refs(1), m_Folder(NULL), m_Pidl(NULL) { InterlockedIncrement(&s_Objects); }

    STDMETHODIMP QueryInterface(REFIID riid, void **ppv) override
    {
        if (IsEqualIID(riid, IID_IUnknown) || IsEqualIID(riid, IID_IShellFolder) || IsEqualIID(riid, IID_IShellFolder2))
            *ppv = static_cast<IShellFolder2 *>(this);
        else if (IsEqualIID(riid, IID_IPersist) || IsEqualIID(riid, IID_IPersistFolder) || IsEqualIID(riid, IID_IPersistFolder2))
            *ppv = static_cast<IPersistFolder2 *>(this);
        else
        {
            *ppv = NULL;
            return E_NOINTERFACE;
        }
        AddRef();
        return S_OK;
    }
    STDMETHODIMP_(ULONG) AddRef() override { return InterlockedIncrement(&m_Refs); }
    STDMETHODIMP_(ULONG) Release() override
    {
        LONG Refs = InterlockedDecrement(&m_Refs);

        if (!Refs)
            delete this;
        return Refs;
    }

    STDMETHODIMP GetClassID(CLSID *Class) override { return CLSIDFromString(HELD_FOLDER_CLSID, Class); }
    STDMETHODIMP Initialize(PCIDLIST_ABSOLUTE Pidl) override
    {
        ILFree(m_Pidl);
        m_Pidl = ILClone(Pidl);
        return m_Pidl ? S_OK : E_OUTOFMEMORY;
    }
    /* the shell asks a folder for its columns before it calls Initialize */
    HRESULT Open()
    {
        WCHAR Path[MAX_PATH];
        DWORD Size = sizeof(Path);
        PIDLIST_ABSOLUTE Target;
        HRESULT hr;

        if (SHGetValueW(HKEY_LOCAL_MACHINE, HELD_FOLDER_KEY, HELD_FOLDER_PATH, NULL, Path, &Size) != ERROR_SUCCESS)
            return E_UNEXPECTED;
        hr = SHParseDisplayName(Path, NULL, &Target, 0, NULL);
        if (FAILED(hr))
            return hr;
        hr = SHBindToObject(NULL, Target, NULL, IID_IShellFolder2, reinterpret_cast<void **>(&m_Folder));
        ILFree(Target);
        return hr;
    }
    STDMETHODIMP GetCurFolder(PIDLIST_ABSOLUTE *Pidl) override
    {
        *Pidl = ILClone(m_Pidl);
        return *Pidl ? S_OK : E_OUTOFMEMORY;
    }

    STDMETHODIMP ParseDisplayName(HWND Window, IBindCtx *Context, LPWSTR Name, ULONG *Eaten, PIDLIST_RELATIVE *Pidl, ULONG *Attributes) override
    {
        return m_Folder->ParseDisplayName(Window, Context, Name, Eaten, Pidl, Attributes);
    }
    STDMETHODIMP EnumObjects(HWND Window, SHCONTF Flags, IEnumIDList **Items) override
    {
        /* a menu lists the folders alone, unlike the view */
        if (!(Flags & SHCONTF_NONFOLDERS))
            WaitForTest();
        return m_Folder->EnumObjects(Window, Flags, Items);
    }
    STDMETHODIMP BindToObject(PCUIDLIST_RELATIVE Pidl, IBindCtx *Context, REFIID riid, void **ppv) override
    {
        return m_Folder->BindToObject(Pidl, Context, riid, ppv);
    }
    STDMETHODIMP BindToStorage(PCUIDLIST_RELATIVE Pidl, IBindCtx *Context, REFIID riid, void **ppv) override
    {
        return m_Folder->BindToStorage(Pidl, Context, riid, ppv);
    }
    STDMETHODIMP CompareIDs(LPARAM lParam, PCUIDLIST_RELATIVE First, PCUIDLIST_RELATIVE Second) override
    {
        return m_Folder->CompareIDs(lParam, First, Second);
    }
    STDMETHODIMP CreateViewObject(HWND Owner, REFIID riid, void **ppv) override
    {
        SFV_CREATE Create = { sizeof(Create), this };

        *ppv = NULL;
        if (!IsEqualIID(riid, IID_IShellView))
            return E_NOINTERFACE;
        return SHCreateShellFolderView(&Create, reinterpret_cast<IShellView **>(ppv));
    }
    STDMETHODIMP GetAttributesOf(UINT Count, PCUITEMID_CHILD_ARRAY Items, SFGAOF *Attributes) override
    {
        if (!Count)
        {
            *Attributes &= SFGAO_FOLDER | SFGAO_HASSUBFOLDER | SFGAO_BROWSABLE;
            return S_OK;
        }
        return m_Folder->GetAttributesOf(Count, Items, Attributes);
    }
    STDMETHODIMP GetUIObjectOf(HWND Owner, UINT Count, PCUITEMID_CHILD_ARRAY Items, REFIID riid, UINT *Reserved, void **ppv) override
    {
        return m_Folder->GetUIObjectOf(Owner, Count, Items, riid, Reserved, ppv);
    }
    STDMETHODIMP GetDisplayNameOf(PCUITEMID_CHILD Item, SHGDNF Flags, STRRET *Name) override
    {
        return m_Folder->GetDisplayNameOf(Item, Flags, Name);
    }
    STDMETHODIMP SetNameOf(HWND Window, PCUITEMID_CHILD Item, LPCWSTR Name, SHGDNF Flags, PITEMID_CHILD *New) override
    {
        return m_Folder->SetNameOf(Window, Item, Name, Flags, New);
    }

    STDMETHODIMP GetDefaultSearchGUID(GUID *Search) override { return m_Folder->GetDefaultSearchGUID(Search); }
    STDMETHODIMP EnumSearches(IEnumExtraSearch **Searches) override { return m_Folder->EnumSearches(Searches); }
    STDMETHODIMP GetDefaultColumn(DWORD Reserved, ULONG *Sort, ULONG *Display) override
    {
        return m_Folder->GetDefaultColumn(Reserved, Sort, Display);
    }
    STDMETHODIMP GetDefaultColumnState(UINT Column, SHCOLSTATEF *State) override
    {
        return m_Folder->GetDefaultColumnState(Column, State);
    }
    STDMETHODIMP GetDetailsEx(PCUITEMID_CHILD Item, const SHCOLUMNID *Column, VARIANT *Value) override
    {
        return m_Folder->GetDetailsEx(Item, Column, Value);
    }
    STDMETHODIMP GetDetailsOf(PCUITEMID_CHILD Item, UINT Column, SHELLDETAILS *Details) override
    {
        return m_Folder->GetDetailsOf(Item, Column, Details);
    }
    STDMETHODIMP MapColumnToSCID(UINT Column, SHCOLUMNID *Id) override { return m_Folder->MapColumnToSCID(Column, Id); }

private:
    ~CHeldFolder()
    {
        if (m_Folder)
            m_Folder->Release();
        ILFree(m_Pidl);
        InterlockedDecrement(&s_Objects);
    }

    LONG m_Refs;
    IShellFolder2 *m_Folder;
    PIDLIST_ABSOLUTE m_Pidl;
};

class CHeldFolderFactory : public IClassFactory
{
public:
    STDMETHODIMP QueryInterface(REFIID riid, void **ppv) override
    {
        *ppv = IsEqualIID(riid, IID_IUnknown) || IsEqualIID(riid, IID_IClassFactory) ? this : NULL;
        return *ppv ? S_OK : E_NOINTERFACE;
    }
    STDMETHODIMP_(ULONG) AddRef() override { return 2; }
    STDMETHODIMP_(ULONG) Release() override { return 1; }
    STDMETHODIMP CreateInstance(IUnknown *Outer, REFIID riid, void **ppv) override
    {
        CHeldFolder *Folder;
        HRESULT hr;

        *ppv = NULL;
        if (Outer)
            return CLASS_E_NOAGGREGATION;
        Folder = new(std::nothrow) CHeldFolder;
        if (!Folder)
            return E_OUTOFMEMORY;
        hr = Folder->Open();
        if (SUCCEEDED(hr))
            hr = Folder->QueryInterface(riid, ppv);
        Folder->Release();
        return hr;
    }
    STDMETHODIMP LockServer(BOOL Lock) override
    {
        InterlockedExchangeAdd(&s_Objects, Lock ? 1 : -1);
        return S_OK;
    }
};

static CHeldFolderFactory s_Factory;

STDAPI DllGetClassObject(REFCLSID Class, REFIID riid, void **ppv)
{
    CLSID Held;

    *ppv = NULL;
    CLSIDFromString(HELD_FOLDER_CLSID, &Held);
    return IsEqualCLSID(Class, Held) ? s_Factory.QueryInterface(riid, ppv) : CLASS_E_CLASSNOTAVAILABLE;
}

STDAPI DllCanUnloadNow()
{
    return InterlockedCompareExchange(&s_Objects, 0, 0) ? S_FALSE : S_OK;
}
