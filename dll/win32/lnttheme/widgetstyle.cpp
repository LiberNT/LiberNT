/*
 * PROJECT:     LiberNT theme engine
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Visual style parts drawn by the active KDE widget style (Breeze or a Kvantum theme)
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "lntthemep.h"
#include "breeze.h"

#include <uxtheme.h>
#include <vssym32.h>

#include <cmath>

struct _LNT_WIDGET_STYLE
{
    bool Breeze;
    HLNTCOLORS Colors;
    LntTheme::BreezePalette Palette;
    HLNTWIDGETS Kvantum;
    LntTheme::AuroraeDecoration *Aurorae;
};

using namespace LntTheme;

namespace
{

struct WidgetPart
{
    std::string Control;
    std::string State;
    PCWSTR KvantumSection;
    PCWSTR KvantumState;
    PCWSTR KvantumUnder;
    DWORD KvantumFlags;
    bool KvantumNone;
    int TrueSize;
    int TextRole;
};

const char *
CheckState(int StateId)
{
    static const char *const States[] = { "normal", "hot", "hot-pressed", "disabled" };

    return States[(StateId - 1) % 4];
}

bool
FindPart(const LNT_MSSTYLES_PART *Part, WidgetPart &Result)
{
    int StateId;

    if (!Part || !Part->ClassName)
        return false;
    StateId = Part->StateId;
    Result.KvantumSection = NULL;
    Result.KvantumState = NULL;
    Result.KvantumUnder = NULL;
    Result.KvantumFlags = 0;
    Result.KvantumNone = false;
    Result.TrueSize = 0;
    Result.TextRole = BreezeWindowText;
    if (!lstrcmpiW(Part->ClassName, L"BUTTON"))
    {
        switch (Part->PartId)
        {
            case BP_PUSHBUTTON:
            {
                static const char *const States[] = { "normal", "hot", "hot-pressed", "disabled", "default", "default" };
                static const PCWSTR Kvantum[] = { L"normal", L"focused", L"pressed", L"disabled", L"default", L"default" };

                if (StateId < PBS_NORMAL || StateId > PBS_DEFAULTED_ANIMATING)
                    return false;
                Result.Control = "button";
                Result.State = States[StateId - 1];
                Result.KvantumSection = L"PanelButtonCommand";
                Result.KvantumState = Kvantum[StateId - 1];
                Result.TextRole = BreezeButtonText;
                return true;
            }
            case BP_RADIOBUTTON:
                if (StateId < RBS_UNCHECKEDNORMAL || StateId > RBS_CHECKEDDISABLED)
                    return false;
                Result.Control = "radio";
                Result.State = std::string(StateId >= RBS_CHECKEDNORMAL ? "checked-" : "") + CheckState(StateId);
                Result.TrueSize = 20;
                return true;
            case BP_CHECKBOX:
                if (StateId < CBS_UNCHECKEDNORMAL || StateId > CBS_EXCLUDEDDISABLED)
                    return false;
                Result.Control = "checkbox";
                Result.State = std::string(StateId >= CBS_CHECKEDNORMAL && StateId <= CBS_CHECKEDDISABLED ? "checked-"
                                           : StateId >= CBS_MIXEDNORMAL && StateId <= CBS_MIXEDDISABLED   ? "mixed-"
                                                                                                          : "") +
                               CheckState(StateId);
                Result.TrueSize = 20;
                return true;
            case BP_GROUPBOX:
                if (StateId != GBS_NORMAL && StateId != GBS_DISABLED && StateId != 0)
                    return false;
                Result.Control = "groupbox";
                Result.State = StateId == GBS_DISABLED ? "disabled" : "normal";
                return true;
        }
        return false;
    }
    if (!lstrcmpiW(Part->ClassName, L"EDIT"))
    {
        Result.TextRole = BreezeText;
        switch (Part->PartId)
        {
            case EP_EDITTEXT:
            {
                static const char *const States[] = { "normal", "hot", "normal", "disabled", "focus", "normal", "normal", "normal" };

                if (StateId < ETS_NORMAL || StateId > ETS_CUEBANNER)
                    return false;
                Result.Control = "lineedit";
                Result.State = States[StateId - 1];
                return true;
            }
            case EP_BACKGROUND:
            case EP_BACKGROUNDWITHBORDER:
                Result.Control = "base";
                Result.State = StateId == ETS_DISABLED ? "disabled" : "normal";
                return true;
            case EP_EDITBORDER_NOSCROLL:
            case EP_EDITBORDER_HSCROLL:
            case EP_EDITBORDER_VSCROLL:
            case EP_EDITBORDER_HVSCROLL:
            {
                static const char *const States[] = { "normal", "hot", "focus", "disabled" };

                if (StateId < EPSN_NORMAL || StateId > EPSN_DISABLED)
                    return false;
                Result.Control = "lineedit";
                Result.State = States[StateId - 1];
                return true;
            }
        }
        return false;
    }
    if (!lstrcmpiW(Part->ClassName, L"WINDOW"))
    {
        bool Inactive = StateId == 2 || StateId == 3;

        Result.TextRole = -1;
        switch (Part->PartId)
        {
            case WP_CAPTION:
            case WP_SMALLCAPTION:
            case WP_MINCAPTION:
            case WP_SMALLMINCAPTION:
            case WP_MAXCAPTION:
            case WP_SMALLMAXCAPTION:
                Result.Control = "titlebar";
                Result.State = Inactive ? "inactive" : "active";
                return true;
            case WP_FRAMELEFT:
            case WP_FRAMERIGHT:
            case WP_FRAMEBOTTOM:
            case WP_SMALLFRAMELEFT:
            case WP_SMALLFRAMERIGHT:
            case WP_SMALLFRAMEBOTTOM:
                Result.Control = "frameborder";
                Result.State = StateId == FS_INACTIVE ? "inactive" : "active";
                return true;
            case WP_CLOSEBUTTON:
            case WP_SMALLCLOSEBUTTON:
            case WP_MAXBUTTON:
            case WP_MINBUTTON:
            case WP_RESTOREBUTTON:
            case WP_HELPBUTTON:
            {
                static const char *const States[] = { "normal", "hot", "hot-pressed", "disabled" };
                const char *Type = Part->PartId == WP_MAXBUTTON       ? "maximize"
                                   : Part->PartId == WP_MINBUTTON     ? "minimize"
                                   : Part->PartId == WP_RESTOREBUTTON ? "restore"
                                   : Part->PartId == WP_HELPBUTTON    ? "help"
                                                                      : "close";

                if (StateId < 1 || StateId > 8)
                    return false;
                Result.Control = "decobutton";
                Result.State = std::string(Type) + "-" + States[(StateId - 1) % 4] + (StateId > 4 ? "-inactive" : "");
                return true;
            }
        }
        return false;
    }
    if (!lstrcmpiW(Part->ClassName, L"COMBOBOX"))
    {
        static const char *const States[] = { "normal", "hot", "hot-pressed", "disabled" };

        if (StateId < 1 || StateId > 4)
            StateId = 1;
        switch (Part->PartId)
        {
            case CP_READONLY:
                Result.Control = "button";
                Result.State = States[StateId - 1];
                Result.TextRole = BreezeButtonText;
                return true;
            case CP_BORDER:
            {
                static const char *const Border[] = { "normal", "hot", "focus", "disabled" };

                Result.Control = "lineedit";
                Result.State = Border[StateId - 1];
                Result.TextRole = BreezeText;
                return true;
            }
            case CP_DROPDOWNBUTTON:
            case CP_DROPDOWNBUTTONRIGHT:
            case CP_DROPDOWNBUTTONLEFT:
                Result.Control = "arrow";
                Result.State = std::string("down-button-") + (StateId == 2 ? "hot" : StateId == 4 ? "disabled" : "normal");
                return true;
            case CP_BACKGROUND:
                Result.Control = "base";
                Result.State = StateId == 4 ? "disabled" : "normal";
                return true;
            case CP_TRANSPARENTBACKGROUND:
                Result.Control = "none";
                Result.State = "normal";
                return true;
        }
        return false;
    }
    if (!lstrcmpiW(Part->ClassName, L"SPIN"))
    {
        static const char *const Directions[] = { "up", "down", "right", "left" };

        if (Part->PartId < SPNP_UP || Part->PartId > SPNP_DOWNHORZ || StateId < 1 || StateId > 4)
            return false;
        Result.Control = "arrow";
        Result.State = std::string(Directions[Part->PartId - 1]) + "-button-" +
                       (StateId == 2 || StateId == 3 ? "hot" : StateId == 4 ? "disabled" : "normal");
        return true;
    }
    if (!lstrcmpiW(Part->ClassName, L"HEADER"))
    {
        Result.TextRole = BreezeButtonText;
        if (Part->PartId == HP_HEADERSORTARROW)
        {
            Result.Control = "arrow";
            Result.State = StateId == HSAS_SORTEDDOWN ? "down-button-normal" : "up-button-normal";
            return true;
        }
        if (Part->PartId == 0 || Part->PartId > HP_HEADERITEMRIGHT)
        {
            Result.Control = "base";
            Result.State = "normal";
            return Part->PartId == 0;
        }
        Result.Control = "header";
        Result.State = (StateId == HIS_HOT || StateId == HIS_SORTEDHOT || StateId == HIS_ICONHOT || StateId == HIS_ICONSORTEDHOT)
                           ? "hot"
                       : (StateId == HIS_PRESSED || StateId == HIS_SORTEDPRESSED || StateId == HIS_ICONPRESSED)
                           ? "pressed"
                           : "normal";
        Result.KvantumSection = L"HeaderSection";
        Result.KvantumState = Result.State == "hot" ? L"focused" : Result.State == "pressed" ? L"pressed" : L"normal";
        if (Part->PartId == HP_HEADERITEMRIGHT)
            Result.State += "-last";
        return true;
    }
    if (!lstrcmpiW(Part->ClassName, L"TOOLTIP"))
    {
        if (Part->PartId != TTP_STANDARD && Part->PartId != TTP_STANDARDTITLE)
            return false;
        Result.Control = "tooltip";
        Result.State = "normal";
        Result.TextRole = BreezeToolTipText;
        return true;
    }
    if (!lstrcmpiW(Part->ClassName, L"MENU"))
    {
        switch (Part->PartId)
        {
            case MENU_POPUPBACKGROUND:
                Result.Control = "framebackground";
                Result.State = "normal";
                return true;
            case MENU_POPUPBORDERS:
                Result.Control = "menuframe";
                Result.State = "normal";
                return true;
            case MENU_POPUPITEM:
                Result.Control = "menuitem";
                Result.State = StateId == MPI_HOT ? "hot" : StateId == MPI_DISABLED || StateId == MPI_DISABLEDHOT ? "disabled" : "normal";
                return true;
            case MENU_POPUPSEPARATOR:
                Result.Control = "separator";
                Result.State = "normal";
                return true;
            case MENU_POPUPSUBMENU:
                Result.Control = "arrow";
                Result.State = StateId == MSM_DISABLED ? "right-disabled" : "right-normal";
                Result.KvantumSection = L"IndicatorArrow";
                Result.KvantumState = StateId == MSM_DISABLED ? L"right-disabled" : L"right-normal";
                return true;
            case MENU_POPUPGUTTER:
            case MENU_POPUPCHECKBACKGROUND:
                Result.Control = "none";
                Result.State = "normal";
                return true;
            case MENU_BARBACKGROUND:
                Result.Control = "framebackground";
                Result.State = "normal";
                return true;
            case MENU_BARITEM:
                Result.Control = "menuitem";
                Result.State = StateId == MBI_HOT ? "hot" : StateId == MBI_PUSHED ? "pressed" : "normal";
                return true;
        }
        return false;
    }
    if (!lstrcmpiW(Part->ClassName, L"LISTVIEW") || !lstrcmpiW(Part->ClassName, L"TREEVIEW"))
    {
        bool Tree = !lstrcmpiW(Part->ClassName, L"TREEVIEW");

        Result.TextRole = BreezeText;
        if ((!Tree && Part->PartId == LVP_LISTITEM) || (Tree && Part->PartId == TVP_TREEITEM))
        {
            static const char *const States[] = { "normal", "hot", "selected", "disabled", "selected-inactive", "selected-hot" };

            if (StateId < 1 || StateId > 6)
                return false;
            Result.Control = "itemview";
            Result.State = States[StateId - 1];
            return true;
        }
        if (Tree && (Part->PartId == TVP_GLYPH || Part->PartId == TVP_HOTGLYPH))
        {
            Result.Control = "arrow";
            Result.State = std::string(StateId == GLPS_OPENED ? "down-view-" : "right-view-") +
                           (Part->PartId == TVP_HOTGLYPH ? "hot" : "normal");
            return true;
        }
        return false;
    }
    if (!lstrcmpiW(Part->ClassName, L"TRACKBAR"))
    {
        static const char *const States[] = { "normal", "hot", "hot-pressed", "focus", "disabled" };

        switch (Part->PartId)
        {
            case TKP_TRACK:
            case TKP_TRACKVERT:
                Result.Control = "slidergroove";
                Result.State = Part->PartId == TKP_TRACKVERT ? "vertical-normal" : "normal";
                return true;
            case TKP_TICS:
            case TKP_TICSVERT:
                Result.Control = "tick";
                Result.State = "normal";
                return true;
        }
        if (Part->PartId < TKP_THUMB || Part->PartId > TKP_THUMBRIGHT || StateId < TUS_NORMAL || StateId > TUS_DISABLED)
            return false;
        Result.Control = "sliderhandle";
        Result.State = States[StateId - 1];
        return true;
    }
    if (!lstrcmpiW(Part->ClassName, L"SCROLLBAR"))
    {
        switch (Part->PartId)
        {
            case SBP_ARROWBTN:
            {
                bool Vertical = (StateId >= ABS_UPNORMAL && StateId <= ABS_DOWNDISABLED) || StateId == ABS_UPHOVER ||
                                StateId == ABS_DOWNHOVER;

                Result.Control = "scrolltrack";
                Result.State = Vertical ? "vertical-normal" : "normal";
                /* FIXME: the arrow cells keep their place although the Kvantum theme draws no arrows */
                Result.KvantumSection = L"ScrollbarGroove";
                Result.KvantumState = L"normal";
                Result.KvantumFlags = Vertical ? LNT_WIDGET_VERTICAL : 0;
                return true;
            }
            case SBP_THUMBBTNHORZ:
            case SBP_THUMBBTNVERT:
            {
                static const char *const States[] = { "normal", "hot", "hot", "disabled", "barhot" };

                if (StateId < SCRBS_NORMAL || StateId > SCRBS_HOVER)
                    return false;
                static const PCWSTR Kvantum[] = { L"normal", L"focused", L"pressed", L"disabled", L"normal" };

                Result.Control = "scrollthumb";
                Result.State = std::string(Part->PartId == SBP_THUMBBTNVERT ? "vertical-" : "") + States[StateId - 1];
                Result.KvantumSection = L"ScrollbarSlider";
                Result.KvantumState = Kvantum[StateId - 1];
                Result.KvantumUnder = L"ScrollbarGroove";
                Result.KvantumFlags = Part->PartId == SBP_THUMBBTNVERT ? LNT_WIDGET_VERTICAL : 0;
                return true;
            }
            case SBP_LOWERTRACKHORZ:
            case SBP_UPPERTRACKHORZ:
            case SBP_LOWERTRACKVERT:
            case SBP_UPPERTRACKVERT:
                Result.Control = "scrolltrack";
                Result.State = Part->PartId >= SBP_LOWERTRACKVERT ? "vertical-normal" : "normal";
                Result.KvantumSection = L"ScrollbarGroove";
                Result.KvantumState = L"normal";
                Result.KvantumFlags = Part->PartId >= SBP_LOWERTRACKVERT ? LNT_WIDGET_VERTICAL : 0;
                return true;
            case SBP_GRIPPERHORZ:
            case SBP_GRIPPERVERT:
                Result.Control = "none";
                Result.State = "normal";
                Result.KvantumSection = L"ScrollbarSlider";
                Result.KvantumNone = true;
                return true;
            case SBP_SIZEBOX:
            case SBP_SIZEBOXBKGND:
                Result.Control = "base";
                Result.State = "normal";
                Result.KvantumSection = L"ScrollbarGroove";
                Result.KvantumState = L"normal";
                return true;
        }
        return false;
    }
    if (!lstrcmpiW(Part->ClassName, L"PROGRESS"))
    {
        bool Vertical = Part->PartId % 2 == 0;

        switch (Part->PartId)
        {
            case PP_BAR:
            case PP_BARVERT:
            case PP_TRANSPARENTBAR:
            case PP_TRANSPARENTBARVERT:
                Result.Control = "progressgroove";
                break;
            case PP_CHUNK:
            case PP_CHUNKVERT:
            case PP_FILL:
            case PP_FILLVERT:
                Result.Control = "progresscontents";
                break;
            default:
                Result.Control = "none";
                break;
        }
        Result.State = Vertical ? "vertical-normal" : "normal";
        return true;
    }
    if (!lstrcmpiW(Part->ClassName, L"STATUS"))
    {
        if (Part->PartId != SP_PANE && Part->PartId != SP_GRIPPERPANE)
            return false;
        Result.Control = "window";
        Result.State = "normal";
        Result.KvantumSection = L"StatusBar";
        Result.KvantumState = L"normal";
        return true;
    }
    if (!lstrcmpiW(Part->ClassName, L"TAB"))
    {
        static const char *const States[] = { "normal", "hot", "selected", "disabled", "selected" };
        static const char *const Positions[] = { "middle", "first", "last", "only" };

        switch (Part->PartId)
        {
            case TABP_PANE:
                Result.Control = "tabpane";
                Result.State = "normal";
                return true;
            case TABP_BODY:
                Result.Control = "framebackground";
                Result.State = "normal";
                return true;
        }
        if (Part->PartId < TABP_TABITEM || Part->PartId > TABP_TOPTABITEMBOTHEDGE || StateId < TIS_NORMAL ||
            StateId > TIS_FOCUSED)
            return false;
        Result.Control = "tab";
        Result.State = std::string(States[StateId - 1]) + "-" + Positions[(Part->PartId - 1) % 4];
        return true;
    }
    return false;
}

