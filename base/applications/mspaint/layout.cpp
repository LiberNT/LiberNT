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

static const float PanelWidth = 248;
static const float PanelInside = 228;
static const float FooterHeight = 30;
static const float ValueWidth = 48;
static const float MinToolHeight = 600;
static const int SampleColumns = 12, SampleRows = 7;

static const int PageNames[] = { IDS_COLOR, IDS_SWATCHES, IDS_BRUSHES, IDS_TOOL_SETTINGS, IDS_LAYERS, IDS_HISTORY };

static const struct { int Name, Menu; } Fields[] = {
    { IDS_SIZE, IDM_SIZE }, { IDS_OPACITY, IDM_OPACITY }, { IDS_TOLERANCE, IDM_TOLERANCE }, { IDS_HARDNESS, IDM_HARDNESS },
    { IDS_SMOOTHING, IDM_SMOOTHING }, { IDS_OPACITY, 0 }
};
static_assert(sizeof(Fields) / sizeof(Fields[0]) == (size_t)Field::Count, "Every field needs its name");

static const struct { Part Id; Icon Picture; int Command; } LayerButtons[] = {
    { Part::AddLayer, Icon::Add, CMD_LAYER_NEW }, { Part::LayerGroup, Icon::Folder, CMD_LAYER_GROUP },
    { Part::LayerAdjust, Icon::Adjustment, CMD_LAYER_NEW }, { Part::LayerCover, Icon::Mask, CMD_MASK_SHOW },
    { Part::DeleteLayer, Icon::Delete, CMD_LAYER_DELETE }
};
static const int LayerButtonCount = sizeof(LayerButtons) / sizeof(LayerButtons[0]);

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
        case Option::Pressure: Load(IDS_PRESSURE, out, size); break;
        case Option::Connected: Load(IDS_CONTIGUOUS, out, size); break;
        case Option::GradientFade: Load(IDS_GRADIENT_FADE, out, size); break;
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
        case Option::GradientKind:
            Load(IDS_GRADIENT_LINEAR + m_Settings.CurrentGradient, out, size);
            break;
        case Option::Subject:
            Load(IDS_SUBJECT, out, size);
            break;
        case Option::SmartFill:
            if (Doc() && Doc()->Selection())
                Load(IDS_SMART_FILL, out, size);
            break;
        default: break;
    }
}

void Studio::StatusText(wchar_t *out, int size) const
{
    wchar_t format[64], name[64];
    Tool tool = CurrentTool();

    out[0] = 0;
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
        Load(m_Stops.Count() ? IDS_MAGNET_HINT : IDS_POLYGON_HINT, out, size);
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
            return;
        Load(IDS_SELECTION_VALUE, format, 64);
        Format(out, size, format, NULL, box.Width(), box.Height());
    }
}

const Option *Studio::OptionSet() const
{
    static const Option Sets[][6] = {
        { Option::Size, Option::Opacity, Option::Smoothing, Option::Pressure },
        { Option::Size, Option::Opacity, Option::Hardness, Option::Smoothing, Option::Pressure },
        { Option::Opacity, Option::Tolerance, Option::Connected },
        { Option::Tolerance, Option::Connected, Option::Subject, Option::SmartFill },
        { Option::ShapeKind, Option::ShapeMode, Option::Size, Option::Opacity },
        { Option::Font, Option::Opacity },
        { Option::GradientKind, Option::Opacity, Option::GradientFade },
        { Option::Name },
        { Option::Subject, Option::SmartFill },
    };
    Tool tool = CurrentTool();

    if (m_Transforming)
        return Sets[7];
    if (tool == Tool::Shapes)
        return Sets[4];
    if (HasSize(tool))
        return Sets[tool != Tool::Pencil && tool != Tool::Nib && (tool != Tool::Brush || m_Settings.Preset == 1)];
    if (tool == Tool::Fill || tool == Tool::Wand)
        return Sets[tool == Tool::Fill ? 2 : 3];
    if (tool == Tool::Text)
        return Sets[5];
    if (tool == Tool::Gradient)
        return Sets[6];
    return Sets[GroupOf(tool) == Tool::SelectRect || GroupOf(tool) == Tool::SelectFree ? 8 : 7];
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
    m_Palette.Field = Tint(base, white, 6);
    m_Palette.Paper = Tint(base, white, 85);
    if (m_Width)
        m_Device->Invalidate(MakeBox(0, 0, m_Width, m_Height));
}

int Studio::FieldName(Field field)
{
    return Fields[(int)field].Name;
}

int Studio::OptionMenu(Option option) const
{
    if (FieldOf(option) != Field::Count)
        return Fields[(int)FieldOf(option)].Menu;
    switch (option)
    {
        case Option::Name: return CurrentTool() == Tool::Brush && !m_Transforming ? IDM_BRUSH : 0;
        case Option::ShapeKind:
        case Option::ShapeMode: return IDM_SHAPE;
        case Option::GradientKind: return IDM_GRADIENT;
        default: return 0;
    }
}

const bool *Studio::OptionCheck(Option option) const
{
    switch (option)
    {
        case Option::Pressure: return &m_Settings.Pressure;
        case Option::Connected: return &m_Settings.Connected;
        case Option::GradientFade: return &m_Settings.GradientFade;
        default: return NULL;
    }
}

Field Studio::FieldOf(Option option)
{
    static_assert((int)Option::Smoothing - (int)Option::Size == (int)Field::Smoothing, "Every number option needs its field");

    return option >= Option::Size && option <= Option::Smoothing ? (Field)((int)option - (int)Option::Size) : Field::Count;
}

Field Studio::FieldOf(const Control &control)
{
    if (control.Id == Part::Field || control.Id == Part::Slider)
        return (Field)control.Index;
    return control.Id == Part::Option ? FieldOf((Option)control.Index) : Field::Count;
}

