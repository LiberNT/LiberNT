/*
 * PROJECT:     LiberNT Shell32
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Desktop shell change notification server
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "shelldesktop.h"
#include "shlwapi_undoc.h"
#include "CDirectoryWatcher.h"
#include "../notifyregistration.h"

WINE_DEFAULT_DEBUG_CHANNEL(shcn);

namespace
{
struct Watch
{
    Watch *Next;
    CDirectoryWatcher *Directory;
    REGENTRY Entry;
};

struct Subscription
{
    Subscription *Next;
    Watch *First;
    HWND Target;
    HWND Broker;
    DWORD Process;
    UINT Id;
    UINT Message;
};

struct Change
{
    LONG Event;
    DWORD Time;
    LPITEMIDLIST From;
    LPITEMIDLIST To;
};

static LPITEMIDLIST
ItemAt(void *base, DWORD offset)
{
    return offset ? reinterpret_cast<LPITEMIDLIST>(static_cast<BYTE *>(base) + offset) : NULL;
}

static bool
SamePath(LPCITEMIDLIST left, LPCITEMIDLIST right)
{
    return left == right || (left && right && ILIsEqual(left, right));
}

static bool
Matches(REGENTRY &entry, const Change &change, bool duplicate)
{
    const INT both = SHCNRF_InterruptLevel | SHCNRF_ShellLevel;
    bool interrupt = (change.Event & SHCNE_INTERRUPT) != 0;
    if (!(entry.fEvents & change.Event) ||
        !(entry.fSources & (interrupt ? SHCNRF_InterruptLevel : SHCNRF_ShellLevel)) ||
        (duplicate && (entry.fSources & both) == both))
        return false;

    LPCITEMIDLIST root = ItemAt(&entry, entry.ibPidl);
    if (!root)
        return !interrupt;
    if (change.Event & SHCNE_GLOBALEVENTS)
        return true;
    if (!entry.fRecursive && change.From && ILIsEqual(root, change.From))
        return true;
    return (change.From && ILIsParent(root, change.From, !entry.fRecursive)) ||
           (change.To && ILIsParent(root, change.To, !entry.fRecursive));
}

class NotificationServer :
    public CComObjectRootEx<CComMultiThreadModelNoCS>,
    public IOleWindow
{
    HWND m_Window = NULL;
    Subscription *m_Head = NULL;
    UINT m_Last = INVALID_REG_ID;
    CSimpleArray<Change> m_History;
    bool m_Closing = false;

    void Forget(int index)
    {
        ILFree(m_History[index].From);
        ILFree(m_History[index].To);
        m_History.RemoveAt(index);
    }

    bool Paired(const Change &change)
    {
        for (int i = m_History.GetSize() - 1; i >= 0; --i)
        {
            const Change &prior = m_History[i];
            if (change.Time - prior.Time > 1000)
                Forget(i);
            else if (static_cast<ULONG>(prior.Event ^ change.Event) == SHCNE_INTERRUPT &&
                     SamePath(prior.From, change.From) && SamePath(prior.To, change.To))
            {
                Forget(i);
                return true;
            }
        }
        if (m_History.GetSize() == 64)
            Forget(0);
        Change copy = { change.Event, change.Time,
                        change.From ? ILClone(change.From) : NULL,
                        change.To ? ILClone(change.To) : NULL };
        if ((change.From && !copy.From) || (change.To && !copy.To) || !m_History.Add(copy))
        {
            ILFree(copy.From);
            ILFree(copy.To);
        }
        return false;
    }

    Subscription *Lookup(UINT id)
    {
        for (Subscription *s = m_Head; s; s = s->Next)
            if (s->Id == id)
                return s;
        return NULL;
    }

    bool Remove(UINT id, DWORD process = 0)
    {
        Subscription *removed = NULL;
        Subscription **link = &m_Head;
        while (*link)
        {
            Subscription *s = *link;
            if (m_Closing || (id && s->Id == id) || (process && s->Process == process))
            {
                *link = s->Next;
                s->Next = removed;
                removed = s;
            }
            else
                link = &s->Next;
        }
        if (!removed)
            return false;
        while (removed)
        {
            Subscription *s = removed;
            removed = s->Next;
            while (s->First)
            {
                Watch *watch = s->First;
                s->First = watch->Next;
                if (watch->Directory)
                {
                    if (!watch->Directory->TerminateAndWait())
                        ERR("Directory watch termination did not complete\n");
                    watch->Directory->Release();
                }
                SHFree(watch);
            }
            DWORD owner;
            if (s->Broker && GetWindowThreadProcessId(s->Broker, &owner) && owner == s->Process)
                SendNotifyMessageW(s->Broker, WM_BROKER_DESTROY, 0, 0);
            SHFree(s);
        }
        return true;
    }

    UINT Attach(REGENTRY *entry)
    {
        HWND target = (HWND)LongToHandle(entry->hwnd);
        HWND broker = (HWND)LongToHandle(entry->hwndBroker);
        DWORD process;
        UINT id = entry->nRegID;
        if (m_Closing || !GetWindowThreadProcessId(target, &process) ||
            (broker && broker != target) || entry->cbSize < sizeof(REGENTRY) ||
            entry->cbSize > MAXDWORD - sizeof(Watch) ||
            (entry->ibPidl && (entry->ibPidl < sizeof(REGENTRY) ||
                               entry->ibPidl > entry->cbSize - sizeof(USHORT))))
            return INVALID_REG_ID;

        Watch *watch = static_cast<Watch *>(SHAlloc(sizeof(Watch) + entry->cbSize - sizeof(REGENTRY)));
        if (!watch)
            return INVALID_REG_ID;
        CopyMemory(&watch->Entry, entry, entry->cbSize);
        watch->Directory = NULL;
        WCHAR path[MAX_PATH];
        REGENTRY &item = watch->Entry;
        if ((item.fSources & SHCNRF_InterruptLevel) && item.ibPidl &&
            SHGetPathFromIDListW(ItemAt(&item, item.ibPidl), path) && PathIsDirectoryW(path))
            watch->Directory = CDirectoryWatcher::Create(NULL, path, item.fRecursive);

        Subscription *s = id ? Lookup(id) : static_cast<Subscription *>(SHAlloc(sizeof(Subscription)));
        if (m_Closing || !s || (id && (s->Target != target || s->Broker != broker ||
                                       s->Process != process || s->Message != item.uMsg)) ||
            (watch->Directory && !watch->Directory->RequestAddWatcher()))
        {
            if (!id && s)
                SHFree(s);
            if (watch->Directory)
                watch->Directory->Release();
            SHFree(watch);
            return INVALID_REG_ID;
        }
        if (!id)
        {
            do
                ++m_Last;
            while (!m_Last || Lookup(m_Last));
            *s = { m_Head, NULL, target, broker, process, m_Last, item.uMsg };
            m_Head = s;
        }
        watch->Next = s->First;
        s->First = watch;
        return s->Id;
    }

    BOOL Register(HANDLE packet, DWORD owner)
    {
        LPREGENTRY entry = static_cast<LPREGENTRY>(SHLockSharedEx(packet, owner, TRUE));
        if (!entry)
            return FALSE;
        UINT id = INVALID_REG_ID;
        if (entry->dwMagic == REGENTRY_MAGIC)
        {
            id = Attach(entry);
            entry->nRegID = id;
        }
        SHUnlockShared(entry);
        return id != INVALID_REG_ID;
    }

    BOOL Dispatch(HANDLE packet, DWORD owner)
    {
        LPDELITICKET ticket = static_cast<LPDELITICKET>(SHLockSharedEx(packet, owner, FALSE));
        if (!ticket)
            return FALSE;
        if (ticket->dwMagic != DELITICKET_MAGIC)
        {
            SHUnlockShared(ticket);
            return FALSE;
        }
        Change change = { ticket->wEventId, ticket->dwTick, ItemAt(ticket, ticket->ibOffset1),
                          ItemAt(ticket, ticket->ibOffset2) };
        bool duplicate = Paired(change);
        CSimpleArray<UINT> recipients;
        for (Subscription *s = m_Head; s; s = s->Next)
        {
            DWORD process;
            if (!GetWindowThreadProcessId(s->Target, &process) || process != s->Process)
            {
                if (!recipients.Add(s->Id))
                {
                    SHUnlockShared(ticket);
                    return FALSE;
                }
                continue;
            }
            for (Watch *watch = s->First; watch; watch = watch->Next)
            {
                if (Matches(watch->Entry, change, duplicate))
                {
                    if (!recipients.Add(s->Id))
                    {
                        SHUnlockShared(ticket);
                        return FALSE;
                    }
                }
            }
        }
        SHUnlockShared(ticket);
        for (int i = recipients.GetSize() - 1; i >= 0; --i)
        {
            Subscription *s = Lookup(recipients[i]);
            if (!s)
                continue;
            DWORD process;
            if (!GetWindowThreadProcessId(s->Target, &process) || process != s->Process)
                Remove(s->Id);
            else
                SendMessageW(s->Target, s->Message, (WPARAM)packet, owner);
        }
        return TRUE;
    }

    static LRESULT CALLBACK
    ServerProc(HWND window, UINT message, WPARAM wp, LPARAM lp, UINT_PTR key, DWORD_PTR data)
    {
        NotificationServer *self = reinterpret_cast<NotificationServer *>(data);
        switch (message)
        {
            case CN_REGISTER:
                return self->Register((HANDLE)wp, (DWORD)lp);
            case CN_UNREGISTER:
                return self->Remove((UINT)wp);
            case CN_UNREGISTER_PROCESS:
                self->Remove(0, (DWORD)wp);
                return 0;
            case CN_SUSPEND_RESUME:
                /* TODO: suspend and resume delivery for SHChangeNotifySuspendResume; the request is refused */
                return FALSE;
            case CN_DELIVER_NOTIFICATION:
            {
                BOOL delivered = self->Dispatch((HANDLE)wp, (DWORD)lp);
                SHFreeShared((HANDLE)wp, (DWORD)lp);
                return delivered;
            }
            case WM_DESTROY:
                self->m_Closing = true;
                self->Remove(0);
                CDirectoryWatcher::RequestAllWatchersTermination();
                break;
            case WM_NCDESTROY:
                RemoveWindowSubclass(window, ServerProc, key);
                self->m_Window = NULL;
                break;
        }
        return DefSubclassProc(window, message, wp, lp);
    }

public:
    BEGIN_COM_MAP(NotificationServer)
        COM_INTERFACE_ENTRY_IID(IID_IOleWindow, IOleWindow)
    END_COM_MAP()

    ~NotificationServer()
    {
        if (m_Window)
            DestroyWindow(m_Window);
        while (m_History.GetSize())
            Forget(m_History.GetSize() - 1);
    }

    HRESULT Initialize()
    {
        m_Window = SHCreateDefaultWorkerWindow();
        if (m_Window && SetWindowSubclass(m_Window, ServerProc, 1, (DWORD_PTR)this))
            return S_OK;
        return E_FAIL;
    }

    STDMETHOD(GetWindow)(HWND *window) override
    {
        if (!window)
            return E_INVALIDARG;
        *window = m_Window;
        return S_OK;
    }

    STDMETHOD(ContextSensitiveHelp)(BOOL) override
    {
        return E_NOTIMPL;
    }
};
}

HRESULT CChangeNotifyServer_CreateInstance(REFIID iid, void **result)
{
    return ShellObjectCreatorInit<NotificationServer>(iid, result);
}
