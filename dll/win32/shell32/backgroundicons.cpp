/*
 * PROJECT:     LiberNT shell
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Look up the icons of a folder's items away from its window's thread
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include "backgroundicons.h"

#define ICON_LOADER_THREADS 4

struct ICON_REQUEST
{
    ICON_REQUEST *Next;
    PITEMID_CHILD Item;
    LPARAM Cookie;
    INT Image;
    BOOL Outdated;
};

struct ICON_QUEUE
{
    ICON_REQUEST *First;
    ICON_REQUEST **End;

    ICON_QUEUE() : First(NULL), End(&First) {}
    void Append(ICON_REQUEST *Request)
    {
        ASSERT(Request && !*End);
        Request->Next = NULL;
        *End = Request;
        End = &Request->Next;
    }
    ICON_REQUEST *Take()
    {
        ICON_REQUEST *Request = First;

        if (Request)
        {
            First = Request->Next;
            if (!First)
                End = &First;
        }
        return Request;
    }
    BOOL Holds(const ICON_REQUEST *Wanted) const;
};

static BOOL IsSameRequest(const ICON_REQUEST *First, const ICON_REQUEST *Second)
{
    return First->Cookie == Second->Cookie && ILGetSize(First->Item) == ILGetSize(Second->Item) &&
           !memcmp(First->Item, Second->Item, ILGetSize(First->Item));
}

BOOL ICON_QUEUE::Holds(const ICON_REQUEST *Wanted) const
{
    for (const ICON_REQUEST *Request = First; Request; Request = Request->Next)
    {
        if (IsSameRequest(Request, Wanted))
            return TRUE;
    }
    return FALSE;
}

static void FreeRequest(ICON_REQUEST *Request)
{
    ILFree(Request->Item);
    delete Request;
}

static void FreeQueue(ICON_QUEUE &Queue)
{
    while (ICON_REQUEST *Request = Queue.Take())
        FreeRequest(Request);
}

class CIconLoader
{
public:
    CIconLoader(PIDLIST_ABSOLUTE Folder, HWND Window, UINT Message) :
        m_Refs(1), m_Folder(Folder), m_Window(Window), m_Message(Message), m_Running(), m_Threads(0), m_Closed(FALSE), m_Told(FALSE)
    {
    }
    BOOL Request(PCUITEMID_CHILD Item, LPARAM Cookie);
    ICON_REQUEST *TakeAnswer();
    void Forget(LPARAM Cookie);
    void Close();

private:
    ~CIconLoader()
    {
        ASSERT(!m_Threads && !m_Requests.First && !m_Answers.First);
        ILFree(m_Folder);
    }
    void Release();
    BOOL IsOnItsWay(const ICON_REQUEST *Wanted) const;
    BOOL StartThread();
    ICON_REQUEST *TakeRequest();
    void Work();
    static DWORD WINAPI ThreadProc(PVOID Parameter);

    LONG m_Refs;
    PIDLIST_ABSOLUTE m_Folder;
    HWND m_Window;
    UINT m_Message;
    CComAutoCriticalSection m_Lock;
    /* under m_Lock */
    ICON_QUEUE m_Requests;
    ICON_QUEUE m_Answers;
    ICON_REQUEST *m_Running[ICON_LOADER_THREADS];
    INT m_Threads;
    BOOL m_Closed;
    BOOL m_Told;
};

void CIconLoader::Release()
{
    LONG Refs = InterlockedDecrement(&m_Refs);

    ASSERT(Refs >= 0);
    if (!Refs)
        delete this;
}

/* under m_Lock */
BOOL CIconLoader::IsOnItsWay(const ICON_REQUEST *Wanted) const
{
    for (INT i = 0; i < ICON_LOADER_THREADS; i++)
    {
        if (m_Running[i] && !m_Running[i]->Outdated && IsSameRequest(m_Running[i], Wanted))
            return TRUE;
    }
    return m_Requests.Holds(Wanted) || (m_Told && m_Answers.Holds(Wanted));
}

/* under m_Lock */
BOOL CIconLoader::StartThread()
{
    HMODULE Module;
    HANDLE Thread;

    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS, (LPCWSTR)ThreadProc, &Module))
        return FALSE;
    InterlockedIncrement(&m_Refs);
    m_Threads++;
    Thread = CreateThread(NULL, 0, ThreadProc, this, 0, NULL);
    if (!Thread)
    {
        m_Threads--;
        InterlockedDecrement(&m_Refs);
        FreeLibrary(Module);
        return FALSE;
    }
    CloseHandle(Thread);
    return TRUE;
}

BOOL CIconLoader::Request(PCUITEMID_CHILD Item, LPARAM Cookie)
{
    ICON_REQUEST *Request = new ICON_REQUEST;

    if (!Request)
        return FALSE;
    Request->Item = ILClone(Item);
    Request->Cookie = Cookie;
    Request->Image = -1;
    Request->Outdated = FALSE;
    if (!Request->Item)
    {
        delete Request;
        return FALSE;
    }

    CComCritSecLock<CComAutoCriticalSection> Lock(m_Lock);
    ASSERT(!m_Closed);
    if (IsOnItsWay(Request))
    {
        FreeRequest(Request);
        return TRUE;
    }
    if (m_Threads < ICON_LOADER_THREADS && !StartThread() && !m_Threads)
    {
        FreeRequest(Request);
        return FALSE;
    }
    m_Requests.Append(Request);
    return TRUE;
}

