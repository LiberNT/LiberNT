/*
 * PROJECT:     LiberNT Web View
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Whether the text of a page asks for scripting
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <string>

namespace lntweb
{

inline bool
SameText(const std::string &Html, size_t At, const char *Word)
{
    for (; *Word; Word++, At++)
    {
        if (At >= Html.size() || (Html[At] >= 'A' && Html[At] <= 'Z' ? Html[At] + 32 : Html[At]) != *Word)
            return false;
    }
    return true;
}

/* A script element, an on... attribute or a javascript: address */
inline bool
HasScripts(const std::string &Html)
{
    static const char Space[] = " \t\r\n\f";
    size_t At = 0;

    while ((At = Html.find('<', At)) != std::string::npos)
    {
        At++;
        if (Html.compare(At, 3, "!--") == 0)
        {
            At = Html.find("-->", At + 3);
            if (At == std::string::npos)
                return false;
            continue;
        }
        if (SameText(Html, At, "script"))
            return true;
        if (At >= Html.size() || !((Html[At] | 0x20) >= 'a' && (Html[At] | 0x20) <= 'z'))
            continue;
        At = Html.find_first_of(" \t\r\n\f/>", At);
        while (At != std::string::npos && (At = Html.find_first_not_of(" \t\r\n\f/", At)) != std::string::npos && Html[At] != '>')
        {
            size_t Name = At, End = Html.find_first_of(" \t\r\n\f/>=", At + 1);
            size_t Equal = Html.find_first_not_of(Space, End == std::string::npos ? Html.size() : End);

            At = End;
            if (Equal == std::string::npos || Html[Equal] != '=')
                continue;
            At = Html.find_first_not_of(Space, Equal + 1);
            if (At == std::string::npos)
                return false;

            bool Quoted = Html[At] == '"' || Html[At] == '\'';
            size_t Value = At + Quoted;

            At = Quoted ? Html.find(Html[At], Value) : Html.find_first_of(" \t\r\n\f>", Value);
            if (At == std::string::npos)
                return false;
            if ((SameText(Html, Name, "on") && End - Name > 2) ||
                SameText(Html, Html.find_first_not_of(Space, Value), "javascript:"))
            {
                return true;
            }
            At += Quoted;
        }
        if (At == std::string::npos)
            return false;
    }
    return false;
}

}
