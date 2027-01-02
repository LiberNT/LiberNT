/*
 * PROJECT:     LiberNT Web View
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Private declarations
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#pragma once

#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <unknwn.h>
#include <litehtml.h>
#include <litehtml/el_button.h>
#include <plutovg.h>
#include "effects.h"
#include "aheadqueue.h"
#include "picturequeue.h"
#include "drawlist.h"
#include "scrollboxes.h"
#include "textwidths.h"
#include <deque>
#include <limits>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>
#include "measuredpage.h"

#include <libernt/lntweb.h>

namespace lntweb
{

struct Image
{
    plutovg_surface_t *Surface = nullptr;
    int Width = 0;
    int Height = 0;
};

enum class FontState
{
    Unknown,
    Loading,
    Loaded,
    Failed
};

std::string ResolveUrl(const std::string &Reference, const std::string &Base);

class Resources
{
public:
    Resources(const LNTWEB_HOST &Host, const std::string &DocumentUrl);
    ~Resources();

    bool Fetch(const std::string &Url, std::string &Data);
    size_t WantAhead(const std::vector<std::string> &Urls);
    bool FetchNextAhead();
    void FailAhead();
    void DropAhead();
    bool Waiting(const std::string &Url);
    bool FindImage(const std::string &Url, Image &Found);
    void AddImage(const std::string &Url, const Image &Decoded);
    Image LoadImageData(const std::string &Url);
    bool LoadInBackground(HANDLE Wake);
    bool FindOrWant(const std::string &Url, Image &Found);
    bool NextPicture(std::string &Url, bool &Font);
    bool FinishPicture();
    bool LoadFont(const std::string &Url, std::wstring &Face);
    bool FindOrWantFont(const std::string &Url, std::wstring &Face);
    FontState LookAtFont(const std::string &Url, bool Want);
    std::string AddFont(std::string &Data);
    void FailFont(const std::string &Url);
    size_t FontsLoading();
    size_t FontsLoaded();
    unsigned FontChanges();
    size_t WidthFont(const LOGFONTW &Font);
    bool FindWidth(size_t Font, const std::string &Text, int &Width, unsigned &Generation);
    void AddWidth(size_t Font, const std::string &Text, int Width, unsigned Generation);
    std::shared_ptr<const litehtml::parsed_stylesheets> StyleSheets();
    void KeepStyleSheets(std::shared_ptr<const litehtml::parsed_stylesheets> Parsed);
    std::shared_ptr<litehtml::selector_matches> ExchangeMatches(std::shared_ptr<litehtml::selector_matches> Matches);

private:
    bool FetchNow(const std::string &Url, std::string &Data);
    bool FetchTaken(const std::string &Url, std::string &Data);
    void StoreFont(const std::string &Url, const std::wstring &Face, HANDLE Font);
    void WantFont(const std::string &Url);

    LNTWEB_HOST m_Host;
    const bool m_FromDrive;
    SRWLOCK m_Lock = SRWLOCK_INIT;
    std::map<std::string, std::string> m_Data;
    std::map<std::string, bool> m_Failed;
    std::map<std::string, Image> m_Images;
    std::set<std::string> m_Loading;
    AheadQueue m_Ahead;
    CONDITION_VARIABLE m_AheadDone = CONDITION_VARIABLE_INIT;
    CONDITION_VARIABLE m_Loaded = CONDITION_VARIABLE_INIT;
    PictureQueue m_Pictures;
    HANDLE m_Wake = nullptr;
    std::map<std::string, std::wstring> m_Fonts;
    std::set<std::string> m_FontsLoading;
    unsigned m_FontChanges = 0;
    unsigned m_OwnFonts = 0;
    std::vector<HANDLE> m_FontHandles;
    TextWidths m_Widths;
    std::shared_ptr<const litehtml::parsed_stylesheets> m_StyleSheets;
    std::shared_ptr<litehtml::selector_matches> m_Matches;
};

void LoadAhead(const std::shared_ptr<Resources> &Cache, const std::vector<std::string> &Urls);

struct TextRun
{
    std::wstring Text;
    HFONT Font;
};

struct FontFace
{
    int Weight;
    bool Italic;
    std::wstring Face;
};

struct DrawContext
{
    HDC Dc;
    Painter &Paint;
};

std::string ResolveUrl(const std::string &Reference, const std::string &Base);

class Container : public litehtml::document_container
{
public:
    Container(const std::shared_ptr<Resources> &Cache, const std::string &Url, int ViewportWidth, int ViewportHeight,
              int Dpi);
    ~Container() override;

    void SetViewport(int Width, int Height) { m_ViewportWidth = Width; m_ViewportHeight = Height; }
    bool HasViewport(int Width, int Height) const { return m_ViewportWidth == Width && m_ViewportHeight == Height; }
    void LookForImages();
    bool keeps_document_source() const override { return true; }
    std::string Resolve(const std::string &Reference, const std::string &Base = std::string()) const;
    const std::string &BaseUrl() const { return m_BaseUrl; }
    HCURSOR Cursor() const { return m_Cursor; }
    void LoadFontFaces(const std::string &Css, const std::string &BaseUrl);
    void LoadInlineFontFaces(const std::string &Html);
    void ListDrawing(litehtml::document &Document, int ScrollY, int Width, int Height, DrawList &List);
    void SetClickHandler(void (*Handler)(void *, const std::string &), void *Context)
    {
        m_ClickHandler = Handler;
        m_ClickContext = Context;
    }

    litehtml::uint_ptr create_font(const litehtml::font_description &Description, const litehtml::document *Document,
                                   litehtml::font_metrics *Metrics) override;
    void delete_font(litehtml::uint_ptr Font) override;
    litehtml::pixel_t text_width(const char *Text, litehtml::uint_ptr Font) override;
    void draw_text(litehtml::uint_ptr Hdc, const char *Text, const litehtml::draw_text_opt &Options) override;
    void draw_text_shadow(litehtml::uint_ptr Hdc, const char *Text, const litehtml::text_shadow_paint &Shadow,
                          const litehtml::draw_text_opt &Options) override;
    litehtml::pixel_t pt_to_px(float Points) const override;
    litehtml::pixel_t get_default_font_size() const override;
    const char *get_default_font_name() const override;
    void draw_list_marker(litehtml::uint_ptr Hdc, const litehtml::list_marker &Marker,
                          const litehtml::clipping *Clip) override;
    litehtml::uint_ptr load_image(const std::string &Source, const std::string &BaseUrl, bool RedrawOnReady) override;
    void get_image_size(litehtml::uint_ptr Id, litehtml::size &Size) override;
    void draw_image(litehtml::uint_ptr Hdc, const litehtml::background_layer &Layer, litehtml::uint_ptr Id,
                    const litehtml::clipping *Clip) override;
    void draw_solid_fill(litehtml::uint_ptr Hdc, const litehtml::background_layer &Layer,
                         const litehtml::web_color &Color, const litehtml::clipping *Clip) override;
    void draw_linear_gradient(litehtml::uint_ptr Hdc, const litehtml::background_layer &Layer,
                              const litehtml::background_layer::linear_gradient &Gradient,
                              const litehtml::clipping *Clip) override;
    void draw_radial_gradient(litehtml::uint_ptr Hdc, const litehtml::background_layer &Layer,
                              const litehtml::background_layer::radial_gradient &Gradient,
                              const litehtml::clipping *Clip) override;
    void draw_conic_gradient(litehtml::uint_ptr Hdc, const litehtml::background_layer &Layer,
                             const litehtml::background_layer::conic_gradient &Gradient,
                             const litehtml::clipping *Clip) override;
    void draw_borders(litehtml::uint_ptr Hdc, const litehtml::borders &Borders, const litehtml::position &Position,
                      bool Root, const litehtml::clipping *Clip) override;
    void draw_combobox_marker(litehtml::uint_ptr, const litehtml::position &, const litehtml::web_color &,
                              const litehtml::clipping *) override {}
    void draw_checkbox_marker(litehtml::uint_ptr, const litehtml::position &, const litehtml::web_color &,
                              const litehtml::clipping *) override {}
    void set_caption(const char *Caption) override;
    void set_base_url(const char *BaseUrl) override;
    void link(const std::shared_ptr<litehtml::document> &Document, const litehtml::element::ptr &Element) override;
    void on_anchor_click(const char *Url, const litehtml::element::ptr &Element) override;
    void on_mouse_event(const litehtml::element::ptr &Element, litehtml::mouse_event Event) override;
    void set_cursor(const char *Cursor) override;
    void transform_text(std::string &Text, litehtml::text_transform Transform) override;
    void import_css(std::string &Text, const std::string &Url, std::string &BaseUrl) override;
    void import_css_ahead(const std::vector<std::string> &Urls, const std::string &BaseUrl) override;
    std::shared_ptr<const litehtml::parsed_stylesheets> get_parsed_stylesheets() override;
    void keep_parsed_stylesheets(const std::shared_ptr<const litehtml::parsed_stylesheets> &Parsed) override;
    std::shared_ptr<litehtml::selector_matches> exchange_selector_matches(
        const std::shared_ptr<litehtml::selector_matches> &Matches) override;
    void push_opacity(litehtml::uint_ptr Hdc, float Opacity) override;
    void pop_opacity(litehtml::uint_ptr Hdc) override;
    void push_mask(litehtml::uint_ptr Hdc, const std::vector<litehtml::mask_layer> &Layers) override;
    void pop_mask(litehtml::uint_ptr Hdc) override;
    void push_transform(litehtml::uint_ptr Hdc, const litehtml::transform_matrix &Matrix) override;
    void pop_transform(litehtml::uint_ptr Hdc) override;
    void draw_box_shadow(litehtml::uint_ptr Hdc, const litehtml::position &Box, const litehtml::border_radiuses &Radius,
                         const litehtml::shadow_paint &Shadow, const litehtml::clipping *Clip) override;
    litehtml::uint_ptr svg_load(const char *Code) override;
    litehtml::size svg_size(litehtml::uint_ptr Id) override;
    void svg_draw(litehtml::uint_ptr Hdc, litehtml::uint_ptr Id, const litehtml::position &Position,
                  const litehtml::web_color &Color, const litehtml::svg_paint &Fill,
                  const litehtml::clipping *Clip) override;
    void draw_scrollbar(litehtml::uint_ptr Hdc, litehtml::scrollbar_type Type, const litehtml::position &Track,
                        const litehtml::position &Thumb, const litehtml::web_color &TrackColor,
                        const litehtml::web_color &ThumbColor, const litehtml::clipping *Clip) override;
    void start_thumb_drag() override { m_ThumbDrag = true; }
    void stop_thumb_drag() override { m_ThumbDrag = false; }
    bool ThumbDrag() const { return m_ThumbDrag; }
    void get_viewport(litehtml::position &Viewport) const override;
    litehtml::element::ptr create_element(const char *TagName, const litehtml::string_map &Attributes,
                                          const std::shared_ptr<litehtml::document> &Document) override;
    void get_media_features(litehtml::media_features &Media) const override;
    void get_language(std::string &Language, std::string &Culture) const override;

private:
    bool Fetch(const std::string &Url, std::string &Data);
    std::wstring PickFace(const std::string &Families, int &Weight, bool &Italic);
    HFONT FallbackFont(HDC Dc, HFONT Font, wchar_t Character);
    void SplitRuns(HDC Dc, HFONT Font, const std::wstring &Text, std::vector<TextRun> &Runs);
    int FontReach(HFONT Font);
    float TextReach(HFONT Font, const std::wstring &Text);
    SurfacePtr DrawRuns(HDC Dc, const std::vector<TextRun> &Runs, const litehtml::web_color &Color, int Margin, SIZE &Origin);

    std::shared_ptr<Resources> m_Cache;
    std::string m_DocumentUrl;
    std::string m_BaseUrl;
    std::string m_DefaultFont;
    std::map<std::string, Image> m_Images;
    std::vector<std::unique_ptr<SvgImage>> m_Drawings;
    std::map<std::string, std::wstring> m_Faces;
    std::map<std::string, std::vector<FontFace>> m_FontFaces;
    bool m_InDefaultElement = false;
    bool m_ThumbDrag = false;
    std::map<litehtml::uint_ptr, int> m_Descents;
    std::map<litehtml::uint_ptr, size_t> m_WidthFonts;
    std::map<litehtml::uint_ptr, uint64_t> m_FontMarks;
    std::map<HFONT, int> m_Reaches;
    DrawList *m_List = nullptr;
    std::vector<float> m_Opacities;
    std::map<std::pair<HFONT, size_t>, HFONT> m_FallbackFonts;
    std::map<std::pair<HFONT, wchar_t>, HFONT> m_FallbackChoice;
    HDC m_MeasureDc;
    HCURSOR m_Cursor;
    int m_ViewportWidth;
    int m_ViewportHeight;
    int m_Dpi;
    void (*m_ClickHandler)(void *, const std::string &) = nullptr;
    void *m_ClickContext = nullptr;
};

class Control : public litehtml::html_tag
{
public:
    explicit Control(const std::shared_ptr<litehtml::document> &Document) : litehtml::html_tag(Document) {}

    bool is_replaced() const override;
    void get_content_size(litehtml::size &Size, litehtml::pixel_t MaxWidth) override;
    litehtml::control_type get_control_type() const override;
    litehtml::pixel_t centered_text_line_height() const override;
    void draw(litehtml::uint_ptr Hdc, litehtml::pixel_t X, litehtml::pixel_t Y, const litehtml::position *Clip,
              const litehtml::clipping *Chain, const std::shared_ptr<litehtml::render_item> &RenderItem) override;
    std::shared_ptr<litehtml::render_item> create_render_item(
        const std::shared_ptr<litehtml::render_item> &Parent) override;

    void compute_styles(bool Recursive = true) override;

    std::string Type() const;
    bool IsTextLine() const;
    std::string Caption() const;
    bool IsButton() const;
    bool IsField() const;

    HWND Window = nullptr;
    bool Clipped = false;
    bool CutOff = false;
    bool CaretHidden = false;
    COLORREF TextColor = RGB(0, 0, 0);
    COLORREF BackColor = RGB(255, 255, 255);
};

class ButtonBox : public litehtml::el_button
{
public:
    explicit ButtonBox(const std::shared_ptr<litehtml::document> &Document) : litehtml::el_button(Document) {}

    void compute_styles(bool Recursive = true) override;
};

class FrameBox : public litehtml::html_tag
{
public:
    explicit FrameBox(const std::shared_ptr<litehtml::document> &Document) : litehtml::html_tag(Document) {}

    bool is_replaced() const override;
    void get_content_size(litehtml::size &Size, litehtml::pixel_t MaxWidth) override;
    litehtml::control_type get_control_type() const override { return litehtml::control_type::image; }
    void parse_attributes() override;
    std::shared_ptr<litehtml::render_item> create_render_item(
        const std::shared_ptr<litehtml::render_item> &Parent) override;
};

struct LoadResult
{
    LONG Sequence = 0;
    bool Scripted = false;
    bool Rerender = false;
    LONG Stamp = 0;
    std::unique_ptr<Container> Owner;
    std::shared_ptr<litehtml::document> Document;
    std::string Html;
    PageState State;
    unsigned Changes = 0;
};

struct ElementBox
{
    std::string Id;
    double X = 0;
    double Y = 0;
    double Width = 0;
    double Height = 0;
    double BorderLeft = 0;
    double BorderTop = 0;
    std::vector<litehtml::position> Lines;
    std::vector<TextBox> Texts;
    ScrollArea Area;
    bool Positioned = false;
    bool Fixed = false;
    bool InFixed = false;
    bool ZAuto = true;
    int ZIndex = 0;
    int Layer = 0;
    std::string FontFamily;
    double FontSize = 0;
    std::string Color;
};

struct LayoutSnapshot
{
    SRWLOCK Lock = SRWLOCK_INIT;
    std::string Html;
    std::vector<ElementBox> Boxes;
    std::map<std::string, size_t> Index;
    int ScrollX = 0;
    int ScrollY = 0;
    BoxPositions Places;
    double DefaultFontSize = 0;
};

struct DialogRequest
{
    bool Prompt = false;
    std::wstring Message;
    bool HasDefault = false;
    std::wstring Default;
    bool Accepted = false;
    bool HasText = false;
    std::wstring Text;
};

struct FieldValue
{
    std::string Id;
    bool IsSelect = false;
    std::string Value;
    int Index = -1;
};

enum class ScriptEvent
{
    Click,
    Input,
    Change,
    Submit,
    Eval,
    Mouse,
    Key,
    Window
};

struct ScriptValue
{
    enum class Kind
    {
        Undefined,
        Null,
        Boolean,
        Number,
        String,
        Object,
        Function,
        Host,
        Error
    };

    Kind Type = Kind::Undefined;
    bool Boolean = false;
    double Number = 0;
    std::string Text;
    VARTYPE Vt = VT_EMPTY;
};

struct DocumentInfo
{
    std::string Referrer;
    std::string LastModified;
    std::string Security;
    long long FileSize = -1;
    int NavigationType = 0;
    bool InPlaceActive = false;
    bool DesignMode = false;
    std::string MimeName;
    bool Dialog = false;
    ScriptValue DialogArguments;
    int ParentMode = 0;
    std::string WindowName;
    bool Browser = false;
};

struct FrameRequest
{
    std::string Id;
    std::string Url;
    std::string Name;
    bool Reload = false;
    double Handle = -1;
};

struct ModalRequest
{
    std::string Url;
    ScriptValue Arguments;
    double Width = std::numeric_limits<double>::quiet_NaN();
    double Height = std::numeric_limits<double>::quiet_NaN();
    double Left = std::numeric_limits<double>::quiet_NaN();
    double Top = std::numeric_limits<double>::quiet_NaN();
    bool Center = true;
    ScriptValue Result;
};

struct EvalRequest
{
    std::string Code;
    ScriptValue Result;
    HANDLE Done = nullptr;
    bool Report = false;
    bool Serialize = false;
    LONG Stamp = 0;
};

struct ScrollRequest
{
    bool Set = false;
    std::string Box;
    int X = 0;
    int Y = 0;
};

struct ScriptError
{
    std::string Message;
    std::string Source;
    int Line = 0;
    int Column = 0;
};

enum class ExternalOperation
{
    Call,
    Get,
    Put,
    Describe,
    Enumerate,
    Next,
    Release,
    Object,
    CallThis,
    XmlDocument,
    WindowClosing,
    Sink,
    CallEx,
    Plugin,
    PluginEvents,
    PluginActivate,
    PluginAmbient,
    PluginObject,
    ForeignScript,
    ForeignGlobal,
    StorageEvent,
    ParentWindow,
    ClassName,
    ActiveX
};

#define LNTWEB_EXTERNAL_DISCARDED 0x100

struct ExternalCall
{
    ExternalOperation Operation = ExternalOperation::Call;
    double Target = 0;
    bool End = false;
    bool Discarded = false;
    std::string Name;
    std::vector<ScriptValue> Arguments;
    ScriptValue Result;
};

class ViewSink
{
public:
    virtual void External(ExternalCall &Call) = 0;
    virtual void StateChanged(const std::string &State) = 0;
    virtual void ScriptFailed(const ScriptError &Error) = 0;
    virtual bool ShowMessage(HWND, const std::wstring &, const std::wstring &, UINT, LRESULT &) { return false; }
    virtual double HostObject(IUnknown *) { return -1; }
    virtual void FrameState(const std::string &, const std::string &) {}
    virtual IUnknown *FrameOwner() { return nullptr; }
    virtual void FrameAddress(std::string &) {}
    virtual bool FrameNavigating(IUnknown *, const std::string &, std::string &, bool) { return true; }
    virtual void FrameNavigated(IUnknown *) {}
    virtual void FrameLoaded(IUnknown *, const std::string &) {}
};

struct ScriptTask
{
    ScriptEvent Event;
    std::string Id;
    std::vector<FieldValue> Fields;
    std::shared_ptr<EvalRequest> Request;
    std::string Type;
    std::string Related;
    int X = 0;
    int Y = 0;
    int ScreenX = 0;
    int ScreenY = 0;
    int Top = 0;
    int Button = 0;
    int Code = 0;
    int Keys = 0;
};

class Script;

bool ChangeDocument(LoadResult &Page, const std::string &Html);
LoadResult *BuildDocument(const std::shared_ptr<Resources> &Cache, const std::string &Html, const std::string &Url,
                          int Width, int Height, int Dpi);
std::shared_ptr<Script> StartScript(HWND View, LONG Sequence, const LNTWEB_HOST &Host,
                                    const std::shared_ptr<Resources> &Cache, const std::string &Html,
                                    const std::string &Url, int Width, int Height, int Dpi,
                                    const std::shared_ptr<LayoutSnapshot> &Snapshot, const DocumentInfo &Info);
void MeasureDocument(LoadResult &Result, int Width, int Height, LayoutSnapshot &Snapshot);
void PostScriptTask(const std::shared_ptr<Script> &Engine, ScriptTask &&Task);
void ResizeScript(const std::shared_ptr<Script> &Engine, int Width, int Height);
void GivePageBack(const std::shared_ptr<Script> &Engine, std::unique_ptr<LoadResult> Page);
void StopScript(const std::shared_ptr<Script> &Engine);
bool EvaluateScript(const std::shared_ptr<Script> &Engine, const std::string &Code, ScriptValue &Result,
                    bool Report = false);
bool SerializeScript(const std::shared_ptr<Script> &Engine, std::string &Html, LONG &Stamp);
bool PostScriptEval(const std::shared_ptr<Script> &Engine, const std::string &Code);
BOOL LoadView(HWND Window, const std::string &Html, const std::string &Url, bool Scripted,
              const DocumentInfo &Info = DocumentInfo());
void SetViewSink(HWND Window, ViewSink *Sink);
std::shared_ptr<Script> ViewScript(HWND Window);
void BeforeUnloadViewFrames(HWND Window);
bool WakeDeferredRequests();
bool ParkForeignCall(HWND View, LONG Sequence, void *Pending);
void *NextParkedCall(HWND *View, LONG *Sequence);
void FinishParkedCall(void *Pending);
LONG NextRenderStamp();
int GetViewScroll(HWND Window);
void SetViewScroll(HWND Window, int Y);
bool GetViewContentSize(HWND Window, SIZE *Pixels, int *Dpi);

static const GUID IID_IFrameAddress = { 0x3b0c6a52, 0x9d3e, 0x4c57, { 0x8f, 0x61, 0x2a, 0x7d, 0x10, 0xe4, 0xb9, 0x8c } };

class IFrameAddress : public IUnknown
{
public:
    STDMETHOD(Navigating)(std::string &Url) = 0;
    STDMETHOD_(void, LoadFires)(bool Done) = 0;
};

bool IsWebAddress(const std::wstring &Url);

struct NavigateRequest
{
    LONG Sequence = 0;
    std::string Url;
    bool HasBody = false;
    std::string Body;
    std::string ContentType;
};

struct SaveRequest
{
    LONG Sequence = 0;
    bool Menu = false;
    std::string Url;
    std::string Image;
    std::string Name;
};

#define WM_LNTWEB_READY (WM_APP + 0x100)
#define WM_LNTWEB_SUBMIT (WM_APP + 0x101)
#define WM_LNTWEB_NAVIGATE (WM_APP + 0x102)
#define WM_LNTWEB_EXTERNAL (WM_APP + 0x103)
#define WM_LNTWEB_STATE (WM_APP + 0x104)
#define WM_LNTWEB_SCRIPT_ERROR (WM_APP + 0x105)
#define WM_LNTWEB_SCROLL (WM_APP + 0x106)
#define WM_LNTWEB_DIALOG (WM_APP + 0x107)
#define WM_LNTWEB_FRAME (WM_APP + 0x118)
#define WM_LNTWEB_MODAL (WM_APP + 0x119)
#define WM_LNTWEB_CLOSE (WM_APP + 0x11A)
#define WM_LNTWEB_WAKE (WM_APP + 0x11B)
#define WM_LNTWEB_TIMER (WM_APP + 0x11C)
#define WM_LNTWEB_SYNC_DONE (WM_APP + 0x11D)
#define WM_LNTWEB_VISIBILITY (WM_APP + 0x130)
#define WM_LNTWEB_SAVE (WM_APP + 0x131)
#define WM_LNTWEB_SCROLL_KEY (WM_APP + 0x132)

extern HINSTANCE Module;

std::wstring Utf8ToWide(const std::string &Text);
HWND CreateViewWindow(HWND Parent, INT Id, const LNTWEB_HOST *Host, PCWSTR ClassName, DWORD Style);
std::string WideToUtf8(const std::wstring &Text);
void NotifyRequestStarted();
std::string ClipboardHtml(const std::string &Fragment);

class ChildFrames;
ChildFrames *CreateChildFrames();
void DestroyChildFrames(ChildFrames *Frames);
void BeforeUnloadChildFrames(ChildFrames *Frames);
void AttachChildFrame(ChildFrames *Frames, HWND View, ViewSink *Sink, FrameRequest &Request);
HRESULT CreateFrameDocument(IUnknown *Parent, const std::string &Name, REFIID Iid, void **Object);
litehtml::element::ptr FindElement(const litehtml::element::ptr &Element, const std::string &Id);
void PlaceChildFrames(ChildFrames *Frames, const std::shared_ptr<litehtml::document> &Document, int ScrollY);
void ShowModalDialog(HWND View, const LNTWEB_HOST &Host, ModalRequest &Request);

}