double
Scale(const LNT_MSSTYLES_PART *Part)
{
    return (Part->Dpi ? Part->Dpi : 96) / 96.0;
}

int
Group(const WidgetPart &Entry)
{
    return Entry.State.find("disabled") != std::string::npos ? BreezeGroupDisabled : BreezeGroupActive;
}

bool
KvantumDefines(const _LNT_WIDGET_STYLE *Style, const WidgetPart &Entry)
{
    return Style->Kvantum && Entry.KvantumSection && KvantumHasSection(Style->Kvantum, Entry.KvantumSection);
}

/* Kvantum leaves a part its theme does not name on the window's own background */
bool
KvantumWindowColor(const _LNT_WIDGET_STYLE *Style, const WidgetPart &Entry, COLORREF *Color)
{
    return Style->Kvantum && Style->Colors && Entry.Control == "window" && !KvantumDefines(Style, Entry) &&
           LntThemeGetSchemeColor(Style->Colors, LntColorSetWindow, LntColorStateActive, LntBackgroundNormal, Color) == S_OK;
}

}

extern "C" HRESULT WINAPI
LntThemeOpenActiveWidgetStyle(HLNTWIDGETSTYLE *Style)
{
    if (!Style)
        return E_INVALIDARG;
    *Style = NULL;
    try
    {
        std::unique_ptr<_LNT_WIDGET_STYLE> Result(new _LNT_WIDGET_STYLE());
        std::wstring Name;
        HRESULT Status;

        Result->Breeze = false;
        Result->Colors = NULL;
        Result->Kvantum = NULL;
        Result->Aurorae = ReadSelection(LNT_THEME_VALUE_DECORATION, Name) ? OpenAurorae(Name) : NULL;
        Status = LntThemeOpenActiveWidgets(&Result->Kvantum);
        if (Status == S_OK)
        {
            if (LntThemeLoadActiveColorScheme(&Result->Colors) != S_OK)
                Result->Colors = NULL;
            *Style = Result.release();
            return S_OK;
        }
        Result->Kvantum = NULL;
        if (!ReadSelection(LNT_THEME_VALUE_WIDGETSTYLE, Name) || _wcsicmp(Name.c_str(), L"Breeze"))
        {
            if (!Result->Aurorae)
                return S_FALSE;
            *Style = Result.release();
            return S_OK;
        }
        if (LntThemeLoadActiveColorScheme(&Result->Colors) != S_OK)
            Result->Colors = CreateColorScheme(Config());
        if (!Result->Colors)
            return E_OUTOFMEMORY;
        MakeBreezePalette(Result->Colors, Result->Palette);
        Result->Breeze = true;
        *Style = Result.release();
        return S_OK;
    }
    catch (const std::bad_alloc &)
    {
        return E_OUTOFMEMORY;
    }
    catch (...)
    {
        return E_FAIL;
    }
}

