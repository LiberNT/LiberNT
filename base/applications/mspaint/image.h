/*
 * PROJECT:     LiberNT Paint
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Pixels, masks and rectangles
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <limits.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

namespace Paint
{

typedef uint32_t Pixel;

const int MaxSide = 16384;
const int64_t MaxPixels = 100000000;

void *Allocate(size_t count, size_t size);
void *Regrow(void *old, size_t count, size_t size);
void Free(void *memory);

template <class T> inline T Min(T a, T b) { return a < b ? a : b; }
template <class T> inline T Max(T a, T b) { return a > b ? a : b; }
template <class T> inline T Clamp(T v, T low, T high) { return v < low ? low : v > high ? high : v; }
inline int Round(float v) { return (int)floorf(v + 0.5f); }

inline unsigned Mul255(unsigned a, unsigned b)
{
    unsigned t = a * b + 128;
    return (t + (t >> 8)) >> 8;
}

inline unsigned AlphaOf(Pixel p) { return p >> 24; }
inline unsigned RedOf(Pixel p) { return (p >> 16) & 255; }
inline unsigned GreenOf(Pixel p) { return (p >> 8) & 255; }
inline unsigned BlueOf(Pixel p) { return p & 255; }
inline Pixel MakePixel(unsigned a, unsigned r, unsigned g, unsigned b) { return a << 24 | r << 16 | g << 8 | b; }

inline Pixel ScalePixel(Pixel p, unsigned a)
{
    return MakePixel(Mul255(AlphaOf(p), a), Mul255(RedOf(p), a), Mul255(GreenOf(p), a), Mul255(BlueOf(p), a));
}

inline Pixel Premultiply(Pixel p)
{
    unsigned a = AlphaOf(p);
    return MakePixel(a, Mul255(RedOf(p), a), Mul255(GreenOf(p), a), Mul255(BlueOf(p), a));
}

inline Pixel Unpremultiply(Pixel p)
{
    unsigned a = AlphaOf(p);
    if (a == 0 || a == 255)
        return p;
    return MakePixel(a, Min(255u, (RedOf(p) * 255 + a / 2) / a), Min(255u, (GreenOf(p) * 255 + a / 2) / a),
                     Min(255u, (BlueOf(p) * 255 + a / 2) / a));
}

inline Pixel Over(Pixel top, Pixel bottom)
{
    unsigned keep = 255 - AlphaOf(top);
    if (keep == 0)
        return top;
    if (keep == 255)
        return bottom;
    return top + ScalePixel(bottom, keep);
}

inline Pixel Mix(Pixel from, Pixel to, unsigned amount)
{
    unsigned keep = 255 - amount;
    return MakePixel((AlphaOf(from) * keep + AlphaOf(to) * amount + 127) / 255,
                     (RedOf(from) * keep + RedOf(to) * amount + 127) / 255,
                     (GreenOf(from) * keep + GreenOf(to) * amount + 127) / 255,
                     (BlueOf(from) * keep + BlueOf(to) * amount + 127) / 255);
}

inline unsigned LumaOf(Pixel p) { return (RedOf(p) * 54 + GreenOf(p) * 183 + BlueOf(p) * 19 + 128) >> 8; }

inline Pixel Atop(Pixel top, Pixel bottom)
{
    unsigned a = AlphaOf(bottom), keep = 255 - AlphaOf(top);
    return MakePixel(a, Min(a, Mul255(RedOf(top), a) + Mul255(RedOf(bottom), keep)),
                     Min(a, Mul255(GreenOf(top), a) + Mul255(GreenOf(bottom), keep)),
                     Min(a, Mul255(BlueOf(top), a) + Mul255(BlueOf(bottom), keep)));
}

struct Point
{
    float X, Y;
};

struct Box
{
    int Left, Top, Right, Bottom;

    int Width() const { return Right - Left; }
    int Height() const { return Bottom - Top; }
    bool Empty() const { return Right <= Left || Bottom <= Top; }
    bool Contains(int x, int y) const { return x >= Left && x < Right && y >= Top && y < Bottom; }
};

inline Box MakeBox(int left, int top, int right, int bottom)
{
    Box b = { left, top, right, bottom };
    return b;
}

inline Box Intersect(const Box &a, const Box &b)
{
    return MakeBox(Max(a.Left, b.Left), Max(a.Top, b.Top), Min(a.Right, b.Right), Min(a.Bottom, b.Bottom));
}

inline Box Unite(const Box &a, const Box &b)
{
    if (a.Empty())
        return b;
    if (b.Empty())
        return a;
    return MakeBox(Min(a.Left, b.Left), Min(a.Top, b.Top), Max(a.Right, b.Right), Max(a.Bottom, b.Bottom));
}

inline Box Inflate(const Box &b, int by) { return MakeBox(b.Left - by, b.Top - by, b.Right + by, b.Bottom + by); }
inline Box Offset(const Box &b, int x, int y) { return MakeBox(b.Left + x, b.Top + y, b.Right + x, b.Bottom + y); }

template <class T> class List
{
public:
    List() : m_Items(NULL), m_Count(0), m_Room(0) {}
    ~List() { Free(m_Items); }

    int Count() const { return m_Count; }
    T &operator[](int i) { return m_Items[i]; }
    const T &operator[](int i) const { return m_Items[i]; }
    T *Data() { return m_Items; }
    const T *Data() const { return m_Items; }
    T &Last() { return m_Items[m_Count - 1]; }
    void Clear() { m_Count = 0; }

    bool Reserve(int more)
    {
        int room = m_Room ? m_Room : 16;
        T *items;
        if (more <= m_Room - m_Count)
            return true;
        if (more > INT_MAX - m_Count)
            return false;
        while (room < m_Count + more)
            room = room > INT_MAX / 2 ? INT_MAX : room * 2;
        items = (T *)Regrow(m_Items, (size_t)room, sizeof(T));
        if (!items)
            return false;
        m_Items = items;
        m_Room = room;
        return true;
    }

    bool Add(const T &item)
    {
        T copy = item;
        if (!Reserve(1))
            return false;
        m_Items[m_Count++] = copy;
        return true;
    }

    bool Append(const T *items, int count)
    {
        if (!Reserve(count))
            return false;
        memcpy(m_Items + m_Count, items, (size_t)count * sizeof(T));
        m_Count += count;
        return true;
    }

    bool Resize(int count)
    {
        if (count > m_Count && !Reserve(count - m_Count))
            return false;
        m_Count = count;
        return true;
    }

    void Remove(int at)
    {
        memmove(m_Items + at, m_Items + at + 1, (size_t)(m_Count - at - 1) * sizeof(T));
        m_Count--;
    }

private:
    List(const List &);
    List &operator=(const List &);

    T *m_Items;
    int m_Count;
    int m_Room;
};

template <class T> class Raster
{
public:
    int Width, Height;
    T *Data;

    static Raster *Create(int width, int height)
    {
        if (width < 1 || height < 1 || width > MaxSide || height > MaxSide || (int64_t)width * height > MaxPixels)
            return NULL;
        Raster *raster = (Raster *)Allocate(1, sizeof(Raster));
        if (!raster)
            return NULL;
        raster->m_Refs = 1;
        raster->Width = width;
        raster->Height = height;
        raster->Data = (T *)Allocate((size_t)width * height, sizeof(T));
        if (!raster->Data)
        {
            Free(raster);
            return NULL;
        }
        return raster;
    }

    Raster *Clone() const
    {
        Raster *copy = Create(Width, Height);
        if (copy)
            memcpy(copy->Data, Data, Bytes());
        return copy;
    }

    Raster *AddRef()
    {
        m_Refs++;
        return this;
    }

    void Release()
    {
        if (--m_Refs)
            return;
        Free(Data);
        Free(this);
    }

    size_t Bytes() const { return (size_t)Width * Height * sizeof(T); }
    T *Row(int y) { return Data + (size_t)y * Width; }
    const T *Row(int y) const { return Data + (size_t)y * Width; }
    Box Bounds() const { return MakeBox(0, 0, Width, Height); }

private:
    int m_Refs;
};

typedef Raster<Pixel> Image;
typedef Raster<uint8_t> Mask;
typedef Raster<uint16_t> Coverage;

template <class T> inline void Drop(T *&object)
{
    if (object)
        object->Release();
    object = NULL;
}

struct Hsv
{
    float H, S, V;
};

Hsv ToHsv(Pixel color);
Pixel FromHsv(const Hsv &color);

enum class Sampling
{
    Sharp,
    Smooth,
    Hard
};

Image *Resized(const Image *source, int width, int height, Sampling how);
bool SolidQuad(const Point quad[4]);
Image *Warped(const Image *source, const Point quad[4], const Box &area, bool fast);
Mask *WarpedMask(const Mask *source, const Point quad[4], const Box &area);
Image *Cropped(const Image *source, const Box &box);
Image *Turned(const Image *source, int quarters);
Image *Flipped(const Image *source, bool horizontal);
Mask *TurnedMask(const Mask *source, int quarters);
Mask *FlippedMask(const Mask *source, bool horizontal);
Mask *CroppedMask(const Mask *source, const Box &box);
void BoxBlur(Image *image, const Box &area, int radius);
Box MaskBounds(const Mask *mask);
Box ImageBounds(const Image *image);
Mask *FeatheredMask(const Mask *source, float radius);
Mask *GrownMask(const Mask *source, int by);
Mask *BorderMask(const Mask *source, int width);
Mask *SmoothedMask(const Mask *source, int radius);
Mask *ColorMask(const Image *source, Pixel color, int fuzziness);
Mask *AlphaMask(const Image *source);
Mask *FloodMask(const Image *source, int x, int y, int tolerance, bool connected);

}
