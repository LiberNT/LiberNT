/*
 * PROJECT:     LiberNT Web View
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Keeps the page that was built to measure it, so that it can be drawn or changed
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <cstddef>
#include <memory>
#include <string>
#include <utility>

namespace lntweb
{

/* What a page was built for besides its text */
struct PageState
{
    size_t Fonts = 0;
    int Width = 0, Height = 0;

    bool operator==(const PageState &Other) const
    {
        return Fonts == Other.Fonts && Width == Other.Width && Height == Other.Height;
    }
};

template <typename Page>
class MeasuredPage
{
public:
    /* What a page collects while it is changed, such as drawings, is let go with it after this many changes */
    static constexpr unsigned ChangeLimit = 200;

    void Keep(std::unique_ptr<Page> Built)
    {
        m_Page = std::move(Built);
        if (m_Page && !m_Page->Document)
            m_Page.reset();
    }

    /* The page with this text */
    std::unique_ptr<Page> Take(const std::string &Html, const PageState &State)
    {
        if (!m_Page || m_Page->Html != Html)
            return nullptr;
        return TakeAny(State);
    }

    /* A page whose document can be changed to another text */
    std::unique_ptr<Page> TakeAny(const PageState &State)
    {
        std::unique_ptr<Page> Result = std::move(m_Page);

        if (Result && (!(Result->State == State) || Result->Changes >= ChangeLimit))
            Result.reset();
        return Result;
    }

    /* The page draws something else now than it did for its text */
    void LeaveText()
    {
        if (m_Page)
            m_Page->Html.clear();
    }

    bool Empty() const { return !m_Page; }
    void Drop() { m_Page.reset(); }

private:
    std::unique_ptr<Page> m_Page;
};

}