extern "C" VOID WINAPI
LntThemeCloseWidgetStyle(HLNTWIDGETSTYLE Style)
{
    if (!Style)
        return;
    LntThemeCloseWidgets(Style->Kvantum);
    LntThemeCloseColorScheme(Style->Colors);
    CloseAurorae(Style->Aurorae);
    delete Style;
}

extern "C" HRESULT WINAPI
LntThemeDrawWidgetPart(HLNTWIDGETSTYLE Style, HDC Dc, const LNT_MSSTYLES_PART *Part, const RECT *Rect,
                       const RECT *Clip)
{
    WidgetPart Entry;

    if (!Style || !Dc || !Rect)
        return E_INVALIDARG;
    if (Style->Aurorae && Part && Part->ClassName && !lstrcmpiW(Part->ClassName, L"WINDOW"))
        return AuroraeDrawPart(Style->Aurorae, Dc, Part, Rect, Clip);
    if (!FindPart(Part, Entry))
        return S_FALSE;
    try
    {
        RECT Target = *Rect;
        HRGN OldClip = NULL;
        int HadClip = -1;
        BOOL Drawn;

        if (!Style->Breeze)
        {
            COLORREF Window;

            if (KvantumWindowColor(Style, Entry, &Window))
            {
                HBRUSH Brush;

                if (Clip && !IntersectRect(&Target, Rect, Clip))
                    return S_OK;
                Brush = CreateSolidBrush(Window);
                Drawn = Brush && FillRect(Dc, &Target, Brush);
                if (Brush)
                    DeleteObject(Brush);
                return Drawn ? S_OK : E_FAIL;
            }
            if (!KvantumDefines(Style, Entry))
                return S_FALSE;
            if (Entry.KvantumNone)
                return S_OK;
            if (Entry.KvantumUnder)
                LntThemeDrawWidget(Style->Kvantum, Dc, Rect, Entry.KvantumUnder, L"normal", Entry.KvantumFlags,
                                   Part->Dpi ? Part->Dpi : 96);
            return LntThemeDrawWidget(Style->Kvantum, Dc, Rect, Entry.KvantumSection, Entry.KvantumState,
                                      Entry.KvantumFlags, Part->Dpi ? Part->Dpi : 96);
        }
        if (Entry.TrueSize)
        {
            int Size = (int)std::lround(Entry.TrueSize * Scale(Part));

            Target.left = Rect->left + (Rect->right - Rect->left - Size) / 2;
            Target.top = Rect->top + (Rect->bottom - Rect->top - Size) / 2;
            Target.right = Target.left + Size;
            Target.bottom = Target.top + Size;
        }
        if (Target.right <= Target.left || Target.bottom <= Target.top)
            return S_OK;
        Pixels Image = {};
        if (!RenderBreezeControl(Style->Palette, Entry.Control, Entry.State, Target.right - Target.left,
                                 Target.bottom - Target.top, Scale(Part), Image))
            return S_FALSE;
        if (Clip)
        {
            OldClip = CreateRectRgn(0, 0, 1, 1);
            HadClip = GetClipRgn(Dc, OldClip);
            IntersectClipRect(Dc, Clip->left, Clip->top, Clip->right, Clip->bottom);
        }
        Drawn = BlendPixels(Dc, Target.left, Target.top, Image);
        if (Clip)
        {
            SelectClipRgn(Dc, HadClip == 1 ? OldClip : NULL);
            DeleteObject(OldClip);
        }
        return Drawn ? S_OK : E_FAIL;
    }
    catch (const std::bad_alloc &)
    {
        return E_OUTOFMEMORY;
    }
    catch (...)
    {
        return E_FAIL;
    }
}

