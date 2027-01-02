/*
 * PROJECT:     LiberNT Web View
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Scrolling of the boxes inside a page
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <litehtml.h>
#include <litehtml/render_item.h>
#include <algorithm>
#include <cassert>
#include <cstdint>
#include <limits>
#include <map>
#include <memory>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#define LNTWEB_WHEEL_TIMEOUT 1500
#define LNTWEB_WHEEL_MOVE_DELAY 100
#define LNTWEB_KEY_LINE 40
#define LNTWEB_KEY_END 1000000000

namespace lntweb
{

struct TextBox
{
    /* the data-lntid of the last element before the text, empty for a text at the start */
    std::string After;
    litehtml::position Box;
};

struct PagePoint
{
    litehtml::pixel_t X, Y, ClientX, ClientY;
};

template <typename Test>
inline litehtml::element::ptr
BoxAt(const std::shared_ptr<litehtml::document> &Document, const PagePoint &At, Test Wanted)
{
    if (!Document || !Document->root_render())
        return nullptr;
    return Document->root_render()->get_element_by_point(At.X, At.Y, At.ClientX, At.ClientY, At.X, At.Y,
        [&Wanted](const std::shared_ptr<litehtml::render_item> &Item) -> bool { return Wanted(Item); });
}

/* The box under the pointer that a turn of the wheel scrolls. Turns that follow each other stay with the same box. */
class WheelTarget
{
public:
    enum class Result { Nothing, Box, Page };

    Result Turn(const std::shared_ptr<litehtml::document> &Document, const PagePoint &At, litehtml::pixel_t Right,
                litehtml::pixel_t Down, bool PageMoves, uint64_t Now)
    {
        assert((Right.value() != 0) != (Down.value() != 0));
        auto Scrolls = [Right, Down](const std::shared_ptr<litehtml::render_item> &Item)
        {
            return Right.value() != 0 ? Item->is_h_scrollable(Right) : Item->is_v_scrollable(Down);
        };
        litehtml::element::ptr Box = m_Box.lock();

        if (m_Active && (Now - m_Turned > LNTWEB_WHEEL_TIMEOUT || (m_Moved && Now - m_MovedAt >= LNTWEB_WHEEL_MOVE_DELAY) ||
                         (!m_OnPage && (!Box || !Box->get_render_item()))))
        {
            End();
        }
        if (!m_Active)
        {
            Box = BoxAt(Document, At, Scrolls);
            if (!Box && !PageMoves)
                return Result::Nothing;
            m_Active = true;
            m_OnPage = !Box;
            m_Box = Box;
        }
        else if (m_OnPage ? !PageMoves : !Scrolls(Box->get_render_item()))
        {
            return Result::Nothing;
        }
        m_Turned = Now;
        m_Moved = false;
        if (m_OnPage)
            return Result::Page;
        if (Right.value() != 0)
            Box->h_scroll(Right);
        else
            Box->v_scroll(Down);
        return Result::Box;
    }

    void Move(const std::shared_ptr<litehtml::document> &Document, const PagePoint &At, uint64_t Now)
    {
        if (!m_Active)
            return;
        litehtml::element::ptr Box = m_Box.lock();
        if (!m_OnPage && (!Box || BoxAt(Document, At, [&Box](const std::shared_ptr<litehtml::render_item> &Item)
                                        { return Item->src_el() == Box; }) != Box))
        {
            End();
        }
        else if (!m_Moved && Now - m_Turned >= LNTWEB_WHEEL_MOVE_DELAY)
        {
            m_Moved = true;
            m_MovedAt = Now;
        }
    }

    void End()
    {
        m_Active = m_OnPage = m_Moved = false;
        m_Box.reset();
    }

    litehtml::element::ptr Box() const { return m_Box.lock(); }

    void Replace(const litehtml::element::ptr &Box)
    {
        assert(m_Active && !m_OnPage && Box);
        m_Box = Box;
    }

private:
    std::weak_ptr<litehtml::element> m_Box;
    uint64_t m_Turned = 0, m_MovedAt = 0;
    bool m_Active = false, m_OnPage = false, m_Moved = false;
};

/* How far a key scrolls a view of this height. Keys has 1 for Shift, 2 for Ctrl and 4 for Alt. */
inline bool
KeyDistance(int Code, int Keys, int Height, int &Right, int &Down)
{
    const int Page = std::max(Height * 7 / 8, 1);

    Right = Down = 0;
    if (Keys != 0 && !(Keys == 1 && Code == 0x20) && !(Keys == 2 && (Code == 0x23 || Code == 0x24)))
        return false;
    switch (Code)
    {
        case 0x20: Down = Keys == 1 ? -Page : Page; return true;
        case 0x21: Down = -Page; return true;
        case 0x22: Down = Page; return true;
        case 0x23: Down = LNTWEB_KEY_END; return true;
        case 0x24: Down = -LNTWEB_KEY_END; return true;
        case 0x25: Right = -LNTWEB_KEY_LINE; return true;
        case 0x26: Down = -LNTWEB_KEY_LINE; return true;
        case 0x27: Right = LNTWEB_KEY_LINE; return true;
        case 0x28: Down = LNTWEB_KEY_LINE; return true;
    }
    return false;
}

