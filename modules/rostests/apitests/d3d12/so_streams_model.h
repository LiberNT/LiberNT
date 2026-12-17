/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     What the geometry shaders of so_streams.hlsl send to each stream
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#define STREAMS 4
#define POINTS 8
#define MAX_VERTICES 24
#define MAX_VALUES 13
#define SLICES 2
#define UNTOUCHED 77u

union Value
{
    UINT u;
    float f;
};

struct StreamVertices
{
    UINT Count;
    Value Values[MAX_VERTICES][MAX_VALUES];
    UINT Slice[MAX_VERTICES], Row[MAX_VERTICES], Column[MAX_VERTICES];
    BOOL Clipped[MAX_VERTICES];
    UINT Pixel[MAX_VERTICES][4];
};

/* The elements of each stream in the order of their declaration. PLACE stands for the position. */
static const char PLACE[] = "P";
static const struct StreamElement
{
    const char *Name;
    UINT Index, Count;
} StreamElements[STREAMS][4] =
{
    { { PLACE, 0, 4 }, { "A", 0, 2 } },
    { { "B", 0, 3 }, { PLACE, 0, 4 }, { "SV_RenderTargetArrayIndex", 0, 1 } },
    { { "C", 0, 4 }, { "C", 1, 4 }, { "SV_ClipDistance", 0, 1 }, { PLACE, 0, 4 } },
    { { "D", 0, 4 }, { "E", 0, 4 }, { PLACE, 0, 4 }, { "SV_PrimitiveID", 0, 1 } },
};

static const char *ElementName(const StreamElement *Element, UINT Stream, UINT Rasterized)
{
    if (Element->Name != PLACE)
        return Element->Name;
    return Stream == Rasterized ? "SV_Position" : "P";
}

static void Place(StreamVertices *Stream, Value *Values, UINT Column, UINT Row)
{
    Stream->Column[Stream->Count] = Column;
    Stream->Row[Stream->Count] = Row;
    Values[0].f = (Column + 0.5f) / 4 - 1;
    Values[1].f = 1 - (Row + 0.5f) / 4;
    Values[2].f = 0.5f;
    Values[3].f = 1;
}

static void ModelGeometry(StreamVertices Streams[STREAMS])
{
    memset(Streams, 0, STREAMS * sizeof(*Streams));
    for (UINT v = 0; v < POINTS; v++)
    {
        for (UINT k = 0; k <= v % 3; k++)
        {
            StreamVertices *s = &Streams[0];
            Value *o = s->Values[s->Count];

            Place(s, o, v, k);
            o[4].u = v * 10 + k;
            o[5].u = 1000 + v;
            s->Pixel[s->Count][0] = o[4].u;
            s->Pixel[s->Count][1] = o[5].u;
            s->Pixel[s->Count][2] = v;
            s->Pixel[s->Count++][3] = k;
            if (!(v & 1) || k != 1)
                continue;
            s = &Streams[1];
            o = s->Values[s->Count];
            for (UINT i = 0; i < 3; i++)
                o[i].u = s->Pixel[s->Count][i] = 2000 + i * 100 + v;
            Place(s, o + 3, v, 3);
            o[7].u = s->Slice[s->Count] = s->Pixel[s->Count][3] = v >> 2;
            s->Count++;
        }
        for (UINT k = 0; k < 2 && v % 4 != 2; k++)
        {
            StreamVertices *s = &Streams[2];
            Value *o = s->Values[s->Count];

            for (UINT i = 0; i < 4; i++)
            {
                o[i].f = v + k * 10 + i * 0.25f;
                o[4 + i].f = (float)(100 + 100 * i + 400 * k + v);
            }
            s->Clipped[s->Count] = v == 3 + k;
            o[8].f = s->Clipped[s->Count] ? -1.0f - k : 1.0f + k + v;
            Place(s, o + 9, v, 4 + k);
            s->Pixel[s->Count][0] = (UINT)(o[3].f * 4);
            s->Pixel[s->Count][1] = (UINT)o[4].f;
            s->Pixel[s->Count][2] = (UINT)o[5].f;
            s->Pixel[s->Count++][3] = 1 + k + v;
        }

        StreamVertices *s = &Streams[3];
        Value *o = s->Values[s->Count];
        for (UINT i = 0; i < 8; i++)
            o[i].u = 3000 + i * 100 + v;
        Place(s, o + 8, v, 6);
        o[12].u = v * 3 + 50;
        s->Pixel[s->Count][0] = o[2].u;
        s->Pixel[s->Count][1] = o[3].u;
        s->Pixel[s->Count][2] = o[4].u;
        s->Pixel[s->Count++][3] = o[12].u;
    }
}

static void ModelInstances(StreamVertices Streams[STREAMS])
{
    memset(Streams, 0, STREAMS * sizeof(*Streams));
    for (UINT v = 0; v < POINTS; v++)
    {
        for (UINT t = 0; t < 3; t++)
        {
            StreamVertices *s = &Streams[1];
            Value *o = s->Values[s->Count];

            if (t != 1)
            {
                o[0].u = v;
                o[1].u = t;
                o[2].u = 1;
                o[3].u = 2;
                o[4].u = v * 100 + t;
                o[5].u = 3;
                o[6].u = 4;
                o[7].u = 5;
                Place(s, o + 8, v, t + 3);
                o[12].u = v + t;
                s->Count++;
            }
            if (v == 2)
                continue;
            s = &Streams[0];
            o = s->Values[s->Count];
            Place(s, o, v, t);
            o[4].u = s->Pixel[s->Count][0] = v;
            o[5].u = s->Pixel[s->Count][1] = t;
            s->Pixel[s->Count][2] = v;
            s->Pixel[s->Count++][3] = t;
        }
    }
}

static void ModelPixels(const StreamVertices *Stream, UINT Pixels[SLICES][POINTS][POINTS][4])
{
    for (UINT i = 0; i < SLICES * POINTS * POINTS * 4; i++)
        (&Pixels[0][0][0][0])[i] = UNTOUCHED;
    for (UINT i = 0; Stream && i < Stream->Count; i++)
        if (!Stream->Clipped[i])
            memcpy(Pixels[Stream->Slice[i]][Stream->Row[i]][Stream->Column[i]], Stream->Pixel[i], 4 * sizeof(UINT));
}
