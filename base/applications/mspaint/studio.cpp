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
static const char ToolKeys[] = "VMLCIBPKGEUWSTRZ";

void DefaultSettings(Settings *settings)
{
    static const float Sizes[] = { 48, 6, 30, 80 };
    static const int Opacities[] = { 85, 100, 90, 50 };
    static const wchar_t Name[] = L"Segoe UI";

    memset(settings, 0, sizeof(*settings));
    for (int i = 0; i < 4 + (int)Tool::Count; i++)
    {
        settings->Size[i] = i < 4 ? Sizes[i] : 40;
        settings->Opacity[i] = i < 4 ? Opacities[i] : 100;
    }
    settings->Size[4 + (int)Tool::Pencil] = 2;
    settings->Size[4 + (int)Tool::Nib] = 14;
    settings->Size[4 + (int)Tool::Shapes] = 4;
    settings->Opacity[4 + (int)Tool::Blur] = 60;
    settings->CurrentTool = (int)Tool::Brush;
    settings->CurrentShape = (int)Shape::Rectangle;
    settings->Tolerance = 32;
    settings->Pressure = true;
    settings->Connected = true;
    settings->Colors[0] = 0xFF000000;
    settings->Colors[1] = 0xFFFFFFFF;
    memcpy(settings->FontName, Name, sizeof(Name));
    settings->FontSize = 32;
    settings->FontWeight = 400;
}

Studio::Studio(Device *device) :
    m_Device(device), m_Painter(device), m_Width(0), m_Height(0), m_Scale(1), m_Active(true), m_Maximized(false),
    m_TabCount(0), m_Current(0), m_Untitled(0), m_RowScroll(0), m_Focus(-1), m_Notice(0), m_WheelImage(NULL),
    m_WheelHue(-1), m_Drag(Drag::None), m_X(0), m_Y(0), m_Inside(false), m_SpaceDown(false), m_StartX(0),
    m_StartY(0), m_Handle(0), m_DropRow(-1), m_PickSlot(0), m_StrokeModifiers(0), m_HasCrop(false), m_Lifted(NULL),
    m_MoveMask(NULL), m_SnapStroke(false), m_Typing(false), m_CaretOn(false), m_TypedCount(0), m_CaretAt(0)
{
    memset(m_Tabs, 0, sizeof(m_Tabs));
    memset(&m_CanvasBox, 0, sizeof(m_CanvasBox));
    m_PanelBox = m_ToolBox = m_RowsBox = m_TabsBox = m_CropBox = m_CropStart = m_CanvasBox;
    m_LiftedBox = m_MoveBox = m_TextBox = m_CanvasBox;
    memset(&m_Hot, 0, sizeof(m_Hot));
    m_Press = m_Hot;
    memset(&m_StartView, 0, sizeof(m_StartView));
    memset(&m_From, 0, sizeof(m_From));
    m_To = m_TextAt = m_From;
    memset(m_Typed, 0, sizeof(m_Typed));
    DefaultSettings(&m_Settings);
    m_Hsv = ToHsv(m_Settings.Colors[0]);
}

Studio::~Studio()
{
    CancelTool();
    while (m_TabCount)
        CloseTab(m_TabCount - 1);
    Drop(m_WheelImage);
}

int Studio::SlotOf(Tool tool) const
{
    return tool == Tool::Brush ? m_Settings.Preset : 4 + (int)tool;
}

int Studio::Slot() const
{
    return SlotOf(CurrentTool());
}

