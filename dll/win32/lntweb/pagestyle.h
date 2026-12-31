/*
 * PROJECT:     LiberNT Web View
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Default page styles added to those of litehtml
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <litehtml.h>
#include <litehtml/render_item.h>
#include <algorithm>
#include <iterator>
#include <vector>

#define LNTWEB_PAGE_CSS \
    "noscript { display: none !important }\n" \
    "[hidden], input[type=hidden] { display: none }\n" \
    "input, input[type=text], input[type=password], input[type=search], input[type=number], select, textarea { width: auto; height: auto; border: 1px solid #767676; border-radius: 0; padding: 1px 2px; background-color: white; }\n" \
    "input[type=checkbox], input[type=radio], input[type=checkbox]:checked, input[type=radio]:checked { width: auto; height: auto; " \
    "border: none; padding: 0; margin: 3px 3px 3px 4px; background-color: transparent; }\n" \
    "input[type=submit], input[type=button], input[type=reset], input[type=image], button { border: 1px solid #767676; " \
    "border-radius: 0; padding: 1px 6px; background-color: #efefef; color: black; }\n" \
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

/* Browsers round the corners of a field only while the page leaves its border and background alone */
inline void
RoundPlainField(litehtml::css_properties &Style)
{
    static const litehtml::web_color Plain[] = { { 0xFF, 0xFF, 0xFF }, { 0xEF, 0xEF, 0xEF }, { 0xD0, 0xD0, 0xD7 },
                                                 { 0xEF, 0xEF, 0xEF, 0x4C } };
    litehtml::css_borders Borders = Style.get_borders();
    litehtml::css_border_radius &Radius = Borders.radius;
    const litehtml::background &Back = Style.get_bg();
    bool Known = Back.m_image.empty();

    for (const litehtml::css_border *Side : { &Borders.left, &Borders.top, &Borders.right, &Borders.bottom })
    {
        Known = Known && Side->style == litehtml::border_style_solid && Side->width.val() == 1 && Side->color.red == 0x76 &&
                Side->color.green == 0x76 && Side->color.blue == 0x76;
    }
    if (!Known || std::find(std::begin(Plain), std::end(Plain), Back.m_color) == std::end(Plain))
        return;
    for (litehtml::css_length *Corner : { &Radius.top_left_x, &Radius.top_left_y, &Radius.top_right_x, &Radius.top_right_y,
                                          &Radius.bottom_left_x, &Radius.bottom_left_y, &Radius.bottom_right_x, &Radius.bottom_right_y })
    {
        if (Corner->val() == 0)
            *Corner = litehtml::css_length(3, litehtml::css_units_px);
    }
    Style.set_borders(Borders);
}

/* The color behind the text of an element; images are not looked at */
inline litehtml::web_color
ColorBehind(litehtml::element::ptr Element)
{
    float Left = 1, Red = 0, Green = 0, Blue = 0;

    for (; Element && Left > 0; Element = Element->parent())
    {
        const litehtml::web_color &Color = Element->css().get_bg().m_color;
        float Part = Left * Color.alpha / 255;

        Red += Part * Color.red;
        Green += Part * Color.green;
        Blue += Part * Color.blue;
        Left -= Part;
    }
    return litehtml::web_color((litehtml::byte)(Red + Left * 255 + 0.5f), (litehtml::byte)(Green + Left * 255 + 0.5f),
                               (litehtml::byte)(Blue + Left * 255 + 0.5f));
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