int Studio::FieldValue(Field field) const
{
    switch (field)
    {
        case Field::Size: return Round(m_Settings.Size[Slot()]);
        case Field::Opacity: return m_Settings.Opacity[Slot()];
        case Field::Tolerance: return m_Settings.Tolerance;
        case Field::Hardness: return m_Settings.Hardness;
        case Field::Smoothing: return m_Settings.Smoothing;
        case Field::LayerOpacity: return Doc() ? (Doc()->ActiveLayer().Opacity * 100 + 127) / 255 : 100;
        default: return 0;
    }
}

void Studio::FieldText(Field field, wchar_t *out, int size) const
{
    wchar_t format[64];

    if (field != Field::Tolerance)
        Load(field == Field::Size ? IDS_PIXELS : IDS_PERCENT, format, 64);
    Format(out, size, field == Field::Tolerance ? L"%d" : format, NULL, FieldValue(field), 0);
}

Box Studio::ValueBox(const Control &control) const
{
    int middle = (control.Area.Top + control.Area.Bottom) / 2, width = S(ValueWidth), top = middle - S(11);

    return MakeBox(control.Area.Right - width, top, control.Area.Right, top + S(22));
}

void Studio::LayoutOptions(int left, int right)
{
    const Option *options = OptionSet();
    wchar_t text[160];

    for (int i = -1; i < 0 || options[i] != Option::Name; i++)
    {
        Option option = i < 0 ? Option::Name : options[i];
        Field field = FieldOf(option);
        int width;
        if (option == Option::ShapeMode && m_Settings.CurrentShape <= (int)Shape::Arrow)
            continue;
        if (field != Field::Count)
            Load(FieldName(field), text, 160);
        else
            OptionText(option, text, 160);
        if (!text[0])
            continue;
        bool menu = OptionMenu(option) != 0, plain = option == Option::Name && !menu;
        width = m_Device->TextWidth(text, (int)wcslen(text), Font(12, plain ? 600 : 400));
        if (field != Field::Count)
            width += S(6) + S(ValueWidth);
        else if (OptionCheck(option))
            width += S(22);
        else if (!plain)
            width += S(menu ? 28.0f : 16.0f) + (option == Option::Name ? S(52) : 0);
        if (left + width > right)
            break;
        AddControl(Part::Option, (int)option, MakeBox(left, S(6), left + width, S(28)));
        left += width + S(12);
    }
}

static bool ToolStarts(Tool tool)
{
    return tool == Tool::Brush || tool == Tool::Shapes || tool == Tool::Ruler;
}

void Studio::LayoutToolbox(int columns)
{
    static const Tool Places[ToolSlots] = {
        Tool::Move, Tool::SelectRect, Tool::SelectFree, Tool::Wand, Tool::Crop,
        Tool::Brush, Tool::Pencil, Tool::Nib, Tool::Eraser, Tool::Fill, Tool::Blur,
        Tool::Shapes, Tool::Text, Tool::Pick, Tool::Ruler, Tool::Zoom
    };
    int left, top = S(BarHeight + 4), column = 0;

    for (int i = 0; i < ToolSlots; i++)
    {
        if (column == columns || (i && ToolStarts(Places[i])))
        {
            top += S(30) + (ToolStarts(Places[i]) ? S(7) : 0);
            column = 0;
        }
        left = S(4.0f + column++ * 30);
        AddControl(Part::Tool, (int)Places[i], MakeBox(left, top, left + S(28), top + S(28)));
    }
    left = (m_ToolBox.Width() - S(27)) / 2;
    top += S(38);
    AddControl(Part::Swatch, 1, MakeBox(left + S(9), top + S(9), left + S(27), top + S(27)));
    AddControl(Part::Swatch, 0, MakeBox(left, top, left + S(18), top + S(18)));
    AddControl(Part::Swatch, 2, MakeBox(left - S(3), top + S(32), left + S(13), top + S(48)));
    AddControl(Part::Swatch, 3, MakeBox(left + S(15), top + S(32), left + S(31), top + S(48)));
}

float Studio::LayoutPages(float y, int first, int last)
{
    int left = m_PanelBox.Left + S(10);
    wchar_t text[64];

    for (int i = first; i <= last; i++)
    {
        Load(PageNames[i], text, 64);
        int width = m_Device->TextWidth(text, (int)wcslen(text), Font(12, 600));
        AddControl(Part::Page, i, MakeBox(left, S(y + 4), left + width, S(y + 32)));
        left += width + S(14);
    }
    return y + 36;
}

float Studio::LayoutColor(float y)
{
    int left = m_PanelBox.Left + S(10), right = left + S(PanelInside);

    y = LayoutPages(y, 0, 1);
    if (m_Pages[0])
    {
        for (int i = 0; i < SampleColumns * SampleRows; i++)
        {
            int x = left + S(i % SampleColumns * 19.1f), top = S(y + i / SampleColumns * 19.1f);
            AddControl(Part::Sample, i, MakeBox(x, top, x + S(17), top + S(17)));
        }
    }
    else
    {
        AddControl(Part::Shade, 0, MakeBox(left, S(y), right, S(y + 116)));
        AddControl(Part::Hue, 0, MakeBox(left, S(y + 122), right, S(y + 132)));
    }
    AddControl(Part::Code, 0, MakeBox(left, S(y + 138), left + S(68), S(y + 160)));
    return y + 166;
}