bool Studio::HasSize(Tool tool) const
{
    return tool == Tool::Brush || tool == Tool::Pencil || tool == Tool::Nib || tool == Tool::Eraser ||
           tool == Tool::Blur || tool == Tool::Shapes;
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

void Studio::SetWindowState(bool active, bool maximized)
{
    if (m_Active == active && m_Maximized == maximized)
        return;
    m_Active = active;
    m_Maximized = maximized;
    if (!active)
        m_SpaceDown = false;
    m_Device->Invalidate(MakeBox(0, 0, m_Width, m_Height));
}

void Studio::Say(int id)
{
    m_Notice = id;
    Layout();
    m_Device->Invalidate(MakeBox(0, S(40), m_Width, S(86)));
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
        RebuildLevels();
    Layout();
    if (Doc() && m_Tabs[m_Current]->Look.Fit)
        FitView();
    if (m_Focus >= m_Controls.Count())
        m_Focus = -1;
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

    if (!document || m_TabCount == MaxTabs || !(tab = (Tab *)calloc(1, sizeof(Tab))))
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
    free(tab);
    m_TabCount--;
    memmove(&m_Tabs[index], &m_Tabs[index + 1], (size_t)(m_TabCount - index) * sizeof(Tab *));
    if (m_Current > index || m_Current >= m_TabCount)
        m_Current = Max(0, m_Current - 1);
    m_RowScroll = 0;
    Refresh();
}

void Studio::SelectTab(int index)
{
    if (index < 0 || index >= m_TabCount)
        return;
    if (index != m_Current)
        FinishPending();
    m_Current = index;
    m_HasCrop = false;
    m_RowScroll = 0;
    m_Notice = 0;
    Refresh();
}

void Studio::FinishPending()
{
    if (!Doc())
        return;
    if (Tracking())
        CancelTool();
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
    m_Settings.CurrentTool = (int)tool;
    if (tool == Tool::Crop && Doc())
    {
        m_CropBox = Doc()->Selection() ? MaskBounds(Doc()->Selection()) : Doc()->Bounds();
        m_HasCrop = true;
    }
    Layout();
    m_Device->Invalidate(MakeBox(0, 0, m_Width, m_Height));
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
    m_Device->Invalidate(MakeBox(0, 0, m_Width, S(86)));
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
    if (m_Hot.Id == Part::LayerRow || m_Hot.Id == Part::LayerEye || m_Hot.Id == Part::LayerInfo)
        m_Device->Invalidate(m_RowsBox);
    m_Hot = control;
}

Cursor Studio::CursorAt(float x, float y) const
{
    Control control = HitTest(x, y);
    Tool tool = CurrentTool();

    if (m_Drag == Drag::Pan || m_Drag == Drag::Turn || (m_SpaceDown && control.Id == Part::Canvas))
        return Cursor::Pan;
    if (control.Id == Part::Option)
        return control.Index == (int)Option::Name || control.Index == (int)Option::Info ? Cursor::Arrow : Cursor::Hand;
    if (control.Id == Part::Code || control.Id == Part::View || control.Id == Part::LayerInfo)
        return Cursor::Hand;
    if (control.Id != Part::Canvas || !Doc())
        return Cursor::Arrow;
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
        case Part::Tool: id = IDS_TOOL_MOVE + control.Index; break;
        case Part::Swatch: id = control.Index ? IDS_BACKGROUND : IDS_FOREGROUND; break;
        case Part::Code: id = IDS_HEX; break;
        case Part::AddLayer: id = IDS_ADD_LAYER; break;
        case Part::DeleteLayer: id = IDS_DELETE_LAYER; break;
        case Part::LayerEye: id = IDS_SHOW_LAYER; break;
        case Part::Caption:
            id = control.Index == 0 ? IDS_MINIMIZE : control.Index == 2 ? IDS_CLOSE :
                 m_Maximized ? IDS_RESTORE : IDS_MAXIMIZE;
            break;
        case Part::Tab:
            CopyText(out, m_Tabs[control.Index]->Path, size);
            return out[0] != 0;
        default: return false;
    }
    Load(id, out, size);
    return true;
}

void Studio::OpenMenu(int index)
{
    const Control *control = Find(Part::Menu, index);

    if (control)
        m_Device->Menu(IDM_FILE + index, control->Area);
}

int Studio::RowAt(float y) const
{
    int count = Doc()->LayerCount();
    return Clamp((int)floorf((y - m_RowsBox.Top + m_RowScroll) / S(58) + 0.5f), 0, count);
}

void Studio::DragWheel(float x, float y)
{
    const Box &box = Find(Part::Wheel, 0)->Area;
    float unit = box.Width() / 160.0f, dx = (x - box.Left) / unit - 80, dy = (y - box.Top) / unit - 80;

    if (m_Drag == Drag::Wheel)
    {
        m_Hsv.H = atan2f(dx, -dy) * 57.29578f;
        if (m_Hsv.H < 0)
            m_Hsv.H += 360;
    }
    else
    {
        m_Hsv.S = Clamp((dx + 34) / 68, 0.0f, 1.0f);
        m_Hsv.V = Clamp(1 - (dy + 34) / 68, 0.0f, 1.0f);
    }
    m_Settings.Colors[0] = FromHsv(m_Hsv);
    if (m_Typing)
        DrawTyped();
    m_Device->Invalidate(m_PanelBox);
    m_Device->Invalidate(m_ToolBox);
}