/* The box that was clicked last. Keys scroll it, or a box around it once it is at its end. */
class KeyTarget
{
public:
    void Click(const std::shared_ptr<litehtml::document> &Document, const PagePoint &At)
    {
        m_Box = BoxAt(Document, At, [](const std::shared_ptr<litehtml::render_item> &Item)
                      { return Item->can_scroll_vertically() || Item->can_scroll_horizontally(); });
    }

    bool Press(int Code, int Keys)
    {
        litehtml::element::ptr Box = m_Box.lock();

        for (auto Item = Box ? Box->get_render_item() : nullptr; Item; Item = Item->parent())
        {
            const int Height = (int)(Item->pos().height + Item->get_paddings().height());
            int Right, Down;

            if (!Item->uses_overflow_scroll_view())
                continue;
            if (!KeyDistance(Code, Keys, Height, Right, Down))
                return false;
            if (Right != 0 && Item->is_h_scrollable((litehtml::pixel_t)Right))
                return Item->h_scroll((litehtml::pixel_t)Right).value() != 0;
            if (Down != 0 && Item->is_v_scrollable((litehtml::pixel_t)Down))
                return Item->v_scroll((litehtml::pixel_t)Down).value() != 0;
        }
        return false;
    }

    litehtml::element::ptr Box() const { return m_Box.lock(); }
    void Replace(const litehtml::element::ptr &Box) { m_Box = Box; }

private:
    std::weak_ptr<litehtml::element> m_Box;
};

/* Scroll positions by element, for the documents that a page with scripts goes through */
class BoxPositions
{
public:
    void Save(const std::shared_ptr<litehtml::document> &Document)
    {
        if (Document && Document->root())
            Walk(Document->root(), true);
    }

    void Restore(const std::shared_ptr<litehtml::document> &Document)
    {
        if (!m_Places.empty() && Document && Document->root())
            Walk(Document->root(), false);
    }

    void Clear()
    {
        m_Places.clear();
        m_Moved.clear();
    }

    /* The boxes whose position changed between the calls of Save() */
    std::vector<std::string> TakeMoved() { return std::exchange(m_Moved, {}); }

private:
    struct Place
    {
        litehtml::pixel_t Left = 0, Top = 0;
    };

    void Walk(const litehtml::element::ptr &Element, bool Saving)
    {
        const char *Id = Element->get_attr("data-lntid");
        std::shared_ptr<litehtml::render_item> Item = Id ? Element->get_render_item() : nullptr;

        if (Item && Item->uses_overflow_scroll_view())
        {
            litehtml::pixel_t Left = Item->get_scroll_left(), Top = Item->get_scroll_top();
            auto Found = m_Places.find(Id);

            if (!Saving && Found != m_Places.end())
            {
                Item->h_scroll(Found->second.Left - Left);
                Item->v_scroll(Found->second.Top - Top);
            }
            else if (Saving)
            {
                const Place Old = Found != m_Places.end() ? Found->second : Place();

                if (Old.Left != Left || Old.Top != Top)
                    m_Moved.push_back(Id);
                if (Left.value() != 0 || Top.value() != 0)
                    m_Places[Id] = { Left, Top };
                else if (Found != m_Places.end())
                    m_Places.erase(Found);
            }
        }
        for (const auto &Child : Element->children())
            Walk(Child, Saving);
    }

    std::map<std::string, Place> m_Places;
    std::vector<std::string> m_Moved;
};

/* The padding box of an element, the size of what it holds and how far that is scrolled */
struct ScrollArea
{
    double ClientWidth = 0, ClientHeight = 0, ScrollWidth = 0, ScrollHeight = 0, Left = 0, Top = 0;
    double ClientLeft = 0, ClientTop = 0;
};

using ScrollAreas = std::unordered_map<const litehtml::element *, ScrollArea>;

class ScrollAreaWalk
{
public:
    explicit ScrollAreaWalk(ScrollAreas &Areas) : m_Areas(Areas) {}

    void Walk(const litehtml::element::ptr &Element)
    {
        Extent Flow, Absolute;
        Visit(Element, Flow, Absolute);
    }

private:
    struct Extent
    {
        double Right = -std::numeric_limits<double>::infinity(), Bottom = -std::numeric_limits<double>::infinity();

        void Add(double NewRight, double NewBottom)
        {
            Right = std::max(Right, NewRight);
            Bottom = std::max(Bottom, NewBottom);
        }
    };

