/*
 * PROJECT:     LiberNT Web View
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Default page styles added to those of litehtml
 * COPYRIGHT:   Copyright 2026 Sabaoon Ullah <165472223+sabaoongfx@users.noreply.github.com>
 */

#pragma once

#include <litehtml.h>
#include <litehtml/render_item.h>
#include <vector>

#define LNTWEB_PAGE_CSS \
    "noscript { display: none !important }\n" \
    "[hidden], input[type=hidden] { display: none }\n" \
    "input, input[type=text], input[type=password], input[type=search], input[type=number], select, textarea { width: auto; height: auto; border: 1px solid #767676; border-radius: 2px; padding: 1px 2px; background-color: white; }\n" \
    "input[type=checkbox], input[type=radio], input[type=checkbox]:checked, input[type=radio]:checked { width: auto; height: auto; " \
    "border: none; padding: 0; margin: 3px 3px 3px 4px; background-color: transparent; }\n" \
    "input[type=submit], input[type=button], input[type=reset], input[type=image], button { border: 1px solid #767676; " \
    "border-radius: 3px; padding: 1px 6px; background-color: #efefef; color: black; }\n" \
    "input[disabled], select[disabled], textarea[disabled], button[disabled] { color: rgba(16, 16, 16, 0.3); " \
    "border-color: rgba(118, 118, 118, 0.3); }\n" \
    "input[type=submit][disabled], input[type=button][disabled], input[type=reset][disabled], button[disabled] { " \
    "background-color: rgba(239, 239, 239, 0.3); }\n" \
    "iframe { display: inline-block; border: 2px inset; }\n"

namespace lntweb
{

inline const wchar_t *
GenericFace(const std::string &Family)
{
    if (Family == "serif")
        return L"Times New Roman";
    if (Family == "sans-serif")
        return L"Arial";
    if (Family == "monospace")
        return L"Courier New";
    return nullptr;
}

inline std::vector<litehtml::position>
LineBoxes(const litehtml::element::ptr &Element)
{
    std::vector<litehtml::position> Boxes;

    std::shared_ptr<litehtml::render_item> Item = Element ? Element->get_render_item() : nullptr;

    if (Item)
        Item->get_rendering_boxes([&Boxes](const litehtml::position &Box) { Boxes.push_back(Box); }, false);
    return Boxes;
}

inline bool
IsClear(litehtml::element::ptr Element)
{
    for (; Element; Element = Element->parent())
    {
        if (Element->css().get_opacity() <= 0)
            return true;
    }
    return false;
}

}
