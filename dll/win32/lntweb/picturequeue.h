/*
 * PROJECT:     LiberNT Web View
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Order in which the pictures of a page load, and when to draw the page again
 * COPYRIGHT:   Copyright 2026 Sabaoon Ullah <165472223+sabaoongfx@users.noreply.github.com>
 */

#pragma once

#include <cassert>
#include <deque>
#include <set>
#include <string>

#define LNTWEB_PICTURE_LOADS 6
#define LNTWEB_PICTURE_INTERVAL 1000

namespace lntweb
{

class PictureQueue
{
public:
    typedef unsigned long long Time;

    bool Want(const std::string &Url)
    {
        if (!m_Asked.insert(Url).second)
            return false;
        m_Waiting.push_back(Url);
        return true;
    }

    bool Next(Time Now, std::string &Url)
    {
        if (m_Active == LNTWEB_PICTURE_LOADS || m_Waiting.empty())
            return false;
        if (!m_Active)
            m_Drawn = Now;
        Url = std::move(m_Waiting.front());
        m_Waiting.pop_front();
        m_Active++;
        return true;
    }

    bool Finish(Time Now)
    {
        assert(m_Active > 0);
        m_Active--;
        if ((m_Active || !m_Waiting.empty()) && Now - m_Drawn < LNTWEB_PICTURE_INTERVAL)
            return false;
        m_Drawn = Now;
        return true;
    }

private:
    std::set<std::string> m_Asked;
    std::deque<std::string> m_Waiting;
    int m_Active = 0;
    Time m_Drawn = 0;
};

}
