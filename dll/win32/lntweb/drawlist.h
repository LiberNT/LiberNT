/*
 * PROJECT:     LiberNT Web View
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Finds the part of a window that a changed page draws differently
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <litehtml.h>
#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdint>
#include <string>
#include <type_traits>
#include <vector>

namespace lntweb
{

/* Stands for a drawing call with everything that decides what it draws */
class DrawMark
{
public:
    template <typename Number, typename = std::enable_if_t<std::is_arithmetic<Number>::value || std::is_enum<Number>::value>>
    DrawMark &operator<<(Number Value) { return Bytes(&Value, sizeof(Value)); }
    DrawMark &operator<<(litehtml::pixel_t Value) { return *this << Value.value(); }
    DrawMark &operator<<(const std::string &Text) { return (*this << Text.size()).Bytes(Text.data(), Text.size()); }
    DrawMark &operator<<(const litehtml::web_color &Color)
    {
        return *this << Color.red << Color.green << Color.blue << Color.alpha;
    }
    DrawMark &operator<<(const litehtml::pointF &Point) { return *this << Point.x << Point.y; }
    DrawMark &operator<<(const litehtml::position &Box) { return *this << Box.x << Box.y << Box.width << Box.height; }
    DrawMark &operator<<(const litehtml::border_radiuses &Radius)
    {
        return *this << Radius.top_left_x << Radius.top_left_y << Radius.top_right_x << Radius.top_right_y
                     << Radius.bottom_right_x << Radius.bottom_right_y << Radius.bottom_left_x << Radius.bottom_left_y;
    }
    DrawMark &operator<<(const litehtml::border &Side) { return *this << Side.width << Side.style << Side.color; }
    DrawMark &operator<<(const litehtml::borders &Sides)
    {
        return *this << Sides.left << Sides.top << Sides.right << Sides.bottom << Sides.radius;
    }
    DrawMark &operator<<(const litehtml::background_layer &Layer)
    {
        return *this << Layer.border_box << Layer.border_radius << Layer.clip_box << Layer.origin_box << Layer.repeat;
    }
    DrawMark &operator<<(const litehtml::background_layer::gradient_base &Gradient)
    {
        *this << Gradient.color_points.size() << Gradient.color_space << Gradient.hue_interpolation;
        for (const auto &Point : Gradient.color_points)
            *this << Point.offset << Point.color << Point.hint.has_value() << Point.hint.value_or(0);
        return *this;
    }

    uint64_t Value() const { return m_Value; }

private:
    DrawMark &Bytes(const void *Data, size_t Size)
    {
        for (size_t Index = 0; Index < Size; Index++)
            m_Value = (m_Value ^ ((const unsigned char *)Data)[Index]) * 1099511628211u;
        return *this;
    }

    uint64_t m_Value = 14695981039346656037u;
};

inline bool
IsSquare(const litehtml::border_radiuses &Radius)
{
    for (litehtml::pixel_t Side : { Radius.top_left_x, Radius.top_left_y, Radius.top_right_x, Radius.top_right_y,
                                    Radius.bottom_right_x, Radius.bottom_right_y, Radius.bottom_left_x, Radius.bottom_left_y })
    {
        if (Side.value() > 0)
            return false;
    }
    return true;
}

struct DrawArea
{
    int Left, Top, Right, Bottom;
};

/* The drawing calls of a page in their order. All boxes are places in the window, which begins at 0,0. */
class DrawList
{
public:
    DrawList(int Width, int Height) : m_Width((float)Width), m_Height((float)Height) {}

    void Add(const DrawMark &Mark, const litehtml::clipping *Clip, const litehtml::position &Box, float Margin)
    {
        Place Area = { Box.x.value() - Margin, Box.y.value() - Margin, Box.right().value() + Margin, Box.bottom().value() + Margin };
        DrawMark Moved = Mark;

        for (size_t Index = m_Moves.size(); Index-- > 0;)
        {
            const litehtml::transform_matrix &Move = m_Moves[Index];

            Area = Map(Move, Area);
            Moved << Move.xx << Move.yx << Move.xy << Move.yy << Move.x0 << Move.y0;
        }
        for (; Clip; Clip = Clip->parent())
        {
            const litehtml::position &Hole = Clip->pos();
            bool Placed = Clip->transform_depth() == 0;

            Moved << 'c' << (Placed && IsSquare(Clip->radius()) ? Limit(Hole, 1) : Hole) << Clip->radius()
                  << Clip->transform_depth() << Clip->clips_x() << Clip->clips_y();
            if (Placed && Clip->clips_x())
            {
                Area.Left = std::max(Area.Left, Hole.x.value() - 1);
                Area.Right = std::min(Area.Right, Hole.right().value() + 1);
            }
            if (Placed && Clip->clips_y())
            {
                Area.Top = std::max(Area.Top, Hole.y.value() - 1);
                Area.Bottom = std::min(Area.Bottom, Hole.bottom().value() + 1);
            }
        }
        if (!m_Groups.empty() && m_Groups.back().InMask)
            m_Items.push_back({ Moved.Value(), Place() });
        else if (Area.Left < std::min(Area.Right, m_Width) && Area.Top < std::min(Area.Bottom, m_Height) && Area.Right > 0 &&
                 Area.Bottom > 0)
            m_Items.push_back({ Moved.Value(), Area });
    }
    /* For what can change any part of the window */
    void Add(const DrawMark &Mark) { m_Items.push_back({ Mark.Value(), { 0, 0, m_Width, m_Height } }); }

