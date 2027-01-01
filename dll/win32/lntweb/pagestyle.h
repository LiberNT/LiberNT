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
#include "scrollboxes.h"

#define LNTWEB_FIELD_BORDER 767676
#define LNTWEB_FIELD_BACK FFFFFF
#define LNTWEB_BUTTON_BACK EFEFEF
#define LNTWEB_BUTTON_HOT D0D0D7
#define LNTWEB_CSS_TEXT(Digits) "#" #Digits
#define LNTWEB_CSS_COLOR(Digits) LNTWEB_CSS_TEXT(Digits)
#define LNTWEB_HEX_NUMBER(Digits) 0x##Digits
#define LNTWEB_HEX_COLOR(Digits) lntweb::FromHex(LNTWEB_HEX_NUMBER(Digits))

#define LNTWEB_PAGE_CSS \
    "noscript { display: none !important }\n" \
    "[hidden], input[type=hidden] { display: none }\n" \
    "[data-lnt-scroll] { overflow: scroll; }\n" \
    "input, input[type=text], input[type=password], input[type=search], input[type=number], select, textarea { width: auto; height: auto; border: 1px solid " LNTWEB_CSS_COLOR(LNTWEB_FIELD_BORDER) "; border-radius: 0; padding: 1px 2px; background-color: " LNTWEB_CSS_COLOR(LNTWEB_FIELD_BACK) "; }\n" \
    "input[type=checkbox], input[type=radio], input[type=checkbox]:checked, input[type=radio]:checked { width: auto; height: auto; " \
    "border: none; padding: 0; margin: 3px 3px 3px 4px; background-color: transparent; }\n" \
    "input[type=submit], input[type=button], input[type=reset], input[type=image], button { border: 1px solid " LNTWEB_CSS_COLOR(LNTWEB_FIELD_BORDER) "; " \
    "border-radius: 0; padding: 1px 6px; background-color: " LNTWEB_CSS_COLOR(LNTWEB_BUTTON_BACK) "; color: black; }\n" \
    "input[type=submit]:hover, input[type=button]:hover, input[type=reset]:hover { background-color: " LNTWEB_CSS_COLOR(LNTWEB_BUTTON_HOT) "; }\n" \
    "input[disabled], select[disabled], textarea[disabled], button[disabled] { color: rgba(16, 16, 16, 0.3); " \
    "border-color: rgba(118, 118, 118, 0.3); }\n" \
    "input[type=submit][disabled], input[type=button][disabled], input[type=reset][disabled], button[disabled] { " \
    "background-color: rgba(239, 239, 239, 0.3); }\n" \
    "iframe { display: inline-block; border: 2px inset; }\n" \
    "[data-lnt-box=shut] { display: none !important }\n" \
    "[data-lnt-box=closed] { display: none }\n" \
    "[data-lnt-box=block] { display: block }\n" \
    "[data-lnt-box=open], [data-lnt-box=modal] { display: block; position: absolute; left: 0; right: 0; width: fit-content; height: fit-content; " \
    "margin: auto; border: 3px solid black; padding: 16px; background-color: white; color: black; }\n" \
    "[data-lnt-box=modal] { position: fixed; top: 0; bottom: 0; z-index: 2147483647; }\n"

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

/* The boxes of the texts directly inside an element, one for each line that a text takes */
inline std::vector<TextBox>
TextBoxes(const litehtml::element::ptr &Element)
{
    std::vector<TextBox> Boxes;
    std::string After;

    for (const auto &Child : Element->children())
    {
        if (const char *Id = Child->get_attr("data-lntid"))
            After = Id;
        std::shared_ptr<litehtml::render_item> Item = Child->is_text() ? Child->get_render_item() : nullptr;
        if (!Item || Item->skip())
            continue;
        litehtml::position Place = Child->get_placement();
        if (Place.width <= (litehtml::pixel_t)0)
            continue;
        if (!Boxes.empty() && Boxes.back().After == After && Boxes.back().Box.y == Place.y && Boxes.back().Box.right() <= Place.x)
            Boxes.back().Box.width = Place.right() - Boxes.back().Box.x;
        else
            Boxes.push_back({ After, Place });
    }
    return Boxes;
}

inline litehtml::web_color
FromHex(unsigned Hex)
{
    return litehtml::web_color((litehtml::byte)(Hex >> 16), (litehtml::byte)(Hex >> 8), (litehtml::byte)Hex);
}

/* The colors of disabled fields only differ in their alpha */
inline bool
SameColor(const litehtml::web_color &Left, const litehtml::web_color &Right)
{
    return Left.red == Right.red && Left.green == Right.green && Left.blue == Right.blue;
}

/* Browsers round the corners of a field only while the page leaves its border and background alone */
inline void
RoundPlainField(litehtml::css_properties &Style)
{
    static const litehtml::web_color Plain[] = { LNTWEB_HEX_COLOR(LNTWEB_FIELD_BACK), LNTWEB_HEX_COLOR(LNTWEB_BUTTON_BACK),
                                                 LNTWEB_HEX_COLOR(LNTWEB_BUTTON_HOT) };
    const litehtml::web_color Line = LNTWEB_HEX_COLOR(LNTWEB_FIELD_BORDER);
    litehtml::css_borders Borders = Style.get_borders();
    litehtml::css_border_radius &Radius = Borders.radius;
    const litehtml::background &Back = Style.get_bg();
    bool Known = Back.m_image.empty();

    for (const litehtml::css_border *Side : { &Borders.left, &Borders.top, &Borders.right, &Borders.bottom })
    {
        Known = Known && Side->style == litehtml::border_style_solid && Side->width.val() == 1 && SameColor(Side->color, Line);
    }
    if (!Known || std::none_of(std::begin(Plain), std::end(Plain),
                               [&Back](const litehtml::web_color &Color) { return Back.m_color.alpha && SameColor(Back.m_color, Color); }))
    {
        return;
    }
    for (litehtml::css_length *Corner : { &Radius.top_left_x, &Radius.top_left_y, &Radius.top_right_x, &Radius.top_right_y,
                                          &Radius.bottom_left_x, &Radius.bottom_left_y, &Radius.bottom_right_x, &Radius.bottom_right_y })
    {
        if (Corner->val() == 0)
            *Corner = litehtml::css_length(3, litehtml::css_units_px);
    }
    Style.set_borders(Borders);
}

/* TODO: background images are not looked at */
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
