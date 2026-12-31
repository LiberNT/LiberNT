/*
 * PROJECT:     LiberNT Web View
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Which timers of a page are due and which thread runs them
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <algorithm>
#include <cstdint>
#include <map>
#include <utility>
#include <vector>

namespace lntweb
{

typedef std::map<int32_t, unsigned long long> PageTimers;

template <typename Page>
void
FireDueTimers(Page &Target, PageTimers &Timers, unsigned long long Now, bool Messages, bool Others, bool Browser)
{
    std::vector<std::pair<unsigned long long, int32_t>> Due;

    for (const auto &Timer : Timers)
    {
        if (Timer.second <= Now && (Timer.second ? Others : Messages))
            Due.emplace_back(Timer.second, Timer.first);
    }
    std::sort(Due.begin(), Due.end());
    for (const auto &Entry : Due)
    {
        auto Timer = Timers.find(Entry.second);

        if (Target.Stopped() || Timer == Timers.end() || Timer->second != Entry.first)
            continue;
        Timers.erase(Timer);
        bool Sent = !Browser && Target.PostTimer(Entry.second);

        if (!Entry.first)
            Target.MessageSent();
        if (!Sent)
            Target.RunTimer(Entry.second);
        if (Browser)
            break;
    }
}

}
