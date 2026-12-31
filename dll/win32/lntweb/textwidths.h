/*
 * PROJECT:     LiberNT Web View
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Widths of the words that were measured, for each font
 * COPYRIGHT:   Copyright 2026 Sabaoon Ullah <165472223+sabaoongfx@users.noreply.github.com>
 */

#pragma once

#include <cassert>
#include <map>
#include <string>
#include <unordered_map>
#include <vector>

#define LNTWEB_WIDTHS 65536
#define LNTWEB_WIDTH_LENGTH 64

namespace lntweb
{

class TextWidths
{
public:
    size_t Font(const std::wstring &Key)
    {
        auto Entry = m_Fonts.emplace(Key, m_Widths.size());

        if (Entry.second)
            m_Widths.emplace_back();
        return Entry.first->second;
    }

    bool Find(size_t Font, const std::string &Text, int &Width) const
    {
        assert(Font < m_Widths.size());
        auto Entry = m_Widths[Font].find(Text);

        if (Entry == m_Widths[Font].end())
            return false;
        Width = Entry->second;
        return true;
    }

    void Add(size_t Font, const std::string &Text, int Width, unsigned Generation)
    {
        assert(Font < m_Widths.size());
        if (Generation != m_Generation || Text.size() > LNTWEB_WIDTH_LENGTH)
            return;
        if (m_Count == LNTWEB_WIDTHS)
            Clear();
        if (m_Widths[Font].emplace(Text, Width).second)
            m_Count++;
    }

    void FontsChanged()
    {
        Clear();
        m_Generation++;
    }

    unsigned Generation() const { return m_Generation; }
    size_t Count() const { return m_Count; }

private:
    void Clear()
    {
        for (auto &Words : m_Widths)
            Words.clear();
        m_Count = 0;
    }

    std::map<std::wstring, size_t> m_Fonts;
    std::vector<std::unordered_map<std::string, int>> m_Widths;
    size_t m_Count = 0;
    unsigned m_Generation = 0;
};

}