extern "C" HRESULT WINAPI
LntThemeGetWidgetPartColor(HLNTWIDGETSTYLE Style, const LNT_MSSTYLES_PART *Part, INT PropertyId, COLORREF *Color)
{
    WidgetPart Entry;

    if (!Style || !Color)
        return E_INVALIDARG;
    if (Style->Aurorae && Part && Part->ClassName && !lstrcmpiW(Part->ClassName, L"WINDOW"))
        return PropertyId == TMT_TEXTCOLOR ? AuroraeTextColor(Style->Aurorae, Part, Color) : S_FALSE;
    if ((PropertyId != TMT_TEXTCOLOR && PropertyId != TMT_BORDERCOLOR) || !FindPart(Part, Entry))
        return S_FALSE;
    if (PropertyId == TMT_BORDERCOLOR)
    {
        if (!Style->Breeze || Entry.Control != "frameborder")
            return S_FALSE;
        *Color = ToColorRef(Mix(Style->Palette.Title[Entry.State == "inactive" ? 1 : 0],
                                Style->Palette.Roles[BreezeGroupActive][BreezeText], Style->Palette.FrameContrast));
        return S_OK;
    }
    if (!Style->Breeze)
    {
        if (!KvantumDefines(Style, Entry))
            return S_FALSE;
        return LntThemeGetWidgetTextColor(Style->Kvantum, Entry.KvantumSection, Entry.KvantumState, 0, Color);
    }
    if (Entry.TextRole < 0)
        *Color = ToColorRef(Style->Palette.TitleText[Entry.State.find("inactive") != std::string::npos ? 1 : 0]);
    else
        *Color = ToColorRef(Style->Palette.Roles[Group(Entry)][Entry.TextRole]);
    return S_OK;
}