void Studio::DragSlider(float x)
{
    const Box &box = Find(m_Drag == Drag::Size ? Part::SizeSlider : Part::OpacitySlider, 0)->Area;
    float part = Clamp((x - box.Left) / box.Width(), 0.0f, 1.0f);
    int slot = HasSize(CurrentTool()) ? Slot() : m_Settings.Preset;

    if (m_Drag == Drag::Size)
        m_Settings.Size[slot] = floorf(1 + 499 * powf(part, 2.7f) + 0.5f);
    else
    {
        if (CurrentTool() == Tool::Fill || CurrentTool() == Tool::Text)
            slot = Slot();
        m_Settings.Opacity[slot] = Max(1, Round(part * 100));
        if (m_Typing)
            DrawTyped();
    }
    Layout();
    m_Device->Invalidate(m_PanelBox);
    m_Device->Invalidate(MakeBox(0, S(40), m_Width, S(86)));
}

void Studio::Activate(const Control &control, int modifiers)
{
    switch (control.Id)
    {
        case Part::Menu: OpenMenu(control.Index); break;
        case Part::Undo: Command(CMD_UNDO); break;
        case Part::Redo: Command(CMD_REDO); break;
        case Part::View: Command(CMD_ROTATE_RESET); Command(CMD_ZOOM_FIT); break;
        case Part::Export: m_Device->Run(CMD_EXPORT); break;
        case Part::Tool: SetTool((Tool)control.Index); break;
        case Part::Swatch: Command(CMD_SWAP); break;
        case Part::Tab: SelectTab(control.Index); break;
        case Part::Code: m_Device->EditColorCode(control.Area); break;
        case Part::Preset: SetPreset(control.Index); break;
        case Part::AddLayer: Command(CMD_LAYER_NEW); break;
        case Part::DeleteLayer: Command(CMD_LAYER_DELETE); break;
        case Part::LayerRow:
            FinishPending();
            Doc()->Activate(control.Index);
            Refresh();
            break;
        case Part::LayerEye:
            FinishPending();
            if (modifiers & ModAlt)
            {
                for (int i = 0; i < Doc()->LayerCount(); i++)
                {
                    if (Doc()->LayerAt(i).Visible != (i == control.Index))
                        Doc()->ShowLayer(i, i == control.Index);
                }
            }
            else
                Doc()->ShowLayer(control.Index, !Doc()->LayerAt(control.Index).Visible);
            Refresh();
            break;
        case Part::LayerInfo: m_Device->Menu(IDM_BLEND, control.Area); break;
        case Part::Option:
            switch ((Option)control.Index)
            {
                case Option::Size: m_Device->Menu(IDM_SIZE, control.Area); break;
                case Option::Opacity: m_Device->Menu(IDM_OPACITY, control.Area); break;
                case Option::Tolerance: m_Device->Menu(IDM_TOLERANCE, control.Area); break;
                case Option::ShapeKind:
                case Option::ShapeMode: m_Device->Menu(IDM_SHAPE, control.Area); break;
                case Option::Pressure: Command(CMD_PRESSURE); break;
                case Option::Connected: Command(CMD_CONTIGUOUS); break;
                case Option::Font: m_Device->Run(CMD_FONT); break;
                default: break;
            }
            break;
        case Part::Caption: break;
        default: break;
    }
}

