/*
 * PROJECT:     LiberNT theme engine
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Plasma style packages: image lookup, colour scheme of the style and image cache
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "lntthemep.h"

namespace LntTheme
{

static bool
FindImageFile(const std::wstring &Root, const std::wstring &Image, std::wstring &Path)
{
    static const wchar_t *const Extensions[] = { L".svgz", L".svg" };

    for (auto Extension : Extensions)
    {
        Path = Root + L"\\" + Image + Extension;
        if (FileExists(Path))
            return true;
    }
    return false;
}

std::shared_ptr<SvgImage>
StyleImage(HLNTSTYLE Style, const std::wstring &Image, LNT_COLOR_SET Set, LNT_SVG_STATUS Status)
{
    std::wstring Name = Image, Path;
    std::string Key, Data;
    std::vector<std::wstring> Roots;
    bool Found = false;

    for (auto &Character : Name)
        if (Character == L'/')
            Character = L'\\';
    Key = WideToUtf8(Name) + "|" + std::to_string((int)Set) + "|" + std::to_string((int)Status);
    auto Cached = Style->Cache.find(Key);
    if (Cached != Style->Cache.end())
        return Cached->second;

    Roots.push_back(Style->Root);
    Roots.insert(Roots.end(), Style->Fallbacks.begin(), Style->Fallbacks.end());
    for (const auto &Root : Roots)
    {
        if ((Style->Flags & LNT_STYLE_TRANSLUCENT) && FindImageFile(Root + L"\\translucent", Name, Path))
        {
            Found = true;
            break;
        }
        if (FindImageFile(Root, Name, Path))
        {
            Found = true;
            break;
        }
    }

    std::shared_ptr<SvgImage> Result;
    if (Found && ReadWholeFile(Path, Data))
    {
        Config Settings;
        AccentShift Shift;

        if ((Settings.LoadFile(Style->Root + L"\\plasmarc") ||
             Settings.LoadFile(Style->Root + L"\\" + Style->Root.substr(Style->Root.find_last_of(L"\\/") + 1) + L"rc")) &&
            LoadAccentShift(Settings, Shift))
            Data = ShiftSvgColors(Shift, Data);
        Result = std::make_shared<SvgImage>();
        if (!Result->Load(Data, SvgStyleSheet(Style->Colors, Set, Status)))
            Result.reset();
    }
    Style->Cache[Key] = Result;
    return Result;
}

}