extern "C" HRESULT WINAPI
LntThemeGetWidgetPartSize(HLNTWIDGETSTYLE Style, const LNT_MSSTYLES_PART *Part, INT ThemeSize, SIZE *Size)
{
    WidgetPart Entry;

    if (!Style || !Size)
        return E_INVALIDARG;
    if (!Style->Breeze || !FindPart(Part, Entry) || !Entry.TrueSize)
        return S_FALSE;
    Size->cx = Size->cy = (LONG)std::lround(Entry.TrueSize * Scale(Part));
    return S_OK;
}

extern "C" HRESULT WINAPI
LntThemeGetWidgetFrameGlass(HLNTWIDGETSTYLE Style, BOOL Active, PLNT_FRAME_GLASS Glass)
{
    if (!Style || !Glass)
        return E_INVALIDARG;
    return Style->Aurorae ? AuroraeFrameGlass(Style->Aurorae, Active, Glass) : S_FALSE;
}

extern "C" HRESULT WINAPI
LntThemeGetWidgetChromeBarMetrics(HLNTWIDGETSTYLE Style, UINT Dpi, PINT BarHeight, PINT ButtonSize)
{
    if (!Style || !Dpi || !BarHeight || !ButtonSize)
        return E_INVALIDARG;
    return Style->Aurorae ? AuroraeChromeBarMetrics(Style->Aurorae, Dpi, BarHeight, ButtonSize) : S_FALSE;
}

