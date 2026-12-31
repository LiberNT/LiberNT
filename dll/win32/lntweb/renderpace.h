/*
 * PROJECT:     LiberNT Web View
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     When a page that its scripts keep changing is drawn again
 * COPYRIGHT:   Copyright 2026 Sabaoon Ullah <165472223+sabaoongfx@users.noreply.github.com>
 */

#pragma once

#include <algorithm>
#include <cassert>

#define LNTWEB_RENDER_INTERVAL 100

namespace lntweb
{

class RenderPace
{
public:
    typedef unsigned long long Time;

    void Finish(Time Start, Time End)
    {
        assert(End >= Start);
        m_Due = End + std::max<Time>(End - Start, LNTWEB_RENDER_INTERVAL);
    }

    Time Due() const { return m_Due; }

private:
    Time m_Due = 0;
};

}
