/*
 * PROJECT:     LiberNT theme engine
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     SVG images of a theme: colour scheme stylesheet, element lookup and element rendering
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "lntthemep.h"

#include <lunasvg.h>

#include <cmath>
#include <cstring>

namespace LntTheme
{

void
Pixels::Resize(INT NewWidth, INT NewHeight)
{
    Width = NewWidth > 0 ? NewWidth : 0;
    Height = NewHeight > 0 ? NewHeight : 0;
    Data.assign((size_t)Width * Height, 0);
}

struct SvgImage::Impl
{
    std::unique_ptr<lunasvg::Document> Document;
    std::string Text;
};

SvgImage::SvgImage() : m_Impl(new Impl())
{
}

SvgImage::~SvgImage()
{
}

static std::string
ApplyStyleSheet(const std::string &Data, const std::string &StyleSheet)
{
    size_t Search = 0;

    if (StyleSheet.empty() || Data.find("current-color-scheme") == std::string::npos)
        return Data;
    while ((Search = Data.find("<style", Search)) != std::string::npos)
    {
        size_t TagEnd = Data.find('>', Search);
        size_t Close;
        std::string Tag;

        if (TagEnd == std::string::npos)
            break;
        Tag = Data.substr(Search, TagEnd - Search);
        if (Tag.find("\"current-color-scheme\"") == std::string::npos &&
            Tag.find("'current-color-scheme'") == std::string::npos)
        {
            Search = TagEnd;
            continue;
        }
        if (Data[TagEnd - 1] == '/')
            return Data.substr(0, TagEnd - 1) + ">" + StyleSheet + "</style>" + Data.substr(TagEnd + 1);
        Close = Data.find("</style>", TagEnd);
        if (Close == std::string::npos)
            break;
        return Data.substr(0, TagEnd + 1) + StyleSheet + Data.substr(Close);
    }
    return Data;
}

static std::unique_ptr<lunasvg::Document>
ParseDocument(const std::string &Text)
{
    std::unique_ptr<lunasvg::Document> Document = lunasvg::Document::loadFromData(Text.data(), Text.size());

    if (Document)
    {
        /* Plasma renders an image stretched over its box whatever its preserveAspectRatio says */
        for (auto &Image : Document->querySelectorAll("image"))
            Image.setAttribute("preserveAspectRatio", "none");
    }
    return Document;
}

bool
SvgImage::Load(const std::string &Data, const std::string &StyleSheet)
{
    std::string Text;

    if (Data.size() >= 2 && (unsigned char)Data[0] == 0x1F && (unsigned char)Data[1] == 0x8B)
    {
        if (!Gunzip(Data, Text))
            return false;
    }
    else
        Text = Data;
    m_Impl->Text = ApplyStyleSheet(Text, StyleSheet);
    m_Impl->Document = ParseDocument(m_Impl->Text);
    return m_Impl->Document != nullptr;
}

bool
SvgImage::HasElement(const std::string &Id) const
{
    return m_Impl->Document && !m_Impl->Document->getElementById(Id).isNull();
}

bool
SvgImage::ElementBox(const std::string &Id, Box &Result) const
{
    lunasvg::Element Element;
    lunasvg::Box Bounds;

    if (!m_Impl->Document)
        return false;
    Element = m_Impl->Document->getElementById(Id);
    if (Element.isNull())
        return false;
    Bounds = Element.getGlobalBoundingBox();
    Result = Box{ Bounds.x, Bounds.y, Bounds.w, Bounds.h };
    return true;
}

static lunasvg::Matrix
Then(const lunasvg::Matrix &First, const lunasvg::Matrix &Second)
{
    return lunasvg::Matrix(Second.a * First.a + Second.c * First.b, Second.b * First.a + Second.d * First.b,
                           Second.a * First.c + Second.c * First.d, Second.b * First.c + Second.d * First.d,
                           Second.a * First.e + Second.c * First.f + Second.e,
                           Second.b * First.e + Second.d * First.f + Second.f);
}

static void
RenderInto(lunasvg::Document *Document, const std::string &Id, Pixels &Target, double X, double Y, double Width,
           double Height)
{
    lunasvg::Element Element, Parent;
    lunasvg::Box Bounds;
    lunasvg::Matrix ToTarget, ParentMatrix;

    if (!Document || Target.Width <= 0 || Target.Height <= 0 || Width <= 0.0 || Height <= 0.0)
        return;
    Element = Document->getElementById(Id);
    if (Element.isNull())
        return;
    Bounds = Element.getGlobalBoundingBox();
    if (Bounds.w <= 0.0f || Bounds.h <= 0.0f)
        return;
    Parent = Element.parentElement();
    if (!Parent.isNull())
        ParentMatrix = Parent.getGlobalMatrix();
    ToTarget = lunasvg::Matrix((float)(Width / Bounds.w), 0, 0, (float)(Height / Bounds.h),
                               (float)(X - Bounds.x * Width / Bounds.w), (float)(Y - Bounds.y * Height / Bounds.h));
    lunasvg::Bitmap Bitmap((uint8_t *)Target.Data.data(), Target.Width, Target.Height, Target.Width * 4);
    Element.render(Bitmap, Then(ParentMatrix, ToTarget));
}

void
SvgImage::RenderElement(const std::string &Id, Pixels &Target, double X, double Y, double Width, double Height) const
{
    RenderInto(m_Impl->Document.get(), Id, Target, X, Y, Width, Height);
}

}