float Studio::LayoutTool(float y)
{
    int left = m_PanelBox.Left + S(10), right = left + S(PanelInside);
    bool brush = CurrentTool() == Tool::Brush && !m_Transforming, titled = false;

    if (brush && !m_Pages[1])
    {
        y = LayoutPages(y, 2, 3);
        for (int i = 0; i < BrushCount - (m_Tip ? 0 : 1); i++, y += 26)
            AddControl(Part::Preset, i, MakeBox(left, S(y), right, S(y + 26)));
        return y + 8;
    }
    for (const Option *option = OptionSet(); *option != Option::Name; option++)
    {
        int field = (int)FieldOf(*option);
        if (field == (int)Field::Count)
            continue;
        if (!titled)
            y = LayoutPages(y, brush ? 2 : 3, 3);
        titled = true;
        AddControl(Part::Slider, field, MakeBox(left + S(78), S(y), right - S(ValueWidth), S(y + 24)));
        AddControl(Part::Field, field, MakeBox(right - S(ValueWidth), S(y), right, S(y + 24)));
        y += 24;
    }
    return y + (titled ? 8 : 0);
}

float Studio::LayoutLayers(float y)
{
    wchar_t text[64];
    int left = m_PanelBox.Left + S(10), right = left + S(PanelInside), foot = m_PanelBox.Bottom - S(FooterHeight - 1);

    Load(IDS_OPACITY, text, 64);
    int field = right - S(ValueWidth + 8) - m_Device->TextWidth(text, (int)wcslen(text), Font(12));
    AddControl(Part::LayerMode, 0, MakeBox(left, S(y + 2), field - S(8), S(y + 24)));
    AddControl(Part::Field, (int)Field::LayerOpacity, MakeBox(field, S(y + 2), right, S(y + 24)));
    for (int i = 0; i < LayerButtonCount; i++)
    {
        int x = m_PanelBox.Left + S(6 + i * (PanelWidth - 40) / (LayerButtonCount - 1));
        AddControl(LayerButtons[i].Id, 0, MakeBox(x, foot, x + S(28), foot + S(28)));
    }
    return y + 30;
}

