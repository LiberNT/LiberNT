/*
 * PROJECT:     LiberNT theme engine
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Breeze widget style: palette roles and control rendering interface
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#pragma once

namespace LntTheme
{

enum BreezeGroup
{
    BreezeGroupActive,
    BreezeGroupInactive,
    BreezeGroupDisabled,
    BreezeGroupCount
};

enum BreezeRole
{
    BreezeWindow,
    BreezeWindowText,
    BreezeBase,
    BreezeText,
    BreezeButton,
    BreezeButtonText,
    BreezeHighlight,
    BreezeHighlightedText,
    BreezeToolTipBase,
    BreezeToolTipText,
    BreezePlaceholderText,
    BreezeLight,
    BreezeMidlight,
    BreezeMid,
    BreezeDark,
    BreezeShadow,
    BreezeAlternateBase,
    BreezeLink,
    BreezeLinkVisited,
    BreezeRoleCount
};

struct BreezePalette
{
    Color Roles[BreezeGroupCount][BreezeRoleCount];
    Color Focus[BreezeGroupCount];
    Color Hover[BreezeGroupCount];
    Color Neutral[BreezeGroupCount];
    Color Negative[BreezeGroupCount];
    Color Title[2];
    Color TitleText[2];
    Color Warning;
    double FrameContrast;
};

void MakeBreezePalette(HLNTCOLORS Colors, BreezePalette &Palette);
bool RenderBreezeControl(const BreezePalette &Palette, const std::string &Control, const std::string &State,
                         INT Width, INT Height, double Scale, Pixels &Target);

}
