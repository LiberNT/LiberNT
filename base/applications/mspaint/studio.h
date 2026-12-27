/*
 * PROJECT:     LiberNT Paint
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Studio window: layout, input and tools
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include "layerfile.h"
#include "painter.h"
#include "stroke.h"

namespace Paint
{

const int MaxPathText = 1024;
const int MaxTabs = 32;
const int MaxTyped = 1024;
const int MaxLevels = 8;
const int ToolSlots = 16;
const int BarHeight = 34;
const int TabHeight = 30;
const int RowHeight = 48;
const int RowPitch = 49;
const int StepHeight = 28;

enum class Tool
{
    Move,
    SelectRect,
    SelectFree,
    Crop,
    Pick,
    Brush,
    Pencil,
    Nib,
    Fill,
    Eraser,
    Blur,
    Wand,
    Shapes,
    Text,
    Ruler,
    Zoom,
    SelectEllipse,
    SelectPolygon,
    Clone,
    Gradient,
    Sharpen,
    Smudge,
    Dodge,
    Burn,
    Sponge,
    Heal,
    Count
};

enum class Shape
{
    Line,
    Arrow,
    Rectangle,
    Rounded,
    Ellipse,
    Triangle,
    Diamond,
    Hexagon,
    Star,
    Count
};

enum class ShapeMode
{
    Outline,
    Filled,
    Both,
    Count
};

struct Palette
{
    Pixel Ink, Muted, Panel, Divider, Accent, OnAccent, Desk, Track, Chosen, OnChosen, Paper;
};

enum class Part
{
    None,
    Undo,
    Redo,
    Option,
    View,
    Tool,
    Swatch,
    Tab,
    Canvas,
    Wheel,
    Code,
    Preset,
    SizeSlider,
    OpacitySlider,
    AddLayer,
    DeleteLayer,
    LayerRow,
    LayerEye,
    LayerInfo,
    LayerFold,
    LayerMask,
    Page,
    Step
};

enum class Option
{
    Name,
    Size,
    Opacity,
    Pressure,
    Tolerance,
    Connected,
    ShapeKind,
    ShapeMode,
    Font,
    Hardness,
    Smoothing,
    GradientKind,
    GradientFade,
    Info
};

enum class Cursor
{
    Arrow,
    Hand,
    Cross,
    Move,
    Text,
    None,
    Pan
};

enum Modifier
{
    ModShift = 1,
    ModControl = 2,
    ModAlt = 4
};

enum KeyCode
{
    KeyBack = 0x08,
    KeyTab = 0x09,
    KeyReturn = 0x0D,
    KeyEscape = 0x1B,
    KeySpace = 0x20,
    KeyEnd = 0x23,
    KeyHome = 0x24,
    KeyLeft = 0x25,
    KeyUp = 0x26,
    KeyRight = 0x27,
    KeyDown = 0x28,
    KeyDelete = 0x2E
};

const int BrushCount = 5;

struct Settings
{
    float Size[BrushCount + (int)Tool::Count];
    int Opacity[BrushCount + (int)Tool::Count];
    int Preset;
    int CurrentTool;
    int CurrentShape;
    int CurrentShapeMode;
    int Tolerance;
    int Hardness;
    int Smoothing;
    int CurrentGradient;
    int Mirror;
    int Shown[ToolSlots];
    bool GradientFade;
    bool PixelGrid;
    bool Grid;
    bool Snap;
    bool Pressure;
    bool Connected;
    Pixel Colors[2];
    wchar_t FontName[32];
    float FontSize;
    int FontWeight;
    bool FontItalic;
    bool FontUnderline;
};

struct Control
{
    Part Id;
    int Index;
    Box Area;
};

struct View
{
    float Zoom, Angle, PanX, PanY;
    bool Fit;
};

const int MaxGuides = 16;

struct Tab
{
    Document *Doc;
    Image *Levels[MaxLevels];
    int LevelCount;
    View Look;
    wchar_t Path[MaxPathText];
    wchar_t Title[128];
    bool FlatSaveAccepted;
    bool HasRuler;
    Point Ruler[2];
    int GuideCount[2];
    int Guides[2][MaxGuides];
    unsigned RecoveryId, RecoveryStamp;
};

void DefaultSettings(Settings *settings);
bool ValidSettings(const Settings *settings);
Tool GroupOf(Tool tool);
Box BoxFrom(Point a, Point b);
int ToolName(Tool tool);
int BrushName(int preset);
int BlendName(Blend mode);
int EffectName(Effect kind);
void Format(wchar_t *out, int size, const wchar_t *format, const wchar_t *text, int first, int second);

class Studio
{
public:
    explicit Studio(Device *device);
    ~Studio();

    Settings &Options() { return m_Settings; }
    void Resize(int width, int height, float scale);
    void Paint(const Surface &target, const Box &clip);
    void SetActive(bool active);
    void SetTheme(Pixel base, Pixel highlight);
    const Palette &Colors() const { return m_Palette; }

    int AddTab(Document *document, const wchar_t *path, const wchar_t *title);
    void CloseTab(int index);
    void SelectTab(int index);
    int TabCount() const { return m_TabCount; }
    int CurrentTab() const { return m_Current; }
    Tab *At(int index) { return m_Tabs[index]; }
    Document *Doc() const { return m_TabCount ? m_Tabs[m_Current]->Doc : NULL; }
    void SetTabPath(int index, const wchar_t *path, const wchar_t *title);

    void PointerDown(float x, float y, int button, int modifiers, float pressure);
    void PointerMove(float x, float y, int modifiers, float pressure);
    void PointerUp(float x, float y, int modifiers);
    void PointerCancel();
    void PointerLeave();
    void DoubleClick(float x, float y);
    void Wheel(float x, float y, float notches, int modifiers, bool sideways);
    bool Key(int code, int modifiers);
    void KeyReleased(int code);
    void Char(wchar_t ch);
    bool Typing() const { return m_Typing; }
    bool Tracking() const { return m_Drag != Drag::None || m_Stroke.Active(); }

    bool Command(int id);
    bool Query(int id, bool *enabled, bool *checked) const;
    Control HitTest(float x, float y) const;
    const Control *Find(Part part, int index) const;
    Cursor CursorAt(float x, float y) const;
    bool Hint(const Control &control, wchar_t *out, int size) const;

    void SetColor(int which, Pixel color);
    void SetTool(Tool tool);
    void SetPreset(int preset);
    Tool CurrentTool() const { return (Tool)m_Settings.CurrentTool; }
    void SetFont(const wchar_t *family, float size, int weight, bool italic, bool underline);
    void FinishPending();
    bool RenameLayer(int index, const wchar_t *name);
    bool PasteImage(Image *image);
    bool ResizeImage(int width, int height, Sampling how);
    bool ResizeCanvas(int width, int height, bool center);
    bool StartEffect(Effect kind, bool onLayer, Tuning *tuning);
    void TryEffect(const Tuning &tuning, bool preview);
    bool EndEffect(const Tuning &tuning, bool keep);
    bool AddAdjustment(const Tuning &tuning);
    void DropAdjustment();
    bool Transforming() const { return m_Transforming; }
    bool Busy() const { return Tracking() || m_Typing || m_Transforming || m_EffectOpen; }
    void Changed(const Box &area);
    void Refresh();
    void Blink();

    Point ToDocument(float x, float y) const;
    Point ToScreen(float x, float y) const;

private:
    enum class Drag
    {
        None,
        Press,
        Wheel,
        Square,
        Size,
        Opacity,
        Pan,
        Turn,
        Select,
        Lasso,
        Crop,
        Move,
        Shape,
        Ruler,
        Row,
        Pick,
        Outline,
        Gradient,
        Transform,
        Guide
    };

    Studio(const Studio &);
    Studio &operator=(const Studio &);

    int S(float v) const { return Round(v * m_Scale); }
    Paint::Face Font(float size, int weight = 400) const;
    int Slot() const;
    int SlotOf(Tool tool) const;
    bool HasSize(Tool tool) const;
    bool HasColor(Tool tool) const;
    bool Mirrors(Tool tool) const;
    bool HasOpacity(Tool tool) const;
    void Load(int id, wchar_t *out, int size) const { m_Device->Text(id, out, size); }

    void Layout();
    void AddControl(Part part, int index, const Box &box);
    int LayoutOptions(int left);
    int OptionSet(const Option **options) const;
    int OptionLimit() const;
    void OptionText(Option option, wchar_t *out, int size) const;
    void Say(int id);
    bool Hot(Part part, int index) const { return m_Hot.Id == part && m_Hot.Index == index; }
    bool Down(Part part, int index) const { return m_Press.Id == part && m_Press.Index == index && Hot(part, index); }

    void PaintOptions();
    void PaintToolbar();
    void PaintTabs();
    void PaintCanvas();
    void PaintPanel();
    void PaintWheel(const Box &box);
    void PaintTip(const Box &box);
    void PaintPreset(const Control &control);
    void PaintSlider(const Box &box, int label, const wchar_t *value, float part);
    void PaintLayer(const Control &control);
    void PaintStep(const Control &control);
    void StepText(int id, wchar_t *out, int size) const;
    void Name(int id);
    int ToolStep() const;
    int Pitch() const { return S(m_ShowSteps ? StepHeight : RowPitch); }
    void PaintThumbnail(const Box &box, const Image *image, const Mask *mask);
    void PaintArt(const Box &clip);
    void PaintSelection(const Box &clip);
    void PaintOverlays();
    void PaintRuler();
    void PaintCrop();
    void PaintTransform();
    void PaintHandles(const Point p[4]);
    void PaintPath(bool close);
    void PaintGrid(const Box &clip);
    void PaintButton(const Control &control, Icon icon, bool selected, bool enabled);
    void PaintFocus();

    void FitView();
    void SetZoom(float zoom, float x, float y);
    void SetAngle(float angle);
    void ZoomStep(int direction, float x, float y);
    void ViewChanged();
    void RebuildLevels();
    void UpdateLevels(const Box &area);
    Box ScreenBox(const Box &area, int margin) const;
    void InvalidateCanvas() { m_Device->Invalidate(m_CanvasBox); }
    void InvalidateRing();
    float RingRadius() const;

    void Activate(const Control &control, int modifiers);
    void SetHot(const Control &control);
    void DragWheel(float x, float y);
    void DragSlider(float x);
    void MoveFocus(int direction);
    void StepFocused(int direction);
    void ToolDown(float x, float y, int modifiers, float pressure);
    void ToolMove(float x, float y, int modifiers, float pressure);
    void ToolUp(float x, float y, int modifiers);
    void CancelTool();
    bool CanEditLayer();
    Point Snap(Point at) const;
    float GridStep() const;
    bool Pull(int axis, float *value, float *reach, bool edges) const;
    Point PullPoint(Point at) const;
    void PullMove();
    bool AddGuide(int axis, int place);
    int GuideAt(float x, float y, int *axis) const;
    void PaintGuides();
    void PickAt(float x, float y, int which);
    void SelectShape(int modifiers);
    void DrawShape(Point from, Point to, int modifiers);
    bool StartMove(bool copy);
    void MoveOutline(int dx, int dy);
    void DrawGradient(Point to, int modifiers);
    void ClosePolygon();
    void StartTransform();
    bool DrawTransform(bool fast);
    void DragTransform(Point at, int modifiers);
    void EndTransform(bool keep);
    int TransformHandle(float x, float y) const;
    Mask *EffectMask(const Tuning &tuning) const;
    bool RepeatFilter();
    void CycleTool(int slot);
    Box PlaceBox() const;
    void ApplyMove(int dx, int dy);
    void EndMove(int dx, int dy);
    void ApplyCrop();
    int CropHandle(float x, float y) const;
    void StartText(Point at);
    void DrawTyped();
    void EndText(bool keep);
    void TypedCaret(Point *top, float *height) const;
    void NextLayerName(wchar_t *out, int size) const;
    void DropAt(float y);
    int RowTop(int index) const;
    int Indent(int index) const { return S(10.0f * Min((int)Doc()->LayerAt(index).Depth, 5)); }

    Device *m_Device;
    Painter m_Painter;
    Settings m_Settings;
    int m_Width, m_Height;
    float m_Scale;
    bool m_Active;
    Palette m_Palette;
    Tab *m_Tabs[MaxTabs];
    int m_TabCount, m_Current;
    int m_Untitled;

    List<Control> m_Controls;
    Box m_CanvasBox, m_PanelBox, m_ToolBox, m_RowsBox, m_TabsBox;
    int m_RowScroll, m_LayersTop;
    bool m_ShowSteps;
    int m_StepSeen;
    int m_GuideAxis, m_GuideStart;
    Image *m_Pattern;
    Mask *m_Tip;
    Box m_PullBox;
    Control m_Hot, m_Press;
    int m_Focus;
    int m_Notice;
    Hsv m_Hsv;
    Image *m_WheelImage;
    float m_WheelHue;

    Drag m_Drag;
    Stroke m_Stroke;
    float m_X, m_Y;
    bool m_Inside;
    bool m_SpaceDown;
    float m_StartX, m_StartY;
    View m_StartView;
    Point m_From, m_To;
    int m_Handle;
    int m_DropRow, m_DropAt, m_DropDepth;
    int m_RowList[MaxLayers], m_RowCount;
    int m_PickSlot;
    int m_StrokeModifiers;
    List<Point> m_Path;
    bool m_HasCrop;
    Box m_CropBox, m_CropStart;
    Image *m_Lifted;
    Box m_LiftedBox, m_MoveBox;
    Mask *m_MoveMask;
    bool m_SnapStroke;
    bool m_MoveCopy;
    bool m_Polygon;
    bool m_HasClone, m_CloneAligned;
    Point m_CloneFrom;
    int m_CloneX, m_CloneY;
    int m_PlaceX, m_PlaceY;

    bool m_Transforming;
    Point m_Quad[4], m_QuadStart[4];

    bool m_EffectOpen, m_EffectLayer;
    Effect m_Effect;
    Tuning m_EffectOld, m_LastFilter;
    Mask *m_TryMask;
    int m_Seed;

    bool m_Typing;
    bool m_CaretOn;
    wchar_t m_Typed[MaxTyped];
    int m_TypedCount, m_CaretAt;
    Point m_TextAt;
    Box m_TextBox;
};

}