    /* The calls up to EndGroup() are drawn as one, first those for a mask up to EndMask() */
    void BeginGroup(const DrawMark &Mark, bool Masked)
    {
        m_Groups.push_back({ m_Items.size(), m_Items.size() + 1, Masked });
        m_Items.push_back({ Mark.Value(), Place() });
    }
    void EndMask()
    {
        assert(!m_Groups.empty() && m_Groups.back().InMask);
        m_Groups.back().InMask = false;
        m_Groups.back().Contents = m_Items.size();
    }
    void EndGroup()
    {
        assert(!m_Groups.empty() && !m_Groups.back().InMask);
        const Group Whole = m_Groups.back();
        Place Area;

        for (size_t Index = Whole.Contents; Index < m_Items.size(); Index++)
            Area.Add(m_Items[Index].Area);
        for (size_t Index = Whole.First; Index < Whole.Contents; Index++)
            m_Items[Index].Area = Area;
        m_Items.push_back({ DrawMark().Value(), Area });
        m_Groups.pop_back();
    }

    void BeginTransform(const litehtml::transform_matrix &Matrix) { m_Moves.push_back(Matrix); }
    void EndTransform()
    {
        assert(!m_Moves.empty());
        m_Moves.pop_back();
    }

    /* A box without what lies outside of the window, except for a margin: a page that grows below it looks the same */
    litehtml::position Seen(const litehtml::position &Box, float Margin) const
    {
        return m_Moves.empty() ? Limit(Box, Margin) : Box;
    }

    /* A pixel outside of the area gets the same calls in the same order from both lists */
    static bool Changed(const DrawList &Old, const DrawList &New, DrawArea &Area)
    {
        const std::vector<Item> &A = Old.m_Items, &B = New.m_Items;
        size_t EndA = A.size(), EndB = B.size(), InA = 0, InB = 0;
        Place Different;

        while (EndA > 0 && EndB > 0 && A[EndA - 1].Mark == B[EndB - 1].Mark)
        {
            EndA--;
            EndB--;
        }
        while (InA < EndA || InB < EndB)
        {
            size_t SkipA = EndA - InA, SkipB = EndB - InB;

            for (size_t Skipped = 0; Skipped <= Reach && Skipped < EndA - InA + EndB - InB; Skipped++)
            {
                size_t Found = 0;

                while (Found <= Skipped && !(InA + Found < EndA && InB + Skipped - Found < EndB &&
                                             A[InA + Found].Mark == B[InB + Skipped - Found].Mark))
                {
                    Found++;
                }
                if (Found <= Skipped)
                {
                    SkipA = Found;
                    SkipB = Skipped - Found;
                    break;
                }
            }
            for (size_t Index = 0; Index < SkipA; Index++)
                Different.Add(A[InA + Index].Area);
            for (size_t Index = 0; Index < SkipB; Index++)
                Different.Add(B[InB + Index].Area);
            InA = std::min(InA + SkipA + 1, EndA);
            InB = std::min(InB + SkipB + 1, EndB);
        }
        Area = { (int)std::floor(std::max(Different.Left, 0.0f)), (int)std::floor(std::max(Different.Top, 0.0f)),
                 (int)std::ceil(std::min(Different.Right, New.m_Width)), (int)std::ceil(std::min(Different.Bottom, New.m_Height)) };
        return Area.Left < Area.Right && Area.Top < Area.Bottom;
    }

private:
    static const size_t Reach = 40;

    struct Place
    {
        float Left = 1e9f, Top = 1e9f, Right = -1e9f, Bottom = -1e9f;

        void Add(const Place &Other)
        {
            Left = std::min(Left, Other.Left);
            Top = std::min(Top, Other.Top);
            Right = std::max(Right, Other.Right);
            Bottom = std::max(Bottom, Other.Bottom);
        }
    };

    struct Item
    {
        uint64_t Mark;
        Place Area;
    };

    struct Group
    {
        size_t First, Contents;
        bool InMask;
    };

    static Place Map(const litehtml::transform_matrix &Move, const Place &Box)
    {
        Place Result;

        for (float X : { Box.Left, Box.Right })
        {
            for (float Y : { Box.Top, Box.Bottom })
            {
                float Right = (float)(Move.xx * X + Move.xy * Y + Move.x0), Down = (float)(Move.yx * X + Move.yy * Y + Move.y0);

                Result.Add({ Right - 1, Down - 1, Right + 1, Down + 1 });
            }
        }
        return Result;
    }

    static float Limit(float Value, float Size, float Margin) { return std::min(std::max(Value, -Margin), Size + Margin); }
    litehtml::position Limit(const litehtml::position &Box, float Margin) const
    {
        float Left = Limit(Box.x.value(), m_Width, Margin), Top = Limit(Box.y.value(), m_Height, Margin);

        return litehtml::position(Left, Top, Limit(Box.right().value(), m_Width, Margin) - Left,
                                  Limit(Box.bottom().value(), m_Height, Margin) - Top);
    }

    float m_Width, m_Height;
    std::vector<Item> m_Items;
    std::vector<Group> m_Groups;
    std::vector<litehtml::transform_matrix> m_Moves;
};

}