    /* Flow and Absolute take how far the element reaches for the boxes around it; an absolutely positioned
       element counts for its containing block only */
    void Visit(const litehtml::element::ptr &Element, Extent &Flow, Extent &Absolute)
    {
        std::shared_ptr<litehtml::render_item> Item = Element->get_render_item();
        litehtml::style_display Display = Element->css().get_display();
        litehtml::element_position Position = Element->css().get_position();
        Extent Inside, InsideAbsolute;

        if (Display == litehtml::display_none)
            return;
        for (const auto &Child : Element->children())
            Visit(Child, Inside, InsideAbsolute);
        if (Item && (Position != litehtml::element_position_static || Item->has_transform()))
        {
            Inside.Add(InsideAbsolute.Right, InsideAbsolute.Bottom);
            InsideAbsolute = Extent();
        }
        Absolute.Add(InsideAbsolute.Right, InsideAbsolute.Bottom);
        if (Item && (Display == litehtml::display_inline || Display == litehtml::display_inline_text))
        {
            Item->get_rendering_boxes([&Inside](const litehtml::position &Box)
                                      { Inside.Add((double)Box.right(), (double)Box.bottom()); }, false);
        }
        else if (Item)
        {
            litehtml::position Box = Element->get_placement();

            Box += Item->get_paddings();
            ScrollArea &Area = m_Areas[Element.get()];
            Area.ClientWidth = (double)Box.width;
            Area.ClientHeight = (double)Box.height;
            Area.ClientLeft = (double)Item->get_borders().left;
            Area.ClientTop = (double)Item->get_borders().top;
            if (Item->uses_overflow_scroll_view())
            {
                Area.ScrollWidth = Area.ClientWidth + (double)(Item->get_max_h_scroll() - Item->get_min_h_scroll());
                Area.ScrollHeight = Area.ClientHeight + (double)Item->get_max_v_scroll();
                Area.Left = (double)Item->get_scroll_left();
                Area.Top = (double)Item->get_scroll_top();
            }
            else
            {
                Area.ScrollWidth = std::max(Area.ClientWidth, Inside.Right - (double)Box.left());
                Area.ScrollHeight = std::max(Area.ClientHeight, Inside.Bottom - (double)Box.top());
            }
            Box += Item->get_borders();
            Inside = { Item->clips_overflow_x() ? (double)Box.right() : std::max(Inside.Right, (double)Box.right()),
                       Item->clips_overflow_y() ? (double)Box.bottom() : std::max(Inside.Bottom, (double)Box.bottom()) };
        }
        if (Position == litehtml::element_position_absolute)
            Absolute.Add(Inside.Right, Inside.Bottom);
        else if (Position != litehtml::element_position_fixed)
            Flow.Add(Inside.Right, Inside.Bottom);
    }

    ScrollAreas &m_Areas;
};

inline ScrollAreas
MeasureScrollAreas(const std::shared_ptr<litehtml::document> &Document)
{
    ScrollAreas Areas;

    if (Document && Document->root())
        ScrollAreaWalk(Areas).Walk(Document->root());
    return Areas;
}

/* The part of a box that the boxes around it leave visible, in the coordinates of get_placement() */
inline litehtml::position
VisiblePart(const litehtml::element::ptr &Element, const litehtml::position &Box)
{
    std::shared_ptr<litehtml::render_item> Item = Element ? Element->get_render_item() : nullptr;
    litehtml::pixel_t Left = Box.left(), Top = Box.top(), Right = Box.right(), Bottom = Box.bottom();

    if (!Item || Item->is_viewport_fixed())
        return Box;
    litehtml::element_position Position = Item->css().get_position();
    bool Applies = Position != litehtml::element_position_absolute && Position != litehtml::element_position_fixed;
    for (auto Outer = Item->parent(); Outer; Outer = Outer->parent())
    {
        litehtml::element_position Outside = Outer->css().get_position();

        if (Outer->has_transform() ||
            (Position != litehtml::element_position_fixed && Outside != litehtml::element_position_static))
        {
            Applies = true;
        }
        if (Applies && (Outer->clips_overflow_x() || Outer->clips_overflow_y()))
        {
            litehtml::position Clip = Outer->get_placement();

            Clip += Outer->get_paddings();
            if (Outer->clips_overflow_x())
            {
                Left = std::max(Left, Clip.left());
                Right = std::min(Right, Clip.right());
            }
            if (Outer->clips_overflow_y())
            {
                Top = std::max(Top, Clip.top());
                Bottom = std::min(Bottom, Clip.bottom());
            }
        }
        if (Applies && (Outside == litehtml::element_position_absolute || Outside == litehtml::element_position_fixed))
        {
            Position = Outside;
            Applies = false;
        }
        if (Outer->is_viewport_fixed())
            break;
    }
    if (Right <= Left || Bottom <= Top)
        return { Left, Top, 0, 0 };
    return { Left, Top, Right - Left, Bottom - Top };
}

}