ICON_REQUEST *CIconLoader::TakeAnswer()
{
    CComCritSecLock<CComAutoCriticalSection> Lock(m_Lock);
    ICON_REQUEST *Answer = m_Answers.Take();

    if (!Answer)
        m_Told = FALSE;
    return Answer;
}

void CIconLoader::Forget(LPARAM Cookie)
{
    CComCritSecLock<CComAutoCriticalSection> Lock(m_Lock);
    ICON_QUEUE Kept;

    for (INT i = 0; i < ICON_LOADER_THREADS; i++)
    {
        if (m_Running[i] && m_Running[i]->Cookie == Cookie)
            m_Running[i]->Outdated = TRUE;
    }
    while (ICON_REQUEST *Answer = m_Answers.Take())
    {
        if (Answer->Cookie == Cookie)
            FreeRequest(Answer);
        else
            Kept.Append(Answer);
    }
    while (ICON_REQUEST *Answer = Kept.Take())
        m_Answers.Append(Answer);
}

void CIconLoader::Close()
{
    {
        CComCritSecLock<CComAutoCriticalSection> Lock(m_Lock);

        ASSERT(!m_Closed);
        m_Closed = TRUE;
        FreeQueue(m_Requests);
        FreeQueue(m_Answers);
    }
    Release();
}

/* under m_Lock. A lookup of the same item that still runs may have seen the older icon */
ICON_REQUEST *CIconLoader::TakeRequest()
{
    ICON_REQUEST *Request = m_Requests.Take();
    INT Free = -1;

    if (!Request)
        return NULL;
    for (INT i = 0; i < ICON_LOADER_THREADS; i++)
    {
        if (!m_Running[i])
            Free = i;
        else if (m_Running[i]->Cookie == Request->Cookie)
            m_Running[i]->Outdated = TRUE;
    }
    ASSERT(Free >= 0);
    m_Running[Free] = Request;
    return Request;
}

void CIconLoader::Work()
{
    CComPtr<IShellFolder> Folder;
    HRESULT hr = S_FALSE;

    for (;;)
    {
        ICON_REQUEST *Request;

        {
            CComCritSecLock<CComAutoCriticalSection> Lock(m_Lock);

            ASSERT(m_Threads > 0 && m_Threads <= ICON_LOADER_THREADS);
            Request = TakeRequest();
            if (!Request)
            {
                m_Threads--;
                return;
            }
        }

        if (hr == S_FALSE)
            hr = SHBindToObject(NULL, m_Folder, NULL, IID_PPV_ARG(IShellFolder, &Folder));
        if (Folder)
            Request->Image = SHMapPIDLToSystemImageListIndex(Folder, Request->Item, NULL);

        BOOL Keep, Tell;
        {
            CComCritSecLock<CComAutoCriticalSection> Lock(m_Lock);

            for (INT i = 0; i < ICON_LOADER_THREADS; i++)
            {
                if (m_Running[i] == Request)
                    m_Running[i] = NULL;
            }
            Keep = !m_Closed && !Request->Outdated;
            Tell = Keep && !m_Told;
            if (Keep)
            {
                m_Answers.Append(Request);
                m_Told = TRUE;
            }
        }
        if (!Keep)
            FreeRequest(Request);
        else if (Tell && !PostMessageW(m_Window, m_Message, 0, 0))
        {
            CComCritSecLock<CComAutoCriticalSection> Lock(m_Lock);

            m_Told = FALSE;
        }
    }
}

DWORD WINAPI CIconLoader::ThreadProc(PVOID Parameter)
{
    CIconLoader *Loader = (CIconLoader *)Parameter;
    HRESULT hrInit = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);

    Loader->Work();
    Loader->Release();
    if (SUCCEEDED(hrInit))
        CoUninitialize();
    FreeLibraryAndExitThread(shell32_hInstance, 0);
}

CIconLoader *CreateIconLoader(PCIDLIST_ABSOLUTE Folder, HWND Window, UINT Message)
{
    PIDLIST_ABSOLUTE Clone = ILClone(Folder);
    CIconLoader *Loader;

    if (!Clone)
        return NULL;
    Loader = new CIconLoader(Clone, Window, Message);
    if (!Loader)
        ILFree(Clone);
    return Loader;
}

BOOL RequestIcon(CIconLoader *Loader, PCUITEMID_CHILD Item, LPARAM Cookie)
{
    return Loader->Request(Item, Cookie);
}

BOOL TakeLoadedIcon(CIconLoader *Loader, PITEMID_CHILD *Item, LPARAM *Cookie, INT *Image)
{
    ICON_REQUEST *Answer = Loader->TakeAnswer();

    if (!Answer)
        return FALSE;
    *Item = Answer->Item;
    *Cookie = Answer->Cookie;
    *Image = Answer->Image;
    delete Answer;
    return TRUE;
}

void ForgetIcon(CIconLoader *Loader, LPARAM Cookie)
{
    Loader->Forget(Cookie);
}

void CloseIconLoader(CIconLoader *Loader)
{
    Loader->Close();
}

void ApplyLoadedIcon(HWND List, INT Item, INT Current, INT Image)
{
    if (Current == Image)
        ListView_RedrawItems(List, Item, Item);
    else
    {
        LVITEMW Entry = { LVIF_IMAGE, Item };
        Entry.iImage = Image;
        SendMessageW(List, LVM_SETITEMW, 0, (LPARAM)&Entry);
    }
}
