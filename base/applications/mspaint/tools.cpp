/*
 * PROJECT:     LiberNT Paint
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Canvas tools
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "resource.h"
#include "studio.h"
#include "cutout.h"
#include "repair.h"

#include <wchar.h>

namespace Paint
{

static const float Pi = 3.14159265359f;

static bool IsStrokeTool(Tool tool)
{
    return tool == Tool::Brush || tool == Tool::Pencil || tool == Tool::Nib || tool == Tool::Eraser ||
           tool == Tool::Clone || tool == Tool::Heal || GroupOf(tool) == Tool::Blur;
}

static StrokeKind KindOf(Tool tool)
{
    switch (tool)
    {
        case Tool::Eraser: return StrokeKind::Erase;
        case Tool::Blur: return StrokeKind::Blur;
        case Tool::Smudge: return StrokeKind::Smudge;
        case Tool::Clone: return StrokeKind::Clone;
        case Tool::Heal: return StrokeKind::Heal;
        case Tool::Sharpen: return StrokeKind::Sharpen;
        case Tool::Dodge: return StrokeKind::Dodge;
        case Tool::Burn: return StrokeKind::Burn;
        case Tool::Sponge: return StrokeKind::Sponge;
        default: return StrokeKind::Paint;
    }
}

static Combine CombineFrom(int modifiers)
{
    if ((modifiers & (ModShift | ModAlt)) == (ModShift | ModAlt))
        return Combine::Intersect;
    return modifiers & ModShift ? Combine::Add : modifiers & ModAlt ? Combine::Subtract : Combine::Replace;
}

Box BoxFrom(Point a, Point b)
{
    return MakeBox((int)floorf(Min(a.X, b.X) + 0.5f), (int)floorf(Min(a.Y, b.Y) + 0.5f),
                   (int)floorf(Max(a.X, b.X) + 0.5f), (int)floorf(Max(a.Y, b.Y) + 0.5f));
}

static Point Square(Point from, Point to)
{
    float w = to.X - from.X, h = to.Y - from.Y, side = Max(fabsf(w), fabsf(h));
    Point p = { from.X + (w < 0 ? -side : side), from.Y + (h < 0 ? -side : side) };
    return p;
}

static Point Straight(Point from, Point to)
{
    float length = hypotf(to.X - from.X, to.Y - from.Y);
    float angle = floorf(atan2f(to.Y - from.Y, to.X - from.X) / (Pi / 12) + 0.5f) * (Pi / 12);
    Point p = { from.X + cosf(angle) * length, from.Y + sinf(angle) * length };
    return p;
}

bool Studio::CanEditLayer()
{
    if (Doc()->QuickMask() || (Doc()->Shown(Doc()->ActiveIndex()) && Doc()->CanEdit()))
        return true;
    Say(Doc()->CanEdit() ? IDS_LAYER_HIDDEN : Doc()->ActiveLayer().Group ? IDS_GROUP_ONLY : IDS_ADJUST_ONLY);
    return false;
}

Point Studio::Snap(Point at) const
{
    const Tab *tab = m_Tabs[m_Current];
    float dx, dy, length, t;
    Point p;

    if (!tab->HasRuler)
        return at;
    dx = tab->Ruler[1].X - tab->Ruler[0].X;
    dy = tab->Ruler[1].Y - tab->Ruler[0].Y;
    length = dx * dx + dy * dy;
    if (length < 1)
        return at;
    t = ((at.X - tab->Ruler[0].X) * dx + (at.Y - tab->Ruler[0].Y) * dy) / length;
    p.X = tab->Ruler[0].X + t * dx;
    p.Y = tab->Ruler[0].Y + t * dy;
    return p;
}

void Studio::PickAt(float x, float y, int which)
{
    Point at = ToDocument(x, y);
    int px = (int)floorf(at.X), py = (int)floorf(at.Y);

    if (!Doc()->Bounds().Contains(px, py))
        return;
    Pixel p = Unpremultiply(Doc()->Flat()->Row(py)[px]);
    if (AlphaOf(p))
        SetColor(which, p | 0xFF000000);
}

float Studio::GridStep() const
{
    float step = 10;

    for (bool five = true; step * m_Tabs[m_Current]->Look.Zoom < 16 * m_Scale && step < 10000; five = !five)
        step *= five ? 5 : 2;
    return step;
}

bool Studio::Pull(int axis, float *value, float *reach, bool edges) const
{
    const Tab *tab = m_Tabs[m_Current];
    int extent = axis ? tab->Doc->Height() : tab->Doc->Width();
    float start = *value, nearest = *value, lines[MaxGuides + 4];
    int count = 0;

    for (int i = 0; i < tab->GuideCount[axis]; i++)
        lines[count++] = (float)tab->Guides[axis][i];
    if (m_Settings.Grid)
        lines[count++] = floorf(start / GridStep() + 0.5f) * GridStep();
    for (int i = 0; edges && i < 3; i++)
        lines[count++] = extent * i / 2.0f;
    for (int i = 0; i < count; i++)
    {
        if (fabsf(lines[i] - start) < *reach)
        {
            *reach = fabsf(lines[i] - start);
            nearest = lines[i];
        }
    }
    *value = nearest;
    return nearest != start;
}

Point Studio::PullPoint(Point at) const
{
    float reach = 6 * m_Scale / m_Tabs[m_Current]->Look.Zoom, other = reach;

    if (m_Settings.Snap)
    {
        Pull(0, &at.X, &reach, false);
        Pull(1, &at.Y, &other, false);
    }
    return at;
}

void Studio::PullMove()
{
    bool edges = m_PullBox.Width() < Doc()->Width() || m_PullBox.Height() < Doc()->Height();

    if (!m_Settings.Snap || m_PullBox.Empty())
        return;
    for (int axis = 0; axis < 2; axis++)
    {
        float *to = axis ? &m_To.Y : &m_To.X, from = axis ? m_From.Y : m_From.X, moved = *to - from, best = moved;
        float low = (float)(axis ? m_PullBox.Top : m_PullBox.Left), high = (float)(axis ? m_PullBox.Bottom : m_PullBox.Right);
        float reach = 6 * m_Scale / m_Tabs[m_Current]->Look.Zoom;
        for (int i = 0; i < 3 && moved != 0; i++)
        {
            float edge = low + (high - low) * i / 2, place = edge + moved;
            if (Pull(axis, &place, &reach, edges))
                best = place - edge;
        }
        *to = from + best;
    }
}

bool Studio::AddGuide(int axis, int place)
{
    Tab *tab = m_Tabs[m_Current];

    for (int i = 0; i < tab->GuideCount[axis]; i++)
    {
        if (tab->Guides[axis][i] == place)
            return false;
    }
    if (tab->GuideCount[axis] == MaxGuides)
        return false;
    tab->Guides[axis][tab->GuideCount[axis]++] = place;
    return true;
}

int Studio::GuideAt(float x, float y, int *axis) const
{
    const Tab *tab = m_Tabs[m_Current];
    Point at = ToDocument(x, y);

    for (*axis = 0; *axis < 2; ++*axis)
    {
        for (int i = tab->GuideCount[*axis] - 1; i >= 0; i--)
        {
            if (fabsf(tab->Guides[*axis][i] - (*axis ? at.Y : at.X)) * tab->Look.Zoom <= 4 * m_Scale)
                return i;
        }
    }
    return -1;
}

void Studio::ToolDown(float x, float y, int modifiers, float pressure)
{
    static const Tip Tips[] = { Tip::Flat, Tip::Ink, Tip::Chalk, Tip::Air, Tip::Print };
    Tool tool = CurrentTool();
    Tab *tab = m_Tabs[m_Current];
    Point at = ToDocument(x, y);
    int px = (int)floorf(at.X), py = (int)floorf(at.Y);

    if (m_Transforming)
    {
        m_Handle = TransformHandle(x, y);
        m_From = m_To = at;
        memcpy(m_QuadStart, m_Quad, sizeof(m_Quad));
        m_Drag = Drag::Transform;
        return;
    }
    m_From = m_To = at;
    m_StrokeModifiers = modifiers;
    Name(ToolStep());
    if (IsStrokeTool(tool))
    {
        BrushStyle style;
        Point snapped = Snap(at);

        if (tool == Tool::Brush && (modifiers & ModAlt))
        {
            m_Drag = Drag::Pick;
            m_PickSlot = m_PickSlot & 1;
            PickAt(x, y, m_PickSlot);
            return;
        }
        if ((tool == Tool::Clone || tool == Tool::Heal) && (modifiers & ModAlt))
        {
            m_CloneFrom = at;
            m_HasClone = true;
            m_CloneAligned = false;
            InvalidateCanvas();
            return;
        }
        if (tool == Tool::Clone && !m_HasClone)
        {
            Say(IDS_CLONE_HINT);
            return;
        }
        if (!CanEditLayer())
            return;
        if (m_HasClone && !m_CloneAligned && (tool == Tool::Clone || tool == Tool::Heal))
        {
            m_CloneX = (int)floorf(m_CloneFrom.X) - px;
            m_CloneY = (int)floorf(m_CloneFrom.Y) - py;
            m_CloneAligned = true;
        }
        style.Shape = tool == Tool::Brush ? Tips[m_Settings.Preset] : tool == Tool::Pencil ? Tip::Pencil :
                      tool == Tool::Nib ? Tip::Nib : Tip::Round;
        style.Size = m_Settings.Size[Slot()];
        style.Opacity = (unsigned)(m_Settings.Opacity[Slot()] * 255 + 50) / 100;
        style.Pressure = m_Settings.Pressure;
        style.Color = m_Settings.Colors[m_PickSlot & 1];
        style.Hardness = m_Settings.Hardness;
        style.Smoothing = m_Settings.Smoothing;
        style.ShiftX = m_CloneX;
        style.ShiftY = m_CloneY;
        style.Mirror = m_Settings.Mirror;
        style.Print = m_Tip;
        style.FindSource = tool == Tool::Heal && !m_HasClone;
        m_SnapStroke = tab->HasRuler &&
                       hypotf(snapped.X - at.X, snapped.Y - at.Y) * tab->Look.Zoom < S(24) + RingRadius();
        if (m_SnapStroke)
            at = snapped;
        m_From = at;
        if (!m_Stroke.Begin(Doc(), style, KindOf(tool), at.X, at.Y, pressure))
            Say(IDS_NO_MEMORY);
        return;
    }
    switch (tool)
    {
        case Tool::Move:
            m_Handle = GuideAt(x, y, &m_GuideAxis);
            if (m_Handle >= 0)
            {
                m_GuideStart = tab->Guides[m_GuideAxis][m_Handle];
                m_Drag = Drag::Guide;
                break;
            }
            if (CanMoveGroup())
            {
                m_PullBox = Doc()->GroupBox();
                m_Drag = Drag::Group;
                break;
            }
            if (CanEditLayer() && StartMove((modifiers & ModAlt) != 0))
                m_Drag = Drag::Move;
            break;

        case Tool::SelectRect:
        case Tool::SelectEllipse:
        case Tool::SelectFree:
            if (Doc()->Selection() && !(modifiers & (ModShift | ModAlt)) && Doc()->Bounds().Contains(px, py) &&
                Doc()->Selection()->Row(py)[px] >= 128)
            {
                m_MoveMask = const_cast<Mask *>(Doc()->Selection())->AddRef();
                m_Drag = Drag::Outline;
                break;
            }
            if (tool != Tool::SelectFree)
            {
                m_From = m_To = PullPoint(at);
                m_Drag = Drag::Select;
                break;
            }
            m_Path.Clear();
            m_Path.Add(at);
            m_Drag = Drag::Lasso;
            break;

        case Tool::SelectMagnet:
            MagnetPress(at, modifiers);
            break;

        case Tool::SelectPolygon:
            if (m_Polygon && m_Path.Count() > 2)
            {
                Point first = ToScreen(m_Path[0].X, m_Path[0].Y);
                if (hypotf(first.X - x, first.Y - y) < S(8))
                {
                    ClosePolygon();
                    break;
                }
            }
            if (m_Polygon && (modifiers & ModShift))
                at = Straight(m_Path.Last(), at);
            at = PullPoint(at);
            if (!m_Polygon)
            {
                m_Path.Clear();
                m_MoveBox = MakeBox(modifiers, 0, 0, 0);
            }
            m_Polygon = m_Path.Add(at) || m_Polygon;
            m_To = at;
            InvalidateCanvas();
            break;

        case Tool::Gradient:
            if (CanEditLayer())
            {
                m_From = m_To = PullPoint(at);
                if (Doc()->BeginEdit())
                    m_Drag = Drag::Gradient;
                else
                    Say(IDS_NO_MEMORY);
            }
            break;

        case Tool::Crop:
            m_Handle = m_HasCrop ? CropHandle(x, y) : -1;
            m_CropStart = m_CropBox;
            if (m_Handle < 0)
                m_From = m_To = PullPoint(at);
            m_Drag = Drag::Crop;
            break;

        case Tool::Pick:
            m_Drag = Drag::Pick;
            PickAt(x, y, m_PickSlot & 1);
            break;

        case Tool::Fill:
        case Tool::Wand:
        {
            Mask *area;
            if (!Doc()->Bounds().Contains(px, py) || (tool == Tool::Fill && !CanEditLayer()))
                break;
            area = FloodMask(Doc()->Flat(), px, py, m_Settings.Tolerance, m_Settings.Connected);
            if (!area)
            {
                Say(IDS_NO_MEMORY);
                break;
            }
            if (tool == Tool::Wand)
            {
                if (!Doc()->Select(area, CombineFrom(modifiers)))
                    Say(IDS_NO_MEMORY);
            }
            else
            {
                Pixel color = ScalePixel(m_Settings.Colors[m_PickSlot & 1],
                                         (unsigned)(m_Settings.Opacity[Slot()] * 255 + 50) / 100);
                bool good = Doc()->Fill(color, area);
                area->Release();
                if (!good)
                    Say(IDS_NO_MEMORY);
            }
            Refresh();
            break;
        }

        case Tool::Shapes:
            m_MoveBox = MakeBox(0, 0, 0, 0);
            if (CanEditLayer())
            {
                m_From = m_To = PullPoint(at);
                if (Doc()->BeginEdit())
                    m_Drag = Drag::Shape;
                else
                    Say(IDS_NO_MEMORY);
            }
            break;

        case Tool::Text:
            if (m_Typing)
                EndText(true);
            else
                StartText(at, TextLayerAt(at));
            break;

        case Tool::Ruler:
            m_Handle = 1;
            if (tab->HasRuler)
            {
                for (int i = 0; i < 2; i++)
                {
                    Point p = ToScreen(tab->Ruler[i].X, tab->Ruler[i].Y);
                    if (hypotf(p.X - x, p.Y - y) < S(14))
                        m_Handle = i + 2;
                }
                Point close = Snap(at);
                if (m_Handle == 1 && hypotf(close.X - at.X, close.Y - at.Y) * tab->Look.Zoom < S(14))
                    m_Handle = 0;
            }
            if (m_Handle == 1)
                tab->Ruler[0] = tab->Ruler[1] = at;
            else if (m_Handle > 1)
                m_Handle -= 2;
            else
                m_Handle = 2;
            m_Drag = Drag::Ruler;
            break;

        case Tool::Zoom:
            ZoomStep(m_PickSlot || (modifiers & ModAlt) ? -1 : 1, x, y);
            break;

        default:
            break;
    }
}

void Studio::ToolMove(float x, float y, int modifiers, float pressure)
{
    Tab *tab = m_Tabs[m_Current];
    Point at = ToDocument(x, y);

    if (m_Stroke.Active())
    {
        if (m_SnapStroke)
            at = Snap(at);
        else if (modifiers & ModShift)
        {
            if (fabsf(at.X - m_From.X) > fabsf(at.Y - m_From.Y))
                at.Y = m_From.Y;
            else
                at.X = m_From.X;
        }
        Changed(m_Stroke.MoveTo(at.X, at.Y, pressure));
        return;
    }
    switch (m_Drag)
    {
        case Drag::Pick:
            PickAt(x, y, m_PickSlot & 1);
            break;

        case Drag::Select:
            at = PullPoint(at);
            m_To = (modifiers & ModShift) && !(m_StrokeModifiers & ModShift) ? Square(m_From, at) : at;
            Layout();
            m_Device->Invalidate(MakeBox(0, 0, m_Width, m_CanvasBox.Bottom));
            break;

        case Drag::Lasso:
            m_Path.Add(at);
            InvalidateCanvas();
            break;

        case Drag::Crop:
        {
            int dx = Round(at.X - m_From.X), dy = Round(at.Y - m_From.Y);
            Box box = m_CropStart;
            if (m_Handle < 0)
                box = BoxFrom(m_From, modifiers & ModShift ? Square(m_From, PullPoint(at)) : PullPoint(at));
            else if (m_Handle == 8)
            {
                dx = Clamp(dx, -box.Left, Doc()->Width() - box.Right);
                dy = Clamp(dy, -box.Top, Doc()->Height() - box.Bottom);
                box = Offset(box, dx, dy);
            }
            else
            {
                static const int8_t Sides[8][2] = { { -1, -1 }, { 0, -1 }, { 1, -1 }, { 1, 0 },
                                                    { 1, 1 },   { 0, 1 },  { -1, 1 }, { -1, 0 } };
                Point first = { (float)box.Left + dx, (float)box.Top + dy };
                Point last = { (float)box.Right + dx, (float)box.Bottom + dy };
                first = PullPoint(first);
                last = PullPoint(last);
                if (Sides[m_Handle][0] < 0)
                    box.Left = Min(Round(first.X), box.Right - 1);
                if (Sides[m_Handle][0] > 0)
                    box.Right = Max(Round(last.X), box.Left + 1);
                if (Sides[m_Handle][1] < 0)
                    box.Top = Min(Round(first.Y), box.Bottom - 1);
                if (Sides[m_Handle][1] > 0)
                    box.Bottom = Max(Round(last.Y), box.Top + 1);
            }
            m_CropBox = Intersect(box, Doc()->Bounds());
            m_HasCrop = !m_CropBox.Empty();
            Layout();
            m_Device->Invalidate(MakeBox(0, 0, m_Width, m_CanvasBox.Bottom));
            break;
        }

        case Drag::Move:
        case Drag::Group:
            m_To = at;
            if (modifiers & ModShift)
            {
                if (fabsf(at.X - m_From.X) > fabsf(at.Y - m_From.Y))
                    m_To.Y = m_From.Y;
                else
                    m_To.X = m_From.X;
            }
            PullMove();
            InvalidateCanvas();
            if (m_Drag == Drag::Move)
                ApplyMove(Round(m_To.X - m_From.X), Round(m_To.Y - m_From.Y));
            break;

        case Drag::Outline:
            m_To = at;
            InvalidateCanvas();
            break;

        case Drag::Guide:
            tab->Guides[m_GuideAxis][m_Handle] = Round(m_GuideAxis ? at.Y : at.X);
            InvalidateCanvas();
            break;

        case Drag::Gradient:
            m_To = at = PullPoint(at);
            DrawGradient(at, modifiers);
            break;

        case Drag::Transform:
            DragTransform(at, modifiers);
            break;

        case Drag::Shape:
            m_To = at = PullPoint(at);
            DrawShape(m_From, at, modifiers);
            break;

        case Drag::Ruler:
            if (m_Handle == 2)
            {
                for (int i = 0; i < 2; i++)
                {
                    tab->Ruler[i].X += at.X - m_To.X;
                    tab->Ruler[i].Y += at.Y - m_To.Y;
                }
            }
            else
                tab->Ruler[m_Handle] = modifiers & ModShift ? Straight(tab->Ruler[1 - m_Handle], at) : at;
            m_To = at;
            tab->HasRuler = true;
            Layout();
            m_Device->Invalidate(MakeBox(0, 0, m_Width, m_CanvasBox.Bottom));
            break;

        default:
            break;
    }
}

void Studio::ToolUp(float x, float y, int modifiers)
{
    Tab *tab = m_Tabs[m_Current];
    Drag drag = m_Drag;

    (void)x;
    (void)y;
    if (m_Stroke.Active())
    {
        Changed(m_Stroke.End());
        Refresh();
        if (m_Stroke.Failed())
            Say(IDS_NO_MEMORY);
        return;
    }
    m_Drag = Drag::None;
    switch (drag)
    {
        case Drag::Select:
        case Drag::Lasso:
            SelectShape(modifiers);
            m_Path.Clear();
            Refresh();
            break;

        case Drag::Move:
            EndMove(Round(m_To.X - m_From.X), Round(m_To.Y - m_From.Y));
            break;

        case Drag::Group:
            MoveGroup(Round(m_To.X - m_From.X), Round(m_To.Y - m_From.Y));
            break;

        case Drag::Guide:
        {
            int *guides = tab->Guides[m_GuideAxis], place = guides[m_Handle];
            if (place < 0 || place > (m_GuideAxis ? tab->Doc->Height() : tab->Doc->Width()))
                guides[m_Handle] = guides[--tab->GuideCount[m_GuideAxis]];
            InvalidateCanvas();
            break;
        }

        case Drag::Outline:
        {
            int dx = Round(m_To.X - m_From.X), dy = Round(m_To.Y - m_From.Y);
            Drop(m_MoveMask);
            if (dx || dy)
                MoveOutline(dx, dy);
            else
                Doc()->Deselect();
            Refresh();
            break;
        }

        case Drag::Shape:
        case Drag::Gradient:
        {
            bool good = Doc()->CommitEdit();
            Refresh();
            if (!good)
                Say(IDS_NO_MEMORY);
            break;
        }

        case Drag::Transform:
            Refresh();
            break;

        case Drag::Ruler:
            if (hypotf(tab->Ruler[1].X - tab->Ruler[0].X, tab->Ruler[1].Y - tab->Ruler[0].Y) < 2)
                tab->HasRuler = false;
            Refresh();
            break;

        default:
            break;
    }
}

void Studio::CancelTool()
{
    if (m_Stroke.Active())
        m_Stroke.Cancel();
    else if (m_Drag == Drag::Move)
        EndMove(0, 0);
    else if (m_Drag == Drag::Shape || m_Drag == Drag::Gradient)
        Doc()->CancelEdit();
    else if (m_Drag == Drag::Outline)
        Drop(m_MoveMask);
    else if (m_Drag == Drag::Transform)
    {
        memcpy(m_Quad, m_QuadStart, sizeof(m_Quad));
        DrawTransform(true);
    }
    else if (m_Drag == Drag::Number)
    {
        Drag drag = m_Drag;
        m_Drag = Drag::None;
        if (FieldOf(m_Press) < Field::LayerOpacity)
            PutField(FieldOf(m_Press), m_FieldFrom);
        else
            Doc()->TryLook(m_LookOld);
        m_Drag = drag;
    }
    else if (m_Drag == Drag::Crop)
        m_HasCrop = false;
    else if (m_Drag == Drag::Guide)
        m_Tabs[m_Current]->Guides[m_GuideAxis][m_Handle] = m_GuideStart;
    m_Path.Clear();
    m_Trail.Clear();
    m_Stops.Clear();
    m_Polygon = false;
    m_Drag = Drag::None;
    if (Doc())
        Refresh();
}

template <class F> static Mask *TracedMask(int width, int height, F trace)
{
    Image *image = Image::Create(width, height);
    Mask *mask = NULL;

    if (!image)
        return NULL;
    plutovg_surface_t *surface = plutovg_surface_create_for_data((unsigned char *)image->Data, width, height,
                                                                 width * 4);
    plutovg_canvas_t *canvas = plutovg_canvas_create(surface);
    trace(canvas);
    plutovg_canvas_set_rgba(canvas, 0, 0, 0, 1);
    plutovg_canvas_fill(canvas);
    plutovg_canvas_destroy(canvas);
    plutovg_surface_destroy(surface);
    mask = AlphaMask(image);
    image->Release();
    return mask;
}

void Studio::SelectShape(int modifiers)
{
    Document *doc = Doc();
    Mask *mask;
    Box box = Intersect(BoxFrom(m_From, m_To), doc->Bounds());
    bool lasso = m_Path.Count() > 0;
    Combine how = CombineFrom(m_StrokeModifiers);

    (void)modifiers;
    if (lasso ? m_Path.Count() < 3 : box.Empty())
    {
        if (how == Combine::Replace)
            doc->Deselect();
        return;
    }
    if (lasso)
        mask = TracedMask(doc->Width(), doc->Height(), [&](plutovg_canvas_t *canvas) {
            plutovg_canvas_move_to(canvas, m_Path[0].X, m_Path[0].Y);
            for (int i = 1; i < m_Path.Count(); i++)
                plutovg_canvas_line_to(canvas, m_Path[i].X, m_Path[i].Y);
            plutovg_canvas_close_path(canvas);
        });
    else if (CurrentTool() == Tool::SelectEllipse)
    {
        Box whole = BoxFrom(m_From, m_To);
        mask = TracedMask(doc->Width(), doc->Height(), [&](plutovg_canvas_t *canvas) {
            plutovg_canvas_ellipse(canvas, (whole.Left + whole.Right) / 2.0f, (whole.Top + whole.Bottom) / 2.0f,
                                   whole.Width() / 2.0f, whole.Height() / 2.0f);
        });
    }
    else
    {
        mask = Mask::Create(doc->Width(), doc->Height());
        for (int y = box.Top; mask && y < box.Bottom; y++)
            memset(mask->Row(y) + box.Left, 255, (size_t)box.Width());
    }
    if (!doc->Select(mask, how))
        Say(IDS_NO_MEMORY);
}

bool Studio::SelectSubject(bool cover)
{
    Document *doc = Doc();
    Mask *mask = SubjectMask(cover ? doc->ActiveLayer().Pixels : doc->Flat(), doc->Selection());

    if (!mask)
        return false;
    if (MaskBounds(mask).Empty())
    {
        mask->Release();
        Say(IDS_NO_SUBJECT);
        return true;
    }
    return cover ? doc->CoverWith(mask) : doc->Select(mask, Combine::Replace);
}

bool Studio::SmartFill()
{
    Document *doc = Doc();
    Image *work = doc->BeginEdit();
    Box box;
    bool good;

    if (!work)
        return false;
    good = Repair(work, doc->Selection(), &box);
    if (!good || box.Empty())
    {
        doc->CancelEdit();
        if (good)
            Say(IDS_NO_SURROUNDINGS);
        return good;
    }
    for (int y = box.Top; doc->Locked() && y < box.Bottom; y++)
    {
        for (int x = box.Left; x < box.Right; x++)
            work->Row(y)[x] = Atop(work->Row(y)[x], doc->Before()->Row(y)[x]);
    }
    doc->Edited(box);
    return doc->CommitEdit();
}

void Studio::MagnetStop(int count)
{
    if (count > 0 && !m_Path.Append(m_Trail.Data(), count))
        return;
    m_Stops.Add(m_Path.Count());
    m_Wire.Begin(Doc()->Flat(), Round(m_Path.Last().X), Round(m_Path.Last().Y));
}

void Studio::MagnetMove(Point at, bool snap)
{
    if (snap)
        at = EdgeNear(Doc()->Flat(), at, Clamp(10 * m_Scale / m_Tabs[m_Current]->Look.Zoom, 1.0f, 32.0f));
    at.X = Clamp(floorf(at.X + 0.5f), 0.0f, (float)Doc()->Width());
    at.Y = Clamp(floorf(at.Y + 0.5f), 0.0f, (float)Doc()->Height());
    m_To = at;
    while (!m_Wire.Covers((int)at.X, (int)at.Y))
    {
        Point edge = m_Wire.Reach(at);
        if (!m_Wire.Trace((int)edge.X, (int)edge.Y, &m_Trail) || !m_Trail.Count())
            return;
        MagnetStop(m_Trail.Count());
    }
    m_Wire.Trace((int)at.X, (int)at.Y, &m_Trail);
    if (m_Trail.Count() > WireReach)
    {
        MagnetStop(m_Trail.Count() / 2);
        m_Wire.Trace((int)at.X, (int)at.Y, &m_Trail);
    }
}

void Studio::MagnetPress(Point at, int modifiers)
{
    if (!m_Polygon)
    {
        m_Path.Clear();
        m_Trail.Clear();
        m_Stops.Clear();
        at = EdgeNear(Doc()->Flat(), at, Clamp(10 * m_Scale / m_Tabs[m_Current]->Look.Zoom, 1.0f, 32.0f));
        m_MoveBox = MakeBox(modifiers, 0, 0, 0);
        m_To = at;
        m_Polygon = m_Path.Add(at);
        if (m_Polygon)
            MagnetStop(0);
    }
    else
    {
        Point first = ToScreen(m_Path[0].X, m_Path[0].Y), here = ToScreen(at.X, at.Y);
        if (m_Stops.Count() > 1 && hypotf(first.X - here.X, first.Y - here.Y) < S(8))
        {
            ClosePolygon();
            return;
        }
        MagnetMove(at, true);
        if (m_Trail.Count())
            MagnetStop(m_Trail.Count());
        m_Trail.Clear();
    }
    InvalidateCanvas();
}

void Studio::MagnetBack()
{
    m_Stops.Remove(m_Stops.Count() - 1);
    m_Path.Resize(m_Stops.Last());
    m_Wire.Begin(Doc()->Flat(), Round(m_Path.Last().X), Round(m_Path.Last().Y));
    MagnetMove(m_To, false);
}

void Studio::ClosePolygon()
{
    if (m_Stops.Count())
    {
        MagnetMove(m_Path[0], false);
        m_Path.Append(m_Trail.Data(), m_Trail.Count());
        m_Trail.Clear();
        m_Stops.Clear();
    }
    m_Polygon = false;
    m_StrokeModifiers = m_MoveBox.Left;
    Name(ToolStep());
    SelectShape(m_StrokeModifiers);
    m_Path.Clear();
    Refresh();
}

void Studio::MoveOutline(int dx, int dy)
{
    Mask *moved = CroppedMask(Doc()->Selection(), Offset(Doc()->Bounds(), -dx, -dy));

    if (!Doc()->Select(moved, Combine::Replace))
        Say(IDS_NO_MEMORY);
    Refresh();
}

static void TracePolygon(plutovg_canvas_t *canvas, const float (*points)[2], int count, const Box &box)
{
    for (int i = 0; i < count; i++)
    {
        float x = box.Left + points[i][0] * box.Width(), y = box.Top + points[i][1] * box.Height();
        if (i)
            plutovg_canvas_line_to(canvas, x, y);
        else
            plutovg_canvas_move_to(canvas, x, y);
    }
    plutovg_canvas_close_path(canvas);
}

static void TraceShape(plutovg_canvas_t *canvas, Shape shape, Point from, Point to, float width)
{
    static const float Triangle[][2] = { { 0.5f, 0 }, { 1, 1 }, { 0, 1 } };
    static const float Diamond[][2] = { { 0.5f, 0 }, { 1, 0.5f }, { 0.5f, 1 }, { 0, 0.5f } };
    static const float Hexagon[][2] = { { 0.25f, 0 }, { 0.75f, 0 }, { 1, 0.5f }, { 0.75f, 1 }, { 0.25f, 1 },
                                        { 0, 0.5f } };
    static const float Star[][2] = { { 0.5f, 0 },         { 0.6176f, 0.3820f }, { 1, 0.3820f },
                                     { 0.6902f, 0.6180f }, { 0.8090f, 1 },       { 0.5f, 0.7639f },
                                     { 0.1910f, 1 },       { 0.3098f, 0.6180f }, { 0, 0.3820f },
                                     { 0.3824f, 0.3820f } };
    Box box = BoxFrom(from, to);

    switch (shape)
    {
        case Shape::Line:
        case Shape::Arrow:
        {
            float angle = atan2f(to.Y - from.Y, to.X - from.X), head = Max(width * 3.2f, 8.0f);
            plutovg_canvas_move_to(canvas, from.X, from.Y);
            plutovg_canvas_line_to(canvas, to.X, to.Y);
            if (shape == Shape::Arrow)
            {
                plutovg_canvas_move_to(canvas, to.X - cosf(angle - 0.55f) * head, to.Y - sinf(angle - 0.55f) * head);
                plutovg_canvas_line_to(canvas, to.X, to.Y);
                plutovg_canvas_line_to(canvas, to.X - cosf(angle + 0.55f) * head, to.Y - sinf(angle + 0.55f) * head);
            }
            break;
        }
        case Shape::Rectangle:
            plutovg_canvas_rect(canvas, (float)box.Left, (float)box.Top, (float)box.Width(), (float)box.Height());
            break;
        case Shape::Rounded:
        {
            float radius = Min(box.Width(), box.Height()) * 0.18f;
            plutovg_canvas_round_rect(canvas, (float)box.Left, (float)box.Top, (float)box.Width(),
                                      (float)box.Height(), radius, radius);
            break;
        }
        case Shape::Ellipse:
            plutovg_canvas_ellipse(canvas, (box.Left + box.Right) / 2.0f, (box.Top + box.Bottom) / 2.0f,
                                   box.Width() / 2.0f, box.Height() / 2.0f);
            break;
        case Shape::Triangle: TracePolygon(canvas, Triangle, 3, box); break;
        case Shape::Diamond: TracePolygon(canvas, Diamond, 4, box); break;
        case Shape::Hexagon: TracePolygon(canvas, Hexagon, 6, box); break;
        default: TracePolygon(canvas, Star, 10, box); break;
    }
}

static void Stamp(Document *doc, const Image *scratch, const Box &at, unsigned opacity, bool whole = false)
{
    Image *pixels = doc->Work();
    const Mask *mask = whole ? NULL : doc->Selection();
    Box box = Intersect(at, doc->Bounds());

    for (int y = box.Top; y < box.Bottom; y++)
    {
        const Pixel *from = scratch->Row(y - at.Top);
        Pixel *row = pixels->Row(y);
        for (int x = box.Left; x < box.Right; x++)
        {
            unsigned amount = mask ? Mul255(opacity, mask->Row(y)[x]) : opacity;
            Pixel top = ScalePixel(from[x - at.Left], amount);
            row[x] = doc->Locked() ? Atop(top, row[x]) : Over(top, row[x]);
        }
    }
    doc->Edited(box);
}

void Studio::DrawShape(Point from, Point to, int modifiers)
{
    Shape shape = (Shape)m_Settings.CurrentShape;
    bool line = shape == Shape::Line || shape == Shape::Arrow;
    ShapeMode mode = line ? ShapeMode::Outline : (ShapeMode)m_Settings.CurrentShapeMode;
    float width = m_Settings.Size[Slot()];
    int margin;
    Box box;
    Image *scratch;

    if (modifiers & ModShift)
        to = line ? Straight(from, to) : Square(from, to);
    margin = (int)ceilf(width * (shape == Shape::Arrow ? 4.0f : shape == Shape::Star || shape == Shape::Triangle ? 2.5f :
                                 1.0f)) + 10;
    box = Intersect(Inflate(BoxFrom(from, to), margin), Doc()->Bounds());
    Doc()->ResetEdit();
    if (box.Empty() || !(scratch = Image::Create(box.Width(), box.Height())))
    {
        Changed(Doc()->Bounds());
        return;
    }
    plutovg_surface_t *surface = plutovg_surface_create_for_data((unsigned char *)scratch->Data, scratch->Width,
                                                                 scratch->Height, scratch->Width * 4);
    plutovg_canvas_t *canvas = plutovg_canvas_create(surface);
    Pixel stroke = m_Settings.Colors[m_PickSlot & 1], fill = m_Settings.Colors[mode == ShapeMode::Both ?
                                                                             1 - (m_PickSlot & 1) : m_PickSlot & 1];
    plutovg_canvas_translate(canvas, (float)-box.Left, (float)-box.Top);
    plutovg_canvas_set_line_width(canvas, width);
    plutovg_canvas_set_line_join(canvas, PLUTOVG_LINE_JOIN_MITER);
    plutovg_canvas_set_line_cap(canvas, line ? PLUTOVG_LINE_CAP_ROUND : PLUTOVG_LINE_CAP_BUTT);
    if (shape == Shape::Arrow)
        plutovg_canvas_set_line_join(canvas, PLUTOVG_LINE_JOIN_ROUND);
    TraceShape(canvas, shape, from, to, width);
    if (mode != ShapeMode::Outline)
    {
        plutovg_canvas_set_rgba(canvas, RedOf(fill) / 255.0f, GreenOf(fill) / 255.0f, BlueOf(fill) / 255.0f, 1);
        plutovg_canvas_fill_preserve(canvas);
    }
    if (mode != ShapeMode::Filled)
    {
        plutovg_canvas_set_rgba(canvas, RedOf(stroke) / 255.0f, GreenOf(stroke) / 255.0f, BlueOf(stroke) / 255.0f, 1);
        plutovg_canvas_stroke(canvas);
    }
    plutovg_canvas_destroy(canvas);
    plutovg_surface_destroy(surface);
    Stamp(Doc(), scratch, box, (unsigned)(m_Settings.Opacity[Slot()] * 255 + 50) / 100);
    scratch->Release();
    Changed(Unite(box, m_MoveBox));
    m_MoveBox = box;
}

void Studio::DrawGradient(Point to, int modifiers)
{
    Document *doc = Doc();
    unsigned opacity = (unsigned)(m_Settings.Opacity[Slot()] * 255 + 50) / 100;
    int first = m_PickSlot & 1;
    Pixel from = ScalePixel(m_Settings.Colors[first], opacity);
    Pixel last = m_Settings.GradientFade ? 0 : ScalePixel(m_Settings.Colors[1 - first], opacity);

    if (modifiers & ModShift)
        to = Straight(m_From, to);
    doc->ResetEdit();
    if (hypotf(to.X - m_From.X, to.Y - m_From.Y) >= 1)
    {
        PaintGradient(doc->Before(), doc->Work(), doc->Selection(), m_From, to, (Gradient)m_Settings.CurrentGradient,
                      from, last, doc->Locked());
        doc->Edited(doc->Selection() ? MaskBounds(doc->Selection()) : doc->Bounds());
    }
    Changed(doc->Bounds());
    InvalidateCanvas();
}

bool Studio::CanMoveGroup() const
{
    return Doc()->ActiveLayer().Group && Doc()->Shown(Doc()->ActiveIndex()) && !Doc()->QuickMask() &&
           !Doc()->Selection();
}

void Studio::MoveGroup(int dx, int dy)
{
    Name(IDS_TOOL_MOVE);
    if (!Doc()->MoveGroup(dx, dy))
        Say(IDS_NO_MEMORY);
    Refresh();
}

bool Studio::StartMove(bool copy)
{
    const Mask *mask = Doc()->Selection();

    m_LiftedBox = mask ? MaskBounds(mask) : Doc()->Bounds();
    m_Lifted = Doc()->BeginEdit() ? Doc()->CopySelection(false) : NULL;
    if (!m_Lifted)
    {
        Doc()->CancelEdit();
        Say(IDS_NO_MEMORY);
        return false;
    }
    m_MoveMask = mask ? const_cast<Mask *>(mask)->AddRef() : NULL;
    m_MoveBox = m_LiftedBox;
    m_PullBox = Offset(ImageBounds(m_Lifted), m_LiftedBox.Left, m_LiftedBox.Top);
    m_MoveCopy = copy;
    return true;
}

static void Cut(Document *doc, const Box &box, const Mask *mask)
{
    for (int y = box.Top; y < box.Bottom; y++)
    {
        Pixel *row = doc->Work()->Row(y);
        for (int x = box.Left; x < box.Right; x++)
            row[x] = mask ? ScalePixel(row[x], 255 - mask->Row(y)[x]) : 0;
    }
}

static void Lay(Document *doc, const Image *image, const Box &at)
{
    Box box = Intersect(at, doc->Bounds());

    for (int y = box.Top; y < box.Bottom; y++)
    {
        Pixel *row = doc->Work()->Row(y);
        const Pixel *from = image->Row(y - at.Top);
        for (int x = box.Left; x < box.Right; x++)
            row[x] = Over(from[x - at.Left], row[x]);
    }
}

void Studio::ApplyMove(int dx, int dy)
{
    Document *doc = Doc();
    Box to = Offset(m_LiftedBox, dx, dy), box = Intersect(to, doc->Bounds());

    if (box.Empty())
        box = MakeBox(0, 0, 0, 0);
    doc->ResetEdit();
    if (!m_MoveCopy)
        Cut(doc, m_LiftedBox, m_MoveMask);
    Lay(doc, m_Lifted, to);
    doc->Edited(Unite(m_LiftedBox, box), true);
    Changed(Unite(m_LiftedBox, Unite(box, m_MoveBox)));
    m_MoveBox = box;
}

void Studio::EndMove(int dx, int dy)
{
    Mask *moved = NULL;
    bool good = true;

    Name(IDS_TOOL_MOVE);
    if (dx || dy)
    {
        if (m_MoveMask)
            moved = CroppedMask(m_MoveMask, Offset(Doc()->Bounds(), -dx, -dy));
        good = moved || !m_MoveMask;
        if (good)
        {
            const Wording *words = m_MoveMask || m_MoveCopy ? NULL : Doc()->ActiveLayer().Words;
            good = Doc()->CommitMove(moved, words ? words->Moved(dx, dy) : NULL);
        }
        else
            Doc()->CancelEdit();
    }
    else
        Doc()->CancelEdit();
    Drop(m_Lifted);
    Drop(m_MoveMask);
    m_MoveBox = MakeBox(0, 0, 0, 0);
    m_Drag = Drag::None;
    Refresh();
    if (!good)
        Say(IDS_NO_MEMORY);
}

void Studio::StartTransform()
{
    Document *doc = Doc();
    const Mask *mask = doc->Selection();
    Image *whole;

    if (!CanEditLayer())
        return;
    whole = doc->BeginEdit() ? doc->CopySelection(false) : NULL;
    if (!whole)
    {
        doc->CancelEdit();
        Say(IDS_NO_MEMORY);
        return;
    }
    m_LiftedBox = mask ? MaskBounds(mask) : doc->Bounds();
    Box used = ImageBounds(whole);
    m_Lifted = used.Empty() ? NULL : Cropped(whole, used);
    whole->Release();
    if (!m_Lifted)
    {
        doc->CancelEdit();
        Say(used.Empty() ? IDS_LAYER_EMPTY : IDS_NO_MEMORY);
        return;
    }
    m_LiftedBox = Offset(used, m_LiftedBox.Left, m_LiftedBox.Top);
    m_MoveMask = mask ? const_cast<Mask *>(mask)->AddRef() : NULL;
    m_MoveBox = m_LiftedBox;
    for (int i = 0; i < 4; i++)
    {
        m_Quad[i].X = (float)(i == 1 || i == 2 ? m_LiftedBox.Right : m_LiftedBox.Left);
        m_Quad[i].Y = (float)(i >= 2 ? m_LiftedBox.Bottom : m_LiftedBox.Top);
    }
    m_Transforming = true;
    Layout();
    m_Device->Invalidate(MakeBox(0, 0, m_Width, m_Height));
}

static Box QuadBox(const Point quad[4])
{
    float left = quad[0].X, right = left, top = quad[0].Y, bottom = top;

    for (int i = 1; i < 4; i++)
    {
        left = Min(left, quad[i].X);
        right = Max(right, quad[i].X);
        top = Min(top, quad[i].Y);
        bottom = Max(bottom, quad[i].Y);
    }
    return MakeBox((int)floorf(Clamp(left, -1e6f, 1e6f)) - 1, (int)floorf(Clamp(top, -1e6f, 1e6f)) - 1,
                   (int)ceilf(Clamp(right, -1e6f, 1e6f)) + 1, (int)ceilf(Clamp(bottom, -1e6f, 1e6f)) + 1);
}

bool Studio::DrawTransform(bool fast)
{
    Document *doc = Doc();
    Box box = Intersect(QuadBox(m_Quad), doc->Bounds());
    Image *image = NULL;

    doc->ResetEdit();
    if (box.Empty())
        box = MakeBox(0, 0, 0, 0);
    else if (!(image = Warped(m_Lifted, m_Quad, box, fast)))
    {
        Changed(Unite(m_LiftedBox, m_MoveBox));
        return false;
    }
    Cut(doc, m_LiftedBox, m_MoveMask);
    if (image)
        Lay(doc, image, box);
    Drop(image);
    doc->Edited(Unite(m_LiftedBox, box), true);
    Changed(Unite(m_LiftedBox, Unite(box, m_MoveBox)));
    m_MoveBox = box;
    Layout();
    m_Device->Invalidate(MakeBox(0, 0, m_Width, m_CanvasBox.Bottom));
    return true;
}

int Studio::TransformHandle(float x, float y) const
{
    Point p[4];
    bool inside = false;

    for (int i = 0; i < 4; i++)
        p[i] = ToScreen(m_Quad[i].X, m_Quad[i].Y);
    for (int i = 0; i < 8; i++)
    {
        const Point &a = p[i / 2], &c = p[(i / 2 + (i & 1)) & 3];
        if (hypotf((a.X + c.X) / 2 - x, (a.Y + c.Y) / 2 - y) <= S(9))
            return i;
    }
    for (int i = 0, k = 3; i < 4; k = i++)
    {
        if ((p[i].Y > y) != (p[k].Y > y) && x < (p[k].X - p[i].X) * (y - p[i].Y) / (p[k].Y - p[i].Y) + p[i].X)
            inside = !inside;
    }
    return inside ? 8 : 9;
}

void Studio::DragTransform(Point at, int modifiers)
{
    const Point *q = m_QuadStart;
    Point next[4], center = { (q[0].X + q[1].X + q[2].X + q[3].X) / 4, (q[0].Y + q[1].Y + q[2].Y + q[3].Y) / 4 };
    float dx = at.X - m_From.X, dy = at.Y - m_From.Y;

    memcpy(next, q, sizeof(next));
    if (m_Handle == 8)
    {
        if (modifiers & ModShift)
        {
            if (fabsf(dx) > fabsf(dy))
                dy = 0;
            else
                dx = 0;
        }
        for (int i = 0; i < 4; i++)
        {
            next[i].X += (float)Round(dx);
            next[i].Y += (float)Round(dy);
        }
    }
    else if (m_Handle == 9)
    {
        float turn = atan2f(at.Y - center.Y, at.X - center.X) - atan2f(m_From.Y - center.Y, m_From.X - center.X);
        if (modifiers & ModShift)
            turn = floorf(turn / (Pi / 12) + 0.5f) * (Pi / 12);
        for (int i = 0; i < 4; i++)
        {
            float x = q[i].X - center.X, y = q[i].Y - center.Y;
            next[i].X = center.X + x * cosf(turn) - y * sinf(turn);
            next[i].Y = center.Y + x * sinf(turn) + y * cosf(turn);
        }
    }
    else if (modifiers & ModControl)
    {
        next[m_Handle / 2].X += dx;
        next[m_Handle / 2].Y += dy;
        if (m_Handle & 1)
        {
            next[(m_Handle / 2 + 1) & 3].X += dx;
            next[(m_Handle / 2 + 1) & 3].Y += dy;
        }
    }
    else
    {
        int corner = m_Handle / 2, other = (corner + (m_Handle & 1)) & 3;
        Point hold = { (q[corner].X + q[other].X) / 2, (q[corner].Y + q[other].Y) / 2 };
        Point anchor = { (q[(corner + 2) & 3].X + q[(other + 2) & 3].X) / 2,
                         (q[(corner + 2) & 3].Y + q[(other + 2) & 3].Y) / 2 };
        float ax = q[1].X - q[0].X, ay = q[1].Y - q[0].Y, bx = q[3].X - q[0].X, by = q[3].Y - q[0].Y;
        float area = ax * by - ay * bx, hx, hy, tx, ty, sx, sy;
        if (modifiers & ModAlt)
            anchor = center;
        if (fabsf(area) < 1e-3f)
            return;
        hx = hold.X - anchor.X;
        hy = hold.Y - anchor.Y;
        tx = hx + dx;
        ty = hy + dy;
        if (!(m_Handle & 1) && !(modifiers & ModShift))
            sx = sy = (tx * hx + ty * hy) / Max(1e-3f, hx * hx + hy * hy);
        else
        {
            float u = (hx * by - hy * bx) / area, v = (ax * hy - ay * hx) / area;
            float s = (tx * by - ty * bx) / area, t = (ax * ty - ay * tx) / area;
            sx = fabsf(u) > 1e-4f ? s / u : 1;
            sy = fabsf(v) > 1e-4f ? t / v : 1;
        }
        for (int i = 0; i < 4; i++)
        {
            float x = q[i].X - anchor.X, y = q[i].Y - anchor.Y;
            float u = (x * by - y * bx) / area * sx, v = (ax * y - ay * x) / area * sy;
            next[i].X = anchor.X + ax * u + bx * v;
            next[i].Y = anchor.Y + ay * u + by * v;
        }
    }
    m_To = at;
    if (!SolidQuad(next))
        return;
    memcpy(m_Quad, next, sizeof(next));
    DrawTransform(true);
}

void Studio::EndTransform(bool keep)
{
    Document *doc = Doc();
    bool same = true, good = true;
    Mask *moved = NULL;

    if (!m_Transforming)
        return;
    Name(IDS_TRANSFORM);
    m_Transforming = false;
    for (int i = 0; i < 4; i++)
        same = same && m_Quad[i].X == (i == 1 || i == 2 ? m_LiftedBox.Right : m_LiftedBox.Left) &&
               m_Quad[i].Y == (i >= 2 ? m_LiftedBox.Bottom : m_LiftedBox.Top);
    if (keep && !same)
    {
        if (m_MoveMask)
        {
            Mask *part = CroppedMask(m_MoveMask, m_LiftedBox);
            moved = part ? WarpedMask(part, m_Quad, doc->Bounds()) : NULL;
            Drop(part);
            good = moved != NULL;
        }
        if (good)
        {
            good = DrawTransform(false);
            if (good)
                good = doc->CommitMove(moved);
            else
                Drop(moved);
        }
    }
    doc->CancelEdit();
    Drop(m_Lifted);
    Drop(m_MoveMask);
    m_MoveBox = MakeBox(0, 0, 0, 0);
    Refresh();
    if (!good)
        Say(IDS_NO_MEMORY);
}

int Studio::CropHandle(float x, float y) const
{
    static const float Places[8][2] = { { 0, 0 }, { 0.5f, 0 }, { 1, 0 }, { 1, 0.5f }, { 1, 1 }, { 0.5f, 1 }, { 0, 1 },
                                        { 0, 0.5f } };
    Point at = ToDocument(x, y);

    for (int i = 0; i < 8; i++)
    {
        Point p = ToScreen(m_CropBox.Left + Places[i][0] * m_CropBox.Width(),
                           m_CropBox.Top + Places[i][1] * m_CropBox.Height());
        if (fabsf(p.X - x) <= S(9) && fabsf(p.Y - y) <= S(9))
            return i;
    }
    return m_CropBox.Contains((int)floorf(at.X), (int)floorf(at.Y)) ? 8 : -1;
}

void Studio::ApplyCrop()
{
    if (!m_HasCrop)
        return;
    m_HasCrop = false;
    Name(IDS_TOOL_CROP);
    bool whole = m_CropBox.Width() == Doc()->Width() && m_CropBox.Height() == Doc()->Height();
    bool good = whole || Doc()->ResizeCanvas(m_CropBox);
    if (good && !whole)
        m_Tabs[m_Current]->Look.Fit = true;
    Refresh();
    if (!good)
        Say(IDS_NO_MEMORY);
}

int Studio::TextLayerAt(Point at) const
{
    for (int i = Doc()->LayerCount() - 1; i >= 0 && !Doc()->QuickMask(); i--)
    {
        const Layer &layer = Doc()->LayerAt(i);
        if (layer.Words && !layer.Locked && Doc()->Shown(i) &&
            Inflate(ImageBounds(layer.Pixels), 4).Contains((int)floorf(at.X), (int)floorf(at.Y)))
            return i;
    }
    return -1;
}

void Studio::OpenText(int index)
{
    if (Doc()->LayerAt(index).Locked || !Doc()->Shown(index))
        return;
    SetTool(Tool::Text);
    StartText(Point(), index);
}

void Studio::StartText(Point at, int index)
{
    Document *doc = Doc();
    int parent = doc->ParentOf(doc->ActiveIndex());

    m_TextLayer = !doc->QuickMask();
    m_TextFresh = false;
    m_TypedCount = 0;
    if (index >= 0)
    {
        const Wording *words = doc->LayerAt(index).Words;
        doc->Activate(index);
        SetFont(words->Font, words->Size, words->Weight, words->Italic, words->Underline);
        SetColor(0, words->Color);
        m_Settings.Opacity[Slot()] = words->Opacity;
        memcpy(m_Typed, words->Text, (size_t)words->Count * sizeof(wchar_t));
        m_TypedCount = words->Count;
        at.X = words->X;
        at.Y = words->Y;
    }
    else if (m_TextLayer)
    {
        wchar_t name[MaxName];
        if (parent >= 0 && !doc->Shown(parent))
        {
            Say(IDS_LAYER_HIDDEN);
            return;
        }
        if (doc->LayerCount() == MaxLayers)
        {
            Say(IDS_TOO_MANY_LAYERS);
            return;
        }
        NextLayerName(name, MaxName);
        m_TextFresh = doc->AddLayer(name, NULL);
    }
    doc->TargetCover(false);
    if ((m_TextLayer && index < 0 && !m_TextFresh) || !doc->BeginEdit())
    {
        if (m_TextFresh && doc->Undo())
            doc->DropRedo();
        Say(IDS_NO_MEMORY);
        return;
    }
    m_Typing = true;
    m_CaretOn = true;
    m_CaretAt = m_TypedCount;
    m_TextAt = at;
    m_TextBox = m_TextOld = index >= 0 ? ImageBounds(doc->Before()) : MakeBox(0, 0, 0, 0);
    Refresh();
}

void Studio::DrawTyped()
{
    Paint::Face face = { m_Settings.FontName, m_Settings.FontSize, m_Settings.FontWeight, m_Settings.FontItalic,
                         m_Settings.FontUnderline };
    int line = m_Device->LineHeight(face), row = 0, start = 0;
    Box all = { 0, 0, 0, 0 };
    Pixel color = m_Settings.Colors[0];
    unsigned opacity = (unsigned)(m_Settings.Opacity[Slot()] * 255 + 50) / 100;

    Doc()->ResetEdit();
    if (!m_TextOld.Empty())
    {
        Cut(Doc(), m_TextOld, NULL);
        Doc()->Edited(m_TextOld, true);
    }
    for (int i = 0; i <= m_TypedCount; i++)
    {
        if (i < m_TypedCount && m_Typed[i] != '\n')
            continue;
        Mask *mask = i > start ? m_Device->TextMask(m_Typed + start, i - start, face, 2 * line) : NULL;
        if (mask)
        {
            Image *scratch = Image::Create(mask->Width, mask->Height);
            int left = Round(m_TextAt.X) - 2 * line, top = Round(m_TextAt.Y) + row * line;
            Box box = MakeBox(left, top, left + mask->Width, top + mask->Height);
            for (size_t k = 0; scratch && k < mask->Bytes(); k++)
                scratch->Data[k] = ScalePixel(color, mask->Data[k]);
            if (scratch)
                Stamp(Doc(), scratch, box, opacity, m_TextLayer);
            all = Unite(all, box);
            Drop(scratch);
            mask->Release();
        }
        start = i + 1;
        row++;
    }
    Changed(Unite(all, m_TextBox));
    m_TextBox = all;
    InvalidateCanvas();
}

static void NameOf(const Wording *words, wchar_t *out)
{
    int count = 0;

    for (int i = 0; i < words->Count && count < 31; i++)
    {
        if (words->Text[i] == '\n' && count)
            break;
        if (words->Text[i] > ' ' || count)
            out[count++] = words->Text[i];
    }
    out[count] = 0;
}

void Studio::EndText(bool keep)
{
    if (!m_Typing)
        return;
    const Wording *old = Doc()->ActiveLayer().Words;
    Wording *words = NULL;
    wchar_t name[MaxName], before[MaxName];
    bool good = true, any = false;

    m_Typing = false;
    Name(IDS_TOOL_TEXT);
    for (int i = 0; i < m_TypedCount; i++)
        any |= m_Typed[i] > ' ';
    if (keep && any && m_TextLayer)
    {
        words = Wording::Create();
        good = words != NULL;
    }
    if (words)
    {
        memcpy(words->Font, m_Settings.FontName, sizeof(words->Font));
        words->Size = m_Settings.FontSize;
        words->Weight = m_Settings.FontWeight;
        words->Italic = m_Settings.FontItalic;
        words->Underline = m_Settings.FontUnderline;
        words->Color = m_Settings.Colors[0];
        words->Opacity = m_Settings.Opacity[SlotOf(Tool::Text)];
        words->X = m_TextAt.X;
        words->Y = m_TextAt.Y;
        words->Count = m_TypedCount;
        memcpy(words->Text, m_Typed, (size_t)m_TypedCount * sizeof(wchar_t));
        NameOf(words, name);
        if (old)
            NameOf(old, before);
    }
    if (words && old && words->Same(old))
    {
        words->Release();
        Doc()->CancelEdit();
    }
    else if (words)
    {
        Doc()->Edited(MakeBox(0, 0, 1, 1), true);
        good = Doc()->CommitText(words, m_TextFresh || !wcscmp(before, Doc()->ActiveLayer().Name) ? name : NULL);
        if (good && m_TextFresh)
            Doc()->JoinSteps();
        else if (m_TextFresh && Doc()->Undo())
            Doc()->DropRedo();
    }
    else if (keep && any && good)
        good = Doc()->CommitEdit();
    else
    {
        Doc()->CancelEdit();
        if (m_TextFresh && Doc()->Undo())
            Doc()->DropRedo();
        else if (keep && !any && old && Doc()->CanDelete())
            good = Doc()->DeleteLayer();
    }
    m_TextFresh = false;
    Refresh();
    if (!good)
        Say(IDS_NO_MEMORY);
}

void Studio::TypedCaret(Point *top, float *height) const
{
    Paint::Face face = { m_Settings.FontName, m_Settings.FontSize, m_Settings.FontWeight, m_Settings.FontItalic,
                         m_Settings.FontUnderline };
    int line = m_Device->LineHeight(face), row = 0, start = 0;

    for (int i = 0; i < m_CaretAt; i++)
    {
        if (m_Typed[i] == '\n')
        {
            row++;
            start = i + 1;
        }
    }
    top->X = floorf(m_TextAt.X + 0.5f) + m_Device->TextWidth(m_Typed + start, m_CaretAt - start, face);
    top->Y = floorf(m_TextAt.Y + 0.5f) + row * line;
    *height = (float)line;
}

}