void Studio::Layout()
{
    wchar_t text[160];
    int left, width, row, foot = m_Height - S(StatusHeight), columns = foot < S(MinToolHeight) ? 2 : 1;
    float y = BarHeight;
    Control focus = { Part::None, 0, { 0, 0, 0, 0 } };

    if (m_Focus >= 0 && m_Focus < m_Controls.Count())
        focus = m_Controls[m_Focus];
    m_Controls.Clear();
    m_StatusBox = MakeBox(0, foot, m_Width, m_Height);
    m_ToolBox = MakeBox(0, S(BarHeight), S(6.0f + 30 * columns), foot);
    m_PanelBox = MakeBox(m_Width - S(PanelWidth), S(BarHeight), m_Width, foot);
    m_TabsBox = MakeBox(m_ToolBox.Right, S(BarHeight), m_PanelBox.Left, S(BarHeight + (m_TabCount > 1 ? TabHeight : 0.0f)));
    m_CanvasBox = MakeBox(m_ToolBox.Right, m_TabsBox.Bottom, m_PanelBox.Left, foot);

    AddControl(Part::Undo, 0, MakeBox(S(4), S(3), S(32), S(31)));
    AddControl(Part::Redo, 0, MakeBox(S(32), S(3), S(60), S(31)));
    left = m_Width - S(6);
    if (Doc())
    {
        ViewText(text, 160);
        width = m_Device->TextWidth(text, (int)wcslen(text), Font(12)) + S(8);
        AddControl(Part::Zoom, 1, MakeBox(left - S(28), S(3), left, S(31)));
        AddControl(Part::View, 0, MakeBox(left - S(28) - width, S(3), left - S(28), S(31)));
        left -= S(56) + width;
        AddControl(Part::Zoom, 0, MakeBox(left, S(3), left + S(28), S(31)));
    }
    LayoutOptions(S(78), left - S(12));

    LayoutToolbox(columns);
    left = m_TabsBox.Left;
    for (int i = 0; m_TabCount > 1 && i < m_TabCount; i++)
    {
        int most = Max(S(60), m_TabsBox.Width() / m_TabCount);
        Format(text, 160, m_Tabs[i]->Doc->Modified() ? L"%s *" : L"%s", m_Tabs[i]->Title, 0, 0);
        width = Min(m_Device->TextWidth(text, (int)wcslen(text), Font(12)) + S(20), Min(most, S(260)));
        AddControl(Part::Tab, i, MakeBox(left, m_TabsBox.Top, Min(left + width, m_TabsBox.Right), m_TabsBox.Bottom));
        left += width;
    }
    AddControl(Part::Canvas, 0, m_CanvasBox);

    if (HasColor(CurrentTool()))
        y = LayoutColor(y);
    y = LayoutPages(LayoutTool(y), 4, 5);
    if (!ShowsSteps())
        y = LayoutLayers(y);
    left = m_PanelBox.Left + S(10);
    m_RowsBox = MakeBox(left, S(y), left + S(PanelInside),
                        Max(S(y), m_PanelBox.Bottom - S(ShowsSteps() ? 4 : FooterHeight)));
    if (Doc() && ShowsSteps())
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
            Box seen = Intersect(MakeBox(left, row, m_RowsBox.Right, row + S(StepHeight)), m_RowsBox);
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
        most = Max(0, m_RowCount * S(RowHeight) - m_RowsBox.Height());
        m_RowScroll = Clamp(m_RowScroll, 0, most);
        for (int k = 0; k < m_RowCount; k++)
        {
            int i = m_RowList[k];
            row = m_RowsBox.Top + k * S(RowHeight) - m_RowScroll;
            Box seen = Intersect(MakeBox(left, row, m_RowsBox.Right, row + S(RowHeight)), m_RowsBox);
            Box picture = PictureBox(i);
            if (seen.Empty())
                continue;
            AddControl(Part::LayerRow, i, seen);
            AddControl(Part::LayerEye, i, Intersect(MakeBox(picture.Left - S(27), row, picture.Left - S(3), row + S(RowHeight)),
                                                    m_RowsBox));
            if (Doc()->LayerAt(i).Group)
                AddControl(Part::LayerFold, i, Intersect(picture, m_RowsBox));
            if (Doc()->LayerAt(i).Cover)
                AddControl(Part::LayerMask, i, Intersect(Offset(picture, S(40), 0), m_RowsBox));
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

Box Studio::PictureBox(int index) const
{
    int left = m_RowsBox.Left + Indent(index) + S(28), top = RowTop(index) + S(3);

    return MakeBox(left, top, left + S(36), top + S(24));
}

Box Studio::NameBox(int index) const
{
    const Layer &layer = Doc()->LayerAt(index);
    Box box = PictureBox(index);
    int marks = HasStyles(layer) + layer.Locked, right = m_RowsBox.Right - S(6.0f + marks * 20);
    wchar_t text[64];

    if (layer.Mode != Blend::Normal && layer.Mode != Blend::Through)
    {
        Load(BlendName(layer.Mode), text, 64);
        right -= m_Device->TextWidth(text, (int)wcslen(text), Font(12)) + S(8);
    }
    return MakeBox(box.Right + S(layer.Cover ? 48 : 8), box.Top - S(3), right, box.Bottom + S(3));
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
        { m_StatusBox, &Studio::PaintStatus },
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
        m_Painter.Frame(control.Area, (float)S(3), (float)Max(2, S(2)), 0xFFFFFFFF);
}

static Pixel Shade(Pixel ink, bool enabled)
{
    return enabled ? ink : (ink & 0x00FFFFFF) | 0x5C000000;
}

void Studio::PaintButton(const Control &control, Icon icon, bool selected, bool enabled)
{
    if (selected)
        m_Painter.Round(control.Area, (float)S(3), m_Palette.Chosen);
    if (enabled && Hot(control.Id, control.Index))
        m_Painter.Round(control.Area, (float)S(3), Down(control.Id, control.Index) ? PressTint : HoverTint);
    m_Painter.Glyph(icon, control.Area, S(18), Shade(m_Palette.Ink, enabled));
}

void Studio::PaintValue(const Box &box, const wchar_t *text, bool hot, bool menu, bool enabled)
{
    m_Painter.Round(box, (float)S(3), m_Palette.Field);
    if (hot && enabled)
        m_Painter.Round(box, (float)S(3), HoverTint);
    m_Painter.Text(text, MakeBox(box.Left + S(8), box.Top, box.Right - S(menu ? 20 : 7), box.Bottom), Font(12), Align::Left,
                   Shade(m_Palette.Ink, enabled));
    if (menu)
        m_Painter.Glyph(Icon::Open, MakeBox(box.Right - S(18), box.Top, box.Right - S(4), box.Bottom), S(12),
                        Shade(m_Palette.Muted, enabled));
}

void Studio::PaintField(const Control &control, bool plain)
{
    Field field = FieldOf(control);
    Box box = ValueBox(control);
    wchar_t text[64];
    bool enabled = field < Field::LayerOpacity || Doc(), hot = enabled && Hot(control.Id, control.Index);

    if (!plain)
    {
        Load(FieldName(field), text, 64);
        m_Painter.Text(text, MakeBox(control.Area.Left, control.Area.Top, box.Left - S(6), control.Area.Bottom), Font(12),
                       Align::Left, m_Palette.Muted);
    }
    if (!plain || hot)
        m_Painter.Round(box, (float)S(3), m_Palette.Field);
    if (!plain && hot)
        m_Painter.Round(box, (float)S(3), HoverTint);
    FieldText(field, text, 64);
    m_Painter.Text(text, MakeBox(box.Left + S(2), box.Top, box.Right - S(plain ? 0 : 7), box.Bottom), Font(12), Align::Right,
                   Shade(m_Palette.Ink, enabled));
}

void Studio::ViewText(wchar_t *out, int size) const
{
    const View &look = m_Tabs[m_Current]->Look;
    int turn = Round(look.Angle), zoom = Max(1, Round(look.Zoom * 100));
    wchar_t format[64];

    Load(turn ? IDS_VIEW_VALUE : IDS_PERCENT, format, 64);
    Format(out, size, format, NULL, turn ? turn : zoom, zoom);
}

void Studio::PaintOptions()
{
    wchar_t text[160];
    const Control *view = Find(Part::View, 0);

    m_Painter.Fill(MakeBox(0, 0, m_Width, S(BarHeight)), m_Palette.Panel);
    m_Painter.Fill(MakeBox(0, S(BarHeight) - Max(1, S(1)), m_Width, S(BarHeight)), m_Palette.Divider);
    m_Painter.Fill(MakeBox(S(68), S(9), S(68) + Max(1, S(1)), S(25)), m_Palette.Divider);
    PaintButton(*Find(Part::Undo, 0), Icon::Undo, false, Doc() && Doc()->CanUndo());
    PaintButton(*Find(Part::Redo, 0), Icon::Redo, false, Doc() && Doc()->CanRedo());
    for (int i = 0; i < m_Controls.Count(); i++)
    {
        const Control &control = m_Controls[i];
        Option option = (Option)control.Index;
        bool hot = Hot(Part::Option, control.Index), menu = control.Id == Part::Option && OptionMenu(option);
        Box box = control.Area;
        if (control.Id != Part::Option)
            continue;
        if (FieldOf(option) != Field::Count)
        {
            PaintField(control, false);
            continue;
        }
        OptionText(option, text, 160);
        if (const bool *on = OptionCheck(option))
        {
            Box mark = MakeBox(box.Left, box.Top + S(4), box.Left + S(14), box.Top + S(18));
            m_Painter.Round(mark, (float)S(2), *on ? m_Palette.Accent : m_Palette.Field);
            if (*on)
                m_Painter.Glyph(Icon::Check, mark, S(12), m_Palette.OnAccent);
            else
                m_Painter.Frame(mark, (float)S(2), (float)Max(1, S(1)), m_Palette.Muted);
            box.Left = mark.Right + S(8);
            m_Painter.Text(text, box, Font(12), Align::Left, hot ? m_Palette.Accent : m_Palette.Ink);
        }
        else if (option == Option::Name && !menu)
            m_Painter.Text(text, box, Font(12, 600), Align::Left, m_Palette.Ink);
        else
        {
            if (option == Option::Name)
            {
                PaintStroke(m_Settings.Preset, MakeBox(box.Left, box.Top, box.Left + S(44), box.Bottom));
                box.Left += S(52);
            }
            PaintValue(box, text, hot, menu, true);
        }
    }
    if (!view)
        return;
    ViewText(text, 160);
    m_Painter.Text(text, view->Area, Font(12), Align::Center, Hot(Part::View, 0) ? m_Palette.Accent : m_Palette.Ink);
    PaintButton(*Find(Part::Zoom, 0), Icon::ZoomOut, false, true);
    PaintButton(*Find(Part::Zoom, 1), Icon::Zoom, false, true);
}

void Studio::PaintStatus()
{
    wchar_t text[160], format[64];
    Box box = MakeBox(S(10), m_StatusBox.Top, m_Width - S(10), m_StatusBox.Bottom);

    m_Painter.Fill(m_StatusBox, m_Palette.Panel);
    m_Painter.Fill(MakeBox(0, m_StatusBox.Top, m_Width, m_StatusBox.Top + Max(1, S(1))), m_Palette.Divider);
    if (Doc())
    {
        Load(Doc()->LayerCount() == 1 ? IDS_ONE_LAYER : IDS_LAYER_COUNT, format, 64);
        Format(text, 160, format, NULL, Doc()->LayerCount(), 0);
        m_Painter.Text(text, box, Font(12), Align::Right, m_Palette.Muted);
        box.Right -= m_Device->TextWidth(text, (int)wcslen(text), Font(12)) + S(16);
        Load(IDS_SELECTION_VALUE, format, 64);
        Format(text, 160, format, NULL, Doc()->Width(), Doc()->Height());
        m_Painter.Text(text, box, Font(12), Align::Left, m_Palette.Muted);
        box.Left += m_Device->TextWidth(text, (int)wcslen(text), Font(12)) + S(16);
        if (m_PlaceX >= 0)
        {
            Format(text, 160, L"%d, %d", NULL, m_PlaceX, m_PlaceY);
            m_Painter.Text(text, box, Font(12), Align::Left, m_Palette.Muted);
        }
        box.Left += S(80);
    }
    StatusText(text, 160);
    m_Painter.Text(text, box, Font(12), Align::Left, m_Notice ? m_Palette.Accent : m_Palette.Ink);
}

void Studio::PaintToolbar()
{
    static_assert((int)Icon::SelectEllipse + (int)Tool::Count - ToolSlots == (int)Icon::Adjustment,
                  "Every tool needs its icon");

    m_Painter.Fill(m_ToolBox, m_Palette.Panel);
    m_Painter.Fill(MakeBox(m_ToolBox.Right - Max(1, S(1)), m_ToolBox.Top, m_ToolBox.Right, m_ToolBox.Bottom), m_Palette.Divider);
    for (int i = 0; i < ToolSlots; i++)
    {
        int shown = m_Settings.Shown[i];
        const Control &control = *Find(Part::Tool, i);
        bool current = m_Settings.CurrentTool == shown;
        PaintButton(control, shown < ToolSlots ? (Icon)shown : (Icon)((int)Icon::SelectEllipse + shown - ToolSlots), current,
                    true);
        if (ToolStarts((Tool)i))
            m_Painter.Fill(MakeBox(S(8), control.Area.Top - S(5), m_ToolBox.Right - S(8), control.Area.Top - S(5) + Max(1, S(1))),
                           m_Palette.Divider);
        if (ToolMenu(i))
        {
            plutovg_canvas_t *canvas = m_Painter.Canvas();
            float x = control.Area.Right - 3 * m_Scale, y = control.Area.Bottom - 3 * m_Scale;
            plutovg_canvas_move_to(canvas, x, y - 4 * m_Scale);
            plutovg_canvas_line_to(canvas, x, y);
            plutovg_canvas_line_to(canvas, x - 4 * m_Scale, y);
            plutovg_canvas_close_path(canvas);
            m_Painter.SetColor(m_Palette.Muted);
            plutovg_canvas_fill(canvas);
        }
    }
    for (int i = 1; i >= 0; i--)
    {
        const Box &box = Find(Part::Swatch, i)->Area;
        m_Painter.Fill(box, m_Settings.Colors[i]);
        m_Painter.Frame(box, 0, (float)Max(1, S(1)), m_Palette.Ink);
    }
    const Control &swap = *Find(Part::Swatch, 2), &plain = *Find(Part::Swatch, 3);
    m_Painter.Glyph(Icon::Swap, swap.Area, S(16), Hot(Part::Swatch, 2) ? m_Palette.Ink : m_Palette.Muted);
    for (int i = 1; i >= 0; i--)
    {
        Box box = Offset(MakeBox(0, 0, S(8), S(8)), plain.Area.Left + S(2.0f + i * 4), plain.Area.Top + S(2.0f + i * 4));
        m_Painter.Fill(box, i ? 0xFFFFFFFF : 0xFF000000);
        m_Painter.Frame(box, 0, (float)Max(1, S(1)), Hot(Part::Swatch, 3) ? m_Palette.Ink : m_Palette.Muted);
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
        box.Left += S(10);
        box.Right = Max(box.Left, box.Right - S(8));
        Format(text, 160, m_Tabs[i]->Doc->Modified() ? L"%s *" : L"%s", m_Tabs[i]->Title, 0, 0);
        m_Painter.Text(text, box, Font(12), Align::Left, current ? m_Palette.Ink : m_Palette.Muted);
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
        for (int i = 0; i < m_Trail.Count(); i++)
        {
            Point p = ToScreen(m_Trail[i].X, m_Trail[i].Y);
            plutovg_canvas_line_to(canvas, p.X, p.Y);
        }
        if (close && !m_Stops.Count())
        {
            Point p = ToScreen(m_To.X, m_To.Y);
            plutovg_canvas_line_to(canvas, p.X, p.Y);
        }
        m_Painter.FinishPath(pass ? 0xFFFFFFFF : 0xFF000000, (pass ? 1.2f : 3) * m_Scale);
    }
    for (int i = 0; i < m_Stops.Count(); i++)
    {
        Point p = m_Path[m_Stops[i] - 1];
        p = ToScreen(p.X, p.Y);
        m_Painter.Ring(p.X, p.Y, 3 * m_Scale, 2 * m_Scale, i ? m_Palette.Accent : 0xFFFFFFFF);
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
    if (m_Drag == Drag::Group && !m_PullBox.Empty())
    {
        Box b = Offset(m_PullBox, Round(m_To.X - m_From.X), Round(m_To.Y - m_From.Y));
        for (int i = 0; i < 8; i++)
        {
            int side = i & 3;
            Point from = ToScreen((float)(side == 1 || side == 2 ? b.Right : b.Left), (float)(side >= 2 ? b.Bottom : b.Top));
            Point to = ToScreen((float)(side <= 1 ? b.Right : b.Left), (float)(side == 1 || side == 2 ? b.Bottom : b.Top));
            m_Painter.Line(from.X, from.Y, to.X, to.Y, (i < 4 ? 3 : 1) * m_Scale, i < 4 ? 0x99000000 : m_Palette.Accent);
        }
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

Pixel SampleColor(int index)
{
    static const float Looks[SampleRows - 1][2] = {
        { 0.3f, 1 }, { 0.6f, 1 }, { 1, 1 }, { 1, 0.78f }, { 1, 0.55f }, { 1, 0.33f }
    };
    int column = index % SampleColumns, row = index / SampleColumns;

    if (!row)
        return 0xFF000000 | column * 255 / (SampleColumns - 1) * 0x010101u;
    Hsv color = { column * 360.0f / SampleColumns, Looks[row - 1][0], Looks[row - 1][1] };
    return FromHsv(color);
}

void Studio::PaintBlend(const Box &box, bool down, const Pixel *colors, int count)
{
    plutovg_canvas_t *canvas = m_Painter.Canvas();
    plutovg_gradient_stop_t stops[7];

    for (int i = 0; i < count; i++)
    {
        stops[i].offset = i / (count - 1.0f);
        plutovg_color_init_rgba8(&stops[i].color, RedOf(colors[i]), GreenOf(colors[i]), BlueOf(colors[i]), AlphaOf(colors[i]));
    }
    plutovg_canvas_set_linear_gradient(canvas, (float)box.Left, (float)box.Top, (float)(down ? box.Left : box.Right),
                                       (float)(down ? box.Bottom : box.Top), PLUTOVG_SPREAD_METHOD_PAD, stops, count, NULL);
    plutovg_canvas_rect(canvas, (float)box.Left, (float)box.Top, (float)box.Width(), (float)box.Height());
    plutovg_canvas_fill(canvas);
}

void Studio::PaintColor()
{
    static const Pixel Hues[] = { 0xFFFF0000, 0xFFFFFF00, 0xFF00FF00, 0xFF00FFFF, 0xFF0000FF, 0xFFFF00FF, 0xFFFF0000 };
    static const Pixel Dark[] = { 0x00000000, 0xFF000000 };
    const Control *shade = Find(Part::Shade, 0), *hue = Find(Part::Hue, 0), *code = Find(Part::Code, 0);
    Pixel color = m_Settings.Colors[0];
    wchar_t text[64];

    if (!code)
        return;
    for (int i = 0; !shade && i < SampleColumns * SampleRows; i++)
    {
        const Box &box = Find(Part::Sample, i)->Area;
        m_Painter.Round(box, (float)S(2), SampleColor(i));
        if (SampleColor(i) == color || Hot(Part::Sample, i))
            m_Painter.Frame(box, (float)S(2), (float)Max(2, S(2)), m_Palette.Ink);
    }
    if (shade)
    {
        Hsv pure = { m_Hsv.H, 1, 1 };
        const Pixel light[] = { 0xFFFFFFFF, FromHsv(pure) };
        const Box &area = shade->Area, &bar = hue->Area;
        float x = area.Left + m_Hsv.S * area.Width(), y = area.Top + (1 - m_Hsv.V) * area.Height();
        int mark = bar.Left + Round(m_Hsv.H / 360 * bar.Width());
        PaintBlend(area, false, light, 2);
        PaintBlend(area, true, Dark, 2);
        PaintBlend(bar, false, Hues, 7);
        m_Painter.Circle(x, y, 6 * m_Scale, 0xFF000000);
        m_Painter.Circle(x, y, 5 * m_Scale, 0xFFFFFFFF);
        m_Painter.Circle(x, y, 3.5f * m_Scale, color);
        m_Painter.Round(MakeBox(mark - S(3), bar.Top - S(2), mark + S(3), bar.Bottom + S(2)), (float)S(2), 0xFF000000);
        m_Painter.Round(MakeBox(mark - S(2), bar.Top - S(1), mark + S(2), bar.Bottom + S(1)), (float)S(1), 0xFFFFFFFF);
    }
    text[0] = '#';
    for (int i = 0; i < 6; i++)
        text[i + 1] = L"0123456789ABCDEF"[(color >> (20 - i * 4)) & 15];
    text[7] = 0;
    m_Painter.Text(text, code->Area, Font(12), Align::Left, Hot(Part::Code, 0) ? m_Palette.Accent : m_Palette.Ink);
    for (int i = 0; i < 3; i++)
    {
        static const wchar_t *const Names[] = { L"R %d", L"G %d", L"B %d" };
        int right = m_PanelBox.Right - S(10.0f + (2 - i) * 46);
        Format(text, 64, Names[i], NULL, (int)(color >> (16 - i * 8)) & 255, 0);
        m_Painter.Text(text, MakeBox(right - S(46), code->Area.Top, right, code->Area.Bottom), Font(12), Align::Right,
                       m_Palette.Muted);
    }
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

void Studio::PaintStroke(int preset, const Box &box)
{
    static const float Widths[] = { 7, 2, 7, 9 }, Dashes[] = { 3, 2, 7, 1, 2, 3 };
    plutovg_canvas_t *canvas = m_Painter.Canvas();
    float left = box.Left + 4 * m_Scale, width = box.Width() - 8 * m_Scale, top = (float)box.Top, height = (float)box.Height();

    if (preset == BrushCount - 1)
    {
        if (m_Tip)
            PaintTip(box);
        return;
    }
    plutovg_canvas_save(canvas);
    plutovg_canvas_move_to(canvas, left, top + height * 0.6f);
    plutovg_canvas_cubic_to(canvas, left + width * 0.3f, top + height * 0.1f, left + width * 0.62f, top + height * 1.05f,
                            left + width, top + height * 0.38f);
    plutovg_canvas_set_line_cap(canvas, preset & 1 ? PLUTOVG_LINE_CAP_ROUND : PLUTOVG_LINE_CAP_BUTT);
    if (preset == 2)
        plutovg_canvas_set_dash(canvas, 0, Dashes, 6);
    m_Painter.FinishPath(preset == 3 ? (m_Palette.Ink & 0x00FFFFFF) | 0x66000000 : m_Palette.Ink, Widths[preset] * m_Scale);
    plutovg_canvas_restore(canvas);
}

void Studio::PaintPreset(const Control &control)
{
    const Box &box = control.Area;
    wchar_t text[64];

    PaintRow(box, control.Index == m_Settings.Preset, Hot(Part::Preset, control.Index));
    PaintStroke(control.Index, MakeBox(box.Left + S(6), box.Top + S(3), box.Left + S(98), box.Bottom - S(3)));
    Load(BrushName(control.Index), text, 64);
    m_Painter.Text(text, MakeBox(box.Left + S(106), box.Top, box.Right - S(40), box.Bottom), Font(12), Align::Left,
                   m_Palette.Ink);
    Format(text, 64, L"%d", NULL, Round(m_Settings.Size[control.Index]), 0);
    m_Painter.Text(text, MakeBox(box.Right - S(40), box.Top, box.Right - S(6), box.Bottom), Font(12), Align::Right,
                   m_Palette.Muted);
}

void Studio::PaintRow(const Box &box, bool chosen, bool hot)
{
    if (chosen)
        m_Painter.Round(box, (float)S(3), m_Palette.Chosen);
    if (hot)
        m_Painter.Round(box, (float)S(3), HoverTint);
}

void Studio::PaintSlider(const Control &control)
{
    wchar_t text[64];
    const Box &box = control.Area;
    int track = (box.Top + box.Bottom) / 2 - S(1);
    float knob = box.Left + box.Width() * PartOf((Field)control.Index, FieldValue((Field)control.Index));

    Load(FieldName((Field)control.Index), text, 64);
    m_Painter.Text(text, MakeBox(m_RowsBox.Left, box.Top, box.Left - S(4), box.Bottom), Font(12), Align::Left, m_Palette.Muted);
    m_Painter.Fill(MakeBox(box.Left, track, box.Right, track + S(2)), m_Palette.Track);
    m_Painter.Fill(MakeBox(box.Left, track, Round(knob), track + S(2)), m_Palette.Accent);
    m_Painter.Circle(knob, track + S(2) / 2.0f, 5 * m_Scale, m_Palette.Ink);
}

void Studio::PaintThumbnail(const Box &box, const Image *image, const Mask *mask)
{
    int width = mask ? mask->Width : image->Width, height = mask ? mask->Height : image->Height;
    float zoom = Min((float)width / box.Width(), (float)height / box.Height());
    float left = (width - box.Width() * zoom) / 2, top = (height - box.Height() * zoom) / 2;
    const Surface &target = m_Painter.Target();
    Box clip = Intersect(box, m_Painter.Clip());

    m_Painter.Fill(box, m_Palette.Paper);
    for (int y = clip.Top; y < clip.Bottom; y++)
    {
        Pixel *row = target.Data + (size_t)y * target.Width;
        for (int x = clip.Left; x < clip.Right; x++)
        {
            unsigned sum[4] = { 0, 0, 0, 0 };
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
    bool active = control.Index == Doc()->ActiveIndex(), shown = Doc()->Shown(control.Index);
    Box picture = PictureBox(control.Index), name = NameBox(control.Index), row = name;
    Box eye = MakeBox(picture.Left - S(27), row.Top, picture.Left - S(3), row.Bottom);
    int mark = name.Right + S(2);

    row.Left = m_RowsBox.Left;
    row.Right = m_RowsBox.Right;
    PaintRow(row, active, Hot(Part::LayerRow, control.Index));
    if (Hot(Part::LayerEye, control.Index))
        m_Painter.Round(eye, (float)S(3), HoverTint);
    m_Painter.Glyph(layer.Visible ? Icon::Eye : Icon::EyeOff, eye, S(16), m_Palette.Muted);
    if (layer.Clipped)
        m_Painter.Fill(MakeBox(picture.Left - S(3), picture.Top, picture.Left - S(1), picture.Bottom), m_Palette.Accent);
    if (IsPlain(layer) && !layer.Words && !layer.Group)
        PaintThumbnail(picture, layer.Pixels, NULL);
    else
    {
        m_Painter.Fill(picture, m_Palette.Track);
        m_Painter.Glyph(layer.Group ? layer.Closed ? Icon::Folder : Icon::FolderOpen : layer.Words ? Icon::Text : Icon::Adjustment,
                        picture, S(16), Hot(Part::LayerFold, control.Index) ? m_Palette.Accent : m_Palette.Ink);
    }
    if (layer.Cover)
    {
        Box hide = Offset(picture, S(40), 0);
        PaintThumbnail(hide, NULL, layer.Cover);
        if (layer.CoverOff)
            m_Painter.Line((float)hide.Left, (float)hide.Bottom, (float)hide.Right, (float)hide.Top, 2 * m_Scale,
                           m_Palette.Accent);
        if (active)
            m_Painter.Frame(Doc()->OnCover() ? hide : picture, 0, (float)Max(2, S(2)), m_Palette.Accent);
    }
    m_Painter.Text(layer.Name, name, Font(12), Align::Left, shown ? m_Palette.Ink : m_Palette.Muted);
    if (HasStyles(layer))
    {
        m_Painter.Glyph(Icon::Effects, MakeBox(mark, row.Top, mark + S(16), row.Bottom), S(16), m_Palette.Muted);
        mark += S(20);
    }
    if (layer.Locked)
        m_Painter.Glyph(Icon::Lock, MakeBox(mark, row.Top, mark + S(16), row.Bottom), S(16), m_Palette.Muted);
    if (layer.Mode != Blend::Normal && layer.Mode != Blend::Through)
    {
        wchar_t text[64];
        Load(BlendName(layer.Mode), text, 64);
        m_Painter.Text(text, MakeBox(name.Right, row.Top, row.Right - S(6), row.Bottom), Font(12), Align::Right, m_Palette.Muted);
    }
}

void Studio::PaintLayerBars()
{
    int foot = m_PanelBox.Bottom - S(FooterHeight);
    bool enabled, checked;
    wchar_t text[64];

    Load(BlendName(Doc() ? Doc()->ActiveLayer().Mode : Blend::Normal), text, 64);
    PaintValue(Find(Part::LayerMode, 0)->Area, text, Hot(Part::LayerMode, 0), true, Doc() != NULL);
    PaintField(*Find(Part::Field, (int)Field::LayerOpacity), false);
    m_Painter.Fill(MakeBox(m_PanelBox.Left, foot, m_PanelBox.Right, foot + Max(1, S(1))), m_Palette.Divider);
    for (int i = 0; i < LayerButtonCount; i++)
    {
        Query(LayerButtons[i].Command, &enabled, &checked);
        PaintButton(*Find(LayerButtons[i].Id, 0), LayerButtons[i].Picture, false, Doc() && enabled);
    }
}

void Studio::PaintStep(const Control &control)
{
    int top = m_RowsBox.Top + control.Index * S(StepHeight) - m_RowScroll, now = Doc()->Position();
    Box box = MakeBox(m_RowsBox.Left, top, m_RowsBox.Right, top + S(StepHeight));
    wchar_t text[96];

    PaintRow(box, control.Index == now, Hot(Part::Step, control.Index));
    StepText(control.Index ? Doc()->StepName(control.Index - 1) : IDS_STEP_START, text, 96);
    m_Painter.Text(text, MakeBox(box.Left + S(8), top, box.Right - S(8), box.Bottom),
                   Font(12), Align::Left,
                   control.Index > now ? m_Palette.Muted : m_Palette.Ink);
}

void Studio::PaintPanel()
{
    wchar_t text[64];
    Control rows[2 * MaxLayers];
    int count = 0;

    m_Painter.Fill(m_PanelBox, m_Palette.Panel);
    PaintColor();
    for (int i = 0; i < m_Controls.Count(); i++)
    {
        const Control &control = m_Controls[i];
        const Box &box = control.Area;
        if (control.Id == Part::Preset)
            PaintPreset(control);
        else if (control.Id == Part::Slider)
            PaintSlider(control);
        else if (control.Id == Part::Field && FieldOf(control) < Field::LayerOpacity)
            PaintField(control, true);
        else if (control.Id == Part::Page)
        {
            bool chosen = m_Pages[control.Index / 2] == (control.Index & 1) || !Find(Part::Page, control.Index ^ 1);
            int line = box.Top - S(4);
            if (line > m_PanelBox.Top)
                m_Painter.Fill(MakeBox(m_PanelBox.Left, line, m_PanelBox.Right, line + Max(1, S(1))), m_Palette.Divider);
            Load(PageNames[control.Index], text, 64);
            m_Painter.Text(text, box, Font(12, chosen ? 600 : 400), Align::Left,
                           chosen || Hot(Part::Page, control.Index) ? m_Palette.Ink : m_Palette.Muted);
            if (chosen)
                m_Painter.Fill(MakeBox(box.Left, box.Bottom - S(2), box.Right, box.Bottom), m_Palette.Accent);
        }
    }
    m_Painter.Fill(MakeBox(m_PanelBox.Left, m_PanelBox.Top, m_PanelBox.Left + Max(1, S(1)), m_PanelBox.Bottom), m_Palette.Divider);
    if (!ShowsSteps())
        PaintLayerBars();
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
        int y = m_RowsBox.Top + m_DropRow * S(RowHeight) - m_RowScroll - S(1);
        m_Painter.Fill(MakeBox(m_RowsBox.Left + S(IndentWidth * Min(m_DropDepth, 5)), y, m_RowsBox.Right, y + S(2)), m_Palette.Accent);
    }
    m_Painter.Begin(target, old);
}

}
