/*
 * PROJECT:     LiberNT Web View
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Files a page is going to need, loaded several at a time before it asks for them
 * COPYRIGHT:   Copyright 2026 Sabaoon Ullah <165472223+sabaoongfx@users.noreply.github.com>
 */

#pragma once

#include <algorithm>
#include <cassert>
#include <cstddef>
#include <deque>
#include <set>
#include <string>

#define LNTWEB_AHEAD_LOADS 6

namespace lntweb
{

class AheadQueue
{
public:
    void Want(const std::string &Url)
    {
        if (m_Open.insert(Url).second)
            m_Waiting.push_back(Url);
    }

    /* The number of loaders to start, each of which calls Next() until there is nothing left */
    size_t StartLoaders()
    {
        size_t Count = std::min<size_t>(m_Waiting.size(), LNTWEB_AHEAD_LOADS - m_Loaders);

        m_Loaders += Count;
        return Count;
    }

    void LoaderFailed()
    {
        assert(m_Loaders > 0);
        if (!--m_Loaders)
            Drop();
    }

    bool Next(std::string &Url)
    {
        assert(m_Loaders > 0);
        if (m_Waiting.empty())
        {
            m_Loaders--;
            return false;
        }
        Url = std::move(m_Waiting.front());
        m_Waiting.pop_front();
        return true;
    }

    /* The page needs a file now: true when no loader has it yet, so that the caller loads it */
    bool Take(const std::string &Url)
    {
        auto Found = std::find(m_Waiting.begin(), m_Waiting.end(), Url);

        if (Found == m_Waiting.end())
            return false;
        m_Waiting.erase(Found);
        return true;
    }

    bool Loading(const std::string &Url) const
    {
        return m_Open.count(Url) != 0;
    }

    void Done(const std::string &Url)
    {
        m_Open.erase(Url);
    }

    void Drop()
    {
        for (const auto &Url : m_Waiting)
            m_Open.erase(Url);
        m_Waiting.clear();
    }

private:
    std::set<std::string> m_Open;
    std::deque<std::string> m_Waiting;
    size_t m_Loaders = 0;
};

}
