/*
 * PROJECT:     LiberNT Paint
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Studio window: layout and painting
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "resource.h"
#include "studio.h"

#include <wchar.h>

namespace Paint
{

static const Pixel HoverTint = 0x1AFFFFFF;
static const Pixel PressTint = 0x2BFFFFFF;

static const float PanelWidth = 256;
static const float ToolWidth = 85;

void Format(wchar_t *out, int size, const wchar_t *format, const wchar_t *text, int first, int second)
{
    int at = 0, numbers[2] = { first, second }, used = 0;

    for (; *format && at < size - 1; format++)
    {
        if (*format != '%')
        {
            out[at++] = *format;
            continue;
        }
        format++;
        if (*format == 's')
        {
            for (const wchar_t *from = text; from && *from && at < size - 1; from++)
                out[at++] = *from;
        }
        else if (*format == 'd')
        {
            wchar_t digits[12];
            int count = 0, value = used < 2 ? numbers[used++] : 0;
            unsigned left = value < 0 ? 0u - (unsigned)value : (unsigned)value;
            do
            {
                digits[count++] = (wchar_t)('0' + left % 10);
                left /= 10;
            } while (left);
            if (value < 0)
                digits[count++] = '-';
            while (count && at < size - 1)
                out[at++] = digits[--count];
        }
        else if (*format)
            out[at++] = *format;
        else
            break;
    }
    out[at] = 0;
}

Paint::Face Studio::Font(float size, int weight) const
{
    Paint::Face face = { NULL, size * m_Scale, weight, false, false };
    return face;
}

void Studio::AddControl(Part part, int index, const Box &box)
{
    Control control = { part, index, box };
    m_Controls.Add(control);
}

void Studio::OptionText(Option option, wchar_t *out, int size) const
{
    wchar_t format[64], name[64];
    Tool tool = CurrentTool();
    int slot = Slot();

    out[0] = 0;
    switch (option)
    {
        case Option::Name:
            if (tool == Tool::Brush && !m_Transforming)
            {
                Load(BrushName(m_Settings.Preset), out, size);
                break;
            }
            Load(m_Transforming ? IDS_TRANSFORM : ToolName(tool), out, size);
            for (int i = 0; out[i]; i++)
            {
                if (out[i] == ' ' && out[i + 1] == '(')
                    out[i] = 0;
            }
            break;
        case Option::Size:
            Load(IDS_SIZE_VALUE, format, 64);
            Format(out, size, format, NULL, Round(m_Settings.Size[slot]), 0);
            break;
        case Option::Opacity:
            Load(IDS_OPACITY_VALUE, format, 64);
            Format(out, size, format, NULL, m_Settings.Opacity[slot], 0);
            break;
        case Option::Pressure:
            Load(m_Settings.Pressure ? IDS_PRESSURE_ON : IDS_PRESSURE_OFF, out, size);
            break;
        case Option::Tolerance:
            Load(IDS_TOLERANCE_VALUE, format, 64);
            Format(out, size, format, NULL, m_Settings.Tolerance, 0);
            break;
        case Option::Connected:
            Load(m_Settings.Connected ? IDS_CONTIGUOUS : IDS_EVERYWHERE, out, size);
            break;
        case Option::ShapeKind:
            Load(IDS_SHAPE_LINE + m_Settings.CurrentShape, out, size);
            break;
        case Option::ShapeMode:
            Load(IDS_SHAPE_OUTLINE + m_Settings.CurrentShapeMode, out, size);
            break;
        case Option::Font:
            Load(IDS_PIXELS, format, 64);
            Format(name, 64, format, NULL, Round(m_Settings.FontSize), 0);
            Format(out, size, L"%s, ", m_Settings.FontName, 0, 0);
            Format(out + wcslen(out), size - (int)wcslen(out), L"%s", name, 0, 0);
            break;
        case Option::Hardness:
            Load(IDS_HARDNESS_VALUE, format, 64);
            Format(out, size, format, NULL, m_Settings.Hardness, 0);
            break;
        case Option::Smoothing:
            Load(IDS_SMOOTHING_VALUE, format, 64);
            Format(out, size, format, NULL, m_Settings.Smoothing, 0);
            break;
        case Option::GradientKind:
            Load(IDS_GRADIENT_LINEAR + m_Settings.CurrentGradient, out, size);
            break;
        case Option::GradientFade:
            Load(m_Settings.GradientFade ? IDS_GRADIENT_FADE : IDS_GRADIENT_COLORS, out, size);
            break;
        case Option::Info:
            if (m_Notice)
                Load(m_Notice, out, size);
            else if (m_Transforming)
            {
                const Point *q = m_Quad;
                Load(IDS_SELECTION_VALUE, format, 64);
                Format(name, 64, format, NULL, Round(hypotf(q[1].X - q[0].X, q[1].Y - q[0].Y)),
                       Round(hypotf(q[3].X - q[0].X, q[3].Y - q[0].Y)));
                Load(IDS_TRANSFORM_HINT, format, 64);
                Format(out, size, format, name, Round(atan2f(q[1].Y - q[0].Y, q[1].X - q[0].X) * 57.29578f), 0);
            }
            else if (m_Polygon)
                Load(IDS_POLYGON_HINT, out, size);
            else if (Doc() && Doc()->QuickMask())
                Load(IDS_QUICK_HINT, out, size);
            else if (tool == Tool::Heal && !m_HasClone)
                Load(IDS_FIND_SOURCE, out, size);
            else if (tool == Tool::Crop && m_HasCrop)
            {
                Load(IDS_SELECTION_VALUE, format, 64);
                Format(name, 64, format, NULL, m_CropBox.Width(), m_CropBox.Height());
                Load(IDS_CROP_HINT, format, 64);
                Format(out, size, L"%s. ", name, 0, 0);
                Format(out + wcslen(out), size - (int)wcslen(out), L"%s", format, 0, 0);
            }
            else if (tool == Tool::Ruler && Doc() && m_Tabs[m_Current]->HasRuler)
            {
                const Point *r = m_Tabs[m_Current]->Ruler;
                float dx = r[1].X - r[0].X, dy = r[1].Y - r[0].Y;
                Load(IDS_RULER_VALUE, format, 64);
                Format(out, size, format, NULL, Round(hypotf(dx, dy)), Round(-atan2f(dy, dx) * 57.29578f));
            }
            else if (tool == Tool::Move || GroupOf(tool) == Tool::SelectRect || GroupOf(tool) == Tool::SelectFree)
            {
                Box box = { 0, 0, 0, 0 };
                if (m_Drag == Drag::Select)
                    box = Intersect(BoxFrom(m_From, m_To), Doc()->Bounds());
                else if (Doc() && Doc()->Selection())
                    box = MaskBounds(Doc()->Selection());
                if (box.Empty())
                    break;
                Load(IDS_SELECTION_VALUE, format, 64);
                Format(out, size, format, NULL, box.Width(), box.Height());
            }
            break;
    }
}

int Studio::OptionSet(const Option **options) const
{
    static const Option Sets[][8] = {
        { Option::Size, Option::Opacity, Option::Pressure, Option::Smoothing, Option::Info },
        { Option::Size, Option::Opacity, Option::Pressure, Option::Hardness, Option::Smoothing, Option::Info },
        { Option::Opacity, Option::Tolerance, Option::Connected, Option::Info },
        { Option::Tolerance, Option::Connected, Option::Info },
        { Option::ShapeKind, Option::ShapeMode, Option::Size, Option::Opacity, Option::Info },
        { Option::Font, Option::Opacity, Option::Info },
        { Option::GradientKind, Option::GradientFade, Option::Opacity, Option::Info },
        { Option::Info },
    };
    static const int Counts[] = { 5, 6, 4, 3, 5, 3, 4, 1 };
    Tool tool = CurrentTool();
    int set = 7;

    if (m_Transforming)
        set = 7;
    else if (tool == Tool::Shapes)
        set = 4;
    else if (HasSize(tool))
        set = tool == Tool::Pencil || tool == Tool::Nib || (tool == Tool::Brush && m_Settings.Preset != 1) ? 0 : 1;
    else if (tool == Tool::Fill || tool == Tool::Wand)
        set = tool == Tool::Fill ? 2 : 3;
    else if (tool == Tool::Text)
        set = 5;
    else if (tool == Tool::Gradient)
        set = 6;
    *options = Sets[set];
    return Counts[set];
}

static Pixel Tint(Pixel a, Pixel b, int percent)
{
    int rest = 100 - percent;

    return 0xFF000000 | ((RedOf(a) * rest + RedOf(b) * percent) / 100) << 16 |
           ((GreenOf(a) * rest + GreenOf(b) * percent) / 100) << 8 | (BlueOf(a) * rest + BlueOf(b) * percent) / 100;
}

void Studio::SetTheme(Pixel base, Pixel highlight)
{
    const Pixel white = 0xFFFFFFFF, black = 0xFF000000;

    m_Palette.Ink = white;
    m_Palette.Muted = 0xFFC5C5C5;
    m_Palette.Panel = base | black;
    m_Palette.Divider = Tint(base, white, 11);
    m_Palette.Accent = Tint(highlight, white, 43);
    m_Palette.OnAccent = black;
    m_Palette.Desk = Tint(base, black, 30);
    m_Palette.Track = Tint(base, white, 22);
    m_Palette.Chosen = Tint(base, highlight, 38);
    m_Palette.OnChosen = m_Palette.Paper = Tint(base, white, 85);
    if (m_Width)
        m_Device->Invalidate(MakeBox(0, 0, m_Width, m_Height));
}

int Studio::LayoutOptions(int left)
{
    const Option *options;
    int count = OptionSet(&options);
    wchar_t text[160];

    for (int i = -1; i < count; i++)
    {
        Option option = i < 0 ? Option::Name : options[i];
        int width;
        if (option == Option::ShapeMode && m_Settings.CurrentShape <= (int)Shape::Arrow)
            continue;
        OptionText(option, text, 160);
        if (!text[0])
            continue;
        width = m_Device->TextWidth(text, (int)wcslen(text), Font(14, option == Option::Name ? 600 : 400));
        AddControl(Part::Option, (int)option, MakeBox(left, S(1), left + width, S(BarHeight - 1)));
        left += width + S(18);
    }
    return left;
}

void Studio::Layout()
{
    wchar_t text[160], format[64];
    int left, right, top, panel, width, row;
    float y;
    Control focus = { Part::None, 0, { 0, 0, 0, 0 } };

    if (m_Focus >= 0 && m_Focus < m_Controls.Count())
        focus = m_Controls[m_Focus];
    m_Controls.Clear();
    m_ToolBox = MakeBox(0, S(BarHeight), S(ToolWidth), m_Height);
    m_PanelBox = MakeBox(m_Width - S(PanelWidth), S(BarHeight), m_Width, m_Height);
    m_TabsBox = MakeBox(m_ToolBox.Right, S(BarHeight), m_PanelBox.Left, S(BarHeight + TabHeight));
    m_CanvasBox = MakeBox(m_ToolBox.Right, m_TabsBox.Bottom, m_PanelBox.Left, m_Height);

    AddControl(Part::Undo, 0, MakeBox(S(5), S(1), S(37), S(BarHeight - 1)));
    AddControl(Part::Redo, 0, MakeBox(S(37), S(1), S(69), S(BarHeight - 1)));
    LayoutOptions(S(ToolWidth));

    right = m_Width - S(7);
    if (Doc())
    {
        const View &look = m_Tabs[m_Current]->Look;
        Load(IDS_VIEW_VALUE, format, 64);
        Format(text, 160, format, NULL, Round(look.Angle), Max(1, Round(look.Zoom * 100)));
        int wide = m_Device->TextWidth(text, (int)wcslen(text), Font(14));
        AddControl(Part::View, 0, MakeBox(right - wide, S(1), right, S(BarHeight - 1)));
    }

    for (int i = 0; i < ToolSlots; i++)
    {
        int x = S(5.0f + (i & 1) * 39), y = S(BarHeight + 5.0f + i / 2 * 39);
        AddControl(Part::Tool, i, MakeBox(x, y, x + S(36), y + S(36)));
    }
    top = S(BarHeight + 5 + 8 * 39 - 3 + 12);
    AddControl(Part::Swatch, 1, MakeBox(S(31), top + S(24), S(77), top + S(70)));
    AddControl(Part::Swatch, 0, MakeBox(S(9), top, S(55), top + S(46)));

    left = m_TabsBox.Left;
    for (int i = 0; i < m_TabCount; i++)
    {
        int most = Max(S(60), m_TabsBox.Width() / m_TabCount);
        Format(text, 160, m_Tabs[i]->Doc->Modified() ? L"%s *" : L"%s", m_Tabs[i]->Title, 0, 0);
        width = Min(m_Device->TextWidth(text, (int)wcslen(text), Font(13)) + S(32), Min(most, S(260)));
        AddControl(Part::Tab, i, MakeBox(left, m_TabsBox.Top, Min(left + width, m_TabsBox.Right), m_TabsBox.Bottom));
        left += width;
    }
    AddControl(Part::Canvas, 0, m_CanvasBox);

    panel = m_PanelBox.Left + S(7);
    y = BarHeight + 7;
    if (HasColor(CurrentTool()))
    {
        AddControl(Part::Wheel, 0, MakeBox(panel, S(y), panel + S(132), S(y + 132)));
        AddControl(Part::Code, 0, MakeBox(panel + S(140), S(y + 18), m_Width - S(7), S(y + 40)));
        y += 139;
    }
    if (CurrentTool() == Tool::Brush)
    {
        for (int i = 0; i < 4; i++)
        {
            int x = panel + (i & 1) * S(123), at = S(y + i / 2 * 60);
            AddControl(Part::Preset, i, MakeBox(x, at, x + S(119), at + S(56)));
        }
        y += 123;
        if (m_Tip)
        {
            AddControl(Part::Preset, BrushCount - 1, MakeBox(panel, S(y - 3), panel + S(242), S(y + 53)));
            y += 60;
        }
    }
    if (HasSize(CurrentTool()))
    {
        AddControl(Part::SizeSlider, 0, MakeBox(panel, S(y), panel + S(242), S(y + 36)));
        y += 40;
    }
    if (HasOpacity(CurrentTool()))
    {
        AddControl(Part::OpacitySlider, 0, MakeBox(panel, S(y), panel + S(242), S(y + 36)));
        y += 40;
    }
    if (y == BarHeight + 7)
        y = BarHeight;
    m_LayersTop = S(y);
    left = panel;
    for (int i = 0; i < 2; i++)
    {
        Load(i ? IDS_HISTORY : IDS_LAYERS, text, 160);
        width = m_Device->TextWidth(text, (int)wcslen(text), Font(15, 600));
        AddControl(Part::Page, i, MakeBox(left, S(y + 3), left + width, S(y + 35)));
        left += width + S(14);
    }
    if (!m_ShowSteps)
    {
        AddControl(Part::AddLayer, 0, MakeBox(panel + S(178), S(y + 3), panel + S(210), S(y + 35)));
        AddControl(Part::DeleteLayer, 0, MakeBox(panel + S(210), S(y + 3), panel + S(242), S(y + 35)));
    }
    m_RowsBox = MakeBox(panel, S(y + 37), panel + S(242), Max(S(y + 37), m_Height - S(4)));
    if (Doc() && m_ShowSteps)
    {
        int count = Doc()->Steps() + 1, now = Doc()->Position();
        int most = Max(0, count * S(StepHeight) - m_RowsBox.Height());
        if (m_StepSeen != now)
            m_RowScroll = Clamp(m_RowScroll, (now + 1) * S(StepHeight) - m_RowsBox.Height(), now * S(StepHeight));
        m_StepSeen = now;
        m_RowScroll = Clamp(m_RowScroll, 0, most);
        for (int i = 0; i < count; i++)
        {
            row = m_RowsBox.Top + i * S(StepHeight) - m_RowScroll;
            Box seen = Intersect(MakeBox(panel, row, panel + S(242), row + S(StepHeight)), m_RowsBox);
            if (!seen.Empty())
                AddControl(Part::Step, i, seen);
        }
    }
    else if (Doc())
    {
        int most, folded = MaxDepth;
        m_RowCount = 0;
        for (int i = Doc()->LayerCount() - 1; i >= 0; i--)
        {
            const Layer &layer = Doc()->LayerAt(i);
            if (layer.Depth > folded)
                continue;
            folded = layer.Closed ? layer.Depth : MaxDepth;
            m_RowList[m_RowCount++] = i;
        }
        most = Max(0, m_RowCount * S(RowPitch) - S(RowPitch - RowHeight) - m_RowsBox.Height());
        m_RowScroll = Clamp(m_RowScroll, 0, most);
        for (int k = 0; k < m_RowCount; k++)
        {
            int i = m_RowList[k], indent = Indent(i);
            row = m_RowsBox.Top + k * S(RowPitch) - m_RowScroll;
            Box box = MakeBox(panel, row, panel + S(242), row + S(RowHeight));
            Box seen = Intersect(box, m_RowsBox);
            if (seen.Empty())
                continue;
            AddControl(Part::LayerRow, i, seen);
            AddControl(Part::LayerEye, i, Intersect(MakeBox(panel + S(3), row + S(3), panel + S(29), row + S(45)),
                                                    m_RowsBox));
            if (Doc()->LayerAt(i).Group)
                AddControl(Part::LayerFold, i, Intersect(MakeBox(panel + indent + S(34), row + S(5),
                                                                 panel + indent + S(92), row + S(43)), m_RowsBox));
            int text = 97;
            if (Doc()->LayerAt(i).Cover)
            {
                AddControl(Part::LayerMask, i, Intersect(MakeBox(panel + indent + S(94), row + S(5), panel + indent + S(132),
                                                                 row + S(43)), m_RowsBox));
                text = 136;
            }
            if (i == Doc()->ActiveIndex())
                AddControl(Part::LayerInfo, i, Intersect(MakeBox(panel + indent + S((float)text), row + S(25), panel + S(239),
                                                                 row + S(45)), m_RowsBox));
        }
    }
    m_Focus = -1;
    for (int i = 0; focus.Id != Part::None && i < m_Controls.Count(); i++)
    {
        if (m_Controls[i].Id == focus.Id && m_Controls[i].Index == focus.Index)
            m_Focus = i;
    }
}

const Control *Studio::Find(Part part, int index) const
{
    for (int i = 0; i < m_Controls.Count(); i++)
    {
        if (m_Controls[i].Id == part && m_Controls[i].Index == index)
            return &m_Controls[i];
    }
    return NULL;
}

Control Studio::HitTest(float x, float y) const
{
    int px = (int)floorf(x), py = (int)floorf(y);
    Control none = { Part::None, 0, { 0, 0, 0, 0 } };

    for (int i = m_Controls.Count() - 1; i >= 0; i--)
    {
        if (m_Controls[i].Area.Contains(px, py))
            return m_Controls[i];
    }
    return none;
}

void Studio::Paint(const Surface &target, const Box &clip)
{
    struct Section
    {
        Box Area;
        void (Studio::*Draw)();
    };
    const Section sections[] = {
        { MakeBox(0, 0, m_Width, S(BarHeight)), &Studio::PaintOptions },
        { m_ToolBox, &Studio::PaintToolbar },
        { m_TabsBox, &Studio::PaintTabs },
        { m_CanvasBox, &Studio::PaintCanvas },
        { m_PanelBox, &Studio::PaintPanel },
    };

    for (size_t i = 0; i < sizeof(sections) / sizeof(sections[0]); i++)
    {
        Box area = Intersect(Intersect(sections[i].Area, clip), MakeBox(0, 0, target.Width, target.Height));
        if (area.Empty())
            continue;
        m_Painter.Begin(target, area);
        (this->*sections[i].Draw)();
        PaintFocus();
        m_Painter.End();
    }
}

void Studio::PaintFocus()
{
    if (m_Focus < 0 || m_Focus >= m_Controls.Count() || !m_Active)
        return;
    const Control &control = m_Controls[m_Focus];
    if (control.Id != Part::Canvas)
        m_Painter.Frame(control.Area, (float)S(6), (float)Max(2, S(2)), 0xFFFFFFFF);
}

void Studio::PaintButton(const Control &control, Icon icon, bool selected, bool enabled)
{
    Pixel color = selected ? m_Palette.OnAccent : m_Palette.Ink;

    if (selected)
        m_Painter.Round(control.Area, (float)S(8), m_Palette.Accent);
    if (enabled && Hot(control.Id, control.Index))
        m_Painter.Round(control.Area, (float)S(8), Down(control.Id, control.Index) ? PressTint : HoverTint);
    m_Painter.Glyph(icon, control.Area, S(20), enabled ? color : (color & 0x00FFFFFF) | 0x5C000000);
}

int Studio::OptionLimit() const
{
    const Control *view = Find(Part::View, 0);

    return view ? view->Area.Left - S(18) : m_Width - S(7);
}

Box Studio::PlaceBox() const
{
    int right = OptionLimit();

    return MakeBox(right - S(100), S(1), right, S(BarHeight - 1));
}

void Studio::PaintOptions()
{
    wchar_t text[160], format[64];
    const Control *view = Find(Part::View, 0);
    int limit = OptionLimit(), used = 0;

    m_Painter.Fill(MakeBox(0, 0, m_Width, S(BarHeight)), m_Palette.Panel);
    m_Painter.Fill(MakeBox(0, 0, m_Width, S(1)), m_Palette.Divider);
    m_Painter.Fill(MakeBox(0, S(BarHeight - 1), m_Width, S(BarHeight)), m_Palette.Divider);
    PaintButton(*Find(Part::Undo, 0), Icon::Undo, false, Doc() && Doc()->CanUndo());
    PaintButton(*Find(Part::Redo, 0), Icon::Redo, false, Doc() && Doc()->CanRedo());
    for (int i = 0; i < m_Controls.Count(); i++)
    {
        const Control &control = m_Controls[i];
        bool name = control.Index == (int)Option::Name, info = control.Index == (int)Option::Info;
        if (control.Id != Part::Option || control.Area.Left >= limit)
            continue;
        OptionText((Option)control.Index, text, 160);
        used = Max(used, control.Area.Right);
        m_Painter.Text(text, MakeBox(control.Area.Left, control.Area.Top, Min(control.Area.Right, limit),
                                     control.Area.Bottom), Font(14, name ? 600 : 400), Align::Left,
                       info && m_Notice ? m_Palette.Accent :
                       name || (!info && Hot(Part::Option, control.Index)) ? m_Palette.Ink : m_Palette.Muted);
    }
    if (m_PlaceX >= 0 && used + S(18) <= PlaceBox().Left)
    {
        Format(text, 160, L"%s%d, %d", L"", m_PlaceX, m_PlaceY);
        m_Painter.Text(text, PlaceBox(), Font(14), Align::Right, m_Palette.Muted);
    }
    if (view)
    {
        const View &look = m_Tabs[m_Current]->Look;
        Load(IDS_VIEW_VALUE, format, 64);
        Format(text, 160, format, NULL, Round(look.Angle), Max(1, Round(look.Zoom * 100)));
        m_Painter.Text(text, view->Area, Font(14), Align::Left, Hot(Part::View, 0) ? m_Palette.Ink : m_Palette.Muted);
    }
}

void Studio::PaintToolbar()
{
    static_assert((int)Icon::SelectEllipse + (int)Tool::Count - ToolSlots == (int)Icon::Adjustment,
                  "Every tool needs its icon");

    m_Painter.Fill(m_ToolBox, m_Palette.Panel);
    for (int i = 0; i < ToolSlots; i++)
    {
        int shown = m_Settings.Shown[i];
        PaintButton(*Find(Part::Tool, i), shown < ToolSlots ? (Icon)shown :
                    (Icon)((int)Icon::SelectEllipse + shown - ToolSlots), m_Settings.CurrentTool == shown, true);
    }
    for (int i = 1; i >= 0; i--)
    {
        const Box &box = Find(Part::Swatch, i)->Area;
        m_Painter.Fill(box, m_Settings.Colors[i]);
        m_Painter.Frame(box, 0, (float)S(2), m_Palette.Ink);
    }
}

void Studio::PaintTabs()
{
    wchar_t text[160];

    m_Painter.Fill(m_TabsBox, m_Palette.Desk);
    for (int i = 0; i < m_TabCount; i++)
    {
        const Control *control = Find(Part::Tab, i);
        bool current = i == m_Current;
        Box box = control->Area;
        if (box.Empty())
            continue;
        if (current)
            m_Painter.Fill(box, m_Palette.Panel);
        else if (Hot(Part::Tab, i))
            m_Painter.Fill(box, HoverTint);
        box.Left += S(16);
        box.Right = Max(box.Left, box.Right - S(14));
        Format(text, 160, m_Tabs[i]->Doc->Modified() ? L"%s *" : L"%s", m_Tabs[i]->Title, 0, 0);
        m_Painter.Text(text, box, Font(13), Align::Left, current ? m_Palette.Ink : m_Palette.Muted);
    }
}

void Studio::PaintCanvas()
{
    m_Painter.Fill(m_CanvasBox, m_Palette.Desk);
    if (!Doc())
        return;
    PaintArt(m_Painter.Clip());
    PaintGrid(m_Painter.Clip());
    PaintSelection(m_Painter.Clip());
    PaintOverlays();
}

float Studio::RingRadius() const
{
    return Doc() ? m_Settings.Size[Slot()] * m_Tabs[m_Current]->Look.Zoom / 2 : 0;
}

void Studio::PaintPath(bool close)
{
    plutovg_canvas_t *canvas = m_Painter.Canvas();

    for (int pass = 0; pass < 2; pass++)
    {
        for (int i = 0; i < m_Path.Count(); i++)
        {
            Point p = ToScreen(m_Path[i].X, m_Path[i].Y);
            if (i)
                plutovg_canvas_line_to(canvas, p.X, p.Y);
            else
                plutovg_canvas_move_to(canvas, p.X, p.Y);
        }
        if (close)
        {
            Point p = ToScreen(m_To.X, m_To.Y);
            plutovg_canvas_line_to(canvas, p.X, p.Y);
        }
        m_Painter.FinishPath(pass ? 0xFFFFFFFF : 0xFF000000, (pass ? 1.2f : 3) * m_Scale);
    }
}

void Studio::PaintHandles(const Point p[4])
{
    for (int i = 0; i < 4; i++)
    {
        const Point &a = p[i], &c = p[(i + 1) & 3];
        m_Painter.Line(a.X, a.Y, c.X, c.Y, 1.5f * m_Scale, m_Palette.Accent);
    }
    for (int i = 0; i < 8; i++)
    {
        const Point &a = p[i / 2], &c = p[(i / 2 + (i & 1)) & 3];
        m_Painter.Circle((a.X + c.X) / 2, (a.Y + c.Y) / 2, 6 * m_Scale, 0xFFFFFFFF);
        m_Painter.Ring((a.X + c.X) / 2, (a.Y + c.Y) / 2, 5 * m_Scale, 2 * m_Scale, m_Palette.Accent);
    }
}

void Studio::PaintTransform()
{
    Point p[4];

    for (int i = 0; i < 4; i++)
        p[i] = ToScreen(m_Quad[i].X, m_Quad[i].Y);
    PaintHandles(p);
}

void Studio::PaintGuides()
{
    const Tab *tab = m_Tabs[m_Current];

    for (int axis = 0; axis < 2; axis++)
    {
        int extent = axis ? tab->Doc->Height() : tab->Doc->Width();
        float other = (float)(axis ? tab->Doc->Width() : tab->Doc->Height()), step = GridStep();
        for (int i = 1; m_Settings.Grid && i * step < extent; i++)
        {
            Point a = axis ? ToScreen(0, i * step) : ToScreen(i * step, 0);
            Point b = axis ? ToScreen(other, i * step) : ToScreen(i * step, other);
            m_Painter.Line(a.X, a.Y, b.X, b.Y, m_Scale, i % 5 ? 0x40808080 : 0x90808080);
        }
        for (int i = 0; i < tab->GuideCount[axis]; i++)
        {
            float place = (float)tab->Guides[axis][i];
            Point a = axis ? ToScreen(0, place) : ToScreen(place, 0), b = axis ? ToScreen(other, place) : ToScreen(place, other);
            if (place < 0 || place > extent)
                continue;
            m_Painter.Line(a.X, a.Y, b.X, b.Y, 3 * m_Scale, 0x99000000);
            m_Painter.Line(a.X, a.Y, b.X, b.Y, 1.5f * m_Scale, m_Palette.Accent);
        }
    }
}

void Studio::PaintOverlays()
{
    Tool tool = CurrentTool();
    plutovg_canvas_t *canvas = m_Painter.Canvas();

    PaintGuides();
    if (m_Drag == Drag::Select)
    {
        Point p[4] = { ToScreen(m_From.X, m_From.Y), ToScreen(m_To.X, m_From.Y), ToScreen(m_To.X, m_To.Y),
                       ToScreen(m_From.X, m_To.Y) };
        for (int pass = 0; pass < 2; pass++)
        {
            float dashes[] = { (float)S(4), (float)S(4) };
            int count = tool == Tool::SelectEllipse ? 64 : 4;
            for (int i = 0; i < count; i++)
            {
                Point at = p[i & 3];
                if (count > 4)
                {
                    float u = 0.5f + cosf(i * 0.09817477f) / 2, v = 0.5f + sinf(i * 0.09817477f) / 2;
                    at = ToScreen(m_From.X + (m_To.X - m_From.X) * u, m_From.Y + (m_To.Y - m_From.Y) * v);
                }
                if (i)
                    plutovg_canvas_line_to(canvas, at.X, at.Y);
                else
                    plutovg_canvas_move_to(canvas, at.X, at.Y);
            }
            plutovg_canvas_close_path(canvas);
            plutovg_canvas_set_dash(canvas, 0, dashes, pass ? 2 : 0);
            m_Painter.FinishPath(pass ? 0xFFFFFFFF : 0xFF000000, m_Scale);
        }
        plutovg_canvas_set_dash(canvas, 0, NULL, 0);
    }
    else if (m_Drag == Drag::Lasso && m_Path.Count() > 1)
        PaintPath(false);
    else if (m_Drag == Drag::Gradient)
    {
        Point a = ToScreen(m_From.X, m_From.Y), b = ToScreen(m_To.X, m_To.Y);
        m_Painter.Line(a.X, a.Y, b.X, b.Y, 3 * m_Scale, 0xFF000000);
        m_Painter.Line(a.X, a.Y, b.X, b.Y, 1.2f * m_Scale, 0xFFFFFFFF);
        m_Painter.Ring(a.X, a.Y, 5 * m_Scale, 2 * m_Scale, m_Palette.Accent);
        m_Painter.Ring(b.X, b.Y, 5 * m_Scale, 2 * m_Scale, m_Palette.Accent);
    }
    if (m_Polygon)
        PaintPath(true);
    if (m_Transforming)
        PaintTransform();
    if ((tool == Tool::Clone || tool == Tool::Heal) && m_HasClone && !m_Transforming)
    {
        Point at = ToDocument(m_X, m_Y), from = m_CloneFrom;
        if (m_CloneAligned && m_Inside)
        {
            from.X = at.X + m_CloneX;
            from.Y = at.Y + m_CloneY;
        }
        from = ToScreen(from.X, from.Y);
        for (int pass = 0; pass < 2; pass++)
        {
            m_Painter.Line(from.X - 7 * m_Scale, from.Y, from.X + 7 * m_Scale, from.Y, (3 - 2 * pass) * m_Scale,
                           pass ? 0xFFFFFFFF : 0xFF000000);
            m_Painter.Line(from.X, from.Y - 7 * m_Scale, from.X, from.Y + 7 * m_Scale, (3 - 2 * pass) * m_Scale,
                           pass ? 0xFFFFFFFF : 0xFF000000);
        }
    }
    for (int i = 0; Mirrors(tool) && !m_Transforming && i < 2; i++)
    {
        float w = (float)Doc()->Width(), h = (float)Doc()->Height();
        Point a = i ? ToScreen(0, h / 2) : ToScreen(w / 2, 0), b = i ? ToScreen(w, h / 2) : ToScreen(w / 2, h);
        if (!(m_Settings.Mirror & (i ? MirrorTops : MirrorSides)))
            continue;
        m_Painter.Line(a.X, a.Y, b.X, b.Y, 3 * m_Scale, 0x99000000);
        m_Painter.Line(a.X, a.Y, b.X, b.Y, m_Scale, m_Palette.Accent);
    }
    if (tool == Tool::Crop && m_HasCrop)
        PaintCrop();
    if (m_Tabs[m_Current]->HasRuler)
        PaintRuler();
    if (m_Typing)
    {
        Point top;
        float height;
        TypedCaret(&top, &height);
        Point a = ToScreen(top.X, top.Y), b = ToScreen(top.X, top.Y + height);
        m_Painter.Line(a.X, a.Y, b.X, b.Y, 3 * m_Scale, m_CaretOn ? 0xFFFFFFFF : 0x60FFFFFF);
        m_Painter.Line(a.X, a.Y, b.X, b.Y, m_Scale, m_CaretOn ? 0xFF000000 : 0x60000000);
    }
    if (m_Inside && !m_SpaceDown && HasSize(tool) && tool != Tool::Shapes && !m_Transforming && RingRadius() >= 3 * m_Scale &&
        (m_Hot.Id == Part::Canvas || m_Stroke.Active()))
    {
        m_Painter.Ring(m_X, m_Y, RingRadius(), 1.5f * m_Scale, 0xFFFFFFFF);
        m_Painter.Ring(m_X, m_Y, RingRadius() + 1.5f * m_Scale, m_Scale, 0xFF000000);
    }
}

void Studio::PaintCrop()
{
    Box b = m_CropBox;
    int w = Doc()->Width(), h = Doc()->Height();
    Point p[4] = { ToScreen((float)b.Left, (float)b.Top), ToScreen((float)b.Right, (float)b.Top),
                   ToScreen((float)b.Right, (float)b.Bottom), ToScreen((float)b.Left, (float)b.Bottom) };
    Point o[4] = { ToScreen(0, 0), ToScreen((float)w, 0), ToScreen((float)w, (float)h), ToScreen(0, (float)h) };
    plutovg_canvas_t *canvas = m_Painter.Canvas();

    for (int i = 0; i < 4; i++)
    {
        if (i)
            plutovg_canvas_line_to(canvas, o[i].X, o[i].Y);
        else
            plutovg_canvas_move_to(canvas, o[i].X, o[i].Y);
    }
    plutovg_canvas_close_path(canvas);
    for (int i = 3; i >= 0; i--)
    {
        if (i < 3)
            plutovg_canvas_line_to(canvas, p[i].X, p[i].Y);
        else
            plutovg_canvas_move_to(canvas, p[i].X, p[i].Y);
    }
    plutovg_canvas_close_path(canvas);
    plutovg_canvas_set_fill_rule(canvas, PLUTOVG_FILL_RULE_EVEN_ODD);
    m_Painter.SetColor(0x99000000);
    plutovg_canvas_fill(canvas);
    plutovg_canvas_set_fill_rule(canvas, PLUTOVG_FILL_RULE_NON_ZERO);
    PaintHandles(p);
}

void Studio::PaintRuler()
{
    const Tab *tab = m_Tabs[m_Current];
    Point a = ToScreen(tab->Ruler[0].X, tab->Ruler[0].Y), b = ToScreen(tab->Ruler[1].X, tab->Ruler[1].Y);
    float length = hypotf(b.X - a.X, b.Y - a.Y), ux, uy, step = 10;
    static const float Steps[] = { 1, 2, 5, 10, 20, 50, 100, 200, 500, 1000, 2000, 5000 };

    if (length < 1)
        return;
    ux = (b.X - a.X) / length;
    uy = (b.Y - a.Y) / length;
    for (size_t i = 0; i < sizeof(Steps) / sizeof(Steps[0]); i++)
    {
        step = Steps[i] * tab->Look.Zoom;
        if (step >= 6 * m_Scale)
            break;
    }
    m_Painter.Line(a.X, a.Y, b.X, b.Y, 4 * m_Scale, 0x99000000);
    m_Painter.Line(a.X, a.Y, b.X, b.Y, 2 * m_Scale, m_Palette.Accent);
    for (int i = 1; i * step < length && i < 2000; i++)
    {
        float reach = (i % 10 ? i % 5 ? 5 : 9 : 14) * m_Scale, x = a.X + ux * i * step, y = a.Y + uy * i * step;
        if (!Inflate(m_CanvasBox, S(20)).Contains((int)x, (int)y))
            continue;
        m_Painter.Line(x, y, x - uy * reach, y + ux * reach, m_Scale, m_Palette.Accent);
    }
    m_Painter.Circle(a.X, a.Y, 6 * m_Scale, 0xFFFFFFFF);
    m_Painter.Ring(a.X, a.Y, 5 * m_Scale, 2 * m_Scale, m_Palette.Accent);
    m_Painter.Circle(b.X, b.Y, 6 * m_Scale, 0xFFFFFFFF);
    m_Painter.Ring(b.X, b.Y, 5 * m_Scale, 2 * m_Scale, m_Palette.Accent);
}

static Pixel FromHsl(float h, float s, float l)
{
    float v = l + s * Min(l, 1 - l);
    Hsv color = { h, v > 0 ? 2 * (1 - l / v) : 0, v };
    return FromHsv(color);
}

void Studio::PaintWheel(const Box &box)
{
    float unit = box.Width() / 160.0f, angle;
    const Surface &target = m_Painter.Target();
    Box clip = Intersect(box, m_Painter.Clip());

    if (!m_WheelImage || m_WheelImage->Width != box.Width() || m_WheelHue != m_Hsv.H)
    {
        Drop(m_WheelImage);
        m_WheelImage = Image::Create(box.Width(), box.Height());
        m_WheelHue = m_Hsv.H;
        for (int y = 0; m_WheelImage && y < box.Height(); y++)
        {
            for (int x = 0; x < box.Width(); x++)
            {
                float dx = (x + 0.5f) / unit - 80, dy = (y + 0.5f) / unit - 80, distance = hypotf(dx, dy);
                float cover = Clamp((76 - distance) * unit + 0.5f, 0.0f, 1.0f) *
                              Clamp((distance - 56) * unit + 0.5f, 0.0f, 1.0f);
                Pixel p = 0;
                if (cover > 0)
                    p = ScalePixel(FromHsl(atan2f(dx, -dy) * 57.29578f + 360, 0.78f, 0.56f), Round(cover * 255));
                if (fabsf(dx) <= 34 && fabsf(dy) <= 34)
                {
                    Hsv color = { m_Hsv.H, (dx + 34) / 68, 1 - (dy + 34) / 68 };
                    p = FromHsv(color);
                }
                m_WheelImage->Row(y)[x] = p;
            }
        }
    }
    for (int y = clip.Top; m_WheelImage && y < clip.Bottom; y++)
    {
        Pixel *row = target.Data + (size_t)y * target.Width;
        const Pixel *from = m_WheelImage->Row(y - box.Top);
        for (int x = clip.Left; x < clip.Right; x++)
            row[x] = Over(from[x - box.Left], row[x]);
    }
    Hsv pure = { m_Hsv.H, 1, 1 };
    float x = box.Left + (46 + m_Hsv.S * 68) * unit, y = box.Top + (46 + (1 - m_Hsv.V) * 68) * unit;
    m_Painter.Circle(x, y, 6 * unit, m_Settings.Colors[0]);
    m_Painter.Ring(x, y, 6 * unit, 2 * unit, 0xFFFFFFFF);
    angle = m_Hsv.H / 57.29578f;
    x = box.Left + (80 + sinf(angle) * 66) * unit;
    y = box.Top + (80 - cosf(angle) * 66) * unit;
    m_Painter.Circle(x, y, 7 * unit, FromHsv(pure));
    m_Painter.Ring(x, y, 7 * unit, 2 * unit, 0xFFFFFFFF);
}

void Studio::PaintTip(const Box &box)
{
    float zoom = Min(1.0f, Min((float)box.Width() / m_Tip->Width, (float)box.Height() / m_Tip->Height));
    Mask *mask = ResizedMask(m_Tip, Max(1, Round(m_Tip->Width * zoom)), Max(1, Round(m_Tip->Height * zoom)),
                             Sampling::Smooth);
    const Surface &target = m_Painter.Target();
    Box area, clip;

    if (!mask)
        return;
    area = Offset(mask->Bounds(), (box.Left + box.Right - mask->Width) / 2, (box.Top + box.Bottom - mask->Height) / 2);
    clip = Intersect(area, m_Painter.Clip());
    for (int y = clip.Top; y < clip.Bottom; y++)
    {
        Pixel *row = target.Data + (size_t)y * target.Width;
        for (int x = clip.Left; x < clip.Right; x++)
            row[x] = Mix(row[x], m_Palette.Ink, mask->Row(y - area.Top)[x - area.Left]);
    }
    mask->Release();
}

void Studio::PaintPreset(const Control &control)
{
    static const float Curves[4][8] = { { 4, 14, 30, 2, 60, 26, 96, 10 }, { 4, 16, 30, 2, 60, 26, 96, 8 },
                                        { 4, 14, 30, 2, 60, 26, 96, 10 }, { 6, 14, 30, 4, 60, 24, 94, 10 } };
    static const float Widths[] = { 9, 3, 9, 13 };
    static const float Dashes[] = { 3, 2, 7, 1, 2, 3 };
    bool own = control.Index == BrushCount - 1;
    const float *c = Curves[own ? 0 : control.Index];
    bool chosen = control.Index == m_Settings.Preset;
    plutovg_canvas_t *canvas = m_Painter.Canvas();
    wchar_t text[64];
    Box box = control.Area;

    m_Painter.Round(box, (float)S(6), m_Palette.Desk);
    if (Hot(Part::Preset, control.Index))
        m_Painter.Round(box, (float)S(6), Down(Part::Preset, control.Index) ? PressTint : HoverTint);
    m_Painter.Frame(box, (float)S(6), (float)Max(1, S(chosen ? 2 : 1)), chosen ? m_Palette.Accent : m_Palette.Track);
    Load(BrushName(control.Index), text, 64);
    if (own)
    {
        PaintTip(MakeBox(box.Left + S(10), box.Top + S(8), box.Left + S(110), box.Bottom - S(8)));
        m_Painter.Text(text, MakeBox(box.Left + S(123), box.Top, box.Right, box.Bottom), Font(12), Align::Center,
                       m_Palette.Ink);
        return;
    }
    plutovg_canvas_save(canvas);
    plutovg_canvas_translate(canvas, box.Left + (box.Width() - 100 * m_Scale) / 2, box.Top + 7 * m_Scale);
    plutovg_canvas_scale(canvas, m_Scale, m_Scale);
    plutovg_canvas_move_to(canvas, c[0], c[1]);
    plutovg_canvas_cubic_to(canvas, c[2], c[3], c[4], c[5], c[6], c[7]);
    plutovg_canvas_set_line_cap(canvas, control.Index & 1 ? PLUTOVG_LINE_CAP_ROUND : PLUTOVG_LINE_CAP_BUTT);
    if (control.Index == 2)
        plutovg_canvas_set_dash(canvas, 0, Dashes, 6);
    m_Painter.FinishPath(control.Index == 3 ? (m_Palette.Ink & 0x00FFFFFF) | 0x66000000 : m_Palette.Ink,
                         Widths[control.Index]);
    plutovg_canvas_restore(canvas);
    m_Painter.Text(text, MakeBox(box.Left, box.Top + S(33), box.Right, box.Top + S(49)), Font(12), Align::Center,
                   m_Palette.Ink);
}

void Studio::PaintSlider(const Box &box, int label, const wchar_t *value, float part)
{
    wchar_t text[64];
    int track = box.Top + S(26), knob;
    Box line = MakeBox(box.Left, box.Top, box.Right, box.Top + S(18));

    Load(label, text, 64);
    m_Painter.Text(text, line, Font(13), Align::Left, m_Palette.Ink);
    m_Painter.Text(value, line, Font(13), Align::Right, m_Palette.Muted);
    knob = box.Left + Round(box.Width() * part);
    m_Painter.Round(MakeBox(box.Left, track, box.Right, track + S(4)), (float)S(2), m_Palette.Track);
    if (knob > box.Left)
        m_Painter.Round(MakeBox(box.Left, track, knob, track + S(4)), (float)S(2), m_Palette.Accent);
    m_Painter.Circle((float)knob, track + S(4) / 2.0f, 7 * m_Scale, m_Palette.Ink);
}

static float SizeToPart(float size)
{
    return powf(Clamp((size - 1) / 499, 0.0f, 1.0f), 1 / 2.7f);
}

void Studio::PaintThumbnail(const Box &box, const Image *image, const Mask *mask)
{
    int width = mask ? mask->Width : image->Width, height = mask ? mask->Height : image->Height;
    float zoom = Min((float)width / box.Width(), (float)height / box.Height());
    float left = (width - box.Width() * zoom) / 2, top = (height - box.Height() * zoom) / 2;
    const Surface &target = m_Painter.Target();
    Box clip = Intersect(box, m_Painter.Clip());

    m_Painter.Round(box, (float)S(3), m_Palette.Paper);
    for (int y = clip.Top; y < clip.Bottom; y++)
    {
        Pixel *row = target.Data + (size_t)y * target.Width;
        for (int x = clip.Left; x < clip.Right; x++)
        {
            unsigned sum[4] = { 0, 0, 0, 0 };
            int edgeX = Min(x - box.Left, box.Right - 1 - x), edgeY = Min(y - box.Top, box.Bottom - 1 - y);
            float cx = S(3) - edgeX - 0.5f, cy = S(3) - edgeY - 0.5f;
            if (cx > 0 && cy > 0 && cx * cx + cy * cy > S(3) * S(3))
                continue;
            for (int k = 0; k < 16; k++)
            {
                int u = Clamp((int)(left + (x - box.Left + ((k & 3) + 0.5f) / 4) * zoom), 0, width - 1);
                int v = Clamp((int)(top + (y - box.Top + ((k >> 2) + 0.5f) / 4) * zoom), 0, height - 1);
                Pixel p = mask ? 0xFF000000 | mask->Row(v)[u] * 0x010101u : image->Row(v)[u];
                sum[0] += AlphaOf(p);
                sum[1] += RedOf(p);
                sum[2] += GreenOf(p);
                sum[3] += BlueOf(p);
            }
            row[x] = Over(MakePixel(sum[0] / 16, sum[1] / 16, sum[2] / 16, sum[3] / 16), row[x]);
        }
    }
}

void Studio::PaintLayer(const Control &control)
{
    const Layer &layer = Doc()->LayerAt(control.Index);
    bool active = control.Index == Doc()->ActiveIndex();
    int top = RowTop(control.Index);
    Box box = MakeBox(control.Area.Left, top, control.Area.Right, top + S(RowHeight));
    Box eye = MakeBox(box.Left + S(3), top + S(3), box.Left + S(29), top + S(45));
    wchar_t text[96], name[64], format[32];
    int left = box.Left + Indent(control.Index), words = left + S(97);

    if (active)
        m_Painter.Round(box, (float)S(6), m_Palette.Chosen);
    if (Hot(Part::LayerRow, control.Index) || Hot(Part::LayerInfo, control.Index))
        m_Painter.Round(box, (float)S(6), HoverTint);
    if (Hot(Part::LayerEye, control.Index))
        m_Painter.Round(eye, (float)S(6), HoverTint);
    m_Painter.Glyph(layer.Visible ? Icon::Eye : Icon::EyeOff, eye, S(20),
                    layer.Visible ? m_Palette.Ink : m_Palette.Muted);
    Box picture = MakeBox(left + S(layer.Clipped ? 42.0f : 34.0f), top + S(5), left + S(92), top + S(43));
    if (layer.Clipped)
        m_Painter.Round(MakeBox(left + S(34), top + S(5), left + S(37), top + S(43)), S(3) / 2.0f,
                        m_Palette.Accent);
    if (IsPlain(layer))
        PaintThumbnail(picture, layer.Pixels, NULL);
    else
    {
        m_Painter.Round(picture, (float)S(3), m_Palette.Track);
        if (Hot(Part::LayerFold, control.Index))
            m_Painter.Round(picture, (float)S(3), HoverTint);
        m_Painter.Glyph(!layer.Group ? Icon::Adjustment : layer.Closed ? Icon::Folder : Icon::FolderOpen, picture, S(20),
                        m_Palette.Ink);
    }
    if (layer.Cover)
    {
        Box hide = MakeBox(left + S(94), top + S(5), left + S(132), top + S(43));
        PaintThumbnail(hide, NULL, layer.Cover);
        if (layer.CoverOff)
            m_Painter.Line((float)hide.Left, (float)hide.Bottom, (float)hide.Right, (float)hide.Top, 2 * m_Scale,
                           m_Palette.Accent);
        if (active)
            m_Painter.Frame(Doc()->OnCover() ? hide : picture, (float)S(3), (float)Max(2, S(2)), m_Palette.Accent);
        words = left + S(136);
    }
    m_Painter.Text(layer.Name, MakeBox(words, top + S(5), box.Right - S(3), top + S(25)), Font(14, 600),
                   Align::Left, m_Palette.Ink);
    if (!Doc()->Shown(control.Index))
        Load(IDS_HIDDEN, text, 96);
    else
    {
        Load(BlendName(layer.Mode), name, 64);
        Load(IDS_LAYER_INFO, format, 32);
        Format(text, 96, layer.Opacity == 255 ? L"%s" : format, name, (layer.Opacity * 100 + 127) / 255, 0);
        if (layer.Locked)
        {
            Format(name, 64, L"%s", text, 0, 0);
            Load(IDS_LOCKED_INFO, format, 32);
            Format(text, 96, format, name, 0, 0);
        }
    }
    m_Painter.Text(text, MakeBox(words, top + S(25), box.Right - S(3), top + S(42)), Font(12),
                   Align::Left, active ? m_Palette.OnChosen : m_Palette.Muted);
}

void Studio::PaintStep(const Control &control)
{
    int top = m_RowsBox.Top + control.Index * S(StepHeight) - m_RowScroll, now = Doc()->Position();
    Box box = MakeBox(m_RowsBox.Left, top, m_RowsBox.Right, top + S(StepHeight));
    wchar_t text[96];

    if (control.Index == now)
        m_Painter.Round(box, (float)S(4), m_Palette.Chosen);
    else if (Hot(Part::Step, control.Index))
        m_Painter.Round(box, (float)S(4), HoverTint);
    StepText(control.Index ? Doc()->StepName(control.Index - 1) : IDS_STEP_START, text, 96);
    m_Painter.Text(text, MakeBox(box.Left + S(8), top, box.Right - S(8), box.Bottom),
                   Font(13, control.Index == now ? 600 : 400), Align::Left,
                   control.Index > now ? m_Palette.Muted : m_Palette.Ink);
}

void Studio::PaintPanel()
{
    int left = m_PanelBox.Left + S(7);
    wchar_t text[64], format[64];
    Pixel color = m_Settings.Colors[0];
    int slot = Slot();
    const Control *wheel = Find(Part::Wheel, 0), *size = Find(Part::SizeSlider, 0);
    const Control *opacity = Find(Part::OpacitySlider, 0);
    Control rows[2 * MaxLayers];
    int count = 0;

    m_Painter.Fill(m_PanelBox, m_Palette.Panel);
    if (wheel)
    {
        int top = wheel->Area.Top;
        PaintWheel(wheel->Area);
        text[0] = '#';
        for (int i = 0; i < 6; i++)
            text[i + 1] = L"0123456789ABCDEF"[(color >> (20 - i * 4)) & 15];
        text[7] = 0;
        m_Painter.Text(text, MakeBox(left + S(140), top + S(20.5f), m_Width - S(7), top + S(38.7f)), Font(13, 600),
                       Align::Left, Hot(Part::Code, 0) ? m_Palette.Accent : m_Palette.Ink);
        for (int i = 0; i < 3; i++)
        {
            static const wchar_t *const Names[] = { L"R %d", L"G %d", L"B %d" };
            Format(text, 64, Names[i], NULL, (int)(color >> (16 - i * 8)) & 255, 0);
            m_Painter.Text(text, MakeBox(left + S(140), top + S(44.7f + i * 24.2f), m_Width - S(7),
                                         top + S(62.9f + i * 24.2f)), Font(13), Align::Left, m_Palette.Muted);
        }
    }
    for (int i = 0; i < BrushCount; i++)
    {
        const Control *preset = Find(Part::Preset, i);
        if (preset)
            PaintPreset(*preset);
    }
    if (size)
    {
        Load(IDS_PIXELS, format, 64);
        Format(text, 64, format, NULL, Round(m_Settings.Size[slot]), 0);
        PaintSlider(size->Area, IDS_SIZE, text, SizeToPart(m_Settings.Size[slot]));
    }
    if (opacity)
    {
        Load(IDS_PERCENT, format, 64);
        Format(text, 64, format, NULL, m_Settings.Opacity[slot], 0);
        PaintSlider(opacity->Area, IDS_OPACITY, text, m_Settings.Opacity[slot] / 100.0f);
    }

    if (m_LayersTop > m_PanelBox.Top)
        m_Painter.Fill(MakeBox(left, m_LayersTop, left + S(242), m_LayersTop + Max(1, S(1))), m_Palette.Divider);
    for (int i = 0; i < 2; i++)
    {
        Load(i ? IDS_HISTORY : IDS_LAYERS, text, 64);
        m_Painter.Text(text, Find(Part::Page, i)->Area, Font(15, 600), Align::Left,
                       m_ShowSteps == (i != 0) || Hot(Part::Page, i) ? m_Palette.Ink : m_Palette.Muted);
    }
    if (!m_ShowSteps)
    {
        PaintButton(*Find(Part::AddLayer, 0), Icon::Add, false, Doc() && Doc()->LayerCount() < MaxLayers);
        PaintButton(*Find(Part::DeleteLayer, 0), Icon::Delete, false, Doc() && Doc()->CanDelete());
    }
    if (!Doc())
        return;
    for (int i = 0; i < m_Controls.Count() && count < 2 * MaxLayers; i++)
    {
        if (m_Controls[i].Id == Part::LayerRow || m_Controls[i].Id == Part::Step)
            rows[count++] = m_Controls[i];
    }
    Surface target = m_Painter.Target();
    Box clip = Intersect(m_Painter.Clip(), m_RowsBox), old = m_Painter.Clip();
    if (clip.Empty())
        return;
    m_Painter.Begin(target, clip);
    for (int i = 0; i < count; i++)
    {
        if (rows[i].Id == Part::Step)
            PaintStep(rows[i]);
        else
            PaintLayer(rows[i]);
    }
    if (m_Drag == Drag::Row && m_DropRow >= 0)
    {
        int y = m_RowsBox.Top + m_DropRow * S(RowPitch) - m_RowScroll - S(2);
        m_Painter.Fill(MakeBox(m_RowsBox.Left + S(10.0f * Min(m_DropDepth, 5)), y, m_RowsBox.Right, y + S(3)), m_Palette.Accent);
    }
    m_Painter.Begin(target, old);
}

}
