/*
 * PROJECT:     LiberNT Capture
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Bitmaps and vector drawing
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "gfx.h"
#include "resource.h"

#include <math.h>
#include <string.h>

namespace Capture
{

Pixel Mix(Pixel from, Pixel to, float amount)
{
    int part = (int)(Clamp(amount, 0.0f, 1.0f) * 256 + 0.5f);
    return Rgb(RedOf(from) + (((RedOf(to) - RedOf(from)) * part) >> 8),
               GreenOf(from) + (((GreenOf(to) - GreenOf(from)) * part) >> 8),
               BlueOf(from) + (((BlueOf(to) - BlueOf(from)) * part) >> 8));
}

Box Intersect(const Box &a, const Box &b)
{
    Box box = { Max(a.Left, b.Left), Max(a.Top, b.Top), Min(a.Right, b.Right), Min(a.Bottom, b.Bottom) };
    return box;
}

Box Inset(const Box &box, int by)
{
    Box inner = { box.Left + by, box.Top + by, box.Right - by, box.Bottom - by };
    return inner;
}

Box Fit(const Box &box, int width, int height)
{
    int across = Max(1, box.Width()), down = Max(1, box.Height());

    if (width < 1 || height < 1)
        return box;
    if ((LONGLONG)across * height > (LONGLONG)down * width)
        across = Max(1, (int)((LONGLONG)down * width / height));
    else
        down = Max(1, (int)((LONGLONG)across * height / width));
    return MakeBox(box.Left + (box.Width() - across) / 2, box.Top + (box.Height() - down) / 2, across, down);
}

Bitmap::Bitmap() : Dc(NULL), Data(NULL), Width(0), Height(0), m_Handle(NULL), m_Old(NULL)
{
}

Bitmap::~Bitmap()
{
    Resize(0, 0);
}

bool Bitmap::Resize(int width, int height)
{
    BITMAPINFO info;
    void *bits = NULL;

    if (m_Handle && width == Width && height == Height)
        return true;
    if (m_Handle)
    {
        SelectObject(Dc, m_Old);
        DeleteObject(m_Handle);
        DeleteDC(Dc);
    }
    Dc = NULL;
    m_Handle = NULL;
    Data = NULL;
    Width = Height = 0;
    if (width < 1 || height < 1)
        return false;
    ZeroMemory(&info, sizeof(info));
    info.bmiHeader.biSize = sizeof(info.bmiHeader);
    info.bmiHeader.biWidth = width;
    info.bmiHeader.biHeight = -height;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    Dc = CreateCompatibleDC(NULL);
    m_Handle = Dc ? CreateDIBSection(Dc, &info, DIB_RGB_COLORS, &bits, NULL, 0) : NULL;
    if (!m_Handle)
    {
        if (Dc)
            DeleteDC(Dc);
        Dc = NULL;
        return false;
    }
    m_Old = SelectObject(Dc, m_Handle);
    Data = (Pixel *)bits;
    Width = width;
    Height = height;
    return true;
}

template <class T> static void Exchange(T &a, T &b)
{
    T held = a;
    a = b;
    b = held;
}

void Bitmap::Swap(Bitmap &other)
{
    Exchange(Dc, other.Dc);
    Exchange(Data, other.Data);
    Exchange(Width, other.Width);
    Exchange(Height, other.Height);
    Exchange(m_Handle, other.m_Handle);
    Exchange(m_Old, other.m_Old);
}

void Bitmap::Clear(Pixel color)
{
    size_t count = (size_t)Width * (size_t)Height;

    for (size_t i = 0; i < count; i++)
        Data[i] = color;
}

static inline Pixel Blend(Pixel a, Pixel b, unsigned int part)
{
    unsigned int even = (a & 0xFF00FF) * (256 - part) + (b & 0xFF00FF) * part;
    unsigned int odd = (a >> 8 & 0xFF) * (256 - part) + (b >> 8 & 0xFF) * part;

    return 0xFF000000u | (even >> 8 & 0xFF00FF) | (odd & 0xFF00);
}

void Stretch(Bitmap &target, const Box &to, const Box &clip, const Bitmap &source, const Area &from, float opacity)
{
    Box box = Intersect(Intersect(to, clip), target.Bounds());
    float stepX, stepY;
    unsigned int part = (unsigned int)(Clamp(opacity, 0.0f, 1.0f) * 256 + 0.5f);
    int samples;

    if (box.Empty() || !source.Data || !part)
        return;
    stepX = (from.Right - from.Left) / to.Width();
    stepY = (from.Bottom - from.Top) / to.Height();
    samples = Clamp((int)(Max(stepX, stepY) + 0.5f), 1, 8);
    for (int y = box.Top; y < box.Bottom; y++)
    {
        Pixel *row = target.Row(y);
        for (int x = box.Left; x < box.Right; x++)
        {
            Pixel color;
            if (samples == 1)
            {
                int u = (int)((from.Left + (x - to.Left + 0.5f) * stepX - 0.5f) * 256);
                int v = (int)((from.Top + (y - to.Top + 0.5f) * stepY - 0.5f) * 256);
                u = Clamp(u, 0, (source.Width - 1) * 256);
                v = Clamp(v, 0, (source.Height - 1) * 256);
                const Pixel *up = source.Row(v >> 8) + (u >> 8);
                const Pixel *down = v >> 8 < source.Height - 1 ? up + source.Width : up;
                int next = u >> 8 < source.Width - 1 ? 1 : 0;
                unsigned int across = (unsigned int)u & 255, along = (unsigned int)v & 255;
                color = across | along ? Blend(Blend(up[0], up[next], across), Blend(down[0], down[next], across),
                                               along) : up[0];
            }
            else
            {
                unsigned int red = 0, green = 0, blue = 0, count = (unsigned int)(samples * samples);
                for (int j = 0; j < samples; j++)
                {
                    int v = Clamp((int)(from.Top + (y - to.Top + (j + 0.5f) / samples) * stepY), 0, source.Height - 1);
                    const Pixel *line = source.Row(v);
                    for (int i = 0; i < samples; i++)
                    {
                        int u = (int)(from.Left + (x - to.Left + (i + 0.5f) / samples) * stepX);
                        Pixel one = line[Clamp(u, 0, source.Width - 1)];
                        red += one >> 16 & 255;
                        green += one >> 8 & 255;
                        blue += one & 255;
                    }
                }
                color = Rgb((int)(red / count), (int)(green / count), (int)(blue / count));
            }
            row[x] = part == 256 ? color : Blend(row[x], color, part);
        }
    }
}

Canvas::Canvas() : m_Target(NULL), m_Surface(NULL), m_Canvas(NULL), m_FontCount(0), m_Limited(false), m_Measure(CreateCompatibleDC(NULL))
{
    ZeroMemory(&m_Clip, sizeof(m_Clip));
    ZeroMemory(m_Icons, sizeof(m_Icons));
}

Canvas::~Canvas()
{
    End();
    for (int i = 0; i < (int)Icon::Count; i++)
    {
        if (m_Icons[i])
            plutovg_path_destroy(m_Icons[i]);
    }
    for (int i = 0; i < m_FontCount; i++)
        DeleteObject(m_Fonts[i].Handle);
    DeleteDC(m_Measure);
}

void Canvas::Begin(Bitmap &target)
{
    End();
    m_Target = &target;
    m_Limited = false;
    m_Clip = target.Bounds();
    m_Surface = plutovg_surface_create_for_data((unsigned char *)target.Data, target.Width, target.Height,
                                                target.Width * 4);
    m_Canvas = plutovg_canvas_create(m_Surface);
}

void Canvas::End()
{
    if (m_Canvas)
        plutovg_canvas_destroy(m_Canvas);
    if (m_Surface)
        plutovg_surface_destroy(m_Surface);
    m_Canvas = NULL;
    m_Surface = NULL;
}

void Canvas::Limit(const Box &box)
{
    Unlimit();
    m_Clip = Intersect(box, m_Target->Bounds());
    m_Limited = true;
    plutovg_canvas_save(m_Canvas);
    plutovg_canvas_clip_rect(m_Canvas, (float)m_Clip.Left, (float)m_Clip.Top, (float)Max(0, m_Clip.Width()),
                             (float)Max(0, m_Clip.Height()));
}

void Canvas::Unlimit()
{
    m_Clip = m_Target->Bounds();
    if (m_Limited)
        plutovg_canvas_restore(m_Canvas);
    m_Limited = false;
}

void Canvas::SetColor(Pixel color, float opacity)
{
    plutovg_canvas_set_rgba(m_Canvas, RedOf(color) / 255.0f, GreenOf(color) / 255.0f, BlueOf(color) / 255.0f, opacity);
}

void Canvas::Fill(const Box &box, Pixel color, float opacity)
{
    Box area = Intersect(box, m_Clip);
    unsigned int part = (unsigned int)(opacity * 256 + 0.5f);

    for (int y = area.Top; y < area.Bottom; y++)
    {
        Pixel *row = m_Target->Row(y);
        for (int x = area.Left; x < area.Right; x++)
            row[x] = part >= 256 ? color : Blend(row[x], color, part);
    }
}

void Canvas::Round(const Box &box, float radius, Pixel color, float opacity)
{
    if (Intersect(box, m_Clip).Empty())
        return;
    SetColor(color, opacity);
    plutovg_canvas_round_rect(m_Canvas, (float)box.Left, (float)box.Top, (float)box.Width(), (float)box.Height(),
                              radius, radius);
    plutovg_canvas_fill(m_Canvas);
}

void Canvas::Frame(const Box &box, float radius, float width, Pixel color, float opacity)
{
    float half = width / 2;

    if (Intersect(box, m_Clip).Empty())
        return;
    SetColor(color, opacity);
    plutovg_canvas_set_line_width(m_Canvas, width);
    plutovg_canvas_round_rect(m_Canvas, box.Left + half, box.Top + half, box.Width() - width, box.Height() - width,
                              radius, radius);
    plutovg_canvas_stroke(m_Canvas);
}

void Canvas::Circle(float x, float y, float radius, Pixel color, float opacity, float ring)
{
    SetColor(color, opacity);
    plutovg_canvas_circle(m_Canvas, x, y, radius);
    if (ring > 0)
    {
        plutovg_canvas_set_line_width(m_Canvas, ring);
        plutovg_canvas_stroke(m_Canvas);
    }
    else
        plutovg_canvas_fill(m_Canvas);
}

void Canvas::Line(float x0, float y0, float x1, float y1, float width, Pixel color, float opacity)
{
    SetColor(color, opacity);
    plutovg_canvas_set_line_width(m_Canvas, width);
    plutovg_canvas_set_line_cap(m_Canvas, PLUTOVG_LINE_CAP_ROUND);
    plutovg_canvas_move_to(m_Canvas, x0, y0);
    plutovg_canvas_line_to(m_Canvas, x1, y1);
    plutovg_canvas_stroke(m_Canvas);
}

void Canvas::Arrow(float x0, float y0, float x1, float y1, float width, Pixel color)
{
    float length = sqrtf((x1 - x0) * (x1 - x0) + (y1 - y0) * (y1 - y0)), head = Min(width * 4, length), dx, dy;

    if (length < 1)
        return;
    dx = (x1 - x0) / length;
    dy = (y1 - y0) / length;
    if (length > head)
        Line(x0, y0, x1 - dx * head * 0.8f, y1 - dy * head * 0.8f, width, color);
    SetColor(color, 1);
    plutovg_canvas_move_to(m_Canvas, x1, y1);
    plutovg_canvas_line_to(m_Canvas, x1 - dx * head - dy * head * 0.55f, y1 - dy * head + dx * head * 0.55f);
    plutovg_canvas_line_to(m_Canvas, x1 - dx * head + dy * head * 0.55f, y1 - dy * head - dx * head * 0.55f);
    plutovg_canvas_close_path(m_Canvas);
    plutovg_canvas_fill(m_Canvas);
}

static plutovg_path_t *LoadIconPath(Icon icon)
{
    HMODULE module = GetModuleHandleW(NULL);
    HRSRC resource = FindResourceW(module, MAKEINTRESOURCEW(IDR_ICON_FIRST + (int)icon), (LPCWSTR)RT_RCDATA);
    HGLOBAL held = resource ? LoadResource(module, resource) : NULL;
    const char *data = held ? (const char *)LockResource(held) : NULL;
    int size = data ? (int)SizeofResource(module, resource) : 0;
    plutovg_path_t *path = plutovg_path_create();

    for (int i = 0; i + 4 < size; i++)
    {
        if (memcmp(data + i, " d=\"", 4))
            continue;
        int from = i + 4, to = from;
        while (to < size && data[to] != '"')
            to++;
        plutovg_path_parse(path, data + from, to - from);
        i = to;
    }
    return path;
}

void Canvas::Glyph(Icon icon, const Box &box, float size, Pixel color)
{
    if (icon == Icon::None || Intersect(box, m_Clip).Empty())
        return;
    if (!m_Icons[(int)icon])
        m_Icons[(int)icon] = LoadIconPath(icon);
    float unit = icon == Icon::Check || icon == Icon::Down ? 12.0f : 20.0f;
    size = (float)(int)(size + 0.5f);
    plutovg_canvas_save(m_Canvas);
    plutovg_canvas_translate(m_Canvas, (float)(box.Left + (box.Width() - (int)size) / 2),
                             (float)(box.Top + (box.Height() - (int)size) / 2));
    plutovg_canvas_scale(m_Canvas, size / unit, size / unit);
    SetColor(color, 1);
    plutovg_canvas_fill_path(m_Canvas, m_Icons[(int)icon]);
    plutovg_canvas_restore(m_Canvas);
}

HFONT Canvas::FontFor(float size, bool bold)
{
    int height = Max(1, (int)(size + 0.5f));

    for (int i = 0; i < m_FontCount; i++)
    {
        if (m_Fonts[i].Height == height && m_Fonts[i].Bold == bold)
            return m_Fonts[i].Handle;
    }
    if (m_FontCount == (int)ARRAYSIZE(m_Fonts))
    {
        DeleteObject(m_Fonts[0].Handle);
        memmove(&m_Fonts[0], &m_Fonts[1], sizeof(m_Fonts) - sizeof(m_Fonts[0]));
        m_FontCount--;
    }
    m_Fonts[m_FontCount].Height = height;
    m_Fonts[m_FontCount].Bold = bold;
    m_Fonts[m_FontCount].Handle = CreateFontW(-height, 0, 0, 0, bold ? FW_SEMIBOLD : FW_NORMAL, 0, 0, 0,
                                              DEFAULT_CHARSET, 0, 0, height > 40 ? ANTIALIASED_QUALITY :
                                              CLEARTYPE_QUALITY, 0, bold ? L"Segoe UI Semibold" : L"Segoe UI");
    return m_Fonts[m_FontCount++].Handle;
}

int Canvas::TextWidth(const wchar_t *text, float size, bool bold)
{
    SIZE extent = { 0, 0 };
    HGDIOBJ old = SelectObject(m_Measure, FontFor(size, bold));

    GetTextExtentPoint32W(m_Measure, text, lstrlenW(text), &extent);
    SelectObject(m_Measure, old);
    return extent.cx;
}

void Canvas::Text(const wchar_t *text, const Box &box, float size, bool bold, Align align, Pixel color)
{
    Box clip = Intersect(box, m_Clip);
    RECT rect = { box.Left, box.Top, box.Right, box.Bottom };
    HDC dc = m_Target->Dc;

    if (clip.Empty())
        return;
    SaveDC(dc);
    SelectObject(dc, FontFor(size, bold));
    IntersectClipRect(dc, clip.Left, clip.Top, clip.Right, clip.Bottom);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, RGB(RedOf(color), GreenOf(color), BlueOf(color)));
    DrawTextW(dc, text, -1, &rect, DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX | DT_END_ELLIPSIS |
              (align == Align::Left ? DT_LEFT : align == Align::Right ? DT_RIGHT : DT_CENTER));
    GdiFlush();
    RestoreDC(dc, -1);
}

void Canvas::Image(const Bitmap &source, const Box &to, float opacity)
{
    Area whole = { 0, 0, (float)source.Width, (float)source.Height };

    if (!to.Empty())
        Stretch(*m_Target, to, m_Clip, source, whole, opacity);
}

bool LoadPicture(const wchar_t *path, Bitmap &picture)
{
    HANDLE file = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    LARGE_INTEGER size;
    plutovg_surface_t *surface = NULL;
    DWORD done;
    void *data;

    if (file == INVALID_HANDLE_VALUE)
        return false;
    data = GetFileSizeEx(file, &size) && size.QuadPart > 0 && size.QuadPart < 0x20000000 ?
           HeapAlloc(GetProcessHeap(), 0, (SIZE_T)size.QuadPart) : NULL;
    if (data && ReadFile(file, data, size.LowPart, &done, NULL) && done == size.LowPart)
        surface = plutovg_surface_load_from_image_data(data, (int)done);
    if (data)
        HeapFree(GetProcessHeap(), 0, data);
    CloseHandle(file);
    if (!surface)
        return false;
    bool good = picture.Resize(plutovg_surface_get_width(surface), plutovg_surface_get_height(surface));
    for (int y = 0; good && y < picture.Height; y++)
    {
        const Pixel *from = (const Pixel *)(plutovg_surface_get_data(surface) +
                                            (size_t)y * (size_t)plutovg_surface_get_stride(surface));
        for (int x = 0; x < picture.Width; x++)
            picture.Row(y)[x] = from[x] | 0xFF000000u;
    }
    plutovg_surface_destroy(surface);
    return good;
}

struct Output
{
    HANDLE File;
    bool Good;
};

static void WritePart(void *closure, void *data, int size)
{
    Output *output = (Output *)closure;
    DWORD done;

    output->Good = output->Good && WriteFile(output->File, data, (DWORD)size, &done, NULL) && done == (DWORD)size;
}

bool SavePicture(const wchar_t *path, const Bitmap &picture)
{
    Bitmap solid;
    Output output;
    plutovg_surface_t *surface;

    if (!picture.Data || !solid.Resize(picture.Width, picture.Height))
        return false;
    for (size_t i = 0; i < (size_t)picture.Width * (size_t)picture.Height; i++)
        solid.Data[i] = picture.Data[i] | 0xFF000000u;
    output.File = CreateFileW(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (output.File == INVALID_HANDLE_VALUE)
        return false;
    surface = plutovg_surface_create_for_data((unsigned char *)solid.Data, solid.Width, solid.Height, solid.Width * 4);
    output.Good = true;
    output.Good = plutovg_surface_write_to_png_stream(surface, WritePart, &output) && output.Good;
    plutovg_surface_destroy(surface);
    CloseHandle(output.File);
    if (!output.Good)
        DeleteFileW(path);
    return output.Good;
}

}
