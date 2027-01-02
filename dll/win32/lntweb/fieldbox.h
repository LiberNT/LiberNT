/*
 * PROJECT:     LiberNT Web View
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The caption of a button and the place of the edit window in a text field
 * COPYRIGHT:   Copyright 2026 Sabaoon Ullah <165472223+sabaoongfx@users.noreply.github.com>
 */

#pragma once

#include <string>

namespace lntweb
{

struct FieldLine
{
    int Top;
    int Height;
};

inline std::string
ButtonCaption(const std::string &Kind, const char *Value, const char *Alternate)
{
    if (Value && (*Value || Kind != "image"))
        return Value;
    if (Kind == "image")
        return Alternate ? Alternate : "Submit";
    return Kind == "reset" ? "Reset" : Kind == "submit" ? "Submit" : "";
}

inline FieldLine
CenterLine(int Top, int Height, int LineHeight)
{
    if (LineHeight <= 0 || LineHeight >= Height)
        return { Top, Height };
    return { Top + (Height - LineHeight) / 2, LineHeight };
}

}
