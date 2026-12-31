/*
 * PROJECT:     LiberNT Web View
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Form fields laid out as replaced elements and shown as native controls
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "lntwebp.h"
#include "fieldbox.h"
#include "pagestyle.h"

#include <render_control.h>
#include <cmath>
#include <cstring>

namespace lntweb
{

static std::string
Lower(const char *Text)
{
    std::string Result = Text ? Text : "";
    for (auto &Character : Result)
        Character = (char)tolower((unsigned char)Character);
    return Result;
}

std::string
Control::Type() const
{
    const char *Tag = get_tagName();

    if (Tag && strcmp(Tag, "select") == 0)
        return "select";
    if (Tag && strcmp(Tag, "textarea") == 0)
        return "textarea";
    std::string Kind = Lower(get_attr("type", "text"));
    return Kind.empty() ? "text" : Kind;
}

bool
Control::IsButton() const
{
    std::string Kind = Type();
    return Kind == "submit" || Kind == "button" || Kind == "reset" || Kind == "image";
}

bool
Control::IsTextLine() const
{
    std::string Kind = Type();
    return IsField() && Kind != "checkbox" && Kind != "radio" && Kind != "select" && Kind != "textarea";
}

bool
Control::IsField() const
{
    std::string Kind = Type();
    return Kind != "hidden" && !IsButton() && Kind != "file";
}

std::string
Control::Caption() const
{
    return ButtonCaption(Type(), get_attr("value"), get_attr("alt"));
}

bool
Control::is_replaced() const
{
    return true;
}

void
Control::get_content_size(litehtml::size &Size, litehtml::pixel_t)
{
    const litehtml::font_metrics &Metrics = css().get_font_metrics();
    litehtml::document::ptr Document = get_document();
    litehtml::pixel_t Height = Metrics.height.value() > 0 ? Metrics.height.value() : 16;
    litehtml::pixel_t Char = Metrics.ch_width.value() > 0 ? Metrics.ch_width.value() : Height.value() / 2;
    std::string Kind = Type();

    if (Kind == "checkbox" || Kind == "radio")
    {
        Size.width = Size.height = std::max<litehtml::pixel_t>(13, std::round((float)Metrics.font_size * 0.9f));
    }
    else if (Kind == "select")
    {
        litehtml::pixel_t Widest = 4 * Char;
        for (const auto &Child : children())
        {
            std::string Text;
            Child->get_text(Text);
            if (Document && css().get_font())
                Widest = std::max(Widest, Document->container()->text_width(Text.c_str(), css().get_font()));
        }
        Size.width = Widest + Height + 12;
        Size.height = Height + 6;
    }
    else if (Kind == "textarea")
    {
        int Columns = atoi(get_attr("cols", "20")), Rows = atoi(get_attr("rows", "2"));
        Size.width = std::max(Columns, 1) * Char + 8;
        Size.height = std::max(Rows, 1) * Height + 6;
    }
    else if (IsButton())
    {
        std::string Text = Caption();
        litehtml::pixel_t Width = (Document && css().get_font())
                                      ? Document->container()->text_width(Text.c_str(), css().get_font())
                                      : (int)Text.size() * Char;
        Size.width = Width;
        Size.height = Height;
    }
    else
    {
        int Columns = atoi(get_attr("size", "20"));
        Size.width = std::max(Columns, 1) * Char + 8;
        Size.height = Height;
    }
}

void
Control::compute_styles(bool Recursive)
{
    litehtml::html_tag::compute_styles(Recursive);
    if (IsButton() || IsTextLine())
        RoundPlainField(css());
}

void
ButtonBox::compute_styles(bool Recursive)
{
    litehtml::el_button::compute_styles(Recursive);
    RoundPlainField(css());
}

litehtml::control_type
Control::get_control_type() const
{
    static const std::map<std::string, litehtml::control_type> Kinds =
    {
        { "select", litehtml::control_type::select },     { "textarea", litehtml::control_type::textarea },
        { "checkbox", litehtml::control_type::checkbox }, { "radio", litehtml::control_type::radio },
        { "submit", litehtml::control_type::submit },     { "button", litehtml::control_type::button },
        { "reset", litehtml::control_type::reset },       { "image", litehtml::control_type::image },
        { "number", litehtml::control_type::number },     { "password", litehtml::control_type::password },
        { "search", litehtml::control_type::search },
    };
    auto Found = Kinds.find(Type());

    return Found == Kinds.end() ? litehtml::control_type::text : Found->second;
}

litehtml::pixel_t
Control::centered_text_line_height() const
{
    litehtml::control_type Kind = get_control_type();

    if (Kind == litehtml::control_type::checkbox || Kind == litehtml::control_type::radio ||
        Kind == litehtml::control_type::textarea)
    {
        return 0;
    }
    return css().get_font_metrics().height;
}

void
Control::draw(litehtml::uint_ptr Hdc, litehtml::pixel_t X, litehtml::pixel_t Y, const litehtml::position *Clip,
              const litehtml::clipping *Chain, const std::shared_ptr<litehtml::render_item> &RenderItem)
{
    litehtml::html_tag::draw(Hdc, X, Y, Clip, Chain, RenderItem);
    if (!IsButton() || !css().get_font())
        return;

    litehtml::document::ptr Document = get_document();
    litehtml::position Box = RenderItem->pos();
    std::string Text = Caption();
    litehtml::pixel_t Width = Document->container()->text_width(Text.c_str(), css().get_font());
    const litehtml::font_metrics &Metrics = css().get_font_metrics();

    Box.x += X;
    Box.y += Y;
    litehtml::position Line(Box.x + (Box.width - Width) / 2, Box.y + (Box.height - Metrics.height) / 2, Width,
                            Metrics.height);
    litehtml::draw_text_opt Options;

    Options.font = css().get_font();
    Options.color = css().get_color();
    Options.pos = Line;
    Options.clip = Chain;
    Document->container()->draw_text(Hdc, Text.c_str(), Options);
}

std::shared_ptr<litehtml::render_item>
Control::create_render_item(const std::shared_ptr<litehtml::render_item> &Parent)
{
    auto Item = std::make_shared<litehtml::render_item_control>(shared_from_this());
    Item->parent(Parent);
    return Item;
}

bool
FrameBox::is_replaced() const
{
    return true;
}

void
FrameBox::get_content_size(litehtml::size &Size, litehtml::pixel_t)
{
    Size.width = 300;
    Size.height = 150;
}

void
FrameBox::parse_attributes()
{
    const char *Value = get_attr("width");

    if (Value)
        map_to_dimension_property(litehtml::_width_, Value);
    Value = get_attr("height");
    if (Value)
        map_to_dimension_property(litehtml::_height_, Value);
    litehtml::html_tag::parse_attributes();
}

std::shared_ptr<litehtml::render_item>
FrameBox::create_render_item(const std::shared_ptr<litehtml::render_item> &Parent)
{
    auto Item = std::make_shared<litehtml::render_item_control>(shared_from_this());
    Item->parent(Parent);
    return Item;
}

}
