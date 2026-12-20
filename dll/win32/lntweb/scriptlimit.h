/*
 * PROJECT:     LiberNT HTML document
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tells a script that never ends from one that is only slow
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#pragma once

#include <cassert>

/* Internet Explorer asks to stop a script after 5000000 statements; QuickJS polls its handler every 10000 jumps and calls */
#define LNTWEB_SCRIPT_STEPS (5000000 / 10000)

namespace lntweb
{

class ScriptLimit
{
public:
    typedef unsigned long long Time;

    void Start(Time Now)
    {
        m_Running = true;
        m_Began = Now;
        m_Steps = 0;
    }

    void Stop()
    {
        m_Running = false;
    }

    bool Running() const
    {
        return m_Running;
    }

    void Step()
    {
        if (m_Running)
            m_Steps++;
    }

    void Exclude(Time Waited)
    {
        m_Began += Waited;
    }

    void Join(const ScriptLimit &Inner)
    {
        assert(&Inner != this);
        m_Steps += Inner.m_Steps;
    }

    bool Exceeded(Time Now, Time Limit, Time Steps) const
    {
        return m_Running && m_Steps > Steps && Now > m_Began && Now - m_Began > Limit;
    }

private:
    bool m_Running = false;
    Time m_Began = 0;
    Time m_Steps = 0;
};

}
