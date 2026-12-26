/*
 * PROJECT:     LiberNT shell
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     List a folder on a thread of its own
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "precomp.h"
#include "backgroundenum.h"

/* what the listing thread and the enumerator share */
class CListing
{
public:
    static CListing *Start(IShellFolder *Folder, PCIDLIST_ABSOLUTE Pidl, DWORD Flags, HWND Window, UINT Message, LPARAM Param);
    HRESULT Take(PITEMID_CHILD *Item);
    void Cancel();
    void Release();

private:
    CListing(IShellFolder *Folder, PCIDLIST_ABSOLUTE Pidl, DWORD Flags, HWND Window, UINT Message, LPARAM Param);
    ~CListing();
    static DWORD WINAPI ThreadProc(PVOID Parameter);
    BOOL IsCancelled() { return InterlockedCompareExchange(&m_Cancelled, 0, 0); }
    void Tell(PITEMID_CHILD Item, HRESULT Result);
    HRESULT List();

    LONG m_Refs;
    LONG m_Cancelled;
    CComPtr<IShellFolder> m_Folder;
    CComHeapPtr<ITEMIDLIST_ABSOLUTE> m_Pidl;
    DWORD m_Flags;
    HWND m_Window;
    UINT m_Message;
    LPARAM m_Param;
    HANDLE m_Thread;
    HMODULE m_Module;
    CComAutoCriticalSection m_Lock;
    /* under m_Lock; the items from m_Taken on are still ours */
    CSimpleArray<PITEMID_CHILD> m_Items;
    INT m_Taken;
    BOOL m_Awaited;
    HRESULT m_Result;
};

CListing::CListing(IShellFolder *Folder, PCIDLIST_ABSOLUTE Pidl, DWORD Flags, HWND Window, UINT Message, LPARAM Param) :
    m_Refs(2), m_Cancelled(FALSE), m_Folder(Folder), m_Flags(Flags), m_Window(Window), m_Message(Message), m_Param(Param),
    m_Thread(NULL), m_Module(NULL), m_Taken(0), m_Awaited(TRUE), m_Result(E_PENDING)
{
    ASSERT(Folder || Pidl);
    if (Pidl)
        m_Pidl.Attach(ILClone(Pidl));
}

CListing::~CListing()
{
    if (m_Thread)
        CloseHandle(m_Thread);
    for (; m_Taken < m_Items.GetSize(); m_Taken++)
        ILFree(m_Items[m_Taken]);
}

CListing *CListing::Start(IShellFolder *Folder, PCIDLIST_ABSOLUTE Pidl, DWORD Flags, HWND Window, UINT Message, LPARAM Param)
{
    CListing *Listing = new CListing(Folder, Pidl, Flags, Window, Message, Param);

    if (!Listing)
        return NULL;
    if (Pidl && !Listing->m_Pidl)
    {
        delete Listing;
        return NULL;
    }
    if (GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS, (LPCWSTR)ThreadProc, &Listing->m_Module))
        Listing->m_Thread = CreateThread(NULL, 0, ThreadProc, Listing, CREATE_SUSPENDED, NULL);
    if (!Listing->m_Thread)
    {
        if (Listing->m_Module)
            FreeLibrary(Listing->m_Module);
        delete Listing;
        return NULL;
    }
    ResumeThread(Listing->m_Thread);
    return Listing;
}

void CListing::Release()
{
    LONG Refs = InterlockedDecrement(&m_Refs);

    if (!Refs)
        delete this;
}

void CListing::Cancel()
{
    InterlockedExchange(&m_Cancelled, TRUE);
    CancelSynchronousIo(m_Thread);
}

HRESULT CListing::Take(PITEMID_CHILD *Item)
{
    CComCritSecLock<CComAutoCriticalSection> Lock(m_Lock);

    if (m_Taken < m_Items.GetSize())
    {
        *Item = m_Items[m_Taken++];
        return S_OK;
    }
    m_Awaited = m_Result == E_PENDING;
    return m_Result;
}

/* an item, or with none the end */
void CListing::Tell(PITEMID_CHILD Item, HRESULT Result)
{
    BOOL Awaited;

    {
        CComCritSecLock<CComAutoCriticalSection> Lock(m_Lock);

        if (Item && !m_Items.Add(Item))
        {
            ILFree(Item);
            return;
        }
        m_Result = Result;
        Awaited = m_Awaited;
        m_Awaited = FALSE;
    }
    if (Awaited)
        PostMessageW(m_Window, m_Message, 0, m_Param);
}

