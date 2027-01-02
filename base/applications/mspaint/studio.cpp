/*
 * PROJECT:     LiberNT Paint
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Studio window: input and commands
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "resource.h"
#include "studio.h"

#include <wchar.h>

namespace Paint
{

const int SizeChoices[] = { 1, 2, 3, 5, 8, 12, 20, 32, 48, 80, 120, 200, 300, 500 };
const int ToleranceChoices[] = { 0, 8, 16, 32, 64, 128 };
static const int SizeCount = sizeof(SizeChoices) / sizeof(SizeChoices[0]);
static const int ToleranceCount = sizeof(ToleranceChoices) / sizeof(ToleranceChoices[0]);
const int PartChoices[] = { 0, 25, 50, 75, 100 };
static const int PartCount = sizeof(PartChoices) / sizeof(PartChoices[0]);
static const char ToolKeys[] = "VMLCIBPKGEUWSTRZ";

Tool GroupOf(Tool tool)
{
    switch (tool)
    {
        case Tool::SelectEllipse: return Tool::SelectRect;
        case Tool::SelectMagnet:
        case Tool::SelectPolygon: return Tool::SelectFree;
        case Tool::Clone:
        case Tool::Heal: return Tool::Brush;
        case Tool::Gradient: return Tool::Fill;
        case Tool::Sharpen:
        case Tool::Smudge:
        case Tool::Dodge:
        case Tool::Burn:
        case Tool::Sponge: return Tool::Blur;
        default: return tool;
    }
}

int ToolMenu(int slot)
{
    switch ((Tool)slot)
    {
        case Tool::SelectRect: return IDM_GROUP_SELECT;
        case Tool::SelectFree: return IDM_GROUP_LASSO;
        case Tool::Brush: return IDM_GROUP_BRUSH;
        case Tool::Fill: return IDM_GROUP_FILL;
        case Tool::Blur: return IDM_GROUP_BLUR;
        default: return 0;
    }
}

int BrushName(int preset)
{
    return preset < BrushCount - 1 ? IDS_BRUSH_FLAT + preset : IDS_BRUSH_OWN;
}

int ToolName(Tool tool)
{
    if (tool == Tool::Heal || tool == Tool::SelectMagnet)
        return tool == Tool::Heal ? IDS_TOOL_HEAL : IDS_TOOL_MAGNET;
    return (int)tool < ToolSlots ? IDS_TOOL_MOVE + (int)tool : IDS_TOOL_ELLIPSE + (int)tool - ToolSlots;
}

int BlendName(Blend mode)
{
    if (mode == Blend::Through)
        return IDS_BLEND_THROUGH;
    return mode <= Blend::Add ? IDS_BLEND_NORMAL + (int)mode : IDS_BLEND_LINEAR_BURN + (int)mode - (int)Blend::LinearBurn;
}

int EffectName(Effect kind)
{
    if (kind == Effect::Rim)
        kind = Effect::Outline;
    return kind > Effect::Rotate ? IDS_EFFECT_MORE + (int)kind - (int)Effect::ChannelMixer :
                                   IDS_EFFECT_FIRST + (int)kind - 1;
}

void Studio::Name(int id)
{
    if (Doc())
        Doc()->Name(id);
}

int Studio::ToolStep() const
{
    Tool tool = CurrentTool();

    return tool == Tool::Brush ? BrushName(m_Settings.Preset) : ToolName(tool);
}

void Studio::StepText(int id, wchar_t *out, int size) const
{
    out[0] = 0;
    if (id)
        Load(id, out, size);
    if (!out[0])
        Load(IDS_STEP_EDIT, out, size);
    for (int i = 0; out[i]; i++)
    {
        if (out[i] == ' ' && out[i + 1] == '(')
            out[i] = 0;
    }
}

void DefaultSettings(Settings *settings)
{
    static const float Sizes[] = { 48, 6, 30, 80 };
    static const int Opacities[] = { 85, 100, 90, 50 };
    static const wchar_t Name[] = L"Segoe UI";

    memset(settings, 0, sizeof(*settings));
    for (int i = 0; i < BrushCount + (int)Tool::Count; i++)
    {
        settings->Size[i] = i < 4 ? Sizes[i] : 40;
        settings->Opacity[i] = i < 4 ? Opacities[i] : 100;
    }
    settings->Size[BrushCount + (int)Tool::Pencil] = 2;
    settings->Size[BrushCount + (int)Tool::Nib] = 14;
    settings->Size[BrushCount + (int)Tool::Shapes] = 4;
    settings->Opacity[BrushCount + (int)Tool::Blur] = 60;
    settings->CurrentTool = (int)Tool::Brush;
    settings->CurrentShape = (int)Shape::Rectangle;
    settings->Tolerance = 32;
    settings->Hardness = 100;
    settings->PixelGrid = true;
    settings->Snap = true;
    settings->Opacity[BrushCount + (int)Tool::Sharpen] = settings->Opacity[BrushCount + (int)Tool::Dodge] = 50;
    settings->Opacity[BrushCount + (int)Tool::Burn] = settings->Opacity[BrushCount + (int)Tool::Sponge] = 50;
    settings->Opacity[BrushCount + (int)Tool::Smudge] = 60;
    for (int i = 0; i < ToolSlots; i++)
        settings->Shown[i] = i;
    settings->Pressure = true;
    settings->Connected = true;
    settings->Colors[0] = 0xFF000000;
    settings->Colors[1] = 0xFFFFFFFF;
    memcpy(settings->FontName, Name, sizeof(Name));
    settings->FontSize = 32;
    settings->FontWeight = 400;
}

bool ValidSettings(const Settings *s)
{
    bool good = s->Preset >= 0 && s->Preset < BrushCount && s->CurrentTool >= 0 && s->CurrentTool < (int)Tool::Count &&
                s->CurrentShape >= 0 && s->CurrentShape < (int)Shape::Count && s->CurrentShapeMode >= 0 &&
                s->CurrentShapeMode < (int)ShapeMode::Count && s->Tolerance >= 0 && s->Tolerance <= 255 &&
                s->Hardness >= 0 && s->Hardness <= 100 && s->Smoothing >= 0 && s->Smoothing <= 100 &&
                s->CurrentGradient >= 0 && s->CurrentGradient < (int)Gradient::Count && s->Mirror >= 0 && s->Mirror <= 3 && s->FontSize >= 4 &&
                s->FontSize <= 1000 && s->FontWeight >= 0 && s->FontWeight <= 1000;

    for (int i = 0; i < BrushCount + (int)Tool::Count; i++)
        good = good && s->Size[i] >= 1 && s->Size[i] <= 500 && s->Opacity[i] >= 1 && s->Opacity[i] <= 100;
    for (int i = 0; i < ToolSlots; i++)
        good = good && s->Shown[i] >= 0 && s->Shown[i] < (int)Tool::Count && (int)GroupOf((Tool)s->Shown[i]) == i;
    return good;
}

Studio::Studio(Device *device) :
    m_Device(device), m_Painter(device), m_Width(0), m_Height(0), m_Scale(1), m_Active(true),
    m_TabCount(0), m_Current(0), m_Untitled(0), m_RowScroll(0), m_Pages(),
    m_StepSeen(-1), m_GuideAxis(0), m_GuideStart(0), m_Pattern(NULL), m_Tip(NULL), m_Focus(-1), m_Notice(0),
    m_Drag(Drag::None), m_X(0), m_Y(0), m_Inside(false), m_SpaceDown(false), m_StartX(0),
    m_StartY(0), m_Handle(0), m_DropRow(-1), m_DropAt(0), m_DropDepth(0), m_FieldFrom(0), m_RowCount(0), m_PickSlot(0), m_StrokeModifiers(0), m_HasCrop(false), m_Lifted(NULL),
    m_MoveMask(NULL), m_SnapStroke(false), m_MoveCopy(false), m_Polygon(false), m_HasClone(false),
    m_CloneAligned(false), m_CloneX(0), m_CloneY(0), m_PlaceX(-1), m_PlaceY(-1), m_Transforming(false),
    m_EffectOpen(false), m_EffectLayer(false), m_LookOpen(false), m_Effect(Effect::None), m_TryMask(NULL), m_Seed(0), m_Typing(false), m_CaretOn(false), m_TypedCount(0), m_CaretAt(0),
    m_TextLayer(false), m_TextFresh(false)
{
    memset(&m_LookOld, 0, sizeof(m_LookOld));
    memset(m_Tabs, 0, sizeof(m_Tabs));
    memset(&m_CanvasBox, 0, sizeof(m_CanvasBox));
    m_PullBox = m_PanelBox = m_ToolBox = m_RowsBox = m_TabsBox = m_CropBox = m_CropStart = m_CanvasBox;
    m_LiftedBox = m_MoveBox = m_TextBox = m_TextOld = m_CanvasBox;
    memset(&m_Hot, 0, sizeof(m_Hot));
    m_Press = m_Hot;
    memset(&m_StartView, 0, sizeof(m_StartView));
    memset(&m_From, 0, sizeof(m_From));
    m_To = m_TextAt = m_CloneFrom = m_From;
    memset(m_Quad, 0, sizeof(m_Quad));
    memset(m_QuadStart, 0, sizeof(m_QuadStart));
    memset(&m_EffectOld, 0, sizeof(m_EffectOld));
    memset(&m_LastFilter, 0, sizeof(m_LastFilter));
    SetTheme(0xFF1C2028, 0xFF0078D7);
    memset(m_Typed, 0, sizeof(m_Typed));
    DefaultSettings(&m_Settings);
    m_Hsv = ToHsv(m_Settings.Colors[0]);
}

Studio::~Studio()
{
    CancelTool();
    while (m_TabCount)
        CloseTab(m_TabCount - 1);
    Drop(m_TryMask);
    Drop(m_Pattern);
    Drop(m_Tip);
}

int Studio::SlotOf(Tool tool) const
{
    return tool == Tool::Brush ? m_Settings.Preset : BrushCount + (int)tool;
}

int Studio::Slot() const
{
    return SlotOf(CurrentTool());
}

bool Studio::HasSize(Tool tool) const
{
    return tool == Tool::Brush || tool == Tool::Pencil || tool == Tool::Nib || tool == Tool::Eraser ||
           tool == Tool::Shapes || tool == Tool::Clone || tool == Tool::Heal || GroupOf(tool) == Tool::Blur;
}

bool Studio::Mirrors(Tool tool) const
{
    return m_Settings.Mirror && HasSize(tool) && tool != Tool::Shapes && tool != Tool::Clone && tool != Tool::Heal &&
           tool != Tool::Smudge;
}

bool Studio::HasColor(Tool tool) const
{
    return tool == Tool::Brush || tool == Tool::Pencil || tool == Tool::Nib || tool == Tool::Pick ||
           tool == Tool::Shapes || tool == Tool::Text || GroupOf(tool) == Tool::Fill;
}

bool Studio::HasOpacity(Tool tool) const
{
    return HasSize(tool) || tool == Tool::Text || GroupOf(tool) == Tool::Fill;
}

void Studio::Resize(int width, int height, float scale)
{
    m_Width = width;
    m_Height = height;
    m_Scale = scale;
    Layout();
    if (Doc() && !m_CanvasBox.Empty())
    {
        if (m_Tabs[m_Current]->Look.Fit)
            FitView();
        else
            ViewChanged();
    }
}

void Studio::SetActive(bool active)
{
    if (m_Active == active)
        return;
    m_Active = active;
    if (!active)
        m_SpaceDown = false;
    m_Device->Invalidate(MakeBox(0, 0, m_Width, m_Height));
}

void Studio::Say(int id)
{
    m_Notice = id;
    m_Device->Invalidate(m_StatusBox);
}

void Studio::Changed(const Box &area)
{
    if (area.Empty())
        return;
    UpdateLevels(area);
    m_Device->Invalidate(Intersect(ScreenBox(area, 3 + (int)ceilf(m_Tabs[m_Current]->Look.Zoom * 2)), m_CanvasBox));
}

void Studio::Refresh()
{
    if (Doc())
    {
        RebuildLevels();
        for (int i = Doc()->ParentOf(Doc()->ActiveIndex()); i >= 0; i = Doc()->ParentOf(i))
        {
            if (Doc()->LayerAt(i).Closed)
                Doc()->CloseGroup(i, true);
        }
        if (Doc()->Bare())
            Say(IDS_NO_MEMORY);
    }
    Layout();
    if (Doc() && m_Tabs[m_Current]->Look.Fit)
        FitView();
    m_Device->Invalidate(MakeBox(0, 0, m_Width, m_Height));
    m_Device->TitleChanged();
}

static void CopyText(wchar_t *to, const wchar_t *from, int size)
{
    int i = 0;
    for (; from && from[i] && i < size - 1; i++)
        to[i] = from[i];
    to[i] = 0;
}

int Studio::AddTab(Document *document, const wchar_t *path, const wchar_t *title)
{
    Tab *tab;

    if (!document || m_TabCount == MaxTabs || !(tab = (Tab *)Allocate(1, sizeof(Tab))))
    {
        delete document;
        return -1;
    }
    tab->Doc = document;
    tab->Look.Zoom = 1;
    tab->Look.Fit = true;
    CopyText(tab->Path, path, MaxPathText);
    if (title)
        CopyText(tab->Title, title, 128);
    else
    {
        wchar_t format[64];
        Load(IDS_UNTITLED, format, 64);
        Format(tab->Title, 128, format, NULL, ++m_Untitled, 0);
    }
    m_Tabs[m_TabCount++] = tab;
    SelectTab(m_TabCount - 1);
    return m_TabCount - 1;
}

void Studio::SetTabPath(int index, const wchar_t *path, const wchar_t *title)
{
    CopyText(m_Tabs[index]->Path, path, MaxPathText);
    CopyText(m_Tabs[index]->Title, title, 128);
    Refresh();
}

void Studio::CloseTab(int index)
{
    Tab *tab;

    if (index < 0 || index >= m_TabCount)
        return;
    FinishPending();
    tab = m_Tabs[index];
    for (int i = 0; i < tab->LevelCount; i++)
        Drop(tab->Levels[i]);
    delete tab->Doc;
    Free(tab);
    m_TabCount--;
    memmove(&m_Tabs[index], &m_Tabs[index + 1], (size_t)(m_TabCount - index) * sizeof(Tab *));
    if (m_Current > index || m_Current >= m_TabCount)
        m_Current = Max(0, m_Current - 1);
    m_RowScroll = 0;
    m_StepSeen = -1;
    Refresh();
}

void Studio::SelectTab(int index)
{
    if (index < 0 || index >= m_TabCount)
        return;
    if (index != m_Current)
        FinishPending();
    m_Current = index;
    m_HasCrop = m_HasClone = false;
    m_RowScroll = 0;
    m_StepSeen = -1;
    m_Notice = 0;
    Refresh();
}

void Studio::FinishPending()
{
    if (!Doc())
        return;
    if (Tracking())
        CancelTool();
    if (m_LookOpen)
        EndLook(m_LookOld, false);
    if (m_EffectOpen)
        EndEffect(m_EffectOld, false);
    if (m_Polygon)
        CancelTool();
    EndTransform(true);
    EndText(true);
}

void Studio::SetColor(int which, Pixel color)
{
    m_Settings.Colors[which] = color | 0xFF000000;
    if (which == 0)
    {
        Hsv next = ToHsv(color);
        if (next.S == 0 || next.V == 0)
            next.H = m_Hsv.H;
        if (next.V == 0)
            next.S = m_Hsv.S;
        m_Hsv = next;
    }
    if (m_Typing)
        DrawTyped();
    m_Device->Invalidate(m_PanelBox);
    m_Device->Invalidate(m_ToolBox);
}

void Studio::SetTool(Tool tool)
{
    if (Tracking())
        return;
    FinishPending();
    m_HasCrop = false;
    m_Notice = 0;
    if (tool == Tool::Heal || CurrentTool() == Tool::Heal)
        m_HasClone = m_CloneAligned = false;
    m_Settings.CurrentTool = (int)tool;
    m_Settings.Shown[(int)GroupOf(tool)] = (int)tool;
    if (tool == Tool::Crop && Doc())
    {
        m_CropBox = Doc()->Selection() ? MaskBounds(Doc()->Selection()) : Doc()->Bounds();
        m_HasCrop = true;
    }
    Layout();
    m_Device->Invalidate(MakeBox(0, 0, m_Width, m_Height));
}

void Studio::CycleTool(int slot)
{
    int tool = m_Settings.Shown[slot];

    if ((int)GroupOf(CurrentTool()) == slot)
    {
        do
            tool = (tool + 1) % (int)Tool::Count;
        while ((int)GroupOf((Tool)tool) != slot);
    }
    SetTool((Tool)tool);
}

void Studio::SetPreset(int preset)
{
    m_Settings.Preset = preset;
    SetTool(Tool::Brush);
}

void Studio::SetFont(const wchar_t *family, float size, int weight, bool italic, bool underline)
{
    CopyText(m_Settings.FontName, family, 32);
    m_Settings.FontSize = Clamp(size, 4.0f, 1000.0f);
    m_Settings.FontWeight = weight;
    m_Settings.FontItalic = italic;
    m_Settings.FontUnderline = underline;
    if (m_Typing)
        DrawTyped();
    Layout();
    m_Device->Invalidate(MakeBox(0, 0, m_Width, S(BarHeight)));
}

void Studio::InvalidateRing()
{
    int reach = (int)ceilf(RingRadius()) + S(5);
    int x = (int)floorf(m_X), y = (int)floorf(m_Y);

    if (HasSize(CurrentTool()) && CurrentTool() != Tool::Shapes)
        m_Device->Invalidate(Intersect(MakeBox(x - reach, y - reach, x + reach, y + reach), m_CanvasBox));
}

void Studio::SetHot(const Control &control)
{
    if (control.Id == m_Hot.Id && control.Index == m_Hot.Index)
        return;
    if (m_Hot.Id != Part::Canvas)
        m_Device->Invalidate(m_Hot.Area);
    if (control.Id != Part::Canvas)
        m_Device->Invalidate(control.Area);
    if (m_Hot.Id == Part::LayerRow || m_Hot.Id == Part::LayerEye)
        m_Device->Invalidate(m_RowsBox);
    m_Hot = control;
}

Cursor Studio::CursorAt(float x, float y) const
{
    Control control = HitTest(x, y);
    Tool tool = CurrentTool();

    if (m_Drag == Drag::Pan || m_Drag == Drag::Turn || (m_SpaceDown && control.Id == Part::Canvas))
        return Cursor::Pan;
    if (m_Drag == Drag::Number || FieldOf(control) != Field::Count)
        return Cursor::Slide;
    if (control.Id == Part::Option)
        return control.Index || OptionMenu(Option::Name) ? Cursor::Hand : Cursor::Arrow;
    if (control.Id == Part::Code || control.Id == Part::View || control.Id == Part::LayerMode)
        return Cursor::Hand;
    if (control.Id == Part::LayerMask || control.Id == Part::LayerFold)
        return Cursor::Hand;
    if (control.Id != Part::Canvas || !Doc())
        return Cursor::Arrow;
    if (m_Transforming)
        return TransformHandle(x, y) == 9 ? Cursor::Cross : Cursor::Move;
    if (HasSize(tool) && tool != Tool::Shapes)
        return RingRadius() >= 3 * m_Scale ? Cursor::None : Cursor::Cross;
    if (tool == Tool::Move)
        return Cursor::Move;
    if (tool == Tool::Text)
        return Cursor::Text;
    if (tool == Tool::Crop && m_HasCrop && CropHandle(x, y) == 8)
        return Cursor::Move;
    return Cursor::Cross;
}

bool Studio::Hint(const Control &control, wchar_t *out, int size) const
{
    int id = 0;

    switch (control.Id)
    {
        case Part::Undo: id = IDS_UNDO; break;
        case Part::Redo: id = IDS_REDO; break;
        case Part::Zoom: id = control.Index ? CMD_ZOOM_IN : CMD_ZOOM_OUT; break;
        case Part::Tool:
        {
            wchar_t name[64], format[64];
            Load(ToolName((Tool)m_Settings.Shown[control.Index]), name, 64);
            Load(IDS_MORE_TOOLS, format, 64);
            Format(out, size, ToolMenu(control.Index) ? format : L"%s", name, 0, 0);
            return true;
        }
        case Part::LayerMask: id = IDS_MASK_HINT; break;
        case Part::Swatch:
        {
            static const int Names[] = { IDS_FOREGROUND, IDS_BACKGROUND, IDS_SWAP_COLORS, IDS_DEFAULT_COLORS };
            id = Names[control.Index];
            break;
        }
        case Part::Option:
        case Part::Field:
        {
            wchar_t name[64], format[64];
            if (FieldOf(control) == Field::Count)
                return false;
            Load(FieldName(FieldOf(control)), name, 64);
            Load(IDS_NUMBER_HINT, format, 64);
            Format(out, size, format, name, 0, 0);
            return true;
        }
        case Part::LayerMode: id = IDS_BLEND_MODE; break;
        case Part::LayerCover: id = IDS_NEW_MASK; break;
        case Part::LayerAdjust: id = IDS_NEW_ADJUSTMENT; break;
        case Part::LayerGroup: id = IDS_NEW_GROUP; break;
        case Part::Code: id = IDS_HEX; break;
        case Part::AddLayer: id = IDS_ADD_LAYER; break;
        case Part::DeleteLayer: id = IDS_DELETE_LAYER; break;
        case Part::LayerEye: id = IDS_SHOW_LAYER; break;
        case Part::LayerFold: id = IDS_FOLD_GROUP; break;
        case Part::Tab:
            CopyText(out, m_Tabs[control.Index]->Path, size);
            return out[0] != 0;
        default: return false;
    }
    Load(id, out, size);
    return true;
}

int Studio::RowTop(int index) const
{
    int row = 0;

    while (row < m_RowCount && m_RowList[row] != index)
        row++;
    return m_RowsBox.Top + row * S(RowHeight) - m_RowScroll;
}

void Studio::DropAt(float y)
{
    float place = (y - m_RowsBox.Top + m_RowScroll) / S(RowHeight);
    int above, below;

    m_DropRow = Clamp((int)floorf(place + 0.5f), 0, m_RowCount);
    above = m_DropRow ? m_RowList[m_DropRow - 1] : -1;
    below = m_DropRow < m_RowCount ? m_RowList[m_DropRow] : -1;
    if (above < 0)
    {
        m_DropAt = Doc()->LayerCount();
        m_DropDepth = 0;
        return;
    }
    const Layer &over = Doc()->LayerAt(above);
    m_DropAt = over.Closed ? Doc()->FirstOf(above) : above;
    m_DropDepth = over.Depth + (over.Group && !over.Closed);
    if (place > m_DropRow && !(over.Group && !over.Closed))
        m_DropDepth = below < 0 ? 0 : Doc()->LayerAt(below).Depth;
}

void Studio::ApplyHsv()
{
    m_Settings.Colors[0] = FromHsv(m_Hsv);
    if (m_Typing)
        DrawTyped();
    m_Device->Invalidate(m_PanelBox);
    m_Device->Invalidate(m_ToolBox);
}

void Studio::DragColor(float x, float y)
{
    const Box &box = Find(m_Drag == Drag::Hue ? Part::Hue : Part::Shade, 0)->Area;
    float across = Clamp((x - box.Left) / box.Width(), 0.0f, 1.0f);

    if (m_Drag == Drag::Hue)
        m_Hsv.H = across * 359;
    else
    {
        m_Hsv.S = across;
        m_Hsv.V = 1 - Clamp((y - box.Top) / box.Height(), 0.0f, 1.0f);
    }
    ApplyHsv();
}

static void FieldRange(Field field, int *low, int *high)
{
    *low = field == Field::Size || field == Field::Opacity ? 1 : 0;
    *high = field == Field::Size ? 500 : field == Field::Tolerance ? 255 : 100;
}

float PartOf(Field field, int value)
{
    int low, high;

    FieldRange(field, &low, &high);
    float part = Clamp((float)(value - low) / (high - low), 0.0f, 1.0f);
    return field == Field::Size ? powf(part, 1 / 2.7f) : part;
}

static int ValueOf(Field field, float part)
{
    int low, high;

    FieldRange(field, &low, &high);
    part = Clamp(part, 0.0f, 1.0f);
    return low + Round((high - low) * (field == Field::Size ? powf(part, 2.7f) : part));
}

void Studio::DragSlider(float x)
{
    const Box &box = Find(Part::Slider, m_Press.Index)->Area;

    PutField((Field)m_Press.Index, ValueOf((Field)m_Press.Index, (x - box.Left) / box.Width()));
}

void Studio::PutField(Field field, int value)
{
    int low, high;

    FieldRange(field, &low, &high);
    value = Clamp(value, low, high);
    switch (field)
    {
        case Field::Size: m_Settings.Size[Slot()] = (float)value; break;
        case Field::Opacity:
            m_Settings.Opacity[Slot()] = value;
            if (m_Typing)
                DrawTyped();
            break;
        case Field::Tolerance: m_Settings.Tolerance = value; break;
        case Field::Hardness: m_Settings.Hardness = value; break;
        case Field::Smoothing: m_Settings.Smoothing = value; break;
        case Field::LayerOpacity:
        {
            LayerLook look = LookOf(Doc()->ActiveLayer());
            look.Opacity = (uint8_t)((value * 255 + 50) / 100);
            Doc()->TryLook(look);
            Changed(Doc()->Bounds());
            break;
        }
        default: break;
    }
    Layout();
    InvalidateCanvas();
    m_Device->Invalidate(m_PanelBox);
    m_Device->Invalidate(MakeBox(0, 0, m_Width, S(BarHeight)));
}

void Studio::EnterField(Field field, int value)
{
    int low, high;

    if (field < Field::LayerOpacity)
    {
        PutField(field, value);
        return;
    }
    if (!Doc() || Tracking() || m_EffectOpen)
        return;
    FinishPending();
    FieldRange(field, &low, &high);
    value = Clamp(value, low, high);
    if (value == FieldValue(field))
        return;
    Name(IDS_OPACITY);
    bool good = Doc()->SetLayerOpacity(Doc()->ActiveIndex(), (uint8_t)((value * 255 + 50) / 100));
    Refresh();
    if (!good)
        Say(IDS_NO_MEMORY);
}

void Studio::DragField(float x)
{
    Field field = FieldOf(m_Press);
    float reach = field == Field::Size ? 300.0f : field == Field::Tolerance ? 255.0f : 200.0f;

    PutField(field, ValueOf(field, PartOf(field, m_FieldFrom) + (x - m_StartX) / (m_Scale * reach)));
}

void Studio::Activate(const Control &control, int modifiers)
{
    switch (control.Id)
    {
        case Part::Undo: Command(CMD_UNDO); break;
        case Part::Redo: Command(CMD_REDO); break;
        case Part::View: Command(CMD_ROTATE_RESET); Command(CMD_ZOOM_FIT); break;
        case Part::Tool:
            if (m_Settings.CurrentTool == m_Settings.Shown[control.Index] && ToolMenu(control.Index))
                m_Device->Menu(ToolMenu(control.Index), control.Area);
            else
                SetTool((Tool)m_Settings.Shown[control.Index]);
            break;
        case Part::Zoom: Command(control.Index ? CMD_ZOOM_IN : CMD_ZOOM_OUT); break;
        case Part::Sample: SetColor(0, SampleColor(control.Index)); break;
        case Part::Swatch: Command(control.Index == 3 ? CMD_DEFAULT_COLORS : CMD_SWAP); break;
        case Part::Field:
            if (Doc() || FieldOf(control) < Field::LayerOpacity)
                m_Device->EditNumber(ValueBox(control), control.Index, FieldValue((Field)control.Index));
            break;
        case Part::LayerMode:
            if (Doc())
                m_Device->Menu(IDM_BLEND, control.Area);
            break;
        case Part::LayerAdjust:
            if (Doc())
                m_Device->Menu(IDM_ADJUST, control.Area);
            break;
        case Part::LayerCover: Command(modifiers & ModAlt ? CMD_MASK_HIDE : CMD_MASK_SHOW); break;
        case Part::LayerGroup: Command(CMD_LAYER_GROUP); break;
        case Part::Tab: SelectTab(control.Index); break;
        case Part::Code: m_Device->EditColorCode(control.Area); break;
        case Part::Preset: SetPreset(control.Index); break;
        case Part::AddLayer: Command(CMD_LAYER_NEW); break;
        case Part::DeleteLayer: Command(CMD_LAYER_DELETE); break;
        case Part::LayerRow:
            FinishPending();
            Doc()->Activate(control.Index);
            Doc()->TargetCover(false);
            Refresh();
            break;
        case Part::Page:
            m_Pages[control.Index / 2] = control.Index & 1;
            m_RowScroll = 0;
            m_StepSeen = -1;
            Layout();
            m_Device->Invalidate(m_PanelBox);
            break;
        case Part::Step:
            FinishPending();
            if (!Doc()->GoTo(control.Index))
                Say(IDS_NO_MEMORY);
            Refresh();
            break;
        case Part::LayerMask:
            FinishPending();
            Doc()->Activate(control.Index);
            if (modifiers & ModControl)
                Command(CMD_SELECT_MASK);
            else if (modifiers & ModShift)
                Command(CMD_MASK_OFF);
            else
                Doc()->TargetCover(true);
            Refresh();
            break;
        case Part::LayerEye:
            FinishPending();
            Name(IDS_SHOW_LAYER);
            if (modifiers & ModAlt)
                Doc()->ShowOnly(control.Index);
            else
                Doc()->ShowLayer(control.Index, !Doc()->LayerAt(control.Index).Visible);
            Refresh();
            break;
        case Part::LayerFold:
            FinishPending();
            Doc()->CloseGroup(control.Index, !Doc()->LayerAt(control.Index).Closed);
            Refresh();
            break;
        case Part::Option:
            switch ((Option)control.Index)
            {
                case Option::Size:
                case Option::Opacity:
                case Option::Tolerance:
                case Option::Hardness:
                case Option::Smoothing:
                    m_Device->EditNumber(ValueBox(control), (int)FieldOf(control), FieldValue(FieldOf(control)));
                    break;
                case Option::Name:
                case Option::ShapeKind:
                case Option::ShapeMode:
                case Option::GradientKind:
                    if (OptionMenu((Option)control.Index))
                        m_Device->Menu(OptionMenu((Option)control.Index), control.Area);
                    break;
                case Option::Pressure: Command(CMD_PRESSURE); break;
                case Option::Connected: Command(CMD_CONTIGUOUS); break;
                case Option::Font: m_Device->Run(CMD_FONT); break;
                case Option::GradientFade: Command(CMD_GRADIENT_FADE); break;
                case Option::Subject: m_Device->Run(CMD_SELECT_SUBJECT); break;
                case Option::SmartFill: m_Device->Run(CMD_SMART_FILL); break;
                default: break;
            }
            break;
        default: break;
    }
}

void Studio::PointerDown(float x, float y, int button, int modifiers, float pressure)
{
    Control control = HitTest(x, y);

    if (m_EffectOpen)
        return;
    if (Tracking())
    {
        CancelTool();
        return;
    }
    if (m_Focus >= 0)
    {
        m_Focus = -1;
        m_Device->Invalidate(MakeBox(0, 0, m_Width, m_Height));
    }
    if (m_Notice)
        Say(0);
    m_X = m_StartX = x;
    m_Y = m_StartY = y;
    if (control.Id == Part::Canvas)
    {
        if (!Doc())
            return;
        m_Inside = true;
        if (button == 2 || m_SpaceDown)
        {
            m_StartView = m_Tabs[m_Current]->Look;
            m_Drag = modifiers & ModShift ? Drag::Turn : Drag::Pan;
            return;
        }
        m_PickSlot = button;
        ToolDown(x, y, modifiers, pressure);
        return;
    }
    if (button == 2)
    {
        if (control.Id == Part::Tab)
        {
            SelectTab(control.Index);
            m_Device->Run(CMD_CLOSE);
        }
        return;
    }
    if (button == 1)
    {
        if (control.Id == Part::Tool && ToolMenu(control.Index))
        {
            m_Device->Menu(ToolMenu(control.Index), control.Area);
            return;
        }
        if (control.Id == Part::Option && OptionMenu((Option)control.Index))
        {
            m_Device->Menu(OptionMenu((Option)control.Index), control.Area);
            return;
        }
        if (control.Id == Part::Sample)
            SetColor(1, SampleColor(control.Index));
        if (control.Id == Part::LayerRow || control.Id == Part::LayerEye ||
            control.Id == Part::LayerMask || control.Id == Part::LayerFold)
        {
            Control row = { Part::LayerRow, control.Index, control.Area };
            Activate(row, 0);
            m_Device->Menu(IDM_LAYER, MakeBox((int)x, (int)y, (int)x, (int)y));
        }
        return;
    }
    switch (control.Id)
    {
        case Part::None:
            return;

        case Part::Shade:
        case Part::Hue:
            m_Drag = control.Id == Part::Hue ? Drag::Hue : Drag::Shade;
            DragColor(x, y);
            return;

        case Part::Slider:
            m_Press = control;
            m_Drag = Drag::Slider;
            DragSlider(x);
            return;

        case Part::LayerRow:
            if (modifiers & ModControl)
            {
                Activate(control, 0);
                Command(modifiers & ModShift ? CMD_SELECT_LAYER_ADD : CMD_SELECT_LAYER);
                return;
            }
            Activate(control, modifiers);
            m_Press = control;
            m_Drag = Drag::Press;
            return;

        default:
            m_Press = control;
            m_Drag = Drag::Press;
            m_Device->Invalidate(control.Area);
            return;
    }
}

void Studio::PointerMove(float x, float y, int modifiers, float pressure)
{
    Control control = HitTest(x, y);

    InvalidateRing();
    m_X = x;
    m_Y = y;
    m_Inside = true;
    SetHot(control);
    InvalidateRing();
    if (Doc() && !m_CanvasBox.Empty())
    {
        Point at = ToDocument(x, y);
        int px = (int)floorf(at.X), py = (int)floorf(at.Y);
        if (control.Id != Part::Canvas || !Doc()->Bounds().Contains(px, py))
            px = py = -1;
        if (px != m_PlaceX || py != m_PlaceY)
            m_Device->Invalidate(m_StatusBox);
        m_PlaceX = px;
        m_PlaceY = py;
        if (m_Polygon && m_Drag == Drag::None)
        {
            if (CurrentTool() == Tool::SelectMagnet)
                MagnetMove(at, true);
            else
                m_To = at;
            InvalidateCanvas();
        }
    }
    switch (m_Drag)
    {
        case Drag::None:
            if (m_Stroke.Active())
                ToolMove(x, y, modifiers, pressure);
            break;

        case Drag::Number:
            DragField(x);
            break;

        case Drag::Press:
            if (FieldOf(m_Press) != Field::Count && fabsf(x - m_StartX) > S(3) &&
                (Doc() || FieldOf(m_Press) < Field::LayerOpacity))
            {
                if (FieldOf(m_Press) >= Field::LayerOpacity)
                {
                    FinishPending();
                    m_LookOld = LookOf(Doc()->ActiveLayer());
                }
                m_FieldFrom = FieldValue(FieldOf(m_Press));
                m_Drag = Drag::Number;
                DragField(x);
                break;
            }
            if (m_Press.Id == Part::LayerRow && fabsf(y - m_StartY) > S(6) && Doc()->LayerCount() > 1)
            {
                m_Drag = Drag::Row;
                DropAt(y);
                m_Device->Invalidate(m_RowsBox);
            }
            break;

        case Drag::Row:
            DropAt(y);
            m_Device->Invalidate(m_RowsBox);
            break;

        case Drag::Shade:
        case Drag::Hue:
            DragColor(x, y);
            break;

        case Drag::Slider:
            DragSlider(x);
            break;

        case Drag::Pan:
        {
            View &look = m_Tabs[m_Current]->Look;
            look.PanX = m_StartView.PanX + x - m_StartX;
            look.PanY = m_StartView.PanY + y - m_StartY;
            look.Fit = false;
            ViewChanged();
            break;
        }

        case Drag::Turn:
        {
            float cx = (m_CanvasBox.Left + m_CanvasBox.Right) / 2.0f, cy = (m_CanvasBox.Top + m_CanvasBox.Bottom) / 2.0f;
            float turn = (atan2f(y - cy, x - cx) - atan2f(m_StartY - cy, m_StartX - cx)) * 57.29578f;
            SetAngle(m_StartView.Angle + turn);
            break;
        }

        default:
            ToolMove(x, y, modifiers, pressure);
            break;
    }
}

void Studio::PointerUp(float x, float y, int modifiers)
{
    Drag drag = m_Drag;
    Control press = m_Press, control = HitTest(x, y);

    m_Press.Id = Part::None;
    switch (drag)
    {
        case Drag::Press:
            m_Drag = Drag::None;
            m_Device->Invalidate(press.Area);
            if (press.Id == control.Id && press.Index == control.Index && press.Id != Part::LayerRow)
                Activate(control, modifiers);
            break;

        case Drag::Number:
        {
            Field field = FieldOf(press);
            int value = FieldValue(field);
            m_Drag = Drag::None;
            if (field >= Field::LayerOpacity)
            {
                Doc()->TryLook(m_LookOld);
                EnterField(field, value);
                Refresh();
            }
            break;
        }

        case Drag::Row:
        {
            int from = press.Index;
            m_Drag = Drag::None;
            m_DropRow = -1;
            Name(IDS_STEP_ORDER);
            Doc()->PlaceLayer(from, m_DropAt, m_DropDepth);
            Refresh();
            break;
        }

        case Drag::Shade:
        case Drag::Hue:
        case Drag::Slider:
        case Drag::Pan:
        case Drag::Turn:
            m_Drag = Drag::None;
            break;

        default:
            if (Doc() && Tracking())
                ToolUp(x, y, modifiers);
            break;
    }
}

void Studio::PointerCancel()
{
    if (m_Drag == Drag::Number)
        CancelTool();
    m_Press.Id = Part::None;
    m_DropRow = -1;
    if (Tracking())
        CancelTool();
}

void Studio::PointerLeave()
{
    Control none = { Part::None, 0, { 0, 0, 0, 0 } };

    InvalidateRing();
    m_Inside = false;
    m_PlaceX = m_PlaceY = -1;
    m_Device->Invalidate(m_StatusBox);
    SetHot(none);
}

void Studio::EditName(int index)
{
    Box box = NameBox(index);

    m_Device->EditLayerName(index, MakeBox(box.Left - S(4), box.Top + S(3), box.Right, box.Top + S(27)));
}

void Studio::DoubleClick(float x, float y)
{
    Control control = HitTest(x, y);

    if (control.Id == Part::LayerRow)
    {
        Box box = NameBox(control.Index);
        bool picture = x < box.Left;
        PointerCancel();
        if (picture && Doc()->LayerAt(control.Index).Adjust.Kind != Effect::None)
        {
            m_Device->Run(CMD_ADJUST_EDIT);
            return;
        }
        if (picture && Doc()->LayerAt(control.Index).Words)
        {
            OpenText(control.Index);
            return;
        }
        const wchar_t *name = Doc()->LayerAt(control.Index).Name;
        if (picture || x > box.Left + m_Device->TextWidth(name, (int)wcslen(name), Font(12)) + S(8))
        {
            m_Device->Run(CMD_STYLE_EDIT);
            return;
        }
        EditName(control.Index);
    }
    else if (control.Id == Part::Canvas && m_Transforming)
        EndTransform(true);
    else if (control.Id == Part::Canvas && m_Polygon)
        ClosePolygon();
    else if (control.Id == Part::Canvas && CurrentTool() == Tool::Crop && m_HasCrop)
    {
        PointerCancel();
        ApplyCrop();
    }
}

void Studio::Wheel(float x, float y, float notches, int modifiers, bool sideways)
{
    Control control = HitTest(x, y);
    View *look;

    if (m_RowsBox.Contains((int)x, (int)y))
    {
        m_RowScroll -= Round(notches * Pitch());
        Layout();
        m_Device->Invalidate(m_RowsBox);
        return;
    }
    if (FieldOf(control) < Field::LayerOpacity)
    {
        PutField(FieldOf(control), FieldValue(FieldOf(control)) + Round(notches * (modifiers & ModShift ? 10 : 1)));
        return;
    }
    if (control.Id != Part::Canvas || !Doc() || Tracking())
        return;
    look = &m_Tabs[m_Current]->Look;
    if (modifiers & ModControl)
    {
        SetZoom(look->Zoom * powf(1.2f, notches), x, y);
        return;
    }
    if (sideways || (modifiers & ModShift))
        look->PanX += notches * S(60) * (sideways ? -1 : 1);
    else
        look->PanY += notches * S(60);
    look->Fit = false;
    ViewChanged();
}

void Studio::MoveFocus(int direction)
{
    int at = m_Focus;

    if (at < 0)
    {
        for (at = 0; at < m_Controls.Count() - 1 && m_Controls[at].Id != Part::Canvas; at++)
            ;
    }
    for (int i = 0; i < m_Controls.Count(); i++)
    {
        at = (at + direction + m_Controls.Count()) % m_Controls.Count();
        const Control &control = m_Controls[at];
        bool label = control.Id == Part::Option && control.Index == (int)Option::Name && !OptionMenu(Option::Name);
        if (!label && !control.Area.Empty())
            break;
    }
    m_Focus = m_Controls[at].Id == Part::Canvas ? -1 : at;
    m_Device->Invalidate(MakeBox(0, 0, m_Width, m_Height));
}

void Studio::StepFocused(int direction, bool across)
{
    Control control = m_Controls[m_Focus];

    if (control.Id == Part::Hue)
    {
        m_Hsv.H = fmodf(m_Hsv.H + direction * 5 + 360, 360.0f);
        if (m_Hsv.S == 0)
            m_Hsv.S = 1;
        if (m_Hsv.V == 0)
            m_Hsv.V = 1;
        ApplyHsv();
    }
    else if (control.Id == Part::Shade)
    {
        float &part = across ? m_Hsv.S : m_Hsv.V;
        part = Clamp(part + direction * 0.05f, 0.0f, 1.0f);
        ApplyHsv();
    }
    else if (FieldOf(control) != Field::Count)
        EnterField(FieldOf(control), FieldValue(FieldOf(control)) + direction);
    else
        MoveFocus(direction);
}

bool Studio::Key(int code, int modifiers)
{
    if (code == KeyEscape)
    {
        if (Tracking())
            PointerCancel();
        else if (m_Typing)
            EndText(false);
        else if (m_Transforming)
            EndTransform(false);
        else if (m_Polygon)
            CancelTool();
        else if (m_HasCrop)
            SetTool(Tool::Move);
        else if (m_Focus >= 0)
        {
            m_Focus = -1;
            m_Device->Invalidate(MakeBox(0, 0, m_Width, m_Height));
        }
        else if (Doc() && m_Tabs[m_Current]->HasRuler && CurrentTool() == Tool::Ruler)
        {
            m_Tabs[m_Current]->HasRuler = false;
            Refresh();
        }
        else if (Doc() && Doc()->Selection() && (Name(CMD_SELECT_NONE), Doc()->Deselect()))
            Refresh();
        return true;
    }
    if (m_Typing)
    {
        switch (code)
        {
            case KeyLeft: m_CaretAt = Max(0, m_CaretAt - 1); break;
            case KeyRight: m_CaretAt = Min(m_TypedCount, m_CaretAt + 1); break;
            case KeyHome:
                while (m_CaretAt > 0 && m_Typed[m_CaretAt - 1] != '\n')
                    m_CaretAt--;
                break;
            case KeyEnd:
                while (m_CaretAt < m_TypedCount && m_Typed[m_CaretAt] != '\n')
                    m_CaretAt++;
                break;
            case KeyDelete:
                if (m_CaretAt == m_TypedCount)
                    return true;
                memmove(&m_Typed[m_CaretAt], &m_Typed[m_CaretAt + 1],
                        (size_t)(m_TypedCount - m_CaretAt - 1) * sizeof(wchar_t));
                m_TypedCount--;
                DrawTyped();
                break;
            case KeyReturn:
                if (!(modifiers & ModControl))
                    return false;
                EndText(true);
                return true;
            default: return false;
        }
        m_CaretOn = true;
        InvalidateCanvas();
        return true;
    }
    if (code == KeyTab && !(modifiers & (ModControl | ModAlt)))
    {
        MoveFocus(modifiers & ModShift ? -1 : 1);
        return true;
    }
    if (m_Focus >= 0)
    {
        if (code == KeyReturn || code == KeySpace)
        {
            Control control = m_Controls[m_Focus];
            Activate(control, modifiers);
            return true;
        }
        if (code >= KeyLeft && code <= KeyDown)
        {
            StepFocused(code == KeyRight || code == KeyUp ? 1 : -1, code == KeyLeft || code == KeyRight);
            return true;
        }
    }
    if (!Doc() || Tracking())
        return false;
    if (code == KeySpace)
    {
        m_SpaceDown = true;
        return true;
    }
    if (code == KeyReturn && m_Transforming)
    {
        EndTransform(true);
        return true;
    }
    if (m_Polygon && (code == KeyReturn || code == KeyBack))
    {
        if (code == KeyReturn)
            ClosePolygon();
        else if (m_Stops.Count() > 1)
            MagnetBack();
        else if (!m_Stops.Count() && m_Path.Count() > 1)
            m_Path.Remove(m_Path.Count() - 1);
        else
            CancelTool();
        InvalidateCanvas();
        return true;
    }
    if (code == KeyReturn && m_HasCrop)
    {
        ApplyCrop();
        SetTool(Tool::Move);
        return true;
    }
    if (code >= KeyLeft && code <= KeyDown && !(modifiers & (ModControl | ModAlt)))
    {
        int step = modifiers & ModShift ? 10 : 1;
        int dx = code == KeyLeft ? -step : code == KeyRight ? step : 0;
        int dy = code == KeyUp ? -step : code == KeyDown ? step : 0;
        Tool group = GroupOf(CurrentTool());
        if (m_Transforming)
        {
            for (int i = 0; i < 4; i++)
            {
                m_Quad[i].X += dx;
                m_Quad[i].Y += dy;
            }
            DrawTransform(true);
            return true;
        }
        if ((group == Tool::SelectRect || group == Tool::SelectFree || group == Tool::Wand) && Doc()->Selection())
        {
            MoveOutline(dx, dy);
            return true;
        }
        if (group == Tool::Move && CanMoveGroup())
        {
            MoveGroup(dx, dy);
            return true;
        }
        if (group != Tool::Move || !CanEditLayer() || !StartMove(false))
            return group == Tool::Move;
        ApplyMove(dx, dy);
        EndMove(dx, dy);
        return true;
    }
    if (modifiers & (ModControl | ModAlt))
        return false;
    if (code == 'X')
        return Command(CMD_SWAP);
    if (code == 'D')
        return Command(CMD_DEFAULT_COLORS);
    if (code == 'Q')
        return Command(CMD_QUICK_MASK);
    if (code >= '0' && code <= '9' && !(modifiers & ModShift) && !m_Transforming)
        return Command(CMD_OPACITY_FIRST + (code == '0' ? 9 : code - '1'));
    for (int i = 0; ToolKeys[i]; i++)
    {
        if (ToolKeys[i] == code)
        {
            if (modifiers & ModShift)
                CycleTool(i);
            else
                SetTool((Tool)m_Settings.Shown[i]);
            return true;
        }
    }
    return false;
}

void Studio::KeyReleased(int code)
{
    if (code == KeySpace)
        m_SpaceDown = false;
}

void Studio::Char(wchar_t ch)
{
    if (!m_Typing)
    {
        float *size = &m_Settings.Size[Slot()];
        if (ch == '{' || ch == '}')
        {
            m_Settings.Hardness = Clamp((m_Settings.Hardness / 25 + (ch == '{' ? -1 : 1)) * 25, 0, 100);
            Layout();
            m_Device->Invalidate(MakeBox(0, 0, m_Width, m_Height));
            return;
        }
        if (!HasSize(CurrentTool()) || (ch != '[' && ch != ']'))
            return;
        *size = Clamp(ch == '[' ? Min(*size - 1, floorf(*size / 1.15f)) : Max(*size + 1, ceilf(*size * 1.15f)), 1.0f,
                      500.0f);
        Layout();
        m_Device->Invalidate(MakeBox(0, 0, m_Width, m_Height));
        return;
    }
    if (ch == KeyBack)
    {
        if (!m_CaretAt)
            return;
        memmove(&m_Typed[m_CaretAt - 1], &m_Typed[m_CaretAt], (size_t)(m_TypedCount - m_CaretAt) * sizeof(wchar_t));
        m_CaretAt--;
        m_TypedCount--;
    }
    else
    {
        if (ch == '\r')
            ch = '\n';
        if ((ch < 32 && ch != '\n') || ch == 127 || m_TypedCount == MaxTyped - 1)
            return;
        memmove(&m_Typed[m_CaretAt + 1], &m_Typed[m_CaretAt], (size_t)(m_TypedCount - m_CaretAt) * sizeof(wchar_t));
        m_Typed[m_CaretAt++] = ch;
        m_TypedCount++;
    }
    m_CaretOn = true;
    DrawTyped();
}

void Studio::Blink()
{
    if (!m_Typing)
        return;
    m_CaretOn = !m_CaretOn;
    Point top;
    float height;
    TypedCaret(&top, &height);
    Box area = MakeBox((int)top.X, (int)top.Y, (int)top.X + 1, (int)(top.Y + height));
    m_Device->Invalidate(Intersect(ScreenBox(area, S(4)), m_CanvasBox));
}

void Studio::NextLayerName(wchar_t *out, int size) const
{
    wchar_t format[64];

    Load(IDS_LAYER_NAME, format, 64);
    for (int number = Doc()->LayerCount() + 1;; number++)
    {
        bool used = false;
        Format(out, size, format, NULL, number, 0);
        for (int i = 0; i < Doc()->LayerCount(); i++)
            used |= !wcscmp(Doc()->LayerAt(i).Name, out);
        if (!used)
            return;
    }
}

bool Studio::RenameLayer(int index, const wchar_t *name)
{
    if (!Doc() || index >= Doc()->LayerCount())
        return false;
    Name(IDS_STEP_RENAME);
    if (!Doc()->RenameLayer(index, name))
        return false;
    Refresh();
    return true;
}

bool Studio::PasteImage(Image *image)
{
    wchar_t name[MaxName];
    Document *doc = Doc();
    bool good;

    if (!doc)
    {
        Load(IDS_BACKGROUND_LAYER, name, MaxName);
        return AddTab(Document::FromImage(image, name), NULL, NULL) >= 0;
    }
    FinishPending();
    Name(CMD_CANVAS_SIZE);
    if (image->Width > doc->Width() || image->Height > doc->Height())
        doc->ResizeCanvas(MakeBox(0, 0, Max(image->Width, doc->Width()), Max(image->Height, doc->Height())));
    Load(IDS_PASTED_LAYER, name, MaxName);
    Name(CMD_PASTE);
    good = doc->AddLayer(name, image);
    if (good)
        SetTool(Tool::Move);
    Refresh();
    if (!good)
        Say(IDS_NO_MEMORY);
    return good;
}

bool Studio::ResizeImage(int width, int height, Sampling how)
{
    bool good;

    FinishPending();
    Name(CMD_RESIZE);
    good = Doc()->Resize(width, height, how);
    m_Tabs[m_Current]->Look.Fit = true;
    Refresh();
    return good;
}

bool Studio::ResizeCanvas(int width, int height, bool center)
{
    int left, top;
    bool good;

    FinishPending();
    left = center ? (Doc()->Width() - width) / 2 : 0;
    top = center ? (Doc()->Height() - height) / 2 : 0;
    Name(CMD_CANVAS_SIZE);
    good = Doc()->ResizeCanvas(MakeBox(left, top, left + width, top + height));
    m_Tabs[m_Current]->Look.Fit = true;
    Refresh();
    return good;
}

bool Studio::Query(int id, bool *enabled, bool *checked) const
{
    const Document *doc = Doc();

    *enabled = doc != NULL;
    *checked = false;
    if (id >= CMD_TOOL_FIRST && id < CMD_TOOL_FIRST + (int)Tool::Count)
    {
        *enabled = true;
        *checked = m_Settings.CurrentTool == id - CMD_TOOL_FIRST;
        return true;
    }
    if (id >= CMD_SHAPE_FIRST && id < CMD_SHAPE_FIRST + (int)Shape::Count)
        *checked = m_Settings.CurrentShape == id - CMD_SHAPE_FIRST;
    else if (id >= CMD_SHAPE_MODE_FIRST && id < CMD_SHAPE_MODE_FIRST + (int)ShapeMode::Count)
        *checked = m_Settings.CurrentShapeMode == id - CMD_SHAPE_MODE_FIRST;
    else if (id >= CMD_BLEND_FIRST && id < CMD_BLEND_FIRST + (int)Blend::Count)
    {
        *enabled = doc && (doc->ActiveLayer().Group || id != CMD_BLEND_FIRST + (int)Blend::Through);
        *checked = doc && (int)doc->ActiveLayer().Mode == id - CMD_BLEND_FIRST;
    }
    else if (id >= CMD_OPACITY_FIRST && id < CMD_OPACITY_FIRST + 10)
        *checked = m_Settings.Opacity[Slot()] == (id - CMD_OPACITY_FIRST + 1) * 10;
    else if (id >= CMD_LAYER_OPACITY_FIRST && id < CMD_LAYER_OPACITY_FIRST + 10)
        *checked = doc && (doc->ActiveLayer().Opacity * 100 + 127) / 255 == (id - CMD_LAYER_OPACITY_FIRST + 1) * 10;
    else if (id >= CMD_TOLERANCE_FIRST && id < CMD_TOLERANCE_FIRST + ToleranceCount)
        *checked = m_Settings.Tolerance == ToleranceChoices[id - CMD_TOLERANCE_FIRST];
    else if (id >= CMD_SIZE_FIRST && id < CMD_SIZE_FIRST + SizeCount)
        *checked = Round(m_Settings.Size[Slot()]) == SizeChoices[id - CMD_SIZE_FIRST];
    else if (id >= CMD_HARDNESS_FIRST && id < CMD_HARDNESS_FIRST + PartCount)
        *checked = m_Settings.Hardness == PartChoices[id - CMD_HARDNESS_FIRST];
    else if (id >= CMD_SMOOTHING_FIRST && id < CMD_SMOOTHING_FIRST + PartCount)
        *checked = m_Settings.Smoothing == PartChoices[id - CMD_SMOOTHING_FIRST];
    else if (id >= CMD_BRUSH_FIRST && id < CMD_BRUSH_FIRST + BrushCount)
    {
        *enabled = id < CMD_BRUSH_FIRST + BrushCount - 1 || m_Tip;
        *checked = m_Settings.Preset == id - CMD_BRUSH_FIRST;
    }
    else if (id >= CMD_GRADIENT_FIRST && id < CMD_GRADIENT_FIRST + (int)Gradient::Count)
        *checked = m_Settings.CurrentGradient == id - CMD_GRADIENT_FIRST;
    else if (id >= CMD_MIRROR_FIRST && id <= CMD_MIRROR_FIRST + 3)
        *checked = m_Settings.Mirror == id - CMD_MIRROR_FIRST;
    else if (id > CMD_EFFECT_FIRST && id < CMD_EFFECT_FIRST + (int)Effect::Count)
    {
        Effect kind = (Effect)(id - CMD_EFFECT_FIRST);
        EffectClass type = ClassOf(kind);
        *enabled = doc && !m_EffectOpen &&
                   (type != EffectClass::Select || kind == Effect::ColorRange || doc->Selection()) &&
                   (type != EffectClass::Layer || IsPlain(doc->ActiveLayer()));
    }
    else if (id > CMD_ADJUST_FIRST && id < CMD_ADJUST_FIRST + (int)Effect::Count)
        *enabled = doc && doc->LayerCount() < MaxLayers;
    switch (id)
    {
        case CMD_NEW:
        case CMD_OPEN:
        case CMD_EXIT:
        case CMD_PASTE:
        case CMD_SWAP:
        case CMD_ABOUT:
        case CMD_FONT:
            *enabled = true;
            break;
        case CMD_PRESSURE: *checked = m_Settings.Pressure; break;
        case CMD_CONTIGUOUS: *checked = m_Settings.Connected; break;
        case CMD_UNDO: *enabled = doc && doc->CanUndo(); break;
        case CMD_REDO: *enabled = doc && doc->CanRedo(); break;
        case CMD_CROP: *enabled = doc && (doc->Selection() || m_HasCrop); break;
        case CMD_SELECT_NONE: *enabled = doc && doc->Selection(); break;
        case CMD_LAYER_NEW:
        case CMD_LAYER_COPY: *enabled = doc && doc->LayerCount() < MaxLayers; break;
        case CMD_LAYER_DELETE: *enabled = doc && doc->CanDelete(); break;
        case CMD_LAYER_GROUP: *enabled = doc && doc->CanGroup(); break;
        case CMD_STYLE_CLEAR:
        case CMD_STYLE_LAYERS: *enabled = doc && HasStyles(doc->ActiveLayer()); break;
        case CMD_LAYER_UNGROUP:
            *enabled = doc && (doc->ActiveLayer().Group ? doc->CanMergeDown() : doc->ActiveLayer().Depth != 0);
            break;
        case CMD_LAYER_FLATTEN: *enabled = doc && doc->LayerCount() > 1; break;
        case CMD_LAYER_MERGE: *enabled = doc && doc->CanMergeDown(); break;
        case CMD_LAYER_DOWN: *enabled = doc && doc->CanShiftLayer(false); break;
        case CMD_LAYER_UP: *enabled = doc && doc->CanShiftLayer(true); break;
        case CMD_DEFAULT_COLORS: *enabled = true; break;
        case CMD_GRADIENT_FADE:
            *enabled = true;
            *checked = m_Settings.GradientFade;
            break;
        case CMD_PIXEL_GRID:
            *enabled = true;
            *checked = m_Settings.PixelGrid;
            break;
        case CMD_GRID:
        case CMD_SNAP:
            *enabled = true;
            *checked = id == CMD_GRID ? m_Settings.Grid : m_Settings.Snap;
            break;
        case CMD_GUIDE_FIRST:
        case CMD_GUIDE_FIRST + 1:
            *enabled = doc && m_Tabs[m_Current]->GuideCount[id - CMD_GUIDE_FIRST] < MaxGuides;
            break;
        case CMD_GUIDE_SELECTION: *enabled = doc && doc->Selection(); break;
        case CMD_PATTERN_SET:
        case CMD_TIP_SET: *enabled = doc != NULL; break;
        case CMD_QUICK_MASK:
            *enabled = doc != NULL;
            *checked = doc && doc->QuickMask();
            break;
        case CMD_CUTOUT: *enabled = doc && IsPlain(doc->ActiveLayer()) && !doc->QuickMask(); break;
        case CMD_SELECT_SUBJECT: *enabled = doc && !doc->QuickMask(); break;
        case CMD_SMART_FILL: *enabled = doc && doc->Selection() && doc->CanEdit(); break;
        case CMD_PATTERN_FILL: *enabled = doc && m_Pattern; break;
        case CMD_GUIDE_CLEAR:
            *enabled = doc && (m_Tabs[m_Current]->GuideCount[0] || m_Tabs[m_Current]->GuideCount[1]);
            break;
        case CMD_RESELECT: *enabled = doc && doc->CanReselect(); break;
        case CMD_REPEAT_FILTER: *enabled = doc && m_LastFilter.Kind != Effect::None; break;
        case CMD_LAYER_CUT:
            *enabled = doc && doc->Selection() && doc->LayerCount() < MaxLayers &&
                       IsPlain(doc->ActiveLayer());
            break;
        case CMD_LAYER_STAMP: *enabled = doc && doc->LayerCount() < MaxLayers; break;
        case CMD_LAYER_CLIP:
            *enabled = doc && doc->ActiveIndex() > 0 && !doc->ActiveLayer().Group;
            *checked = doc && doc->ActiveLayer().Clipped;
            break;
        case CMD_LAYER_LOCK: *checked = doc && doc->ActiveLayer().Locked; break;
        case CMD_STYLE_EDIT: *enabled = doc && !m_EffectOpen; break;
        case CMD_ADJUST_EDIT: *enabled = doc && doc->ActiveLayer().Adjust.Kind != Effect::None; break;
        case CMD_MASK_SHOW:
        case CMD_MASK_HIDE: *enabled = doc && !doc->ActiveLayer().Cover; break;
        case CMD_MASK_EDIT:
            *enabled = doc && doc->ActiveLayer().Cover;
            *checked = doc && doc->OnCover();
            break;
        case CMD_MASK_OFF:
            *enabled = doc && doc->ActiveLayer().Cover;
            *checked = doc && doc->ActiveLayer().CoverOff;
            break;
        case CMD_MASK_APPLY:
            *enabled = doc && doc->ActiveLayer().Cover && IsPlain(doc->ActiveLayer());
            break;
        case CMD_MASK_DELETE:
        case CMD_MASK_INVERT:
        case CMD_SELECT_MASK: *enabled = doc && doc->ActiveLayer().Cover; break;
        case CMD_TRANSFORM: *checked = m_Transforming; break;
        case CMD_NEXT_TAB:
        case CMD_PREVIOUS_TAB: *enabled = m_TabCount > 1; break;
        default: break;
    }
    return true;
}

bool Studio::Command(int id)
{
    Document *doc;
    bool enabled, checked, done = true, look = false;
    float x = (m_CanvasBox.Left + m_CanvasBox.Right) / 2.0f, y = (m_CanvasBox.Top + m_CanvasBox.Bottom) / 2.0f;
    wchar_t name[MaxName], format[64];

    Query(id, &enabled, &checked);
    if (m_EffectOpen)
        return true;
    if (id == CMD_UNDO && (m_Typing || m_Transforming || m_Polygon))
    {
        if (m_Typing)
            EndText(false);
        else if (m_Transforming)
            EndTransform(false);
        else
            CancelTool();
        return true;
    }
    if (Tracking())
        return true;
    if (id >= CMD_TOOL_FIRST && id < CMD_TOOL_FIRST + (int)Tool::Count)
    {
        SetTool((Tool)(id - CMD_TOOL_FIRST));
        return true;
    }
    if (id >= CMD_SHAPE_FIRST && id < CMD_SHAPE_FIRST + (int)Shape::Count)
        m_Settings.CurrentShape = id - CMD_SHAPE_FIRST;
    else if (id >= CMD_SHAPE_MODE_FIRST && id < CMD_SHAPE_MODE_FIRST + (int)ShapeMode::Count)
        m_Settings.CurrentShapeMode = id - CMD_SHAPE_MODE_FIRST;
    else if (id >= CMD_OPACITY_FIRST && id < CMD_OPACITY_FIRST + 10)
        m_Settings.Opacity[Slot()] = (id - CMD_OPACITY_FIRST + 1) * 10;
    else if (id >= CMD_TOLERANCE_FIRST && id < CMD_TOLERANCE_FIRST + ToleranceCount)
        m_Settings.Tolerance = ToleranceChoices[id - CMD_TOLERANCE_FIRST];
    else if (id >= CMD_SIZE_FIRST && id < CMD_SIZE_FIRST + SizeCount)
        m_Settings.Size[Slot()] = (float)SizeChoices[id - CMD_SIZE_FIRST];
    else if (id >= CMD_HARDNESS_FIRST && id < CMD_HARDNESS_FIRST + PartCount)
        m_Settings.Hardness = PartChoices[id - CMD_HARDNESS_FIRST];
    else if (id >= CMD_SMOOTHING_FIRST && id < CMD_SMOOTHING_FIRST + PartCount)
        m_Settings.Smoothing = PartChoices[id - CMD_SMOOTHING_FIRST];
    else if (id >= CMD_GRADIENT_FIRST && id < CMD_GRADIENT_FIRST + (int)Gradient::Count)
        m_Settings.CurrentGradient = id - CMD_GRADIENT_FIRST;
    else if (id >= CMD_MIRROR_FIRST && id <= CMD_MIRROR_FIRST + 3)
        m_Settings.Mirror = id - CMD_MIRROR_FIRST;
    else if (id == CMD_GRADIENT_FADE)
        m_Settings.GradientFade = !m_Settings.GradientFade;
    else if (id == CMD_PIXEL_GRID)
        m_Settings.PixelGrid = !m_Settings.PixelGrid;
    else if (id == CMD_GRID)
        m_Settings.Grid = !m_Settings.Grid;
    else if (id == CMD_SNAP)
        m_Settings.Snap = !m_Settings.Snap;
    else if (id == CMD_PRESSURE)
        m_Settings.Pressure = !m_Settings.Pressure;
    else if (id == CMD_CONTIGUOUS)
        m_Settings.Connected = !m_Settings.Connected;
    else
        look = true;
    if (!look)
    {
        if (m_Typing)
            DrawTyped();
        Layout();
        m_Device->Invalidate(MakeBox(0, 0, m_Width, m_Height));
        return true;
    }
    if (id >= CMD_BRUSH_FIRST && id < CMD_BRUSH_FIRST + BrushCount)
    {
        SetPreset(id - CMD_BRUSH_FIRST);
        return true;
    }
    if (id == CMD_SWAP)
    {
        Pixel first = m_Settings.Colors[0];
        SetColor(0, m_Settings.Colors[1]);
        m_Settings.Colors[1] = first;
        return true;
    }
    if (id == CMD_DEFAULT_COLORS)
    {
        SetColor(0, 0xFF000000);
        SetColor(1, 0xFFFFFFFF);
        return true;
    }
    if (!enabled)
        return id >= CMD_UNDO && id < CMD_TOOL_FIRST;
    if (!(doc = Doc()))
        return false;
    switch (id)
    {
        case CMD_ZOOM_IN: ZoomStep(1, x, y); return true;
        case CMD_ZOOM_OUT: ZoomStep(-1, x, y); return true;
        case CMD_ZOOM_FULL: SetZoom(1, x, y); return true;
        case CMD_ZOOM_FIT: FitView(); return true;
        case CMD_ROTATE_LEFT: SetAngle(m_Tabs[m_Current]->Look.Angle - 15); return true;
        case CMD_ROTATE_RIGHT: SetAngle(m_Tabs[m_Current]->Look.Angle + 15); return true;
        case CMD_ROTATE_RESET: SetAngle(0); return true;
        case CMD_GUIDE_FIRST:
        case CMD_GUIDE_FIRST + 1:
        {
            int extent = id == CMD_GUIDE_FIRST ? doc->Width() : doc->Height();
            for (int i = 0; i < 8; i++)
            {
                if (AddGuide(id - CMD_GUIDE_FIRST, (extent * (4 + (i & 1 ? (i + 1) / 2 : -i / 2)) + 4) / 8))
                    break;
            }
            InvalidateCanvas();
            return true;
        }
        case CMD_GUIDE_SELECTION:
        {
            Box box = doc->Selection() ? MaskBounds(doc->Selection()) : MakeBox(0, 0, 0, 0);
            if (!box.Empty())
            {
                AddGuide(0, box.Left);
                AddGuide(0, box.Right);
                AddGuide(1, box.Top);
                AddGuide(1, box.Bottom);
            }
            InvalidateCanvas();
            return true;
        }
        case CMD_GUIDE_CLEAR:
            m_Tabs[m_Current]->GuideCount[0] = m_Tabs[m_Current]->GuideCount[1] = 0;
            InvalidateCanvas();
            return true;
        case CMD_NEXT_TAB: SelectTab((m_Current + 1) % m_TabCount); return true;
        case CMD_PREVIOUS_TAB: SelectTab((m_Current + m_TabCount - 1) % m_TabCount); return true;
        default: break;
    }
    if (id == CMD_TRANSFORM)
    {
        if (!m_Transforming)
        {
            FinishPending();
            StartTransform();
        }
        return true;
    }
    if (id == CMD_REPEAT_FILTER)
        return RepeatFilter();
    FinishPending();
    Name(id >= CMD_BLEND_FIRST && id < CMD_BLEND_FIRST + (int)Blend::Count ? BlendName((Blend)(id - CMD_BLEND_FIRST)) :
         id >= CMD_LAYER_OPACITY_FIRST && id < CMD_LAYER_OPACITY_FIRST + 10 ? IDS_OPACITY : id);
    if (id >= CMD_BLEND_FIRST && id < CMD_BLEND_FIRST + (int)Blend::Count)
    {
        doc->SetLayerBlend(doc->ActiveIndex(), (Blend)(id - CMD_BLEND_FIRST));
        Refresh();
        return true;
    }
    if (id >= CMD_LAYER_OPACITY_FIRST && id < CMD_LAYER_OPACITY_FIRST + 10)
    {
        doc->SetLayerOpacity(doc->ActiveIndex(), (uint8_t)(((id - CMD_LAYER_OPACITY_FIRST + 1) * 255 + 5) / 10));
        Refresh();
        return true;
    }
    switch (id)
    {
        case CMD_UNDO: done = doc->Undo(); break;
        case CMD_REDO: done = doc->Redo(); break;
        case CMD_CLEAR: done = !CanEditLayer() || doc->Erase(); break;
        case CMD_FILL: done = !CanEditLayer() || doc->Fill(m_Settings.Colors[0], NULL); break;
        case CMD_FILL_SECOND: done = !CanEditLayer() || doc->Fill(m_Settings.Colors[1], NULL); break;
        case CMD_PATTERN_SET:
        {
            Image *pattern = doc->CopySelection(true);
            done = pattern != NULL;
            if (done)
            {
                Drop(m_Pattern);
                m_Pattern = pattern;
            }
            break;
        }
        case CMD_TIP_SET:
        {
            Image *image = doc->CopySelection(true);
            Mask *tip = NULL;
            done = image && MakeTip(image, &tip);
            Drop(image);
            if (tip)
            {
                Drop(m_Tip);
                m_Tip = tip;
                m_Settings.Size[BrushCount - 1] = (float)Max(tip->Width, tip->Height);
                SetPreset(BrushCount - 1);
            }
            else if (done)
            {
                Say(IDS_TIP_EMPTY);
                return true;
            }
            break;
        }
        case CMD_QUICK_MASK: done = doc->UseQuickMask(!doc->QuickMask()); break;
        case CMD_SMART_FILL: done = !CanEditLayer() || SmartFill(); break;
        case CMD_CUTOUT:
        case CMD_SELECT_SUBJECT: done = SelectSubject(id == CMD_CUTOUT); break;
        case CMD_PATTERN_FILL: done = !m_Pattern || !CanEditLayer() || doc->FillPattern(m_Pattern); break;
        case CMD_AUTO_TONE: done = !CanEditLayer() || doc->StretchLevels(true); break;
        case CMD_AUTO_CONTRAST: done = !CanEditLayer() || doc->StretchLevels(false); break;
        case CMD_TRIM:
            done = doc->Trim();
            m_Tabs[m_Current]->Look.Fit = true;
            break;
        case CMD_INVERT: done = !CanEditLayer() || doc->InvertColors(); break;
        case CMD_GRAY: done = !CanEditLayer() || doc->Desaturate(); break;
        case CMD_CROP:
            if (m_HasCrop)
                ApplyCrop();
            else
            {
                done = doc->ResizeCanvas(MaskBounds(doc->Selection())) || !doc->Selection() ||
                       MaskBounds(doc->Selection()).Width() == doc->Width();
                doc->Deselect();
            }
            m_Tabs[m_Current]->Look.Fit = true;
            break;
        case CMD_TURN_RIGHT: done = doc->Turn(1); break;
        case CMD_TURN_HALF: done = doc->Turn(2); break;
        case CMD_TURN_LEFT: done = doc->Turn(3); break;
        case CMD_FLIP_H: done = doc->Flip(true); break;
        case CMD_FLIP_V: done = doc->Flip(false); break;
        case CMD_LAYER_NEW:
            NextLayerName(name, MaxName);
            done = doc->AddLayer(name, NULL);
            m_RowScroll = 0;
            break;
        case CMD_LAYER_COPY:
            Load(IDS_COPY_NAME, format, 64);
            Format(name, MaxName, format, doc->ActiveLayer().Name, 0, 0);
            done = doc->Selection() && IsPlain(doc->ActiveLayer()) ?
                   doc->LayerFromSelection(name, false) : doc->DuplicateLayer(name);
            break;
        case CMD_LAYER_CUT:
            NextLayerName(name, MaxName);
            done = doc->LayerFromSelection(name, true);
            break;
        case CMD_LAYER_STAMP:
        {
            Image *flat = doc->Flat()->Clone();
            NextLayerName(name, MaxName);
            done = flat && doc->AddLayer(name, flat);
            break;
        }
        case CMD_LAYER_GROUP:
            Load(IDS_GROUP_NAME, name, MaxName);
            done = doc->GroupLayer(name);
            break;
        case CMD_LAYER_UNGROUP: done = doc->Ungroup(); break;
        case CMD_STYLE_CLEAR: done = doc->ClearStyles(); break;
        case CMD_STYLE_LAYERS:
        {
            wchar_t names[StyleCount][MaxName];
            const wchar_t *list[StyleCount];
            for (int i = 0; i < StyleCount; i++)
            {
                Load(EffectName(StyleKind(i)), names[i], MaxName);
                list[i] = names[i];
            }
            done = doc->StylesToLayers(list);
            break;
        }
        case CMD_LAYER_CLIP: done = doc->ClipLayer(doc->ActiveIndex(), !doc->ActiveLayer().Clipped); break;
        case CMD_LAYER_LOCK: done = doc->LockLayer(doc->ActiveIndex(), !doc->ActiveLayer().Locked); break;
        case CMD_MASK_SHOW: done = doc->AddCover(false); break;
        case CMD_MASK_HIDE: done = doc->AddCover(true); break;
        case CMD_MASK_APPLY: done = doc->RemoveCover(true); break;
        case CMD_MASK_DELETE: done = doc->RemoveCover(false); break;
        case CMD_MASK_OFF: done = doc->UseCover(doc->ActiveLayer().CoverOff); break;
        case CMD_MASK_INVERT: done = doc->InvertCover(); break;
        case CMD_MASK_EDIT: doc->TargetCover(!doc->OnCover()); break;
        case CMD_SELECT_MASK: done = doc->Select(doc->ActiveLayer().Cover->Clone(), Combine::Replace); break;
        case CMD_SELECT_LAYER:
        case CMD_SELECT_LAYER_ADD:
            done = doc->Select(AlphaMask(doc->ActiveLayer().Pixels), id == CMD_SELECT_LAYER ? Combine::Replace :
                                                                                              Combine::Add);
            break;
        case CMD_RESELECT: done = doc->Reselect(); break;
        case CMD_LAYER_DELETE: done = doc->DeleteLayer(); break;
        case CMD_LAYER_MERGE: done = doc->MergeDown(); break;
        case CMD_LAYER_FLATTEN:
            Load(IDS_BACKGROUND_LAYER, name, MaxName);
            done = doc->Flatten(name);
            break;
        case CMD_LAYER_UP: done = doc->ShiftLayer(true); break;
        case CMD_LAYER_DOWN: done = doc->ShiftLayer(false); break;
        case CMD_LAYER_FLIP_H: done = doc->FlipLayer(true); break;
        case CMD_LAYER_FLIP_V: done = doc->FlipLayer(false); break;
        case CMD_LAYER_RENAME:
            m_Pages[2] = 0;
            Layout();
            if (Find(Part::LayerRow, doc->ActiveIndex()))
                EditName(doc->ActiveIndex());
            return true;
        case CMD_SELECT_ALL: done = doc->SelectAll(); break;
        case CMD_SELECT_NONE: done = doc->Deselect(); break;
        case CMD_SELECT_INVERT: done = doc->InvertSelection(); break;
        default: return false;
    }
    Refresh();
    if (!done)
        Say(IDS_NO_MEMORY);
    return true;
}

bool Studio::StartEffect(Effect kind, bool onLayer, Tuning *tuning)
{
    Document *doc = Doc();
    EffectClass type;

    FinishPending();
    if (!doc || Tracking())
        return false;
    if (onLayer)
    {
        if (doc->ActiveLayer().Adjust.Kind == Effect::None)
            return false;
        *tuning = m_EffectOld = doc->ActiveLayer().Adjust;
        m_Effect = tuning->Kind;
        m_EffectLayer = m_EffectOpen = true;
        return true;
    }
    type = ClassOf(kind);
    if (type == EffectClass::Layer)
        return false;
    if (kind == Effect::ColorRange || kind == Effect::PhotoFilter || kind == Effect::Outline ||
        kind == Effect::GradientMap || kind == Effect::Clouds)
        DefaultTuning(kind, m_Settings.Colors[0], m_Settings.Colors[1], tuning);
    else
        DefaultTuning(kind, 0xFF000000, 0xFFFFFFFF, tuning);
    if (Seeded(kind))
        tuning->Values[SeedValue] = ++m_Seed;
    else if (kind == m_LastFilter.Kind)
        *tuning = m_LastFilter;
    if (type == EffectClass::Adjust || type == EffectClass::Filter || type == EffectClass::Outline)
    {
        if (!CanEditLayer())
            return false;
        if (!doc->BeginEdit())
        {
            Say(IDS_NO_MEMORY);
            return false;
        }
    }
    m_Effect = kind;
    m_EffectOld = *tuning;
    m_EffectLayer = false;
    m_EffectOpen = true;
    return true;
}

Mask *Studio::EffectMask(const Tuning &tuning) const
{
    const Mask *from = Doc()->Selection();
    int by = tuning.Values[0];

    if (tuning.Kind == Effect::ColorRange)
        return ColorMask(Doc()->Flat(), (Pixel)tuning.Values[FirstColor], by);
    if (!from)
        return NULL;
    switch (tuning.Kind)
    {
        case Effect::Feather: return FeatheredMask(from, by / 10.0f);
        case Effect::Expand: return GrownMask(from, by);
        case Effect::Contract: return GrownMask(from, -by);
        case Effect::Border: return BorderMask(from, by);
        case Effect::Smooth: return SmoothedMask(from, by);
        default: return NULL;
    }
}

void Studio::TryEffect(const Tuning &tuning, bool preview)
{
    Document *doc = Doc();

    if (!m_EffectOpen || m_LookOpen)
        return;
    if (m_EffectLayer)
        doc->TryAdjustment(preview ? tuning : m_EffectOld);
    else if (doc->Editing())
    {
        if (!preview)
            doc->ResetEdit();
        else if (!doc->Apply(tuning))
            Say(IDS_NO_MEMORY);
    }
    else if (ClassOf(m_Effect) == EffectClass::Select)
    {
        Drop(m_TryMask);
        if (preview)
            m_TryMask = EffectMask(tuning);
    }
    Changed(doc->Bounds());
    InvalidateCanvas();
}

bool Studio::EndEffect(const Tuning &tuning, bool keep)
{
    Document *doc = Doc();
    bool good = true;

    if (!m_EffectOpen || m_LookOpen)
        return false;
    m_EffectOpen = false;
    Drop(m_TryMask);
    Name(EffectName(m_Effect));
    if (m_EffectLayer)
    {
        doc->TryAdjustment(m_EffectOld);
        good = !keep || doc->SetAdjustment(doc->ActiveIndex(), tuning);
    }
    else if (doc->Editing())
    {
        if (keep && doc->Apply(tuning))
            good = doc->CommitEdit();
        else
        {
            doc->CancelEdit();
            good = !keep;
        }
        if (keep && ClassOf(m_Effect) == EffectClass::Filter)
            m_LastFilter = tuning;
    }
    else if (keep)
    {
        switch (ClassOf(m_Effect))
        {
            case EffectClass::Select:
                good = doc->Select(EffectMask(tuning), Combine::Replace);
                break;
            case EffectClass::Picture:
                good = doc->Rotate(tuning.Values[0] / 10.0f);
                m_Tabs[m_Current]->Look.Fit = true;
                break;
            default: break;
        }
    }
    Refresh();
    if (!good)
        Say(IDS_NO_MEMORY);
    return good;
}

bool Studio::StartLook(LayerLook *look)
{
    FinishPending();
    if (!Doc() || Tracking() || m_EffectOpen)
        return false;
    *look = m_LookOld = LookOf(Doc()->ActiveLayer());
    m_EffectOpen = m_LookOpen = true;
    return true;
}

void Studio::TryLook(const LayerLook &look, bool preview)
{
    if (!m_LookOpen)
        return;
    Doc()->TryLook(preview ? look : m_LookOld);
    Changed(Doc()->Bounds());
    InvalidateCanvas();
}

bool Studio::EndLook(const LayerLook &look, bool keep)
{
    bool good;

    if (!m_LookOpen)
        return false;
    TryLook(look, false);
    m_EffectOpen = m_LookOpen = false;
    Name(IDS_LAYER_STYLE);
    good = !keep || Doc()->SetLook(look);
    Refresh();
    if (!good)
        Say(IDS_NO_MEMORY);
    return good;
}

bool Studio::RepeatFilter()
{
    Tuning last = m_LastFilter, tuning;

    if (!StartEffect(last.Kind, false, &tuning))
        return true;
    if (Seeded(last.Kind))
        last.Values[SeedValue] = tuning.Values[SeedValue];
    EndEffect(last, true);
    return true;
}

bool Studio::AddAdjustment(const Tuning &tuning)
{
    wchar_t name[MaxName];
    bool good;

    if (!Doc())
        return false;
    FinishPending();
    Load(EffectName(tuning.Kind), name, MaxName);
    Name(EffectName(tuning.Kind));
    good = Doc()->AddAdjustment(name, tuning);
    Refresh();
    if (!good)
        Say(IDS_NO_MEMORY);
    return good;
}

void Studio::DropAdjustment()
{
    if (Doc() && Doc()->Undo())
        Doc()->DropRedo();
    Refresh();
}

}
