/*
 * PROJECT:     LiberNT Web View
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Keeps the page that was built to measure it, so that it can be drawn
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <cstddef>
#include <memory>
#include <string>
#include <utility>

namespace lntweb
{

template <typename Page>
class MeasuredPage
{
public:
    void Keep(std::unique_ptr<Page> Built, size_t Fonts)
    {
        m_Page = std::move(Built);
        m_Fonts = Fonts;
        if (m_Page && !m_Page->Document)
            m_Page.reset();
    }

    /* A page is given away once; one that does not fit is of no use later either */
    std::unique_ptr<Page> Take(const std::string &Html, size_t Fonts)
    {
        std::unique_ptr<Page> Result = std::move(m_Page);

        if (Result && (m_Fonts != Fonts || Result->Html != Html))
            Result.reset();
        return Result;
    }

    void Drop() { m_Page.reset(); }

private:
    std::unique_ptr<Page> m_Page;
    size_t m_Fonts = 0;
};

}