extern "C" HRESULT WINAPI
LntThemeGetWidgetCaptionButtonWidth(HLNTWIDGETSTYLE Style, INT PartId, UINT Dpi, PINT Width)
{
    if (!Style || !Dpi || !Width)
        return E_INVALIDARG;
    if (!Style->Aurorae)
        return S_FALSE;
    *Width = AuroraeCaptionButtonWidth(Style->Aurorae, PartId, Dpi);
    return S_OK;
}

extern "C" HRESULT WINAPI
LntThemeGetWidgetCaptionMetrics(HLNTWIDGETSTYLE Style, const LOGFONTW *TitleFont, UINT Dpi, PLNT_CAPTION_METRICS Metrics)
{
    static const MAT2 Identity = { { 0, 1 }, { 0, 0 }, { 0, 0 }, { 0, 1 } };
    GLYPHMETRICS Glyph;
    HFONT Font, OldFont;
    HDC Dc;
    DWORD Result;
    INT Grid, Small;

    if (!Style || !TitleFont || !Metrics || !Dpi)
        return E_INVALIDARG;
    if (Style->Aurorae)
        return AuroraeCaptionMetrics(Style->Aurorae, Dpi, Metrics);
    if (!Style->Breeze)
        return E_NOTIMPL;
    Dc = CreateCompatibleDC(NULL);
    Font = Dc ? CreateFontIndirectW(TitleFont) : NULL;
    if (!Font)
    {
        if (Dc)
            DeleteDC(Dc);
        return E_FAIL;
    }
    OldFont = (HFONT)SelectObject(Dc, Font);
    Result = GetGlyphOutlineW(Dc, L'M', GGO_METRICS, &Glyph, 0, NULL, &Identity);
    SelectObject(Dc, OldFont);
    DeleteObject(Font);
    DeleteDC(Dc);
    if (Result == GDI_ERROR)
        return E_FAIL;
    Grid = (INT)Glyph.gmBlackBoxY + ((INT)Glyph.gmBlackBoxY % 2);
    Small = Grid / 4 > 2 ? Grid / 4 : 2;
    /* TODO: the ButtonSize of breezerc [Windeco] and the BorderSize of kwinrc; the defaults are used */
    Metrics->ButtonSize = MulDiv(2 * Grid, Dpi, 96);
    Metrics->ButtonSpacing = MulDiv(2 * Small, Dpi, 96);
    Metrics->SideMargin = MulDiv(2 * Small, Dpi, 96);
    Metrics->TopMargin = MulDiv(2 * Small, Dpi, 96);
    Metrics->BottomMargin = MulDiv(2 * Small, Dpi, 96);
    Metrics->Border = 0;
    Metrics->ButtonWidth = Metrics->ButtonSize;
    Metrics->TitleMargin = Metrics->SideMargin;
    Metrics->TitleAlignment = CA_CENTER;
    Metrics->IconLeft = Metrics->TitleMargin;
    Metrics->IconWidth = Metrics->ButtonSize;
    Metrics->IconGap = Metrics->SideMargin;
    return S_OK;
}