void Studio::PointerDown(float x, float y, int button, int modifiers, float pressure)
{
    Control control = HitTest(x, y);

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
        if (control.Id == Part::LayerRow || control.Id == Part::LayerInfo || control.Id == Part::LayerEye)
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
        case Part::Caption:
            return;

        case Part::Menu:
            Activate(control, modifiers);
            return;

        case Part::Wheel:
        {
            float unit = control.Area.Width() / 160.0f;
            float dx = (x - control.Area.Left) / unit - 80, dy = (y - control.Area.Top) / unit - 80;
            m_Drag = fabsf(dx) <= 38 && fabsf(dy) <= 38 ? Drag::Square : Drag::Wheel;
            DragWheel(x, y);
            return;
        }

        case Part::SizeSlider:
        case Part::OpacitySlider:
            m_Drag = control.Id == Part::SizeSlider ? Drag::Size : Drag::Opacity;
            DragSlider(x);
            return;

        case Part::LayerRow:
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
    switch (m_Drag)
    {
        case Drag::None:
            if (m_Stroke.Active())
                ToolMove(x, y, modifiers, pressure);
            break;

        case Drag::Press:
            if (m_Press.Id == Part::LayerRow && fabsf(y - m_StartY) > S(6) && Doc()->LayerCount() > 1)
            {
                m_Drag = Drag::Row;
                m_DropRow = RowAt(y);
                m_Device->Invalidate(m_RowsBox);
            }
            break;

        case Drag::Row:
            m_DropRow = RowAt(y);
            m_Device->Invalidate(m_RowsBox);
            break;

        case Drag::Wheel:
        case Drag::Square:
            DragWheel(x, y);
            break;

        case Drag::Size:
        case Drag::Opacity:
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

        case Drag::Row:
        {
            int count = Doc()->LayerCount(), from = press.Index, slot = count - m_DropRow;
            m_Drag = Drag::None;
            m_DropRow = -1;
            Doc()->MoveLayer(from, slot > from ? slot - 1 : slot);
            Refresh();
            break;
        }

        case Drag::Wheel:
        case Drag::Square:
        case Drag::Size:
        case Drag::Opacity:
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
    SetHot(none);
}

void Studio::DoubleClick(float x, float y)
{
    Control control = HitTest(x, y);

    if (control.Id == Part::LayerRow)
    {
        int top = m_RowsBox.Top + (Doc()->LayerCount() - 1 - control.Index) * S(58) - m_RowScroll;
        PointerCancel();
        m_Device->EditLayerName(control.Index, MakeBox(m_RowsBox.Left + S(112), top + S(6), m_RowsBox.Right - S(4),
                                                       top + S(30)));
    }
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
        m_RowScroll -= Round(notches * S(58));
        Layout();
        m_Device->Invalidate(m_RowsBox);
        return;
    }
    if (control.Id == Part::SizeSlider || control.Id == Part::OpacitySlider)
    {
        Drag drag = m_Drag;
        const Settings &s = m_Settings;
        int slot = HasSize(CurrentTool()) ? Slot() : s.Preset;
        m_Drag = control.Id == Part::SizeSlider ? Drag::Size : Drag::Opacity;
        float part = m_Drag == Drag::Size ? powf((s.Size[slot] - 1) / 499, 1 / 2.7f) : s.Opacity[slot] / 100.0f;
        DragSlider(control.Area.Left + (part + notches * 0.02f) * control.Area.Width());
        m_Drag = drag;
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
        bool label = control.Id == Part::Option &&
                     (control.Index == (int)Option::Name || control.Index == (int)Option::Info);
        if (!label && !control.Area.Empty())
            break;
    }
    m_Focus = m_Controls[at].Id == Part::Canvas ? -1 : at;
    m_Device->Invalidate(MakeBox(0, 0, m_Width, m_Height));
}

