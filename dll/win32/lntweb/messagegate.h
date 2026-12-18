/*
 * PROJECT:     LiberNT HTML document
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Holds the timers of every page while a message or the answer of a request is on its way to a page
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#pragma once

#include <cassert>
#include <deque>
#include <map>
#include <set>
#include <windows.h>

namespace lntweb
{

class MessageGate
{
public:
    void Posted(const void *Page)
    {
        Guard Held(m_Lock);

        ++m_Pending[Page];
    }

    /* A message between two windows: the pages of a thread take them in the order in which they were sent */
    void Queued(const void *Page, DWORD Thread)
    {
        Guard Held(m_Lock);

        ++m_Pending[Page];
        for (const auto &Entry : m_Order)
        {
            if (Entry.first == Page)
                return;
        }
        m_Order.emplace_back(Page, Thread);
    }

    /* Wake is set when the order changes after a false answer */
    bool Turn(const void *Page, HANDLE Wake)
    {
        Guard Held(m_Lock);
        HANDLE Copy = nullptr;

        if (First(Page))
            return true;
        if (m_Turns.count(Page))
            return false;
        if (!DuplicateHandle(GetCurrentProcess(), Wake, GetCurrentProcess(), &Copy, 0, FALSE, DUPLICATE_SAME_ACCESS))
            return true;
        m_Turns[Page] = Copy;
        return false;
    }

    void Sent(const void *Page)
    {
        {
            Guard Held(m_Lock);

            Leave(Page);
        }
        WakeWaiting();
    }

    void Handled(const void *Page, LONG Delivered, bool Running)
    {
        {
            Guard Held(m_Lock);

            if (Delivered > 0)
            {
                Lower(m_Pending, Page, Delivered);
                Leave(Page);
            }
            if (Running)
                ++m_Running[Page];
            else
                Lower(m_Running, Page, 1);
        }
        WakeWaiting();
    }

    void Delivered(const void *Page)
    {
        {
            Guard Held(m_Lock);

            Lower(m_Pending, Page, 1);
        }
        WakeWaiting();
    }

    /* A page that waits in a dialog takes nothing until the dialog closes */
    void Suspend(const void *Page, bool Waits)
    {
        {
            Guard Held(m_Lock);

            if (Waits)
                m_Suspended.insert(Page);
            else
                m_Suspended.erase(Page);
        }
        WakeWaiting();
    }

    /* Wake is set once the gate opens after a true answer */
    bool Holds(const void *Page, HANDLE Wake)
    {
        Guard Held(m_Lock);
        HANDLE Copy = nullptr;

        if (!Closed())
            return false;
        if (m_Waiting.count(Page))
            return true;
        if (!DuplicateHandle(GetCurrentProcess(), Wake, GetCurrentProcess(), &Copy, 0, FALSE, DUPLICATE_SAME_ACCESS))
            return false;
        m_Waiting[Page] = Copy;
        return true;
    }

    void Remove(const void *Page)
    {
        HANDLE Copy = nullptr, Turn = nullptr;

        {
            Guard Held(m_Lock);
            auto Entry = m_Waiting.find(Page);
            auto Waits = m_Turns.find(Page);

            m_Pending.erase(Page);
            m_Running.erase(Page);
            m_Suspended.erase(Page);
            if (Entry != m_Waiting.end())
            {
                Copy = Entry->second;
                m_Waiting.erase(Entry);
            }
            if (Waits != m_Turns.end())
            {
                Turn = Waits->second;
                m_Turns.erase(Waits);
            }
            Leave(Page);
        }
        if (Copy)
            CloseHandle(Copy);
        if (Turn)
            CloseHandle(Turn);
        WakeWaiting();
    }

private:
    struct Guard
    {
        explicit Guard(SRWLOCK &Lock) : m_Lock(Lock)
        {
            AcquireSRWLockExclusive(&m_Lock);
        }
        ~Guard()
        {
            ReleaseSRWLockExclusive(&m_Lock);
        }
        Guard(const Guard &) = delete;
        Guard &operator=(const Guard &) = delete;

        SRWLOCK &m_Lock;
    };

    static void Lower(std::map<const void *, LONG> &Counts, const void *Page, LONG Count)
    {
        auto Entry = Counts.find(Page);

        if (Entry == Counts.end())
            return;
        assert(Entry->second > 0);
        if ((Entry->second -= Count) <= 0)
            Counts.erase(Entry);
    }

    void Leave(const void *Page)
    {
        for (auto Entry = m_Order.begin(); Entry != m_Order.end(); ++Entry)
        {
            if (Entry->first == Page)
            {
                m_Order.erase(Entry);
                return;
            }
        }
    }

    bool First(const void *Page) const
    {
        auto Own = m_Order.begin();

        while (Own != m_Order.end() && Own->first != Page)
            ++Own;
        if (Own == m_Order.end())
            return true;
        for (auto Entry = m_Order.begin(); Entry != Own; ++Entry)
        {
            if (Entry->second == Own->second && !m_Suspended.count(Entry->first))
                return false;
        }
        return true;
    }

    bool Closed() const
    {
        return Counts(m_Pending) || Counts(m_Running);
    }

    bool Counts(const std::map<const void *, LONG> &Pages) const
    {
        for (const auto &Entry : Pages)
        {
            if (!m_Suspended.count(Entry.first))
                return true;
        }
        return false;
    }

    void WakeWaiting()
    {
        std::map<const void *, HANDLE> Woken;
        std::deque<HANDLE> Ready;

        {
            Guard Held(m_Lock);

            if (!Closed())
                Woken.swap(m_Waiting);
            for (auto Entry = m_Turns.begin(); Entry != m_Turns.end();)
            {
                if (First(Entry->first))
                {
                    Ready.push_back(Entry->second);
                    Entry = m_Turns.erase(Entry);
                }
                else
                {
                    ++Entry;
                }
            }
        }
        for (HANDLE Event : Ready)
        {
            SetEvent(Event);
            CloseHandle(Event);
        }
        for (const auto &Entry : Woken)
        {
            SetEvent(Entry.second);
            CloseHandle(Entry.second);
        }
    }

    SRWLOCK m_Lock = SRWLOCK_INIT;
    std::map<const void *, LONG> m_Pending;
    std::map<const void *, LONG> m_Running;
    std::map<const void *, HANDLE> m_Waiting;
    std::map<const void *, HANDLE> m_Turns;
    std::deque<std::pair<const void *, DWORD>> m_Order;
    std::set<const void *> m_Suspended;
};

} // namespace lntweb