extern "C" HRESULT WINAPI
LntThemeIsWidgetPartTransparent(HLNTWIDGETSTYLE Style, const LNT_MSSTYLES_PART *Part)
{
    WidgetPart Entry;

    if (!Style)
        return E_INVALIDARG;
    if (Style->Aurorae && Part && Part->ClassName && !lstrcmpiW(Part->ClassName, L"WINDOW"))
        return Part->PartId == WP_CAPTION || Part->PartId == WP_MAXCAPTION || Part->PartId == WP_SMALLCAPTION ||
                       Part->PartId == WP_SMALLMAXCAPTION
                   ? S_FALSE
                   : S_OK;
    if (!Style->Breeze && Style->Kvantum && FindPart(Part, Entry))
    {
        COLORREF Window;

        if (KvantumWindowColor(Style, Entry, &Window))
            return S_FALSE;
        if (!KvantumDefines(Style, Entry))
            return E_NOTIMPL;
        if (Entry.KvantumNone)
            return S_OK;
        return (Entry.KvantumUnder && LntTheme::KvantumWidgetOpaque(Style->Kvantum, Entry.KvantumUnder, L"normal",
                                                                    Entry.KvantumFlags, Part->Dpi)) ||
                       LntTheme::KvantumWidgetOpaque(Style->Kvantum, Entry.KvantumSection, Entry.KvantumState,
                                                     Entry.KvantumFlags, Part->Dpi)
                   ? S_FALSE
                   : S_OK;
    }
    if (!Style->Breeze || !FindPart(Part, Entry))
        return E_NOTIMPL;
    if (Entry.Control == "progressgroove" || Entry.Control == "progresscontents" || Entry.Control == "slidergroove" ||
        Entry.Control == "sliderhandle" || Entry.Control == "decobutton" || Entry.Control == "arrow" ||
        Entry.Control == "itemview" || Entry.Control == "menuitem" || Entry.Control == "none")
        return S_OK;
    if (Entry.Control == "groupbox" || Entry.Control == "base" || Entry.Control == "framebackground" ||
        Entry.Control == "scrolltrack" || Entry.Control == "scrollthumb" || Entry.Control == "tick" ||
        Entry.Control == "titlebar" || Entry.Control == "frameborder" || Entry.Control == "header" ||
        Entry.Control == "tooltip" || Entry.Control == "menuframe" || Entry.Control == "window")
        return S_FALSE;
    return E_NOTIMPL;
}