void Studio::StepFocused(int direction)
{
    Control control = m_Controls[m_Focus];

    if (control.Id == Part::Wheel)
    {
        m_Hsv.H = fmodf(m_Hsv.H + direction * 5 + 360, 360.0f);
        if (m_Hsv.S == 0)
            m_Hsv.S = 1;
        if (m_Hsv.V == 0)
            m_Hsv.V = 1;
        m_Settings.Colors[0] = FromHsv(m_Hsv);
        m_Device->Invalidate(MakeBox(0, 0, m_Width, m_Height));
    }
    else if (control.Id == Part::SizeSlider || control.Id == Part::OpacitySlider)
        Wheel((control.Area.Left + control.Area.Right) / 2.0f, control.Area.Top + 1.0f, (float)direction, 0, false);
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
        else if (Doc() && Doc()->Deselect())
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
            StepFocused(code == KeyRight || code == KeyUp ? 1 : -1);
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
    if (code == KeyReturn && m_HasCrop)
    {
        ApplyCrop();
        SetTool(Tool::Move);
        return true;
    }
    if (code >= KeyLeft && code <= KeyDown && !(modifiers & (ModControl | ModAlt)))
    {
        int step = modifiers & ModShift ? 10 : 1;
        if (CurrentTool() != Tool::Move || !CanEditLayer() || !StartMove())
            return CurrentTool() == Tool::Move;
        m_From.X = m_From.Y = m_To.X = m_To.Y = 0;
        if (code == KeyLeft || code == KeyRight)
            m_To.X = (float)(code == KeyLeft ? -step : step);
        else
            m_To.Y = (float)(code == KeyUp ? -step : step);
        ApplyMove((int)m_To.X, (int)m_To.Y);
        EndMove((int)m_To.X, (int)m_To.Y);
        return true;
    }
    if (modifiers & (ModControl | ModAlt))
        return false;
    if (code == 'X')
        return Command(CMD_SWAP);
    for (int i = 0; ToolKeys[i]; i++)
    {
        if (ToolKeys[i] == code)
        {
            SetTool((Tool)i);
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
    if (!Doc() || index >= Doc()->LayerCount() || !Doc()->RenameLayer(index, name))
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
        return AddTab(Document::FromImage(image, L""), NULL, NULL) >= 0;
    FinishPending();
    if (image->Width > doc->Width() || image->Height > doc->Height())
        doc->ResizeCanvas(MakeBox(0, 0, Max(image->Width, doc->Width()), Max(image->Height, doc->Height())));
    Load(IDS_PASTED_LAYER, name, MaxName);
    good = doc->AddLayer(name, image);
    if (good)
        SetTool(Tool::Move);
    Refresh();
    if (!good)
        Say(IDS_NO_MEMORY);
    return good;
}

bool Studio::ResizeImage(int width, int height)
{
    bool good;

    FinishPending();
    good = Doc()->Resize(width, height);
    m_Tabs[m_Current]->Look.Fit = true;
    Refresh();
    return good;
}

bool Studio::ResizeCanvas(int width, int height, bool center)
{
    int left = center ? (Doc()->Width() - width) / 2 : 0, top = center ? (Doc()->Height() - height) / 2 : 0;
    bool good;

    FinishPending();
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
        *checked = doc && (int)doc->ActiveLayer().Mode == id - CMD_BLEND_FIRST;
    else if (id >= CMD_OPACITY_FIRST && id < CMD_OPACITY_FIRST + 10)
        *checked = m_Settings.Opacity[Slot()] == (id - CMD_OPACITY_FIRST + 1) * 10;
    else if (id >= CMD_LAYER_OPACITY_FIRST && id < CMD_LAYER_OPACITY_FIRST + 10)
        *checked = doc && (doc->ActiveLayer().Opacity * 100 + 127) / 255 == (id - CMD_LAYER_OPACITY_FIRST + 1) * 10;
    else if (id >= CMD_TOLERANCE_FIRST && id < CMD_TOLERANCE_FIRST + ToleranceCount)
        *checked = m_Settings.Tolerance == ToleranceChoices[id - CMD_TOLERANCE_FIRST];
    else if (id >= CMD_SIZE_FIRST && id < CMD_SIZE_FIRST + SizeCount)
        *checked = Round(m_Settings.Size[Slot()]) == SizeChoices[id - CMD_SIZE_FIRST];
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
        case CMD_LAYER_DELETE:
        case CMD_LAYER_FLATTEN: *enabled = doc && doc->LayerCount() > 1; break;
        case CMD_LAYER_MERGE:
        case CMD_LAYER_DOWN: *enabled = doc && doc->ActiveIndex() > 0; break;
        case CMD_LAYER_UP: *enabled = doc && doc->ActiveIndex() < doc->LayerCount() - 1; break;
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
    if (id == CMD_UNDO && m_Typing)
    {
        EndText(false);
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
    if (id == CMD_SWAP)
    {
        Pixel first = m_Settings.Colors[0];
        SetColor(0, m_Settings.Colors[1]);
        m_Settings.Colors[1] = first;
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
        case CMD_NEXT_TAB: SelectTab((m_Current + 1) % m_TabCount); return true;
        case CMD_PREVIOUS_TAB: SelectTab((m_Current + m_TabCount - 1) % m_TabCount); return true;
        default: break;
    }
    FinishPending();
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
        case CMD_INVERT: done = !CanEditLayer() || doc->InvertColors(); break;
        case CMD_GRAY: done = !CanEditLayer() || doc->Desaturate(); break;
        case CMD_CROP:
            if (m_HasCrop)
                ApplyCrop();
            else
            {
                doc->ResizeCanvas(MaskBounds(doc->Selection()));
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
            done = doc->DuplicateLayer(name);
            break;
        case CMD_LAYER_DELETE: done = doc->DeleteLayer(); break;
        case CMD_LAYER_MERGE: done = doc->MergeDown(); break;
        case CMD_LAYER_FLATTEN:
            Load(IDS_BACKGROUND_LAYER, name, MaxName);
            done = doc->Flatten(name);
            break;
        case CMD_LAYER_UP: done = doc->MoveLayer(doc->ActiveIndex(), doc->ActiveIndex() + 1); break;
        case CMD_LAYER_DOWN: done = doc->MoveLayer(doc->ActiveIndex(), doc->ActiveIndex() - 1); break;
        case CMD_LAYER_FLIP_H: done = doc->FlipLayer(true); break;
        case CMD_LAYER_FLIP_V: done = doc->FlipLayer(false); break;
        case CMD_LAYER_RENAME:
        {
            const Control *row = Find(Part::LayerRow, doc->ActiveIndex());
            if (row)
                DoubleClick(row->Area.Left + (float)S(150), row->Area.Top + 2.0f);
            return true;
        }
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

}
