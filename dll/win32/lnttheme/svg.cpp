/*
 * PROJECT:     LiberNT theme engine
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     SVG images of a theme: colour scheme stylesheet, element lookup and element rendering
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "lntthemep.h"

#include <lunasvg.h>

#include <algorithm>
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

struct SizeHint
{
    std::string Id;
    std::string Base;
    INT Width;
    INT Height;
};

struct SvgImage::Impl
{
    std::unique_ptr<lunasvg::Document> Document;
    std::string Text;
    std::vector<SizeHint> SizeHints;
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
    m_Impl->SizeHints.clear();
    if (!m_Impl->Document)
        return false;
    CollectSizeHints();
    return true;
}

static bool
IsSpace(char Character)
{
    return Character == ' ' || Character == '\t' || Character == '\n' || Character == '\r' || Character == '\v' ||
           Character == '\f';
}

static size_t
SizeHintedPrefix(const std::string &Id)
{
    size_t At = 0;

    for (int Part = 0; Part < 2; Part++)
    {
        size_t Start = At;

        while (At < Id.size() && Id[At] >= '0' && Id[At] <= '9')
            At++;
        if (At == Start || At >= Id.size() || Id[At] != '-')
            return 0;
        At++;
    }
    return At;
}

void
SvgImage::CollectSizeHints()
{
    const std::string &Text = m_Impl->Text;
    size_t At = 0;

    while ((At = Text.find("id", At)) != std::string::npos)
    {
        size_t Scan = At + 2, Close;
        std::string Id;
        Box Bounds;
        char Quote;

        At++;
        while (Scan < Text.size() && IsSpace(Text[Scan]))
            Scan++;
        if (Scan >= Text.size() || Text[Scan] != '=')
            continue;
        Scan++;
        while (Scan < Text.size() && IsSpace(Text[Scan]))
            Scan++;
        if (Scan >= Text.size() || (Text[Scan] != '"' && Text[Scan] != '\''))
            continue;
        Quote = Text[Scan++];
        Close = Scan;
        while (Close < Text.size() && Text[Close] != Quote && Text[Close] != '\n')
            Close++;
        if (Close >= Text.size() || Text[Close] != Quote)
            continue;
        Id = Text.substr(Scan, Close - Scan);
        if (!SizeHintedPrefix(Id))
            continue;
        At = Close + 1;
        if (!ElementBox(Id, Bounds) || Bounds.Width <= 0.0 || Bounds.Height <= 0.0)
            continue;
        if (std::any_of(m_Impl->SizeHints.begin(), m_Impl->SizeHints.end(),
                        [&Id](const SizeHint &Hint) { return Hint.Id == Id; }))
            continue;
        m_Impl->SizeHints.push_back(SizeHint{ Id, Id.size() > SizeHintedPrefix(Id) ? Id.substr(SizeHintedPrefix(Id)) : Id,
                                              (INT)(Bounds.Width + 0.5), (INT)(Bounds.Height + 0.5) });
    }
}

std::string
SvgImage::FitElement(const std::string &Id, INT Width, INT Height) const
{
    const SizeHint *Best = nullptr;
    std::string Fit;

    if (Id.empty() || Width <= 0 || Height <= 0)
        return Id;
    for (const SizeHint &Hint : m_Impl->SizeHints)
    {
        if (Hint.Base != Id || Hint.Width < Width || Hint.Height < Height)
            continue;
        if (!Best || (LONGLONG)Best->Width * Best->Height > (LONGLONG)Hint.Width * Hint.Height)
            Best = &Hint;
    }
    if (!Best)
        return Id;
    Fit = std::to_string(Best->Width) + "-" + std::to_string(Best->Height) + "-" + Id;
    return HasElement(Fit) ? Fit : Id;
}

std::string
SvgImage::FitElementWithin(const std::string &Id, INT Limit, INT &Width, INT &Height) const
{
    const SizeHint *Best = nullptr, *Smallest = nullptr;

    for (const SizeHint &Hint : m_Impl->SizeHints)
    {
        if (Hint.Base != Id)
            continue;
        if (!Smallest || (LONGLONG)Hint.Width * Hint.Height < (LONGLONG)Smallest->Width * Smallest->Height)
            Smallest = &Hint;
        if (Hint.Width <= Limit && Hint.Height <= Limit &&
            (!Best || (LONGLONG)Hint.Width * Hint.Height > (LONGLONG)Best->Width * Best->Height))
            Best = &Hint;
    }
    if (!Best)
        Best = Smallest;
    if (!Best)
        return std::string();
    Width = Best->Width;
    Height = Best->Height;
    return Best->Id;
}

static lunasvg::Element
FindElement(lunasvg::Document *Document, const std::string &Id)
{
    lunasvg::Element Element;

    if (Document)
        Element = Document->getElementById(Id);
    if (!Element.isNull() && Element.parentElement().isNull())
        return lunasvg::Element();
    return Element;
}

bool
SvgImage::HasElement(const std::string &Id) const
{
    return !FindElement(m_Impl->Document.get(), Id).isNull();
}

bool
SvgImage::ElementBox(const std::string &Id, Box &Result) const
{
    lunasvg::Element Element;
    lunasvg::Box Bounds;

    Element = FindElement(m_Impl->Document.get(), Id);
    if (Element.isNull())
        return false;
    Bounds = Element.getLocalBoundingBox();
    if (Bounds.w == 0.0f && Bounds.h == 0.0f)
        Bounds = lunasvg::Box();
    if (SizeHintedPrefix(Id) && Bounds.w > 0.0f && Bounds.h > 0.0f)
    {
        Result = Box{ Bounds.x, Bounds.y, Bounds.w, Bounds.h };
        return true;
    }
    for (lunasvg::Element Parent = Element.parentElement(); !Parent.isNull() && !Parent.parentElement().isNull();
         Parent = Parent.parentElement())
        Bounds.transform(Parent.getLocalMatrix());
    Result = Box{ Bounds.x, Bounds.y, Bounds.w, Bounds.h };
    return true;
}

static void
RenderInto(lunasvg::Document *Document, const std::string &Id, Pixels &Target, double X, double Y, double Width,
           double Height)
{
    lunasvg::Element Element;
    lunasvg::Box Bounds;
    lunasvg::Matrix ToTarget;

    if (!Document || Target.Width <= 0 || Target.Height <= 0 || Width <= 0.0 || Height <= 0.0)
        return;
    Element = FindElement(Document, Id);
    if (Element.isNull())
        return;
    Bounds = Element.getLocalBoundingBox();
    if (Bounds.w <= 0.0f || Bounds.h <= 0.0f)
        return;
    ToTarget = lunasvg::Matrix((float)(Width / Bounds.w), 0, 0, (float)(Height / Bounds.h),
                               (float)(X - Bounds.x * Width / Bounds.w), (float)(Y - Bounds.y * Height / Bounds.h));
    lunasvg::Bitmap Bitmap((uint8_t *)Target.Data.data(), Target.Width, Target.Height, Target.Width * 4);
    Element.render(Bitmap, ToTarget);
}

void
SvgImage::RenderElement(const std::string &Id, Pixels &Target, double X, double Y, double Width, double Height) const
{
    RenderInto(m_Impl->Document.get(), Id, Target, X, Y, Width, Height);
}

/* The whole drawing with its own margins, scaled to the target */
bool
SvgImage::RenderDocument(Pixels &Target) const
{
    lunasvg::Document *Document = m_Impl->Document.get();

    if (!Document || Target.Width <= 0 || Target.Height <= 0 || Document->width() <= 0.0f || Document->height() <= 0.0f)
        return false;
    lunasvg::Bitmap Bitmap((uint8_t *)Target.Data.data(), Target.Width, Target.Height, Target.Width * 4);
    Document->render(Bitmap, lunasvg::Matrix(Target.Width / Document->width(), 0, 0, Target.Height / Document->height(),
                                             0, 0));
    return true;
}

}