HRESULT CListing::List()
{
    CComPtr<IEnumIDList> Enum;
    HRESULT hr = S_OK;

    if (!m_Folder)
        hr = SHBindToObject(NULL, m_Pidl, NULL, IID_PPV_ARG(IShellFolder, &m_Folder));
    if (SUCCEEDED(hr) && !IsCancelled())
        hr = m_Folder->EnumObjects(NULL, m_Flags, &Enum);

    while (hr == S_OK && Enum && !IsCancelled())
    {
        PITEMID_CHILD Item = NULL;
        ULONG Fetched = 0;

        hr = Enum->Next(1, &Item, &Fetched);
        if (hr == S_OK && Fetched)
            Tell(Item, E_PENDING);
        else if (hr == S_OK)
            break;
    }
    return FAILED(hr) ? hr : S_FALSE;
}

DWORD WINAPI CListing::ThreadProc(PVOID Parameter)
{
    CListing *Listing = (CListing *)Parameter;
    HMODULE Module = Listing->m_Module;
    HRESULT hrInit = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    HRESULT hr = Listing->List();

    if (!Listing->IsCancelled())
        Listing->Tell(NULL, hr);
    Listing->Release();
    if (SUCCEEDED(hrInit))
        CoUninitialize();
    FreeLibraryAndExitThread(Module, 0);
}

class CBackgroundEnum :
    public CComObjectRootEx<CComMultiThreadModelNoCS>,
    public IEnumIDList
{
public:
    CBackgroundEnum() : m_Listing(NULL) {}
    ~CBackgroundEnum()
    {
        if (m_Listing)
        {
            m_Listing->Cancel();
            m_Listing->Release();
        }
    }

    HRESULT Initialize(IShellFolder *Folder, PCIDLIST_ABSOLUTE Pidl, DWORD Flags, HWND Window, UINT Message, LPARAM Param)
    {
        m_Listing = CListing::Start(Folder, Pidl, Flags, Window, Message, Param);
        return m_Listing ? S_OK : E_OUTOFMEMORY;
    }

    STDMETHOD(Next)(ULONG Count, PITEMID_CHILD *Items, ULONG *Fetched) override
    {
        HRESULT hr = S_OK;
        ULONG Done = 0;

        while (Done < Count && (hr = m_Listing->Take(&Items[Done])) == S_OK)
            Done++;
        if (Fetched)
            *Fetched = Done;
        return Done ? (Done == Count ? S_OK : S_FALSE) : hr;
    }
    STDMETHOD(Skip)(ULONG) override { return E_NOTIMPL; }
    STDMETHOD(Reset)() override { return E_NOTIMPL; }
    STDMETHOD(Clone)(IEnumIDList **) override { return E_NOTIMPL; }

    DECLARE_NOT_AGGREGATABLE(CBackgroundEnum)
    BEGIN_COM_MAP(CBackgroundEnum)
    COM_INTERFACE_ENTRY_IID(IID_IEnumIDList, IEnumIDList)
    END_COM_MAP()

private:
    CListing *m_Listing;
};

static HRESULT
StartBackgroundEnum(IShellFolder *Folder, PCIDLIST_ABSOLUTE Pidl, DWORD Flags, HWND Window, UINT Message, LPARAM Param,
                    IEnumIDList **Enum)
{
    CComPtr<CBackgroundEnum> Background;
    HRESULT hr = ShellObjectCreator(Background);

    if (SUCCEEDED(hr))
        hr = Background->Initialize(Folder, Pidl, Flags, Window, Message, Param);
    if (SUCCEEDED(hr))
        *Enum = Background.Detach();
    return hr;
}

HRESULT CreateBackgroundEnum(IShellFolder *Folder, DWORD Flags, HWND Window, UINT Message, LPARAM Param, IEnumIDList **Enum)
{
    return StartBackgroundEnum(Folder, NULL, Flags, Window, Message, Param, Enum);
}

HRESULT CreateBackgroundEnum(PCIDLIST_ABSOLUTE Pidl, DWORD Flags, HWND Window, UINT Message, LPARAM Param, IEnumIDList **Enum)
{
    return StartBackgroundEnum(NULL, Pidl, Flags, Window, Message, Param, Enum);
}
